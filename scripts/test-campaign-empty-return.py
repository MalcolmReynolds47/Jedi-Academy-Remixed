# SPDX-License-Identifier: GPL-2.0-only
"""Use a rolled weapon, rejoin with spent ammo and switch away when empty.

Only ordinary movement, weapon inputs and the host's checkpoint commands
are used. The guest waits for snapshots before requesting a new weapon
so an idle dry penalty cannot be hidden by an immediate client switch.
"""
import json
import math
import time

from jar_test_desktop import ensure_test_desktop
from mp_arsenal_smoke import frame
from mp_campaign_play import Party, arena, mission
from mp_campaign_rules import party_items
from mp_local_lab import arguments
from mp_network_smoke import player_origin, send

MAP = 't1_surprise'
RULES = '1:74:0'  # Fixed weapons. Blasters roll into bowcasters.
BOW = 7
SPOTS = [(480, 0), (-480, 0), (0, 480), (0, -480)]
GUEST = ('kyle/default', 'single_1', '4', '2')


def setup(mod):
    items = [f'{{ "classname" "weapon_blaster" "origin" "{x} {y} 48" }}' for x, y in SPOTS]
    arena(mod, MAP, [], extra_entities=items)


def gear(client):
    weapon, inventory, _ = frame(client)
    blaster, cells, thermal, health, armor, mask, items = map(int, client[2].request('campaignpack').split()[1:])
    assert mask & 65535 == inventory & 65535
    return dict(gun=weapon, inventory=mask & 65535, blaster=blaster, cells=cells,
                thermal=thermal, hp=health, armor=armor, items=items)


class Crew(Party):
    def __init__(self, server):
        super().__init__(server, 2, appearances={1: GUEST})
        self.controller = 1
        self.items = party_items(self.clients, RULES)
        self.owner = gear(self.lead)
        self.steps = []

    def check(self, label):
        assert gear(self.lead) == self.owner
        assert party_items(self.clients, RULES) == self.items
        guest = self.clients[1]
        current = gear(guest)
        timer = int(guest[2].request('pose').split()[-1])
        self.steps.append(dict(step=label, tick=int(self.latest[1][1]), gear=current, weaponTime=timer))
        print(self.steps[-1], flush=True)
        return current

    def collect(self, refill=False):
        start = player_origin(self.latest[1])
        x, y = min(SPOTS, key=lambda pos: math.dist(start[:2], pos))
        self.hold(f'look {x} {y} 48', .2)
        end = time.monotonic() + 6
        while True:
            assert time.monotonic() < end, (start, (x, y), player_origin(self.latest[1]))
            self.hold(f'gunshot 3 0 {x} {y} 48 108 0 0 50', .09)
            current = gear(self.clients[1])
            if current['inventory'] & (1 << BOW) and current['cells']:
                break
        assert math.dist(player_origin(self.latest[1])[:2], (x, y)) < 95
        # Move out of the pickup radius before spending any cells.
        self.hold(f'gunshot {BOW} 0 {x*4} {y*4} 150 92 0 0 50', .9)
        self.pump(.55)
        current = self.check('refilled' if refill else 'equipped')
        assert current['gun'] == BOW and current['inventory'] == self.owner['inventory'] | (1 << BOW)
        return current

    def spend(self, count):
        before = gear(self.clients[1])
        x, y, z = player_origin(self.latest[1])
        direction = 1 if x >= player_origin(self.latest[0])[0] else -1
        self.command = f'gunshot {BOW} 2 {x + direction*3200} {y} {z+500}'
        end = time.monotonic() + count + 3
        cells = before['cells']
        goal = cells - count * 5
        assert goal >= 0
        while cells != goal:
            self.pump(.09)
            current = gear(self.clients[1])['cells']
            assert time.monotonic() < end and current in (cells, cells - 5), (cells, current)
            cells = current
        self.command = 'move 0 0 0'
        after = self.check('fired')
        assert after == dict(before, cells=goal)
        return after

    def reconnect(self, expected, reload=False):
        send(self.clients.pop(), 'disconnect')
        self.frames.pop()
        self.latest.pop(1)
        self.entering.discard(1)
        self.pump(2.7)
        if reload:
            self.offset += len(self.log())
            send(self.lead, 'campaign jar_campaign_save 2')
            self.pump(12, 'Campaign checkpoint saved 2,')
            self.pump(.5)
            self.offset += len(self.log())
            send(self.lead, 'campaign jar_campaign_load 2')
            self.pump(30, 'Campaign checkpoint restored 2, 1 returning, 1 players')
            self.pump(.95)
        guest = self.server.join('Returned', GUEST)
        guest[2].request('watchlife')
        guest[2].request('arsenal')
        self.clients.append(guest)
        self.frames.append(0)
        self.pump(1.1)
        assert self.check('restored' if reload else 'rejoined') == expected
        assert self.steps[-1]['weaponTime'] <= 0, self.steps[-1]


def run(args):
    args.players = 2
    with mission(args, MAP, fixture=setup, remix=RULES, cheats=False, sv_zombietime=1) as server:
        p = Crew(server)
        assert not p.check('spawn')['inventory'] & (1 << BOW)
        assert p.log().count('source weapon_blaster choice weapon_bowcaster') == len(SPOTS)
        assert p.collect()['cells'] == 300
        p.reconnect(p.spend(1))
        empty = p.spend(59)
        assert not empty['cells']
        p.reconnect(empty)
        p.reconnect(empty, reload=True)
        start = int(p.latest[1][1])
        limit = time.monotonic() + 3
        while gear(p.clients[1])['gun'] != 3:
            assert time.monotonic() < limit
            p.hold('gunshot 3 0 512 0 96', .05)
        elapsed = int(p.latest[1][1]) - start
        assert elapsed <= 450 and p.check('saber')['cells'] == 0, elapsed
        p.collect(refill=True)
        p.spend(1)
        return dict(rules=RULES, switch_ms=elapsed, steps=p.steps)


if __name__ == '__main__':
    ensure_test_desktop()
    if not __debug__:
        raise RuntimeError('Assertions required')
    options = arguments()
    results = run(options)
    (options.results / 'result.json').write_text(json.dumps(results, indent=2) + '\n', encoding='utf8')
