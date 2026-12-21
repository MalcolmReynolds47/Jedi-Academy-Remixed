"""Observe actual grenade trajectories and melee pursuit in two-player matches."""
import copy
import json
import math

from jar_test_desktop import ensure_test_desktop
from mp_arsenal_smoke import frame
from mp_campaign_play import Party, arena, mission
from mp_local_lab import arguments
from mp_network_smoke import SECTION_MAP, send
from mp_scenario_server import scenario


def challenge(args, game, kind):
    name = 'academy1' if game == 'campaign' else SECTION_MAP

    def setup(mod):
        arena(mod, name, [('spawner', f'"NPC_type" "{kind}"', 965, 0)], wall=True)

    if game == 'campaign':
        match = mission(args, name, fixture=setup, d_npcfreeze=1, g_spawnInvulnerability=0)
    else:
        match = scenario(args.game_data, args.build, args.results, name, prepare=setup,
                         jar_sandbox=int(game == 'sandbox'), d_npcfreeze=1, developer=1,
                         g_spawnInvulnerability=0)
    with match as server:
        party = Party(server, 2, allow_down=True)
        fighter = party.clients[1]
        party.controller = 1
        send(party.lead, 'setviewpos 1120 0 25 180')
        send(fighter, 'setviewpos 360 0 25 0')
        party.pump(.7)
        if fighter[2].request('campaignstats').split()[2] != '2':
            party.hold('holster 965 0 60', .1)
            party.pump(.65)
        server.command('set d_npcfreeze 0')
        closing = None
        history = []
        for _ in range(300):
            party.pump(.05)
            now = int(party.latest[1][1])
            rows = frame(fighter)[2]
            target = tuple(map(float, party.latest[1][19].split(',')[:3]))
            actors = [(int(r[1]), int(r[2]), math.dist(target, tuple(map(float, r[5:8]))))
                      for r in rows if r[0] == 'npc']
            shots = [tuple(map(float, r[9:12])) for r in rows if r[0] == 'missile' and int(r[2]) == 12]
            hp = int(party.latest[1][4])
            history.append((now, actors, shots, hp))
            if kind == 'granboxer':
                # Punches bypass armor. A single point of overhealth
                # decay does not count as contact.
                if len(history) > 1 and history[-2][3] - hp > 1 and any(d <= 65 for _, _, d in actors):
                    break
            else:
                if shots and closing is None:
                    closing = now
                    send(fighter, 'setviewpos 785 0 25 0')
                if closing and any(w == 2 and d <= 65 for _, w, d in actors):
                    break
            if hp <= 0:
                break
        (server.results/'combat.json').write_text(json.dumps(history) + '\n')
        print(game, kind, closing, history[-1], flush=True)
        assert any(w == 2 and d <= 65 for _, w, d in history[-1][1])
        if kind == 'granboxer':
            assert history[-2][3] - history[-1][3] > 1
            assert all(w == 2 for _, group, _, _ in history for _, w, _ in group)
        else:
            assert closing and any(x < -100 and z > 150 for _, _, shots, _ in history for x, y, z in shots)


if __name__ == '__main__':
    ensure_test_desktop()
    options = arguments()
    options.players = 4
    for mode in ('campaign', 'sandbox', 'ffa'):
        for npc in ('gran', 'granboxer'):
            trial = copy.copy(options)
            trial.results = options.results / f'{mode}-{npc}'
            challenge(trial, mode, npc)
