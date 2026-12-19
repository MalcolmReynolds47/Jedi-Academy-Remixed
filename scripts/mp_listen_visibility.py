"""Compare visible NPC-model props, a thermal pickup and two fired grenades on three clients."""
import json
import re
import struct
import subprocess
import time

from mp_listen_platforms import place, select_from_above
from mp_world_smoke import checksum, legacy_header, decode


# The stock Ghoul2 player models here are spawned as frozen props, not actors.
PROPS = {'jawa': (20263004, -132), 'reborn': (30741215, -44), 'gran': (31227347, 44)}
PICKUP = 73476153
SHOOTER = 86306646


def fixture(worlds):
    # Use the regular JRW18 layout so all clients see the same known poses.
    table = [(catalog, x, -3000, -484, 270, 16, 40, -24) for catalog, x in PROPS.values()]
    table.extend(((PICKUP, 132, -3000, -482, 270, 16, 40, -24),
                  (SHOOTER, 0, -3400, -460, 0, 16.828125, 21.90625, .0625)))
    out = legacy_header((worlds / 'visiblebase.0.jrw').read_bytes())
    struct.pack_into('<I', out, 0, 0x4957524a)
    struct.pack_into('<II', out, 12, len(table), 0)
    for catalog, x, y, z, yaw, r, h, bottom in table:
        node = bytearray(284)
        struct.pack_into('<6I19fI7fI', node, 0, catalog, 1, 0, 0, 0, 0, 80,
                         x, y, z, 0, yaw, 0, -r, -r, bottom, r, r, bottom+h, 0, 0, 0,
                         0, 0, 0, 0, 3000, 0, 0, 0, 0, 0, 1, 0)
        if catalog == SHOOTER:
            struct.pack_into('<I', node, 180, 1000)
        out.extend(node)
    out.extend(struct.pack('<I', checksum(out)))
    destination = worlds / 'rendercheck.0.jrw'
    destination.write_bytes(out)
    assert [n[0] for n in decode(destination)['nodes']] == [r[0] for r in table]


def eye(client):
    offset = len(client.text())
    client.do('viewpos')
    found = re.search(r'gm_flatgrass(?:\.bsp)? \((-?\d+) (-?\d+) (-?\d+)\)', client.text()[offset:], re.I)
    assert found, client.name
    return tuple(map(int, found.groups()))


def exercise_visibility(mod, profile, run, stack, player, free_port):
    port = free_port()

    def join(name, renderer):
        command = 'devmap gm_flatgrass' if name == 'Host' else f'connect 127.0.0.1:{port}'
        p = player(name, mod, profile/name, run, port if name == 'Host' else free_port(),
                   command, renderer=renderer, startup={'in_nograb': 1, 'cl_motd': 0})
        stack.callback(p.close)
        p.ready()
        p.do('ui_openmenu jarMPPause', 'ui_openmenu jar_probe_empty', 'togglemenu',
             'cl_paused 0', 'cg_draw2D 0', 'cg_drawGun 0', 'con_notifytime 0',
             'cmd jar_equip 73557060', 'cg_thirdPerson 0', 'cg_simpleItems 0',
             'cg_fov 90', 'cg_bobup 0', 'cg_bobpitch 0', 'cg_bobroll 0',
             'cg_shadows 0', 'cg_marks 0', 'r_dynamiclight 0', 'god', 'notarget',
             'com_maxfps 30', 'com_maxfpsUnfocused 30', 'centerview')
        assert 'SDL audio driver is "dummy"' in p.text()
        return p

    host = join('Host', 'rdjar-mp-vanilla')
    guest = join('Guest', 'rdjar-mp-vanilla')
    worlds = host.profile / 'jar/worlds'
    host.do('jar_world_save visiblebase')
    fixture(worlds)
    host.do('jar_world_load rendercheck')
    host.wait('Loaded rendercheck revision 1: 5 objects', 5)
    host.do('jar_world_save rendered')
    nodes = decode(worlds/'rendered.0.jrw')['nodes']
    assert {n[0] for n in nodes} == {SHOOTER, PICKUP, *[v[0] for v in PROPS.values()]}
    print('Two active clients received the five-object world', flush=True)
    late = join('Late', 'rdjar-mp-rend2')
    players = [host, guest, late]
    cameras = {}
    for p, x in zip(players, (146, 186, 226)):
        place(p, x, -3540, -480, 90)
        p.do('centerview')
        cameras[p.name] = {'firing': eye(p)}
    token = select_from_above(host, 0, -3400, -460, SHOOTER)
    host.do('developer 0')
    modes = {}
    for label in ('primary', 'alternate'):
        if label == 'alternate':
            host.do('cmd jar_property controller_shooter_alt ' + token, 'wait 12')
        # Verify the controller's native JAR_SHOOTER_ALT state before firing.
        host.do('jar_world_save vis' + label)
        file = worlds / ('vis' + label + '.0.jrw')
        saved = decode(file)
        assert saved['version'] == 18
        i, = [i for i, n in enumerate(saved['nodes']) if n[0] == SHOOTER]
        modes[label], = struct.unpack_from('<I', file.read_bytes(), 84 + 284*i + 188)
        assert modes[label] == int(label == 'alternate'), modes
        for p in players:
            p.screenshot(label+'dry')
            p.record(label)
        time.sleep(.5)
        host.do('timescale .2')
        markers = {}
        for p in players:
            shot = ['cmd jar_property activate '+token] if p == host else []
            for i in range(24):
                shot += ['wait 3', f'screenshot_png {label}{i:02}']
            markers[p] = p.queue(*shot)
        for p in players:
            p.wait(markers[p])
        host.do('timescale 1')
        time.sleep(.7)
        for p in players:
            p.do('stoprecord')
        time.sleep(4.5)
        print('Shot recorded by all three clients', label, flush=True)
    for p, x in zip(players, (-42, 0, 42)):
        place(p, x, -3240, -480, 90)
        p.do('centerview')
        cameras[p.name]['props'] = eye(p)
    for p in players:
        p.screenshot('visible')
    host.do('jar_world_clear')
    time.sleep(.9)
    for p in players:
        p.screenshot('empty')
        assert eye(p) == cameras[p.name]['props']
    print('Saved cameras', cameras, flush=True)
    return dict(cameras=cameras, modes=modes, objects={n[0]:n[7:10] for n in nodes})


def verify_visibility(reader, run):
    import numpy as np
    from PIL import Image

    observation = json.loads((run / 'observations.json').read_text())
    shots = {}
    props = {}
    for name, views in observation['cameras'].items():
        def image(label):
            with Image.open(run / (name + '-' + label + '.png')) as pic:
                assert pic.size == (800, 600)
                return np.asarray(pic.convert('RGB'), dtype=np.int16)

        x, y, z = views['props']
        visible = image('visible')
        clear = image('empty')
        changed = np.abs(visible-clear).max(axis=2) > 30
        props[name] = {}
        for model, (_, pos) in {**PROPS, 'thermal': (PICKUP, 132)}.items():
            u = round(400 + (pos-x)*400/(-3000-y))
            # Count the suspended pickup itself above the glowing base.
            top, bottom = (306, 365) if model == 'thermal' else (208, 438)
            region = changed[top:bottom, u-51:u+52]
            colors = visible[top:bottom, u-51:u+52][region]
            props[name][model] = dict(pixels=int(region.sum()), color_levels=len(np.unique(colors//8, axis=0)))
        print(name, 'props and pickup', props[name], flush=True)
        # Exclude the spinning background pickup from the side-on flight view.
        x, y, _ = views['firing']
        pickup = round(400 + 400*(132-x)/(-3000-y))
        shots[name] = {}
        for label in ('primary', 'alternate'):
            demo = next(run.glob(f'{name}-{label}.dm_*'))
            rows = subprocess.check_output([str(reader), '--actor-combat-demo', str(demo)], text=True)
            missiles = set()
            for line in rows.splitlines():
                for entry in line.split()[3:]:
                    kind, *fields = entry.split(',')
                    if kind == 'm' and int(fields[1]) == 12:
                        missiles.add(tuple(map(int, fields)))
            dry = image(label+'dry')
            trace = []
            for i in range(24):
                delta = np.abs(image(f'{label}{i:02}')-dry).max(axis=2)
                delta[286:381, pickup-35:pickup+35] = 0
                yy, xx = np.nonzero(delta[235:390, 100:700] > 38)
                if len(xx):
                    trace.append([i, len(xx), int(np.median(xx))+100, int(np.median(yy))+235,
                                  int(np.ptp(xx)), int(np.ptp(yy))])
            print(name, label, 'grenades', missiles, 'visible trace', trace[:3], trace[-3:], flush=True)
            shots[name][label] = dict(missiles=sorted(missiles), trace=trace)
    evidence = dict(models=props, grenades=shots)
    (run / 'visible-pixels.json').write_text(json.dumps(evidence,indent=2)+'\n')
    for name, models in props.items():
        for model, check in models.items():
            assert check['pixels'] > 140 and check['color_levels'] > 8, (name,model,check)
        for label, row in shots[name].items():
            # A bounce resets trajectory start time on the same missile.
            # Match the initial launch across clients and require one entity.
            launches = row['missiles']
            assert launches and len({m[0] for m in launches}) == 1
            assert launches[0] == shots['Host'][label]['missiles'][0]
            centers = [x for _, count, x, y, w, h in row['trace']
                       if 50 <= count <= 480 and 9 <= w <= 31 and 9 <= h <= 31]
            # A moving, grenade-sized silhouette must cross the lane in +X.
            assert len(centers) >= 3 and centers[-1]-centers[0] > 125, (name, label, row['trace'])
    return evidence
