"""Observe the saber cue and full-body draw from both seats on Tanaab."""

import json
import time

from jar_test_desktop import ensure_test_desktop
from mp_arsenal_smoke import frame
from mp_campaign_play import mission, Party
from mp_local_lab import arguments


def check_draw(options):
    with mission(options, 't3_stamp') as server:
        party = Party(server, 2)
        actors = [None, None]
        seen = [[], []]
        beast = [[], []]
        settled = [[], []]
        stopped = [None, None]
        end = time.monotonic() + 54
        while time.monotonic() < end:
            party.pump(.025)
            for seat, client in enumerate(party.clients):
                now = int(party.latest[seat][1])
                for row in frame(client)[2]:
                    if row[0] != 'npc':
                        continue
                    x, y, z = map(float, row[5:8])
                    legs, torso = map(int, row[12:14])
                    if row[9] == '54' and abs(x - 858) < 10 and abs(y - 1509) < 10:
                        # The creature uses one root animation, with no
                        # independent lumbar channel on this skeleton.
                        if not beast[seat] or beast[seat][-1] != legs:
                            beast[seat].append(legs)
                        continue
                    if actors[seat] is None and (legs, torso) == (915, 915):
                        if abs(x - 1205) < 30 and abs(y - 580) < 20 and abs(z - 88) < 3:
                            actors[seat] = row[1]
                    if row[1] != actors[seat]:
                        continue
                    if not settled[seat] and 700 < x < 860 and (legs, torso) == (917, 917):
                        stopped[seat] = [x, y]
                    # At the final cut the actor lands two units above
                    # the floor. A spurious launch used to repeat forever.
                    if abs(x - 440) < 3 and abs(y - 456) < 3:
                        if not settled[seat] or settled[seat][-1][0] < now:
                            settled[seat].append([now, legs, torso, z])
                    elif not seen[seat] or seen[seat][-1][1:] != [legs, torso]:
                        if not seen[seat] or seen[seat][-1][1:] != [1114, 1114]:
                            seen[seat].append([now, legs, torso])
            if all(any(legs == torso and legs in (918, 919)
                       for now, legs, torso, z in rows) for rows in settled):
                break
        print('Saber cue', actors, seen, 'landing samples', list(map(len, settled)))
        print('Creature', beast)
        record = dict(draw=seen, landing=settled, stopped=stopped, creature=beast)
        (server.results / 'draw.json').write_text(json.dumps(record) + '\n')
        assert actors[0] and actors[0] == actors[1]
        for poses in beast:
            assert 917 in poses and 1494 in poses and poses.index(917) < poses.index(1494)
        for events in seen:
            assert [e[1:] for e in events] == [[915, 915], [927, 927], [917, 917], [1114, 1114]]
            assert 600 <= events[2][0] - events[1][0] <= 900
            assert 1300 <= events[3][0] - events[1][0] <= 1800
        # Compare the end of the run before the cut. An early stop
        # can start a random idle as the actor lands in the next shot.
        for point in stopped:
            assert point and abs(point[0] - 792.34) < 3 and abs(point[1] - 559.74) < 3, stopped
        for rows in settled:
            assert rows[0][1:3] == [917, 917], rows[:3]
            assert len(rows) >= 15 and rows[-1][0] - rows[0][0] >= 2000
            for now, legs, torso, z in rows:
                if 200 <= now - rows[0][0] <= 2000:
                    assert (legs, torso) == (917, 917) and abs(z - 88.125) < .15, rows
            # The run order takes precedence over the earlier walk.
            # A stationary saber idle should resume after the cut.
            assert any(legs == torso and legs in (918, 919) and now - rows[0][0] >= 4800
                       for now, legs, torso, z in rows), rows[-4:]


def check_hilt(options):
    # This officer receives the protagonist's saber. He carries it
    # unlit and never gets an activation cue during this walk.
    with mission(options, 't2_dpred') as server:
        party = Party(server, 2)
        party.pump(42, r'npc_rax\(\d+\): set\( "SET_WEAPON", "WP_SABER"')
        poses = [[], []]
        end = time.monotonic() + 9
        while time.monotonic() < end:
            party.pump(.025)
            for seat, client in enumerate(party.clients):
                for row in frame(client)[2]:
                    if row[0] != 'npc' or row[2] != '3':
                        continue
                    x, y, z = map(float, row[5:8])
                    if -2090 < x < -1960 and -4020 < y < -3940 and abs(z - 24) < 2:
                        state = (int(row[12]), int(row[13]), int(row[15]))
                        if not poses[seat] or poses[seat][-1][1:] != state:
                            poses[seat].append((int(party.latest[seat][1]), *state))
            if all(trace and trace[-1][1:3] == (915, 915) and any(s[1] == 1102 for s in trace)
                   for trace in poses):
                break
        print('Saber handoff', [trace[:12] for trace in poses])
        (server.results / 'handoff.json').write_text(json.dumps(poses) + '\n')
        for trace in poses:
            assert all(s[3] == 2 for s in trace)
            assert [s[1:3] for s in trace] == [(922, 922), (1102, 1102), (915, 915)]


if __name__ == '__main__':
    ensure_test_desktop()
    args = arguments()
    args.players = 4
    check_draw(args)
    check_hilt(args)
