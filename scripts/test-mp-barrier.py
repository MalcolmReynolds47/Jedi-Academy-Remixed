"""Send a Rancor after a guest who has taken cover behind a breakable."""
import copy
import re
import struct
import time
from pathlib import Path

from jar_test_desktop import ensure_test_desktop
from mp_campaign_play import Party, arena, mission
from mp_local_lab import arguments
from mp_network_smoke import SECTION_MAP, send
from mp_scenario_server import scenario

NAMES = re.findall(r'^\s*([A-Z0-9_]+)\s*,',
                   (Path(__file__).resolve().parents[1] / 'codemp/game/anims.h').read_text()
                   .split('typedef enum', 1)[1], re.M)


def barrier(mod, name, owner):
    wall = ('{ "classname" "func_breakable" "model" "*1" "health" "90" '
            '"targetname" "cover" "material" "1" ' + owner + ' }')
    npc = ('spawner', '"NPC_type" "rancor" "spawnflags" "1" "NPC_targetname" "hunter"', 1375, 0)
    arena(mod, name, [npc], wall=True, extra_entities=(wall,))
    # Give the optional wall its own inline model so the game can break it.
    file = mod / 'maps' / f'{name}.bsp'
    data = file.read_bytes()
    lumps = [bytearray(data[a:a+b]) for a, b in struct.iter_unpack('<II', data[8:152])]
    for plane, d in [(8, 850), (9, 850), (11, 164)]:
        struct.pack_into('<f', lumps[2], 32 * plane + 12, d)
        struct.pack_into('<f', lumps[2], 32 * plane + 28, -d)
    for leaf in (0, 1):
        struct.pack_into('<i', lumps[4], leaf * 48 + 44, 1)
    struct.pack_into('<i', lumps[7], 36, 1)
    lumps[7] += struct.pack('<6f4i', 1024, -850, 0, 1072, 850, 164, 0, 0, 1, 1)
    directory = bytearray(data[:8])
    offset = 152
    for lump in lumps:
        directory += struct.pack('<2i', offset, len(lump))
        offset += len(lump)
    file.write_bytes(directory + b''.join(lumps))


def exercise(args, mode, owner='', rate=40):
    campaign = mode == 'campaign'
    name = 't1_danger' if campaign else SECTION_MAP

    def prepare(mod):
        barrier(mod, name, owner)

    settings = dict(d_npcfreeze=1, g_npcspskill=2, sv_fps=rate)
    if campaign:
        match = mission(args, name, fixture=prepare, **settings)
    else:
        match = scenario(args.game_data, args.build, args.results, name, prepare=prepare,
                         jar_sandbox=int(mode == 'sandbox'), developer=1, **settings)
    with match as server:
        group = Party(server, 2)
        watcher, target = group.clients
        send(watcher, 'notarget')
        send(watcher, 'setviewpos 1500 1300 25 180')
        send(target, 'god')
        send(target, 'setviewpos 1155 -104 25 90')
        group.pump(.7)
        target[2].request('arsenal')
        start = int(group.latest[1][1])
        server.command('set d_npcfreeze 0')
        positions = []
        retreat = False
        while (elapsed := int(group.latest[1][1]) - start) < 14000:
            group.pump(.07)
            rows = target[2].request('arsenal').split()[3].split(';')
            beasts = [r.split(',') for r in rows if r.startswith('npc,') and r.split(',')[9] == '54']
            if not beasts:
                continue
            body = beasts[0]
            x, y, z = map(float, body[5:8])
            pose = NAMES[int(body[12])]
            if not positions or pose != positions[-1][-1] or elapsed - positions[-1][0] > 500 or x < 960:
                positions.append((elapsed, round(x), round(y), round(z), pose))
            if not retreat and (x < 1360 or pose != 'BOTH_WALK1' or elapsed > 750):
                send(target, 'setviewpos 570 0 25 0')
                retreat = True
            if x < 960:
                break
        hits = [p for p in positions if p[-1] in ('BOTH_MELEE1', 'BOTH_ATTACK2',
                                                   'BOTH_ATTACK10', 'BOTH_ATTACK11')]
        print(mode, rate, owner or 'ordinary', 'attacks', len(hits),
              'last', positions[-1], flush=True)
        assert retreat and positions
        assert abs(positions[-1][2]) < 450
        if owner in ('', '"NPC_targetname" "hunter"'):
            assert any(1132 <= p[1] <= 1210 for p in hits), positions
            assert positions[-1][1] <= 960, positions
        else:
            assert all(p[1] >= 1131 for p in positions), positions


if __name__ == '__main__':
    ensure_test_desktop()
    config = arguments()
    config.players = 4
    for mode, rate, owner in (
            ('campaign', 40, ''), ('sandbox', 20, ''), ('ffa', 60, ''),
            ('campaign', 40, '"NPC_targetname" "hunter"'),
            ('campaign', 40, '"NPC_targetname" "other"'),
            ('sandbox', 20, '"spawnflags" "16"'),
            ('ffa', 60, '"spawnflags" "32"')):
        options = copy.copy(config)
        title = owner.split('"')[-2] if owner else 'ordinary'
        options.results = config.results / f'{mode}-{rate}-{title}'
        exercise(options, mode, owner, rate)
