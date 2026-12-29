# SPDX-License-Identifier: GPL-2.0-only
"""Check the Speed response against the current player on both clients."""
import json
import re
import time

from jar_test_desktop import ensure_test_desktop
from mp_campaign_play import Party, arena, mission
from mp_local_lab import arguments
from mp_network_smoke import send


def target(server, opponent):
    (actor, slot), = re.findall(r'NPC (\d+) target (-?\d+) action ', server.command('jar_squad'))
    assert int(slot) == opponent, (actor, slot, opponent)
    return int(actor)


def watch(party, actor, caster, seconds, expect):
    """Compare the same server times, including the other player's cast."""
    samples = [{}, {}]
    until = time.monotonic() + seconds
    while time.monotonic() < until:
        party.pump(.015)
        for n, client in enumerate(party.clients):
            tick = int(party.latest[n][1])
            if tick in samples[n]:
                continue
            _, t, seat, local, wire = client[2].request('speedstate').split()
            assert int(t) == tick and int(seat) == n
            flags = dict(map(int, row.split(',')) for row in wire.split(';') if row != '-')
            if actor in flags and 1-n in flags:
                samples[n][tick] = [int(local), flags[1-n], flags[actor]]
        if expect and all(sum(v[2] for v in sample.values()) >= 16 for sample in samples):
            break
    shared = sorted(samples[0].keys() & samples[1].keys())
    assert len(shared) >= 10, (caster, len(shared))
    for tick in shared:
        left, right = (sample[tick] for sample in samples)
        assert left == [right[1], right[0], right[2]], (tick, left, right)
        assert left[:2] == [int(caster == 0), int(caster == 1)], (tick, left, caster)
    active = [t for t in shared if samples[0][t][2]]
    assert bool(active) == expect, (actor, caster, len(active), len(shared))
    return dict(caster=caster, shared=len(shared), first=shared[0], last=shared[-1], active=active)


def duel(args, name, opponent, expect):
    def setup(mod):
        actor = ('spawner', f'"NPC_type" "{name}" "NPC_targetname" "watch"', 965, 0)
        arena(mod, 'kor1', [actor])

    with mission(args, 'kor1', fixture=setup, d_npcfreeze=1, sv_fps=40) as server:
        server.command('set d_JediAI 3')
        server.command('set g_saberDamageScale .015')
        party = Party(server, 2)
        party.action = lambda n: party.command if n == party.controller else 'gunshot 3 0 965 0 48'
        party.command = 'gunshot 3 0 965 0 48'
        for seat, client in enumerate(party.clients):
            client[2].request('speedstate')
            send(client, 'god')
            send(client, 'setviewpos 842 0 25 0' if seat == opponent else 'setviewpos -360 250 25 0')
        party.pump(.5)
        server.command('set d_npcfreeze 0')
        party.pump(1.25)
        actor = target(server, opponent)

        def toggle(seat):
            party.controller = seat
            party.hold('forcespeed 965 0 48', .09)
            party.command = 'gunshot 3 0 965 0 48'
            party.pump(.2)

        # Prove isolation before giving the opponent the same opportunity.
        # Use a second press after the normal deactivation delay.
        toggle(1-opponent)
        other = watch(party, actor, 1-opponent, 2.6, False)
        assert target(server, opponent) == actor
        toggle(1-opponent)
        party.pump(.5)
        toggle(opponent)
        current = watch(party, actor, opponent, 12 if expect else 5, expect)
        assert target(server, opponent) == actor
        report = dict(role=name, actor=actor, teammate=other, opponent=current)
        (args.results / 'speed.json').write_text(json.dumps(report, indent=2) + '\n', encoding='utf8')
        print(name, 'against', opponent, 'shared frames with Speed', len(current['active']), flush=True)


def main():
    ensure_test_desktop()
    if not __debug__:
        raise RuntimeError('Assertions required')
    args = arguments()
    args.players = 2
    parent = args.results
    parent.mkdir(parents=True, exist_ok=False)
    for role, seat, expect in [('alora_dual', 1, True), ('ShadowTrooper', 0, True),
                               ('alora', 0, False), ('Tavion', 1, True)]:
        args.results = parent / role
        args.results.mkdir()
        duel(args, role, seat, expect)


if __name__ == '__main__':
    main()
