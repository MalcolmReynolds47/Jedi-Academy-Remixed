"""Exercise generated navigation, cached routes and native paths on real maps."""
import argparse
import json
from functools import partial
import re
import shutil
import struct
import time
from pathlib import Path

from jar_test_desktop import ensure_test_desktop
from mp_network_smoke import SECTION_MAP, section_map_data, write_section_map
from mp_scenario_server import ROOT, scenario


def obstacle_map(mod, course):
    # Each fixture gets an independent profile. Keep the wire arena name so
    # the test client can use its existing NPC selection and orders.
    data = section_map_data()
    lumps = [data[start:start+size] for start, size in struct.iter_unpack('<ii', data[8:152])]
    world = [(-8000, -8000, -128, 8000, 8000, 0)]
    movers = []
    if course == 'lift':
        world.append((736, -450, 0, 1800, 450, 192))
        movers.append((576, -80, 176, 736, 80, 192))
        lumps[0] = lumps[0][:-1]+b'{ "classname" "func_plat" "model" "*1" "height" "192" "speed" "180" }\n\0'
    elif course == 'door':
        world += [(640, 110, 0, 688, 8000, 196), (640, -8000, 0, 688, -110, 196)]
        movers.append((648, -110, 0, 680, 110, 160))
        lumps[0] = lumps[0][:-1]+b'{ "classname" "func_door" "model" "*1" "angle" "-1" "speed" "256" }\n\0'
    elif course == 'jump':
        world = [(-8000, -8000, -128, 648, 8000, 0), (696, -8000, -128, 8000, 8000, 0)]
    elif course == 'stairs':
        world += [(578+i*32, -800, 0, 2400, 800, 16*(i+1)) for i in range(8)]
    count = len(world)
    lumps[2] = lumps[8] = lumps[9] = b''
    for number, box in enumerate(world+movers):
        for axis in range(3):
            for sign in (-1, 1):
                n = [0, 0, 0]
                n[axis] = sign
                plane = (*n, box[axis+(3 if sign > 0 else 0)]*sign)
                lumps[9] += struct.pack('<3i', len(lumps[2])//16, 0, -1)
                lumps[2] += struct.pack('<4f', *plane)+struct.pack('<4f', *(-v for v in plane))
        lumps[8] += struct.pack('<3i', 6*number, 6, 0)
    lumps[4] = (lumps[4][:44]+struct.pack('<i', count))*2
    lumps[6] = b''.join(struct.pack('<i', i) for i in range(count))
    lumps[7] = lumps[7][:-4]+struct.pack('<i', count)
    for number, box in enumerate(movers, count):
        lumps[7] += struct.pack('<6f4i', *box, 0, 0, number, 1)
    header = bytearray(data[:8])
    offset = 152
    for lump in lumps:
        header += struct.pack('<2i', offset, len(lump))
        offset += len(lump)
    (mod/'maps').mkdir()
    (mod/'maps'/f'{SECTION_MAP}.bsp').write_bytes(bytes(header)+b''.join(lumps))


def prepare(mod):
    write_section_map(mod, wall=True)
    packs = ROOT/'build/jar-package/JediAcademy/JediAcademyRemixedMP'
    for name in ['jar-gmod-maps.pk3', 'jar-play-maps.pk3']:
        source = packs/name
        if source.exists():
            shutil.copy2(source, mod/name)


def report(server, args=''):
    text = server.command('jar_nav'+args)
    return {k: int(v) for k, v in re.findall(r'(\w+)=(\d+)', text)}


def barricade(server, owner):
    from mp_arsenal_smoke import menu_command
    from mp_network_smoke import aim, position_wire_client
    from mp_world_smoke import checksum, decode, legacy_header
    position_wire_client(*owner[1:3], (-400, 0, 24), 0, 6)
    aim(*owner[1:3], 0, pitch=20)
    menu_command(owner, 'spawn 22609847')
    time.sleep(.5)
    server.command('jar_world_save crate')
    root = server.mod/'jar/worlds'
    seed = root/'crate.0.jrw'
    crate, = decode(seed)['nodes']
    assert crate[0] == 22609847
    mins, maxs = crate[13:16], crate[16:19]
    width = maxs[1]-mins[1]
    wall = legacy_header(seed.read_bytes())
    struct.pack_into('<2I', wall, 12, 7, 0)
    for i in range(-3, 4):
        wall.extend(struct.pack('<6I16f', crate[0], 1, 0, 0, 0, 0, crate[6],
                                640, i*width, .75-mins[2], 0, 0, 0, *mins, *maxs, 0, 0, 0))
    wall.extend(struct.pack('<I', checksum(wall)))
    (root/'blockers.0.jrw').write_bytes(wall)
    server.command('jar_world_clear')
    assert '7 objects' in server.command('jar_world_load blockers')
    return width


def follower(server, course='wall', height=0):
    from mp_npc_order_smoke import FOLLOW, edit, observe, player_point
    from mp_npc_teams_smoke import ENEMY, PLAYER, prepare, set_team
    owner = server.join('RouteLeader')
    guest = server.join('RouteWitness')
    if course == 'wall':
        width = barricade(server, owner)
    actor, token = prepare([owner, guest], server.command)
    set_team(owner, token, 'npcteam', ENEMY, PLAYER, (PLAYER, PLAYER))
    edit(owner, token, 'npcorder', FOLLOW, (FOLLOW, 0, owner[3]['slot']))
    player_point(guest, (20, 540, 24))
    player_point(owner, (1450, 0, 24+height))
    frames, shots = observe(guest, server.command, actor, 12800, (owner,))
    positions = [pos for _, pos in frames]
    (server.results/'path.json').write_text(json.dumps(frames)+'\n')
    assert positions[0][0] < 900 and positions[-1][0] > 1240, positions[::35]
    assert abs(positions[-1][2] - (height+24)) < 3, positions[::35]
    if course == 'jump':
        assert max(z for x, y, z in positions if 600 < x < 745) > 36
    if course == 'wall':
        assert min(abs(y) for x, y, z in positions if 625 <= x <= 655) >= 3*width
        assert min(abs(y) for x, y, z in positions if 1024 <= x <= 1072) >= 170
    assert not shots
    return dict(start=positions[0], end=positions[-1], snapshots=len(frames))


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--game-data', type=Path, required=True)
    parser.add_argument('--build', type=Path, default=ROOT/'build/jar/Release')
    parser.add_argument('--results', type=Path, required=True)
    courses = {'lift': 192, 'stairs': 128, 'jump': 0, 'door': 0}
    parser.add_argument('--course', choices=[*courses, 'wall'])
    args = parser.parse_args()
    ensure_test_desktop()
    out = {}
    for name, height in courses.items():
        if args.course and args.course != name:
            continue
        fixture = partial(obstacle_map, course=name)
        with scenario(args.game_data, args.build, args.results/name, SECTION_MAP, fixture) as server:
            time.sleep(2.4)
            stats = report(server, f' 256 0 1 1280 0 {height+1}')
            assert stats['reachable'], (name, stats)
            if name == 'lift':
                assert stats['rides'] >= 2
            if name == 'jump':
                assert stats['jumps'] > 0
            if name == 'stairs':
                assert stats['grades'] > 0
            out[name] = follower(server, name, height)
            print(name, out[name], flush=True)
    if args.course in courses:
        return
    with scenario(args.game_data, args.build, args.results, SECTION_MAP, prepare) as server:
        for name in (SECTION_MAP, 'gm_flatgrass', 'gm_construct', 'jar_skyrelay', 'jar_switchyard',
                     'mp/ffa3', SECTION_MAP):
            if SECTION_MAP in out:
                server.command('devmap '+name)
                server.wait_map(name)
            time.sleep(2.4)
            line = ' 768 0 1 1344 0 1' if name == SECTION_MAP else ''
            stats = report(server, line)
            print(name, stats, flush=True)
            if name == SECTION_MAP:
                assert stats['reachable'] == 1 and stats['steps'] >= 10 and stats['cover']
                if name in out:
                    assert stats['cached'] >= out[name]['cells']
                    name = 'reload'
                    out['follower'] = follower(server)
                    assert report(server)['found'] > stats['found'] + 1
            elif name.startswith('mp/'):
                assert stats['authored']
            else:
                assert stats['cells'] > 20 and stats['edges'] > stats['cells']
            out[name] = stats
            (args.results/'navigation.json').write_text(json.dumps(out, indent=2)+'\n')


if __name__ == '__main__':
    main()
