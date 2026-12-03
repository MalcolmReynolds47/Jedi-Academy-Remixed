"""Exercise the multiplayer Unlink and Remove Toolgun modes with both mouse buttons."""
import json
import re
import struct
import time
from collections import Counter

from mp_listen_context_players import join_context_players
from mp_listen_freeze import sample
from mp_listen_platforms import place, select_from_above
from mp_listen_prop_grip import frames
from mp_listen_respawn import settings
from mp_world_smoke import checksum, decode

DISTANCE, PRINT, CRATE, TROOPER = 89037917, 87615608, 24888884, 3001
SOURCE_Y, FIRST_Y, SECOND_Y = -500, -280, -60
X = -550


def node_stride(data, world):
    # This scene has no section or movement trailers; stock NPC state can
    # select a newer journal revision without changing the controller prefix.
    assert world['version'] >= 18 and not world['movement'] and not world['galak_shields']
    size, remainder = divmod(len(data) - 88 - 172 * len(world['ropes']), len(world['nodes']))
    assert not remainder and size >= 284, (world['version'], size, remainder)
    return size


def arrange(seed, output):
    # Use the game's actual spawn records, including its two grouped feedback markers.
    # Position them in separate aim lanes and wire the two optional distance inputs.
    world = decode(seed)
    nodes = world['nodes']
    assert Counter(n[0] for n in nodes) == {DISTANCE: 1, PRINT: 2, CRATE: 2, TROOPER: 1}
    data = bytearray(seed.read_bytes())
    stride = node_stride(data, world)
    locations = {DISTANCE: [(X, SOURCE_Y, 49)], PRINT: [(X+70, SOURCE_Y-55, 65), (X+70, SOURCE_Y+55, 65)],
                 CRATE: [(X, FIRST_Y, 2), (X, SECOND_Y, 2)], TROOPER: [(X, 200, 26)]}
    source, = [i for i, node in enumerate(nodes) if node[0] == DISTANCE]
    for i, node in enumerate(nodes):
        offset = 84 + stride * i
        struct.pack_into('<3f', data, offset+28, *locations[node[0]].pop(0))
        if node[0] == CRATE:
            struct.pack_into('<I', data, offset+4, 1)
    reference = next(i+1 for i, node in enumerate(nodes) if node[0] == CRATE)
    subject = next(i+1 for i, node in enumerate(nodes) if node[0] == TROOPER)
    struct.pack_into('<2i', data, 84+stride*source+164, reference, subject)
    struct.pack_into('<I', data, len(data)-4, checksum(data[:-4]))
    output.write_bytes(data)


def exercise_unlink(mod, profile, run, stack, player, free_port):
    host, _, guest, window = join_context_players(mod, profile, run, stack, player, free_port,
                                                  map_name='gm_flatgrass')
    worlds = host.profile / 'jar/worlds'
    journals, controls, shared_counts = {}, {}, {}

    def spawn(client, catalog, y):
        place(client, -850, y, 48, 0)
        client.do('centerview', '+lookdown', 'wait 18', '-lookdown', f'cmd jar_spawn {catalog}')

    def save(name):
        host.do('jar_world_save ' + name)
        file = worlds / (name + '.0.jrw')
        state = decode(file)
        ids = [n[0] for n in state['nodes']]
        index = ids.index(DISTANCE)
        data = file.read_bytes()
        links = struct.unpack_from('<4i', data, 84+node_stride(data, state)*index+156)
        journals[name] = dict(distance=list(links), nodes=ids, joints=len(state['ropes']))
        return journals[name]

    def aim(y):
        place(guest, X-180, y, 48, 0)
        guest.do('centerview')

    def mode(index):
        guest.do(f'cmd jar_tool {index}', 'wait 24')

    def shot(right, expected=None):
        start = len(guest.text())
        window.dispatch_binding(lambda: window.press_mouse(399, 299, right=right))
        time.sleep(.3)
        if expected:
            window.wait_text(start, expected)

    def status_since(client, start):
        lines = client.text()[start:]
        updates = re.findall(r'serverCommand: \d+ : jarcontroller ([^\r\n]+)', lines)
        assert updates, (client.name, 'missing subscribed controller update', lines[-700:])
        return list(map(int, updates[-1].split()[6:8]))

    def joint():
        mode(5)
        aim(FIRST_Y)
        shot(False, 'First weld anchor set')
        aim(SECOND_Y)
        shot(False)
        mode(10)

    def observe(label):
        sample(label, host, guest)
        shared_counts[label] = journals[label]['nodes'].count(CRATE)

    host.do('jar_world_clear', 'notarget')
    guest.do('notarget')
    for i, catalog in enumerate((DISTANCE, CRATE, CRATE, TROOPER)):
        spawn(host, catalog, -600+i*220)
    time.sleep(1.5)
    host.do('jar_world_save seed')
    arrange(worlds/'seed.0.jrw', worlds/'wired.0.jrw')
    host.do('jar_world_clear', 'jar_world_load wired')
    time.sleep(1.3)
    place(host, X-220, -820, 48, 60)
    ready = save('ready')
    assert [ready['nodes'][link-1] for link in ready['distance']] == [PRINT, PRINT, CRATE, TROOPER]
    assert all(link > 0 for link in ready['distance']) and ready['distance'][0] != ready['distance'][1]

    mode(10)
    aim(SOURCE_Y)
    starts = [len(client.text()) for client in (host, guest)]
    select_from_above(host, X, SOURCE_Y, 65, DISTANCE)
    shot(True, 'Selected ')
    controls['inspect'] = [status_since(client, start) for client, start in zip((host, guest), starts)]
    assert controls['inspect'] == [[1, 1], [1, 1]]
    assert save('inspect') == ready
    starts = [len(client.text()) for client in (host, guest)]
    shot(False, 'Attachments and thruster removed.')
    detached = save('detached')
    controls['unlink'] = [status_since(client, start) for client, start in zip((host, guest), starts)]
    host.do('jar_world_clear', 'jar_world_load detached')
    time.sleep(1.3)
    assert save('restored') == detached

    joint()
    assert save('welded')['joints'] == 1
    shot(True, 'Selected ')
    assert save('inspectedweld') == journals['welded']
    shot(False, 'Attachments and thruster removed.')
    assert save('unwelded')['joints'] == 0 and journals['unwelded']['nodes'] == ready['nodes']
    observe('unwelded')

    mode(1)
    host.do('jar_worldEditing 0', 'wait 20')
    shot(False, 'Select an editable sandbox object.')
    assert save('protected') == journals['unwelded']
    host.do('jar_worldEditing 1', 'wait 20')
    joint()
    assert save('rewelded') == journals['welded']
    mode(1)
    shot(False)
    removed = save('removed')
    assert removed['joints'] == 0 and removed['nodes'].count(CRATE) == 1
    observe('removed')

    # Undo the guest's own newest creation while aiming directly at the surviving server crate.
    spawn(host, CRATE, -700)
    spawn(guest, CRATE, 0)
    aim(FIRST_Y)
    assert settings(guest)['owned'] == 1 and settings(host)['owned'] == 1
    assert save('owned')['nodes'].count(CRATE) == 3
    observe('owned')
    shot(True, 'Undo: last spawned object or assembly removed.')
    assert save('undone')['nodes'].count(CRATE) == 2
    assert settings(guest)['owned'] == 0 and settings(host)['owned'] == 1
    observe('undone')
    return dict(map='gm_flatgrass', journals=journals, controller_clients=controls, crate_counts=shared_counts)


def compare_unlink(reader, run):
    phase = json.loads((run/'observations.json').read_text())
    expected = phase['crate_counts']
    counts, rosters = {}, {}
    lanes = {'unwelded': [FIRST_Y, SECOND_Y], 'removed': [FIRST_Y],
             'owned': [-700, FIRST_Y, 0], 'undone': [-700, FIRST_Y]}
    markers = {}
    for label, size in expected.items():
        host, guest = (frames(reader, next(run.glob(f'{name}-{label}.dm_*'))) for name in ('Host', 'Late'))
        shared = sorted(host.keys() & guest.keys())
        assert len(shared) >= 8, (label, len(shared))
        for stamp in shared:
            a, b = host[stamp][4], guest[stamp][4]
            assert a == b, (label, stamp, a, b)
            if not markers:
                # Logic gizmos also use ET_GENERAL. Account for all three by position.
                for xyz in ((X, SOURCE_Y, 49), (X+70, SOURCE_Y-55, 65), (X+70, SOURCE_Y+55, 65)):
                    entity, = [i for i, pose in a.items() if pose[:3] == xyz]
                    markers[entity] = xyz
            assert all(a[i][:3] == xyz for i, xyz in markers.items())
            crates = set(a).difference(markers)
            assert len(crates) == size, (label, crates)
            seen = sorted(a[i][1] for i in crates)
            assert all(abs(y-expected_y) < 3 for y, expected_y in zip(seen, lanes[label], strict=True)), (label, seen)
        counts[label] = len(shared)
        rosters[label] = crates
    assert rosters['removed'] < rosters['unwelded']
    assert rosters['removed'] < rosters['undone'] < rosters['owned']
    journals, controls = phase['journals'], phase['controller_clients']
    assert journals['detached']['distance'] == [0, 0, 0, 0] and controls['unlink'] == [[0, 0], [0, 0]], (
        journals['ready']['distance'], journals['detached']['distance'], controls)
    return dict(shared_snapshots=counts, prop_entities={name: sorted(ids) for name, ids in rosters.items()})
