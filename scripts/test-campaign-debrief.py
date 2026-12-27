# SPDX-License-Identifier: GPL-2.0-only
"""Restore the Yavin 2 mission selection on two clients after a failed autosave."""
import argparse
from copy import copy
import json
import os
from pathlib import Path
import re
import time

from jar_test_desktop import ensure_test_desktop, require_private_desktop
from mp_campaign_play import Party, arena, mission
from mp_campaign_rules import party_items, remix_setting, unavailable_bank_file
from mp_network_smoke import send


EXIT = 'Campaign exit +ingameGotoTier'
PENDING = 'Campaign debrief save pending.'
RECOVERED = 'Campaign debrief save recovered.'
HELD = 'Campaign debrief save held.'
# A persistent synthetic guest profile must also match on a fresh worker.
GUEST = {1: ('kyle/default', 'single_1', '4', '2')}


def training(mod):
    change = ('{ "classname" "target_level_change" "targetname" "go" '
              '"mapname" "+ingameGotoTier" }')
    arena(mod, 'yavin2', [], extra_entities=[change], hurt_brush=(400, -96, 0, 700, 96, 128))
    bsp = mod / 'maps/yavin2.bsp'
    data = bsp.read_bytes()
    old = b'"trigger_hurt" "model" "*1" "dmg" "9999" "spawnflags" "12"'
    new = b'"trigger_once" "model" "*1" "target" "go"'
    assert data.count(old) == 1 and len(new) <= len(old)
    bsp.write_bytes(data.replace(old, new.ljust(len(old))))


def capture(root):
    return {f.name: f.read_bytes() for f in root.glob('slot-*')}


def latest(files):
    generations = {name: int.from_bytes(data[12:20], 'little') for name, data in files.items()
                   if re.fullmatch(r'slot-0-[ab]-commit\.dat', name)}
    assert generations and min(generations.values()) > 0, generations
    return max(generations.items(), key=lambda pair: pair[1])


def board(p, selecting=True):
    # Validate the actual menu sent to every connected seat, including a
    # surviving decision maker who must never inherit file permissions.
    result = []
    slots = [c[3]['slot'] for c in p.clients]
    assert slots in ([0, 1], [1]), slots
    substitute = slots == [1]
    for client, slot in zip(p.clients, slots):
        text = Path(client[2].log.name).read_text(encoding='utf8', errors='replace')
        rows = re.findall(r'jar_mission "([0-9 -]+)" (\d+) \d+ (\d+)', text)
        assert rows, ('missing board', slot)
        raw, flags, roles = rows[-1]
        serial, current, low, high, tier, side, end, choice, authority, pending = map(int, raw.split())
        expected = sum(1 << n for n in (31, 32, 0)) | (int(selecting) << 33)
        assert (current, low | (high << 32), tier, side, end, choice, authority, pending) == (
            33, expected, int(selecting), 0, 0, int(selecting), int(slot == slots[0]), -1
        ), (slot, rows[-1], selecting)
        assert int(roles) == (48 if substitute else 23), (slot, rows[-1])
        assert bool(int(flags) & 4) == substitute, (slot, rows[-1])
        result.append(dict(slot=slot, serial=serial, mask=expected, tier=tier, selecting=choice,
                           authority=authority, flags=int(flags), roles=int(roles)))
    assert len({row['serial'] for row in result}) == 1, result
    return result


def advance(p, seconds):
    if p.clients:
        p.pump(seconds)
    else:
        time.sleep(seconds)
        assert p.server.proc.poll() is None, ('empty worker exited', p.server.proc.poll())


def leave(p, departure):
    if departure == 'none':
        return None
    send(p.clients.pop(0), 'disconnect')
    # Party.pump indexes its snapshot counters by position in clients.
    p.lead = p.clients[0]
    p.frames = [0]
    p.latest.clear()
    p.entering.clear()
    p.pump(2, r'ClientDisconnect: 0 ')
    p.pump(.22)
    assert 'Campaign protagonist handoff 0 to 1' in p.log()
    interim = board(p)
    if departure == 'both':
        send(p.clients.pop(), 'disconnect')
        end = time.monotonic() + 1.0
        while 'ClientDisconnect: 1 ' not in p.log():
            assert time.monotonic() < end, 'guest still connected while bank is locked'
            advance(p, .08)
    return interim


def no_travel(p, complete, exits):
    log = p.log()
    assert log.count('Campaign ready ') == 1 and (
        f'Campaign ready yavin2, 2 places, {complete} complete' in log
    ), ('unexpected session startup', re.findall(r'Campaign ready [^\n]+', log))
    assert log.count('Campaign exit ') == log.count(EXIT) == exits
    assert 'Campaign travel ' not in log and 'Campaign resuming empty party' not in log


def exercise(args):
    trial = copy(args)
    trial.results /= 'live'
    with mission(trial, 'yavin2', fixture=training, remix=args.remix) as server:
        p = Party(server, 2, appearances=GUEST)
        initial = party_items(p.clients, args.remix)
        root = server.mod / 'campaign'
        send(p.lead, 'campaign jar_campaign_save 2')
        p.pump(12, r'Campaign checkpoint saved 2, \d+ bytes, 2 players')
        p.pump(.4)
        before = capture(root)
        marker, generation = latest(before)
        assert before['slot-0.txt'].split()[:2] == [b'yavin2', b'3']
        assert before['slot-2.txt'].split() == [b'yavin2', b'3', b'2']
        assert sum(k.startswith('slot-2') for k in before) == 4, sorted(before)
        report = dict(baseline=args.baseline, departure=args.departure, rules=args.remix,
                      prior=before['slot-0.txt'].decode().strip(), generation=generation)
        with unavailable_bank_file(root, marker):
            send(p.lead, 'setviewpos 502 0 25 0')
            p.pump(12, re.escape(EXIT))
            start = time.monotonic()
            p.pump(.30)
            report['opened'] = board(p)
            report['framesAtExit'] = p.frames.copy()
            assert party_items(p.clients, args.remix) == initial
            report['handoff'] = leave(p, args.departure)
            # Keep the first retry inside the fault window, including when empty.
            advance(p, max(0, 1.25 - (time.monotonic() - start)))
            assert (root / 'slot-0.txt').read_bytes() == before['slot-0.txt']
            assert p.log().count(PENDING) == int(not args.baseline), 'unexpected pending count'
            assert RECOVERED not in p.log() and HELD not in p.log()
        report['lockedSeconds'] = round(time.monotonic() - start, 3)
        # Stay at selection through the complete retry budget. No choice, reload
        # or reconnect should be needed to make the result durable.
        advance(p, 4.4)
        no_travel(p, 3, 1)
        report['after'] = board(p) if p.clients else []
        if p.clients:
            assert party_items(p.clients, args.remix) == initial
        after = capture(root)
        report['index'] = after['slot-0.txt'].decode().strip()
        report['recovered'] = p.log().count(RECOVERED)
        assert p.log().count(PENDING) == report['recovered'] == int(not args.baseline), report
        assert HELD not in p.log() and 'Campaign final save' not in p.log(), report
        if args.baseline:
            assert after == before, 'baseline unexpectedly wrote a result'
        else:
            assert after['slot-0.txt'].split() == [b'yavin2', b'4', b'2'], report
            new, report['savedGeneration'] = latest(after)
            assert new != marker and report['savedGeneration'] == generation + 1, report
            for key, data in before.items():
                if key.startswith(('slot-2', marker.removesuffix('-commit.dat'))):
                    assert after[key] == data, ('changed previous checkpoint', key)
        report['manualPreserved'] = True
        return report, after, initial


def restore(args, files, initial):
    # Cold-start from the actual journal, so a retained in-memory selection
    # cannot pass the check. The setup writer starts with normal rules.
    def reopen(mod):
        training(mod)
        root = mod / 'campaign'
        assert (mod.parent / '.jar-test-runtime').is_file()
        for name, data in files.items():
            (root / name).write_bytes(data)
        assert capture(root) == files

    trial = copy(args)
    trial.results /= 'restore'
    with mission(trial, 'yavin2', fixture=reopen) as server:
        p = Party(server, 2, appearances=GUEST)
        root = server.mod / 'campaign'
        no_travel(p, 4, 0)
        result = dict(restored=board(p))
        assert party_items(p.clients, args.remix) == initial
        assert capture(root) == files, 'reopening selection mutated the journal'
        p.offset += len(p.log())
        send(p.lead, 'campaign jar_campaign_load 2')
        p.pump(24, 'Campaign checkpoint restored 2, 2 returning, 2 players, leader 0')
        p.pump(.6)
        no_travel(p, 3, 0)
        result['manual'] = board(p, selecting=False)
        assert party_items(p.clients, args.remix) == initial
        assert capture(root) == files, 'manual load mutated the journal'
        return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('game-data', 'package', 'build', 'results'):
        parser.add_argument('--' + name, type=Path, required=True)
    parser.add_argument('--departure', choices=('none', 'host', 'both'), default='none')
    parser.add_argument('--baseline', action='store_true', help='Expect the earlier build to lose the result')
    parser.add_argument('--remix', nargs='?', const='524287:16777217:1', type=remix_setting)
    args = parser.parse_args()
    if not __debug__ or os.name != 'nt':
        raise RuntimeError('Requires assertions and the Windows sharing fixture')
    require_private_desktop()
    args.results.mkdir(parents=True)
    args.players = 2
    report, files, initial = exercise(args)
    path = args.results / 'result.json'
    path.write_text(json.dumps(report, indent=2) + '\n', encoding='utf8')
    if not args.baseline:
        report.update(restore(args, files, initial))
        path.write_text(json.dumps(report, indent=2) + '\n', encoding='utf8')
    print(json.dumps(report), flush=True)


if __name__ == '__main__':
    ensure_test_desktop()
    main()
