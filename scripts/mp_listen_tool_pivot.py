"""Verify primary and alternate Rotate shots about the selected surface in multiplayer."""
import math
import time
from itertools import groupby

from mp_listen_platforms import listen_players, place
from mp_listen_prop_grip import angle_delta, forward, frames, write_grip_scene


def exercise_tool_pivot(mod, profile, run, stack, player, free_port):
    host, guest = listen_players(mod, profile, run, stack, player, free_port)
    worlds = host.profile / 'jar/worlds'
    host.do('jar_world_clear', 'jar_world_save seed')
    for shooter, observer, side in ((host, guest, -1), (guest, host, 1)):
        place(observer, -750, -1000 + side*100, 48, 60)
        for target in ('crate', 'marker'):
            if target == 'crate':
                write_grip_scene(worlds)
                offset = 10
            else:
                write_grip_scene(worlds, 95740442, (-550., -490., 60.), (-8., -8., -8., 8., 8., 8.))
                offset = 4
            place(shooter, -750, -490 + side*offset, 48, 0)
            shooter.do('centerview')
            start = len(host.text())
            host.do('jar_world_load grip')
            assert 'Loaded grip revision 1: 1 objects' in host.text()[start:]
            label = shooter.name.lower() + target
            # Pick the same unrotated body with the Physgun first. Logic markers
            # use their native selection geometry when restored from the journal.
            shooter.do('cmd jar_equip 73557060')
            time.sleep(.6)
            shooter.do('+attack')
            time.sleep(.35)
            for client in (shooter, observer):
                client.record(label + 'grip')
            time.sleep(.65)
            for client in (shooter, observer):
                client.do('stoprecord')
            shooter.do('-attack')
            host.do('jar_world_clear', 'jar_world_load grip')
            shooter.do('cmd jar_tool 8')
            time.sleep(.6)
            for client in (shooter, observer):
                client.record(label)
            time.sleep(.6)
            for button in ('attack', 'altattack'):
                shooter.do('+' + button, 'wait 5', '-' + button)
                time.sleep(.85)
            for client in (shooter, observer):
                client.do('stoprecord')
            host.do('jar_world_clear')
        # Put a stationary crate just beyond the side into which the target swings.
        write_grip_scene(worlds, other_positions=((-550., -438., 18.),))
        place(shooter, -750, -490 + side*10, 48, 0)
        shooter.do('centerview')
        host.do('jar_world_load grip')
        label = shooter.name.lower() + 'blocked'
        for client in (shooter, observer):
            client.record(label)
        time.sleep(.6)
        start = len(shooter.text())
        shooter.do('+attack', 'wait 5', '-attack')
        time.sleep(.85)
        assert 'Rotation is blocked' in shooter.text()[start:], label
        for client in (shooter, observer):
            client.do('stoprecord')
        host.do('jar_world_clear')
    return dict(map='gm_flatgrass', tool='Rotate', targets=['cargo crate', 'target_position'])


def compare_tool_pivot(tool, run):
    report = {}
    for shooter, observer, side in (('Host', 'Late', -1), ('Late', 'Host', 1)):
        def recordings(label, beam_kind):
            return [frames(tool, next(run.glob(f'{name}-{label}.dm_*')), beam_kind=beam_kind)
                    for name in (shooter, observer)]

        for target in ('crate', 'marker'):
            label = shooter.lower() + target
            grips = recordings(label + 'grip', 'b')
            shared_grip = sorted(grips[0].keys() & grips[1].keys())
            assert len(shared_grip) >= 5, label
            grip_hits = []
            for stamp in shared_grip:
                who, held, _, _, props, beams = grips[0][stamp]
                assert held in props and beams == grips[1][stamp][5] and beams[who][0] == held
                grip_hits.append(beams[who][1:4])
            actor, peer = recordings(label, 't')
            common = sorted(actor.keys() & peer.keys())
            assert common, label
            who = actor[common[0]][0]
            for stamp in common:
                assert actor[stamp][4:] == peer[stamp][4:], (label, stamp)
                assert len(actor[stamp][4]) == 1 and set(actor[stamp][5]) <= {who}
            entity, = actor[common[0]][4]
            groups = [(firing, list(ticks)) for firing, ticks in
                      groupby(common, key=lambda t: who in actor[t][5])]
            assert [firing for firing, _ in groups] == [False, True, False, True, False], label
            shots = []
            for index, expected in ((1, 15), (3, -15)):
                idle, pulse, after = (groups[i][1] for i in (index-1, index, index+1))
                start = actor[idle[-1]][4][entity]
                finish = actor[after[0]][4][entity]
                assert all(actor[t][4][entity] == start for t in idle)
                assert all(actor[t][4][entity] == finish for t in after)
                assert abs(angle_delta(finish[4], start[4]) - expected) < .1, (label, start, finish)
                assert max(abs(start[k])+abs(finish[k]) for k in (3, 5)) < .1
                assert len(pulse) >= 2, (label, pulse)
                hit = actor[pulse[0]][5][who]
                assert all(actor[t][5][who] == hit for t in pulse)
                eye, view = actor[pulse[0]][2:4]
                ray = tuple(x + d*math.dist(eye, hit) for x, d in zip(eye, forward(view)))
                assert math.dist(hit, ray) < 1, (label, hit, ray)
                # Rotate the vector from the original center to the impact, then
                # reconstruct the same material point using the NEW center.
                dx, dy, dz = (h-v for h, v in zip(hit, start[:3]))
                turn = math.radians(expected)
                moved_hit = (finish[0] + math.cos(turn)*dx - math.sin(turn)*dy,
                             finish[1] + math.sin(turn)*dx + math.cos(turn)*dy, finish[2] + dz)
                drift = math.dist(moved_hit, hit)
                travel = math.dist(finish[:3], start[:3])
                assert drift < .1 and travel > 1.5, (label, hit, start, finish, drift)
                if index == 1:
                    offset = 10 if target == 'crate' else 4
                    assert dx < -1 and abs(dy-side*offset) < 2, (label, dx, dy)
                    assert all(math.dist(hit, grip_hit) < 1 for grip_hit in grip_hits), (label, hit, grip_hits[0])
                    if target == 'crate':
                        assert abs(dx + 23.25) < 1, (label, dx)
                shots.append(dict(yaw_step=expected, hit=hit, center_travel=travel, pivot_drift=drift,
                                  shared_shot_snapshots=len(pulse)))
            report[label] = dict(shots=shots, shared_snapshots=len(common), physgun_hit=grip_hits[0])
        label = shooter.lower() + 'blocked'
        actor, peer = recordings(label, 't')
        common = sorted(actor.keys() & peer.keys())
        assert common, label
        who = actor[common[0]][0]
        initial = actor[common[0]][4]
        assert sorted(tuple(pose[:3]) for pose in initial.values()) == [(-550, -490, 18), (-550, -438, 18)]
        for t in common:
            assert actor[t][4] == peer[t][4] == initial and actor[t][5] == peer[t][5], (label, t)
        groups = [(firing, list(times)) for firing, times in groupby(common, key=lambda t: who in actor[t][5])]
        assert [firing for firing, _ in groups] == [False, True, False] and len(groups[1][1]) >= 2, label
        reference = report[shooter.lower() + 'crate']['shots'][0]['hit']
        assert all(math.dist(actor[t][5][who], reference) < 1 for t in groups[1][1])
        report[label] = dict(shared_snapshots=len(common), both_crates_stationary=True)
    return dict(rotations=report)
