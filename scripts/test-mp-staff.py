"""Check live SP staff poses, range and cover on both clients."""
import copy
import json
from pathlib import Path
import re

from jar_test_desktop import ensure_test_desktop
from mp_arsenal_smoke import frame
from mp_campaign_play import Party, arena, mission
from mp_local_lab import arguments
from mp_network_smoke import SECTION_MAP, send
from mp_scenario_server import scenario


def fight(args, game, kind, dodge):
    name = 'academy1' if game == 'campaign' else SECTION_MAP
    source = (Path(__file__).resolve().parents[1]/'codemp/game/anims.h').read_text()
    animations = re.findall(r'^\s*([A-Z0-9_]+)\s*,', source.split('typedef enum', 1)[1], re.M)
    strikes = {f'BOTH_TUSKENATTACK{i}' for i in (1, 2, 3)}

    def setup(mod):
        arena(mod, name, [('spawner', f'"NPC_type" "{kind}"', 965, 0)], wall=True)

    settings = dict(d_npcfreeze=1, g_spawnInvulnerability=0)
    if game == 'campaign':
        match = mission(args, name, fixture=setup, **settings)
    else:
        match = scenario(args.game_data, args.build, args.results, name, prepare=setup,
                         jar_sandbox=int(game == 'sandbox'), developer=1, **settings)
    with match as server:
        party = Party(server, 2)
        party.controller = int(kind == 'noghri')
        near = party.clients[party.controller]
        behind = party.clients[1 - party.controller]
        send(behind, 'setviewpos 1120 0 25 180')
        send(near, 'setviewpos 926 0 25 0')
        party.pump(.7)

        def armor(client):
            return int(client[2].request('campaignpack').split()[5])

        initial = armor(near), armor(behind)
        # Pump snapshots immediately instead of waiting out the RCON
        # response timeout during the first 200 ms of the wind-up.
        server.send(f'rcon {server.password} set d_npcfreeze 0')
        samples = []
        windup = None
        for _ in range(90):
            party.pump(.035)
            now = int(party.latest[party.controller][1])
            rows = frame(near)[2]
            poses = [animations[int(r[13])] for r in rows if r[0] == 'npc']
            swing = any(p in strikes for p in poses)
            pos = [round(float(x), 1) for x in party.latest[party.controller][19].split(',')[:2]]
            samples.append((now, poses, armor(near), armor(behind), pos))
            if swing and windup is None:
                windup = now
                if dodge:
                    # Put the target well beyond both staff lengths. A
                    # short backstep can still be caught by the long tip.
                    send(near, 'setviewpos 730 0 25 180')
            if windup is not None and not swing:
                break
        (server.results/'strike.json').write_text(json.dumps(samples) + '\n')
        loss = initial[0] - min(record[2] for record in samples)
        print(game, kind, dodge, windup, samples[-1], loss, flush=True)
        assert windup is not None and samples[-1][0] > windup
        assert all(record[3] == initial[1] for record in samples)
        if dodge:
            assert samples[-1][-1][0] < 800 and loss == 0
        else:
            assert loss > 0


if __name__ == '__main__':
    ensure_test_desktop()
    options = arguments()
    options.players = 4
    for mode in ('campaign', 'sandbox', 'ffa'):
        for npc in ('tusken', 'noghri'):
            for retreat in (False, True):
                trial = copy.copy(options)
                trial.results = options.results / f'{mode}-{npc}-{int(retreat)}'
                fight(trial, mode, npc, retreat)
