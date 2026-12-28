# SPDX-License-Identifier: GPL-2.0-only
"""Check campaign rules, inventory and authority across a direct Hoth exit.

Off and custom replace a departing guest, then recover a two-player save
with three clients. Away lets the guest lead travel while the host is gone.
All three walk the exit in disposable arenas with cheats disabled.
"""
import argparse
from copy import copy
from hashlib import sha256
import json
from pathlib import Path
import re
import runpy

from jar_test_desktop import ensure_test_desktop, require_private_desktop
from mp_campaign_play import exit_arena, mission
from mp_campaign_rules import party_items
from mp_network_smoke import send


HERE = Path(__file__).resolve().parent
PICKUPS = runpy.run_path(str(HERE / 'test-campaign-pickups.py'))
SHOTS = runpy.run_path(str(HERE / 'test-campaign-shots.py'))
CASES = ('off', 'custom', 'away')
CUSTOM = '8818:73:1'  # Ammo, mixed pickups, arsenal, shots, UI audio and brightness.
SUBSTITUTE, RESTART, CHANGE_RULES = 4, 8, 16  # Mission menu action bits.
STOCK = PICKUPS['STOCK']
ROLLED = STOCK | (1 << 8) | (1 << 9)
CYCLE = SHOTS['CYCLE']
AMMO = ('weapon_det_pack', 'weapon_concussion_rifle', 'weapon_disruptor', 'weapon_flechette')


def setup(mod):
    change = '{ "classname" "target_level_change" "targetname" "go" "mapname" "hoth3" }'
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

    def check(self, stage, map_id, rules, ammo, *, protagonist=0, carried=None):
        assert not self.entering and min(self.frames) > 5, (stage, self.frames)
        items = party_items(self.clients, rules)
        packs = [SHOTS['pack'](c) for c in self.clients]
        assert [pack[0] for pack in packs] == ammo, (stage, packs)
        kit = carried if carried is not None else (ROLLED if rules else STOCK)
        assert all(pack[5] & 0xffff == kit for pack in packs), (stage, kit, packs)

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
        print(stage, 'roles', roles, 'rules', rules or 'off', 'ammo', ammo, 'inventory', kit, flush=True)
        return result

    def leave(self, seat):
        assert len(self.clients) == 2 and not self.entering
        send(self.clients.pop(seat), 'disconnect')
        self.frames.pop(seat)
        self.latest = {0: self.latest[1-seat]}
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


def trial(options, case):
    args = copy(options)
    args.players = 2 if case == 'away' else 3
    args.results /= case
    rules = CUSTOM if case == 'custom' else None
    with mission(args, 'hoth2', fixture=setup, remix=rules, cheats=False, sv_zombietime=1) as server:
        p = Travel(server, rules)
        files = host_away(p) if case == 'away' else changed_seats(p, rules)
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
