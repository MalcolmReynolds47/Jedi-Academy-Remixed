"""Native escort and combat outside the origin-centered search box."""
import copy
import json
import math

from jar_test_desktop import ensure_test_desktop
from mp_arsenal_smoke import frame
from mp_campaign_play import Party, arena, mission
from mp_local_lab import arguments
from mp_network_smoke import SECTION_MAP, send
from mp_scenario_server import scenario


def trial(args, mode, behavior, seat):
    name = 'academy1' if mode == 'campaign' else SECTION_MAP
    kind = 'remote' if behavior == 'attack' else 'seeker'

    def setup(mod):
        actors = [('spawner', f'"NPC_type" "{kind}"', 2480, 0)]
        if behavior == 'defend':
            actors.append(('spawner', '"NPC_type" "minemonster" "NPC_targetname" "rival" '
                           '"spawnflags" "32"', 1820, 0))
        arena(mod, name, actors)

    settings = dict(d_npcfreeze=1, g_spawnInvulnerability=0)
    if mode == 'campaign':
        match = mission(args, name, fixture=setup, **settings)
    else:
        match = scenario(args.game_data, args.build, args.results, name, prepare=setup,
                         jar_sandbox=int(mode == 'sandbox'), developer=1, **settings)
    with match as server:
        party = Party(server, 2)
        near, far = party.clients[seat], party.clients[1 - seat]
        send(near, 'setviewpos 1910 160 25 0')
        send(far, 'setviewpos 420 40 25 0')
        party.pump(.8)
        initial = frame(near)[2]
        drone = next(int(r[1]) for r in initial if r[0] == 'npc' and int(r[9]) == 41)
        expected = -1
        if behavior == 'defend':
            expected = next(int(r[1]) for r in initial if r[0] == 'npc' and int(r[9]) == 26)
        elif behavior == 'attack':
            expected = seat

        server.command('set d_npcfreeze 0')
        start = int(party.latest[seat][1])
        shots = set()
        route = []
        while int(party.latest[seat][1]) - start < 4300:
            party.pump(.08)
            for row in frame(near)[2]:
                if row[0] == 'missile' and int(row[2]) == 5:
                    shots.add(int(row[1]))
                if row[0] == 'npc' and int(row[1]) == drone:
                    route.append(tuple(map(float, row[5:8])))
        report = server.command('jar_squad')
        assert f'NPC {drone} target {expected} ' in report, (expected, report)
        assert len(route) > 10
        assert bool(shots) == (behavior != 'escort'), (behavior, shots)
        if behavior == 'escort':
            pos = list(map(float, party.latest[seat][19].split(',')[:3]))
            assert math.dist(route[-1][:2], pos[:2]) < 125 and route[-1][2] > pos[2] + 12
        result = dict(mode=mode, activity=behavior, seat=seat, target=expected,
                      bolts=len(shots), distance=round(math.dist(route[0], route[-1])))
        (server.results / 'flight.json').write_text(json.dumps(result) + '\n')
        print(result, flush=True)


if __name__ == '__main__':
    ensure_test_desktop()
    options = arguments()
    options.players = 4
    for index, game in enumerate(('campaign', 'sandbox', 'ffa')):
        for task in ('escort', 'defend', 'attack'):
            case = copy.copy(options)
            case.results = options.results / f'{game}-{task}'
            trial(case, game, task, 1 - index % 2)
