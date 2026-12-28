# SPDX-License-Identifier: GPL-2.0-only
"""Follow four players' equipment and Force choices from the board to a saved mission.

Ready brings the fourth player back before departure. Away brings them
back after the other three reload. In Owner the fourth player confirms
while the host is away. Unready and Host-last drop the last player still
choosing. All cases use ordinary controls.
"""
import argparse
from copy import copy
from hashlib import sha256
from importlib import import_module
import json
from pathlib import Path
import re

from jar_test_desktop import ensure_test_desktop, require_private_desktop
import mp_campaign_play as campaign
from mp_campaign_rules import include_weapon_items, party_items
from mp_network_smoke import send


look = import_module('test-campaign-kit-return').look
CASES = ('ready', 'away', 'owner', 'unready', 'host-last')
PROFILES = {
    0: ('jedi_hm/default', 'single_1', '#3366AA', '1'),
    1: ('jedi_tf/default', 'single_4', '#BC7153', '2'),
    2: ('jedi_rm/default', 'single_2', '#55AACC', '3'),
    3: ('jedi_zf/default', 'single_3', '#CCAACC', '4'),
}
# Two guns, a throwable and a different Force upgrade for each player.
PICKS = ((5, 6, 12, 1), (5, 7, 13, 3), (6, 9, 12, 4), (7, 9, 14, 7))
RULES = '31:74:0'
BONUS = {5, 6, 7}  # Fixed roll for t1_danger at seed 74.
INTERLUDE, DANGER = 12, 10
SKIP, GEAR, SUBSTITUTE, RESTART, CHANGE_RULES = 1, 2, 4, 8, 16
MENU = re.compile(r'jar_mission "([0-9 -]+)" (\d+) \d+ (\d+)')
OFFER = re.compile(r'jar_loadout "([0-9 -]+)"')


def wire(client):
    return Path(client[2].log.name).read_text(encoding='utf8', errors='replace')


def offer(client, offset=0):
    rows = OFFER.findall(wire(client)[offset:])
    assert rows, ('No current offer', client[0])
    value = list(map(int, rows[-1].split()))
    assert len(value) == 21, value
    return value


class Board(campaign.Party):
    leader = 0

    def record(self, stage, **details):
        row = dict(stage=stage, frames=self.frames.copy(), **details)
        print(stage, details, flush=True)
        with (self.server.results / 'events.jsonl').open('a', encoding='utf8') as log:
            log.write(json.dumps(row) + '\n')

    def check_menu(self, stage, current, *, choosing=False, missing=None, leader=None):
        if leader is None:
            leader = self.leader
        seats = [c[3]['slot'] for c in self.clients]
        assert not self.entering and min(self.frames) > 1, (stage, self.frames)
        assert seats == [n for n in range(4) if n != missing], (stage, seats)
        rows = []
        for c in self.clients:
            raw, actions, roles = MENU.findall(wire(c))[-1]
            rows.append((list(map(int, raw.split())), int(actions), int(roles)))
        self.record(stage, seats=seats, menus=rows)

        # Presence, protagonist and owner occupy separate bits per seat.
        # The owner can regain control without taking back the leading role.
        expected_roles = sum((1 | (2 if n == leader else 0) | (4 if n == 0 else 0)) << (4*n) for n in seats)
        decision = leader if missing == 0 else 0
        for n, (row, actions, roles) in zip(seats, rows):
            assert roles == expected_roles and row[8] == int(n == decision), (stage, n, rows)
            expected = GEAR if choosing else 0
            if current == DANGER:
                expected = SKIP | RESTART | (CHANGE_RULES if n == 0 else 0)
            if missing == 0 and n == leader:
                expected |= SUBSTITUTE
            assert actions == expected, (stage, n, actions, expected)
            assert row[1] == current and row[4:8] == [1, 0, 0, int(current == INTERLUDE)], (stage, row)
            assert row[9:] == [-1] and row[0] > 0 and row[:8] == rows[0][0][:8], (stage, rows)
        return rows[0][0]

    def leave(self, seat):
        assert not self.entering and self.clients[seat][3]['slot'] == seat
        send(self.clients.pop(seat), 'disconnect')
        self.frames.pop(seat)
        # Party.pump indexes snapshots by the compact client list, not slot.
        self.latest = {n - (n > seat): row for n, row in self.latest.items() if n != seat}
        self.pump(2.5)

    def rejoin(self, seat):
        client = self.server.join(f'Crew{seat}Back', PROFILES[seat])
        assert client[3]['slot'] == seat
        client[2].request('watchlife')
        client[2].request('arsenal')
        self.clients.insert(seat, client)
        self.frames.insert(seat, 0)
        self.latest = {n + (n >= seat): row for n, row in self.latest.items()}
        self.lead = self.clients[0]
        self.pump(1.3 if seat == 0 else .9)
        assert self.frames[seat] and int(self.latest[seat][4]) > 0
        return client

    def answer(self, seat, before, *, final=False):
        client = next(c for c in self.clients if c[3]['slot'] == seat)
        start = len(wire(client))
        fields = [before[0], *self.picks[seat], before[11], 1]
        send(client, 'campaign jar_loadout ' + ' '.join(map(str, fields)))
        if final:
            # The map can change immediately. Check this kit on arrival.
            return
        self.pump(.45)
        receipt = offer(client, start)
        self.record('confirmed', player=seat, response=receipt)
        assert receipt[0] == before[0] and receipt[5] == 1 and receipt[7:13] == fields[1:], receipt
        return receipt

    def handoff(self, case, before):
        expected = before.copy()
        owner = case == 'owner'
        missing = 0 if owner else 3
        leader = 1 if owner else 0
        early = (0, 1) if owner else (3, 0, 1)
        for n in early:
            expected[n] = self.answer(n, before[n])
        self.leave(missing)
        self.check_menu('three waiting', INTERLUDE, choosing=True, missing=missing, leader=leader)
        if owner:
            # The fourth client is now third in the list but still holds seat 3.
            assert offer(self.clients[-1]) == before[3]
            expected[3] = self.answer(3, before[3])
            assert self.log().count('Campaign protagonist handoff 0 to 1') == 1
        assert 'Campaign travel' not in self.log()
        assert [offer(c) for c in self.clients] == [expected[c[3]['slot']] for c in self.clients]
        if case != 'away':
            restored = offer(self.rejoin(missing))
            self.record('ready again', player=missing, response=restored)
            assert restored[0] not in {r[0] for r in before} and restored[1:] == expected[missing][1:]
            expected[missing] = restored
            self.check_menu('four waiting', INTERLUDE, choosing=True, leader=leader)
            assert [offer(c) for c in self.clients] == expected

    def choose(self, case, rules):
        self.pump(12, 'Campaign scene active')
        for seat in (0, 3):
            send(self.clients[seat], 'campaign jar_campaign_skip')
        self.pump(30, 'Campaign exit ')
        self.pump(.65)
        menu = self.check_menu('selection', INTERLUDE)
        send(self.lead, f'campaign jar_campaign_choose {menu[0]} {DANGER}')
        self.pump(.6)
        self.check_menu('waiting for equipment', INTERLUDE, choosing=True)
        before = [offer(c) for c in self.clients]
        self.record('offers', rows=before, rules=rules, items=party_items(self.clients, rules))
        assert len({r[0] for r in before}) == 4
        assert all(r[0] > 0 and r[1:3] == [DANGER, 3] and r[5] == 0 for r in before)
        self.picks = list(PICKS)
        self.appearances = [PROFILES[n][:3] for n in range(4)]
        if case in ('unready', 'host-last'):
            # No host override or timeout. The last unanswered offer leaves
            # with the player. Everyone else should depart immediately.
            last = 3 if case == 'unready' else 0
            if last == 3:
                self.picks[0] = PICKS[3]  # Keep the default kit distinct.
            self.picks[last] = before[last][7:11]
            # Only an explicit answer opts into the current MP appearance.
            looks = [look(client, last) for client in self.clients]
            assert looks[0] and all(v == looks[0] for v in looks)
            self.appearances[last] = tuple(looks[0][:3])
            self.record('last offer', player=last, appearance=looks[0], pick=self.picks[last])
            assert len({tuple(p[:3]) for p in self.picks}) == 4
            for n in range(4):
                if n != last:
                    self.answer(n, before[n])
            assert offer(self.clients[last]) == before[last] and 'Campaign travel' not in self.log()
            self.leave(last)
            self.pump(6, 'Campaign travel t1_danger')
        else:
            self.handoff(case, before)
            assert 'Campaign travel' not in self.log()
            self.answer(2, before[2], final=True)
        self.pump(30, 'Campaign ready t1_danger, 4 places')
        self.pump(12, r'Campaign ready t1_danger,[\s\S]*?Campaign scene active')
        self.pump(.7)
        self.server.wait_map('t1_danger')
        assert self.log().count('Campaign travel t1_danger') == 1
        self.completed = menu[2:4]
        self.expected = []
        for row, pick in zip(before, self.picks):
            ranks = row[13:]
            ranks[pick[3]] += 1
            self.expected.append((list(pick[:3]), ranks))

        if case == 'host-last':
            # The first guest still leads the scene after the host rejoins.
            self.leader = 1
            self.check_menu('guest leads', DANGER, missing=0)
            self.rejoin(0)

    def observe(self, stage, rules, missing=None):
        menu = self.check_menu(stage, DANGER, missing=missing)
        assert menu[2:4] == self.completed
        offsets = [len(wire(c)) for c in self.clients]
        for c in self.clients:
            send(c, 'campaign jar_loadout show')
        self.pump(.5)
        rows = [offer(c, start) for c, start in zip(self.clients, offsets)]
        packs = [list(map(int, c[2].request('campaignpack').split()[1:])) for c in self.clients]
        items = party_items(self.clients, rules)
        looks = [[look(c, n) for n in range(len(self.clients))] for c in self.clients]
        self.record(stage + ' equipment', rows=rows, packs=packs, looks=looks, items=items)
        assert all(view == looks[0] for view in looks)
        for n, (row, pack, person) in enumerate(zip(rows, packs, looks[0])):
            assert person and tuple(person[:3]) == self.appearances[n], (stage, n, person)
            assert row[:2] == [0, DANGER] and (row[7:10], row[13:]) == self.expected[n], (stage, n, row)
            weapons = {3, 4, *self.picks[n][:3]} | (BONUS if rules else set())
            assert pack[5] & 0xffff == sum(1 << w for w in weapons), (stage, n, pack, weapons)
            assert pack[3] > 0
        assert include_weapon_items(items, [p[5] for p in packs]) == items
        return [dict(gear=row[7:10], ranks=row[13:], ammo=p[:3], weapons=p[5] & 0xffff,
                     holdables=p[6]) for row, p in zip(rows, packs)]

    def manual(self):
        folder = self.server.mod / 'campaign'
        return {p.name: sha256(p.read_bytes()).hexdigest() for p in folder.glob('slot-3*')}

    def restore(self, count, hashes):
        start = self.offset
        self.offset += len(self.log())
        send(self.lead, 'campaign jar_campaign_load 3')
        expected = f'Campaign checkpoint restored 3, {count} returning, {len(self.clients)} players, leader {self.leader}'
        self.pump(30, re.escape(expected))
        frames = self.frames.copy()
        self.pump(.7)
        assert all(b > a for a, b in zip(frames, self.frames)) and self.log().count(expected) == 1
        self.offset = start
        assert self.manual() == hashes


def trial(options, case):
    args = copy(options)
    args.players = 4
    args.results /= case
    rules = None if args.ordinary else RULES
    missing = 3 if case in ('away', 'unready') else None
    with campaign.mission(args, 't1_inter', remix=rules, cheats=False, sv_zombietime=1) as server:
        p = Board(server, 4, appearances=PROFILES)
        p.choose(case, rules)
        initial = p.observe('arrival', rules, missing)
        send(p.lead, 'campaign jar_campaign_save 3')
        p.pump(12, rf'Campaign checkpoint saved 3, \d+ bytes, {len(initial)} players')
        p.pump(.25)
        hashes = p.manual()
        p.record('manual', hashes=hashes)
        assert set(hashes) == {'slot-3.txt', 'slot-3-a.dat', 'slot-3-a-commit.dat', 'slot-3-a-entry.dat'}
        p.restore(len(initial), hashes)
        assert p.observe('restore', rules, missing) == initial
        full = initial
        if missing is not None:
            p.rejoin(3)
            full = p.observe('late join after restore', rules)
            assert full[:3] == initial
            p.restore(len(initial), hashes)
            assert p.observe('full restore', rules) == full
        assert p.log().count('Campaign travel t1_danger') == 1 and p.manual() == hashes
        return dict(case=case, rules=rules, players=len(full), saved=len(initial), frames=p.frames,
                    loads=2 if missing is not None else 1, inventory=full, hashes=hashes)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for field in ('game-data', 'build', 'package', 'results'):
        parser.add_argument('--' + field, type=Path, required=True)
    parser.add_argument('--case', nargs='+', choices=CASES, default=CASES)
    parser.add_argument('--ordinary', action='store_true', help='Run the same board without the randomizer')
    args = parser.parse_args()
    require_private_desktop()
    if not __debug__:
        raise RuntimeError('Campaign comparisons require assertions')
    args.results.mkdir(parents=True)
    report = {}
    for case in dict.fromkeys(args.case):
        report[case] = trial(args, case)
        (args.results / 'result.json').write_text(json.dumps(report, indent=2) + '\n', encoding='utf8')
        print(case, report[case], flush=True)


if __name__ == '__main__':
    ensure_test_desktop()
    main()
