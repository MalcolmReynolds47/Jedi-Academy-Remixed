"""Check creature attacks and player reactions on the native MP wire."""
import copy
import json
import re
from pathlib import Path

from jar_test_desktop import ensure_test_desktop
from mp_campaign_play import Party, arena, mission
from mp_local_lab import arguments
from mp_network_smoke import SECTION_MAP, send
from mp_scenario_server import scenario


def action_names():
    source = (Path(__file__).resolve().parents[1]/'codemp/game/anims.h').read_text()
    # The wire carries the enum. Check both the names and the reaction
    # duration instead of assuming a change to any torso pose means pain.
    return re.findall(r'^\s*([A-Z0-9_]+)\s*,', source.split('typedef enum', 1)[1], re.M)


def howl(args, mode, exposed):
    name = 'academy1' if mode == 'campaign' else SECTION_MAP
    animations = action_names()

    def setup(mod):
        arena(mod, name, [('spawner', '"NPC_type" "howler" "spawnflags" "1"', 965, 0)], wall=True)

    if mode == 'campaign':
        match = mission(args, name, fixture=setup, d_npcfreeze=1, g_npcspskill=2)
    else:
        match = scenario(args.game_data, args.build, args.results, name, prepare=setup, developer=1,
                         jar_sandbox=int(mode == 'sandbox'), d_npcfreeze=1, g_npcspskill=2)
    with match as server:
        party = Party(server, 2)
        # Both students are inside the 256 unit radius. The opaque wall
        # spanning x=1024..1072 should protect only the student behind it.
        send(party.clients[exposed], 'setviewpos 880 0 25 0')
        send(party.clients[1 - exposed], 'setviewpos 1120 0 25 180')
        party.pump(.5)
        start = int(party.latest[0][1])
        server.command('set d_npcfreeze 0')
        frames = []
        while not frames or frames[-1][0] < 9600:
            party.pump(.05)
            now = int(party.latest[0][1]) - start
            rows = party.lead[2].request('arsenal').split()[3].split(';')
            actor, = [v for row in rows if (v := row.split(','))[0] == 'npc' and int(v[9]) == 13]
            players = []
            for client in party.clients:
                _, _, torso, _, tt, weapon_time = client[2].request('pose').split()
                stats = client[2].request('campaignpack').split()
                players.append((animations[int(torso)], int(tt), int(weapon_time), int(stats[4]), int(stats[5])))
            frames.append((now, animations[int(actor[12])], animations[int(actor[13])], players))
        (server.results/'howl.json').write_text(json.dumps(frames, indent=1) + '\n')
        pain = {'BOTH_SONICPAIN_START', 'BOTH_SONICPAIN_HOLD'}
        reacting = [t for t, _, _, p in frames if p[exposed][0] in pain]
        assert reacting and 550 <= reacting[0] <= 1500 and 6900 < reacting[-1] <= 9200, reacting[::10]
        assert not any(p[1-exposed][0] in pain for _, _, _, p in frames)
        assert all(legs == torso == 'BOTH_GESTURE1' for t, legs, torso, _ in frames if 600 < t < 8500)
        assert {p[exposed][0] for _, _, _, p in frames} >= pain
        assert any(p[exposed][2] > 0 for _, _, _, p in frames)
        assert frames[-1][-1][exposed][2] == 0
        first, last = frames[0][-1], frames[-1][-1]
        assert last[exposed][0] not in pain
        if mode == 'campaign':
            assert any(p[exposed][0] == 'BOTH_SONICPAIN_END' for _, _, _, p in frames)
        # MP overhealth drains on its own. Armor loss identifies the hits.
        assert last[exposed][4] < first[exposed][4]
        assert last[1-exposed][4] == first[1-exposed][4]
        print(mode, exposed, reacting[0], reacting[-1], [p[3:] for p in frames[-1][-1]], flush=True)


if __name__ == '__main__':
    ensure_test_desktop()
    options = arguments()
    options.players = 4
    for game in ('campaign', 'sandbox', 'ffa'):
        for seat in (1, 0):
            trial = copy.copy(options)
            trial.results = options.results / f'{game}-{seat}'
            howl(trial, game, seat)
