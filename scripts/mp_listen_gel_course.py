"""Drive both multiplayer players from speed gel to a bounce and back onto bare ground."""
from bisect import bisect_right
from statistics import median
import json
import math
import re
import time

from mp_listen_platforms import place
from mp_player_motion import motion_frames


LANE_Y = -3400
COURSE = ((-20, 'altattack'), (90, 'altattack'), (320, 'attack'), (425, 'attack'))


def run_course(runner, observer, condition, action):
    label = runner.name.lower() + condition + action
    place(runner, -80, LANE_Y, -480, 0)
    runner.do('centerview')
    for client in (observer, runner):
        client.record(label)
    time.sleep(.3)
    offset = len(runner.text())

    def sample(frames):
        return ['viewpos', 'wait 2'] * (frames // 2)

    commands = ['+forward', *sample(16)]
    if action == 'jump':
        # Tap right in midair, then return to forward input before landing on blue.
        commands += ['+moveup', *sample(4), '-moveup', '-forward', '+moveright',
                     *sample(26), '-moveright', '+forward', *sample(84)]
    else:
        commands += ['+moveright', *sample(12), '-moveright', *sample(100)]
    runner.do(*commands, '-forward', *sample(60))
    # Keep recording through the second touchdown and ground friction.
    for _ in range(3):
        runner.do(*sample(48))
    runner.do('viewpos')
    eyes = [tuple(map(int, xyz)) for xyz in re.findall(
        r'gm_flatgrass(?:\.bsp)? \((-?\d+) (-?\d+) (-?\d+)\)', runner.text()[offset:], re.I)]
    for client in (runner, observer):
        client.do('stoprecord')
    return label, eyes


def exercise_gel_course(mod, profile, run, stack, player, free_port):
    port = free_port()
    def start(name, renderer, command):
        client = player(name, mod, profile / name, run, port if name == 'Host' else free_port(),
                        command, renderer=renderer)
        stack.callback(client.close)
        client.ready()
        client.do('ui_openmenu jarMPPause', 'ui_openmenu jar_probe_empty', 'togglemenu',
                  'cmd jar_tool 14', 'cg_thirdPerson 0', 'cg_nopredict 0', 'con_notifytime 0',
                  'cg_bobup 0', 'cg_bobpitch 0', 'cg_bobroll 0', 'cl_pitchspeed 640')
        return client

    host = start('Host', 'rdjar-mp-vanilla', 'devmap gm_flatgrass')
    for x, attack in COURSE:
        place(host, x, LANE_Y, -480, 0)
        host.do('centerview', '+lookdown', 'wait 23', '-lookdown', '+' + attack, 'wait 3', '-' + attack)
    place(host, -360, LANE_Y + 520, -480, 0)
    guest = start('Late', 'rdjar-mp-rend2', f'connect 127.0.0.1:{port}')
    cameras = {}
    for condition in ('painted', 'bare'):
        if condition == 'bare':
            host.do('cmd jar_cleanup')
        for runner, observer in ((host, guest), (guest, host)):
            place(observer, 80, LANE_Y + (280 if observer is guest else 400), -480, -65)
            for action in ('steer', 'jump'):
                label, eyes = run_course(runner, observer, condition, action)
                cameras[label] = eyes
    return cameras


def check_camera(eyes, samples):
    # Compare at equal distances along the course. viewpos reports integer eye
    # coordinates and snapshots report the hull origin at a different tick rate.
    points = [pose[1] for pose in samples]
    xs = [point[0] for point in points]
    assert all(b >= a - .01 for a, b in zip(xs, xs[1:]))
    eye_height = eyes[0][2] - points[0][2]
    errors = []
    for x, y, z in eyes:
        if not xs[0] + 8 < x < xs[-1] - 8:
            continue
        i = bisect_right(xs, x)
        a, b = points[i - 1], points[i]
        fraction = (x - a[0]) / (b[0] - a[0])
        expected = (a[1] + fraction * (b[1] - a[1]), a[2] + fraction * (b[2] - a[2]))
        errors.append(math.dist((y, z - eye_height), expected))
    assert len(errors) >= 35 and 35 < eye_height < 39, (len(errors), eye_height)
    p95 = sorted(errors)[int(.95 * len(errors))]
    assert p95 < 12 and math.dist(eyes[-1][:2], points[-1][:2]) < 3 and abs(eyes[-1][2] - eyes[0][2]) < 3
    return round(p95, 2)


def course_motion(samples, patches, action, painted):
    start, finish = samples[0][1], samples[-1][1]
    assert math.dist(start, (-80, LANE_Y, -487.875)) < 4, start
    assert math.dist(samples[-1][2], (0, 0, 0)) < 2 and abs(finish[2] - start[2]) < 1, samples[-1]
    assert finish[0] > start[0] + 200 and finish[1] < LANE_Y - 15, finish
    forward_speed = median(p[2][0] for p in samples if 40 <= p[1][0] <= 120)
    nominal = 500 if painted else 250
    assert abs(forward_speed - nominal) < 3, forward_speed
    report = dict(forward_speed=forward_speed, lateral_travel=round(LANE_Y - finish[1], 2), final_position=finish)
    if action == 'steer':
        assert max(abs(p[1][2] - start[2]) for p in samples) < 1
        assert any(p[2][1] < -75 and p[2][0] > nominal * .7 for p in samples)
        if painted:
            # Beyond either orange splash the player coasts down to normal run
            # speed while forward is still held. Walking across blue stays grounded.
            orange = [center for kind, _, center, _ in patches.values() if kind == 73]
            off = [p[2][0] for p in samples if p[1][0] > 100 and
                   all(math.dist(p[1][:2], center[:2]) > 99 for center in orange)]
            assert off and off[0] > 265 and any(247 <= vx <= 253 for vx in off), off
            report['forward_speed_leaving_orange'] = off[0]
        return report

    impacts = [(a, b) for a, b in zip(samples, samples[1:]) if a[2][2] < -65 and b[2][2] >= 0]
    assert len(impacts) == (2 if painted else 1), impacts
    a, b = impacts[0]
    assert a[2][0] > .9 * nominal and a[2][1] < -20 and a[2][2] < -250, a
    if painted:
        blue = [center for kind, _, center, _ in patches.values() if kind == 72]
        assert min(math.dist(b[1][:2], center[:2]) for center in blue) < 80
        assert b[2][2] > 295 and math.dist(a[2][:2], b[2][:2]) < 3, (a, b)
        assert max(p[1][2] for p in samples if p[1][0] > b[1][0]) > start[2] + 65
        ground = impacts[-1][1]
        assert all(math.dist(ground[1][:2], center[:2]) > 99 for _, _, center, _ in patches.values())
    else:
        ground = b
    assert abs(ground[2][2]) < 1 and abs(ground[1][2] - start[2]) < 1, ground
    report.update(incoming=a[2], outgoing=b[2], final_touchdown=ground[1])
    return report


def compare_gel_course(reader, run):
    cameras = json.loads((run / 'observations.json').read_text())
    assert ' Kill: ' not in (run / 'games.log').read_text(errors='replace')
    result = {}
    for slot, runner in enumerate(('Host', 'Late')):
        for condition in ('painted', 'bare'):
            painted = condition == 'painted'
            for action in ('steer', 'jump'):
                label = runner.lower() + condition + action
                demos = {name: motion_frames(reader, next(run.glob(f'{name}-{label}.dm_*')), '--gel-motion-demo')
                         for name in ('Host', 'Late')}
                own = demos[runner]
                patches = next(iter(own.values()))[1]
                assert len(patches) == (len(COURSE) if painted else 0), (label, patches)
                if painted:
                    for (kind, _, center, normal), (x, trigger) in zip(sorted(patches.values(), key=lambda p: p[1]), COURSE):
                        assert kind == (73 if trigger == 'altattack' else 72) and math.dist(center, (x, LANE_Y, -512)) < 9
                        assert math.dist(normal, (0, 0, 1)) < .01
                shared = sorted(demos['Host'].keys() & demos['Late'].keys())
                assert len(shared) > 55
                for t in shared:
                    local, other = (demos[name][t] for name in ('Host', 'Late'))
                    assert local[1] == other[1] == patches, (label, t)
                    p, q = local[0][slot], other[0][slot]
                    assert p[0] == q[0] and math.dist(p[1], q[1]) < 2 and math.dist(p[2], q[2]) < 2, (label, t)
                # Both clients must see the approach, steering/bounce and landing.
                shared_motion = [own[t][0][slot] for t in shared]
                report = course_motion(shared_motion, patches, action, painted)
                report['shared_snapshots'] = len(shared)
                report['camera_path_error_p95'] = check_camera(cameras[label], [players[slot] for players, _ in own.values()])
                result[label] = report
    return result
