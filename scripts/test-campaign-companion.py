"""Check the companion's first response against a ranged or saber opponent."""
import copy
import json

from jar_test_desktop import ensure_test_desktop
from mp_campaign_play import Party, arena, mission
from mp_local_lab import arguments
from mp_network_smoke import send


def opening(args, follow, distance, opponent, rate):
    def setup(mod):
        # Use the campaign's own leader assignment on a flat training map.
        script = ' "spawnscript" "vjun1/kyle_spawn"' if follow else ''
        ally = '"NPC_type" "jedi" "NPC_targetname" "kyle"' + script
        target = f'"NPC_type" "{opponent}" "NPC_targetname" "range_guard" "health" "500"'
        arena(mod, 'vjun1', [('spawner', ally, 1320, 0), ('spawner', target, 1320-distance, 0)])

    with mission(args, 'vjun1', fixture=setup, d_npcfreeze=1, g_npcspskill=2, sv_fps=rate) as server:
        party = Party(server, 2)
        for i, client in enumerate(party.clients):
            send(client, 'notarget')
            send(client, f'setviewpos 1540 {i*220} 25 180')
        party.pump(.7)
        start = int(party.latest[0][1])
        server.command('set d_npcfreeze 0')
        frames = []
        expected = distance * 4 if follow and distance >= 256 and opponent == 'stormtrooper' else 0
        while not frames or frames[-1][0] < expected + 1700:
            party.pump(.045)
            samples = []
            for client in party.clients:
                rows = client[2].request('arsenal').split()[3].split(';')
                actor, = [v for row in rows if (v := row.split(','))[0] == 'npc' and int(v[9]) == 18]
                samples.append((*map(float, actor[5:8]), *map(int, actor[12:14])))
            frames.append((int(party.latest[0][1])-start, *samples))
        (server.results / 'opening.json').write_text(json.dumps(frames) + '\n')
        if follow:
            assert '"SET_LEADER", "player"' in party.log()
        for seat in (1, 2):
            first = next(t for t, *players in frames
                         if abs(players[seat-1][0] - 1320) > 15 or abs(players[seat-1][1]) > 15)
            print(rate, follow, distance, opponent, seat, first, flush=True)
            assert expected - 50 <= first <= expected + 1000, (first, expected)


if __name__ == '__main__':
    ensure_test_desktop()
    options = arguments()
    options.players = 4
    for following, gap, guard, fps in ((True, 750, 'stormtrooper', 40),
                                       (False, 750, 'stormtrooper', 40),
                                       (True, 350, 'stormtrooper', 20),
                                       (True, 180, 'stormtrooper', 30),
                                       (True, 750, 'reborn_new', 60)):
        trial = copy.copy(options)
        trial.results = options.results / f'{int(following)}-{gap}-{guard}'
        opening(trial, following, gap, guard, fps)
