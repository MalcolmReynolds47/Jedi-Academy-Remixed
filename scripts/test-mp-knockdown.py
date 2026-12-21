"""Test a clean Force hit against an opponent with and without Force Jump."""

import copy
import json
import time

from jar_test_desktop import ensure_test_desktop
from mp_arsenal_smoke import frame
from mp_campaign_play import Party, arena, mission
from mp_local_lab import arguments
from mp_network_smoke import SECTION_MAP, send
from mp_scenario_server import scenario


def shove(options, game, seat, power):
    name = 'kor2' if game == 'campaign' else SECTION_MAP
    # Give the same high-rank actor Force Jump or no training. Remove
    # Push and Pull so a counter cannot cancel the incoming impulse.
    def prepare(mod):
        folder = mod / 'ext_data/npcs'
        folder.mkdir(parents=True, exist_ok=True)
        (folder / 'balance.npc').write_text(
            'balance_test\n{\nplayerModel reborn\nclass CLASS_DESANN\n'
            'playerTeam TEAM_ENEMY\nenemyTeam TEAM_PLAYER\nrank captain\n'
            'weapon WP_SABER\nhealth 500\nFP_SABER_OFFENSE 2\nFP_SABER_DEFENSE 1\n'
            f'FP_LEVITATION {power}\nFP_PUSH 0\nFP_PULL 0\n}}\n')
        arena(mod, name, [('spawner', '"NPC_type" "balance_test" "NPC_targetname" "test_recovery"', 870, 0)])
    if game == 'campaign':
        match = mission(options, name, fixture=prepare, d_npcfreeze=1)
    else:
        match = scenario(options.game_data, options.build, options.results, name, prepare=prepare,
                         jar_sandbox=int(game == 'sandbox'), d_npcfreeze=1, developer=1)
    with match as server:
        party = Party(server, 2)
        for client in party.clients:
            send(client, 'god')
            send(client, 'notarget')
        party.pump(.5)
        for i, client in enumerate(party.clients):
            send(client, 'setviewpos 672 0 25 0' if i == seat else 'setviewpos 400 -300 25 0')
        party.controller = seat
        party.pump(1.5)
        server.command('set d_npcfreeze 0')
        party.pump(.5)
        client = party.clients[seat]
        start = float(party.latest[seat][19].split(',')[0])
        assert 50 < 870 - start < 125
        party.hold('forcepush 870 0 55', .15)
        begin = int(party.latest[seat][1])
        history = []
        while int(party.latest[seat][1]) < begin+2400:
            party.pump(.04)
            for row in frame(client)[2]:
                if row[0] == 'npc':
                    history.append([int(party.latest[seat][1])-begin,*map(float,row[5:8]),*map(int,row[12:14])])
        down = sum(legs == 1219 for _, x, y, z, legs, torso in history)
        print('Push', game, seat, power, 'down', down, 'samples', len(history), flush=True)
        (server.results / 'recovery.json').write_text(json.dumps(history) + '\n')
        # Both opponents take the push. Only the trained one recovers.
        assert len(history) > 15 and max(row[1] for row in history) > 1050
        if power:
            assert not down and max(row[3] for row in history) < 210
        else:
            assert down >= 10


if __name__ == '__main__':
    ensure_test_desktop()
    args = arguments()
    args.players = 4
    for mode in ('campaign', 'sandbox', 'ffa'):
        for level in (0, 3):
            trial = copy.copy(args)
            trial.results = args.results / f'{mode}-{level}'
            shove(trial, mode, 0 if mode == 'sandbox' else 1, level)
