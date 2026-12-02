"""Check Galak Mech combat using recordings from a multiplayer host and late joiner."""
import math
import time

from mp_listen_legacy_actors import prepare
from mp_listen_platforms import place
from mp_world_smoke import decode


def aim_at_generator(client):
    import numpy as np
    from PIL import Image

    client.do('centerview', 'cg_draw2D 0')
    for attempt in range(8):
        name = 'sight' + str(attempt)
        client.screenshot(name)
        with Image.open(client.profile/'screenshots'/f'{name}.png') as image:
            w, h = image.size
            pixels = np.asarray(image.convert('RGB'), dtype=np.int16)
        # Galak's red antenna is the highest red surface above his helmet.
        red, green, blue = pixels[h//4:2*h//3, w//2-12:w//2+13].transpose(2, 0, 1)
        ys, _ = np.where((red > 50) & (red > 2*green+15) & (red > blue+25))
        assert len(ys) > 2, name
        delta = h//2 - (h//4 + int(ys.min()) + 4)
        if abs(delta) <= 2:
            return
        key = 'lookup' if delta > 0 else 'lookdown'
        speed = math.degrees(math.atan2(abs(delta), w/2)) / .3
        client.do(f'cl_pitchspeed {speed:.3f}', '+'+key, 'wait 18', '-'+key)
    raise AssertionError('Could not align the sight with the visible generator')


def exercise_galak(mod, profile, run, stack, player, free_port):
    port = free_port()
    host = player('Host', mod, profile/'host', run, port, 'devmap gm_flatgrass')
    stack.callback(host.close)
    prepare(host)
    host.do('god', 'notarget', 'd_npcfreeze 1', 'g_npcspskill 2')
    place(host, -800, -500, 48, 0)
    host.do('centerview', 'cmd jar_spawn 38088277')
    time.sleep(1)
    host.do('jar_world_save mech')
    worlds = host.profile/'jar/worlds'
    node, = decode(worlds/'mech.0.jrw')['nodes']
    assert node[0] == 38088277 and node[4] > 0, node[:6]
    x, y, z = node[7:10]
    late = player('Late', mod, profile/'late', run, free_port(), f'connect 127.0.0.1:{port}',
                  renderer='rdjar-mp-rend2')
    stack.callback(late.close)
    prepare(late)
    late.do('god', 'notarget')
    # The observers see the front and side of the same mech.
    place(late, x+175, y-300, 48, math.degrees(math.atan2(300, -175)))
    place(host, x+320, y, 48, 180)
    for c in (host, late):
        c.do('centerview')
        c.record('mech')
        c.screenshot('initial')

    def fire(seconds):
        host.do('give ammo', '+attack')
        time.sleep(seconds)
        host.do('-attack')
        time.sleep(1.4)

    host.do('cmd jar_equip 70342423')
    time.sleep(.7)
    fire(7)
    host.do('d_npcfreeze 0')
    time.sleep(.4)
    host.do('d_npcfreeze 1')
    for c in (host, late):
        c.screenshot('depleted')
    host.do('jar_world_save depleted')
    depleted_save = decode(worlds/'depleted.0.jrw')
    depleted, = depleted_save['nodes']
    cooldown = depleted_save['galak_shields'][0]
    assert cooldown['armor'] == 0 and 0 < cooldown['remaining_ms'] <= 5000, cooldown
    host.do('d_npcfreeze 0')
    time.sleep(5.6)
    host.do('d_npcfreeze 1')
    for c in (host, late):
        c.screenshot('regenerated')
    fire(7)
    host.do('d_npcfreeze 0')
    time.sleep(.4)
    host.do('d_npcfreeze 1', 'cmd jar_equip 67539150')
    # The antenna rises above the helmet. Level the sight on the exposed mast.
    place(host, x+155, y, 48, 180)
    aim_at_generator(host)
    host.do('cg_drawCrosshair 3','cg_draw2D 1')
    host.screenshot('aim')
    fire(2)
    host.do('cg_draw2D 0', 'jar_world_save hit')
    hit_save = decode(worlds/'hit.0.jrw')
    hit, = hit_save['nodes']
    broken = hit_save['galak_shields'][0]
    assert broken['damage'] == 26 and broken['armor'] == broken['remaining_ms'] == 0, broken
    for c in (host, late):
        c.screenshot('antenna')
    place(host, x+340, y, 48, 180)
    host.do('cmd jar_equip 73557060', 'notarget', 'd_npcfreeze 0')
    cameras = (host, late)
    sequence = []
    for i in range(66):
        sequence.extend((f'screenshot_png battle{i:02d}', 'wait 12'))
    markers = [c.queue('cl_shownet 3', *sequence, 'cl_shownet 0') for c in cameras]
    for c, marker in zip(cameras, markers):
        c.wait(marker, 60)
    host.do('notarget', 'd_npcfreeze 1', 'jar_world_clear', 'jar_world_load hit')
    time.sleep(1)
    for c in cameras:
        c.screenshot('restored')
        c.do('stoprecord')
    host.do('jar_world_save restored')
    restored = decode(worlds/'restored.0.jrw')
    assert restored['galak_shields'][0] == broken and restored['nodes'][0][4] == hit[4]

    # A fresh connection gets the broken generator directly in its first gamestate.
    join = player('Rejoin', mod, profile/'rejoin', run, free_port(), f'connect 127.0.0.1:{port}',
                  renderer='rdjar-mp-rend2')
    stack.callback(join.close)
    prepare(join)
    join.do('god', 'notarget')
    place(join, x+175, y+300, 48, math.degrees(math.atan2(-300, -175)))
    observers = (host, late, join)
    for c in observers:
        c.record('broken')
    host.do('d_npcfreeze 0')
    time.sleep(11)
    for c in observers:
        c.screenshot('afterrecharge')
        c.do('stoprecord')
        c.record('cooldown')

    # Restore an earlier, intact but depleted generator and measure its first recharge.
    host.do('jar_world_clear', 'jar_world_load depleted')
    time.sleep(cooldown['remaining_ms']/1000 + 1.5)
    for c in observers:
        c.do('stoprecord')
    host.do('jar_world_save recharged')
    recovered = decode(worlds/'recharged.0.jrw')['galak_shields'][0]
    assert recovered == dict(armor=500, damage=0, recharges=1, remaining_ms=0), recovered
    host.do('d_npcfreeze 1', 'jar_world_clear', 'jar_world_load hit')
    time.sleep(1)
    place(host, x+155, y, 48, 180)
    host.do('centerview', 'cmd jar_tool 3')
    time.sleep(.6)
    marker = len(host.text())
    host.do('+altattack', 'wait 6', '-altattack')
    time.sleep(.35)
    assert 'Copied 1 objects' in host.text()[marker:], 'Duplicator did not copy the mech'
    place(host, x+155, y+160, 48, 180)
    host.do('centerview', 'cl_pitchspeed 100', '+lookdown', 'wait 24', '-lookdown')
    host.do('+attack', 'wait 6', '-attack')
    time.sleep(1)
    host.do('jar_world_save duplicated')
    copies = decode(worlds/'duplicated.0.jrw')
    assert len(copies['nodes']) == 2 and copies['galak_shields'] == {0: broken, 1: broken}
    assert all(n[0] == 38088277 and n[4] == hit[4] for n in copies['nodes'])
    assert math.dist(copies['nodes'][0][7:10], copies['nodes'][1][7:10]) > 80
    return dict(origin=node[7:10], health_after_depletion=depleted[4], health_after_antenna=hit[4],
                destroyed=broken, restored=restored['galak_shields'][0], depleted=cooldown, recharged=recovered,
                duplicated=copies['galak_shields'][1])


def visible_shield(run, who):
    """Compare the same fixed camera while the shield is up, depleted, and recharged."""
    from PIL import Image
    import numpy as np

    images = []
    for phase in ('initial', 'depleted', 'regenerated'):
        with Image.open(run / f'{who}-{phase}.png') as image:
            images.append(np.asarray(image.convert('RGB'), dtype=np.int16))
    height, width = images[0].shape[:2]
    y, x = np.ogrid[:height, :width]
    # Sample both sides of the bubble, outside the mech and the horizon line.
    dx, dy = abs(x - width//2), y - height//2
    sides = (dx > .04*width) & (dx < .11*width) & (dy > -.097*height) & (dy < .107*height) & (abs(dy) > .01*height)
    counts = []
    for active in (images[0], images[2]):
        brightened = (active - images[1]).mean(axis=2) > 10
        counts.append(int((brightened & sides).sum()))
    assert min(counts) > sides.sum() * .08, (who, counts, 'shield missing outside mech')
    return dict(initial_pixels=counts[0], regenerated_pixels=counts[1], sampled_pixels=int(sides.sum()))


def recorded_states(tool, run, who, name):
    import subprocess
    demo, = run.glob(f'{who}-{name}.dm_*')
    rows = subprocess.check_output([str(tool), '--actor-combat-demo', str(demo)], text=True)
    states = {}
    transitions = []
    for line in rows.splitlines():
        fields = line.split()
        for field in fields[3:]:
            if field.startswith('g,'):
                on, off, sound, sequence = map(int, field.split(',')[1:])
                tick = int(fields[0])
                states[tick] = (on, off, sound)
                if not transitions or on != transitions[-1][1]:
                    transitions.append((tick, on, off))
    return states, transitions


def compare_galak(tool, run):
    import json
    changes = {}
    recordings = {}
    shield, cap, charge, firing = 1 << 14, 1 << 8, 1 << 30, 1 << 31
    expected = [shield, 0, shield, 0, cap, cap | charge, cap | firing, cap]
    for who in ('Host', 'Late'):
        states, transitions = recorded_states(tool, run, who, 'mech')
        assert [on for _, on, _ in transitions[:len(expected)]] == expected, (who, transitions)
        regeneration_ms = transitions[2][0] - transitions[1][0]
        assert 4800 <= regeneration_ms <= 5700, (who, regeneration_ms)
        assert transitions[4][2] & (1 << 7), (who, 'antenna still visible')
        assert transitions[-1][1] == cap and transitions[-1][2] & (1 << 7), (who, 'generator repaired on reload', transitions[-1])
        changes[who] = transitions
        recordings[who] = states
    common = recordings['Host'].keys() & recordings['Late'].keys()
    assert len(common) > 100
    for tick in common:
        assert recordings['Host'][tick] == recordings['Late'][tick], tick
    observed = json.loads((run/'observations.json').read_text())
    expected_ms = observed['depleted']['remaining_ms']
    broken_states = []
    recharge_ms = {}
    for who in ('Host', 'Late', 'Rejoin'):
        states, _ = recorded_states(tool, run, who, 'broken')
        assert max(states) - min(states) >= 10000
        assert all(on & cap and not on & shield and off & (1 << 7) for on, off, _ in states.values()), who
        broken_states.append(states)
        states, _ = recorded_states(tool, run, who, 'cooldown')
        down = next(t for t, (on, off, _) in states.items() if on == 0 and off & shield)
        up = next(t for t, (on, _, _) in states.items() if t > down and on == shield)
        recharge_ms[who] = up - down
        assert abs(recharge_ms[who] - expected_ms) <= 300, (who, recharge_ms[who], expected_ms)
    common_broken = set.intersection(*(set(states) for states in broken_states))
    assert len(common_broken) >= 100
    for tick in common_broken:
        assert len({states[tick] for states in broken_states}) == 1, tick
    pixels = {who: visible_shield(run, who) for who in recordings}
    return dict(phases_by_camera=changes, shared_snapshots=len(common), shield_pixels=pixels,
                restored_shared_snapshots=len(common_broken), restored_recharge_ms=recharge_ms)
