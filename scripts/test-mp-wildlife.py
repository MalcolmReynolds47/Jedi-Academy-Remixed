"""Check wildlife, an ordinary waiting mount and player control over the network."""
import copy
import json
import math
import time

from jar_test_desktop import ensure_test_desktop
from mp_arsenal_smoke import frame
from mp_campaign_play import arena, mission, Party
from mp_local_lab import arguments
from mp_network_smoke import SECTION_MAP, send
from mp_scenario_server import scenario


def animals(party, seat):
    return {int(row[1]): [*map(float, row[5:8]), int(row[12])]
            for row in frame(party.clients[seat])[2] if row[0] == 'npc' and row[9] == '53'}


def herd(options, mode, rate):
    name = 'vjun1' if mode == 'campaign' else SECTION_MAP

    def setup(mod):
        rows = [('Vehicle', f'"NPC_type" "{kind}" "NPC_targetname" "mount{i}"', 520, i*250)
                for i, kind in enumerate(['WildTauntaun']*3 + ['tauntaun'])]
        arena(mod, name, rows)

    settings = dict(d_npcfreeze=1, sv_fps=rate)
    if mode == 'campaign':
        match = mission(options, name, fixture=setup, **settings)
    else:
        match = scenario(options.game_data, options.build, options.results, name, prepare=setup,
                         developer=1, jar_sandbox=int(mode == 'sandbox'), **settings)

    with match as server:
        party = Party(server, 2)
        for i, client in enumerate(party.clients):
            send(client, f'setviewpos -350 {-180 + i * 360} 25 0')
        party.pump(.5)
        start = animals(party, 0)
        assert len(start) == 4, start
        waiting = max(start, key=lambda n: start[n][1])
        pack = sorted(set(start) - {waiting})
        server.command('set d_npcfreeze 0')
        paths = [{}, {}]
        end = time.monotonic() + 22
        while time.monotonic() < end:
            party.pump(.075)
            for i in (0, 1):
                now = int(party.latest[i][1])
                current = animals(party, i)
                if current.keys() == start.keys():
                    paths[i][now] = current
            if all(len(path) >= 60 and all(max(math.dist(sample[n][:2], start[n][:2])
                   for sample in path.values()) > 90 for n in pack) for path in paths):
                break
        (server.results / 'herd.json').write_text(json.dumps(paths))
        for path in paths:
            assert len(path) >= 50
            assert all(math.dist(sample[waiting][:2], start[waiting][:2]) < .01 for sample in path.values())
            for n in pack:
                assert max(math.dist(sample[n][:2], start[n][:2]) for sample in path.values()) > 90
                assert any(sample[n][3] in (1062, 1066) for sample in path.values())
            assert all(math.dist(sample[pack[0]][:2], sample[n][:2]) < 1000
                       for n in pack[1:] for sample in path.values())
        print(mode, rate, [len(path) for path in paths], pack, waiting)


def ride(options):
    def setup(mod):
        arena(mod, 'vjun1', [('Vehicle', '"NPC_type" "WildTauntaun"', 520, 0),
                             ('Vehicle', '"NPC_type" "WildTauntaun"', 520, 350)])

    with mission(options, 'vjun1', fixture=setup, d_npcfreeze=1) as server:
        party = Party(server, 2)

        def mount():
            return int(party.lead[2].request('mounts').split()[1])

        send(party.lead, 'setviewpos 520 -50 25 90')
        party.pump(.35)
        party.hold('use 520 0 38', .17)
        party.pump(.5)
        rider = mount()
        assert rider
        server.command('set d_npcfreeze 0')
        party.pump(1.4)
        initial = party.position()
        party.hold('move 127 0 0', 1.2)
        assert mount() == rider and math.dist(initial[:2], party.position()[:2]) > 200
        party.hold('move -127 0 0', 1.3)
        party.pump(.5)
        party.hold('use 510 0 42', .16)
        party.pump(1.2)
        assert mount() == 0
        print('Boarded, steered and dismounted', rider)


def hillside(options, rate):
    with mission(options, 'hoth2', sv_fps=rate) as server:
        party = Party(server, 2, allow_down=True)
        party.pump(3)
        party.vote_skip()
        party.pump(2)
        samples = [[], []]
        while len(samples[0]) < 164:
            party.pump(.125)
            for seat, series in enumerate(samples):
                series.append(animals(party, seat))
        (server.results / 'slopes.json').write_text(json.dumps(samples))
        for series in samples:
            actors = {n for shot in series for n in shot}
            assert len(actors) >= 3
            for n in actors:
                trail = [shot[n] for shot in series if n in shot]
                # No humanoid jump or landing clip should replace an
                # animal's gait when a crest briefly breaks contact.
                assert all(s[3] in (1062, 1066, 1082) for s in trail), (n, set(s[3] for s in trail))
        print('Hoth', rate, [sum(map(len, shots)) for shots in samples])


if __name__ == '__main__':
    ensure_test_desktop()
    args = arguments()
    args.players = 4
    for mode, rate in [('campaign', 20), ('sandbox', 30), ('ffa', 60), ('campaign', 40)]:
        trial = copy.copy(args)
        trial.results = args.results / f'{mode}-{rate}'
        herd(trial, mode, rate)
    trial = copy.copy(args)
    trial.results = args.results / 'rider'
    ride(trial)
    for rate in (40, 60):
        trial = copy.copy(args)
        trial.results = args.results / f'hillside-{rate}'
        hillside(trial, rate)
