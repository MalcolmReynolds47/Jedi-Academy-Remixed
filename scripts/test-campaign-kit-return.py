"""Verify campaign equipment, promotions and returning players on a local server."""
import argparse
import json
import os
from pathlib import Path
import re
import select
import shutil
import subprocess
import time

from jar_test_desktop import ensure_test_desktop
from mp_campaign_rules import party_items, remix_setting
from mp_network_smoke import OOB, send
from mp_scenario_server import scenario


class Party:
    def __init__(self, server):
        self.server = server
        self.members = {}
        self.loading = set()

    def join(self, name, appearance=None):
        client = self.server.join(name, appearance)
        self.members[client[1]] = client
        return client

    def leave(self, client):
        send(client, 'disconnect')
        del self.members[client[1]]

    def wait(self, query, timeout=30, active=None, action=None):
        deadline = time.monotonic() + timeout
        tick = 0
        while time.monotonic() < deadline:
            result = query()
            if result:
                return result
            assert self.server.proc.poll() is None
            if time.monotonic() >= tick:
                for sock, client in self.members.items():
                    move = action if client is active else 'move 0 0 0'
                    send(client, 'enter' if sock in self.loading else move)
                tick = time.monotonic() + .04
            for sock in select.select(list(self.members), [], [], .02)[0]:
                packet = sock.recv(65535)
                if packet.startswith(OOB):
                    continue
                reply = self.members[sock][2].request('read ' + packet.hex()).split()
                if reply[0] == 'gamestate':
                    self.server.map_name = reply[1]
                    self.loading.add(sock)
                    send(self.members[sock], 'enter')
                elif reply[0] == 'snapshot':
                    self.loading.discard(sock)
                elif reply[0] == 'disconnect':
                    raise AssertionError(reply)
        raise AssertionError((query, self.log()[-700:]))

    def log(self):
        return (self.server.mod / 'qconsole.log').read_text(encoding='utf8', errors='replace')

    def row(self, client, key, check, offset=0):
        def current():
            text = Path(client[2].log.name).read_text(encoding='utf8', errors='replace')
            rows = re.findall(key + r' "([-\d ]+)"', text[offset:])
            values = list(map(int, rows[-1].split())) if rows else []
            return values if values and check(values) else None
        return self.wait(current)

    def advance(self, delay):
        target = time.monotonic() + delay
        self.wait(lambda: time.monotonic() > target)

    def show(self, client, mission=10):
        offset = len(Path(client[2].log.name).read_text(encoding='utf8', errors='replace'))
        send(client, 'campaign jar_loadout show')
        return self.row(client, 'jar_loadout', lambda x: x[:2] == [0, mission], offset)


def look(client, slot):
    data = client[2].request(f'playerinfo {slot}').split()[1]
    if data == '-':
        return None
    fields = bytes.fromhex(data).decode('ascii').strip('\\').split('\\')
    info = dict(zip(fields[::2], fields[1::2]))
    return [info.get(field) for field in ('model', 'st', 'c1', 'ds')]


def views(owner, guest):
    return [[look(client, slot) for slot in range(2)] for client in (owner, guest)]


def stats(client):
    return list(map(int, client[2].request('campaignstats').split()[1:]))


def inventories(party, expected):
    members = list(party.members.values())
    party_items(members, expected)
    return [int(c[2].request('campaignpack').split()[6]) & 0xffff for c in members]


def check_choices(owner, guest, remix):
    # These kits have no guns in common aside from the compulsory pistol.
    # A shared roll may include that pistol or overlap an individual choice.
    first = {n for n in range(16) if owner & (1 << n)}
    second = {n for n in range(16) if guest & (1 << n)}
    bonus = (first & second) - {3, 4}
    arsenal = remix and (int(remix.split(':')[0]) & 16)
    assert first == {3, 4, 7, 9, 14} | bonus, (first, second)
    assert second == {3, 4, 5, 6, 12} | bonus, (first, second)
    if arsenal:
        assert 2 <= len(bonus) <= 3 and bonus <= {5, 6, 7, 8, 9, 10, 11, 15}, bonus
        if remix.endswith(':73:0'):
            assert bonus == {9, 11, 15}, bonus
    else:
        assert not bonus, bonus
    return sorted(bonus)


def act(p, client, command, reached):
    # Generic inputs can coincide with a previously processed tick.
    # Observe the result before retrying a toggle.
    deadline = 0

    def changed():
        nonlocal deadline
        if reached(stats(client)):
            return True
        if time.monotonic() >= deadline:
            send(client, command + ' 100 100 100')
            deadline = time.monotonic() + .6
        return False
    p.wait(changed, 6)


def handoff(p):
    owner = p.join('Owner')
    guest = p.join('Guest')
    p.wait(lambda: 'Campaign scene active' in p.log())
    send(owner, 'campaign jar_campaign_skip')
    p.wait(lambda: 'Campaign scene idle' in p.log(), 60)
    p.advance(.8)
    assert stats(owner)[0] == stats(guest)[0] == 3
    act(p, owner, 'holster', lambda s: s[1] == 0)
    p.advance(.6)
    act(p, owner, 'stance', lambda s: s[2] == 1)
    p.advance(.5)
    shown = p.show(owner, 19)
    assert shown[11] == 1, shown
    # Let the guest inherit the story. When the organizer returns and
    # manually saves, the guest still occupies the protagonist's mark.
    p.leave(owner)
    p.wait(lambda: 'Campaign protagonist handoff 0 to 1' in p.log())
    p.advance(2)
    owner = p.join('Returning')
    p.advance(.6)
    act(p, guest, 'holster', lambda s: s[1] == 2)
    act(p, guest, 'forcespeed', lambda s: s[3] < 90)
    before = stats(owner)
    other = stats(guest)
    assert before[:4] == [3, 0, 1, 100] and other[1] == 2, (before, other)
    send(owner, 'campaign jar_campaign_save 3')
    p.wait(lambda: 'Campaign checkpoint saved 3' in p.log())
    p.leave(guest)
    p.wait(lambda: 'Campaign protagonist handoff 1 to 0' in p.log())
    p.advance(.25)
    send(owner, 'campaign jar_campaign_load 3')
    p.wait(lambda: 'Campaign checkpoint restored 3, 1 returning, 1 players, leader 0' in p.log())
    p.advance(.2)
    current = stats(owner)
    assert current[:5] == before[:5], (before, other, current)
    checkpoint = {f.name: f.read_bytes() for f in (p.server.mod / 'campaign').glob('slot-3*')}
    return dict(case='handoff', returning=before, absent=other, restored=current), checkpoint


def academy(p, name, play):
    owner = p.join('Owner')
    # The host learns Strong. Newcomers receive Fast at the first
    # promotion and all three stances plus dual and staff at the second.
    if name == 'academy3':
        chapter, destination, tier, styles, stance, gear = 2, 19, 2, 6, 1, [8, 10, 13]
    else:
        chapter, destination, tier, styles, stance, gear = 4, 22, 3, 206, 3, [15, 11, 14]
    deadline = time.monotonic() + 160
    while 'Campaign exit +' not in p.log():
        assert time.monotonic() < deadline
        p.advance(.9)
        send(owner, 'campaign jar_campaign_skip')
    offer = p.row(owner, 'jar_loadout', lambda x: x[0] and x[1] == chapter)
    send(owner, f'campaign jar_loadout {offer[0]} 0 0 0 0 3 0')
    p.row(owner, 'jar_mission', lambda x: x[7] and x[8])
    send(owner, 'campaign jar_campaign_load 0')
    p.wait(lambda: p.log().count('Campaign ready ' + name) == 2)
    p.advance(.9)
    menu = p.row(owner, 'jar_mission', lambda x: x[7] and x[8])
    guest = p.join('Late')
    late = p.show(guest, chapter)
    leader = p.show(owner, chapter)
    send(owner, f'campaign jar_campaign_choose {menu[0]} {destination}')
    choice = p.row(guest, 'jar_loadout', lambda x: x[0] and x[1] == destination)
    assert late[4] == choice[4] == styles and choice[6] == late[6] == tier, (late, choice)
    assert leader[11] == 3 and leader[6] == tier
    picked = [*gear, choice[10], stance, 0]
    send(guest, 'campaign jar_loadout ' + ' '.join(map(str, [choice[0], *picked])))
    accepted = p.row(guest, 'jar_loadout', lambda x: x[5])
    assert accepted[7:13] == picked
    result = dict(case=name, late=late, owner=leader, choice=accepted)
    if not play:
        return result
    # Use the selected kit in play, including a throwable and Force Sense.
    send(owner, 'campaign jar_campaign_defaults')
    mission = 't2_trip' if tier == 2 else 't3_byss'
    p.wait(lambda: p.server.map_name == mission)
    p.row(guest, 'jar_mission', lambda x: x[1] == destination)
    p.wait(lambda: 'Campaign scene active' in p.log().split('Campaign ready ' + mission)[-1])
    send(owner, 'campaign jar_campaign_skip')
    p.wait(lambda: 'Campaign scene idle' in p.log().split('Campaign ready ' + mission)[-1], 110)
    p.advance(.65)
    inventory = int(guest[2].request('arsenal').split()[2])
    assert all(inventory & (1 << gun) for gun in gear), (inventory, gear)
    assert stats(guest)[2] == stance, stats(guest)
    for gun in [*gear, 4, 3]:
        p.wait(lambda: stats(guest)[0] == gun, 5, guest, f'gunshot {gun} 0 100 100 100')
        p.advance(.45)
    assert stats(guest)[3] == 100
    act(p, guest, 'forcesight', lambda s: s[3] < 100)
    return dict(result, equipped=gear, sense=True)


def blocked_restart(p, owner, attempt, automatic):
    # The fixture has two sealed banks. Deny access only to files in its
    # disposable server profile, never to the installation or user saves.
    import ctypes as c
    from ctypes import wintypes as w
    root = p.server.mod / 'campaign'
    markers = {name: int.from_bytes(data[12:20], 'little') for name, data in automatic.items()
               if name.endswith('-commit.dat') and data[:4] == b'JACS'}
    assert len(markers) == 2 and len(set(markers.values())) == 2, markers
    older, active = sorted(markers, key=markers.get)
    kernel = c.WinDLL('kernel32', use_last_error=True)
    create = kernel.CreateFileW
    create.argtypes = [w.LPCWSTR, w.DWORD, w.DWORD, c.c_void_p, w.DWORD, w.DWORD, w.HANDLE]
    create.restype = w.HANDLE
    close = kernel.CloseHandle
    close.argtypes = [w.HANDLE]
    close.restype = w.BOOL
    for name in (active, active.replace('-commit', ''), older.replace('-commit', '')):
        path = root / name
        assert path.is_file() and path.resolve().parent == root.resolve() and path.stat().st_nlink == 1
        handle = create(str(path), 0x80000000, 0, None, 3, 0, None)  # Read only, no sharing.
        if handle == c.c_void_p(-1).value:
            raise c.WinError(c.get_last_error())
        try:
            offset = len(p.log())
            send(owner, 'campaign '+attempt+' 31:74:0')
            p.wait(lambda: 'Campaign restart held.' in p.log()[offset:], 6)
            p.advance(.25)
            assert 'Campaign restarting' not in p.log()[offset:]
        finally:
            if not close(handle):
                raise c.WinError(c.get_last_error())
        assert {f.name: f.read_bytes() for f in root.glob('slot-0*')} == automatic
        print('Blocked restart preserved both banks with', name, 'unavailable', flush=True)


def change_rules(p, owner, guest, initial, kits, appearance, original, block):
    saves = p.server.mod / 'campaign'
    def slot(index):
        return {f.name: f.read_bytes() for f in saves.glob(f'slot-{index}*')}

    def menu(client):
        text = Path(client[2].log.name).read_text(encoding='utf8', errors='replace')
        matches = re.findall(r'jar_mission "(\d+) 10 [^"]+" (\d+) ', text)
        return tuple(map(int, matches[-1])) if matches else (0, 0)

    def available(previous):
        n, actions = menu(owner)
        if not n or n == previous or actions & 28 != 24:
            return None
        m, other = menu(guest)
        return n if m == n and not other & 16 else None

    manual = slot(3)
    automatic = slot(0)
    assert manual and automatic
    serial = p.wait(lambda: available(0), 10)
    # Neither a guest nor a stale confirmation, invalid flag combination
    # or out-of-range seed may overwrite the saved mission entry.
    attempt = f'jar_campaign_restart {serial}'
    for who, request in ((guest, attempt+' 16:74:0'),
                         (owner, 'jar_campaign_restart 0 16:74:0'),
                         (owner, attempt+' 32:74:0'),
                         (owner, attempt+' 31:2147483648:0'),
                         (owner, attempt+' 0:74:0'),
                         (owner, attempt+' 31:74:1 0')):
        send(who, 'campaign '+request)
        p.advance(.2)
        assert 'Campaign restarting' not in p.log()
        assert inventories(p, initial) == original
    if block:
        blocked_restart(p, owner, attempt, automatic)
        assert inventories(p, initial) == original and available(0) == serial
    assert slot(3) == manual and slot(0) == automatic
    summary = []
    for rules in ('31:74:0', None, '31:73:0', '31:73:0'):
        previous = serial
        offset = len(p.log())
        target = rules or '0:0:0'
        send(owner, f'campaign jar_campaign_restart {previous} {target}')
        p.wait(lambda: 'Campaign restarting t1_danger from mission entry' in p.log()[offset:], 8)
        p.wait(lambda: 'Campaign ready t1_danger' in p.log()[offset:])
        serial = p.wait(lambda: available(previous))
        p.wait(lambda: views(owner, guest) == [appearance, appearance], 8)
        p.advance(.4)
        assert [p.show(owner), p.show(guest)] == kits
        carried = inventories(p, rules)
        bonus = check_choices(carried[1], carried[0], rules)
        if target == '31:74:0':
            assert bonus == [5, 6, 7], bonus
        if rules == initial:
            assert carried == original
        assert slot(3) == manual
        summary.append(dict(rules=target, weapons=carried, bonus=bonus))
        # Replay a real, previously valid request after a full map change.
        send(owner, f'campaign jar_campaign_restart {previous} 1:101:1')
        p.advance(.4)
        assert p.log()[offset:].count('Campaign restarting') == 1
        assert inventories(p, rules) == carried

    offset = len(p.log())
    send(owner, 'campaign jar_campaign_load 3')
    p.wait(lambda: 'Campaign checkpoint restored 3, 2 returning' in p.log()[offset:])
    p.advance(.6)
    assert inventories(p, initial) == original
    assert [p.show(owner), p.show(guest)] == kits
    assert slot(3) == manual
    return summary


def reload_offers(p, owner, guest, menu, earlier):
    # A player can be choosing equipment while the host reloads the
    # mission selector. An answer to the earlier offer must stay stale.
    def mark(client):
        return len(Path(client[2].log.name).read_text(encoding='utf8', errors='replace'))

    offset = mark(owner)
    send(owner, 'campaign jar_campaign_load 0')
    p.wait(lambda: p.log().count('Campaign ready t1_inter') == 2)
    current = p.row(owner, 'jar_mission', lambda x: x[7] and x[8], offset)
    assert current[0] != menu[0], (menu, current)
    clients = (owner, guest)
    offsets = [mark(c) for c in clients]
    send(owner, f'campaign jar_campaign_choose {current[0]} 10')
    offers = [p.row(c, 'jar_loadout', lambda x: x[0] and not x[5], pos)
              for c, pos in zip(clients, offsets)]
    assert all(row[1:3] == [10, 3] for row in offers), offers
    old = earlier[1]
    send(guest, f'campaign jar_loadout {old[0]} 7 9 14 3 {old[11]} 1')
    p.advance(.5)
    observed = []
    for c in clients:
        offset = mark(c)
        send(c, 'campaign jar_loadout show')
        observed.append(p.row(c, 'jar_loadout', lambda x: x[0], offset))
    assert observed == offers, (earlier, offers, observed)
    assert {row[0] for row in earlier}.isdisjoint(row[0] for row in offers), (earlier, offers)
    send(guest, f'campaign jar_loadout {offers[1][0]} 7 9 14 3 {offers[1][11]} 1')
    ready = p.row(guest, 'jar_loadout', lambda x: x[5])
    assert ready[0] == offers[1][0] and ready[7:11] == [7, 9, 14, 3], ready
    return dict(case='reload', before=[r[0] for r in earlier], after=[r[0] for r in offers],
                staleAccepted=False, newAccepted=True)


def run(args, case):
    name = {'handoff': 't2_trip', 'rejoin': 't1_inter', 'late': 't1_inter', 'reload': 't1_inter'}.get(case, case)
    early = case == 'rejoin'
    def prepare(mod):
        for src in args.package.glob('*.pk3'):
            try:
                (mod / src.name).hardlink_to(src.resolve())
            except OSError:
                shutil.copyfile(src, mod / src.name)
        writer = args.build / 'jar_mp_campaign_save_tests.exe'
        command = ['--remix', name, 'test', args.remix] if args.remix else ['--mission', name]
        data = subprocess.check_output([str(writer.resolve()), *command], text=True)
        (mod / 'campaign').mkdir()
        expected = {'campaign/slot-0-a-commit.dat', 'campaign/slot-0-a.dat', 'campaign/slot-0.txt'}
        for line in data.splitlines():
            path, body = line.split()
            expected.remove(path)
            (mod / path).write_bytes(bytes.fromhex(body))
        assert not expected

    def start(folder, setup=prepare, host=0, slot=0):
        return scenario(args.game_data, args.build, args.results / folder, name, prepare=setup,
                        cheats=False, sv_maxclients=2, sv_zombietime=1, jar_sandbox=0, jar_campaign=1,
                        jar_campaignHost=host, jar_campaignParty='test', jar_campaignLoad=1,
                        jar_campaignSlot=slot)

    if case == 'handoff':
        with start(case) as server:
            p = Party(server)
            result, checkpoint = handoff(p)
            original = inventories(p, args.remix)

        # Reopen the same synthetic save, with the organizer joining a
        # different seat after a new participant has resumed the story.
        def restored(mod):
            prepare(mod)
            for file, body in checkpoint.items():
                (mod / 'campaign' / file).write_bytes(body)

        with start('after-load', restored, 1, 3) as server:
            p = Party(server)
            other = p.join('Newcomer')
            p.wait(lambda: 'Campaign checkpoint restored 3, 0 returning, 1 players, leader 0' in p.log())
            p.advance(.3)
            assert stats(other)[:4] == [3, 2, 2, 100], stats(other)
            owner = p.join('Late')
            p.advance(.5)
            result['late'] = stats(owner)
            assert result['late'][:5] == result['returning'][:5], result
            assert inventories(p, args.remix)[1:] == original
        return result

    with start(case) as server:
        p = Party(server)
        if case.startswith('academy'):
            result = academy(p, case, args.play)
            result['weapons'] = inventories(p, args.remix)
            return result
        profile = ['jedi_tf/default', 'single_4', '#BC7153']
        partner = ['jedi_rm/default', 'single_2', '#55AACC']
        owner = p.join('Owner', profile)
        guest = p.join('Guest', partner)
        p.wait(lambda: 'Campaign scene active' in p.log())
        send(owner, 'campaign jar_campaign_skip')
        menu = p.row(owner, 'jar_mission', lambda x: x[7] and x[8])
        send(owner, f'campaign jar_campaign_choose {menu[0]} 10')
        a = p.row(owner, 'jar_loadout', lambda x: x[0] and not x[5])
        b = p.row(guest, 'jar_loadout', lambda x: x[0] and not x[5])
        party_items(p.members.values(), args.remix)
        assert a[1:3] == b[1:3] == [10, 3]
        if case == 'reload':
            return reload_offers(p, owner, guest, menu, (a, b))
        send(owner, f'campaign jar_loadout {a[0]} 7 9 14 3 {a[11]} 1')
        ready = p.row(owner, 'jar_loadout', lambda x: x[5])
        assert ready[7:11] == [7, 9, 14, 3]
        p.leave(owner)
        p.row(guest, 'jar_mission', lambda x: x[8])
        p.advance(2)
        if early:
            owner = p.join('Returning', profile)
            again = p.row(owner, 'jar_loadout', lambda x: x[0])
            assert again[0] != ready[0] and again[1:] == ready[1:], (again, ready)
        send(guest, f'campaign jar_loadout {b[0]} 5 6 12 1 {b[11]} 0')
        p.wait(lambda: server.map_name == 't1_danger' and 'Campaign ready t1_danger' in p.log())
        p.row(guest, 'jar_mission', lambda x: x[1] == 10)
        if not early:
            owner = p.join('Returning')
        p.row(owner, 'jar_mission', lambda x: x[1] == 10 and x[8])
        kits = []
        for client, before, kit, power in ((owner, a, [7, 9, 14], 3), (guest, b, [5, 6, 12], 1)):
            ranks = before[13:]
            ranks[power] += 1
            actual = p.show(client)
            assert actual[7:10] == kit and actual[13:] == ranks, (actual, kit, ranks)
            kits.append(actual)
        p.wait(lambda: 'Campaign scene active' in p.log().split('Campaign ready t1_danger')[-1])
        # The late owner's current MP appearance differs from the kit
        # confirmed before departure. Both clients must see the saved one.
        appearance = [[*profile, 'f'], [*partner, 'm']]
        p.wait(lambda: views(owner, guest) == [appearance, appearance], 6)
        p.advance(.3)
        # The guest stayed connected while the organizer rejoined.
        weapons = inventories(p, args.remix)
        bonus = check_choices(weapons[1], weapons[0], args.remix)
        send(owner, 'campaign jar_campaign_save 3')
        p.wait(lambda: 'Campaign checkpoint saved 3' in p.log())
        send(owner, 'campaign jar_campaign_load 3')
        p.wait(lambda: 'Campaign checkpoint restored 3, 2 returning' in p.log())
        assert [p.show(owner), p.show(guest)] == kits
        p.wait(lambda: views(owner, guest) == [appearance, appearance], 6)
        p.advance(.3)
        assert inventories(p, args.remix) == weapons
        restarts = change_rules(p, owner, guest, args.remix, kits, appearance, weapons, args.lock_save) if (
            args.restart_rules and early) else []
        return dict(case=case, kits=kits, appearance=appearance, saved=True, restored=True, restarts=restarts,
                    weapons=weapons, bonus=bonus)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('game-data', 'package', 'build', 'results'):
        parser.add_argument('--' + name, type=Path, required=True)
    cases = ('rejoin', 'late', 'handoff', 'academy3', 'academy5', 'reload')
    parser.add_argument('--case', choices=cases, nargs='+')
    parser.add_argument('--remix', type=remix_setting, help='Saved host rules FLAGS:SEED:MODE')
    parser.add_argument('--play', action='store_true', help='Exercise the promoted kits in their next missions')
    parser.add_argument('--restart-rules', action='store_true', help='Change the roll at mission restart after rejoining')
    parser.add_argument('--lock-save', action='store_true', help='Verify locked Windows journal files before changing the roll')
    args = parser.parse_args()
    if args.lock_save and (not args.restart_rules or os.name != 'nt'):
        parser.error('--lock-save requires Windows and --restart-rules')
    if args.restart_rules and args.case and 'rejoin' not in args.case:
        parser.error('--restart-rules requires the rejoin case')
    args.results.mkdir(parents=True)
    reports = []
    for case in args.case or cases:
        result = run(args, case)
        result['remix'] = args.remix
        reports.append(result)
        (args.results / 'result.json').write_text(json.dumps(reports, indent=2) + '\n')
        print(result, flush=True)


if __name__ == '__main__':
    ensure_test_desktop()
    main()
