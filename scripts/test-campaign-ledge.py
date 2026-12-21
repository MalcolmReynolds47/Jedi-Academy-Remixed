"""The rescue opening must keep the performer on the pipe on both clients."""

import time

from jar_test_desktop import ensure_test_desktop
from mp_arsenal_smoke import frame
from mp_campaign_play import Party, mission
from mp_local_lab import arguments


def opening(options):
    with mission(options, 't2_rancor') as server:
        party = Party(server, 2)
        actors = [None, None]
        records = [[], []]
        end = time.monotonic() + 24
        while time.monotonic() < end:
            party.pump(.05)
            for seat, client in enumerate(party.clients):
                now = int(party.latest[seat][1])
                for row in frame(client)[2]:
                    if row[0] != 'npc':
                        continue
                    x, y, z = map(float, row[5:8])
                    if actors[seat] is None and abs(x + 873) < 2 and abs(y - 1036) < 2:
                        actors[seat] = row[1]
                    if actors[seat] != row[1]:
                        continue
                    assert abs(x + 873) < 2 and abs(y - 1036) < 2 and abs(z - 1724) < 1, row
                    lower, upper = map(int, row[12:14])
                    if lower == 1493 or upper == 1493:
                        assert lower == upper, row
                        records[seat].append(now)
            if all(r and r[-1] - r[0] > 6000 for r in records):
                assert actors[0] == actors[1]
                print('Held pipe pose', actors, [r[-1] - r[0] for r in records])
                return
        raise AssertionError((actors, [len(r) for r in records]))


if __name__ == '__main__':
    ensure_test_desktop()
    args = arguments()
    args.players = 4
    opening(args)
