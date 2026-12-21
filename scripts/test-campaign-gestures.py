"""Check idle gestures, their interruption and held poses on independent clients."""
import json
import time

from jar_test_desktop import ensure_test_desktop
from mp_arsenal_smoke import frame
from mp_campaign_play import Party, mission
from mp_local_lab import arguments


def gestures(options):
    with mission(options, 't1_inter') as server:
        party = Party(server, 2)
        history = [{}, {}]
        end = time.monotonic() + 16
        while time.monotonic() < end:
            party.pump(.025)
            for seat, client in enumerate(party.clients):
                now = int(party.latest[seat][1])
                for row in frame(client)[2]:
                    if row[0] != 'npc' or abs(float(row[5]) + 64) > 1:
                        continue
                    # Match the two standing actors by their marks.
                    # Entity numbers can change on a reload.
                    y = round(float(row[6]))
                    if y not in (-144, -272):
                        continue
                    poses = history[seat].setdefault(y, [])
                    legs, torso = map(int, row[12:14])
                    if not poses or poses[-1][1:] != [legs, torso]:
                        poses.append([now, legs, torso])

        (server.results / 'gestures.json').write_text(json.dumps(history) + '\n')
        print('Idle and scripted gestures', history)
        starts = []
        for actors in history:
            for y in (-144, -272):
                idle = next(t for t, lower, upper in actors[y] if lower == upper == 916)
                # A full idle lasts more than seven seconds. The next
                # scripted gesture must interrupt it on the second actor.
                next_pose = next((t, a, b) for t, a, b in actors[y] if t > idle)
                if y == -144:
                    assert 7200 <= next_pose[0] - idle <= 7700 and next_pose[1:] == (915, 915)
                else:
                    starts.append(idle)
                    assert next_pose[1:] == (1493, 1493) and next_pose[0] - idle < 7200
                    assert actors[y][-1][1:] == [1493, 1493]
        assert abs(starts[0] - starts[1]) <= 150


if __name__ == '__main__':
    ensure_test_desktop()
    args = arguments()
    args.players = 4
    gestures(args)
