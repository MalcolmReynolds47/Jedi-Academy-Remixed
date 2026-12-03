"""Exercise the shipped mouse bindings against frozen and floating multiplayer props."""
import json
import math
import re
import time

from mp_listen_context_players import (
    ContextWindow, WM_LBUTTONDOWN, WM_LBUTTONUP, WM_RBUTTONDOWN, WM_RBUTTONUP,
)
from mp_listen_platforms import place
from mp_listen_prop_grip import frames, write_grip_scene
from mp_world_smoke import decode


def exercise_freeze(mod, profile, run, stack, player, free_port):
    port = free_port()

    def join(name, host=False):
        client = player(name, mod, profile / name, run, port if host else free_port(),
                        'devmap gm_flatgrass' if host else f'connect 127.0.0.1:{port}',
                        renderer='rdjar-mp-vanilla' if host else 'rdjar-mp-rend2', startup={'in_nograb': 1})
        stack.callback(client.close)
        client.ready()
        client.do('ui_openmenu jarMPPause', 'ui_openmenu jar_probe_empty', 'togglemenu',
                  'exec jar-mp-controls.cfg', 'bind F8 "execq watch.cfg"', 'cg_thirdPerson 0')
        offset = len(client.text())
        client.do('bind MOUSE1', 'bind MOUSE2')
        bindings = re.sub(r'\^[0-9]', '', client.text()[offset:])
        assert 'MOUSE1 = "+attack"' in bindings and 'MOUSE2 = "+altattack"' in bindings, bindings
        return client, ContextWindow(client)

    host, host_window = join('Host', host=True)
    worlds = host.profile / 'jar/worlds'
    states = {}

    def save(label, frozen, weightless):
        host.do('jar_world_save ' + label)
        node, = decode(worlds / (label + '.0.jrw'))['nodes']
        assert node[0] == 24888884 and (node[1], node[3]) == (frozen, weightless), (label, node[:10])
        states[label] = dict(frozen=node[1], no_gravity=node[3], position=node[7:10])

    def load_scene():
        offset = len(host.text())
        host.do('jar_world_clear', 'jar_world_load grip')
        assert 'Loaded grip revision 1: 1 objects' in host.text()[offset:]

    def sample(label, *clients, action=None):
        for client in clients:
            client.record(label)
        if action:
            action()
        time.sleep(1.2)
        for client in clients:
            client.do('stoprecord')

    def button(window, message, held_buttons):
        window.dispatch_binding(lambda: window.post(message, held_buttons, 400 | 300 << 16))
        time.sleep(.35)

    def click(window, right):
        button(window, WM_RBUTTONDOWN if right else WM_LBUTTONDOWN, 2 if right else 1)
        button(window, WM_RBUTTONUP if right else WM_LBUTTONUP, 0)

    place(host, -750, -500, 48, 0)
    host.do('jar_world_clear', 'jar_world_save seed', 'cmd jar_equip 73557060', 'centerview', 'cl_pitchspeed 80')
    write_grip_scene(worlds, loose=True)
    load_scene()
    host.do('wait 45')
    button(host_window, WM_LBUTTONDOWN, 1)
    host.do('+lookup', 'wait 26', '-lookup')
    sample('lift', host)
    button(host_window, WM_RBUTTONDOWN, 3)
    save('bothdown', 1, 0)
    button(host_window, WM_RBUTTONUP, 1)
    sample('leftdown', host)
    button(host_window, WM_LBUTTONUP, 0)

    # The second renderer connects only after the host freezes the airborne crate.
    guest, guest_window = join('Late')
    place(guest, -750, -900, 48, 60)
    sample('joined', host, guest)
    save('joined', 1, 0)
    sample('thaw', host, guest, action=lambda: click(host_window, True))
    save('landed', 0, 0)

    # The guest exercises both Toolgun modes against a gravity-disabled prop.
    # Its journal flags distinguish ordinary Freeze release from enabling gravity.
    place(host, -750, -1100, 48, 60)
    place(guest, -750, -500, 48, 0)
    guest.do('centerview', 'weaponclean 20', 'wait 50', 'cmd jar_tool 0')
    write_grip_scene(worlds, position=(-550., -490., 38.), loose=True, no_gravity=True)
    load_scene()
    save('floating', 0, 1)
    host.do('jar_worldEditing 0', 'wait 15')
    offset = len(guest.text())
    sample('protected', host, guest, action=lambda: click(guest_window, False))
    guest_window.wait_text(offset, 'Select an editable sandbox object.')
    save('protected', 0, 1)
    host.do('jar_worldEditing 1', 'wait 15')
    for label, right, frozen, weightless in (
            ('toolhold', False, 1, 1), ('toolrelease', True, 0, 1),
            ('gravityhold', True, 1, 1), ('gravitydrop', False, 0, 0)):
        if label == 'gravityhold':
            guest.do('cmd jar_tool 9', 'wait 35')
        sample(label, host, guest, action=lambda: click(guest_window, right))
        save(label, frozen, weightless)
    return dict(map='gm_flatgrass', states=states)


def compare_freeze(tool, run):
    states = json.loads((run / 'observations.json').read_text())['states']
    counts = {}
    entity = None
    for label in ('lift', 'leftdown', 'joined', 'thaw', 'protected', 'toolhold', 'toolrelease', 'gravityhold', 'gravitydrop'):
        actor = frames(tool, next(run.glob(f'Host-{label}.dm_*')))
        peer = None if label in ('lift', 'leftdown') else frames(tool, next(run.glob(f'Late-{label}.dm_*')))
        stamps = sorted(actor if peer is None else actor.keys() & peer.keys())
        assert len(stamps) >= 8, (label, len(stamps))
        heights = []
        for stamp in stamps:
            slot, held, _, _, props, beams = actor[stamp]
            assert len(props) == 1, (label, stamp, props)
            prop, pose = next(iter(props.items()))
            if entity is None:
                entity = prop
            if label == 'lift':
                assert entity == prop
                assert held == prop and beams[slot][0] == prop and pose[2] >= 35, (label, held, pose)
            else:
                assert held == -1 and slot not in beams, (label, held, beams)
            if label in ('leftdown', 'joined', 'thaw'):
                assert prop == entity, (label, prop, entity)
            if label in ('leftdown', 'joined'):
                assert math.dist(pose[:3], states['bothdown']['position']) < 1, (label, pose)
            if peer is not None:
                other_slot, other_held, _, _, other_props, other_beams = peer[stamp]
                assert other_slot != slot and other_held == -1 and other_props == props
                assert slot not in other_beams
            heights.append(pose[2])
        if label in ('thaw', 'gravitydrop'):
            assert heights[0] - heights[-1] > 30 and len(set(heights)) >= 4, (label, heights)
            resting = states['landed' if label == 'thaw' else label]['position'][2]
            assert max(abs(height - resting) for height in heights[-6:]) < 1
        if label in ('protected', 'toolhold', 'toolrelease', 'gravityhold'):
            assert max(abs(z - states['floating']['position'][2]) for z in heights) < 1
        counts[label] = len(stamps)
    return dict(snapshots=counts, freeze_height=states['bothdown']['position'][2],
                physgun_landing=states['landed']['position'][2], gravity_landing=states['gravitydrop']['position'][2])
