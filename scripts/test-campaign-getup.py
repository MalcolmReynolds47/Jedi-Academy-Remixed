# SPDX-License-Identifier: GPL-2.0-only
"""Compare four campaign get-ups from a single scepter slam, without cheats.

One player strafes, two hold diagonals and one waits for the automatic get-up.
The party walks into a trigger in a test room using the first Korriban boss.
"""
import argparse
import json
import math
from pathlib import Path
import re
import time

from jar_test_desktop import ensure_test_desktop, require_private_desktop
import mp_campaign_play as campaign
from mp_campaign_rules import party_items


SEATS = range(4)
HEADER = Path(campaign.__file__).resolve().parents[1] / 'codemp/game/anims.h'
ANIMS = re.findall(r'^\s*([A-Z0-9_]+)\s*,', HEADER.read_text().split('typedef enum', 1)[1], re.M)
DOWN = 'BOTH_KNOCKDOWN1'
CAST = 'Campaign scepter slam started'
IMPACT = 'Campaign scepter slam landed'


def room(mod):
    # Spawn only when the front player reaches the brush at x=400.
    campaign.exit_arena(mod, 'kor2', '{ "classname" "NPC_spawner" "targetname" "go" '
                        '"NPC_type" "tavion_scepter" "NPC_targetname" "npc_tavion_firstboss_LS" '
                        '"deathscript" "kor2/midboss_ls" "origin" "468 0 36" "angle" "180" }')


class Party(campaign.Party):
    def __init__(self, server):
        self.moves = {}
        self.held = {}
        self.issued = [set() for n in SEATS]
        profiles = {n: ('kyle/default', 'single_1', str(n + 1), str(n + 1)) for n in SEATS}
        super().__init__(server, 4, appearances=profiles)
        assert [c[3]['slot'] for c in self.clients] == list(SEATS)
        for client in self.clients:
            client[2].request('saberstate')

    def action(self, n):
        if n in self.held:
            self.issued[n].add(int(self.latest[n][1]))
            f, s = self.held[n]
            return f'move {f} {s} 0'
        return self.moves.get(n, 'move 0 0 0')

    def point(self, n):
        return tuple(map(float, self.latest[n][19].split(',')[:2]))

    def approach(self, goals):
        def axis(delta):
            return round(max(-127, min(127, 1.7 * delta)))

        until = time.monotonic() + 5
        while time.monotonic() < until:
            moving = False
            for n, (tx, ty) in goals.items():
                x, y = self.point(n)
                f = s = 0
                if max(abs(tx - x), abs(ty - y)) > 12:
                    f, s = axis(tx - x), axis(y - ty)
                    moving = True
                self.moves[n] = f'gunshot 3 0 {x+1024:.1f} {y:.1f} 48 {f} {s} 0'
            self.pump(.025)
            if not moving:
                break
        self.moves.clear()
        self.pump(.35)
        assert all(math.dist(self.point(n), xy) < 35 for n, xy in goals.items()), goals

    def observe(self, inputs):
        rows = [{} for n in SEATS]
        finished = {}
        until = time.monotonic() + 9
        while time.monotonic() < until:
            for n, client in enumerate(self.clients):
                tick = int(self.latest[n][1])
                if tick in rows[n]:
                    continue
                state = client[2].request('saberstate').split()
                assert int(state[1]) == tick and int(state[3]) == n
                pose = ANIMS[int(state[8])]
                events = (e.split(',') for e in state[10].split(';'))
                peers = {int(e[1]): ANIMS[int(e[4])] for e in events if e[0] == 'actor'}
                rows[n][tick] = (pose, int(state[2]), peers)
                if pose == DOWN and n not in finished:
                    self.held[n] = inputs[n]
                elif n in self.held:
                    del self.held[n]
                    finished[n] = tick
            if len(finished) == 4 and min(max(r) for r in rows) > max(finished.values()) + 150:
                break
            self.pump(.010)
        return rows


def recoveries(rows, inputs, issued):
    results = []
    for n, view in enumerate(rows):
        down = next(t for t, r in view.items() if r[0] == DOWN)
        up = next(t for t, r in view.items() if t > down and r[0] != DOWN)
        pose = view[up][0]
        # Count distinct sent command times acknowledged by the player's snapshots.
        acks = issued[n] & {r[1] for t, r in view.items() if down <= t <= up}
        peer_ticks = [next((t for t, r in other.items() if up <= t <= up + 100 and r[2].get(n) == pose), None)
                      for i, other in enumerate(rows) if i != n]
        times = [t for t in view if down <= t <= up]
        worst = max(b - a for a, b in zip(times, times[1:]))
        results.append(dict(seat=n, input=inputs[n], down=down, up=up, elapsed=up-down, motion=pose,
                            acknowledged=len(acks), peers=peer_ticks, maxGap=worst))
    return results


def check(results):
    times = [r['down'] for r in results]
    assert max(times) - min(times) <= 100, results
    for r in results:
        assert r['acknowledged'] >= 8 and all(r['peers']) and r['maxGap'] <= 150, r
        f, s = r['input']
        if f or s:
            # Solo checks forward and back before the sideways component.
            direction = ('F' if f > 0 else 'B') if f else ('R' if s > 0 else 'L')
            assert r['motion'] == 'BOTH_GETUP_BROLL_' + direction and 900 <= r['elapsed'] <= 1350, r
        else:
            assert r['motion'] == 'BOTH_GETUP1' and 4850 <= r['elapsed'] <= 5400, r


def run(args):
    rules = '8822:74:0' if args.seeded else None
    with campaign.mission(args, 'kor2', fixture=room, cheats=False, remix=rules, sv_fps=args.rate) as server:
        p = Party(server)
        items = party_items(p.clients, rules)
        front = max(SEATS, key=lambda n: p.point(n)[0])
        seats = [front] + sorted((n for n in SEATS if n != front), key=lambda n: p.point(n)[1])
        p.approach(dict(zip(seats, ((308, 0), (256, -121), (209, 0), (256, 121)))))
        assert CAST not in p.log()
        p.approach({front: (398, 0)})
        p.pump(4, CAST)
        assert IMPACT not in p.log()
        f, s = (127, 127) if args.equal else (94, 61)
        if args.mirror:
            s = -s
        inputs = dict(zip(seats, ((0, s), (f, -s), (0, 0), (-f, s))))
        rows = p.observe(inputs)
        assert p.log().count(CAST) == p.log().count(IMPACT) == 1
        assert not p.entering and party_items(p.clients, rules) == items
        results = recoveries(rows, inputs, p.issued)
        report = dict(rate=args.rate, rules=rules, snapshots=list(map(len, rows)), recoveries=results)
        (server.results / 'result.json').write_text(json.dumps(report, indent=2) + '\n', encoding='utf8')
        print(report, flush=True)
        check(results)


if __name__ == '__main__':
    if not __debug__:
        raise RuntimeError('This test requires assertions')
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('game-data', 'build', 'package', 'results'):
        parser.add_argument('--' + name, type=Path, required=True)
    parser.add_argument('--rate', type=int, choices=(20, 40), default=20)
    parser.add_argument('--seeded', action='store_true')
    parser.add_argument('--mirror', action='store_true')
    parser.add_argument('--equal', action='store_true', help='Hold both movement keys at full scale')
    opts = parser.parse_args()
    ensure_test_desktop()
    require_private_desktop()
    opts.players = 4
    run(opts)
