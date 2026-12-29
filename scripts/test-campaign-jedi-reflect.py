# SPDX-License-Identifier: GPL-2.0-only
"""Measure a Jedi's return when the shooter is a second opponent.

The stock cultist chooses an opponent before we pause pursuit.
All clients must witness the same incoming bolt, clash and new trajectory.
Use --shooter 0 to mirror the room or --baseline for shooter-only builds.
Use --rank-two for a medium defender. Require both broad deflections and
aimed returns, including a shared impact on the original opponent.
Use --ambusher staff or --ambusher dual to test a Reborn that must first
spot an opponent, draw and land before the second player fires.
With --distant, move the chosen opponent beyond the shooter and require
both the preferred target and the occasional closer alternative.
With --screen, a fourth player blocks the line to the chosen opponent.
Require a shared impact on that player without changing the AI's focus.
With --staggered, seat 2 screens the focus and seat 3 screens seat 2
without touching the original line. Use --staggered --baseline to
measure the single-screen build's fallback toward the shooter.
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


def setup(mod, rank_two=False, ambusher=None):
    if ambusher:
        flags = 18 if ambusher == 'staff' else 17
        entity = ('{ "classname" "NPC_Reborn_New" "spawnflags" "%d" '
                  '"origin" "2200 0 224" "angle" "180" }' % flags)
        arena(mod, lane.LEVEL, [], extra_entities=[entity])
        return
    profile = 'cultist_saber_med' if rank_two else 'cultist_saber'
    fields = f'"NPC_type" "{profile}" "NPC_targetname" "watch"'
    arena(mod, lane.LEVEL, [('spawner', fields, 2200, 0)])


def bearing_error(a, b):
    return math.degrees(math.atan2(abs(a[0]*b[1] - a[1]*b[0]), a[0]*b[0] + a[1]*b[1]))


def check_screen(samples, focus):
    guard, = samples[0]['npc']
    assert all(s['npc'] == [guard] and s['weapon'] == 5 for s in samples)
    directions = [[a-b for a, b in zip(s['pos'], guard[1:4])] for s in samples]
    far, front = directions[focus], directions[3]
    # The fourth player must be the nearest and physically block the
    # centerline, within the 15-unit half-width of a standing player.
    assert min(math.hypot(*d) for d in directions[:3]) > math.hypot(*front) + 45
    fraction = sum(a*b for a, b in zip(far, front)) / sum(a*a for a in far)
    assert .3 < fraction < .8 and math.dist(front, [a*fraction for a in far]) < 15, directions


def staggered_lane(samples, focus):
    guard, = samples[0]['npc']
    assert all(s['npc'] == [guard] and s['weapon'] == 5 for s in samples)
    paths = [[x-y for x, y in zip(s['pos'], guard[1:4])] for s in samples]
    assert all(abs(d[2]) < 2 for d in paths), paths

    def intersects(end, center, radius):
        lo, hi = 0., 1.
        for step, offset in zip(end[:2], center[:2]):
            if abs(step) < .001:
                if abs(offset) > radius:
                    return False
                continue
            a, b = sorted(((offset-radius)/step, (offset+radius)/step))
            lo, hi = max(lo, a), min(hi, b)
        return lo < hi

    # Keep one unit of clearance on each side of the 15-unit player hull
    # to account for snapped origins. Use actual settled positions.
    for endpoint, blocker in ((focus, 2), (2, 3), (3, None), (1-focus, None)):
        for i, point in enumerate(paths):
            if i != endpoint:
                hit = intersects(paths[endpoint], point, 14 if i == blocker else 16)
                assert hit == (i == blocker), (endpoint, i, paths)
    return [s['pos'] for s in samples]


def staggered_proof(views, peers, samples, focus, aim):
    proof = peers[0]
    launch, shot = proof['launch'], proof['output']
    starts = [next(f for f in v if launch[1] <= f['t'] < shot[1]) for v in views]
    start = staggered_lane(starts, focus)
    contact = staggered_lane(samples, focus)
    assert math.dist(launch[2:4], start[1-focus][:2]) < 24
    assert all(math.dist(a, b) < 2 for a, b in zip(start, contact))
    result = dict(start=start, contact=contact)
    hits = [[(f, e) for f in view if shot[1] < f['t'] <= shot[1]+395
             for e in f['impacts'] if e[:2] == [shot[0], aim]] for view in views]
    if all(hits):
        hit = hits[aim][0][1][2:]
        assert all(h[0][1][2:] == hit for h in hits)
        person = hits[aim][0][0]['pos']
        velocity = shot[5:8]
        delta = [a-b for a, b in zip(hit, shot[2:5])]
        elapsed = sum(a*b for a, b in zip(delta, velocity)) / sum(v*v for v in velocity)
        assert 0 < elapsed < .395 and math.dist(delta, [v*elapsed for v in velocity]) < 2
        # A 40 Hz snapshot may place the impact event a tick short.
        assert math.dist(hit[:2], person[:2]) < 64 and abs(hit[2]-person[2]) < 56
        result.update(impact=hit, victim=person, travel_ms=round(elapsed*1000, 1))
    return result


def paired_blocks(report, result):
    expected = 2 if report.get('rank_two') else 3
    for row in report['trace']:
        if row[2] != report['shooter'] or row[4] != expected or row[8] != result:
            continue
        if result != 1 and (row[5] or row[6] != expected):
            continue
        peers = [lane.witness(v, row, down_lane=False) for v in report['views']]
        if not all(peers):
            continue
        assert all(peers[0][key] == peer[key] for peer in peers[1:] for key in ('launch', 'clash', 'output')), peers
        yield row, peers


def measurements(report):
    shooter = report['shooter']
    views = report['views']
    screen = report.get('screen', False)
    assert len(views) == (4 if screen else 2) and shooter in (0, 1)
    points = []
    for row, peers in paired_blocks(report, 3):
        tick, actor, owner, bolt, rank, moving, effective, blade, result = row
        shot = peers[0]['output']
        assert peers[0]['launch'][2] < shot[2] - 300 and shot[5] < 0, peers
        toward, hits, samples = [], [], []
        for view, proof in zip(views, peers):
            sample, = [f for f in view if f['t'] == proof['observed']]
            samples.append(sample)
            toward.append([a-b for a, b in zip(sample['pos'], shot[2:5])])
            hits.append(sorted({e[1] for f in view if tick < f['t'] <= tick+395
                                for e in f['impacts'] if e[0] == bolt}))
        if screen:
            if not report.get('staggered'):
                check_screen(samples, 1-shooter)
        else:
            near = shooter if report.get('distant') else 1-shooter
            assert math.hypot(*toward[1-near]) > math.hypot(*toward[near]) + 45
        # The blocked opponent shares the fourth player's bearing.
        # Distinguish the two by the actual impact below.
        target = 3 if screen else 1-shooter
        separation = bearing_error(toward[shooter], toward[target])
        assert separation > 35
        error = [bearing_error(v, shot[5:8]) for v in toward]
        aim = min((shooter, target), key=error.__getitem__)
        assert error[aim] < 21 and error[aim]+10 < max(error[shooter], error[target]), (row, error)
        assert all(hit in ([], [aim], [-1]) for hit in hits), (row, aim, hits)
        points.append(dict(row=row, peers=peers, separation=separation, error=error, hits=hits, aim=aim))
        if report.get('staggered'):
            points[-1]['positions'] = staggered_proof(views, peers, samples, 1-shooter, aim)
    return points


def shared_impacts(points):
    return {p['aim'] for p in points if p['hits'] == [[p['aim']]] * len(p['peers'])}


def verify(report):
    points = measurements(report)
    shooter = report['shooter']
    assert len({(p['row'][0], p['row'][3]) for p in points}) == len(points) >= 2, report['trace']
    assert report['challenge'] == report['before'] == report['after']
    actor, focus = report['before']
    assert focus == 1-shooter and all(p['row'][1] == actor for p in points)
    if report.get('ambusher'):
        assert report['hanging'] == [actor, -1]
        for view in report['views']:
            poses = [a for f in view if f['t'] < points[0]['row'][0] for a in f['npc'] if a[0] == actor]
            assert poses[0][1:5] == [2200, 0, 224, 2]
            assert any(60 < a[3] < 210 and not a[4] for a in poses)
            assert any(a[3] < 26 and not a[4] for a in poses)
    absorbed = []
    if report.get('rank_two'):
        for row in report['trace']:
            assert row[2] == shooter
            lane.response(row, 2, False, [actor, actor])
        # A rising medium defender absorbs instead. For a body block the
        # impact event names the Jedi. Require the exact same clash and
        # terminal event on both clients before accepting that impact.
        absorbed = [(row[0], peers[0]['output']) for row, peers in paired_blocks(report, 1)]
        assert len(absorbed) == sum(bool(r[5]) for r in report['trace'])
        broad = list(paired_blocks(report, 2))
        assert broad, 'No paired broad deflection'
        print('Paired broad deflections', len(broad), flush=True)
    assert all(hit[1] != actor or any(0 <= f['t']-tick <= 350 and hit == event for tick, event in absorbed)
               for view in report['views'] for f in view for hit in f['impacts'])
    expected = {3 if report.get('screen') else focus}
    if report['baseline']:
        expected = {shooter}
    elif report.get('distant'):
        expected = {0, 1}
    assert {p['aim'] for p in points} == expected, ('Missing or unexpected direction', points)
    if not report['baseline']:
        assert shared_impacts(points) == expected, ('Missing shared impact', expected)
    if report.get('staggered') and not report['baseline']:
        assert any('impact' in p['positions'] and p['error'][3]+.3 < min(p['error'][2], p['error'][focus])
                   for p in points), 'No distinct fourth-seat aim and shared impact'
    print('Paired returns', len(points), 'shooter', shooter, 'focus', focus,
          'bearing errors per seat', [[round(e, 2) for e in p['error']] for p in points],
          'impact seats per view', [p['hits'] for p in points], flush=True)
    return points


def run(args):
    with mission(args, lane.LEVEL, fixture=lambda mod: setup(mod, args.rank_two, args.ambusher),
                 d_npcfreeze=1, g_npcspskill=2, sv_fps=40) as server:
        server.command('set g_debugDamage 2')
        p = Party(server, args.players)
        assert [c[3]['slot'] for c in p.clients] == list(range(args.players))
        shooter, focus = args.shooter, 1-args.shooter
        report = dict(shooter=shooter, baseline=args.baseline, distant=args.distant, screen=args.screen, staggered=args.staggered,
                      rank_two=args.rank_two, ambusher=args.ambusher, views=[[] for _ in p.clients], trace=[])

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
                if args.screen:
                    send(client, f'setviewpos 400 {seat*350} 25 0')
            p.controller = shooter
            if args.screen:
                p.pump(.9)
            else:
                send(p.clients[shooter], 'setviewpos 400 0 25 0')
            send(p.clients[focus], 'setviewpos 1938 0 25 0')
            p.pump(.8)
            if args.ambusher:
                report['hanging'] = observe()
                watch(.18)
            server.command('set d_npcfreeze 0')
            if args.ambusher:
                watch(1.45)
            else:
                p.pump(.9)
            server.command('set d_npcfreeze 1')
            p.pump(.42)
            report['challenge'] = observe()
            assert report['challenge'][1] == focus
            guard, = lane.sample(p, shooter)['npc']
            x, y = (round(v) for v in guard[1:3])
            # The teleport impulse moves players about 100 units east.
            depth, offset = (538, 445) if args.distant else (338, 245)
            side = 1 if shooter else -1
            yaw = 0
            if args.staggered:
                # Diagonal impulses keep the offsets between lanes fixed.
                # The focus ray misses seat 3, but the ray to seat 2 hits it.
                yaw = -45*side
                depth, offset = 540, 540
                send(p.clients[3], f'setviewpos {x-249} {y+285*side} 25 {yaw}')
                send(p.clients[2], f'setviewpos {x-345} {y+368*side} 25 {yaw}')
            elif args.screen:
                depth, offset = 420, 315
                send(p.clients[2], f'setviewpos {x-730} {y-490*side} 25 0')
                send(p.clients[3], f'setviewpos {x-263} {y+158*side} 25 0')
            send(p.clients[shooter], f'setviewpos {x-640} {y} 25 0')
            send(p.clients[focus], f'setviewpos {x-depth} {y+offset*side} 25 {yaw}')
            p.pump(1)
            report['before'] = observe()
            assert report['before'] == report['challenge']
            watch(.25)
            if args.staggered:
                report['initial'] = staggered_lane([v[-1] for v in report['views']], focus)
            # Bound the randomized choice trial without requiring a particular ratio.
            # Repeat the central shots. A higher shot can hit the torso
            # near its center plane and change focus through a pain reaction.
            for z in (30, 32, 27) * (12 if args.rank_two else 10 if args.distant else 2):
                guard, = report['views'][shooter][-1]['npc']
                point = f'{guard[1]} {guard[2]+6} {z}'
                p.command = f'gunshot 5 1 {point} 0 0 0 50'
                watch(.145)
                p.command = f'gunshot 5 0 {point}'
                watch(.64)
                report['trace'] = lane.trace(p.log())
                points = measurements(report)
                if args.rank_two and (focus not in shared_impacts(points) or not any(paired_blocks(report, 2))):
                    continue
                if args.distant and shared_impacts(points) != {0, 1}:
                    continue
                if args.screen and not args.baseline and 3 not in shared_impacts(points):
                    continue
                if len(points) >= 3:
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
    case.add_argument('--rank-two', action='store_true')
    case.add_argument('--distant', action='store_true')
    case.add_argument('--screen', action='store_true')
    parser.add_argument('--staggered', action='store_true')
    parser.add_argument('--ambusher', choices=('dual', 'staff'))
    parser.add_argument('--shooter', type=int, choices=(0, 1), default=1)
    args = parser.parse_args()
    if args.ambusher and (args.screen or args.staggered or args.distant or args.rank_two):
        parser.error('--ambusher uses the two-player near lane with a rank-three Reborn')
    if args.staggered:
        if args.screen or args.distant or args.rank_two:
            parser.error('--staggered is a separate four-player lane')
        args.screen = True
    if not __debug__:
        raise RuntimeError('Assertions required')
    if args.replay:
        verify(json.loads(args.replay.read_text(encoding='utf8')))
        return
    if not all((args.game_data, args.package, args.build, args.results)):
        parser.error('Pass --game-data --package --build --results or --replay FILE')
    ensure_test_desktop()
    require_private_desktop()
    args.players = 4 if args.screen else 2
    args.results.mkdir(parents=True)
    run(args)


if __name__ == '__main__':
    main()
