"""Exercise blue gel on a two-sided Flatgrass wall in both multiplayer renderers."""
import json
import re
import time

from mp_listen_platforms import place


CONDITIONS = ('dry', 'blue', 'cleared')


def coat_and_run(client):
    client.do('ui_openmenu jarMPPause', 'ui_openmenu jar_probe_empty', 'togglemenu',
              'cmd jar_tool 14', 'cg_thirdPerson 0', 'cg_nopredict 0', 'cg_draw2D 0',
              'cg_drawGun 0', 'con_notifytime 0', 'cg_bobup 0', 'cg_bobpitch 0', 'cg_bobroll 0')
    eyes = {}
    for condition in CONDITIONS:
        # The lower hall's two-sided brick face is visible from the -X side.
        place(client, 96, 0, -484, 0)
        client.do('centerview')
        time.sleep(.5)
        if condition == 'blue':
            client.do('+attack', 'wait 7', '-attack')
            time.sleep(.8)
        elif condition == 'cleared':
            client.do('cmd jar_cleanup')
            time.sleep(.6)
        client.screenshot(condition + 'wall')

        # An oblique approach hits the wall inside the coat and isolates the
        # normal and tangent. The same unmodified input drives all three runs.
        place(client, 170, -70, -484, 20)
        client.do('centerview')
        time.sleep(.55)
        client.record(condition)
        start = len(client.text())
        client.do('+forward')
        try:
            for _ in range(4):
                client.do(*(['wait 3', 'viewpos'] * 16))
        finally:
            client.do('-forward')
        eyes[condition] = [int(x) for x in re.findall(
            r'(?:maps/)?gm_flatgrass(?:\.bsp)? \((-?\d+) -?\d+ -?\d+\)', client.text()[start:], re.I)]
        time.sleep(.25)
        client.do('stoprecord')
    return eyes


def exercise_gel_wall(mod, profile, run, stack, player, free_port):
    port = free_port()
    host = player('Host', mod, profile / 'host', run, port, 'devmap gm_flatgrass')
    stack.callback(host.close)
    host.ready()
    views = {host.name: coat_and_run(host)}
    # The host has already cleaned its coating. Move it out of the guest's
    # view and path before repeating the same controls over loopback UDP.
    place(host, -800, -800, 48, 0)
    guest = player('Late', mod, profile / 'guest', run, free_port(),
                   f'connect 127.0.0.1:{port}', renderer='rdjar-mp-rend2')
    stack.callback(guest.close)
    guest.ready()
    views[guest.name] = coat_and_run(guest)
    return views


def server_motion(frames):
    samples = [(stamp, *row[2:]) for stamp, frame in frames.items()
               for row in frame.values() if row[0] == 's']
    assert len(samples) >= 35, 'Missing authoritative movement samples'
    contact = next((i for i, p in enumerate(samples) if p[1] > 350), None)
    assert contact is not None, 'Player never reached the wall'
    near = [p for p in samples if samples[contact][0] - 100 <= p[0] <= samples[contact][0] + 400]
    # Retreat after a peak is a rebound. Y travel on level ground is preserved.
    retreat = max(p[1] - q[1] for p in near for q in near if p[0] <= q[0] <= p[0] + 180)
    return dict(max_x=max(p[1] for p in near), retreat=retreat,
                positive_wall_tangent=near[-1][2] - near[0][2],
                height_range=max(p[3] for p in near) - min(p[3] for p in near))


def verify_player(tool, run, name, eyes, read_demo):
    import numpy as np
    from PIL import Image

    metrics = {label: server_motion(read_demo(tool, next(run.glob(f'{name}-{label}.dm_*')), '--rider-demo'))
               for label in CONDITIONS}
    frames = {}
    for label in CONDITIONS:
        with Image.open(run / f'{name}-{label}wall.png') as image:
            width, height = image.size
            frames[label] = np.asarray(image.convert('RGB').crop(
                (width // 8, height // 8, 7 * width // 8, 7 * height // 8)), dtype=np.int16)
    dry, blue, cleared = (frames[label] for label in CONDITIONS)
    r, g, b = blue.transpose(2, 0, 1)
    colored = (b > r + 22) & (b > g + 12) & (np.abs(blue - dry).max(axis=2) > 25)
    changed = int(colored.sum())
    restored = float((np.abs(cleared - dry).max(axis=2)[colored] < 12).mean()) if changed else 0
    assert all(len(eyes[label]) >= 30 for label in CONDITIONS), name
    backoff = {label: int((np.maximum.accumulate(xs) - xs).max()) for label, xs in eyes.items()}
    report = dict(server_motion=metrics, blue_pixels=changed, restored_fraction=restored, camera_backoff=backoff,
                  camera_samples={k: len(v) for k, v in eyes.items()})
    assert all(m['positive_wall_tangent'] > 8 and m['height_range'] < 2 for m in metrics.values()), report
    assert all(metrics[label]['max_x'] > 367 and metrics[label]['retreat'] < 2 for label in ('dry', 'cleared')), report
    assert metrics['blue']['retreat'] > 8 and backoff['blue'] > 6, report
    assert max(backoff['dry'], backoff['cleared']) <= 2, report
    assert changed > 200 and restored > .9, report
    return report


def compare_gel_wall(tool, run, read_demo):
    views = json.loads((run / 'observations.json').read_text())
    return {name: verify_player(tool, run, name, views[name], read_demo) for name in ('Host', 'Late')}
