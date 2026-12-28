# SPDX-License-Identifier: GPL-2.0-only
"""Check campaign rules, inventory and authority across a direct Hoth exit.

Off and custom replace a departing guest, then recover a two-player save
with three clients. Away lets the guest lead travel while the host is gone.
The four-player case follows a guest and a rolled weapon through a seat
swap and a full restore. Each party walks the exit without cheats.
"""
import argparse
from copy import copy
from hashlib import sha256
import json
import math
from pathlib import Path
import re
import runpy
import time

from jar_test_desktop import ensure_test_desktop, require_private_desktop
from mp_campaign_play import exit_arena, mission
from mp_campaign_rules import party_items
from mp_network_smoke import player_origin, send


HERE = Path(__file__).resolve().parent
PICKUPS = runpy.run_path(str(HERE / 'test-campaign-pickups.py'))
SHOTS = runpy.run_path(str(HERE / 'test-campaign-shots.py'))
CASES = ('off', 'custom', 'away', 'four', 'live')
FLECHETTE = 1 << 10
CUSTOM = '8818:73:1'  # Ammo, mixed pickups, arsenal, shots, UI audio and brightness.
SUBSTITUTE, RESTART, CHANGE_RULES = 4, 8, 16  # Mission menu action bits.
STOCK = PICKUPS['STOCK']
ROLLED = STOCK | (1 << 8) | (1 << 9)
CYCLE = SHOTS['CYCLE']
AMMO = ('weapon_det_pack', 'weapon_concussion_rifle', 'weapon_disruptor', 'weapon_flechette')


def setup(mod, fourth=False):
    change = '{ "classname" "target_level_change" "targetname" "go" "mapname" "hoth3" }'
    if fourth:
        # Seed 73 replaces this ammo pack with a flechette gun. Keep it
        # behind the party, clear of the path to the direct exit.
        change += '\n{ "classname" "ammo_blaster" "origin" "-512 -512 48" }'
    exit_arena(mod, 'hoth2', change)
    # Use the pickup suite's exact reference models, ordinals and protected items.
    PICKUPS['setup'](mod)
    with (mod / 'maps' / 'hoth3.bsp').open('xb') as target:
        target.write((mod / 'maps' / f"{PICKUPS['NAME']}.bsp").read_bytes())


def pickups(party, rules):
    choices = list(PICKUPS['SOURCES'])
    expected = []
    if rules:
        choices[8:12] = AMMO
        expected = [(str(i + 33), 'ammo_blaster', name) for i, name in enumerate(AMMO)]
    views = PICKUPS['observe'](party, rules, False)
    assert views[0]['choices'] == choices, views
    rolls = re.findall(r'Campaign pickup map hoth3 ordinal (\d+) source (\w+) choice (\w+)', party.log())
    assert rolls == expected, rolls
    return choices


class Travel(SHOTS['Shots']):
    def __init__(self, server, rules):
        super().__init__(server, 1 if rules else None)
        self.checks = []

    def slots(self):
        return {f.name: sha256(f.read_bytes()).hexdigest()
                for f in (self.server.mod / 'campaign').glob('slot-[12]*')}

    def check(self, stage, map_id, rules, ammo, *, protagonist=0, carried=None, earned=None):
        assert not self.entering and min(self.frames) > 5, (stage, self.frames)
        items = party_items(self.clients, rules)
        packs = [SHOTS['pack'](c) for c in self.clients]
        assert [pack[0] for pack in packs] == ammo, (stage, packs)
        kit = carried if carried is not None else (ROLLED if rules else STOCK)
        expected_kits = [kit | (FLECHETTE if i == earned else 0) for i in range(len(packs))]
        assert [pack[5] & 0xffff for pack in packs] == expected_kits, (stage, expected_kits, packs)

        # Each seat reports four bits for presence, protagonist, owner and down.
        # The acting leader may choose a mission but cannot change the rules.
        seats = [c[3]['slot'] for c in self.clients]
        roles = sum((1 | (2 if n == protagonist else 0) | (4 if n == 0 else 0)) << (4*n) for n in seats)
        rows = []
        for seat, client in zip(seats, self.clients):
            text = Path(client[2].log.name).read_text(encoding='utf8', errors='replace')
            raw, actions, flags = re.findall(r'jar_mission "([0-9 -]+)" (\d+) \d+ (\d+)', text)[-1]
            serial, current, low, high, tier, side, end, choice, host, pending = map(int, raw.split())
            assert (current, end, choice, pending) == (map_id, 0, 0, -1), (stage, seat, raw)
            assert int(flags) == roles and host == int(seat == 0 or 0 not in seats), (stage, seat, raw, flags)
            expected = RESTART
            if seat == 0:
                expected |= CHANGE_RULES
            elif 0 not in seats:
                expected |= SUBSTITUTE
            assert int(actions) & (SUBSTITUTE | RESTART | CHANGE_RULES) == expected, (stage, seat, actions)
            assert serial > 0
            rows.append((serial, low | (high << 32), tier, side))
        assert len(set(rows)) == 1, (stage, rows)
        result = dict(stage=stage, map=map_id, serial=rows[0][0], progress=rows[0][1], roles=roles,
                      frames=self.frames.copy(), seats=seats, packs=packs, rules=rules, items=items)
        if map_id == 7:
            result['pickups'] = pickups(self, rules)
        self.checks.append(result)
        print(stage, 'roles', roles, 'rules', rules or 'off', 'ammo', ammo, 'inventory', expected_kits, flush=True)
        return result

    def leave(self, seat):
        assert len(self.clients) >= 2 and not self.entering
        send(self.clients.pop(seat), 'disconnect')
        self.frames.pop(seat)
        self.latest = {n - (n > seat): row for n, row in self.latest.items() if n != seat}
        self.lead = self.clients[0]
        self.controller = 0
        self.pump(2.6)

    def join(self, seat, name, profile=None):
        client = self.server.join(name, profile)
        assert client[3]['slot'] == seat, (name, client[3]['slot'])
        client[2].request('watchlife')
        client[2].request('arsenal')
        self.clients.insert(seat, client)
        self.frames.insert(seat, 0)
        self.latest = {n + (n >= seat): row for n, row in self.latest.items()}
        self.lead = self.clients[0]
        self.pump(1.3 if seat == 0 else .9)

    def aim(self, seat, trigger):
        if len(self.clients) != 4 or not seat:
            return super().aim(seat, trigger)
        # Guest spawns fan out behind the leader. Fire along the spoke
        # to keep the nearby party out of the four-way shot comparison.
        x, y, z = player_origin(self.latest[seat])
        x0, y0, _ = player_origin(self.latest[0])
        scale = 3000 / max(1, math.hypot(x-x0, y-y0))
        return f'gunshot 5 {trigger} {x+(x-x0)*scale} {y+(y-y0)*scale} {z+310} 0 0 0 50'

    def travel(self, places):
        self.offset += len(self.log())
        self.command = 'gunshot 5 0 512 0 36 127 0 0 50'
        self.pump(8, 'Campaign exit hoth3')
        self.command = 'move 0 0 0'
        self.pump(25, f'Campaign ready hoth3, {places} places,')
        self.pump(1.4)
        self.server.wait_map('hoth3')
        assert self.log().count('Campaign travel hoth3') == 1
        self.sequence = 0

    def restart(self, row, level, rules):
        self.offset += len(self.log())
        send(self.lead, f"campaign jar_campaign_restart {row['serial']} {rules or '0:0:0'}")
        self.pump(28, f'Campaign ready {level}, 2 places,')
        self.pump(1.4)
        assert self.log().count(f'Campaign restarting {level} from mission entry') == 1
        self.mode = 1 if rules else None
        self.sequence = 0

    def reject_changes(self, row):
        guests = [c for c in self.clients if c[3]['slot'] != 0]
        before = [SHOTS['pack'](c) for c in self.clients]
        send(guests[0], 'campaign jar_campaign_load 2')
        other = '0:0:0' if row['rules'] else CUSTOM
        send(guests[-1], f"campaign jar_campaign_restart {row['serial']} {other}")
        self.pump(.9)
        assert 'Campaign restarting' not in self.log() and 'Campaign checkpoint loading' not in self.log()
        assert party_items(self.clients, row['rules']) == row['items']
        assert [SHOTS['pack'](c) for c in self.clients] == before
        assert all(c[2].request('pending') == '0' for c in guests)


def changed_seats(p, rules):
    expected = CYCLE if rules else ('blaster-primary', 'blaster-alt', 'blaster-primary')
    baseline = p.check('host', 6, rules, [300])
    p.shot(0, expected[0])
    p.join_guest()
    p.shot(1, expected[1], 2)
    saved = p.check('before travel', 6, rules, [298, 297])
    sequence, packs = p.save(2)
    files = p.slots()
    assert len(files) == 4 and packs == saved['packs']
    p.leave(1)
    p.travel(3)
    arrived = p.check('solo arrival', 7, rules, [298])
    assert arrived['progress'] == saved['progress'] | (1 << 6)
    assert arrived['packs'] == [packs[0]] and p.slots() == files
    p.ready(0)
    p.shot(0, expected[0])
    p.join(1, 'NewGuest', ('kyle/default', 'single_1', '4', '3'))
    p.join(2, 'Returning', ('kyle/default', 'single_1', '4', '2'))
    current = p.check('guest changed seats', 7, rules, [296, 300, 297])
    guests = [baseline['packs'][0], packs[1]]
    assert current['packs'][1:] == guests and current['items'] == arrived['items']
    # Shots checks every equipped weapon. The new arrival starts on a saber.
    p.ready(1)
    p.ready(2)
    p.shot(2, expected[1], 2)
    p.reject_changes(current)
    assert p.slots() == files

    # Two saved players are returning to a party that now has three members.
    p.offset += len(p.log())
    send(p.lead, 'campaign jar_campaign_load 2')
    p.pump(35, 'Campaign checkpoint restored 2, 2 returning, 3 players, leader 0')
    p.pump(1.2)
    restored = p.check('loaded earlier map', 6, rules, [298, 300, 297])
    assert restored['progress'] == saved['progress'] and restored['items'] == saved['items']
    assert restored['packs'] == [packs[0], *guests], restored
    if rules:
        assert f'Campaign randomizer flags 8818 seed 73 mode 1 next shot {sequence}' in p.log()
    else:
        assert 'Campaign randomizer flags' not in p.log()
    p.sequence = sequence
    p.ready(1)
    p.ready(2)
    p.shot(2, expected[2])
    return files


def host_away(p):
    p.join_guest()
    p.shot(0, 'blaster-primary')
    regular = p.save(1)
    first = p.check('ordinary', 6, None, [298, 300])
    assert len(p.slots()) == 4
    p.restart(first, 'hoth2', CUSTOM)
    p.check('custom', 6, CUSTOM, [300, 300])
    p.ready(0)
    p.ready(1)
    p.shot(0, CYCLE[0])
    p.shot(1, CYCLE[1], 2)
    mixed = p.save(2)
    files = p.slots()
    assert mixed[0] == 2 and len(files) == 8
    p.check('custom before exit', 6, CUSTOM, [298, 297])

    p.leave(0)
    p.check('guest alone', 6, CUSTOM, [297], protagonist=1)
    p.travel(2)
    away = p.check('guest led travel', 7, CUSTOM, [297], protagonist=1)
    assert away['progress'] == first['progress'] | (1 << 6)
    p.reject_changes(away)
    assert p.slots() == files
    p.join(0, 'Returned')
    current = p.check('owner back', 7, CUSTOM, [298, 297], protagonist=1)
    assert current['serial'] != away['serial']
    p.ready(0)
    p.ready(1)
    p.shot(1, CYCLE[0])

    # Switching off on a continuation map preserves the kit carried into it.
    p.restart(current, 'hoth3', None)
    p.check('off after travel', 7, None, [298, 297], carried=ROLLED)
    p.ready(0)
    p.ready(1)
    p.shot(1, 'blaster-alt', 2)
    assert p.slots() == files
    for slot, saved, rules, expected in ((2, mixed, CUSTOM, CYCLE[2]), (1, regular, None, 'blaster-primary')):
        p.load(slot, saved)
        p.mode = 1 if rules else None
        restored = p.check(f'return slot {slot}', 6, rules, [row[0] for row in saved[1]])
        assert restored['progress'] == first['progress']
        p.shot(0, expected)
        assert p.slots() == files
    return files


def live_travel(p):
    """Apply during Hoth, change the lead and cross the authored level exit."""
    def snapshot(row, generated, target):
        for client in p.clients:
            text = Path(client[2].log.name).read_text(encoding='utf8',errors='replace')
            last = re.findall(r'jar_rules (\d+) (\d) ([\d:]+) ([\d:]+)',text)[-1]
            allowed = str(int(client[3]['slot'] == 0))
            assert last == (str(row['serial']),allowed,generated,target), (row['stage'],last)
        row['accepted'] = target

    off = '0:0:0'
    p.join_guest()
    blank = p.check('off', 6, None, [300,300])
    snapshot(blank,off,off)
    send(p.lead, f"campaign jar_campaign_apply {blank['serial']} {CUSTOM}")
    p.pump(.8)
    accepted = p.check('applied', 6, None, [300,300])
    snapshot(accepted,off,CUSTOM)
    assert accepted['serial'] != blank['serial'] and accepted['items'] == blank['items']
    p.shot(0,'blaster-primary')
    saved = p.save(2)
    files = p.slots()
    assert len(files) == 4
    p.leave(0)
    away = p.check('guest leading', 6, None, [300], protagonist=1)
    snapshot(away,off,CUSTOM)
    send(p.lead, f"campaign jar_campaign_apply {away['serial']} {off}")
    p.pump(.8)
    p.join(0,'Returned')
    current = p.check('owner returned', 6, None, [298,300], protagonist=1)
    snapshot(current,off,CUSTOM)
    assert current['packs'] == saved[1]
    p.travel(2)
    p.mode = 1
    # The returning owner takes the lead at the next map's spawn.
    arrived = p.check('promoted', 7, CUSTOM, [298,300], carried=STOCK)
    snapshot(arrived,CUSTOM,CUSTOM)
    assert arrived['progress'] == blank['progress'] | (1 << 6)
    assert arrived['packs'] == saved[1] and p.slots() == files
    p.ready(0)
    p.ready(1)
    p.shot(1,CYCLE[0])
    p.load(2,saved)
    p.mode = None
    restored = p.check('previous map restored', 6, None, [298,300])
    snapshot(restored,off,CUSTOM)
    assert restored['progress'] == blank['progress'] and restored['items'] == blank['items']
    p.shot(0,'blaster-primary')
    return files


def full_party(p):
    def join(seat, name, member):
        p.join(seat, name, ('kyle/default', 'single_1', '4', str(member)))

    def positions():
        return [player_origin(p.latest[i]) for i in range(4)]

    def travel():
        logs = [Path(c[2].log.name) for c in p.clients]
        before = [f.stat().st_size for f in logs]
        p.controller = 0
        p.travel(4)
        assert p.log().count('Campaign exit hoth3') == 1
        # Every connected client should freeze once for direct travel.
        for seat, (f, start) in enumerate(zip(logs, before)):
            rows = f.read_bytes()[start:].decode('utf8', errors='replace')
            states = re.findall(r'jar_mission "[0-9 -]+" 0 [01] \d+ (\d+)', rows)
            assert states == ['1'], (seat, states)

    def check(stage, level, ammo, earned=None):
        row = p.check(stage, level, CUSTOM, ammo, earned=earned)
        assert row['seats'] == list(range(len(ammo))), row
        if len(ammo) == 4:
            row['positions'] = positions()
        return row

    p.join_guest()
    join(2, 'Crew2', 3)
    join(3, 'Crew3', 4)
    first = check('full party', 6, [300]*4)
    assert 'Campaign pickup map hoth2 ordinal 7 source ammo_blaster choice weapon_flechette' in p.log()
    p.controller = 3
    p.command = 'gunshot 5 0 -512 -512 48 127 0 0 50'
    end = time.monotonic() + 6
    while not (SHOTS['pack'](p.clients[3])[5] & FLECHETTE):
        assert time.monotonic() < end, positions()
        p.pump(.06)
    p.hold('gunshot 5 0 -1024 -1024 48 127 0 0 50', .55)
    p.pump(.5)
    p.ready(2)
    p.ready(3)
    p.shot(0, CYCLE[0])
    p.shot(1, CYCLE[1], 2)
    p.shot(3, CYCLE[2])
    p.shot(3, CYCLE[3])
    ammo = [298, 297, 300, 296]
    saved = check('earned weapon', 6, ammo, 3)
    sequence, packs = p.save(2)
    files = p.slots()
    assert len(files) == 4 and packs == saved['packs'] and sequence == 4
    assert re.search(r'Campaign checkpoint saved 2, \d+ bytes, 4 players', p.log())
    p.leave(3)
    assert check('fourth away', 6, ammo[:3])['packs'] == packs[:3]
    travel()
    arrived = check('three arrived', 7, ammo[:3])
    assert not (first['progress'] & (1 << 6))
    assert arrived['progress'] == first['progress'] | (1 << 6)
    assert arrived['packs'] == packs[:3] and p.slots() == files
    join(3, 'FourthBack', 4)
    back = check('fourth back', 7, ammo, 3)
    assert back['packs'] == packs and back['items'] == arrived['items']
    for n in range(4):
        p.ready(n)
    p.shot(2, CYCLE[0])
    p.shot(3, CYCLE[1], 2)
    p.reject_changes(back)
    assert p.slots() == files

    # Swap the last two members. Inventory follows their profiles both
    # immediately and when restoring the four saved positions and rounds.
    p.leave(3)
    p.leave(2)
    join(2, 'FormerFourth', 4)
    join(3, 'FormerThird', 3)
    order = [0, 1, 3, 2]
    swapped = check('changed seats', 7, [298, 297, 293, 298], 2)
    assert swapped['packs'] == [p.history[-1]['after'][n] for n in order]
    p.offset += len(p.log())
    send(p.lead, 'campaign jar_campaign_load 2')
    p.pump(35, 'Campaign checkpoint restored 2, 4 returning, 4 players, leader 0')
    p.pump(1.2)
    restored = check('full restore', 6, [ammo[n] for n in order], 2)
    assert restored['progress'] == saved['progress'] and restored['items'] == saved['items']
    assert restored['packs'] == [packs[n] for n in order]
    for here, old in zip(restored['positions'], order):
        assert math.dist(here, saved['positions'][old]) < 2, (saved, restored)
    assert f'Campaign randomizer flags 8818 seed 73 mode 1 next shot {sequence}' in p.log()
    p.sequence = sequence
    p.shot(2, CYCLE[sequence])
    travel()
    final = check('full arrival', 7, [298, 297, 294, 300], 2)
    assert final['packs'] == p.history[-1]['after'] and final['progress'] == arrived['progress']
    assert final['items'] == arrived['items'] and p.slots() == files
    return files


def trial(options, case):
    args = copy(options)
    args.players = {'away': 2, 'four': 4, 'live': 2}.get(case, 3)
    args.results /= case
    rules = CUSTOM if case in ('custom', 'four') else None

    def prepare(mod):
        setup(mod, fourth=case == 'four')

    with mission(args, 'hoth2', fixture=prepare, remix=rules, cheats=False, sv_zombietime=1) as server:
        p = Travel(server, rules)
        if case == 'live':
            files = live_travel(p)
        elif case == 'four':
            files = full_party(p)
        elif case == 'away':
            files = host_away(p)
        else:
            files = changed_seats(p, rules)
        assert p.slots() == files
        return dict(checks=p.checks, shots=p.history, slots=files)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for field in ('game-data', 'build', 'package', 'results'):
        parser.add_argument('--' + field, type=Path, required=True)
    parser.add_argument('--case', choices=CASES, nargs='+', default=CASES)
    args = parser.parse_args()
    require_private_desktop()
    if not __debug__:
        raise RuntimeError('Campaign comparisons require assertions')
    args.results.mkdir(parents=True)
    results = {}
    for case in dict.fromkeys(args.case):
        results[case] = trial(args, case)
        (args.results / 'result.json').write_text(json.dumps(results, indent=2) + '\n', encoding='utf8')


if __name__ == '__main__':
    ensure_test_desktop()
    main()
