# SPDX-License-Identifier: GPL-2.0-only
"""Recover a party whose organizer missed the repeated-wipe notice.

The only manual save for the original rules is in free fall on Taspir II.
The autosave and a healthy manual save use different rules. Automatic retry
must pause, leaving the returning host free to choose the healthy save.
In a separate room on Korriban, let a guest drop while the host browses
checkpoints and an automatic retry waits for the saved game to return.
"""
from contextlib import ExitStack
from copy import copy
import json
from pathlib import Path
import re

from jar_test_desktop import ensure_test_desktop
from mp_campaign_play import Party, arena, exit_arena, mission
from mp_campaign_rules import party_items, unavailable_bank_file
from mp_local_lab import arguments
from mp_network_smoke import send


LEVEL = 'taspir2'
HEALTHY = '31:73:0'
PROFILES = {0: ('jedi_hm/default', 'single_1', '4', '1'),
            1: ('jedi_tf/default', 'single_4', '3', '2')}
PAUSED = 2
WAITING = 3


def wire(client):
    return Path(client[2].log.name).read_text(encoding='utf8', errors='replace')


def menu(client, expected):
    # Read the final row, never an earlier valid row if the last is incomplete.
    line = [s for s in wire(client).splitlines() if 'jar_mission "' in s][-1]
    match = re.search(r'jar_mission "([0-9 -]+)" (\d+) (\d+) (\d+)(?: (\d+))?$', line)
    assert match, line
    raw, actions, catch_up, roles, state = match.groups()
    fields = list(map(int, raw.split()))
    assert len(fields) == 10 and int(state or 0) == expected, line
    if expected in (PAUSED, WAITING):
        assert not int(catch_up), line
    return dict(serial=fields[0], decision=fields[8], actions=int(actions),
                roles=int(roles), catch_up=int(catch_up), state=int(state or 0))


def paired(p, state):
    rows = [menu(c, state) for c in p.clients]
    assert [r['decision'] for r in rows] == [1, 0], rows
    assert rows[0]['serial'] == rows[1]['serial'] and rows[0]['roles'] == rows[1]['roles'], rows
    assert not rows[0]['actions'] & 4, rows
    return rows


def notice(client):
    lines = re.findall(r'cp "(Repeated failure\.[^"]+)"', wire(client))
    assert len(lines) == 1 and 'load another save from Campaign.' in lines[0], lines
    return lines[0]


def branch(args, name):
    trial = copy(args)
    trial.results /= name
    return trial


def capture(server, slot):
    return {f.name: f.read_bytes() for f in (server.mod/'campaign').glob(f'slot-{slot}*')}


def free_fall(args):
    # Stage the same retail fall as test-campaign-restart.py, but without
    # a safe previous generation. The game writes the actual manual slot.
    with mission(branch(args, 'fall'), LEVEL) as server:
        p = Party(server, 2, allow_down=True, appearances=PROFILES)
        p.skip_to('TASPIR2_OBJ1')
        party_items(p.clients, None)
        for n, client in enumerate(p.clients):
            send(client, f'setviewpos {-8530 - 110*n} -2088 1984 0')
        p.pump(.65)
        send(p.lead, 'campaign jar_campaign_save 2')
        p.pump(10, 'Campaign checkpoint saved 2')
        p.pump(.18)
        data = capture(server, 2)
        assert len(data) == 4, list(data)
        return data


def reconnect(p):
    # The guest continues receiving snapshots while the host is away.
    # Party indexes those snapshots by position in the client list.
    send(p.clients.pop(0), 'disconnect')
    p.lead = guest = p.clients[0]
    p.frames = [0]
    p.latest.clear()
    p.entering.clear()
    p.pump(3, 'ClientDisconnect: 0')
    p.pump(9, 'Automatic retry paused')
    p.pump(.6)
    alone = menu(guest, PAUSED)
    assert alone['decision'] and alone['actions'] & 4, alone
    assert int(p.latest[0][4]) <= 0
    report = dict(alone=alone, noticeGuest=notice(guest), framesAlone=p.frames[0])

    host = p.server.join('OwnerBack', PROFILES[0])
    assert host[3]['slot'] == 0
    host[2].request('watchlife')
    host[2].request('arsenal')
    p.clients.insert(0, host)
    p.lead = host
    p.frames = [0, 0]
    p.latest.clear()
    p.entering.clear()
    p.pump(1.35)
    report.update(after=paired(p, PAUSED), noticeOwner=notice(host),
                  healthAfter=[int(p.latest[i][4]) for i in range(2)])
    assert notice(guest) == report['noticeOwner'] == report['noticeGuest'], report
    assert report['healthAfter'][1] <= 0
    send(host, 'campaign jar_campaign_slots')
    p.pump(.65)
    assert 'jar_campaign_slots received' in wire(host)
    assert 'jar_campaign_slots received' not in wire(guest)
    assert p.log().count('Automatic retry paused') == 1 and 'Campaign ready' not in p.log()
    return report


def exercise(args):
    fatal = free_fall(args)

    def prepare(mod):
        for name, data in fatal.items():
            with (mod/'campaign'/name).open('xb') as f:
                f.write(data)

    with mission(branch(args, 'recover'), LEVEL, remix=HEALTHY, fixture=prepare, sv_zombietime=1) as server:
        p = Party(server, 2, allow_down=True, appearances=PROFILES)
        p.skip_to('TASPIR2_OBJ1')
        items = party_items(p.clients, HEALTHY)
        send(p.lead, 'campaign jar_campaign_save 1')
        p.pump(12, 'Campaign checkpoint saved 1')
        p.pump(.22)
        good = capture(server, 1)
        assert len(good) == 4 and capture(server, 2) == fatal
        p.offset += len(p.log())
        send(p.lead, 'campaign jar_campaign_load 2')
        for _ in range(2):
            p.pump(25, 'Campaign checkpoint restored 2')
            p.pump(12, 'Campaign failed MISSIONFAILED')
            p.pump(.22)
            assert len(p.latest) == 2 and all(int(row[4]) <= 0 for row in p.latest.values())
            party_items(p.clients, None)
            p.offset += len(p.log())

        report = dict(framesBefore=p.frames[:])
        report.update(reconnect(p))
        assert capture(server, 1) == good and capture(server, 2) == fatal
        send(p.lead, 'campaign jar_campaign_load 1')
        p.pump(25, 'Campaign checkpoint restored 1')
        p.pump(3.35)
        assert party_items(p.clients, HEALTHY) == items
        assert all(int(p.latest[i][4]) > 0 for i in range(2))
        assert 'Campaign failed' not in p.log()
        assert capture(server, 1) == good and capture(server, 2) == fatal
        assert all(notice(c) == report['noticeGuest'] for c in p.clients)
        report.update(restored=HEALTHY, manualPreserved=True, framesAfter=p.frames[:],
                      resumed=paired(p, 0))
        assert [r['catch_up'] for r in report['resumed']] == [0, 1]
        return report


def chapter_retry(args):
    # A chapter start has no archived world. An immediately fatal retry
    # must not overwrite the previous generation before trying it once.
    with mission(branch(args, 'entry'), 'kor1', cheats=False, sv_zombietime=1, remix=HEALTHY,
                 fixture=lambda mod: arena(mod, 'kor1', [])) as server:
        p = Party(server, 2, allow_down=True)
        p.pump(1.7)
        equipment = party_items(p.clients, HEALTHY)
        initial = capture(server, 0)
        assert len(initial) == 5, list(initial)

        def wipe():
            p.offset += len(p.log())
            assert all(int(p.latest[n][4]) > 0 for n in range(2))
            send(p.clients[1], 'kill')
            p.pump(4, 'Campaign down player 1')
            send(p.lead, 'kill')
            p.pump(5, 'Campaign failed MISSIONFAILED')
            p.pump(15, 'Campaign ready kor1|Automatic retry paused')
            p.pump(1.2)
            return p.log()

        first = wipe()
        assert 'Campaign ready kor1' in first and 'repeated failure' not in first
        assert capture(server, 0) == initial, 'Arrival replaced a bank during the retry window'
        second = wipe()
        assert second.count('Trying the previous checkpoint generation') == 1, second[-600:]
        assert 'Campaign ready kor1' in second and capture(server, 0) == initial
        third = wipe()
        assert 'Automatic retry paused' in third and 'Campaign ready' not in third
        rows = paired(p, PAUSED)
        notices = [notice(client) for client in p.clients]
        send(p.clients[1], 'campaign jar_campaign_restart')
        p.pump(5.4)
        assert p.log().count('Automatic retry paused') == 1 and 'Campaign ready' not in p.log()
        assert capture(server, 0) == initial and paired(p, PAUSED) == rows
        send(p.lead, 'campaign jar_campaign_restart')
        p.pump(15, 'Campaign ready kor1')
        p.pump(1.8)
        assert p.log().count('Campaign ready kor1') == 1
        assert party_items(p.clients, HEALTHY) == equipment
        assert all(int(p.latest[n][4]) > 0 for n in range(2))
        return dict(paused=rows, notices=notices, bothBanksPreserved=True,
                    restarted=paired(p, 0), frames=p.frames)


def early_trigger(args):
    # An authored checkpoint in the first three seconds should wait, then
    # win over the pending chapter entry once both players are safe.
    target = '{ "classname" "target_autosave" "targetname" "go" }'
    with mission(branch(args, 'trigger'), 'kor1', cheats=False, sv_zombietime=1,
                 fixture=lambda mod: exit_arena(mod, 'kor1', target)) as server:
        p = Party(server, 2, allow_down=True)
        p.pump(1.6)
        original = capture(server, 0)
        p.offset += len(p.log())
        send(p.clients[1], 'kill')
        p.pump(4, 'Campaign down player 1')
        send(p.lead, 'kill')
        p.pump(12, 'Campaign ready kor1')
        p.pump(.9)
        serial = paired(p, 0)[0]['serial']

        def editable(expected):
            row = re.findall(r'jar_rules (\d+) (\d) ([\d:]+) ([\d:]+)', wire(p.lead))[-1]
            assert row == (str(serial), str(expected), '0:0:0', '0:0:0'), row

        editable(1)
        p.hold('gunshot 5 0 640 0 36 127 0 0 50', 1.95)
        assert p.position()[0] > 385, p.position()
        editable(0)
        assert capture(server, 0) == original
        p.pump(6, 'Campaign checkpoint saved 0')
        p.pump(.5)
        editable(1)
        saved = capture(server, 0)
        assert saved != original and p.log().count('Campaign checkpoint saved 0') == 1
        send(p.lead, 'campaign jar_campaign_load 0')
        p.pump(15, 'Campaign checkpoint restored 0')
        p.pump(.6)
        assert saved == capture(server, 0)
        return dict(serial=serial, editable=[1, 0, 1], worldPreserved=True, frames=p.frames)


def wait_for_checkpoint(args):
    # Only the disposable autosave is busy. The server should keep the same
    # decision open while the host reads the slots, even if a guest leaves.
    with mission(branch(args, 'wait'), 'kor1', cheats=False, sv_zombietime=1,
                 fixture=lambda mod: arena(mod, 'kor1', [])) as server:
        p = Party(server, 2, allow_down=True)
        p.pump(1.7)
        items = party_items(p.clients, None)
        original = capture(server, 0)
        def generations(files):
            return {k: int.from_bytes(data[12:20], 'little') for k, data in files.items()
                    if k.endswith('-commit.dat') and data[:4] == b'JACS'}

        markers = generations(original)
        assert markers and len(set(markers.values())) == len(markers), markers
        latest = max(markers, key=markers.get)
        p.offset += len(p.log())
        with ExitStack() as waiting:
            for name in markers:
                waiting.enter_context(unavailable_bank_file(server.mod/'campaign', name))
            send(p.clients[1], 'kill')
            p.pump(4, 'Campaign down player 1')
            send(p.lead, 'kill')
            p.pump(5, 'Campaign failed MISSIONFAILED')
            p.pump(8, 'Campaign retry waiting for an available checkpoint')
            p.pump(.45)
            initial = paired(p, WAITING)
            send(p.lead, 'campaign jar_campaign_slots')
            p.pump(.65)
            assert 'jar_campaign_slots received' in wire(p.lead)
            assert 'jar_campaign_slots received' not in wire(p.clients[1])
            send(p.clients.pop(), 'disconnect')
            p.entering.discard(1)
            p.frames.pop()
            p.latest.pop(1)
            p.pump(3, 'ClientDisconnect: 1')
            p.pump(2.8)
            alone = menu(p.lead, WAITING)
            assert alone['decision'] and alone['serial'] == initial[0]['serial'], alone
            guest = server.join('GuestBack')
            guest[2].request('watchlife')
            guest[2].request('arsenal')
            p.clients.append(guest)
            p.frames.append(0)
            p.pump(2.2)
            after = paired(p, WAITING)
            assert p.log().count('Campaign retry waiting for') == 1
            assert 'Campaign ready' not in p.log()

        p.pump(22, 'Campaign ready kor1')
        p.pump(1.2)
        assert capture(server, 0) == original
        before = paired(p, 0)[0]['serial']
        send(p.lead, f'campaign jar_campaign_apply {before} {HEALTHY}')
        p.pump(.65)

        def check_target(target):
            serial = paired(p, 0)[0]['serial']
            for client in p.clients:
                last = re.findall(r'jar_rules (\d+) (\d) ([\d:]+) ([\d:]+)', wire(client))[-1]
                assert last == (str(serial), str(int(client is p.lead)), '0:0:0', target), last
            return serial

        assert check_target(HEALTHY) != before
        p.pump(3.0)
        assert p.log().count('Campaign ready kor1') == 1
        assert all(int(p.latest[i][4]) > 0 for i in range(2))
        assert party_items(p.clients, None) == items
        # Re-entering the level creates a fresh automatic generation.
        current = capture(server, 0)
        for name in (latest, latest.replace('-commit.dat', '.dat')):
            assert current[name] == original[name], name
        assert len(generations(current)) == 2 and max(generations(current).values()) > markers[latest]
        # The delayed arrival keeps its original roll. A later manual save
        # must see the live edit made during the three-second window.
        send(p.lead, 'campaign jar_campaign_save 3')
        p.pump(8, 'Campaign checkpoint saved 3')
        p.pump(.3)
        manual = capture(server, 3)
        send(p.lead, 'campaign jar_campaign_load 3')
        p.pump(20, 'Campaign checkpoint restored 3')
        p.pump(1.0)
        check_target(HEALTHY)
        assert capture(server, 0) == current
        p.offset += len(p.log())
        send(p.lead, 'campaign jar_campaign_load 0')
        p.pump(20, 'Campaign ready kor1')
        p.pump(1.5)
        check_target('0:0:0')
        assert capture(server, 3) == manual
        return dict(waiting=initial, alone=alone, after=after, resumed=paired(p, 0),
                    previousPreserved=True, retainedEdit=HEALTHY, frames=p.frames)


if __name__ == '__main__':
    ensure_test_desktop()
    if not __debug__:
        raise RuntimeError('Assertions required')
    args = arguments()
    args.players = 2
    args.results.mkdir(parents=True, exist_ok=False)
    data = exercise(args)
    data['automatic'] = wait_for_checkpoint(args)
    data['entry'] = chapter_retry(args)
    data['trigger'] = early_trigger(args)
    (args.results / 'result.json').write_text(json.dumps(data, indent=2) + '\n', encoding='utf8')
    print(data, flush=True)
