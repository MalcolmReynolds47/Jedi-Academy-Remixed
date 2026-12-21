"""Check rifle stances and running animations in the train sequence."""

import collections
import json
import time

from jar_test_desktop import ensure_test_desktop
from mp_arsenal_smoke import frame
from mp_campaign_play import mission, Party
from mp_local_lab import arguments


def train(options):
    with mission(options, 't1_rail') as server:
        party = Party(server, 2)
        seen = [collections.Counter() for _ in party.clients]
        actors = [{} for _ in party.clients]
        last = [-1, -1]
        end = time.monotonic() + 44
        while time.monotonic() < end:
            party.pump(.025)
            for seat, client in enumerate(party.clients):
                now = int(party.latest[seat][1])
                if now <= last[seat]:
                    continue
                last[seat] = now
                for row in frame(client)[2]:
                    if row[0] != 'npc':
                        continue
                    x, y, z = map(float, row[5:8])
                    if abs(z - 664) > 3:
                        continue
                    for name, cx, cy in [('sniper', 7924, -48), ('first', 8144, 120), ('second', 8088, 128)]:
                        if abs(x - cx) < 24 and abs(y - cy) < 40:
                            actors[seat].setdefault(row[1], name)
                    role = actors[seat].get(row[1])
                    lower, upper = map(int, row[12:14])
                    if role == 'sniper' and (lower, upper) in ((920, 1402), (921, 921)):
                        seen[seat]['ready' if lower == 920 else 'idle'] += 1
                    if role in ('first', 'second') and lower == 1111:
                        seen[seat][role if upper == lower else 'split'] += 1
            if all(min(count[k] for k in ('first', 'second', 'ready', 'idle')) >= 10 for count in seen):
                break
        print('Rifle poses', seen)
        (server.results / 'poses.json').write_text(json.dumps(seen) + '\n')
        for count in seen:
            assert min(count[k] for k in ('first', 'second', 'ready', 'idle')) >= 10, count
            assert not count['split'], count


def still(options, name, xy, expected):
    seen = [collections.Counter(), collections.Counter()]
    last = [-1, -1]

    class Opening(Party):
        # The first client can already see actors during the second
        # client's connection. Inspect each distinct opening snapshot.
        def pump(self, seconds):
            until = time.monotonic() + seconds
            while time.monotonic() < until:
                super().pump(.023)
                for seat, client in enumerate(self.clients):
                    if seat not in self.latest or last[seat] == self.frames[seat]:
                        continue
                    last[seat] = self.frames[seat]
                    for row in frame(client)[2]:
                        if row[0] != 'npc' or tuple(round(float(v)) for v in row[5:7]) != xy:
                            continue
                        seen[seat][tuple(map(int, row[12:14]))] += 1

    with mission(options, name) as server:
        party = Opening(server, 2)
        end = time.monotonic() + 65
        while time.monotonic() < end:
            party.pump(.05)
            if all(min(count[pose] for pose in expected) >= 10 for count in seen):
                print(name, xy, seen, flush=True)
                return
        raise AssertionError((name, xy, seen))


if __name__ == '__main__':
    ensure_test_desktop()
    args = arguments()
    args.players = 4
    train(args)
    # The Imperial rests his weapon during the first pan. The bowcaster
    # carrier shifts from a relaxed stance into a full-body idle.
    still(args, 't2_dpred', (-878, 318), [(922, 922)])
    # The crash survivor starts ready, lowers the pistol and shifts weight.
    still(args, 'yavin1b', (-32, -4152), [(920, 1401), (920, 1405), (921, 921)])
    still(args, 't1_sour', (10128, -6256), [(920, 1406), (921, 921)])
