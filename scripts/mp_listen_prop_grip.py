"""Verify the off-center Physgun contact in actual host and guest snapshots."""
import math
import re
import struct
import subprocess
import time

from mp_listen_platforms import listen_players, place
from mp_world_smoke import checksum, legacy_header


def write_grip_scene(worlds, catalog=24888884, position=(-550., -490., 18.),
                     bounds=(-23.25, -25.109375, 0., 23.25, 25.109375, 66.46875), *, other_positions=(), loose=False, no_gravity=False):
    seed = legacy_header((worlds / 'seed.0.jrw').read_bytes())
    positions = (position, *other_positions)
    struct.pack_into('<2I', seed, 12, len(positions), 0)
    for origin in positions:
        seed += struct.pack('<6I16f', catalog, int(not loose), int(not loose), int(no_gravity), 0, 0, 400., *origin, 0., 0., 0.,
                            *bounds, 0., 0., 0.)
    seed += struct.pack('<I', checksum(seed))
    (worlds / 'grip.0.jrw').write_bytes(seed)


def exercise_grip(mod, profile, run, stack, player, free_port):
    host, guest = listen_players(mod, profile, run, stack, player, free_port)
    for client in (host, guest):
        # The harness polls commands with an exec loop. Run the packaged bindings
        # inline so the poller cannot starve the startup command buffer.
        client.do('exec jar-mp-controls.cfg')
        start = len(client.text())
        client.do('bind MWHEELUP', 'bind MWHEELDOWN')
        bindings = re.sub(r'\^[0-9]', '', client.text()[start:])
        assert 'MWHEELUP = "jar_distance_in"' in bindings, bindings
        assert 'MWHEELDOWN = "jar_distance_out"' in bindings, bindings
    worlds = host.profile / 'jar/worlds'
    host.do('jar_world_clear', 'jar_world_save seed')
    write_grip_scene(worlds)
    # Each observer has a separate parking spot so swapping roles cannot telefrag either player.
    for holder, observer, parking_y in ((host, guest, -900), (guest, host, -1150)):
        place(observer, -750, parking_y, 48, 60)
        place(holder, -750, -500, 48, 0)
        log_start = len(host.text())
        host.do('jar_world_load grip')
        assert 'Loaded grip revision 1: 1 objects' in host.text()[log_start:]
        holder.do('cl_pitchspeed 80', 'cl_yawspeed 85')
        for phase, commands in (
                ('pickup', ['+attack']), ('turn', ['+left', 'wait 30', '-left']),
                ('lookup', ['+lookup', 'wait 28', '-lookup']),
                ('extend', ['jar_distance_in', 'jar_distance_in']),
                ('retract', ['jar_distance_out', 'jar_distance_out']),
                ('release', ['-attack'])):
            holder.do(*commands)
            time.sleep(.35)
            label = holder.name.lower() + phase
            for client in (holder, observer):
                client.record(label)
            time.sleep(1)
            for client in (holder, observer):
                client.do('stoprecord')
        host.do('jar_world_clear')
    return dict(map='gm_flatgrass', catalog_id=24888884, holders=[host.name, guest.name])


def vector(token):
    return tuple(map(float, token.split(',')))


def frames(tool, demo, *, beam_kind='b'):
    output = subprocess.check_output([str(tool), '--prop-grip-demo', str(demo)], text=True)
    result = {}
    for line in output.splitlines():
        stamp, slot, held, eye, angles, *entities = line.split()
        props, beams = {}, {}
        for token in entities:
            kind, entity, values = token.split(',', 2)
            if kind == 'p':
                props[int(entity)] = vector(values)
            elif kind == beam_kind:
                beams[int(entity)] = vector(values)
        result[int(stamp)] = int(slot), int(held), vector(eye), vector(angles), props, beams
    return result


def angle_delta(end, start):
    return (end - start + 180) % 360 - 180


def forward(angles):
    pitch, yaw = map(math.radians, angles[:2])
    return math.cos(pitch)*math.cos(yaw), math.cos(pitch)*math.sin(yaw), -math.sin(pitch)


def compare_grip(tool, run):
    report = {}
    for holder, observer in (('Host', 'Late'), ('Late', 'Host')):
        metrics = {}
        target = contact = None
        for phase in ('pickup', 'turn', 'lookup', 'extend', 'retract', 'release'):
            demos = [next(run.glob(f'{name}-{holder.lower()}{phase}.dm_*')) for name in (holder, observer)]
            actor, peer = [frames(tool, demo) for demo in demos]
            common = sorted(actor.keys() & peer.keys())
            assert len(common) >= 5, (holder, phase, len(common))
            for stamp in common:
                slot, held, eye, view, props, beams = actor[stamp]
                other_slot, _, _, _, other_props, other_beams = peer[stamp]
                assert slot != other_slot
                if phase == 'release':
                    assert held == -1 and slot not in beams and slot not in other_beams
                    continue
                assert held >= 0 and held in props and slot in beams, (holder, phase, held, beams)
                assert props[held] == other_props[held] and beams[slot] == other_beams[slot]
                pose = props[held]
                beam_target, *endpoints = beams[slot]
                end, local = endpoints[:3], tuple(endpoints[3:])
                if target is None:
                    target, contact = held, local
                    assert math.dist(local[:2], (-23.25, -10)) < 1 and 25 < local[2] < 60, local
                    assert math.dist(pose[:3], (-550, -490, 18)) < 1, pose
                assert held == beam_target == target and local == contact
                assert abs(angle_delta(pose[3], 0)) < 1 and abs(angle_delta(pose[5], 0)) < 1, pose
                yaw = math.radians(pose[4])
                world = (pose[0]+math.cos(yaw)*local[0]-math.sin(yaw)*local[1],
                         pose[1]+math.sin(yaw)*local[0]+math.cos(yaw)*local[1], pose[2]+local[2])
                assert math.dist(world, end) < 2, (phase, world, end)
                distance = math.dist(eye, end)
                ray = tuple(e + d*distance for e, d in zip(eye, forward(view)))
                assert math.dist(ray, end) < 2, (phase, ray, end)
                metrics[phase] = dict(distance=distance, view_yaw=view[1], view_pitch=view[0],
                                      crate_yaw=pose[4], contact_height=end[2])
            if phase == 'release':
                metrics[phase] = {}
            metrics[phase]['shared_snapshots'] = len(common)
        pickup, turn, lookup, extend, retract = (metrics[key] for key in ('pickup', 'turn', 'lookup', 'extend', 'retract'))
        turn_angle = angle_delta(turn['view_yaw'], pickup['view_yaw'])
        assert turn_angle > 10 and abs(turn_angle - angle_delta(turn['crate_yaw'], pickup['crate_yaw'])) < 1
        assert angle_delta(lookup['view_pitch'], turn['view_pitch']) < -10
        assert lookup['contact_height'] > turn['contact_height'] + 20
        assert abs(angle_delta(lookup['crate_yaw'], turn['crate_yaw'])) < 1
        travel = extend['distance'] - lookup['distance']
        assert abs(travel - 48) < 2, (holder, 'two wheel-up ticks', travel)
        assert abs(retract['distance'] - lookup['distance']) < 2, (holder, 'wheel-down return', retract)
        report[holder] = dict(entity=target, local_contact=contact, phases=metrics)
    return dict(holders=report)
