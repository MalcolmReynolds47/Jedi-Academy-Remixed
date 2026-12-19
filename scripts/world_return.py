"""Return to two still-running copies of one map without conceding a builder's work."""
from contextlib import ExitStack
from pathlib import Path
import random
import re
import runpy
import socket
import time

import jar_test_desktop as desktop
from mp_local_lab import check_status, server_status
from mp_world_smoke import decode

worlds = runpy.run_path(str(Path(desktop.__file__).with_name('test-mp-managed-worlds.py')))
Worker, duplicate = worlds['Worker'], worlds['duplicate']
wait_text, signal, travel = worlds['wait_text'], worlds['signal'], worlds['timed_travel']
PROP = 22609847


def snapshot(p):
    start = len(p.text())
    p.do('cmd jar_setting show')
    wait_text(p, start, ' : jarsettings ')
    wait_text(p, start, ' : jarstats ')
    text = p.text()[start:]
    owned, props, _, actors, links = map(int, re.findall(r' : jarstats (\d+) (\d+) (\d+) (\d+) (\d+)', text)[-1])
    settings = list(map(float, re.findall(r' : jarsettings ([^\r\n]+)', text)[-1].split()))
    return dict(mine=owned, props=props, actors=actors, links=links, settings=settings)


def configure(p, slack, rotation, allow):
    for command in (f'jar_setting slack_{slack}', f'jar_setting rotation_{rotation}', f'jar_allowTools {allow}'):
        signal(p, 'cmd ' + command, ' : jarsettings ')
        time.sleep(.3)
    result = snapshot(p)
    assert result['settings'][0] == slack and result['settings'][4:] == [rotation, allow, 1], result
    return result


def create(p):
    prior = snapshot(p)
    p.do('centerview', '+lookdown', 'wait 18', '-lookdown', f'cmd jar_spawn {PROP}')
    time.sleep(.6)
    after = snapshot(p)
    assert after['mine'] == prior['mine'] + 1 and after['props'] == prior['props'] + 1, (prior, after)
    return after


def undo(p):
    start = len(p.text())
    p.do('cmd jar_undo')
    result = wait_text(p, start, 'Undo: ')
    time.sleep(.4)
    return snapshot(p), re.findall(r'Undo: ([^"\r\n]+)', result)[0]


def pick_world_ports(lab):
    desktop.require_private_desktop()
    # Keep short-lived loopback status sockets out of this eight-port range.
    for _ in range(64):
        base = random.randrange(33000, 43000)
        try:
            with ExitStack() as stack:
                for port in range(base, base + 8):
                    sock = stack.enter_context(socket.socket(socket.AF_INET, socket.SOCK_DGRAM))
                    sock.bind(('127.0.0.1', port))
        except OSError:
            continue
        lab.port = base
        lab.profiles = lab.host / 'hosts' / str(base)
        break
    else:
        raise RuntimeError('No private range available.')
    print('Requested private base port', base, flush=True)


def roundtrip(lab, report, args):
    desktop.require_private_desktop()
    failures = report['failures'] = []

    def expect(name, condition):
        if not condition:
            failures.append(name)
            print('FAILED', name, flush=True)

    def live(player):
        report['pids'].append(player.process.pid)
        return player

    def record(name, data):
        report[name] = data
        print(name, data, flush=True)
        return data

    settings = ('set developer 1', 'set jar_sharedEditing 0', 'set jar_playerTools 1',
                'set jar_mapActorEditing 0', 'set jar_worldAutoSave 120', 'set jar_worldIdleSeconds 0',
                f'set jar_cleanupDisconnect {int(args.cleanup)}')
    owner = live(lab.start(settings=settings))
    session = check_status(lab.port, [owner.name])['jar_worldSession']

    def people(first, second=None):
        a = check_status(lab.port, first, session=session)
        fields = [a] if second is None else [a, check_status(lab.port + 1, second, slot=2, session=session)]
        for status in fields:
            assert status['jar_sharedEditing'] == '0', status

    first = Worker(lab, 1, owner, session)
    report['managers'].append(first.manager)
    report['workers'].append(first.pid)
    guest = live(lab.client('Guest', f'connect 127.0.0.1:{lab.port}', settings=('set developer 1',)))
    people(['Control', 'Guest'])
    signal(owner, 'cmd jar_world_list', 'jar_world_list 1 1 1')
    signal(guest, 'cmd jar_world_list', 'jar_world_list 1 0 1')
    signal(guest, 'cmd jar_world_create mp/ffa3', 'Only the server owner can do that.')
    initial = record('defaults', snapshot(guest))
    configure(guest, 2.5, 27, 0)
    beginning = record('entry', create(guest))
    second, _ = duplicate(lab, owner, guest, session, first)
    report['workers'].append(second.pid)
    record('outbound_time', travel(guest, 2))
    people(['Control'], ['Guest'])
    signal(guest, 'cmd jar_world_list', 'jar_world_list 2 0 2')
    signal(guest, 'cmd jar_world_create mp/ffa3', 'Only the server owner can do that.')
    second_initial = record('destination', snapshot(guest))
    expect('destination had foreign props', not second_initial['mine'] and not second_initial['props'])
    expect('player tool opt-out lost when changing worlds', second_initial['settings'][5] == 0)
    expect('world-specific settings leaked into new world', second_initial['settings'][:5] == initial['settings'][:5])
    configure(guest, 3.75, 42, 0)
    other = record('duplicate', create(guest))
    before = record('anchor_while_away', snapshot(owner))
    expect('origin object missing', before['props'] == 1 and before['mine'] == 0)
    # Join a different client while the old slot is available. A reused slot
    # or identical display name is never proof of ownership.
    visitor = live(lab.client('Visitor', f'connect 127.0.0.1:{lab.port}',
                              settings=('set developer 1', 'set name Guest')))
    people(['Control', 'Guest'], ['Guest'])
    newcomer = record('other_player', snapshot(visitor))
    expect('different player inherited state', newcomer['mine'] == 0 and newcomer['settings'] == initial['settings'])
    unchanged, message = undo(visitor)
    expect('different player removed former occupant objects', 'no spawned' in message and unchanged == newcomer)
    visitor_own = record('other_builder', create(visitor))
    record('return_time', travel(guest, 1))
    people(['Control', 'Guest', 'Guest'], [])
    signal(guest, 'cmd jar_world_list', 'jar_world_list 1 0 2')
    returned = record('returned', snapshot(guest))
    expect('origin ownership and Undo lost', returned['mine'] == 1 and returned['props'] == 2)
    expect('origin settings lost', returned['settings'] == beginning['settings'])
    guest.screenshot('busy-return')
    # One layer of the first builder's Undo stack survived the original
    # trip. Add another then verify both, including after a refused move.
    two = record('two_original', create(guest))
    both = record('busy_other', snapshot(visitor))
    expect('second builder changed state', both == dict(visitor_own, props=3))
    if args.rollback:
        folder = lab.profiles / 'world-3' / lab.mod.name
        folder.mkdir(parents=True)
        (folder / 'autoexec.cfg').write_text('set g_password "private-test-decline"\n')
        signal(owner, 'cmd jar_world_create mp/ffa3', 'jar_world_offer 3 mp/ffa3', 40)
        check_status(lab.port + 2, [], slot=3, session=session)
        declined = Worker(lab, 3, owner, session)
        report['workers'].append(declined.pid)
        record('rollback_time', travel(guest, 3, rollback=True))
        people(['Control', 'Guest', 'Guest'], [])
        expect('refused transfer lost builder state', snapshot(guest) == two)
        expect('refused traveler changed other guest', snapshot(visitor) == both)
    # Keep the original player in this world while the controller travels.
    record('controller_travel', travel(owner, 2))
    people(['Guest', 'Guest'], ['Control'])
    signal(owner, 'cmd jar_world_list', 'jar_world_list 2 1 ')
    other_owner = record('controller_in_secondary', snapshot(owner))
    expect('controller received guest property', other_owner['mine'] == 0 and other_owner['props'] == 1)
    signal(guest, 'cmd jar_world_save_now', 'Only the server owner can do that.')

    def saved(worker):
        owner.do('cmd jar_world_save_now')
        folder = worker.profile / 'jar/worlds'
        deadline = time.monotonic() + 6
        while time.monotonic() < deadline:
            paths = list(folder.glob('auto_*.jrw'))
            if paths:
                content = decode(max(paths, key=lambda f: f.stat().st_mtime_ns))
                return [[row[0], *row[7:10]] for row in content['nodes']]
            time.sleep(.2)
        raise AssertionError('No save in world ' + str(worker.slot))

    props2 = record('saved_2', saved(second))
    record('controller_return', travel(owner, 1))
    people(['Control', 'Guest', 'Guest'], [])
    signal(owner, 'cmd jar_world_list', 'jar_world_list 1 1 ')
    props1 = record('saved_1', saved(first))
    expect('same map save folders crossed', first.profile != second.profile and
           [n[0] for n in props1] == [PROP] * 3 and [n[0] for n in props2] == [PROP])
    after, message = undo(guest)
    record('entry_undo_1', [after, message])
    expect('first Undo failed', 'last spawned' in message and after == returned)
    expect('Undo crossed owners', snapshot(visitor) == visitor_own)
    after, message = undo(guest)
    record('entry_undo_2', [after, message])
    expect('second Undo failed', 'last spawned' in message and after == dict(returned, mine=0, props=1))
    expect('origin peer lost owned prop', snapshot(visitor) == dict(visitor_own, props=1))
    after, message = undo(visitor)
    record('other_builder_undo', [after, message])
    expect('other Undo failed', 'last spawned' in message and not after['mine'] and not after['props'])
    record('second_return_time', travel(guest, 2))
    people(['Control', 'Guest'], ['Guest'])
    second_snap = record('second_return', snapshot(guest))
    expect('second ownership or settings lost', second_snap == other)
    after, message = undo(guest)
    record('secondary_undo', [after, message])
    expect('secondary Undo failed', 'last spawned' in message and not after['props'])
    expect('other player changed during travel', snapshot(visitor)['mine'] == 0)
    for worker in (first, second):
        worker.validate(worker.handle)
    # Give this builder one creation per world and then quit intentionally
    # from the secondary. The prior occupant is never restored by name.
    travel(guest, 1)
    people(['Control', 'Guest', 'Guest'], [])
    create(guest)
    travel(guest, 2)
    people(['Control', 'Guest'], ['Guest'])
    create(guest)
    expect('voluntary departure treated as quit', snapshot(owner)['props'] == 1)
    guest.close()
    people(['Control', 'Guest'], [])
    expected = 0 if args.cleanup else 1
    time.sleep(2)
    prior = record('after_quit_origin', snapshot(owner))
    expect('wrong cleanup for prior world', prior['props'] == expected)
    travel(visitor, 2)
    people(['Control'], ['Guest'])
    destination = record('after_quit_secondary', snapshot(visitor))
    expect('wrong cleanup for current world', destination['props'] == expected)
    expect('same-name guest inherited settings or objects after quit',
           destination['mine'] == 0 and destination['settings'] == initial['settings'])
    check, msg = undo(visitor)
    expect('same-name guest adopted abandoned prop', 'no spawned' in msg and check == destination)
    slot_log = (first.profile / 'qconsole.log').read_text(errors='replace')
    slots = list(map(int, re.findall(r'ClientBegin: (\d+)', slot_log)))
    record('entry_slots', slots)
    expect('did not exercise a reused slot', slots[:4] == [0, 1, 1, 2])
    visitor.close()
    lab.stop(owner)
    assert server_status(lab.port + 1) == ({}, [])
    assert not failures, failures
