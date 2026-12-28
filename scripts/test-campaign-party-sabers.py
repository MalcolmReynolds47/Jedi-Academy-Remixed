# SPDX-License-Identifier: GPL-2.0-only
"""Four campaign players make close cuts and throw past a teammate.

Use --friendly to enable blade clashes. Bodies still receive no saber hit
effects. The thrower occupies the fourth seat in every run.
"""
import argparse
import json
import math
from pathlib import Path
import time

from jar_test_desktop import ensure_test_desktop, require_private_desktop
from mp_arsenal_smoke import frame
from mp_campaign_play import Party, arena, mission
from mp_campaign_rules import party_items


SEATS = range(4)
THROWER, PARTNER = 3, 1
PULL = '1342'  # BOTH_SABERPULL
TARGET = (1165, 0)


def lane(mod):
    folder = mod / 'ext_data/npcs'
    folder.mkdir(parents=True, exist_ok=True)
    (folder / 'lane_lookout.npc').write_text(
        'lane_lookout\n{\nplayerModel stormtrooper\nclass CLASS_STORMTROOPER\n'
        'playerTeam TEAM_ENEMY\nenemyTeam TEAM_PLAYER\nweapon WP_NONE\n'
        'health 4000\nwidth 15\nwalkSpeed 0\nrunSpeed 0\n}\n', encoding='ascii')
    keys = '"NPC_type" "lane_lookout" "NPC_targetname" "watch"'
    arena(mod, 'hoth3', [('spawner', keys, *TARGET)])


class Squad(Party):
    def __init__(self, server):
        self.moves = {}
        looks = {n: ('kyle/default', 'single_1', str(n + 1), str(n + 1)) for n in SEATS}
        super().__init__(server, 4, appearances=looks)
        assert [c[3]['slot'] for c in self.clients] == list(SEATS)
        for c in self.clients:
            c[2].request('saberstate')
        self.order = sorted(SEATS, key=lambda n: self.point(n)[1])

    def action(self, n):
        return self.moves.get(n, 'move 0 0 0')

    def point(self, n):
        return tuple(map(float, self.latest[n][19].split(',')[:2]))

    def vitals(self):
        return [tuple(map(int, c[2].request('campaignpack').split()[4:6])) for c in self.clients]

    def walk(self, goals, *, throwing=False):
        # Switch the player in the throw lane to a pistol to isolate body contact.
        def axis(delta):
            return round(max(-127, min(127, (2.45 if throwing else 2.6)*delta)))
        tolerance = 3 if throwing else 7
        end = time.monotonic() + 7
        while time.monotonic() < end:
            for n, (tx, ty) in goals.items():
                x, y = self.point(n)
                weapon = 4 if throwing and n == PARTNER else 3
                self.moves[n] = f'gunshot {weapon} 0 {x + 1000} {y} 44 {axis(tx-x)} {axis(y-ty)} 0'
            self.pump(.013)
            if all(math.dist(self.point(n), goal) <= tolerance for n, goal in goals.items()):
                break
        self.moves.clear()
        self.pump(.4)
        assert all(math.dist(self.point(n), xy) <= 2*tolerance + 3 for n, xy in goals.items()), goals

    def observe(self, seconds, drive):
        before = self.vitals()
        seen = [{} for _ in SEATS]
        cuts, pulls = [set() for _ in SEATS], [[] for _ in SEATS]
        ticks = [[] for _ in SEATS]
        begin = time.monotonic()
        while time.monotonic() - begin < seconds:
            drive(time.monotonic() - begin)
            self.pump(.012)
            for n, client in enumerate(self.clients):
                tick = int(self.latest[n][1])
                if ticks[n] and ticks[n][-1] == tick:
                    continue
                ticks[n].append(tick)
                state = client[2].request('saberstate').split()
                assert int(state[1]) == tick and int(state[3]) == n
                if state[5] == 'cut':
                    cuts[n].add(tick)
                torso = state[8] if n == THROWER else None
                for event in state[10].split(';'):
                    fields = event.split(',')
                    if fields[0] in ('hit', 'clash'):
                        seen[n].setdefault(event, tick)
                    elif n != THROWER and fields[0] == 'actor' and int(fields[1]) == THROWER:
                        torso = fields[4]
                if torso == PULL:
                    pulls[n].append(tick)
        self.moves.clear()
        self.pump(.35)
        after = self.vitals()
        assert before == after and not self.entering, (before, after)
        # Event signatures can persist across snapshots. Keep their first
        # observation per view, rather than counting every frame as a hit.
        common = set.intersection(*(set(v) for v in seen))
        return dict(frames=list(map(len, ticks)), vitals=before, firstSeen=seen, common=sorted(common),
                    cuts=list(map(len, cuts)), pullMs=[t[-1]-t[0] if t else 0 for t in pulls])


def close(p):
    pairs = [sorted(group, key=lambda n: p.point(n)[0]) for group in (p.order[:2], p.order[2:])]
    for xs in ((374, 520), (420, 470)):
        p.walk({n: (x, y) for pair, y in zip(pairs, (-306, 306)) for n, x in zip(pair, xs)})

    def swing(_):
        # One player stands still in the first lane. Both attack in the second.
        for i, (a, b) in enumerate(pairs):
            for n, other in ((a, b), (b, a)):
                x, y = p.point(other)
                p.moves[n] = f'gunshot 3 {int(n == a or i == 1)} {x} {y} 40 0 0 0'

    distances = [math.dist(p.point(a), p.point(b)) for a, b in pairs]
    return [dict(p.observe(12, swing), pairs=pairs, distances=distances)]


def throw(p):
    p.walk({n: (700, y) for n, y in zip(p.order, (-280, -95, 95, 280))}, throwing=True)
    p.walk({0: (670, -340), 3: (950, 0), 1: (1050, 130), 2: (680, 370)}, throwing=True)
    samples = []
    for offset in (130, 36, -36, 0, 135):
        p.walk({PARTNER: (1050, offset)}, throwing=True)
        assert frame(p.clients[PARTNER])[0] == 4
        npc, = [row for row in frame(p.lead)[2] if row[0] == 'npc']
        assert math.dist(tuple(map(float, npc[5:7])), TARGET) < 3
        # Measure the actual lateral distance from the aim line halfway down the lane.
        x, y = p.point(THROWER)
        u, v = p.point(PARTNER)
        alpha = (u-x)/(TARGET[0]-x)
        assert .4 < alpha < .55, (x, y, u, v)
        gap = v - (y + alpha*(TARGET[1]-y))

        def cast(elapsed):
            p.moves[THROWER] = f'gunshot 3 {2 if elapsed < .31 else 0} {TARGET[0]} {TARGET[1]} 38'

        cast(1)
        p.pump(.35)
        samples.append(dict(p.observe(2.15, cast), offset=offset, gap=round(gap, 2), npc=int(npc[1])))
        p.pump(1.45)
    return samples


def check(case, rows, friendly):
    for r in rows:
        events = set.union(*(set(v) for v in r['firstSeen']))
        hits = [tuple(map(int, e.split(',')[2:4])) for e in events if e.startswith('hit,')]
        if case == 'close':
            a, b = r['pairs']
            assert all(32 <= d <= 72 for d in r['distances']), r
            assert all(r['cuts'][n] > 4 for n in (a[0], *b)) and not r['cuts'][a[1]], r
            assert not hits and (r['common'] if friendly else not events), r
            continue
        assert all(source == THROWER and victim == r['npc'] for source, victim in hits), r
        assert not any(e.startswith('clash,') for e in events), r
        gap = abs(r['gap'])
        if r['offset'] == 0:
            # A directly intercepted throw returns early, without hitting either body.
            assert gap < 8 and not events and all(200 <= t <= 550 for t in r['pullMs']), r
        else:
            if abs(r['offset']) == 36:
                assert 30 <= gap <= 45 and r['gap'] * r['offset'] > 0, r
            else:
                assert gap > 115, r
            assert r['common'] and all(t >= 700 for t in r['pullMs']), r


def main(args):
    rules = '8822:74:0' if args.seeded else None
    settings = dict(cheats=False, remix=rules, sv_fps=args.rate)
    if args.friendly:
        settings['g_friendlySaber'] = 1
    root = args.results
    for case in dict.fromkeys(args.case):
        args.results = root / case
        setup = lane if case == 'throw' else lambda mod: arena(mod, 'hoth3', [])
        with mission(args, 'hoth3', fixture=setup, **settings) as server:
            party = Squad(server)
            items = party_items(party.clients, rules)
            rows = throw(party) if case == 'throw' else close(party)
            assert party_items(party.clients, rules) == items
            report = dict(case=case, rules=rules, friendly=args.friendly, rate=args.rate, trials=rows)
            (server.results / 'result.json').write_text(json.dumps(report, indent=2) + '\n', encoding='utf8')
            print(case, [(r['cuts'], r['pullMs'], len(r['common'])) for r in rows], flush=True)
            check(case, rows, args.friendly)


if __name__ == '__main__':
    if not __debug__:
        raise RuntimeError('This test requires assertions')
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('game-data', 'build', 'package', 'results'):
        parser.add_argument('--' + name, type=Path, required=True)
    parser.add_argument('--case', nargs='+', choices=('close', 'throw'), default=('close', 'throw'))
    parser.add_argument('--rate', type=int, choices=(20, 40), default=40)
    parser.add_argument('--seeded', action='store_true')
    parser.add_argument('--friendly', action='store_true', help='Enable friendly blade clashes')
    options = parser.parse_args()
    ensure_test_desktop()
    require_private_desktop()
    options.players = 4
    main(options)
