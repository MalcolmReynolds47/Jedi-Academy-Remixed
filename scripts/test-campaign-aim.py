"""Check an animated rifle during the last airborne shot of the introduction."""

import copy
import json
import math
import re
import time

from jar_test_desktop import ensure_test_desktop
from mp_arsenal_smoke import frame
from mp_campaign_play import mission, Party
from mp_local_lab import arguments


def run(options, rate):
    with mission(options, 't3_bounty', sv_fps=rate) as server:
        party = Party(server, 2)
        party.pump(85, r'bobafett\(\d+\): set\( "SET_BOBA_JET_PACK", "true"')
        shots = [{}, {}]
        actors = [[], []]
        end = time.monotonic() + 5
        while time.monotonic() < end:
            party.pump(.016)
            for n, client in enumerate(party.clients):
                t = int(party.latest[n][1])
                for row in frame(client)[2]:
                    if row[0] == 'missile':
                        shots[n].setdefault(row[8], (t, row))
                    elif row[0] == 'npc' and row[9] == '52' and not (int(row[14]) & 256):
                        actors[n].append((t, row))
        (server.results / 'rifle.json').write_text(json.dumps([shots, actors]) + '\n')
        # Measure against the start of the held animation, independent
        # of loading time or the server's first snapshot.
        start = int(re.search(r'SET_ANIM_BOTH", "BOTH_CIN_3".*?\[(\d+)\]', party.log())[1])
        assert shots[0].keys() == shots[1].keys()
        for bolts, frames in zip(shots, actors):
            assert len(bolts) == 1
            t, bolt = next(iter(bolts.values()))
            position = tuple(map(float, bolt[5:8]))
            direction = tuple(float(x) / 2300 for x in bolt[9:12])
            print('Rifle', rate, int(bolt[8]) - start, position, direction, len(frames))
            # The SP gun is over 200 units from the actor's stationary
            # origin. A shot from the standing position misses the set.
            assert math.dist(position, (-3927, -240, 574)) < 3
            assert math.dist(direction, (.17, -.685, -.71)) < .025
            assert bolt[2] == '5' and bolt[12] == '0'
            assert abs(int(bolt[8]) - start - 19250) <= 35
            assert frames and frames[0][0] < t - 500 and frames[-1][0] > t + 500
            assert all(row[12:14] == ['1495', '1495'] for _, row in frames)


if __name__ == '__main__':
    ensure_test_desktop()
    args = arguments()
    args.players = 4
    for rate in (20, 30, 40, 60):
        trial = copy.copy(args)
        trial.results = args.results / str(rate)
        run(trial, rate)
