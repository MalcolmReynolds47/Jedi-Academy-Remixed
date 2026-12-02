"""Measure a wall/floor Portal Gun pair with two rendered multiplayer clients."""
import json
import math
import re
import subprocess
import time

from mp_listen_platforms import place


def exercise_crossings(mod, profile, run, stack, player, free_port):
    port = free_port()

    def start(name, renderer, command):
        client = player(name, mod, profile / name, run, port if name == 'Host' else free_port(),
                        command, renderer=renderer)
        stack.callback(client.close)
        client.ready()
        client.do('ui_openmenu jarMPPause', 'ui_openmenu jar_probe_empty', 'togglemenu',
                  'cmd jar_tool 13', 'cg_thirdPerson 0', 'cg_fov 90', 'con_notifytime 0',
                  'cg_bobup 0', 'cg_bobpitch 0', 'cg_bobroll 0', 'god')
        return client

    host = start('Host', 'rdjar-mp-vanilla', 'devmap gm_flatgrass')
    host.do('g_gravity 0', 'cl_pitchspeed 640')
    place(host, 150, 0, -452, 0, leave_in_noclip=True)
    host.do('centerview', 'noclip')
    host.record('placement')
    time.sleep(.6)
    host.do('+attack', 'wait 12', '-attack')
    host.screenshot('blue')
    place(host, 50, 220, -443, 90, leave_in_noclip=True)
    host.do('centerview', '+lookdown', 'wait 30', '-lookdown', 'noclip',
            'wait 12', '+altattack', 'wait 6', '-altattack')
    host.do('stoprecord')
    place(host, 80, 400, -481, -65)
    host.do('g_gravity 800')
    guest = start('Late', 'rdjar-mp-rend2', f'connect 127.0.0.1:{port}')
    cameras = {}
    for mover, observer in ((host, guest), (guest, host)):
        place(observer, 65, 440 if observer is guest else 345, -481, -65)
        observer.do('centerview')
        for entry in ('floor', 'wall', 'straight'):
            label = mover.name.lower() + entry
            if entry == 'floor':
                place(mover, 50, 224, -334, 210, leave_in_noclip=True)
                mover.do('centerview', 'cl_pitchspeed 85', '+lookdown', 'wait 15', '-lookdown')
            else:
                place(mover, 266, 0 if entry == 'straight' else -17, -481, 0 if entry == 'straight' else 9)
                mover.do('centerview')
            for client in (mover, observer):
                client.record(label)
            time.sleep(.3)
            offset = len(mover.text())
            if entry == 'floor':
                mover.do('noclip')
            else:
                mover.do('+forward', 'wait 12', '+moveup', 'wait 4', '-moveup')
            try:
                mover.do(*(['viewpos', 'wait 2'] * 50))
            finally:
                if entry != 'floor':
                    mover.do('-forward')
            cameras[label] = [tuple(map(int, m)) for m in re.findall(
                r'gm_flatgrass(?:\.bsp)? \((-?\d+) (-?\d+) (-?\d+)\) : (-?\d+)', mover.text()[offset:], re.I)]
            for client in (mover, observer):
                client.screenshot(label)
                client.do('stoprecord')
    return dict(cameras=cameras)


def travel_frames(reader, demo):
    frames = {}
    for row in subprocess.check_output([str(reader), '--portal-travel-demo', str(demo)], text=True).splitlines():
        stamp, *fields = row.split()
        players, gates = {}, {}
        for field in fields:
            kind, number, tag, *values = field.split(',')
            if kind == 'g':
                peer, *pose = values
                gates[int(number)] = (int(tag), int(peer), tuple(map(float, pose[:3])), tuple(map(float, pose[3:])))
            else:
                xyz, velocity, angles = (tuple(map(float, values[i:i+3])) for i in (0, 3, 6))
                players[int(number)] = (int(tag), xyz, velocity, angles)
        frames[int(stamp)] = (players, gates)
    return frames


def angle_error(a, b):
    return abs((a - b + 180) % 360 - 180)


def forward(angles):
    pitch, yaw = map(math.radians, angles[:2])
    return math.cos(pitch)*math.cos(yaw), math.cos(pitch)*math.sin(yaw), -math.sin(pitch)


def through(entry, vector):
    # This Flatgrass wall faces -X. The orange floor gate was fired looking +Y.
    # Down through the floor becomes west, east becomes north, and north becomes up.
    x, y, z = vector
    return (z, x, y) if entry == 'floor' else (y, z, x)


def check_recording(frames, slot, entry):
    samples = [(t, players[slot]) for t, (players, _) in frames.items() if slot in players]
    assert len(samples) > 25
    jumps = [(a, b) for a, b in zip(samples, samples[1:]) if a[1][0] != b[1][0]]
    assert jumps, (entry, 'no portal crossing', samples[0], samples[-1])
    (start, (_, before, incoming, looking)), (end, (_, after, outgoing, facing)) = jumps[0]
    dt = (end - start)/1000
    assert 0 < dt <= .1
    assert all(a[0] - end > 120 for a, _ in jumps[1:]), jumps
    gates = frames[end][1]
    blue, orange = gates[70], gates[71]
    assert blue[1] == orange[0] and orange[1] == blue[0]
    for actual, expected in ((blue[3], (0, 180, 0)), (orange[3], (-90, 270, 0))):
        assert max(angle_error(x, y) for x, y in zip(actual, expected)) < .1, actual
    source, exit_gate = (orange, blue) if entry == 'floor' else (blue, orange)
    assert math.dist(before, source[2]) < 65 and math.dist(after, exit_gate[2]) < 65
    if entry == 'floor':
        assert -incoming[2] > 390, incoming
    else:
        assert incoming[0] > 190, incoming
    expected = through(entry, incoming)
    # Gravity acts up to one snapshot interval between the last approach and first exit sample.
    error = math.dist(outgoing, expected)
    assert error < 800*dt + 16, (entry, incoming, outgoing, expected, dt)
    desired = through(entry, forward(looking))
    actual = forward(facing)
    dot = max(-1, min(1, sum(a*b for a, b in zip(actual, desired))))
    direction_error = math.degrees(math.acos(dot))
    # Pmove clamps a vertical view to the engine's maximum pitch on the next input.
    assert direction_error < (6 if entry == 'straight' else 1), (entry, looking, facing, desired)
    assert angle_error(facing[2], 0) < .1
    if entry == 'straight':
        assert angle_error(facing[1], -90) < 1, facing
    return dict(tick=end, before_tick=start, incoming=incoming, outgoing=outgoing, exit_angles=facing,
                velocity_error=round(error, 2), facing_error_degrees=round(direction_error, 3))


def compare_crossings(reader, run):
    placement = travel_frames(reader, next(run.glob('Host-placement.dm_*')))
    first = next((gates[70] for _, gates in placement.values() if set(gates) == {70}), None)
    pair = list(placement.values())[-1][1]
    assert first and set(pair) == {70, 71}, (first, pair)
    assert first[0] == pair[70][0] and first[2:] == pair[70][2:] and first[1] != pair[71][0]
    cameras = json.loads((run/'observations.json').read_text())['cameras']
    result = {}
    for slot, mover in enumerate(('Host', 'Late')):
        for entry in ('floor', 'wall', 'straight'):
            label = mover.lower() + entry
            recordings = {who: travel_frames(reader, next(run.glob(f'{who}-{label}.dm_*')))
                          for who in ('Host', 'Late')}
            for frames in recordings.values():
                assert next(iter(frames.values()))[1] == pair, (label, 'pair missing before approach')
            reports = {who: check_recording(frames, slot, entry) for who, frames in recordings.items()}
            reference = reports[mover]
            assert abs(reports['Host']['tick'] - reports['Late']['tick']) <= 75
            shared = []
            for tick in recordings['Host'].keys() & recordings['Late'].keys():
                players, gates = recordings['Host'][tick]
                peers, other_gates = recordings['Late'][tick]
                if slot not in players or slot not in peers:
                    continue
                p, q = players[slot], peers[slot]
                assert p[0] == q[0] and math.dist(p[1], q[1]) < 2 and gates == other_gates, (label, tick, p, q)
                assert math.dist(p[2], q[2]) < 2, (label, tick, p[2], q[2])
                assert max(angle_error(a, b) for a, b in zip(p[3], q[3])) < 1, (label, tick)
                shared.append(tick)
            assert sum(t < reference['tick'] for t in shared) >= 4
            assert sum(t >= reference['tick'] for t in shared) >= 4
            eyes = cameras[label]
            crossing = next(((a, b) for a, b in zip(eyes, eyes[1:]) if abs(b[0] - a[0]) > 200), None)
            assert crossing, (label, 'camera did not cross')
            departed, rendered = crossing
            if entry == 'floor':
                assert departed[0] < 110 and rendered[0] > 260, crossing
            else:
                assert departed[0] > 260 and rendered[0] < 110, crossing
            assert angle_error(rendered[3], reference['exit_angles'][1]) < 2, (label, rendered, reference)
            result[label] = dict(traveler=reference, shared_snapshots=len(shared), rendered_exit=rendered)
    return result
