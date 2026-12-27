"""Exercise multiplayer campaign wipes, reconnection and deliberate restarts.

An isolated dedicated server loads a synthetic mission entry. Developer
commands stage a fall, a train hazard and four prisoner deaths. Map triggers, scripts,
movement, USE input, autosave and automatic recovery run unmodified.
"""
import argparse
from copy import copy
import json
import os
from pathlib import Path
import re
import time

from jar_test_desktop import ensure_test_desktop
from mp_campaign_play import Party, mission
from mp_local_lab import server_status
from mp_campaign_rules import party_items, remix_setting, unavailable_bank_file
from mp_network_smoke import send


def equipment(p):
    return [tuple(map(int, client[2].request('arsenal').split()[1:3])) for client in p.clients]


def manual_files(p):
    return {f.name: f.read_bytes() for f in (p.server.mod / 'campaign').glob('slot-2*')}


def join(p, name):
    client = p.server.join(name)
    client[2].request('watchlife')
    client[2].request('arsenal')
    p.clients.append(client)
    p.lead = p.clients[0]
    p.pump(.4)


def restart(p, name, cue, count, initial):
    p.offset += len(p.log())
    if len(p.clients) > 1:
        send(p.clients[-1], 'campaign jar_campaign_restart')
        p.pump(.6)
        assert 'Campaign restarting' not in p.log()
    send(p.lead, 'campaign jar_campaign_restart')
    p.pump(8, f'Campaign restarting {name} from mission entry')
    p.pump(25, f'Campaign ready {name}, {len(p.clients)} places, {count} complete')
    p.skip_to(cue)
    assert p.log().count('Campaign restarting') == 1
    assert 'Campaign checkpoint restored' not in p.log()
    gear, items, rules = initial
    assert party_items(p.clients, rules) == items
    assert equipment(p) == gear and all(int(row[4]) > 0 for row in p.latest.values())


def different_seed(rules):
    if not rules:
        return '31:73:0'
    flags, seed, mode = rules.split(':')
    return f'{flags}:{int(seed) ^ 1}:{mode}'


def old_checkpoint(args):
    # Write a genuine earlier playthrough of the same map with the same
    # story choices. Only the party rules distinguish the two checkpoints.
    previous = copy(args)
    previous.results /= 'prior'
    rules = different_seed(args.remix)
    with mission(previous, 'taspir2', remix=rules) as server:
        p = Party(server, args.players)
        p.skip_to('TASPIR2_OBJ1')
        party_items(p.clients, rules)
        send(p.lead, 'campaign jar_campaign_save 2')
        p.pump(12, 'Campaign checkpoint saved 2')
        p.pump(.3)
        files = manual_files(p)
        assert len(files) == 4, sorted(files)
        return files


def replace_retry(p, saved, initial):
    # The newer bank loaded successfully but put everyone in a fatal fall.
    # Saving again must retire that world, not the one that just rescued us.
    def generations(files):
        entries = {k.removesuffix('-commit.dat'): int.from_bytes(v[12:20], 'little')
                   for k, v in files.items() if k.endswith('-commit.dat') and v[:4] == b'JACS'}
        assert len(set(entries.values())) == len(entries) == 2, entries
        return entries

    before = generations(saved)
    active, lethal = sorted(before, key=before.get)
    p.offset += len(p.log())
    send(p.lead, 'campaign jar_campaign_save 2')
    p.pump(12, 'Campaign checkpoint saved 2')
    p.pump(.3)
    replaced = manual_files(p)
    after = generations(replaced)
    assert after == {active: before[active], lethal: before[lethal] + 1}, (before, after)
    for suffix in ('.dat', '-commit.dat', '-entry.dat'):
        assert replaced[active + suffix] == saved[active + suffix], suffix
    assert replaced[lethal + '.dat'] != saved[lethal + '.dat']
    p.offset += len(p.log())
    send(p.lead, 'campaign jar_campaign_load 2')
    p.pump(25, 'Campaign checkpoint restored 2')
    p.pump(4.4)
    assert party_items(p.clients, initial[2]) == initial[1] and equipment(p) == initial[0]
    assert all(int(row[4]) > 0 for row in p.latest.values())
    assert 'Campaign failed' not in p.log() and manual_files(p) == replaced
    return replaced, dict(before=before, after=after, reloaded=True)


def fall(args, mixed=False, replace=False):
    old = old_checkpoint(args) if mixed else None

    def prepare(mod):
        for name, contents in old.items():
            with (mod / 'campaign' / name).open('xb') as f:
                f.write(contents)

    if mixed or replace:
        args = copy(args)
        args.results /= 'mixed' if mixed else 'rewrite'
    with mission(args, 'taspir2', remix=args.remix, fixture=prepare if mixed else None) as server:
        p = Party(server, args.players, allow_down=True)
        p.skip_to('TASPIR2_OBJ1')
        initial = equipment(p), party_items(p.clients, args.remix), args.remix
        if not mixed:
            send(p.lead, 'campaign jar_campaign_save 2')
            p.pump(12, 'Campaign checkpoint saved 2')
        p.pump(1.2)
        # Leave both banks valid but put the newest world in free fall over
        # the map's death volume. An ordinary load can read it successfully.
        for n, client in enumerate(p.clients):
            send(client, f'setviewpos {-8530 - 110*n} -2088 1984 0')
        p.pump(.65)
        p.offset += len(p.log())
        send(p.lead, 'campaign jar_campaign_save 2')
        p.pump(8, 'Campaign checkpoint saved 2')
        saved = manual_files(p)
        assert len(saved) == 7
        p.pump(10, 'Campaign failed MISSIONFAILED')
        p.pump(25, f'Campaign checkpoint restored 2, {args.players} returning')
        assert 'Trying the previous' not in p.log()
        p.offset += len(p.log())
        p.pump(10, 'Campaign failed MISSIONFAILED')
        p.pump(.2)
        assert all(int(row[4]) <= 0 for row in p.latest.values())
        if args.reconnect:
            while p.clients:
                send(p.clients.pop(), 'disconnect')
            time.sleep(5)
            join(p, 'Return')
        if mixed:
            p.pump(15, "Trying the same mission's autosave")
            assert 'Trying the previous checkpoint generation' not in p.log()
            p.pump(25, 'Campaign ready taspir2')
        else:
            p.pump(15, 'Trying the previous checkpoint generation')
            p.pump(25, 'Campaign checkpoint restored 2')
        while len(p.clients) < args.players:
            join(p, f'Return{len(p.clients)}')
        if mixed:
            p.skip_to('TASPIR2_OBJ1')
        p.pump(4.4)
        assert party_items(p.clients, args.remix) == initial[1]
        assert p.log().count('Campaign failed') == 1
        assert all(int(row[4]) > 0 for row in p.latest.values())
        assert abs(p.position()[0] - 112) < 70
        assert manual_files(p) == saved
        rewrite = {}
        if replace:
            saved, rewrite = replace_retry(p, saved, initial)
        restart(p, 'taspir2', 'TASPIR2_OBJ1', 31, initial)
        assert manual_files(p) == saved
        return dict(snapshots=p.frames, wipes=2, previous=not mixed, manualPreserved=True,
                    excluded_seed=different_seed(args.remix) if mixed else None,
                    reconnected=args.reconnect, entryEquipment=initial[0], remix=args.remix, rewrite=rewrite)


def locked_fallback(args):
    # Start with two different, real generations. Explicitly load the
    # available one while the other is temporarily unreadable, then allow
    # both files to be read before the first client enters the new map.
    trial = copy(args)
    trial.results /= 'locked'
    # The two campaign transitions use map, so the initial devmap
    # setting no longer applies when staging the fall after the load.
    with mission(trial, 'taspir2', jar_hostCheats=1) as server:
        p = Party(server, 2, allow_down=True)
        p.skip_to('TASPIR2_OBJ1')
        initial = party_items(p.clients, None)
        equipment_before = equipment(p)
        wire = Path(p.lead[2].log.name).read_text(encoding='utf8', errors='replace')
        rows = re.findall(r'jar_mission "(\d+) [^"]+" (\d+) ', wire)
        assert rows and int(rows[-1][1]) & 16, rows[-3:]
        p.offset += len(p.log())
        send(p.lead, f'campaign jar_campaign_restart {rows[-1][0]} 31:73:0')
        p.pump(20, 'Campaign ready taspir2')
        p.skip_to('TASPIR2_OBJ1')
        party_items(p.clients, '31:73:0')
        root = server.mod / 'campaign'

        def banks():
            return {f.name: f.read_bytes() for f in root.glob('slot-0-*.dat')}

        expected = banks()
        markers = {k: int.from_bytes(data[12:20], 'little') for k, data in expected.items()
                   if k.endswith('-commit.dat') and data[:4] == b'JACS'}
        assert len(set(markers.values())) == len(markers) == 2, markers
        old, latest = sorted(markers, key=markers.get)
        assert [int.from_bytes(expected[k][4:8], 'little') for k in (old, latest)] == [1, 2]
        p.offset += len(p.log())
        with unavailable_bank_file(root, latest):
            send(p.lead, 'campaign jar_campaign_load 0')
            deadline = time.monotonic() + 15
            while 'Campaign ready taspir2' not in p.log():
                assert server.proc.poll() is None and time.monotonic() < deadline, p.log()[-500:]
                time.sleep(.04)
            assert 'Campaign checkpoint loading 0' in p.log()
        for phase in ('load', 'wipe'):
            p.skip_to('TASPIR2_OBJ1')
            p.pump(.75)
            assert party_items(p.clients, None) == initial
            assert equipment(p) == equipment_before
            assert all(int(p.latest[i][4]) > 0 for i in range(2))
            changed = sorted(k for k, data in banks().items() if expected.get(k) != data)
            assert banks() == expected, (phase, markers, changed)
            if phase == 'load':
                p.offset += len(p.log())
                for n, client in enumerate(p.clients):
                    send(client, f'setviewpos {-8530 - 110*n} -2088 1984 0')
                p.pump(.35)
                # Native setviewpos adds one unit and launches the player
                # forward at 400 units/s. Check each snapshot along its own
                # ballistic path under stock gravity, allowing for snapping.
                for n in range(2):
                    x, y, z = map(float, p.latest[n][19].split(',')[:3])
                    travel = x + 8530 + 110*n
                    assert 0 < travel < 300 and abs(y + 2088) < 2 and z < 1984, (n, x, y, z)
                    assert abs(z - (1985 - travel*travel/400)) < 12, (n, x, y, z)
                p.pump(12, 'Campaign failed MISSIONFAILED')
                p.pump(25, 'Campaign ready taspir2')
        return dict(snapshots=p.frames, markers=markers, returned=markers[old],
                    banksPreserved=True, wipeRecovered=True, remix=None)


def walk(p, target):
    end = time.monotonic() + 15
    p.hold(f'look {target + 100} -4 94', .16)
    while p.position()[0] < target - 13:
        assert time.monotonic() < end, (target, p.position())
        x, y, z = p.position()
        forward = min(116, int(max(34, (target - x) * 1.9)))
        right = int(max(-64, min(64, (y + 5) * 1.61)))
        p.hold(f'gunshot 3 0 {x+100} -5 {z+20} {forward} {right} 0', .08)
    p.pump(.35)


def train(args):
    with mission(args, 't1_rail', remix=args.remix) as server:
        p = Party(server, args.players)
        p.skip_to('T1_RAIL_OBJ1')
        # The initial client UI and campaign animation set use serverinfo.
        assert server_status(server.port)[0].get('jar_campaign') == '1'
        for client in p.clients:
            send(client, 'notarget')
        p.pump(.3)
        initial = equipment(p), party_items(p.clients, args.remix), args.remix
        send(p.lead, 'setviewpos 16578 0 162 0')
        p.pump(10, 'Campaign checkpoint saved 0')
        p.pump(.9)
        p.offset += len(p.log())
        send(p.clients[-1], 'setviewpos 18114 0 153 0')
        p.pump(8, 'Campaign failed MISSIONFAILED')
        assert 't1_rail/death_fade executed' in p.log()
        if len(p.clients) > 1:
            send(p.clients.pop(), 'disconnect')
        p.pump(25, 'Campaign checkpoint restored 0')
        p.pump(.5)
        p.offset += len(p.log())
        # From here the host must physically negotiate the carriage, disarm
        # the bomb with USE, then cross the same trigger without failing.
        walk(p, 17540)
        p.hold('look 17535 47 87', .2)
        p.hold('use 17535 47 87', .54)
        p.pump(25, 'SET_OBJECTIVE_SHOW T1_RAIL_OBJ3')
        assert p.log().count('use( "bomb_off" )') == 1
        assert 'SET_OBJECTIVE_SUCCEEDED T1_RAIL_OBJ2' in p.log()
        walk(p, 18242)
        p.pump(1.6)
        assert p.position()[0] > 18160 and 'Campaign failed' not in p.log()
        # A fresh guest has no notarget flag. Bring them in beyond the
        # armed cultist so an idle test client cannot die in the aisle.
        if args.players > 1:
            join(p, 'Relief')
        restart(p, 't1_rail', 'T1_RAIL_OBJ1', 9, initial)
        assert p.position()[0] < 0
        return dict(snapshots=p.frames, disarmed=True, lateJoin=args.players > 1,
                    entryEquipment=initial[0], remix=args.remix)


def prisoners(args):
    with mission(args, 't2_rancor', remix=args.remix) as server:
        p = Party(server, args.players)
        p.skip_to('T2_RANCOR_OBJ1')
        for client in p.clients:
            send(client, 'notarget')
        p.pump(.3)
        initial = equipment(p), party_items(p.clients, args.remix), args.remix
        send(p.lead, 'setviewpos -2340 4192 1608 90')
        p.pump(.45)
        p.hold('look -2340 4236 1630', .18)
        p.hold('use -2340 4236 1630', .57)
        p.pump(10, 't2_rancor/specator_area_1 executed')
        p.pump(1.5)
        send(p.lead, 'campaign jar_campaign_save 2')
        p.pump(10, 'Campaign checkpoint saved 2')
        p.pump(1.3)
        saved = manual_files(p)
        assert saved
        p.offset += len(p.log())
        # Deliberate telefrags activate each prisoner's own death script.
        # The objective fails before the delayed mission-ending callback.
        for x, y in [(-732, 4260), (-404, 4264), (-396, 4008), (-728, 4012)]:
            send(p.lead, f'setviewpos {x} {y} 1498 0')
            p.pump(.28)
        p.pump(8, 'SET_OBJECTIVE_FAILED T2_RANCOR_OBJ2')
        send(p.lead, 'campaign jar_campaign_save 3')
        p.pump(10, 'Campaign checkpoint blocked during mission failure')
        p.pump(10, 'Campaign failed MISSIONFAILED_PRISONERS')
        p.pump(25, f'Campaign checkpoint restored 2, {args.players} returning')
        p.pump(6)
        assert p.log().count('Campaign failed') == 1
        assert not list((server.mod / 'campaign').glob('slot-3*'))
        restart(p, 't2_rancor', 'T2_RANCOR_OBJ1', 14, initial)
        assert manual_files(p) == saved
        return dict(snapshots=p.frames, delayedFailure=True, terminalSaveBlocked=True,
                    manualPreserved=True, entryEquipment=initial[0], remix=args.remix)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('game-data', 'build', 'package', 'results'):
        parser.add_argument('--' + name, type=Path, required=True)
    parser.add_argument('--players', type=int, choices=range(1, 5), default=2)
    parser.add_argument('--reconnect', action='store_true', help='Empty the server during the repeated wipe')
    cases = {'fall': fall, 'train': train, 'prisoners': prisoners}
    defaults = list(cases)
    cases['locked-fallback'] = locked_fallback
    cases['cross-seed'] = lambda args: fall(args, mixed=True)
    cases['rewrite'] = lambda args: fall(args, replace=True)
    parser.add_argument('--case', choices=tuple(cases), nargs='+', default=defaults)
    parser.add_argument('--remix', type=remix_setting, help='Saved campaign rules FLAGS:SEED:MODE')
    args = parser.parse_args()
    if 'locked-fallback' in args.case and (args.players != 2 or args.remix or os.name != 'nt'):
        parser.error('locked-fallback uses two Windows clients and supplies its own contrasting rules')
    args.results.mkdir(parents=True, exist_ok=False)
    summary = {}
    for case in args.case:
        summary[case] = cases[case](args)
        (args.results / 'result.json').write_text(json.dumps(summary, indent=2) + '\n', encoding='utf8')
        print(case, summary[case], flush=True)


if __name__ == '__main__':
    ensure_test_desktop()
    main()
