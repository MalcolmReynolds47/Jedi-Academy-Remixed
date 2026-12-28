# SPDX-License-Identifier: GPL-2.0-only
"""Measure a rank-three Jedi's return when the shooter is a second opponent.

The stock cultist chooses an opponent before we pause pursuit.
Both clients must witness the same incoming bolt, clash and new trajectory.
Use --shooter 0 to mirror the room or --baseline for shooter-only builds.
With --distant, move the chosen opponent beyond the shooter and require
both the preferred target and the occasional closer alternative.
"""
import argparse
from importlib import import_module
import json
import math
from pathlib import Path
import re
import time

from jar_test_desktop import ensure_test_desktop, require_private_desktop
from mp_arsenal_smoke import frame
from mp_campaign_play import Party, arena, mission
from mp_network_smoke import send

lane = import_module('test-campaign-bolt-defense')


def setup(mod):
    fields = '"NPC_type" "cultist_saber" "NPC_targetname" "watch"'
    arena(mod, lane.LEVEL, [('spawner', fields, 2200, 0)])


def bearing_error(a, b):
    return math.degrees(math.atan2(abs(a[0]*b[1] - a[1]*b[0]), a[0]*b[0] + a[1]*b[1]))


def measurements(report):
    shooter = report['shooter']
    views = report['views']
    assert len(views) == 2 and shooter in (0, 1)
    points = []
    for row in report['trace']:
        tick, actor, owner, bolt, rank, moving, effective, blade, result = row
        if owner != shooter or moving or (rank, effective, result) != (3, 3, 3):
            continue
        pair = [lane.witness(v, row, down_lane=False) for v in views]
        if not all(pair):
            continue
        assert all(pair[0][key] == pair[1][key] for key in ('launch', 'clash', 'output')), pair
        shot = pair[0]['output']
        assert pair[0]['launch'][2] < shot[2] - 300 and shot[5] < 0, pair
        toward, hits = [], []
        for view, proof in zip(views, pair):
            sample, = [f for f in view if f['t'] == proof['observed']]
            toward.append([a-b for a, b in zip(sample['pos'], shot[2:5])])
            hits.append(sorted({e[1] for f in view if tick < f['t'] <= tick+395
                                for e in f['impacts'] if e[0] == bolt}))
        separation = bearing_error(*toward)
        near = shooter if report.get('distant') else 1-shooter
        assert separation > 35 and math.hypot(*toward[1-near]) > math.hypot(*toward[near]) + 45
        error = [bearing_error(v, shot[5:8]) for v in toward]
        aim = error.index(min(error))
        assert error[aim] < 21 and error[aim]+10 < error[1-aim], (row, error)
        assert all(hit in ([], [aim], [-1]) for hit in hits), (row, aim, hits)
        points.append(dict(row=row, peers=pair, separation=separation, error=error, hits=hits, aim=aim))
    return points


def shared_impacts(points):
    return {p['aim'] for p in points if p['hits'] == [[p['aim']], [p['aim']]]}


def verify(report):
    points = measurements(report)
    shooter = report['shooter']
    assert len({(p['row'][0], p['row'][3]) for p in points}) == len(points) >= 2, report['trace']
    assert report['challenge'] == report['before'] == report['after']
    actor, focus = report['before']
    assert focus == 1-shooter and all(p['row'][1] == actor for p in points)
    expected = {shooter} if report['baseline'] else ({0, 1} if report.get('distant') else {focus})
    assert {p['aim'] for p in points} == expected, ('Missing or unexpected direction', points)
    if not report['baseline']:
        assert shared_impacts(points) == expected, ('Missing shared impact', expected)
    print('Paired returns', len(points), 'shooter', shooter, 'focus', focus,
          'bearing errors per seat', [[round(e, 2) for e in p['error']] for p in points],
          'impact seats per view', [p['hits'] for p in points], flush=True)
    return points


def run(args):
    with mission(args, lane.LEVEL, fixture=setup, d_npcfreeze=1, g_npcspskill=2, sv_fps=40) as server:
        server.command('set g_debugDamage 2')
        p = Party(server, 2)
        shooter, focus = args.shooter, 1-args.shooter
        report = dict(shooter=shooter, baseline=args.baseline, distant=args.distant, views=[[], []], trace=[])

        def observe():
            row, = re.findall(r'NPC (\d+) target (-?\d+) action ', server.command('jar_squad'))
            return list(map(int, row))

        def watch(seconds):
            deadline = time.monotonic()+seconds
            while time.monotonic() < deadline:
                p.pump(.015)
                for i, view in enumerate(report['views']):
                    if not view or view[-1]['t'] != int(p.latest[i][1]):
                        view.append(lane.sample(p, i))

        try:
            for seat, client in enumerate(p.clients):
                client[2].request('saberstate')
                assert client[2].request('impacts') == 'impacts'
                send(client, 'god')
                # A second saber would recycle the same missile on return.
                p.controller = seat
                p.hold('gunshot 5 0 2200 6 31', .85)
                assert frame(client)[0] == 5
            p.controller = shooter
            send(p.clients[shooter], 'setviewpos 400 0 25 0')
            send(p.clients[focus], 'setviewpos 1938 0 25 0')
            p.pump(.8)
            server.command('set d_npcfreeze 0')
            p.pump(.9)
            server.command('set d_npcfreeze 1')
            p.pump(.42)
            report['challenge'] = observe()
            assert report['challenge'][1] == focus
            guard, = lane.sample(p, shooter)['npc']
            x, y = (round(v) for v in guard[1:3])
            # The teleport impulse moves both players about 100 units east.
            depth, offset = (538, 445) if args.distant else (338, 245)
            side = offset if shooter else -offset
            send(p.clients[shooter], f'setviewpos {x-640} {y} 25 0')
            send(p.clients[focus], f'setviewpos {x-depth} {y+side} 25 0')
            p.pump(1)
            report['before'] = observe()
            assert report['before'] == report['challenge']
            watch(.25)
            # Bound the randomized choice trial without requiring a particular ratio.
            for z in (30, 32, 27, 36, 34, 29) * (5 if args.distant else 1):
                guard, = report['views'][shooter][-1]['npc']
                point = f'{guard[1]} {guard[2]+6} {z}'
                p.command = f'gunshot 5 1 {point} 0 0 0 50'
                watch(.145)
                p.command = f'gunshot 5 0 {point}'
                watch(.64)
                report['trace'] = lane.trace(p.log())
                points = measurements(report)
                if len(points) >= 3 and (not args.distant or shared_impacts(points) == {0, 1}):
                    break
            report['after'] = observe()
            assert not p.entering and 'MOD_TELEFRAG' not in p.log() and min(p.frames) > 20
            assert len(report['trace']) == p.log().count('Campaign bolt block ')
            report['proofs'] = verify(report)
        finally:
            report['trace'] = lane.trace(p.log())
            report['frames'] = p.frames
            (server.results / 'jedi-reflect.json').write_text(json.dumps(report)+'\n', encoding='utf8')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('game-data', 'package', 'build', 'results', 'replay'):
        parser.add_argument('--'+name, type=Path)
    case = parser.add_mutually_exclusive_group()
    case.add_argument('--baseline', action='store_true')
    case.add_argument('--distant', action='store_true')
    parser.add_argument('--shooter', type=int, choices=(0, 1), default=1)
    args = parser.parse_args()
    if not __debug__:
        raise RuntimeError('Assertions required')
    if args.replay:
        verify(json.loads(args.replay.read_text(encoding='utf8')))
        return
    if not all((args.game_data, args.package, args.build, args.results)):
        parser.error('Pass --game-data --package --build --results or --replay FILE')
    ensure_test_desktop()
    require_private_desktop()
    args.players = 2
    args.results.mkdir(parents=True)
    run(args)


if __name__ == '__main__':
    main()
