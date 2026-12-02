"""Exercise the Nulldriver NPC card with real menu input and a listen server."""
import math
import shutil
import subprocess
import time

from mp_listen_physgun_turn import EVENT, KEY, MOUSE
from mp_listen_platforms import place
from mp_world_smoke import decode


NULLDRIVER = 39294170
MOUSE1, ESCAPE = 141, 27       # codemp/client/keycodes.h


def menu_journal(path):
    events = list(EVENT.iter_unpack(path.read_bytes()))
    assert events and all(kind == size == 0 for _, kind, _, _, size, _ in events)
    end = events[-1][0]
    start = end - 9500
    actions = []

    def event(offset, kind, first=0, second=0, payload=b''):
        actions.append((start+offset, kind, first, second, payload))

    def click(offset, x, y):
        event(offset, MOUSE, -1500, -1500)
        event(offset+80, MOUSE, x, y)
        event(offset+160, KEY, MOUSE1, 1)
        event(offset+220, KEY, MOUSE1, 0)

    def command(offset, value):
        event(offset, 5, payload=value.encode('ascii')+b'\0')

    event(0, KEY, ord('Q'), 1)
    click(300, 72, 89)             # NPCs
    click(650, 70, 118)            # Search
    for i, char in enumerate('nulldriver'):
        event(1000+i*40, 2, ord(char))
    command(1650, 'screenshot_png card')
    click(2000, 64, 157)
    event(2500, KEY, ord('Q'), 0)
    event(2620, KEY, ESCAPE, 1)       # Close the menu pinned by text entry.
    event(2680, KEY, ESCAPE, 0)
    event(3850, KEY, ord('Z'), 1)
    event(3950, KEY, ord('Z'), 0)
    event(5300, KEY, ord('Q'), 1)
    click(5650, 64, 157)           # Same search and card after Undo.
    event(6050, KEY, ord('Q'), 0)
    command(7100, 'screenshot_png spawned')
    command(9000, 'quit')
    output = bytearray()
    index = 0
    for frame in events:
        while index < len(actions) and actions[index][0] <= frame[0]:
            stamp, kind, first, second, payload = actions[index]
            output.extend(EVENT.pack(stamp, kind, first, second, len(payload), 0))
            output.extend(payload)
            index += 1
        output.extend(EVENT.pack(*frame))
    assert index == len(actions)
    return output


def exercise_nulldriver(mod, profile, run, stack, player, free_port):
    port = free_port()
    host = player('Host', mod, profile/'host', run, port, 'devmap gm_flatgrass')
    stack.callback(host.close)
    host.ready()
    host.do('developer 1', 'con_notifytime 0', 'ui_openmenu jarMPPause',
            'ui_openmenu jar_probe_empty', 'togglemenu')
    place(host, -850, -700, 48, 45)
    worlds = host.profile/'jar/worlds'
    entry = '\n'.join((f'connect 127.0.0.1:{port}', 'wait 1100', 'ui_openmenu jarMPPause',
                       'ui_openmenu jar_probe_empty', 'togglemenu', 'noclip',
                       'setviewpos -800 -500 48 0', 'wait 160', 'noclip', 'centerview',
                       'exec jar-mp-controls.cfg', 'cmd jar_equip 73557060', 'cg_draw2D 1', 'developer 1', 'con_notifytime 0',
                       'record menu', 'vstr jar_menu_capture_end'))

    def play(name, mode):
        tail = 'wait 1500; quit' if mode == 1 else 'echo Replaying NPC menu input'
        client = player(name, mod, profile/name, run, free_port(), entry, poll_commands=False,
                        startup={'journal': mode, 'jar_menu_capture_end': tail})
        try:
            assert client.process.wait(timeout=110) == 0, name
        except subprocess.TimeoutExpired:
            client.process.terminate()
            client.process.wait(timeout=10)
            raise
        finally:
            client.close()
        return client.profile

    capture = play('Baseline', 1)
    (mod/'journal.dat').write_bytes(menu_journal(capture/'journal.dat'))
    shutil.copyfile(capture/'journaldata.dat', mod/'journaldata.dat')
    host.record('menu')
    play('Driver', 2)
    host.do('stoprecord', 'jar_world_save card')
    node, = decode(worlds/'card.0.jrw')['nodes']
    assert node[0] == NULLDRIVER and node[4] > 0, node
    host.do('jar_world_clear', 'jar_world_load card')
    time.sleep(1)
    host.do('jar_world_save restored')
    restored, = decode(worlds/'restored.0.jrw')['nodes']
    assert restored[0] == node[0] and restored[4] == node[4], restored
    late = player('Late', mod, profile/'late', run, free_port(), f'connect 127.0.0.1:{port}')
    stack.callback(late.close)
    late.ready()
    late.do('ui_openmenu jarMPPause', 'ui_openmenu jar_probe_empty', 'togglemenu')
    x, y, _ = restored[7:10]
    for client, dy in ((host, -38), (late, 38)):
        place(client, x-155, y+dy, 48, math.degrees(math.atan2(-dy, 155)))
        client.do('centerview', 'cg_draw2D 0', 'cg_drawGun 0', 'con_notifytime 0')
        client.record('restore')
    time.sleep(1)
    for client in (host, late):
        client.screenshot('present')
    host.do('jar_world_clear')
    time.sleep(1)
    for client in (host, late):
        client.screenshot('cleared')
        client.do('stoprecord')
    return dict(map='gm_flatgrass', catalog_id=node[0], saved_health=node[4],
                restored_health=restored[4], restored_origin=restored[7:10])


def compare_nulldriver(tool, run, *, read_demo, roster):
    def recording(name):
        return read_demo(tool, next(run.glob(name+'.dm_*')))

    commands = (run/'Host-console.log').read_text(encoding='utf-8', errors='replace')
    assert commands.count(f': jar_spawn {NULLDRIVER}\n') == 2
    host = recording('Host-menu')
    driver = recording('Driver-menu')
    states = []
    for tick in sorted(driver.keys() & host.keys()):
        actors = roster(driver[tick])
        assert actors == roster(host[tick]) and len(actors) <= 1
        if not states or states[-1] != bool(actors):
            states.append(bool(actors))
    assert states == [False, True, False, True], states
    host, late = recording('Host-restore'), recording('Late-restore')
    visible = cleared = 0
    for tick in sorted(host.keys() & late.keys()):
        actors = roster(host[tick])
        assert actors == roster(late[tick])
        if actors:
            assert len(actors) == 1 and cleared == 0
            visible += 1
        else:
            cleared += 1
    assert min(visible, cleared) >= 10, (visible, cleared)
    # Both cameras face the saved origin. Compare the NPC's upper body with
    # the same patch of empty floor after clearing the single saved actor.
    import numpy as np
    from PIL import Image

    silhouette = {}
    for name in ('Host', 'Late'):
        samples = []
        for phase in ('present', 'cleared'):
            with Image.open(run/f'{name}-{phase}.png') as image:
                w, h = image.size
                box = (int(.475*w), int(.54*h), int(.525*w), int(.64*h))
                samples.append(np.asarray(image.convert('RGB').crop(box), dtype=np.int16))
        difference = np.abs(samples[0] - samples[1]).max(axis=2)
        silhouette[name] = float((difference > 40).mean())
        assert silhouette[name] > .25, (name, silhouette)
    return dict(menu_actor_present=states, restored_shared_snapshots=visible,
                cleared_shared_snapshots=cleared, silhouette_changed_fraction=silhouette)
