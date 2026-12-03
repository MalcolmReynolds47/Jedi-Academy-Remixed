"""Verify harmless native actor freezes with the packaged multiplayer Physgun."""
import json
import math
import time

from mp_listen_context_players import (
    join_context_players, WM_LBUTTONDOWN, WM_LBUTTONUP, WM_RBUTTONDOWN, WM_RBUTTONUP,
)
from mp_listen_freeze import button, click, sample
from mp_listen_platforms import place
from mp_listen_throws import player_grip_frames, throw_track
from mp_world_smoke import decode


def exercise_actor_freeze(mod, profile, run, stack, player, free_port):
    host, host_window, guest, guest_window = join_context_players(
        mod, profile, run, stack, player, free_port, map_name='gm_flatgrass')
    worlds = host.profile / 'jar/worlds'
    states = {}

    def npc_state(slot, frozen):
        host.do('jar_world_save ' + slot)
        node, = decode(worlds / (slot + '.0.jrw'))['nodes']
        assert node[0] == 3001 and node[1] == frozen and node[4] > 0, (slot, node[:10])
        states[slot] = dict(health=node[4], position=node[7:10], yaw=node[11])

    def lift(label, holder, window):
        button(window, WM_LBUTTONDOWN, 1)
        holder.do('+lookup', 'wait 23', '-lookup')
        sample(label + 'lift', host, guest)
        button(window, WM_RBUTTONDOWN, 3)
        button(window, WM_RBUTTONUP, 1)
        sample(label + 'latched', host, guest)
        button(window, WM_LBUTTONUP, 0)

    for client in (host, guest):
        client.do('notarget', 'cmd jar_equip 73557060', 'cl_pitchspeed 80')
    host.do('jar_world_clear', 'jar_playerTools 1')
    place(host, 0, -450, 48, 90)
    place(guest, -200, 0, 48, 0)
    guest.do('centerview', '+lookdown', 'wait 16', '-lookdown', 'cmd jar_spawn 3001')
    time.sleep(1.8)
    npc_state('baseline', 0)
    x, y, _ = states['baseline']['position']
    place(guest, x-190, y, 48, 0)
    guest.do('centerview')
    lift('npc', guest, guest_window)
    npc_state('suspended', 1)
    sample('npcfrozen', host, guest)
    sample('npcrelease', host, guest, action=lambda: click(guest_window, True))
    npc_state('landed', 0)

    # Reload the actual frozen world. The new entity has no original controller.
    host.do('jar_world_clear', 'jar_world_load suspended')
    time.sleep(1.5)
    npc_state('restored', 1)
    sample('npcrestored', host, guest)
    sample('npcreleaseagain', host, guest, action=lambda: click(guest_window, True))
    npc_state('landedagain', 0)
    # Give the thawed trooper a live target directly in front of it.
    x, y, z = states['landedagain']['position']
    yaw = states['landedagain']['yaw']
    angle = math.radians(yaw)
    place(host, x+170*math.cos(angle), y+170*math.sin(angle), z+24, yaw+180)
    host.do('god')

    def engage():
        host.do('notarget')
        time.sleep(6)

    sample('npccombat', host, guest, action=engage)
    host.do('jar_world_clear', 'god')

    def aim_at_guest():
        place(guest, 0, 0, 48, 90)
        place(host, -180, 0, 48, 0)
        host.do('centerview')
        guest.do('give health 83')

    def walk():
        guest.do('+forward', 'wait 35', '-forward')

    def release(name):
        if name == 'optout':
            guest.do('cmd jar_allowTools 0')
        elif name == 'policy':
            host.do('jar_playerTools 0')
        else:
            click(host_window, True)
        time.sleep(.6)
        walk()

    for name in ('player', 'optout', 'policy'):
        guest.do('cmd jar_allowTools 1')
        aim_at_guest()
        sample(name + 'base', host, guest)
        lift(name, host, host_window)
        sample(name + 'frozen', host, guest, action=walk)
        sample(name + 'release', host, guest, action=lambda: release(name))
        if name in ('optout', 'policy'):
            aim_at_guest()
            button(host_window, WM_LBUTTONDOWN, 1)
            sample(name + 'denied', host, guest)
            button(host_window, WM_LBUTTONUP, 0)
    return dict(map='gm_flatgrass', npc=states)


def compare_actor_freeze(tool, run):
    states = json.loads((run / 'observations.json').read_text())['npc']
    records = {}
    counts = {}

    def read(label, decoder):
        host, guest = (decoder(tool, next(run.glob(f'{peer}-{label}.dm_*'))) for peer in ('Host', 'Late'))
        times = sorted(host.keys() & guest.keys())
        assert len(times) >= 8, (label, len(times))
        counts[label] = len(times)
        return [(host[t], guest[t]) for t in times]

    for slot in ('suspended', 'restored', 'landed', 'landedagain'):
        assert states[slot]['health'] == states['baseline']['health'], (slot, states)
    suspended = states['suspended']['position']
    assert suspended[2] > states['baseline']['position'][2] + 25
    assert math.dist(suspended, states['restored']['position']) < 1, states
    for label in ('npclift', 'npclatched', 'npcfrozen', 'npcrelease', 'npcrestored', 'npcreleaseagain', 'npccombat'):
        rows = read(label, throw_track)
        for host, guest in rows:
            assert host[0] == -1 and host[1:] == guest[1:], (label, host, guest)
            if label == 'npclift':
                assert guest[0] == guest[1] and guest[3]
            else:
                assert guest[0] == -1
            if label in ('npclatched', 'npcfrozen', 'npcrestored'):
                assert guest[3] and math.dist(suspended, guest[5]) < 1, (label, guest)
        if label in ('npcrelease', 'npcreleaseagain'):
            final = rows[-1][1]
            assert rows[0][1][3] and final[2] and not final[3] and suspended[2]-final[5][2] > 25, (label, final)
        if label == 'npccombat':
            assert any(guest[4] & (1 << 9) for _, guest in rows), 'Released NPC did not resume firing'
    records['npc'] = dict(health=states['baseline']['health'], rise=suspended[2]-states['baseline']['position'][2],
                          restore_drift=math.dist(suspended, states['restored']['position']), fired_after_thaw=True)

    for name in ('player', 'optout', 'policy'):
        origin = parked = None
        for phase in ('base', 'lift', 'latched', 'frozen', 'release'):
            rows = read(name+phase, player_grip_frames)
            for host, guest in rows:
                slot, held, health, frozen, poses = guest
                assert slot != host[0] and held == -1 and health == 83, (name, phase, guest)
                posed, position = poses[slot]
                remote_pose, remote = host[4][slot]
                assert remote_pose == posed and math.dist(position, remote) < 2, (name, phase, position, remote)
                if phase == 'base':
                    origin = position
                    assert not frozen and not posed
                elif phase == 'lift':
                    assert host[1] == slot and frozen and posed and position[2]-origin[2] > 25
                elif phase in ('latched', 'frozen'):
                    parked = parked or position
                    assert host[1] == -1 and frozen and posed and math.dist(parked, position) < 1
            if phase == 'release':
                final = rows[-1][1]
                posed, position = final[4][final[0]]
                assert rows[0][1][3] and not final[3] and not posed and rows[-1][0][1] == -1
                travel = math.dist(parked[:2], position[:2])
                assert travel > 40 and parked[2]-position[2] > 25, (name, parked, position)
                records[name] = dict(health=final[2], rise=parked[2]-origin[2], walked_after_release=travel)
        if name in ('optout', 'policy'):
            for host, guest in read(name+'denied', player_grip_frames):
                posed, position = guest[4][guest[0]]
                assert host[1] == -1 and not posed and not guest[3] and guest[2] == 83
                assert math.dist(position, origin) < 2
            records[name]['fresh_grab_denied'] = True
    return dict(actors=records, shared_snapshots=counts)
