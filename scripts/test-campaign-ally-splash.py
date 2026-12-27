"""Measure one player's rocket spill and a second player's direct hits on a story ally."""
import argparse
import json
from pathlib import Path
import re
import time

from jar_test_desktop import ensure_test_desktop, require_private_desktop
from mp_arsenal_smoke import frame
from mp_campaign_play import Party, arena, mission
from mp_network_smoke import send


# The same rocket comes from a regular pickup or a seeded mission bonus.
CASES = {'off': (None, 0), 'remix': ('16:73:0', 0), 'friendly': ('16:73:0', 1),
         'departed': ('16:73:0', 0), 'departed-friendly': ('16:73:0', 1)}
MISSION = 't1_sour'
BLASTER, ROCKET = 5, 11
REBEL, TROOPER = 36, 44


def setup(mod):
    # Replicate Chewie's mission failure callback without the hangar's
    # unrelated movers. A single wall impact overlaps both NPC bounds.
    actors = [
        ('Chewbacca', '"NPC_targetname" "npc_chewbacca" "deathscript" "t1_sour/chewie_death"', 960, -72),
        ('Human_Merc', '"NPC_targetname" "guard" "health" "500"', 960, 72),
    ]
    pickup = '{ "classname" "weapon_rocket_launcher" "origin" "-256 0 48" "wait" "-1" }'
    arena(mod, MISSION, actors, wall=True, extra_entities=[pickup])


def observe(party, rules, expected=2):
    report = party.server.command('jar_squad')
    rows = re.findall(r'NPC (\d+) target -?\d+ action \w+ squad \d+ rank \d+ '
                      r'health (\d+)/\d+ weapon \d+ origin (-?\d+) (-?\d+) (-?\d+)', report)
    health = {int(n): int(hp) for n, hp, *_ in rows}
    assert len(health) == 2, report
    seen = []
    for client in party.clients:
        tag, active, _ = client[2].request('campaignrules').split()
        assert tag == 'campaignrules' and active == (rules or '-'), (tag, active)
        cast = {int(r[9]): int(r[1]) for r in frame(client)[2]
                if r[0] == 'npc' and not int(r[14]) & (2 | 256)}
        assert set(cast) == {REBEL, TROOPER} and set(cast.values()) == set(health), (cast, health)
        seen.append(cast)
    assert len(seen) == expected and all(cast == seen[0] for cast in seen), seen
    return dict(ally=health[seen[0][REBEL]], guard=health[seen[0][TROOPER]])


def splash(party, leave):
    # The guest fires once at the empty space between them. Both clients
    # must see the same in-flight rocket, and the guard must take damage.
    if leave:
        assert party.lead[2].request('impacts') == 'impacts'
    party.controller = 1
    party.hold('gunshot 11 0 1024 0 40', 1)
    assert frame(party.clients[1])[0] == ROCKET
    party.hold('gunshot 11 1 1024 0 40 0 0 0 50', .22)
    party.pump(.3)
    missiles = [{int(r[1]) for r in frame(c)[2] if r[0] == 'missile' and int(r[2]) == ROCKET}
                for c in party.clients]
    assert len(missiles[0]) == 1 and missiles[0] == missiles[1], missiles
    party.controller = 0
    if not leave:
        party.pump(1.35)
        return None

    # Require a snapshot with the same rocket and no guest before impact.
    number, = missiles[0]
    assert any(r[:2] == ['player', '1'] for r in frame(party.lead)[2])
    launch = int(party.latest[0][1])
    send(party.clients[1], 'disconnect')
    party.clients.pop()
    departed = None
    deadline = time.monotonic() + 3
    while time.monotonic() < deadline:
        party.pump(.024)
        tick = int(party.latest[0][1])
        rows = frame(party.lead)[2]
        visible = any(r[:2] == ['player', '1'] for r in rows)
        rocket = [r for r in rows if r[1:3] == [str(number), str(ROCKET)]]
        if not visible and departed is None and any(r[0] == 'missile' for r in rocket):
            departed = tick
        impacts = [r for r in rocket if r[0] == 'impact']
        if impacts:
            impact, = impacts
            assert not visible and departed is not None and launch < departed < tick
            assert int(impact[8]) == -1, impact
            party.pump(.35)
            return dict(launch=launch, departed=departed, hit=tick, impact=impact)
    raise AssertionError(('No rocket impact', number, departed))


def shoot(party, trigger, duration):
    # Track displacement from the preceding blast or direct hit.
    (x, y, z), = party.actors(REBEL)
    party.hold(f'gunshot {BLASTER} {trigger} {x} {y} {z+10} 0 0 0 50', duration)


def run(args, case):
    rules, friendly = CASES[case]
    with mission(args, MISSION, fixture=setup, remix=rules, d_npcfreeze=1,
                 g_friendlyFire=friendly) as server:
        p = Party(server, 2)
        assert bool(frame(p.clients[1])[1] & (1 << ROCKET)) == bool(rules)
        send(p.lead, 'setviewpos 480 -144 25 0')
        send(p.clients[1], 'setviewpos -256 0 25 0')
        p.pump(.9)
        assert frame(p.clients[1])[1] & (1 << ROCKET)
        initial = observe(p, rules)
        leave = case.startswith('departed')
        if not leave:
            send(p.lead, 'campaign jar_campaign_save 2')
            p.pump(10, 'Campaign checkpoint saved 2,')
            p.pump(.35)
        p.offset += len(p.log())
        flight = splash(p, leave)
        after = observe(p, rules, 1 if leave else 2)
        print(case, 'before', initial, 'after wall impact', after, flush=True)
        assert 0 < after['guard'] < initial['guard'], (case, initial, after)
        if args.baseline or friendly:
            assert 0 < after['ally'] < initial['ally'], (case, initial, after)
        else:
            assert after['ally'] == initial['ally'], (case, initial, after)

        if leave:
            assert flight and min(p.frames) > 20 and 'Campaign failed' not in p.log()
            return dict(rules=rules, friendlyFire=friendly, before=initial, splash=after,
                        flight=flight, snapshots=p.frames)

        # Direct fire must still hurt, and an authored death must still
        # fail the mission once and send the party to its saved checkpoint.
        shoot(p, 0, 1)
        assert frame(p.lead)[0] == BLASTER
        shoot(p, 1, .24)
        p.pump(.85)
        direct = observe(p, rules)
        assert 0 < direct['ally'] < after['ally'], (case, after, direct)
        assert direct['guard'] == after['guard'], (case, after, direct)
        deadline = time.monotonic() + 20
        while p.actors(REBEL) and 'Campaign failed' not in p.log():
            assert time.monotonic() < deadline, (case, p.position(), p.actors(REBEL))
            shoot(p, 1, .16)
        p.pump(8, 'Campaign failed MISSIONFAILED_CHEWIE')
        p.pump(30, 'Campaign checkpoint restored 2, 2 returning, 2 players')
        p.pump(1)
        assert p.log().count('Campaign failed') == 1
        restored = observe(p, rules)
        assert restored == initial, (case, initial, restored)
        return dict(rules=rules, friendlyFire=friendly, before=initial, splash=after,
                    direct=direct, restored=restored, snapshots=p.frames)


def main():
    require_private_desktop()
    if not __debug__:
        raise RuntimeError('Assertions required')
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('game-data', 'build', 'package', 'results'):
        parser.add_argument('--' + name, type=Path, required=True)
    parser.add_argument('--case', nargs='+', choices=CASES, default=list(CASES))
    parser.add_argument('--baseline', action='store_true', help='Expect ally splash damage on an earlier build')
    args = parser.parse_args()
    args.players = 2
    root = args.results
    root.mkdir(parents=True)
    results = {}
    for case in args.case:
        args.results = root / case
        result = results[case] = run(args, case)
        (root / 'results.json').write_text(json.dumps(results, indent=2) + '\n')
        print(case, result, flush=True)


if __name__ == '__main__':
    ensure_test_desktop()
    main()
