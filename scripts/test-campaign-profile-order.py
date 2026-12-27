# SPDX-License-Identifier: GPL-2.0-only
"""Restore guests with copied profiles in both entry orders on one live connection each.

Run on an isolated desktop. The fixture places players on two pickups. The real
dedicated server chooses characters, restores the checkpoint and grants weapons.
"""
import argparse
from copy import copy
from hashlib import sha256
import json
import math
from pathlib import Path
import re
import time

from jar_test_desktop import ensure_test_desktop
from mp_arsenal_smoke import frame
from mp_campaign_play import CAMPAIGN_VERSION, Party, arena, mission
from mp_campaign_rules import party_items
from mp_network_smoke import player_origin, send


MAP = 't1_surprise'
RULES = '7:73:0'
STOCK = sum(1 << weapon for weapon in (3, 4, 5, 6, 12))
KITS = [STOCK, STOCK | (1 << 15), STOCK | (1 << 7)]
CASES = ('duplicate', 'distinct')


class DelayedEnter:
    """Acknowledge the gamestate but withhold the first user command."""

    def __init__(self, probe):
        self.probe = probe
        self.held = 0

    def packet(self, command):
        if command == 'enter':
            self.held += 1
            return self.probe.packet('prime')
        return self.probe.packet(command)

    def request(self, command):
        return self.probe.request(command)


def setup(mod, rules):
    # The first pickup maps to a concussion rifle at seed 73. The protected
    # bowcaster gives the other guest an independently earned weapon.
    weapon = 'weapon_blaster' if rules else 'weapon_concussion_rifle'
    arena(mod, MAP, [], extra_entities=[
        f'{{ "classname" "{weapon}" "origin" "512 -320 48" }}',
        '{ "classname" "weapon_bowcaster" "origin" "512 320 48" "wait" "-1" }',
    ])


def state(party):
    assert not party.entering
    for seat, client in enumerate(party.clients):
        assert client[3]['slot'] == int(party.latest[seat][2]) == seat
        assert int(party.latest[seat][4]) > 0
        assert client[2].request('gameversion') == f'gameversion {CAMPAIGN_VERSION}'
    return dict(inventory=[frame(c)[1] & 0xffff for c in party.clients],
                positions=[player_origin(party.latest[i]) for i in range(3)])


def positions(saved, actual):
    # Match by position, independently of guest inventory or display name.
    return [next((i for i, old in enumerate(saved) if math.dist(old, xyz) < 3), None)
            for xyz in actual]


def seal(server):
    return {f.name: sha256(f.read_bytes()).hexdigest()
            for f in (server.mod / 'campaign').glob('slot-2*')}


def reload_party(party, delayed, saved, items, rules, manual):
    first = 3 - delayed
    party.offset += len(party.log())
    original = party.clients[delayed]
    gate = DelayedEnter(original[2])
    party.clients[delayed] = (*original[:2], gate, original[3])
    try:
        send(party.lead, 'campaign jar_campaign_load 2')
        party.pump(22, rf'ClientBegin: {first}\b')
        deadline = time.monotonic() + 2
        while not gate.held and time.monotonic() < deadline:
            party.pump(.05)
        assert gate.held and delayed in party.entering, (gate.held, party.entering)
        assert f'ClientBegin: {delayed}' not in party.log()
    finally:
        party.clients[delayed] = original
    party.pump(12, 'Campaign checkpoint restored 2')
    before = party.frames.copy()
    party.pump(1)
    log = party.log()
    order = list(map(int, re.findall(r'ClientBegin: (\d+)', log)))
    assert sorted(order) == [0, 1, 2] and order.index(first) < order.index(delayed), order
    returned, = re.findall(r'Campaign checkpoint restored 2, (\d+) returning, 3 players, leader 0\b', log)
    frames = [b - a for a, b in zip(before, party.frames)]
    assert min(frames) > 5 and party_items(party.clients, rules) == items
    assert seal(party.server) == manual
    assert not re.search(r'MOD_TELEFRAG|Campaign failed|Campaign could not|ClientDisconnect:', log)
    now = state(party)
    return dict(order=order, delayed=delayed, primed=gate.held, returning=int(returned),
                frames=frames, bodies=positions(saved['positions'], now['positions']), **now)


def trial(args, case):
    local = copy(args)
    local.results /= case
    rules = None if args.plain else RULES
    profiles = (1, 2, 2 if case == 'duplicate' else 3)
    outfits = {seat: ('kyle/default', 'single_1', '4', str(profile))
               for seat, profile in enumerate(profiles)}
    with mission(local, MAP, fixture=lambda mod: setup(mod, rules), remix=rules,
                 jar_hostCheats=1) as server:
        party = Party(server, 3, appearances=outfits)
        items = party_items(party.clients, rules)
        assert state(party)['inventory'] == [STOCK] * 3
        send(party.clients[1], 'setviewpos 512 -320 25 0')
        send(party.clients[2], 'setviewpos 512 320 25 0')
        party.pump(1)
        saved = state(party)
        assert saved['inventory'] == KITS, saved
        assert all(math.dist(x, y) > 400 for i, x in enumerate(saved['positions'])
                   for y in saved['positions'][i+1:]), saved
        send(party.lead, 'campaign jar_campaign_save 2')
        party.pump(12, 'Campaign checkpoint saved 2, [0-9]+ bytes, 3 players')
        manual = seal(server)
        assert len(manual) == 4
        party.pump(.5)
        restored = [reload_party(party, delayed, saved, items, rules, manual) for delayed in (2, 1)]
        status = server.command('jar_campaign_status')
        assert f'Campaign {MAP} active 1 leader 0 host 0 players 3' in status, status
        for seat in (1, 2):
            send(party.clients[seat], f'campaign jar_campaign_save {seat+6}')
        party.pump(.6)
        send(party.lead, 'campaign jar_campaign_save 3')
        party.pump(12, 'Campaign checkpoint saved 3, [0-9]+ bytes, 3 players')
        for slot in (7, 8):
            assert f'jar_campaign_save {slot}' in party.log()
            assert not list((server.mod/'campaign').glob(f'slot-{slot}*'))
        assert seal(server) == manual
        return dict(case=case, rules=rules, saved=saved, reloads=restored, host=0,
                    guestSavesRejected=True, manualPreserved=True, frames=party.frames)


def verify(report, baseline):
    for index, row in enumerate(report['reloads']):
        if baseline and report['case'] == 'duplicate' and index == 1:
            # Guest 2 took guest 1's public record. Guest 1 was given a
            # fresh character and regrouped near the leader.
            assert row['returning'] == 2 and row['bodies'] == [0, None, 1], row
            assert row['inventory'] == [STOCK, STOCK, KITS[1]], row
        else:
            assert row['returning'] == 3 and row['bodies'] == [0, 1, 2], row
            assert row['inventory'] == KITS, row


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('game-data', 'package', 'build', 'results'):
        parser.add_argument('--' + name, type=Path, required=True)
    parser.add_argument('--cases', choices=CASES, nargs='+', default=CASES)
    parser.add_argument('--plain', action='store_true', help='Use ordinary pickups without the randomizer')
    parser.add_argument('--baseline', action='store_true', help='Expect the old duplicate-profile failure')
    args = parser.parse_args()
    args.players = 3
    args.results.mkdir(parents=True)
    reports = {}
    for case in dict.fromkeys(args.cases):
        report = reports[case] = trial(args, case)
        (args.results/'results.json').write_text(json.dumps(reports, indent=2) + '\n', encoding='utf8')
        print(case, report['reloads'], flush=True)
        verify(report, args.baseline)


if __name__ == '__main__':
    if not __debug__:
        raise RuntimeError('Assertions required')
    ensure_test_desktop()
    main()
