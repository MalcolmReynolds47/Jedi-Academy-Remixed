# SPDX-License-Identifier: GPL-2.0-only
"""Compare the guest's held left blade after the primary is knocked down.

Use --baseline with the diagnostic build before the damage fix.
With --other-throw the host throws into empty space while the disarmed guest cuts a separate target.
"""
import argparse
import json
import math
from pathlib import Path
import re
import time

from jar_test_desktop import ensure_test_desktop
from mp_arsenal_smoke import frame
from mp_campaign_play import Party, arena, mission
from mp_network_smoke import player_origin, send

LEVEL = 'kor1'  # Tier 3 permits both single hilts and grants rank 3 throw.
DUAL, PULL = 6, 1342
HOST_AIM = '-6800 -800 330'
IDLE = 'move 0 0 0'
SQUAD = re.compile(r'NPC (\d+) target (-?\d+).*?health (\d+)/\d+ weapon (\d+) origin (-?\d+) (-?\d+) (-?\d+)')
OFFHAND = re.compile(
    r'Campaign offhand (\d+): actor (\d+) victim (\d+) saber (\d+) blade (\d+) '
    r'flight (\d+) hilt (\d+) move (-?\d+) anim (\d+) strength (-?\d+) damage (-?\d+) '
    r'thrown (\d+) rank (\d+)')


def setup(mod):
    folder = mod / 'ext_data/npcs'
    folder.mkdir(parents=True, exist_ok=True)
    profiles = {
        'duel_guard': 'playerModel reborn\nclass CLASS_REBORN\nrank ltjg\nweapon WP_SABER\n'
                      'saber Reborn\nFP_SABER_OFFENSE 2\nFP_SABER_DEFENSE 3\nvisrange 1024',
        'duel_target': 'playerModel stormtrooper\nclass CLASS_STORMTROOPER\nweapon WP_BLASTER\n'
                       'width 15\nvisrange 64'}
    actors = []
    for (name, fields), (x, y) in zip(profiles.items(), [(2200, 0), (965, 1800)]):
        (folder / (name + '.npc')).write_text(
            name + '\n{\n' + fields + '\nplayerTeam TEAM_ENEMY\nenemyTeam TEAM_PLAYER\n'
            'health 4000\nwalkSpeed 0\nrunSpeed 0\n}\n', encoding='ascii')
        actors.append(('spawner', f'"NPC_type" "{name}" "NPC_targetname" "{name}"', x, y))
    arena(mod, LEVEL, actors)


class Duo(Party):
    host = None

    def action(self, n):
        return self.host if n == 0 and self.host else super().action(n)


def stats(client):
    tag, *values = client[2].request('campaignstats').split()
    assert tag == 'campaignstats'
    return list(map(int, values))


def actors(party):
    found = {}
    for row in SQUAD.findall(party.server.command('jar_squad')):
        index, enemy, hp, weapon, *xyz = map(int, row)
        assert weapon not in found, row
        found[weapon] = dict(slot=index, enemy=enemy, hp=hp, point=xyz)
    assert set(found) == {3, 5}, found
    return found[3], found[5]


def view(p, seat):
    client = p.clients[seat]
    weapon, _, rows = frame(client)
    state = client[2].request('saberstate').split()
    assert weapon == 3 and state[0] == 'saberstate' and int(state[3]) == seat, state
    assert int(state[1]) == int(p.latest[seat][1])
    events = [row.split(',') for row in state[10].split(';')]
    remote, = [r for r in events if r[:2] == ['actor', str(1-seat)]]
    mine = [int(state[4]), state[5], int(state[8])]
    theirs = [int(remote[2]), remote[3], int(remote[4])]
    host, guest = (mine, theirs) if seat == 0 else (theirs, mine)
    npcs = {int(r[2]): [int(r[1]), *map(float, r[5:8])] for r in rows if r[0] == 'npc'}
    drops = [[int(r[1]), int(r[3]), *map(float, r[5:8])] for r in rows
             if r[0] == 'missile' and r[2] == '3']
    hits = [[r[0], *map(int, r[1:6]), *map(float, r[6:])] for r in events if r[0] in ('hit', 'clash')]
    return dict(tick=int(state[1]), host=host, guest=guest, drops=drops, events=hits,
                origin=player_origin(p.latest[seat]), guard=npcs[3], body=npcs[5])


def pair(p):
    return [view(p, i) for i in (0, 1)]


def common(peers, kind):
    a, b = peers
    if abs(a['tick'] - b['tick']) > 50:
        return []
    return [event for event in a['events'] if event[0] == kind and event in b['events']]


def tick(peers):
    return max(peer['tick'] for peer in peers)


def arm(p):
    for seat, client in enumerate(p.clients):
        client[2].request('saberstate')
        p.controller = seat
        aim = HOST_AIM if not seat else '2200 0 38'
        p.hold(f'gunshot 3 0 {aim}', .60)
        for _ in range(3):
            if stats(client)[1] == 0:
                break
            p.hold(f'holster {aim}', .08)
            p.pump(.6)
    assert p.controller == 1
    return [stats(c) for c in p.clients]


def cast(p, report):
    # The equal-rank block has only a 40 percent disarm chance. Let the
    # guard choose a response on each fresh throw, with no scripted disarm.
    deadline = time.monotonic() + 28
    for i in range(9):
        if time.monotonic() >= deadline:
            break
        guest = view(p, 1)
        _, x, y, z = guest['guard']
        dist = math.dist(guest['origin'], (x, y, z))
        if not 180 <= dist <= 235:
            send(p.clients[1], f'setviewpos {round(x)-211} {round(y)-105} 25 90')
            p.pump(.8)
            _, x, y, z = view(p, 1)['guard']
        aim = f'{x} {y} {z+14}'
        p.hold('gunshot 3 0 ' + aim, .30)
        trial = []
        report['attempts'].append(trial)
        start = time.monotonic()
        try:
            while time.monotonic() < min(start + 1.65, deadline):
                trigger = 2 if time.monotonic() < start + .26 else 0
                p.command = f'gunshot 3 {trigger} {aim}'
                p.pump(.028)
                peers = pair(p)
                trial.append(peers)
                if all(q['drops'] for q in peers):
                    slot, = {d[0] for q in peers for d in q['drops']}
                    print('Disarm', i+1, tick(peers), 'slot', slot, flush=True)
                    return slot, tick(peers)
        finally:
            p.command = IDLE
        print('Throw', i+1, 'clash', any(common(q, 'clash') for q in trial), flush=True)
    raise AssertionError('No paired guest disarm before the bounded retry limit')


def cut(p, report):
    # Freeze only after the disarm. Move to the separate blaster target so
    # neither the reborn nor a spinning primary can cause these wounds.
    p.server.command('set d_npcfreeze 1')
    _, x, y, z = pair(p)[1]['body']
    aim = f'{x} {y} {z+16}'
    send(p.clients[1], f'setviewpos {round(x)-40} {round(y)-105} 25 90')
    if report['other']:
        p.host = 'gunshot 3 2 ' + HOST_AIM
    p.pump(.56)
    p.hold('gunshot 3 0 ' + aim, .17)
    start = int(p.latest[1][1])
    report['attackStart'] = start
    report['armed'] = stats(p.clients[1])
    deadline = time.monotonic()+4
    try:
        while time.monotonic() < deadline:
            now = int(p.latest[1][1])
            # Release well before the 3000 ms primary-attack recall gate.
            if now >= report['dropped'] + 2550:
                break
            side = (2, -2, 0)[min(2, (now-start)//610)]
            p.command = f'gunshot 3 1 {aim} 0 {side} 0 50'
            p.pump(.019)
            peers = pair(p)
            if not report['cuts'] or report['cuts'][-1] != peers:
                report['cuts'].append(peers)
    finally:
        p.command, p.host = IDLE, None
    p.pump(.15)
    report['end'] = pair(p)
    _, report['after'] = actors(p)
    report['frames'] = p.frames.copy()


def fresh_hits(report, victim, log):
    # Lerp may add several traces before one EV_SABER_HIT. Group them by
    # tick before armor and damage modifiers. A missing primary has the
    # same index as the host seat, zero.
    expected = (0, 2)  # held, normal dual cut strength
    if report['baseline']:
        expected = (1, 1) if report['other'] else (2, 0)
    damage = {}
    rows = OFFHAND.findall(log)
    assert len(rows) == log.count('Campaign offhand '), 'Malformed offhand diagnostic'
    for row in rows:
        t, actor, target, saber, blade, flight, hilt, move, anim, power, dmg, thrown, rank = map(int, row)
        if (actor, target) != (1, victim) or not report['attackStart'] <= t <= tick(report['cuts'][-1]):
            continue
        if not 4 <= move <= 10 or dmg <= 0:  # LS_A_TL2BR through LS_A_T2B
            continue
        assert (saber, blade, flight, hilt, rank) == (1, 0, 1, 0, 3), row
        assert (thrown, power) == expected, (expected, row)
        cut = damage.setdefault(t, dict(tick=t, move=move, anim=anim,
                                        strength=power, thrown=thrown, traceDamage=0))
        assert (cut['move'], cut['anim']) == (move, anim), row
        cut['traceDamage'] += dmg

    # Take each peer's first observation of an event. Neither a lingering
    # event nor another sample of one damage tick counts as a second hit.
    first = [{}, {}]
    for peers in report['cuts']:
        for i, q in enumerate(peers):
            for e in q['events']:
                if e[0] == 'hit' and e[2:6] == [1, victim, 1, 0]:
                    first[i].setdefault(tuple(e), q)
    a, b = first
    matched = []
    for e in sorted(a.keys() & b.keys(), key=lambda e: (min(a[e]['tick'], b[e]['tick']), e)):
        peers = [a[e], b[e]]
        stamps = [q['tick'] for q in peers]
        if max(stamps)-min(stamps) > 50 or any(math.dist(e[6:], q['body'][1:]) >= 90 for q in peers):
            continue
        for t in sorted(damage):
            cut = damage[t]
            if all(t <= q['tick'] <= t+75 and q['guest'] == [cut['move'], 'cut', cut['anim']] and
                   (q['host'][2] == PULL) == report['other'] for q in peers):
                matched.append(dict(cut, event=e, snapshots=stamps))
                del damage[t]
                break
    assert matched, ('No fresh paired offhand hit while disarmed', list(damage))
    return matched


def verify(report, log):
    guard, before, after = report['guard'], report['before'], report['after']
    trial, slot = report['attempts'][-1], report['slot']
    assert 'MOD_TELEFRAG' not in log
    assert report['armed'][:3] == [3, 0, DUAL], report['armed']
    assert any(all(q['guest'][2] == PULL for q in peers) for peers in trial), 'No shared guest launch'
    assert any(math.dist(e[6:], peers[0]['guard'][1:]) < 90
               for peers in trial for e in common(peers, 'clash')), 'No shared guard clash'
    assert all(q['guard'][0] == guard['slot'] and q['drops'] and q['drops'][0][:2] == [slot, 6]
               for q in trial[-1])
    assert report['dropped'] == tick(trial[-1]) < report['attackStart']
    assert report['cuts'] and tick(report['cuts'][-1]) < report['dropped'] + 3000
    for peers in [*report['cuts'], report['end']]:
        assert all(q['body'][0] == before['slot'] and any(d[0] == slot for d in q['drops'])
                   for q in peers), peers
    assert after['slot'] == before['slot'] and after['hp'] < before['hp'], (before, after)
    hits = fresh_hits(report, before['slot'], log)
    print('HP', before['hp'], 'to', after['hp'], 'paired offhand events', len(hits), flush=True)
    return hits


def run(args):
    report = dict(other=args.other_throw, baseline=args.baseline, attempts=[], cuts=[])
    with mission(args, LEVEL, fixture=setup, d_npcfreeze=1, g_npcspskill=2, sv_fps=40) as server:
        server.command('set g_debugDamage 2')
        p = Duo(server, 2, appearances={1: ('kyle/default', 'single_1+single_2', '4')})
        try:
            send(p.clients[0], 'setviewpos -1500 -800 25 180')
            send(p.clients[1], 'setviewpos 1989 -105 25 90')
            p.pump(.80)
            report['stats'] = arm(p)
            print('Ready', report['stats'], flush=True)
            assert report['stats'][1][:3] == [3, 0, DUAL], report['stats']
            assert report['stats'][0][:2] == [3, 0], report['stats']
            server.command('set d_npcfreeze 0')
            p.pump(1.0)
            report['guard'], report['before'] = actors(p)
            p.pump(.11)
            report['slot'], report['dropped'] = cast(p, report)
            cut(p, report)
            assert not p.entering
            report['witnessed'] = verify(report, p.log())
            print('Paired evidence', report['witnessed'][0], 'snapshots', p.frames, flush=True)
        finally:
            (server.results / 'dualseat.json').write_text(json.dumps(report, indent=2)+'\n', encoding='utf8')


if __name__ == '__main__':
    if not __debug__:
        raise RuntimeError('This test requires assertions')
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ('game-data', 'package', 'build', 'results'):
        parser.add_argument('--' + key, type=Path, required=True)
    parser.add_argument('--baseline', action='store_true', help='Expect erroneous primary throw classification')
    parser.add_argument('--other-throw', action='store_true', help='Also throw the host saber during the guest cut')
    options = parser.parse_args()
    ensure_test_desktop()
    options.players = 4
    run(options)
