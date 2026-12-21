"""Check team targeting when a player physically bumps a duelist."""
import copy
import math
import re
from pathlib import Path

from jar_test_desktop import ensure_test_desktop
from mp_arsenal_smoke import frame
from mp_campaign_play import Party, arena
from mp_local_lab import arguments
from mp_network_smoke import SECTION_MAP, send
from mp_scenario_server import scenario


def contact(args, opponent):
    names = re.findall(r'^\s*([A-Z0-9_]+)\s*,',
                       (Path(__file__).resolve().parents[1] / 'codemp/game/anims.h').read_text()
                       .split('typedef enum', 1)[1], re.M)

    def setup(mod):
        fields = f'"NPC_type" "{opponent}" "spawnflags" "1"'
        arena(mod, SECTION_MAP, [('spawner', fields, 965, 0)])

    with scenario(args.game_data, args.build, args.results, SECTION_MAP, prepare=setup,
                  g_gametype=6, jar_sandbox=0, developer=1, d_npcfreeze=1, sv_fps=40) as server:
        party = Party(server, 2)
        seats = {team: int(n) for n, team in re.findall(r'ChangeTeam: (\d).*? -> (BLUE|RED)', party.log())}
        assert set(seats) == {'RED', 'BLUE'} and set(seats.values()) == {0, 1}, seats
        friend, foe = seats['RED'], seats['BLUE']
        # The red ally stands in front. The blue enemy is behind the NPC.
        for player, x, yaw in ((friend, 918, 0), (foe, 1012, 180)):
            send(party.clients[player], 'god')
            send(party.clients[player], f'setviewpos {x} 0 25 {yaw}')
        party.pump(.75)
        server.command('set d_npcfreeze 0')
        targets = []
        moves = set()
        close = False
        for _ in range(7):
            for _ in range(18):
                party.pump(.038)
                actors = [row for row in frame(party.lead)[2] if row[0] == 'npc']
                if not actors:
                    continue
                actor, = actors
                moves.add(names[int(actor[13])])
                ally = list(map(float, party.latest[friend][19].split(',')[:3]))
                close |= math.dist(ally, list(map(float, actor[5:8]))) < 36
            target, = re.findall(r'NPC \d+ target (-?\d+)', server.command('jar_squad'))
            targets.append(int(target))
        assert close, 'the ally never reached the duelist'
        assert foe in targets and friend not in targets, (seats, targets)
        assert not moves.intersection({'BOTH_A6_FB', 'BOTH_A6_LR', 'BOTH_A7_KICK_BF',
                                       'BOTH_A7_KICK_RL', 'BOTH_A7_KICK_S'}), moves
        print(opponent, 'enemy seat', foe, targets, flush=True)


if __name__ == '__main__':
    ensure_test_desktop()
    options = arguments()
    for actor in ('RebornMaster', 'alora_dual'):
        local = copy.copy(options)
        local.results = options.results / actor
        contact(local, actor)
