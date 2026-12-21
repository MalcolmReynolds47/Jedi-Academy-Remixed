"""Check the train boarding marks, running poses and cut on two clients."""

import copy
import json
import math
import re
import time

from jar_test_desktop import ensure_test_desktop
from mp_arsenal_smoke import frame
from mp_campaign_play import Party, mission
from mp_local_lab import arguments


def boarding(options, rate):
    with mission(options, 't1_rail', sv_fps=rate) as server:
        party = Party(server, 2)
        party.pump(55, r'signal\( "boarder 1 go"')
        paths = [{}, {}]
        end = time.monotonic() + 7
        while time.monotonic() < end:
            party.pump(.018)
            for seat, client in enumerate(party.clients):
                now = int(party.latest[seat][1])
                for row in frame(client)[2]:
                    if row[0] == 'npc' and 7900 < float(row[5]) < 8800:
                        paths[seat].setdefault(row[1], {})[now] = [
                            *map(float, row[5:8]), *map(int, row[12:14])]
        (server.results / 'boarding.json').write_text(json.dumps(paths) + '\n')
        log = party.log()
        start = int(re.search(r'signal\( "boarder 1 go" \); \[(\d+)\]', log)[1])
        lead, corner = re.search(
            r'npc_boarder1\((\d+)\): set\( "SET_NAVGOAL", "boarderNav2" \); \[(\d+)\]', log).groups()
        cut = int(re.search(r'npc_boarder1\(\d+\): signal\( "introCam5" \); \[(\d+)\]', log)[1])
        print(rate, lead, int(corner) - start, cut - start, flush=True)
        # Solo crosses the first mark after about 1.2 s and cuts at 3.35 s.
        # The generic MP brake added almost half a second to the shot.
        assert abs(int(corner) - start - 1200) <= 125
        assert abs(cut - start - 3350) <= 200
        left, right = [path[lead] for path in paths]
        common = left.keys() & right.keys()
        assert len(common) >= 20 and all(left[t] == right[t] for t in common)
        for route in (left, right):
            samples = [v for t, v in route.items() if start <= t <= cut]
            assert min(math.dist(v[:3], (8232, -80, 664)) for v in samples) < 16
            assert min(math.dist(v[:3], (8624, -112, 664)) for v in samples) < 24
            # Crossing from one goal to the next must not insert a
            # walking cycle or a one-frame pistol stance.
            running = [v for t, v in route.items() if start + 400 <= t <= cut - 150]
            assert len(running) >= 30 and all(v[3:] == [1111, 1111] for v in running)


if __name__ == '__main__':
    ensure_test_desktop()
    args = arguments()
    args.players = 4
    for fps in (20, 30, 40, 60):
        case = copy.copy(args)
        case.results = args.results / str(fps)
        boarding(case, fps)
