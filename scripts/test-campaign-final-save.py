# SPDX-License-Identifier: GPL-2.0-only
"""Lock a disposable co-op autosave at the Korriban credits on two local clients.

This short fixture runs the actual ICARUS credit command and mission exit.
The separate retail Korriban suite covers the duels that precede it.
"""
import argparse
from copy import copy
import json
import os
from pathlib import Path
import re
import struct
import time

from jar_test_desktop import ensure_test_desktop, require_private_desktop
from mp_campaign_play import Party, arena, mission
from mp_campaign_rules import party_items, unavailable_bank_file
from mp_network_smoke import send


def credits(mod):
    # ID_SET with two TK_STRING parameters, triggered after the save.
    script = bytearray(struct.pack('<4sfiiB', b'IBI\0', 1.57, 26, 2, 0))
    for word in (b'SET_CLOSINGCREDITS', b'true'):
        script += struct.pack('<ii', 4, len(word)+1) + word + b'\0'
    folder = mod / 'scripts'
    folder.mkdir(exist_ok=True)
    (folder / 'end_trial.ibi').write_bytes(script)
    runner = '{ "classname" "target_scriptrunner" "targetname" "go" "usescript" "end_trial" }'
    arena(mod, 'kor2', [], extra_entities=[runner], hurt_brush=(400, -96, 0, 700, 96, 128))
    bsp = mod / 'maps/kor2.bsp'
    data = bsp.read_bytes()
    original = b'"trigger_hurt" "model" "*1" "dmg" "9999" "spawnflags" "12"'
    trigger = b'"trigger_once" "model" "*1" "target" "go"'
    assert data.count(original) == 1 and len(trigger) <= len(original)
    bsp.write_bytes(data.replace(original, trigger.ljust(len(original))))


def rows(p, ending):
    result = []
    for n in range(2):
        text = (p.server.results / f'Crew{n}-wire.log').read_text(errors='replace')
        values, flags = re.findall(r'jar_mission "([^"]+)" (\d+)', text)[-1]
        row = list(map(int, values.split()))
        assert row[5:8] == [ending, ending, 0] and row[-1] == -1, row
        assert (row[2] | row[3] << 32).bit_count() == 34
        result.append((row, int(flags)))
    assert result[0][0][0] == result[1][0][0]
    assert [r[8] for r, _ in result] == [1, 0]
    return result


def capture(root):
    return {p.name: p.read_bytes() for p in root.glob('slot-*')}


def test(args, side, retry):
    dark = side == 'dark'
    rules = '524287:16777217:1' if dark else None
    ending = 2 if dark else 1
    trial = copy(args)
    trial.players = 2
    trial.results /= side + ('-retry' if retry else '-short')
    with mission(trial, 'kor2', dark=dark, fixture=credits, remix=rules) as server:
        p = Party(server, 2)
        initial = party_items(p.clients, rules)
        root = server.mod / 'campaign'
        send(p.lead, 'campaign jar_campaign_save 2')
        p.pump(12, 'Campaign checkpoint saved 2')
        p.pump(.5)
        prior = capture(root)
        assert prior['slot-0.txt'].split()[1] == b'33'
        assert sum(k.startswith('slot-2') for k in prior) == 4, sorted(prior)
        markers = {name: int.from_bytes(data[12:20], 'little') for name, data in prior.items()
                   if name.startswith('slot-0-') and name.endswith('-commit.dat')}
        latest = max(markers, key=markers.get)
        with unavailable_bank_file(root, latest):
            send(p.lead, 'setviewpos 502 0 25 0')
            p.pump(12, 'Campaign exit SET_CLOSINGCREDITS')
            p.pump(4.4 if retry else 1.35)
            entry = rows(p, ending)
            assert (root / 'slot-0.txt').read_bytes() == prior['slot-0.txt']
            if not args.baseline:
                assert p.log().count('Campaign final save pending.') == 1
                assert [flags for _, flags in entry] == ([32, 36] if retry else [36, 36]), entry
            if args.empty:
                for client in reversed(p.clients):
                    send(client, 'disconnect')
                time.sleep(.3)
                assert all(f'ClientDisconnect: {n} ' in p.log() for n in (0, 1))
                assert 'Campaign final save recovered.' not in p.log()
        if args.baseline:
            p.pump(5)
            assert capture(root) == prior
            return dict(ending=ending, saved=False, frames=p.frames)
        if retry:
            assert capture(root) == prior
            serial = entry[0][0][0]
            # Neither a guest nor a stale menu confirmation can spend a bank.
            for client, number in ((p.clients[1], serial), (p.lead, serial-1)):
                send(client, f'campaign jar_campaign_save 0 {number}')
                p.pump(.65)
                assert capture(root) == prior
            send(p.lead, f'campaign jar_campaign_save 0 {serial}')
        if args.empty:
            time.sleep(3)
            assert server.proc.poll() is None
            assert p.log().count('Campaign final save recovered.') == 1
        else:
            p.pump(7, 'Campaign final save recovered')
            p.pump(.5)
            final = rows(p, ending)
            assert all(flags < 32 for _, flags in final)
        saved = capture(root)
        assert saved['slot-0.txt'].split() == [b'kor2', b'34', b'2']
        assert all(saved[k] == data for k, data in prior.items()
                   if k.startswith('slot-2') or k.startswith(latest[:-len('-commit.dat')]))
        assert p.log().count('Campaign exit SET_CLOSINGCREDITS') == 1
        assert p.log().count('Campaign final save recovered.') == 1
        if args.empty:
            return dict(ending=ending, rules=rules, frames=p.frames, disconnected=2, saved=True,
                        flags=[f for _, f in entry], filesPreserved=True)
        send(p.lead, f'campaign jar_campaign_save 0 {final[0][0][0]}')
        p.pump(1.25)
        assert capture(root) == saved
        p.offset += len(p.log())
        send(p.lead, 'campaign jar_campaign_load 0')
        p.pump(24, 'Campaign ready kor2, 2 places, 34 complete')
        p.pump(1.25)
        restored = rows(p, ending)
        assert [r[1:] for r, _ in restored] == [r[1:] for r, _ in final]
        assert 'Campaign exit' not in p.log() and capture(root) == saved
        assert party_items(p.clients, rules) == initial
        return dict(ending=ending, rules=rules, frames=p.frames, manualRetry=retry, saved=True,
                    flags=[f for _, f in entry], restored=restored, filesPreserved=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('game-data', 'package', 'build', 'results'):
        parser.add_argument('--' + name, type=Path, required=True)
    parser.add_argument('--side', choices=['light','dark'], default='light')
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument('--empty', action='store_true', help='Disconnect both players before storage recovers')
    mode.add_argument('--baseline', action='store_true', help='Expect a lost save on the earlier build')
    args = parser.parse_args()
    if not __debug__ or os.name != 'nt':
        raise RuntimeError('Requires assertions and the Windows file sharing fixture')
    require_private_desktop()
    args.results.mkdir(parents=True)
    results = []
    for retry in ((args.baseline,) if args.baseline or args.empty else (False, True)):
        results.append(test(args, args.side, retry))
        (args.results / 'result.json').write_text(json.dumps(results, indent=2) + '\n', encoding='utf8')
        print(args.side, results[-1], flush=True)


if __name__ == '__main__':
    ensure_test_desktop()
    main()
