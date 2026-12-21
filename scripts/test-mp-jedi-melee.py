"""Exercise SP close combat decisions through real client snapshots."""
import copy
import math
import re
import time
from pathlib import Path

from jar_test_desktop import ensure_test_desktop
from mp_arsenal_smoke import frame
from mp_campaign_play import Party, arena, mission
from mp_local_lab import arguments
from mp_network_smoke import SECTION_MAP, send
from mp_scenario_server import scenario


def spar(args, mode, opponent, rate, group, kata=()):
    name = 'academy1' if mode == 'campaign' else SECTION_MAP
    names = re.findall(r'^\s*([A-Z0-9_]+)\s*,',
                       (Path(__file__).resolve().parents[1] / 'codemp/game/anims.h').read_text()
                       .split('typedef enum', 1)[1], re.M)

    def setup(mod):
        fields = f'"NPC_type" "{opponent}" "NPC_targetname" "duelist" "spawnflags" "1"'
        arena(mod, name, [('spawner', fields, 965, 0)])

    settings = dict(d_npcfreeze=1, g_npcspskill=2, sv_fps=rate)
    if mode == 'campaign':
        match = mission(args, name, fixture=setup, **settings)
    else:
        match = scenario(args.game_data, args.build, args.results, name, prepare=setup,
                         jar_sandbox=int(mode == 'sandbox'), developer=1, **settings)
    with match as server:
        party = Party(server, 2)
        host, guest = party.clients
        for client in party.clients:
            send(client, 'god')
        send(host, 'setviewpos 1012 0 25 180' if group else 'setviewpos 2400 400 25 180')
        send(guest, 'setviewpos 918 0 25 0')
        party.pump(.75)
        start = int(party.latest[1][1])
        server.command('set d_npcfreeze 0')
        deadline = time.monotonic() + 70
        regroup = 1100
        seen = []
        current = None
        hits = set()
        while time.monotonic() < deadline:
            party.pump(.024)
            elapsed = int(party.latest[1][1]) - start
            actors = [row for row in frame(guest)[2] if row[0] == 'npc']
            if not actors:
                continue
            actor, = actors
            leg, torso = (names[int(value)] for value in actor[12:14])
            x, y = map(float, actor[5:7])
            coords = [tuple(map(float, party.latest[i][19].split(',')[:3])) for i in range(2)]
            if kata and torso in kata and leg == torso:
                if not current or current[1] != torso:
                    current = (elapsed, torso)
                    seen.append(current)
                began, move = current
                if elapsed - began > 1400:
                    break
                continue
            if not kata and leg.startswith('BOTH_A7_KICK_'):
                if not current:
                    seen.append((elapsed, leg))
                    if not group:
                        assert leg not in ('BOTH_A7_KICK_BF', 'BOTH_A7_KICK_RL', 'BOTH_A7_KICK_S')
                    current = (elapsed, leg, coords)
                    hits.clear()
                began, move, before = current
                for i in range(2):
                    if math.dist(coords[i], before[i]) > 19:
                        hits.add(i)
                # Do not move either target during the kick. Verify the
                # displacement from the existing foot traces.
                if group and move in ('BOTH_A7_KICK_BF', 'BOTH_A7_KICK_RL') and len(hits) == 2:
                    break
                if not group and hits == {1}:
                    break
                continue
            current = None
            if elapsed < regroup or torso.startswith('BOTH_A7_KICK_') or torso in kata:
                continue
            regroup = elapsed + 860
            for i in ((1, 0) if group else (1,)):
                dest = (round(x) + (-47 if i else 47), round(y))
                if math.dist(coords[i][:2], (x, y)) > 60 and math.dist(coords[1-i][:2], dest) > 70:
                    send(party.clients[i], f'setviewpos {dest[0]} {dest[1]} 25 {0 if i else 180}')
                    coords[i] = (*dest, 25)
        else:
            raise AssertionError((mode, opponent, seen))
        if kata:
            print(mode, opponent, rate, move, 'held both tracks for', elapsed-began, 'ms', flush=True)
        else:
            print(mode, opponent, rate, move, 'hit seats', sorted(hits), 'in', elapsed-began, 'ms', flush=True)


if __name__ == '__main__':
    ensure_test_desktop()
    options = arguments()
    options.players = 4
    for game, actor, tick, paired in (
            ('campaign', 'RebornMaster', 40, True),
            ('sandbox', 'reborn_staff', 20, True),
            ('ffa', 'alora_dual', 60, False)):
        trial = copy.copy(options)
        trial.results = options.results / game
        spar(trial, game, actor, tick, paired)
    for game, actor, tick, attacks in (
            ('campaign', 'RebornMaster', 40, ('BOTH_A1_SPECIAL', 'BOTH_A2_SPECIAL', 'BOTH_A3_SPECIAL')),
            ('sandbox', 'alora_dual', 60, ('BOTH_A6_SABERPROTECT',)),
            ('ffa', 'reborn_staff', 30, ('BOTH_A7_SOULCAL',))):
        trial = copy.copy(options)
        trial.results = options.results / ('kata-' + game)
        spar(trial, game, actor, tick, False, attacks)
