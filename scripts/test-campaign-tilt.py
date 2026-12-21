"""A newly materialized actor must play the long idle while looking up."""

import json
import math
import time

from jar_test_desktop import ensure_test_desktop
from mp_arsenal_smoke import frame
from mp_campaign_play import Party, mission
from mp_local_lab import arguments


def run(options):
    with mission(options, 't3_hevil') as server:
        party = Party(server, 2)
        party.pump(40, r'npc_introFakePlayer\(\d+\): set\( "SET_DPITCH"')
        history = [{}, {}]
        end = time.monotonic() + 4.2
        while time.monotonic() < end:
            party.pump(.025)
            for n, client in enumerate(party.clients):
                now = int(party.latest[n][1])
                for row in frame(client)[2]:
                    if row[0] != 'npc' or row[9] != '18':
                        continue
                    if math.dist(tuple(map(float, row[5:7])), (304, -2256)) > 1:
                        continue
                    pitch = (float(row[16]) + 180) % 360 - 180
                    history[n][now] = [pitch, int(row[12]), int(row[13])]

        (server.results / 'tilt.json').write_text(json.dumps(history) + '\n')
        for samples in history:
            points = list(samples.values())
            print('Glance', len(samples), points[:1], points[-1:])
            assert len(points) > 40 and max(samples) - min(samples) > 3100
            assert points[0][0] > -12 and points[-1][0] <= -30
            # The actor can materialize one snapshot before the idle begins.
            assert all(row[1:] == [916, 916] for t, row in samples.items() if t > min(samples) + 180)


if __name__ == '__main__':
    ensure_test_desktop()
    args = arguments()
    args.players = 4
    run(args)
