"""Spawn and restore each legacy NPC on a graphical listen server."""
from contextlib import ExitStack
import json
import math
import subprocess
import time

from mp_listen_alerts import read_alert_demo
from mp_listen_platforms import place
from mp_world_smoke import decode


# Actor card IDs and camera distances on the open Flatgrass platform.
ACTORS = {
    'glider': (38948992, 170),
    'mark1': (41275459, 225),
    'mark2': (41275862, 150),
    'minemonster': (46305144, 115),
    'galak_mech': (38088277, 255),
}


def prepare(client):
    client.ready()
    client.do('ui_openmenu jarMPPause', 'ui_openmenu jar_probe_empty', 'togglemenu',
              'cmd jar_equip 73557060', 'cg_draw2D 0', 'cg_drawGun 0',
              'cg_thirdPerson 0', 'con_notifytime 0', 'cg_fov 90', 'cg_shadows 0')


def exercise_legacy_actors(mod, profile, run, stack, player, free_port):
    port = free_port()
    host = player('Host', mod, profile/'host', run, port, 'devmap gm_flatgrass')
    stack.callback(host.close)
    prepare(host)
    host.do('notarget', 'god', 'd_npcfreeze 1', 'g_doWarmup 0')
    worlds = host.profile/'jar/worlds'
    cases = {}
    for name, (catalog, distance) in ACTORS.items():
        place(host, -800, -500, 48, 0)
        host.do('centerview', f'cmd jar_spawn {catalog}')
        time.sleep(1)
        host.do(f'jar_world_save {name}')
        node, = decode(worlds/f'{name}.0.jrw')['nodes']
        assert node[0] == catalog and node[4] > 0, (name, node)
        host.do('jar_world_clear', f'jar_world_load {name}')
        host.wait(f'Loaded {name} revision 1: 1 objects')
        x, y, _ = node[7:10]
        with ExitStack() as visit:
            guest = player('Late'+name, mod, profile/name, run, free_port(),
                           f'connect 127.0.0.1:{port}', renderer='rdjar-mp-rend2')
            visit.callback(guest.close)
            prepare(guest)
            for client, offset in ((host, -45), (guest, 45)):
                yaw = math.degrees(math.atan2(-offset, -distance))
                place(client, x+distance, y+offset, 48, yaw)
                client.do('centerview')
                client.record(name+'view')
            time.sleep(.7)
            for client in (host, guest):
                client.screenshot(name+'present')
            host.do('jar_world_clear')
            time.sleep(.7)
            for client in (host, guest):
                client.screenshot(name+'empty')
                client.do('stoprecord')
            # Give the restored actor one living, visible target and record
            # any damage while neither player attacks.
            host.do(f'jar_world_load {name}')
            guest.do('give health', 'give armor')
            for client in (host, guest):
                client.record(name+'live')
            host.do('d_npcfreeze 0')
            time.sleep(18 if name == 'mark2' else 7)
            host.do('d_npcfreeze 1')
            for client in (host, guest):
                client.do('stoprecord')
            host.do('jar_world_clear')
            cases[name] = dict(catalog_id=node[0], saved_health=node[4], origin=node[7:10])
    return cases


def combat_effects(tool, path):
    rows = subprocess.check_output([str(tool), '--actor-combat-demo', str(path)], text=True)
    missiles = set()
    animations = set()
    postures = []
    for line in rows.splitlines():
        for entity in line.split()[3:]:
            kind, *fields = entity.split(',')
            if kind == 'm':
                missiles.add(tuple(fields))  # Entity slot, weapon and trajectory start time.
            elif kind == 'p' and (not postures or postures[-1] != fields[0]):
                postures.append(fields[0])
            elif kind == 'n':
                animations.add((int(fields[2]), int(fields[3])))
    return len(missiles), sorted(animations), postures


def compare_legacy_actors(tool, run, *, read_demo, roster):
    import numpy as np
    from PIL import Image

    report = {}
    for name in ACTORS:
        players = ('Host', 'Late'+name)
        def recording(who, phase):
            return next(run.glob(f'{who}-{name}{phase}.dm_*'))

        host, late = (read_demo(tool, recording(who, 'view')) for who in players)
        seen = cleared = 0
        for tick in sorted(host.keys() & late.keys()):
            actors = roster(host[tick])
            assert actors == roster(late[tick]) and len(actors) <= 1, (name, tick)
            if actors:
                assert cleared == 0
                seen += 1
            else:
                cleared += 1
        assert min(seen, cleared) >= 10, (name, seen, cleared)
        pixels = {}
        for who in players:
            crop = []
            for phase in ('present', 'empty'):
                with Image.open(run/f'{who}-{name}{phase}.png') as image:
                    w, h = image.size
                    box = (w//3, h//4, 2*w//3, 7*h//8)
                    crop.append(np.asarray(image.convert('RGB').crop(box), dtype=np.int16))
            pixels[who] = int((np.abs(crop[0]-crop[1]).max(axis=2) > 45).sum())
            assert pixels[who] > 200, (who, name, pixels[who])
        host, late = (read_alert_demo(tool, recording(who, 'live')) for who in players)
        common = sorted(host.keys() & late.keys())
        assert len(common) >= 40 and all(host[t].npc == late[t].npc for t in common), name
        assert all(not host[t].firing and not late[t].firing for t in common), name
        first = late[common[0]]
        armor_loss = first.armor - min(late[t].armor for t in common)
        travel = max(math.hypot(first.npc.x-late[t].npc.x, first.npc.y-late[t].npc.y) for t in common)
        effects = {who: combat_effects(tool, recording(who, 'live')) for who in players}
        missiles = {who: value[0] for who, value in effects.items()}
        if name == 'glider':
            assert not any(missiles.values()) and armor_loss == 0, (name, missiles, armor_loss)
        else:
            assert armor_loss > 0, (name, armor_loss, travel)
        if name == 'mark2':
            for shots, _, postures in effects.values():
                assert shots > 0 and postures[:2] == ['deploy', 'rise'], (name, shots, postures)
        report[name] = dict(missiles=missiles, postures={who: value[2] for who, value in effects.items()},
                            animations={who: value[1] for who, value in effects.items()},
                            shared_visible=seen, shared_cleared=cleared, rendered_pixels=pixels,
                            shared_live=len(common), armor_loss=armor_loss, displacement=travel,
                            firing_snapshots=sum(bool(late[t].npc.firing) for t in common))
    (run/'legacy-actor-measurements.json').write_text(json.dumps(report, indent=2)+'\n')
    return report
