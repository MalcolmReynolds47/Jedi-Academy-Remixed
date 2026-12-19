"""Travel between independent copies of a map on a private JA:R test desktop."""
import argparse
import ctypes as C
from ctypes import wintypes as W
import json
import os
from pathlib import Path
import re
import socket
import time

import jar_test_desktop as desktop

from mp_local_lab import check_status, laboratory, server_status

get_image = desktop.api(desktop.kernel, 'QueryFullProcessImageNameW', W.BOOL, W.HANDLE, W.DWORD,
                        W.LPWSTR, W.LPDWORD)
get_times = desktop.api(desktop.kernel, 'GetProcessTimes', W.BOOL, W.HANDLE, *([C.POINTER(C.c_uint64)] * 4))
in_job = desktop.api(desktop.kernel, 'IsProcessInJob', W.BOOL, W.HANDLE, W.HANDLE, C.POINTER(W.BOOL))
open_thread = desktop.api(desktop.kernel, 'OpenThread', W.HANDLE, W.DWORD, W.BOOL, W.DWORD)
thread_process = desktop.api(desktop.kernel, 'GetProcessIdOfThread', W.DWORD, W.HANDLE)


def clock():
    return time.perf_counter_ns() / 1_000_000_000


def require(test, message):
    if not test:
        raise RuntimeError(message)


def wait_text(player, offset, marker, timeout=20):
    deadline = clock() + timeout
    while clock() < deadline:
        text = player.text()[offset:]
        if marker in text:
            return text
        if player.process.poll() is not None:
            break
        time.sleep(.1)
    raise AssertionError((player.name, marker, player.text()[-1500:]))


def signal(player, command, marker, timeout=20):
    offset = len(player.text())
    player.do(command)
    return wait_text(player, offset, marker, timeout)


def timed_travel(player, slot, *, rollback=False):
    start = clock()
    reply = 'Returned to the previous world.' if rollback else 'Joined the new world.'
    signal(player, f'jar_world_join {slot}', 'JA:R travel: ' + reply, 65)
    return round(clock() - start, 3)


def sample_travel(guest, destination, entry, other):
    """Measure both live workers and the remaining player's command latency."""
    owner = entry.owner
    offset = len(owner.text())
    workers = (entry, other)
    before = [worker.sample() for worker in workers]
    peak = [item['private_mib'] for item in before]
    timings = []
    start = clock()
    owner.do(f'jar_world_join {destination}')
    while True:
        # Exercise the existing connection. Repeated server browser polls
        # consume the same address budget as connection setup on loopback.
        mark = len(guest.text())
        sent = clock()
        echo = guest.queue('cmd jar_setting show')
        while True:
            text = guest.text()[mark:]
            if echo in text and ' : jarstats ' in text:
                break
            require(guest.process.poll() is None and clock() - sent < 5, 'Guest stopped receiving world state')
            time.sleep(.005)
        timings.append(round((clock() - sent) * 1000, 3))
        after = [worker.sample() for worker in workers]
        peak = [max(previous, item['private_mib']) for previous, item in zip(peak, after)]
        if 'JA:R travel: Joined the new world.' in owner.text()[offset:]:
            break
        require(owner.process.poll() is None and clock() - start < 65, 'Controller transfer took too long')
        time.sleep(.15)
    return dict(seconds=round(clock() - start, 3), guest_command_ms=timings,
                workers=[dict(slot=worker.slot, cpu_s=round(b['cpu_s'] - a['cpu_s'], 4),
                              before_mib=a['private_mib'], peak_mib=high, after_mib=b['private_mib'])
                         for worker, a, b, high in zip(workers, before, after, peak)])


def image(handle):
    path = C.create_unicode_buffer(32768)
    size = W.DWORD(len(path))
    desktop.checked(get_image(handle, 0, path, C.byref(size)))
    return Path(path.value)


def process_times(handle):
    values = [C.c_uint64() for _ in range(4)]
    desktop.checked(get_times(handle, *(C.byref(x) for x in values)))
    born, _, system, user = (x.value for x in values)
    return born, (system + user) / 10000000


class Worker:
    """Observe only the dedicated process registered in this test's unique profile."""

    def __init__(self, test, slot, owner, session):
        self.test, self.slot, self.owner, self.session = test, slot, owner, session
        self.port = test.port + slot - 1
        self.profile = test.profiles / f'world-{slot}' / test.mod.name
        log = (self.profile / 'qconsole.log').read_text(errors='replace')
        pattern = r'JA:R QA worker=(\d+) thread=(\d+) born=(\d+) manager=(\d+) owner=(\d+) session=([0-9a-f]{32})'
        matches = re.findall(pattern, log)
        require(matches and matches[-1][5] == session, 'No matching isolated worker log')
        self.pid, self.thread, self.born, self.manager, controller = map(int, matches[-1][:5])
        require(controller == owner.process.pid and len({self.pid, controller, self.manager}) == 3,
                'Worker does not belong to this controller')
        self.handle = desktop.checked(desktop.open_process(0x101000, False, self.pid))
        test.stack.callback(desktop.close_handle, self.handle)
        self.validate(self.handle)

    def validate(self, handle):
        test = self.test
        _, private = desktop.require_private_desktop()
        require((test.game / '.jar-test-runtime').is_file() and test.game.resolve().parent == test.results.resolve()
                and test.mod.resolve().parent == test.game.resolve(), 'Disposable runtime required')
        require(self.owner.process.poll() is None and os.environ.get('JAR_TEST_SILENT') == '1',
                'Inactive test controller')
        require(desktop.wait_for(handle, 0) == 258 and process_times(handle)[0] == self.born,
                'Worker process changed')
        expected = test.mod / 'jar_server.x86_64.exe'
        require(image(handle) == expected, 'Worker is outside the isolated runtime')
        job = W.BOOL()
        desktop.checked(in_job(handle, None, C.byref(job)))
        require(job.value, 'Worker not in a supervised test job')
        control = desktop.checked(desktop.open_process(0x1000, False, self.manager))
        try:
            require(image(control) == expected, 'Manager is outside the isolated runtime')
        finally:
            desktop.close_handle(control)
        thread = desktop.checked(open_thread(0x0800, False, self.thread))
        try:
            require(thread_process(thread) == self.pid, 'Unexpected worker thread')
            actual = desktop.information(desktop.thread_desktop(self.thread), 2, C.create_unicode_buffer(256)).value
            require(actual == private, 'Worker left the private test desktop')
        finally:
            desktop.close_handle(thread)

    def sample(self):
        return dict(cpu_s=round(process_times(self.handle)[1], 4), private_mib=self.test.suite['memory_mib'](self))

    def fail_empty_secondary(self):
        # No game command can trigger this. Recheck identity using the exact
        # handle to act on, including its creation time to prevent PID reuse.
        require(self.slot == 2 and self.port == self.test.port + 1, 'Only the second QA copy may fail')
        fields, people = server_status(self.port)
        require(not people and fields.get('jar_worldSession') == self.session and
                fields.get('jar_worldId') == '2' and fields.get('jar_worldBasePort') == str(self.test.port),
                'Expected an empty secondary of this test session')
        handle = desktop.checked(desktop.open_process(0x101001, False, self.pid))
        try:
            self.validate(handle)
            desktop.checked(desktop.terminate(handle, 89))
            require(desktop.wait_for(handle, 5000) == 0, 'Isolated secondary did not exit')
        finally:
            desktop.close_handle(handle)


def failed_boot(test, owner, guest, session):
    # Deliberately occupy only this QA session's second UDP port. A failure
    # must leave the current world live and not consume a permanent slot.
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as busy:
        busy.bind(('127.0.0.1', test.port + 1))
        signal(owner, 'cmd jar_world_create mp/ffa3', "world's UDP port is busy.", 30)
        check_status(test.port, [owner.name, guest.name], session=session)
        with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as adjacent:
            adjacent.bind(('127.0.0.1', test.port + 2))
        wait_phase(owner, 2, test.port + 1, 'failed')
    time.sleep(.45)
    print('Busy UDP port reported and anchor survived', flush=True)


def cancel_pending(test, guest, owner, session):
    start = len(guest.text())
    guest.do('jar_world_join 2', 'jar_world_stay')
    wait_text(guest, start, 'JA:R travel: Staying in this world.')
    time.sleep(.65)
    assert 'Joining the new world' not in guest.text()[start:]
    check_status(test.port, [owner.name, guest.name], session=session)
    check_status(test.port + 1, [], slot=2, session=session)


def reattach(test, owner, guest, session):
    owner.close()
    check_status(test.port, [guest.name], session=session)
    returned = test.client('Return', f'jar_manager_attach {test.port}', test.port + 7,
                           settings=('set developer 1',))
    check_status(test.port, [guest.name, returned.name], session=session)
    signal(returned, 'cmd jar_world_list', 'jar_world_list 1 1 ')
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as free:
        free.bind(('127.0.0.1', test.port + 7))
    print('Reattached controller released the server port range', flush=True)
    return returned


def duplicate(test, owner, guest, session, first):
    start = clock()
    guest_offset, owner_offset = len(guest.text()), len(owner.text())
    old_before = first.sample()
    owner.do('cmd jar_world_create mp/ffa3')
    timings, misses = [], 0
    marker = f'jar_world_offer 2 mp/ffa3 {test.port+1}'
    while clock() - start < 50:
        sent = time.perf_counter_ns()
        status, names = server_status(test.port)
        if status:
            assert status['jar_worldSession'] == session and names == sorted([guest.name, owner.name])
            timings.append(round((time.perf_counter_ns() - sent) / 1000000, 3))
        else:
            misses += 1
        if marker in guest.text()[guest_offset:]:
            break
        time.sleep(.18)
    wait_text(guest, guest_offset, marker, 3)
    wait_text(owner, owner_offset, marker, 3)
    assert timings and not misses, (timings, misses)
    guest.do('jar_world_stay')
    check_status(test.port+1, [], slot=2, session=session)
    other = Worker(test, 2, owner, session)
    assert first.pid != other.pid and first.manager == other.manager
    result = dict(ready_s=round(clock() - start, 3), entry_response_ms=timings, missed=misses,
                  entry_before=old_before, entry_after=first.sample(), secondary=other.sample())
    print('Background load', result, flush=True)
    return other, result


def communicate(owner, guest):
    signal(owner, 'cmd jar_world_list', 'jar_world_player 1 "Guest')
    signal(guest, 'cmd jar_world_list', 'jar_world_player 2 "Control')
    time.sleep(1.2)
    start = len(guest.text())
    owner.do('say outbound-bridge')
    text = wait_text(guest, start, 'outbound-bridge')
    assert '[mp/ffa3 #2]' in text
    start = len(owner.text())
    guest.do('say inbound-bridge')
    text = wait_text(owner, start, 'inbound-bridge')
    assert '[mp/ffa3 #1]' in text
    time.sleep(1.2)
    start = len(owner.text())
    signal(guest, 'cmd jar_world_local private-to-entry', '[Here]')
    time.sleep(.65)
    assert 'private-to-entry' not in owner.text()[start:]
    print('Global labels and local chat isolation passed', flush=True)


def expect_props(player, expected):
    deadline = clock() + 8
    while clock() < deadline:
        start = len(player.text())
        player.do('cmd jar_setting show')
        time.sleep(.35)
        stats = re.findall(r' : jarstats \d+ (\d+) ', player.text()[start:])
        if stats and int(stats[-1]) == expected:
            return
    raise AssertionError((player.name, expected, 'wrong replicated prop count', stats))


def save_copy(test, owner, worker):
    from mp_world_smoke import decode
    owner.do('centerview', '+lookdown', 'wait 18', '-lookdown', 'cmd jar_spawn 22609847')
    time.sleep(.6)
    owner.do('cmd jar_world_save_now')
    time.sleep(.7)
    directory = worker.profile / 'jar/worlds'
    names = [row[0] for path in directory.glob('auto_*.jrw') for row in decode(path)['nodes']]
    assert 22609847 in names, names
    other = test.profiles / 'world-1' / test.mod.name / 'jar/worlds'
    assert not any(row[0] == 22609847 for path in other.glob('auto_*.jrw') for row in decode(path)['nodes'])


def wait_phase(owner, slot, port, phase, timeout=30):
    deadline = clock() + timeout
    marker = f'jar_world_info {slot} mp/ffa3 {port} {phase}'
    while clock() < deadline:
        start = len(owner.text())
        owner.do('cmd jar_world_list')
        time.sleep(.45)
        if marker in owner.text()[start:]:
            return
    raise AssertionError((marker, owner.text()[-1200:]))


def rollback(test, owner, session):
    # A private, password-protected test destination refuses this one
    # transfer. The client must return to the original world on its own.
    folder = test.profiles / 'world-3' / test.mod.name
    folder.mkdir(parents=True)
    (folder / 'autoexec.cfg').write_text('set g_password "isolated-test-deny"\n')
    signal(owner, 'cmd jar_world_create mp/ffa3', 'jar_world_offer 3 mp/ffa3', 40)
    check_status(test.port+2, [], slot=3, session=session)
    seconds = timed_travel(owner, 3, rollback=True)
    check_status(test.port, [owner.name, 'Guest'], session=session)
    return seconds


def execute(args):
    with laboratory(args) as test:
        owner = test.start(settings=('set developer 1', 'set jar_worldAutoSave 30', 'set jar_worldAutoLoad 1',
                                     'set jar_cleanupDisconnect 0',
                                     f'set jar_worldIdleSeconds {6 if args.hibernate else 0}'))
        status = check_status(test.port, [owner.name])
        session = status['jar_worldSession']
        first = Worker(test, 1, owner, session)
        guest = test.client('Guest', f'connect 127.0.0.1:{test.port}', settings=('set developer 1',))
        check_status(test.port, [owner.name, guest.name], session=session)
        signal(owner, 'cmd jar_world_list', 'jar_world_list 1 1 1')
        signal(guest, 'cmd jar_world_list', 'jar_world_list 1 0 1')
        signal(guest, 'cmd jar_world_create mp/ffa3', 'Only the server owner can do that.')
        if args.recovery:
            failed_boot(test, owner, guest, session)
        second, result = duplicate(test, owner, guest, session, first)
        if args.recovery:
            cancel_pending(test, guest, owner, session)
            result.update(failed_boot_recovered=True, canceled_travel=True)
        result['outbound'] = sample_travel(guest, 2, first, second)
        result['to_second_s'] = result['outbound']['seconds']
        check_status(test.port, [guest.name], session=session)
        check_status(test.port + 1, [owner.name], slot=2, session=session)
        print('Voluntary travel completed', result['to_second_s'], flush=True)
        communicate(owner, guest)
        result.update(roster=True, cross_world_chat=True, local_chat=True, guest_stayed=True)
        if args.hibernate:
            expect_props(owner, 0)
            save_copy(test, owner, second)
            expect_props(owner, 1)
            expect_props(guest, 0)
        result['return'] = sample_travel(guest, 1, first, second)
        result['to_first_s'] = result['return']['seconds']
        check_status(test.port, [owner.name, guest.name], session=session)
        check_status(test.port+1, [], slot=2, session=session)
        if args.hibernate:
            wait_phase(owner, 2, test.port+1, 'sleeping', 45)
            assert desktop.wait_for(second.handle, 1) == 0
            result['resume_s'] = timed_travel(owner, 2)
            check_status(test.port+1, [owner.name], slot=2, session=session)
            second = Worker(test, 2, owner, session)
            assert first.manager == second.manager
            expect_props(owner, 1)
            expect_props(guest, 0)
            result['restored_prop_isolated'] = True
            print('Empty secondary slept, then resumed', result['resume_s'], flush=True)
            timed_travel(owner, 1)
            check_status(test.port, [owner.name, guest.name], session=session)
            check_status(test.port+1, [], slot=2, session=session)
        if args.crash:
            second.fail_empty_secondary()
            wait_phase(owner, 2, test.port+1, 'failed')
            check_status(test.port, [owner.name, guest.name], session=session)
            start = len(owner.text())
            guest.do('say entry-after-failure')
            wait_text(owner, start, 'entry-after-failure')
            result['recovery_s'] = timed_travel(owner, 2)
            check_status(test.port+1, [owner.name], slot=2, session=session)
            restarted = Worker(test, 2, owner, session)
            assert restarted.manager == first.manager and restarted.born != second.born
            timed_travel(owner, 1)
            print('Secondary fault contained and restarted', flush=True)
        if args.rollback:
            result['rollback_s'] = rollback(test, owner, session)
            print('Failed transfer returned to source', result['rollback_s'], flush=True)
        if args.recovery:
            owner = reattach(test, owner, guest, session)
            result['reattach_freed_port'] = True
        guest.close()
        check_status(test.port, [owner.name], session=session)
        test.stop(owner)
        assert desktop.wait_for(first.handle, 5000) == 0
        result['graceful_stop'] = True
        (test.results / 'result.json').write_text(json.dumps(result, indent=2) + '\n')
        print(result, flush=True)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--game-data', type=Path, required=True)
    parser.add_argument('--package', type=Path, required=True)
    parser.add_argument('--build', type=Path)
    parser.add_argument('--results', type=Path, required=True)
    parser.add_argument('--hibernate', action='store_true', help='Exercise the game save and reload handshake')
    parser.add_argument('--crash', action='store_true', help='Fault only the verified empty secondary QA process')
    parser.add_argument('--recovery', action='store_true', help='Busy port, canceled travel and controller reattachment')
    parser.add_argument('--rollback', action='store_true', help='Check return from a refused transfer')
    execute(parser.parse_args())
