"""Remote snapshots for the Noghri gas projectile and lingering damage."""
import copy
import json
import re

from jar_test_desktop import ensure_test_desktop
from mp_arsenal_smoke import frame
from mp_campaign_play import Party, arena, mission
from mp_local_lab import arguments
from mp_network_smoke import SECTION_MAP, send
from mp_scenario_server import scenario


def cloud(args, mode):
    name = 'academy1' if mode == 'campaign' else SECTION_MAP

    def setup(mod):
        arena(mod, name, [('spawner', '"NPC_type" "noghri"', 1500, 0),
                          ('spawner', '"NPC_type" "r2d2" "spawnflags" "32"', 1094, 56)], wall=True)

    settings = dict(g_npcspskill=3, d_npcfreeze=1)
    if mode == 'campaign':
        match = mission(args, name, fixture=setup, **settings)
    else:
        match = scenario(args.game_data, args.build, args.results, name, prepare=setup,
                         jar_sandbox=int(mode == 'sandbox'), developer=1, **settings)
    with match as server:
        party = Party(server, 2, allow_down=True)
        covered, near = party.clients
        send(near, 'setviewpos 1100 0 25 180')
        send(covered, 'setviewpos 1000 0 25 0')
        party.pump(3.6)
        actors = frame(near)[2]
        droid, = [r[1] for r in actors if r[0] == 'npc' and 1080 <= float(r[5]) < 1120]

        def health():
            return int(re.search(r'NPC ' + droid + r' target .*? health (\d+)/', server.command('jar_squad'))[1])

        before = health()
        server.command('set d_npcfreeze 0')
        first = None
        samples = []
        for _ in range(450):
            party.pump(.04)
            now = int(party.latest[1][1])
            shots = [r[1] for r in frame(near)[2] if r[0] == 'missile']
            stats = [tuple(map(int, c[2].request('campaignpack').split()[4:6])) for c in party.clients]
            samples.append((now, shots, *stats))
            if shots and first is None:
                first = now
                send(near, 'notarget')
                server.command('set d_npcfreeze 1')
            if first and now - first > 4200:
                break
        (server.results/'gas.json').write_text(json.dumps(samples) + '\n')
        assert first is not None
        after = health()
        tail = [s for s in samples if s[0] >= first + 800]
        print(mode, first, before, after, tail[0], tail[-1], flush=True)
        assert before == after
        # Sandbox and FFA lose one point of overhealth per second.
        assert samples[0][2][1] == tail[-1][2][1]
        assert tail[0][2][0] - tail[-1][2][0] <= 4
        assert tail[0][3][0] - tail[-1][3][0] > 8
        assert tail[0][3][1] == tail[-1][3][1]
        settled = [s[3] for s in tail if s[0] >= first + 3300]
        assert len(set(settled)) == 1


if __name__ == '__main__':
    ensure_test_desktop()
    options = arguments()
    options.players = 4
    for game in ('campaign', 'sandbox', 'ffa'):
        trial = copy.copy(options)
        trial.results = options.results/game
        cloud(trial, game)
