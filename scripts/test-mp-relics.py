"""Observe the original scepter and sword moves outside the campaign."""
import copy
import json
import re
from pathlib import Path

from jar_test_desktop import ensure_test_desktop
from mp_arsenal_smoke import frame
from mp_campaign_play import Party, arena
from mp_local_lab import arguments
from mp_network_smoke import SECTION_MAP, send
from mp_scenario_server import scenario


def duel(args, mode, move):
    names = re.findall(r'^\s*([A-Z0-9_]+)\s*,',
                       (Path(__file__).resolve().parents[1] / 'codemp/game/anims.h').read_text()
                       .split('typedef enum', 1)[1], re.M)

    def setup(mod):
        kind = 'tavion_sith_sword' if move == 'heal' else 'tavion_scepter'
        keys = f'"NPC_type" "{kind}"'
        if move == 'heal':
            keys += ' "health" "100"'
        arena(mod, SECTION_MAP, [('spawner', keys, 965, 0)], wall=True)

    with scenario(args.game_data, args.build, args.results, SECTION_MAP, prepare=setup,
                  jar_sandbox=int(mode == 'sandbox'), g_gametype=6 if mode == 'teams' else 0,
                  d_npcfreeze=1, g_spawnInvulnerability=0, developer=1) as server:
        party = Party(server, 2, allow_down=True)
        seat = 1
        if mode == 'teams':
            seats = {team: int(n) for n, team in re.findall(r'ChangeTeam: (\d).*? -> (BLUE|RED)', party.log())}
            seat = seats['BLUE']
        foe, other = party.clients[seat], party.clients[1 - seat]
        if move == 'screen':
            # Align the two bodies. An offset on either side can let
            # the tip of the swinging weapon clear a shoulder.
            send(foe, 'setviewpos 656 0 25 0')
        else:
            send(foe, 'setviewpos 885 -106 25 90' if move == 'slam' else 'setviewpos 755 -106 25 90')
        send(other, 'setviewpos 965 185 25 270' if mode == 'teams' else 'setviewpos 1120 0 25 180')
        party.pump(.65)

        def armor(client):
            return int(client[2].request('campaignpack').split()[5])

        def health():
            match = re.search(r'health (\d+)/100\b', server.command('jar_squad'))
            assert match
            return int(match[1])

        initial = armor(foe), armor(other)
        assert min(initial) > 0
        if move == 'heal':
            send(foe, 'setviewpos 1005 0 25 180')
            party.controller = seat
            party.hold('look 965 0 48', .4)
            party.hold('gunshot 3 1 965 0 54 0 0 0', .35)
            party.pump(.5)
            injured = health()
            assert 0 < injured < 100
            send(foe, 'setviewpos 755 -106 25 90')
            party.pump(.65)
        x, y = map(float, party.latest[seat][19].split(',')[:2])
        if move == 'slam':
            assert abs(x - 885) < 1 and abs(y) < 25
        else:
            assert 200 < ((965 - x)**2 + y**2)**.5 < 220
            if move == 'screen':
                assert abs(y) < 1
        beam = move in ('beam', 'screen')
        server.send(f'rcon {server.password} set d_npcfreeze 0')
        samples = []
        phases = set()
        for _ in range(124):
            party.pump(.05)
            actors = [r for r in frame(foe)[2] if r[0] == 'npc']
            if not actors:
                continue
            pose = names[int(actors[0][13])]
            if move == 'screen' and pose == 'BOTH_SCEPTER_START' and pose not in phases:
                # Cross the beam after target selection. The ally should
                # block the shot and both players should keep their armor.
                send(other, 'setviewpos 800 0 25 0')
            phases.add(pose)
            samples.append((int(party.latest[seat][1]), pose, armor(foe), armor(other),
                            [float(x) for x in actors[0][5:8]], int(party.latest[seat][4])))
            if (beam and 'BOTH_SCEPTER_STOP' in phases or
                    move == 'slam' and 'BOTH_TAVION_SCEPTERGROUND' in phases and
                    pose != 'BOTH_TAVION_SCEPTERGROUND' or
                    move == 'heal' and 'BOTH_TAVION_SWORDPOWER' in phases and
                    pose != 'BOTH_TAVION_SWORDPOWER'):
                break
        (server.results/'samples.json').write_text(json.dumps(samples) + '\n')
        print(mode, move, samples[-1], flush=True)
        assert all(row[3] == initial[1] for row in samples)
        if move == 'heal':
            assert 'BOTH_TAVION_SWORDPOWER' in phases
            assert health() > injured
        else:
            loss = initial[0] - min(row[2] for row in samples)
            if move == 'screen':
                blocker = list(map(float, party.latest[1 - seat][19].split(',')[:2]))
                assert 830 < blocker[0] < 940 and abs(blocker[1]) < 5, blocker
                assert loss == 0 and samples[-1][5] > 0
            else:
                assert loss > 0
            if beam:
                assert {'BOTH_SCEPTER_START', 'BOTH_SCEPTER_HOLD', 'BOTH_SCEPTER_STOP'} <= phases
            else:
                assert 'BOTH_TAVION_SCEPTERGROUND' in phases


if __name__ == '__main__':
    ensure_test_desktop()
    options = arguments()
    for game in ('teams', 'ffa', 'sandbox'):
        moves = ['slam', 'beam', 'heal']
        if game == 'teams':
            moves.append('screen')
        for attack in moves:
            local = copy.copy(options)
            local.results = options.results / f'{game}-{attack}'
            duel(local, game, attack)
