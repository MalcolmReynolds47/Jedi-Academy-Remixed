"""Compare two clients' scripted walk endpoints and timing with the solo shots."""

import copy
import json
import math
import time

from jar_test_desktop import ensure_test_desktop
from mp_arsenal_smoke import frame
from mp_campaign_play import Party, mission
from mp_local_lab import arguments


def walk(options, name, origin, target, clip, final, duration):
    with mission(options, name) as server:
        party = Party(server, 2)
        actors = [None, None]
        paths = [[], []]
        end = time.monotonic() + 40
        while time.monotonic() < end:
            party.pump(.02)
            for seat, client in enumerate(party.clients):
                now = int(party.latest[seat][1])
                for row in frame(client)[2]:
                    if row[0] != 'npc':
                        continue
                    point = tuple(map(float, row[5:8]))
                    if actors[seat] is None and math.dist(point, origin) < 3:
                        actors[seat] = row[1]
                    if row[1] != actors[seat]:
                        continue
                    path = paths[seat]
                    lower, upper = map(int, row[12:14])
                    if (path or lower == clip) and (not path or path[-1][0] != now):
                        path.append([now, lower, upper, *point])
            if all(path and path[-1][1:3] == [final, final] for path in paths):
                break
        (server.results / 'walk.json').write_text(json.dumps(paths) + '\n')
        for path in paths:
            assert path and path[-1][1:3] == [final, final], path[-2:]
            elapsed = path[-1][0] - path[0][0]
            distance = math.dist(path[-1][3:], target)
            print(name, elapsed, round(distance, 2), path[-1])
            # One 50 ms reference step at the faster walk is 3.2 units.
            assert abs(elapsed - duration) <= 250 and distance < 4
        assert abs(paths[0][-1][0] - paths[1][-1][0]) <= 100
        if name == 't1_inter':
            # The other actor's animation moves the eyes over 300 units
            # away from the entity origin. Facing the origin gives +70
            # degrees here, while the solo shot finishes near -30.
            party.pump(1.0)
            for seat, client in enumerate(party.clients):
                actor = next(row for row in frame(client)[2]
                             if row[0] == 'npc' and row[1] == actors[seat])
                yaw = (float(actor[17]) + 180) % 360 - 180
                print('View target', seat, round(yaw, 1))
                assert abs(yaw + 30) < 12


if __name__ == '__main__':
    ensure_test_desktop()
    args = arguments()
    args.players = 4
    for scene in (
        ('academy3', (-1344, -1338, 744), (-1297, -1494, 744), 1493, 922, 4000),
        ('t1_inter', (-296, -392, 88), (-168, -564, 88), 1102, 915, 3400),
        # The actor can reach the near edge even though a solid
        # surface blocks the final few units to the center.
        ('kor1', (220, 471, -1008), (204, 407, -1008), 1102, 915, 1000),
    ):
        case = copy.copy(args)
        case.results = args.results / scene[0]
        walk(case, *scene)
