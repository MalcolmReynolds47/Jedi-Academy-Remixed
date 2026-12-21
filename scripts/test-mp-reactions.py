"""Compare hit reactions from both seats, including a separate animation set."""

import copy
import json
import re

from jar_test_desktop import ensure_test_desktop
from mp_arsenal_smoke import frame
from mp_campaign_play import Party, arena, mission
from mp_local_lab import arguments
from mp_network_smoke import SECTION_MAP, send
from mp_scenario_server import scenario


def exercise(options, game):
    name = 'kor2' if game == 'campaign' else SECTION_MAP
    # Aim at both sides, alternating shooters. The rifle can move a
    # hand across the shot. Check the surface actually hit for each bolt.
    hits = [(0, 29), (0, 0), (13, 29), (13, 0), (0, 26)]
    center = (100, 102, 111, 112)
    # HL_* in g_local.h to the corresponding SP BOTH_PAIN* clips.
    choices = {1: (106,), 3: (105, 107), 4: (108,), 5: center,
               6: (101,), 7: (109, 110), 8: (95, 99),
               9: (97,), 10: (96,), 11: center,
               12: (103,), 13: (104,), 14: (103,), 15: (104,), 16: (98,)}

    def prepare(mod):
        actors = []
        for i in range(len(hits)):
            kind = 'hazardtrooper' if i == 4 else 'stcommander'
            keys = f'"NPC_type" "{kind}" "NPC_targetname" "test_target{i}" "health" "200"'
            actors.append(('spawner', keys, 800, 120 * i - 300))
        # Passive hazard armor deflects pistol bolts. Pick up a DEMP2
        # on the final firing mark to provoke a real impact instead.
        arena(mod, name, actors, extra_entities=[
            '{ "classname" "weapon_demp2" "origin" "570 180 32" }'])

    if game == 'campaign':
        match = mission(options, name, fixture=prepare, d_npcfreeze=1)
    else:
        match = scenario(options.game_data, options.build, options.results, name, prepare=prepare,
                         jar_sandbox=int(game == 'sandbox'), d_npcfreeze=1, developer=1)
    with match as server:
        server.command('set g_debugDamage 2')
        party = Party(server, 2)
        for client in party.clients:
            send(client, 'god')
            send(client, 'notarget')
        party.pump(.8)
        results = []
        for i, (offset, height) in enumerate(hits):
            y = 120 * i - 300
            party.controller = i % 2
            shooter = party.clients[party.controller]
            send(party.clients[1 - party.controller], 'setviewpos 200 -450 25 0')
            send(shooter, f'setviewpos 570 {y} 25 0')
            party.pump(.9)
            aim = f'800 {y + offset} {24 + height}'
            weapon = 9 if i == 4 else 4
            party.hold(f'gunshot {weapon} 0 ' + aim, .65)
            assert frame(shooter)[0] == weapon, (game, frame(shooter)[:2])
            party.hold(f'gunshot {weapon} 1 ' + aim, .08)
            party.pump(.19)
            poses = []
            for client in party.clients:
                target, = [a for a in frame(client)[2] if a[0] == 'npc' and abs(float(a[6]) - y) < 30]
                poses.append(list(map(int, target[12:14])))
            match = re.findall(rf'NPC reaction {target[1]} hit (-?\d+) anim (\d+)', party.log())
            assert len(match) == 1, (poses, match)
            location, animation = map(int, match[0])
            print(game, i, location, animation, poses, flush=True)
            assert poses == [[animation, animation]] * 2
            if i == 4:
                # The hazard trooper only has PAIN1-4.
                assert 95 <= animation <= 98
            elif location in choices:
                assert animation in choices[location]
            else:
                assert 95 <= animation <= 112
            results.append((location, animation, poses))
        assert any(row[0] in (3, 4) for row in results[:4])
        assert any(row[0] >= 9 for row in results[:4])
        (server.results / 'poses.json').write_text(json.dumps(results) + '\n')


if __name__ == '__main__':
    ensure_test_desktop()
    args = arguments()
    args.players = 4
    for mode in ('campaign', 'sandbox', 'ffa'):
        trial = copy.copy(args)
        trial.results = args.results / mode
        exercise(trial, mode)
