"""Replay mouse input on a connected multiplayer client and compare both recordings."""
import math
import re
import shutil
import struct
import subprocess

from mp_listen_platforms import place
from mp_listen_prop_grip import angle_delta, frames, write_grip_scene


# sysEvent_t as written by the Win64 engine (shared/sys/sys_public.h).
EVENT = struct.Struct('<iiiii4xQ')
KEY, MOUSE = 1, 3
F6, F7 = 133, 134


def gesture_journal(capture):
    events = list(EVENT.iter_unpack(capture.read_bytes()))
    # Capture runs with no interactive input. Retain its original frame timing.
    assert events and all(kind == 0 and size == 0 for _, kind, _, _, size, _ in events)
    end = events[-1][0]
    start = end - 5500
    additions = [(start, KEY, F6, 1)]
    additions += [(start+180+i*60, MOUSE, 12, 0) for i in range(12)]
    additions += [(start+1200+i*60, MOUSE, 0, 9) for i in range(12)]
    additions.append((start+2400, KEY, F6, 0))
    additions += [(start+2800+i*70, MOUSE, 9, -8) for i in range(10)]
    additions.append((end-400, KEY, F7, 1))
    output = bytearray()
    index = 0
    for event in events:
        while index < len(additions) and additions[index][0] <= event[0]:
            output.extend(EVENT.pack(*additions[index], 0, 0))
            index += 1
        output.extend(EVENT.pack(*event))
    assert index == len(additions)
    return output


def exercise_turn(mod, profile, run, stack, player, free_port):
    port = free_port()
    host = player('Host', mod, profile/'host', run, port, 'devmap gm_flatgrass')
    stack.callback(host.close)
    host.ready()
    place(host, -730, -860, 48, 64)
    host.do('jar_world_save seed', 'sv_legacyFixes')
    assert 'sv_legacyFixes = "1"' in re.sub(r'\^[0-9]', '', host.text())
    worlds = host.profile/'jar/worlds'
    setup = '\n'.join((f'connect 127.0.0.1:{port}', 'wait 1100', 'ui_openmenu jarMPPause',
                       'ui_openmenu jar_probe_empty', 'togglemenu', 'noclip',
                       'setviewpos -800 -500 48 0', 'wait 160', 'noclip', 'bind F6 +use',
                       'bind F7 quit', 'm_filter 0', 'cl_mouseAccel 0', 'sensitivity 4',
                       'cmd jar_equip 73557060', 'wait 140', '+attack', 'wait 100',
                       'record gesture', 'vstr jar_turn_capture_end'))

    def play(label, mode):
        tail = 'wait 1400; quit' if mode == 1 else 'echo Replaying Physgun gesture'
        client = player(label, mod, profile/label, run, free_port(), setup, poll_commands=False,
                        startup={'journal': mode, 'jar_turn_capture_end': tail})
        try:
            assert client.process.wait(timeout=90) == 0, label
        except subprocess.TimeoutExpired:
            client.process.terminate()
            client.process.wait(timeout=10)
            raise
        finally:
            client.close()
        return client.profile

    write_grip_scene(worlds)
    def load_scene():
        offset = len(host.text())
        host.do('jar_world_clear', 'jar_world_load grip')
        assert 'Loaded grip revision 1: 1 objects' in host.text()[offset:], host.text()[offset:]

    load_scene()
    capture = play('Baseline', 1)
    # Each replay runs in a fresh profile. The engine reads the two journals
    # from the isolated mod directory before starting a real UDP connection.
    (mod/'journal.dat').write_bytes(gesture_journal(capture/'journal.dat'))
    shutil.copyfile(capture/'journaldata.dat', mod/'journaldata.dat')
    for label in ('Crate', 'Marker'):
        if label == 'Marker':
            # target_position is a native point controller, outside Box3D.
            write_grip_scene(worlds, 95740442, (-550., -495., 60.), (-8., -8., -8., 8., 8., 8.))
        load_scene()
        host.record(label.lower())
        play(label, 2)
        host.do('stoprecord')
    # Keep the same attack, USE binding and mouse journal. With nothing to
    # grab, neither axis should be diverted into object rotation.
    host.do('jar_world_clear')
    play('Empty', 2)
    return dict(map='gm_flatgrass', holder='UDP client', observer='listen-server host',
                relative_mouse_events=34, use_binding='F6', server_legacy_fixes=1)


def world_contact(pose, local):
    pitch, yaw, roll = map(math.radians, pose[3:])
    sp, sy, sr = map(math.sin, (pitch, yaw, roll))
    cp, cy, cr = map(math.cos, (pitch, yaw, roll))
    x, y, z = local
    return (pose[0] + cp*cy*x + (sr*sp*cy-cr*sy)*y + (cr*sp*cy+sr*sy)*z,
            pose[1] + cp*sy*x + (sr*sp*sy+cr*cy)*y + (cr*sp*sy-sr*cy)*z,
            pose[2] - sp*x + sr*cp*y + cr*cp*z)


def compare_turn(tool, run):
    def load(name):
        return frames(tool, next(run.glob(name+'.dm_*')))

    baseline = load('Baseline-gesture')
    assert len(baseline) >= 100
    for slot, held, _, view, props, beams in baseline.values():
        assert held in props and slot in beams and max(map(abs, view+props[held][3:])) < 1

    report = {}
    for label in ('Crate', 'Marker'):
        remote, host = load(label+'-gesture'), load('Host-'+label.lower())
        common = sorted(remote.keys() & host.keys())
        assert len(common) >= 70, (label, len(common))
        initial = remote[common[0]]
        slot, target, _, initial_view, initial_props, initial_beams = initial
        initial_position = (-550, -490, 18) if label == 'Crate' else (-550, -495, 60)
        assert target in initial_props and slot in initial_beams, (label, 'pickup missing', target)
        assert math.dist(initial_props[target][:3], initial_position) < 1, (label, initial_props[target])
        endpoint = initial_beams[slot][1:4]
        local = initial_beams[slot][4:]
        assert abs(local[1]) > 2
        rotations, moving_view, max_error = [], [], 0
        for tick in common:
            _, held, _, view, props, beams = remote[tick]
            assert held == target and props[held] == host[tick][4][held]
            assert beams[slot] == host[tick][5][slot] and beams[slot][4:] == local
            pose = props[held]
            end = beams[slot][1:4]
            error = math.dist(world_contact(pose, local), end)
            assert error < 1, (label, tick, error)
            view_change = [angle_delta(b, a) for a, b in zip(initial_view, view)]
            if max(map(abs, view_change)) < .05:
                assert not moving_view, (label, 'camera returned to starting angle')
                max_error = max(max_error, math.dist(endpoint, end))
                rotations.append(pose[3:])
            else:
                moving_view.append(view_change)
        assert rotations and len(moving_view) > 5 and max_error < 1
        pitch, yaw, _ = rotations[-1]
        # A downward drag while USE is held pitches the prop upward. After
        # release the next mouse stroke changes camera yaw and pitch normally.
        assert pitch < -7 and yaw < -10, (label, rotations[-1])
        assert moving_view[-1][0] < -5 and moving_view[-1][1] < -6, (label, moving_view[-1])
        report[label] = dict(shared_snapshots=len(common), fixed_camera_snapshots=len(rotations),
                             prop_pitch=pitch, prop_yaw=yaw, max_pivot_drift=max_error,
                             released_camera_pitch=moving_view[-1][0], released_camera_yaw=moving_view[-1][1])
    empty = load('Empty-gesture')
    assert len(empty) >= 70, ('empty', len(empty))
    start_view = empty[min(empty)][3]
    look = []
    for tick in sorted(empty):
        slot, held, _, view, _, beams = empty[tick]
        assert held == -1 and slot not in beams, ('unexpected grab', tick, held)
        look.append(tuple(angle_delta(b, a) for a, b in zip(start_view, view)))
    # The first stroke is horizontal. The second looks down with USE still
    # held. The final diagonal stroke looks up and turns after releasing USE.
    assert any(abs(p) < .1 and y < -10 for p, y, _ in look), ('empty horizontal', look[-1])
    pitch, yaw, _ = max(look, key=lambda angles: angles[0])
    assert pitch > 7 and yaw < -10, ('empty vertical', pitch, yaw)
    end_pitch, end_yaw, _ = look[-1]
    assert end_pitch < pitch - 5 and end_yaw < yaw - 6, ('empty release', look[-1])
    return dict(gestures=report, empty_grip=dict(snapshots=len(empty), use_pitch=pitch, use_yaw=yaw,
                                                 final_pitch=end_pitch, final_yaw=end_yaw))
