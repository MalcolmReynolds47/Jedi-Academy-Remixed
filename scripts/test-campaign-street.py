"""Check both walkers take the authored bend between the market stalls."""

import json
import time

from jar_test_desktop import ensure_test_desktop
from mp_arsenal_smoke import frame
from mp_campaign_play import mission, Party
from mp_local_lab import arguments


def market(options):
    with mission(options, 't1_sour') as server:
        party = Party(server, 2)
        ends = [{}, {}]
        actors = [{}, {}]
        approaches = [{}, {}]
        arrived = [{}, {}]
        poses = [set(), set()]
        end = time.monotonic() + 30
        while time.monotonic() < end:
            party.pump(.025)
            for seat, client in enumerate(party.clients):
                for row in frame(client)[2]:
                    if row[0] != 'npc':
                        continue
                    x, y, z = map(float, row[5:8])
                    if abs(z - 24) > 2:
                        continue
                    pair = tuple(map(int, row[12:14]))
                    now = int(party.latest[seat][1])
                    if pair == (1102, 1102) and 5990 < x <= 6115 and -3590 <= y < -3100:
                        approaches[seat].setdefault(row[1], []).append((now, x, y))
                    # The two actors pause at neighboring marks, then
                    # depart about a second apart for different goals.
                    if pair == (915, 915):
                        for k, (px, py) in enumerate(((5975, -3609), (6029, -3584))):
                            if abs(x - px) < 8 and abs(y - py) < 8:
                                actors[seat][row[1]] = k
                                arrived[seat].setdefault(k, now)
                    if row[1] not in actors[seat]:
                        continue
                    poses[seat].add(pair)
                    k = actors[seat][row[1]]
                    if x <= 5930 and k not in ends[seat]:
                        ends[seat][k] = (x, y)
            if all(len(record) == 2 for record in ends):
                break
        for seat, actors_by_id in enumerate(actors):
            # The rear walker follows the lead around a stall, pauses,
            # then departs. A detour used to delay the pause by a second.
            tail, = [key for key, role in actors_by_id.items() if role == 1]
            walk = approaches[seat][tail]
            duration = arrived[seat][1] - walk[0][0]
            print('Approach', seat, duration, walk[::25])
            assert 5700 < duration < 7050
            assert min(x for _, x, y in walk if y > -3190) > 6078
        print('Street marks', ends, poses)
        (server.results / 'street.json').write_text(json.dumps(ends) + '\n')
        for record, seen in zip(ends, poses):
            assert len(record) == 2 and (1102, 1102) in seen, record
            assert (916, 916) not in seen
            assert abs(record[0][1] + 3556) < 20 and abs(record[1][1] + 3504) < 20

        # The blaster covers the doorway while a runner leaves the room.
        # Two other shooters on this map track different targets. A shared
        # client redirected the blaster and killed the runner before his cue.
        party.pump(70, r'npc_jawa_intro_1\(\d+\): set\( "SET_ORIGIN"')
        shots = [{}, {}]
        paths = [[], []]
        end = time.monotonic() + 26
        while time.monotonic() < end:
            party.pump(.03)
            for seat, client in enumerate(party.clients):
                for row in frame(client)[2]:
                    if row[0] not in ('npc', 'missile'):
                        continue
                    x, y, z = map(float, row[5:8])
                    if row[0] == 'missile' and 10100 < x < 10175 and -6070 < y < -6000:
                        shots[seat][row[8]] = (x, y, z, *map(float, row[9:12]))
                    if row[0] == 'npc' and row[9] == '50' and 10135 < x < 10290 and -6680 < y < -6100:
                        paths[seat].append((row[1], int(row[12]), x, y, z))
            if all(any(a[3] < -6580 for a in path) for path in paths):
                break
        log = party.log()
        assert 'introjawanav1' in log and not any('Kill:' in line and 'npc_jawa_intro_1' in line
                                                 for line in log.splitlines())
        (server.results / 'doorway.json').write_text(json.dumps([shots, paths]) + '\n')
        for bolts, path in zip(shots, paths):
            print('Doorway', len(bolts), list(bolts.values())[:3], path[::80])
            assert len(bolts) >= 3
            for x, y, z, dx, dy, dz in bolts.values():
                assert abs(x - 10136) <= 1 and abs(y + 6032) <= 1 and abs(z - 352) <= 1
                assert dy < 0 and 0.06 < dx / -dy < .3
            assert any(a[1] == 1117 and a[3] < -6530 for a in path)


if __name__ == '__main__':
    ensure_test_desktop()
    args = arguments()
    args.players = 4
    market(args)
