"""Verify sand creature pursuit, attachment, release and checkpoint recovery."""
import copy
import json
import math
import re
import time
from pathlib import Path

from jar_test_desktop import ensure_test_desktop
from mp_arsenal_smoke import frame
from mp_campaign_play import Party, arena, mission
from mp_local_lab import arguments
from mp_network_smoke import SECTION_MAP, section_map_data, send
from mp_scenario_server import scenario

names = re.findall(r'^\s*([A-Z0-9_]+)\s*,',
                   (Path(__file__).resolve().parents[1] / 'codemp/game/anims.h').read_text()
                   .split('typedef enum', 1)[1], re.M)


def decoy(args, mode):
    name = 't1_danger' if mode == 'campaign' else SECTION_MAP

    def setup(mod):
        entities = ['{ "classname" "info_player_start" "origin" "0 0 24" }',
                    '{ "classname" "misc_model_breakable" "model" "models/map_objects/imp_mine/crate.md3" '
                    '"spawnflags" "9" "health" "50" "origin" "4000 500 32" }',
                    '{ "classname" "weapon_thermal" "origin" "360 0 32" }',
                    '{ "classname" "NPC_spawner" "NPC_type" "sand_creature" '
                    '"NPC_targetname" "test_grip" "origin" "870 110 36" "angle" "180" }']
        path = mod / 'maps' / f'{name}.bsp'
        path.parent.mkdir(parents=True)
        path.write_bytes(section_map_data(extra_entities=entities, opaque_floor=True))

    if mode == 'campaign':
        match = mission(args, name, fixture=setup, d_npcfreeze=1, g_spawnInvulnerability=0)
    else:
        match = scenario(args.game_data, args.build, args.results, name, prepare=setup,
                         jar_sandbox=int(mode == 'sandbox'), d_npcfreeze=1, developer=1,
                         g_spawnInvulnerability=0)
    with match as server:
        party = Party(server, 2, allow_down=True)
        guest = party.clients[1]
        party.controller = 1
        send(party.lead, 'setviewpos 1540 0 25 180')
        send(guest, 'setviewpos 360 0 25 0')
        party.pump(.75)
        assert frame(guest)[1] & (1 << 12)
        server.command('set d_npcfreeze 0')
        party.hold('gunshot 12 0 775 0 50', 1.1)
        first = int(party.latest[1][1])
        history = []
        for _ in range(98):
            elapsed = int(party.latest[1][1]) - first
            party.hold('gunshot 12 1 775 0 50' if elapsed < 360 else 'gunshot 12 0 775 0 50', .05)
            rows = frame(guest)[2]
            actors = [tuple(map(float, r[5:8])) for r in rows if r[0] == 'npc' and r[9] == '60']
            shots = [tuple(map(float, r[5:12])) for r in rows if r[0] == 'missile' and int(r[2]) == 12]
            history.append((elapsed, actors, shots))
            if elapsed > 4800:
                break
        (server.results/'trail.json').write_text(json.dumps(history) + '\n')
        assert history[0][1] and math.dist(history[0][1][0][:2], (870, 110)) <= 1
        live = [(t, a[0][:2], s[0][:2]) for t, a, s in history if a and s and t < 2400]
        assert live and not history[-1][2]
        moved = max(math.dist(a, (870, 110)) for _, a, _ in live)
        print('Sand decoy', mode, round(moved), flush=True)
        assert moved > 50
        status = server.command('jar_squad')
        assert 'target -1 ' in status and 'target 0 ' not in status and 'target 1 ' not in status, status


def check(args, mode, seat, case, rate):
    name = 't1_danger' if mode == 'campaign' else SECTION_MAP

    def setup(mod):
        kind = 'sand_creature_fast' if case == 'release' else 'sand_creature'
        fields = f'"NPC_type" "{kind}" "NPC_targetname" "test_grip"'
        arena(mod, name, [('spawner', fields, 960, 0)])

    config = dict(d_npcfreeze=1, g_npcspskill=2, sv_fps=rate)
    if mode == 'campaign':
        match = mission(args, name, fixture=setup, **config)
    else:
        match = scenario(args.game_data, args.build, args.results, name, prepare=setup,
                         jar_sandbox=int(mode == 'sandbox'), developer=1, **config)

    with match as server:
        party = Party(server, 2, allow_down=True)
        party.controller = seat
        player, other = party.clients[seat], party.clients[1-seat]
        send(other, 'setviewpos 1400 0 25 180')
        send(player, 'setviewpos 485 0 25 0')
        if case != 'down':
            send(player, 'god')
        party.pump(.75)
        start = int(party.latest[seat][1])
        server.command('set d_npcfreeze 0')
        records = []
        caught = released = None
        peak = 0
        deadline = time.monotonic() + 45
        retry = 950
        while time.monotonic() < deadline:
            party.pump(.05)
            state = party.latest[seat]
            elapsed = int(state[1]) - start
            x, y, z = map(float, state[19].split(',')[:3])
            legs, torso = [names[int(a)] for a in player[2].request('pose').split()[1:3]]
            bodies = [r for r in frame(player)[2] if r[0] == 'npc' and r[9] == '60']
            assert names[int(other[2].request('pose').split()[1])] != 'BOTH_SWIM_IDLE1'
            record = [elapsed, round(x), round(y), round(z), legs, torso, int(state[4])]
            if bodies:
                actor = bodies[0]
                mx, my = map(float, actor[5:7])
                anim = names[int(actor[12])]
                record.extend([round(mx), round(my), anim, int(actor[14])])
            records.append(record)
            if elapsed < 900:
                assert bodies and abs(mx-960) <= 1 and int(actor[14]) & 256, record
            elif caught is None and bodies and elapsed >= retry:
                # Run toward the noise source. Both a missed breach and an
                # outpaced pursuit are legal, so approach again if needed.
                party.command = 'move 127 0 0' if x < mx-45 else 'move 0 0 0'
                if x > mx+80 or abs(y-my) > 60 or (mx-45 <= x and elapsed > retry+4800):
                    send(player, f'setviewpos {mx-475:.0f} {my:.0f} 25 0')
                    party.command = 'move 0 0 0'
                    retry = elapsed + 600
            if legs == 'BOTH_SWIM_IDLE1':
                assert torso == 'BOTH_FALLDEATH1' and z >= 23, record
                peak = max(peak, z)
                party.command = 'move 0 0 0'
                if caught is None and z > 48:
                    assert bodies and anim in ('BOTH_ATTACK1', 'BOTH_ATTACK2')
                    caught = elapsed
                    if case == 'restore':
                        send(party.lead, 'campaign jar_campaign_save 1')
                        party.pump(8, 'Campaign checkpoint saved 1,')
                        send(party.lead, 'campaign jar_campaign_load 1')
                        party.pump(26, 'Campaign checkpoint restored 1,')
                        party.pump(.35)
                        start = int(party.latest[seat][1]) - elapsed
                    elif case == 'leave':
                        send(player, 'disconnect')
                        party.clients.pop()
                        party.pump(1.4)
                        assert 'ClientDisconnect: 1' in party.log()
                        assert 'target 1 ' not in server.command('jar_squad')
                        break
                    elif case == 'rescue':
                        send(other, 'endgrip')
            elif caught is not None:
                if case == 'down' and int(state[4]) <= 0:
                    party.pump(3, f'Campaign down player {seat}')
                    released = elapsed
                    break
                if 23 <= z < 42 and int(state[4]) > 0:
                    released = elapsed
                    break
        (server.results/'sand.json').write_text(json.dumps(records) + '\n')
        assert caught is not None, records[::30]
        if case != 'leave':
            assert released is not None, records[-8:]
            if case == 'down':
                assert int(state[4]) <= 0 and int(party.latest[1-seat][4]) > 0
                # Approach from beyond the burrow and hold Use for a manual rescue.
                send(other, 'notarget')
                send(other, f'setviewpos {x+155:.0f} {y:.0f} 25 180')
                party.controller = 1-seat
                party.pump(.75)
                party.hold(f'use {x} {y} {z}', 1.7)
                party.pump(2, f'Campaign revived player {seat} helper {1-seat}')
                assert int(party.latest[seat][4]) == 50
            else:
                party.hold('move -127 0 0', .5)
                px, py = map(float, party.latest[seat][19].split(',')[:2])
                assert math.hypot(px-x, py-y) > 20, (x, y, px, py)
        print('Sand', mode, seat, case, rate, 'peak', round(peak), 'caught', caught, 'released', released, flush=True)


if __name__ == '__main__':
    ensure_test_desktop()
    options = arguments()
    options.players = 4
    for game in ('campaign', 'sandbox', 'ffa'):
        trial = copy.copy(options)
        trial.results = options.results / f'{game}-decoy'
        decoy(trial, game)
    for game, seat, case, fps in (('campaign', 1, 'release', 40), ('campaign', 1, 'down', 30),
                                  ('campaign', 1, 'restore', 40), ('campaign', 1, 'leave', 40),
                                  ('sandbox', 0, 'rescue', 20), ('ffa', 1, 'release', 60)):
        trial = copy.copy(options)
        trial.results = options.results / f'{game}-{seat}-{case}-{fps}'
        check(trial, game, seat, case, fps)
