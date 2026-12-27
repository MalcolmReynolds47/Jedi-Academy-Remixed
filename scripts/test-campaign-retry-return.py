# SPDX-License-Identifier: GPL-2.0-only
"""Recover a party whose organizer missed the repeated-wipe notice.

The only manual save for the original rules is in free fall on Taspir II.
The autosave and a healthy manual save use different rules. Automatic retry
must pause, leaving the returning host free to choose the healthy save.
"""
from copy import copy
import json
from pathlib import Path
import re

from jar_test_desktop import ensure_test_desktop
from mp_campaign_play import Party, mission
from mp_campaign_rules import party_items
from mp_local_lab import arguments
from mp_network_smoke import send


LEVEL = 'taspir2'
HEALTHY = '31:73:0'
PROFILES = {0: ('jedi_hm/default', 'single_1', '4', '1'),
            1: ('jedi_tf/default', 'single_4', '3', '2')}
PAUSED = 2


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
    if expected == PAUSED:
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


if __name__ == '__main__':
    ensure_test_desktop()
    if not __debug__:
        raise RuntimeError('Assertions required')
    args = arguments()
    args.players = 2
    args.results.mkdir(parents=True, exist_ok=False)
    data = exercise(args)
    (args.results / 'result.json').write_text(json.dumps(data, indent=2) + '\n', encoding='utf8')
    print(data, flush=True)
