"""Exercise obstacle pursuit with two connected clients."""
import copy
import json
import re
from pathlib import Path

from jar_test_desktop import ensure_test_desktop
from mp_campaign_play import Party, arena, mission
from mp_local_lab import arguments
from mp_network_smoke import SECTION_MAP, send
from mp_scenario_server import scenario


def chase(args, mode, fps, height, seat):
    name = 'academy1' if mode == 'campaign' else SECTION_MAP
    source = (Path(__file__).resolve().parents[1]/'codemp/game/anims.h').read_text()
    animations = re.findall(r'^\s*([A-Z0-9_]+)\s*,', source.split('typedef enum', 1)[1], re.M)

    def setup(mod):
        arena(mod, name, [('spawner', '"NPC_type" "howler" "spawnflags" "1"', 1220, 0)],
              wall=bool(height), wall_height=height, wall_half_width=780)

    settings = dict(d_npcfreeze=1, g_npcspskill=2, sv_fps=fps)
    if mode == 'campaign':
        match = mission(args, name, fixture=setup, **settings)
    else:
        match = scenario(args.game_data, args.build, args.results, name, prepare=setup, developer=1,
                         jar_sandbox=int(mode == 'sandbox'), **settings)
    with match as server:
        party = Party(server, 2)
        send(party.clients[seat], 'setviewpos 1130 0 25 180')
        send(party.clients[1-seat], 'setviewpos 200 420 25 0')
        party.pump(.5)
        start = int(party.latest[0][1])
        server.command('set d_npcfreeze 0')
        frames = []
        moved = False
        while not frames or frames[-1][0] < 15400:
            party.pump(.035)
            now = int(party.latest[0][1]) - start
            samples = []
            for client in party.clients:
                rows = client[2].request('arsenal').split()[3].split(';')
                actor, = [v for row in rows if (v := row.split(','))[0] == 'npc' and int(v[9]) == 13]
                samples.append((*map(float, actor[5:8]), animations[int(actor[12])], animations[int(actor[13])]))
            frames.append((now, *samples))
            if not moved and now >= 460:
                send(party.clients[seat], 'setviewpos 770 0 25 0')
                moved = True
        (server.results / 'chase.json').write_text(json.dumps(frames) + '\n')
        for client in (1, 2):
            poses = [row[client] for row in frames]
            assert any(actor[3] == 'BOTH_GESTURE1' for actor in poses)
            jumping = [actor for actor in poses if actor[3] == 'BOTH_JUMP1']
            if height in (0, 220):
                # Run on level ground. Never launch through a high wall.
                assert not jumping, jumping[:2]
                if height:
                    assert not any(1024 <= x <= 1072 and abs(y) < 780 for x, y, *_ in poses)
                continue
            assert jumping and max(actor[2] for actor in jumping) > 24 + height
            above = [actor for actor in poses if 1024 <= actor[0] <= 1072 and abs(actor[1]) < 160]
            assert above and all(actor[2] >= 24 + height for actor in above), above
            assert any(x < 1000 and abs(y) < 140 and z <= 25 for x, y, z, _, _ in poses)
        print(mode, fps, height, seat, max(row[1][2] for row in frames))


if __name__ == '__main__':
    ensure_test_desktop()
    options = arguments()
    options.players = 4
    for case in ('campaign-40-60-1', 'campaign-20-70-0', 'sandbox-30-60-0',
                 'ffa-60-60-1', 'campaign-40-220-1', 'campaign-20-0-1'):
        trial = copy.copy(options)
        trial.results = options.results / case
        game, rate, wall, target = case.split('-')
        chase(trial, game, int(rate), int(wall), int(target))
