# SPDX-License-Identifier: GPL-2.0-only
"""Pair co-op blaster blocks with both clients' trajectories.

A stock saber cultist on flat ground and another on a low jump pad
face the same blaster. Capture the incoming bolt, clash, and impact
or return in both clients' snapshots. Use --baseline with a build that
has the block diagnostics but still promotes rank-one moving defenders.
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

LEVEL = 't1_fatal'  # Standard blaster kit for both players
LANES = (-720, 720)
PROFILES = {'cultist_saber_strong': 1, 'cultist_saber_med_throw': 1,
            'cultist_saber_med': 2, 'cultist_saber': 3}
BLOCK = re.compile(
    r'Campaign bolt block (\d+): actor (\d+) owner (\d+) bolt (\d+) rank (\d+) '
    r'moving (\d+) effective (\d+) saber (\d+) result (\d+)')


def setup(mod, profile):
    actors = [('spawner', f'"NPC_type" "{profile}" "NPC_targetname" "lane_{i}"', 2200, y)
              for i, y in enumerate(LANES)]
    # Reuse the arena's inline brush for a shallow, vertical jump pad.
    # Keep the entity lump byte length and all following offsets unchanged.
    y = LANES[1]
    apex = f'{{ "classname" "target_position" "origin" "2200 {y} 10" "targetname" "up" }}'
    arena(mod, LEVEL, actors, extra_entities=[apex], hurt_brush=(2020, y-128, -1, 2380, y+128, 1))
    path = mod / 'maps' / (LEVEL + '.bsp')
    data = path.read_bytes()
    old = b'{ "classname" "trigger_hurt" "model" "*1" "dmg" "9999" "spawnflags" "12" }'
    new = b'{ "classname" "trigger_push" "model" "*1" "target" "up" }'
    assert data.count(old) == 1 and len(new) <= len(old)
    path.write_bytes(data.replace(old, new.ljust(len(old))))


def sample(p, seat):
    client = p.clients[seat]
    weapon, _, rows = frame(client)
    s = client[2].request('saberstate').split()
    tick = int(s[1])
    assert int(s[3]) == seat and tick == int(p.latest[seat][1])
    npc = sorted(([int(r[1]), *map(float, r[5:8]), int(r[15]), float(r[17]), int(r[14])]
                  for r in rows if r[0] == 'npc' and r[2] == '3'), key=lambda a: a[2])
    events = (r.split(',') for r in s[10].split(';'))
    return dict(t=tick, weapon=weapon, pos=list(player_origin(p.latest[seat])), npc=npc,
                shots=[[int(r[1]), int(r[8]), *map(float, r[5:8]+r[9:12]), int(r[12])]
                       for r in rows if r[0] == 'missile' and r[2] == '5'],
                impacts=[[int(r[1]), int(r[8]), *map(float, r[5:8])]
                         for r in rows if r[0] == 'impact' and r[2] == '5'],
                blocks=[[int(r[1]), *map(float, r[6:9])] for r in events if r[0] == 'clash'])


def trace(log):
    return [list(map(int, m)) for m in BLOCK.findall(log)]


def response(row, rank, baseline, actors):
    tick, actor, owner, bolt, original, moving, effective, saber, result = row
    assert owner in (0, 1) and actor == actors[owner] and rank == original, row
    assert saber in (0, 1) and moving in range(4), row
    expected = rank - int(bool(moving))
    # Moving novices keep effective rank zero for the longer cooldown.
    # Only the response to the projectile changes.
    action = expected if expected else (3 if baseline else 1)
    # Only an unpenalized rank-two block can also earn an aimed return.
    # witness() verifies its speed and direction down the lane.
    allowed = (2, 3) if not baseline and rank == 2 and not moving else (action,)
    assert effective == expected and result in allowed, row


def witness(view, row, *, down_lane=True):
    tick, actor, owner, bolt, rank, moving, effective, saber, result = row
    # The two peers can be one snapshot apart. Match wire values and the
    # same authoritative launch and block, never just nearby effects.
    prior = [f for f in view if tick-400 <= f['t'] < tick]
    incoming = {tuple(m) for f in prior for m in f['shots']
                if m[0] == bolt and tick-400 <= m[1] < tick and m[5] > 2000 and m[8] == 0}
    if not incoming:
        return
    launch, = incoming
    assert 2297 <= math.hypot(*launch[5:8]) <= 2303, launch
    old = {tuple(b) for f in prior for b in f['blocks']}
    for f in view:
        if not tick <= f['t'] <= tick+120:
            continue
        guard = next((a for a in f['npc'] if a[0] == actor), None)
        if not guard:
            continue
        clashes = [b for b in f['blocks'] if tuple(b) not in old
                   and math.dist(b[1:], guard[1:4]) < 80]
        if not clashes:
            continue
        clash, = clashes
        impact = [m for m in f['impacts'] if m[0] == bolt]
        bounced = [m for m in f['shots'] if m[0] == bolt and m[1] == tick]
        if result == 1:
            if not impact:
                continue
            out, = impact
            assert not bounced and out[1] == (-1 if saber else actor), (row, out, bounced)
        else:
            if not bounced:
                continue
            out, = bounced
            assert not impact and 2297 <= math.hypot(*out[5:8]) <= 2303, (row, out)
            if result == 3 and down_lane:
                # Aimed reflection back down the lane allows the stock scatter.
                assert out[5] < -1900, (row, out)
        assert math.dist(out[2:5], clash[1:]) < 3, (row, out, clash)
        return dict(launch=list(launch), clash=clash, output=out, observed=f['t'])


def check(report, baseline):
    actors = report['actors']
    assert len(report['views']) == len(set(actors)) == 2 and len(actors) == 2
    rank = PROFILES[report['profile']]
    rows = report['trace']
    assert rows and len({(r[0], r[3]) for r in rows}) == len(rows), rows
    covered = set()
    proofs = []
    for row in rows:
        response(row, rank, baseline, actors)
        pair = [witness(view, row) for view in report['views']]
        if not all(pair):
            continue
        assert all(pair[0][k] == pair[1][k] for k in ('launch', 'clash', 'output')), pair
        seat, moving = row[2], row[5]
        for view in report['views']:
            nearby = [a[3] for f in view if row[0]-300 <= f['t'] <= row[0]+250
                      for a in f['npc'] if a[0] == row[1]]
            assert len(nearby) >= 3
            if not seat:
                assert not moving and max(nearby)-min(nearby) <= 1.5, (row, nearby)
            elif moving & 2:
                assert max(nearby)-min(nearby) >= 4, (row, nearby)
        if not seat or moving & 2:
            covered.add(seat)
        proofs.append(dict(decision=row, peers=pair))
    assert covered == {0, 1}, ('Need paired stationary and rising blocks', covered, rows)
    return proofs


def trial(args):
    with mission(args, LEVEL, fixture=lambda mod: setup(mod, args.profile), d_npcfreeze=1,
                 g_npcspskill=2, sv_fps=40) as server:
        server.command('set g_debugDamage 2')
        if args.hull:
            server.command('set d_projectileGhoul2Collision 0')
        p = Party(server, 2)
        report = dict(profile=args.profile, baseline=args.baseline, hull=args.hull,
                      views=[[], []], attempts=[])
        views = report['views']

        def watch(duration):
            stop = time.monotonic() + duration
            while time.monotonic() < stop:
                p.pump(.016)
                for seat, view in enumerate(views):
                    if not view or view[-1]['t'] != int(p.latest[seat][1]):
                        view.append(sample(p, seat))

        try:
            for seat, client in enumerate(p.clients):
                client[2].request('saberstate')
                assert client[2].request('impacts') == 'impacts'
                send(client, 'god')
                send(client, f'setviewpos 1814 {LANES[seat]} 25 0')
                p.controller = seat
                p.hold(f'gunshot 5 0 2200 {LANES[seat]} 35', .85)
                assert frame(client)[0] == 5
            watch(.25)
            # Both patrols draw naturally at 220..330 units. Hold steering
            # after that. ClientThink, native jump-pad touches and the actual
            # missile defense checks remain live without combat pursuit.
            server.command('set d_npcfreeze 0')
            watch(.85)
            server.command('set d_npcfreeze 1')
            watch(.52)
            guards = views[0][-1]['npc']
            report['actors'] = [g[0] for g in guards]
            print('guards', guards, flush=True)
            assert len(guards) == 2 and all(g[4] == 0 for g in guards), guards
            for client, (_, x, y, *_) in zip(p.clients, guards):
                send(client, f'setviewpos {round(x)-558} {round(y)} 25 0')
            watch(.95)
            for seat, guard in enumerate(guards):
                p.controller = seat
                x, y = guard[1:3]
                pos = views[seat][-1]['pos']
                assert 350 < x-pos[0] < 535 and abs(pos[1]-y) < 6, (pos, guard)
                for i in range(7):
                    # The muzzle starts six units right and below the eye.
                    # Vary shot spacing so each pad phase has a chance.
                    z = (35 if seat else 30) + (0, -1, 2, 0, -3, 3, 0)[i]
                    point = f'{x} {y+6} {z}'
                    report['attempts'].append([seat, views[seat][-1]['t'], point])
                    p.command = f'gunshot 5 1 {point} 0 0 0 50'
                    watch(.145)
                    p.command = f'gunshot 5 0 {point}'
                    watch(.52 + .065*(i % 3))
                    done = [r for r in trace(p.log()) if r[2] == seat and
                            (r[5] & 2 if seat else r[5] == 0) and all(witness(v, r) for v in views)]
                    if done:
                        print('lane', seat, 'attempts', i+1, 'paired', done, flush=True)
                        break
            watch(.23)
            report['trace'] = trace(p.log())
            assert len(report['trace']) == p.log().count('Campaign bolt block '), 'Incomplete block trace'
            report['proofs'] = check(report, args.baseline)
            assert min(p.frames) > 20 and 'Campaign failed' not in p.log()
        finally:
            report['trace'] = trace(p.log())
            report['frames'] = p.frames
            print('decisions', report['trace'], 'frames', p.frames, flush=True)
            (server.results / 'boltlane.json').write_text(json.dumps(report) + '\n', encoding='utf8')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ('game-data', 'build', 'package', 'results', 'replay'):
        parser.add_argument('--' + key, type=Path)
    parser.add_argument('--profile', choices=PROFILES, default='cultist_saber_strong')
    parser.add_argument('--baseline', action='store_true', help='Require the old rank-1 reflection')
    parser.add_argument('--hull', action='store_true', help='Use hull traces for comparison')
    args = parser.parse_args()
    if not __debug__:
        raise RuntimeError('Assertions required')
    if args.replay:
        report = json.loads(args.replay.read_text(encoding='utf8'))
        print(check(report, args.baseline))
        return
    if not all((args.game_data, args.build, args.package, args.results)):
        parser.error('Pass --game-data --build --package --results, or --replay FILE')
    ensure_test_desktop()
    args.players = 2
    args.results.mkdir(parents=True)
    trial(args)


if __name__ == '__main__':
    main()
