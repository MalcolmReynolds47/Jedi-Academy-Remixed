"""Exercise a multiplayer client across renderer/audio restarts while observing the user's desktop read-only."""
import argparse
import ctypes as C
from ctypes import wintypes as W
from contextlib import ExitStack
from hashlib import sha256
import json
import os
from pathlib import Path
import re
import runpy
import shutil
import subprocess
import sys
import threading
import time

import jar_test_desktop as isolation


def window_pids():
    """SDL windows on this thread's desktop only; never brings a window to the front."""
    ids = set()
    user = isolation.user
    kind = C.WINFUNCTYPE(W.BOOL, W.HWND, W.LPARAM)
    classname = isolation.api(user, 'GetClassNameW', W.INT, W.HWND, W.LPWSTR, W.INT)
    get_pid = isolation.api(user, 'GetWindowThreadProcessId', W.DWORD, W.HWND, W.LPDWORD)
    enum = isolation.api(user, 'EnumDesktopWindows', W.BOOL, W.HANDLE, kind, W.LPARAM)

    @kind
    def visit(hwnd, unused):
        name = C.create_unicode_buffer(80)
        if classname(hwnd, name, len(name)) and name.value == 'SDL_app':
            pid = W.DWORD()
            get_pid(hwnd, C.byref(pid))
            ids.add(pid.value)
        return True

    enum(isolation.thread_desktop(isolation.thread_id()), visit, 0)
    return ids


def observe(ready, stop, changes, seen):
    # Observe only window ownership. Never read keystrokes, window text or screenshots.
    user = C.WinDLL('user32', use_last_error=True)
    foreground = isolation.api(user, 'GetForegroundWindow', W.HWND)
    get_pid = isolation.api(user, 'GetWindowThreadProcessId', W.DWORD, W.HWND, W.LPDWORD)
    clip = isolation.api(user, 'GetClipCursor', W.BOOL, C.POINTER(W.RECT))
    rettype = C.WINFUNCTYPE(None, W.HANDLE, W.DWORD, W.HWND, W.LONG, W.LONG, W.DWORD, W.DWORD)
    hook = isolation.api(user, 'SetWinEventHook', W.HANDLE, W.DWORD, W.DWORD, W.HMODULE, rettype, W.DWORD, W.DWORD, W.DWORD)
    unhook = isolation.api(user, 'UnhookWinEvent', W.BOOL, W.HANDLE)
    peek = isolation.api(user, 'PeekMessageW', W.BOOL, C.POINTER(W.MSG), W.HWND, W.UINT, W.UINT, W.UINT)

    def remember(hwnd):
        if hwnd:
            pid = W.DWORD()
            get_pid(hwnd, C.byref(pid))
            seen.add(pid.value)

    @rettype
    def record(handle, event, hwnd, obj, child, thread, tick):
        remember(hwnd)

    if not isolation.information(isolation.thread_desktop(isolation.thread_id()), 6, W.BOOL()).value:
        raise RuntimeError('The read-only observer is on a different desktop from the user')
    cursor = isolation.api(user, 'GetCursorPos', W.BOOL, C.POINTER(W.POINT))
    handles = []
    try:
        for event in (3, 0x8005):  # EVENT_SYSTEM_FOREGROUND and EVENT_OBJECT_FOCUS
            handles.append(isolation.checked(hook(event, event, None, record, 0, 0, 0)))
        box = W.RECT()
        previous = None
        point = W.POINT()
        previous_point = None
        msg = W.MSG()
        ready.set()
        while not stop.is_set():
            while peek(C.byref(msg), None, 0, 0, 1):
                pass
            remember(foreground())
            if clip(C.byref(box)):
                current = (box.left, box.top, box.right, box.bottom)
                if previous is not None and previous != current:
                    changes['clip_changes'] += 1
                previous = current
            if cursor(C.byref(point)):
                pos = (point.x, point.y)
                if previous_point is not None and pos != previous_point:
                    changes['pointer_position_changes'] += 1
                previous_point = pos
            changes['samples'] += 1
            stop.wait(.015)
    finally:
        for handle in handles:
            unhook(handle)


def wait_until(predicate, message, timeout=35):
    end = time.monotonic() + timeout
    while not predicate():
        if time.monotonic() > end:
            raise AssertionError(message)
        time.sleep(.04)


def exercise(exe, folder, data, renderer):
    _, name = isolation.require_private_desktop()
    profile = folder / 'home'/'JediAcademyRemixedMP'
    profile.mkdir(parents=True)
    log = profile / 'qconsole.log'
    poll = profile / 'loop.cfg'
    poll.write_text('vstr next_step\nwait 5\nexecq loop.cfg\n')
    (profile / 'entry.cfg').write_text('set next_step "execq step1.cfg"\nexecq loop.cfg\n')
    for i in range(1, 4):
        (profile/f'step{i}.cfg').write_text('// waiting\n')
    args = [str(exe)]
    values = dict(fs_basepath=data, fs_homepath=profile.parent, fs_game=profile.name, r_fullscreen=0,
                  net_ip='127.0.0.1', net_enabled=0, cl_renderer=renderer, r_mode=3, logfile=2,
                  s_initsound=1, s_UseOpenAL=1, s_volume=1, s_musicvolume=1,
                  in_nograb=0, com_maxfps=60, com_maxfpsUnfocused=60)
    for k, v in values.items():
        args.extend(('+set', k, str(v)))
    output = folder / 'stdout.log'

    def text():
        return log.read_text(encoding='utf-8', errors='replace') if log.exists() else ''

    def send(step, commands):
        pending = profile / 'pending.tmp'
        pending.write_text(f'set next_step "execq step{step+1}.cfg"\n' + '\n'.join(commands) + '\n')
        wait_until(lambda: replace_when_available(pending, profile/f'step{step}.cfg'), 'CFG writer stayed locked', 5)

    with output.open('wb') as stdout:
        child = isolation.game_popen(args + ['+exec', 'entry.cfg'], cwd=exe.parent, stdout=stdout, stderr=subprocess.STDOUT)
        owned = {child.pid}
        try:
            wait_until(lambda: 'SDL audio driver is "dummy"' in text() and bool(window_pids()), 'No silent private SDL window')
            game_pid, = window_pids()
            owned.add(game_pid)
            send(1, ['s_UseOpenAL', 'snd_restart', 'play sound/weapons/blaster/fire.wav', 'echo ISOLATION_AUDIO_RESTART'])
            wait_until(lambda: 'ISOLATION_AUDIO_RESTART' in text() and text().count('SDL audio driver is "dummy"') >= 2,
                       'Silent audio restart did not complete')
            other = 'rdjar-mp-rend2' if renderer == 'rdjar-mp-vanilla' else 'rdjar-mp-vanilla'
            # Simulate a profile requesting hardware gamma. The renderer
            # must stay on software even if the startup switch was lost.
            send(2, ['set r_ignorehwgamma 0', f'set cl_renderer {other}', 'vid_restart',
                     'wait 10', 'screenshot_png lifecycle', 'echo ISOLATION_VIDEO_RESTART'])
            shot = profile / 'screenshots/lifecycle.png'
            wait_until(lambda: 'ISOLATION_VIDEO_RESTART' in text() and shot.is_file()
                       and shot.read_bytes().endswith(b'IEND\xaeB\x60\x82'), 'Renderer restart or rendered frame missing', 50)
            assert window_pids() == {game_pid}
            send(3, ['quit'])
            wait_until(lambda: not window_pids(), 'Private SDL window survived quit')
            assert child.wait(10) == 0
            # Confirm the SDL window owner exited as well as the executable we started.
            proc = isolation.open_process(0x100000, False, game_pid)
            if proc:
                try:
                    assert isolation.wait_for(proc, 10000) == 0
                finally:
                    isolation.close_handle(proc)
            contents = text()
            drivers = re.findall(r'SDL audio driver is "([^"]+)"', contents)
            assert len(drivers) >= 2 and set(drivers) == {'dummy'}, drivers
            gamma = re.findall(r'GAMMA: (\w+) w/', contents)
            assert len(gamma) >= 2 and set(gamma) == {'software'}, gamma
            for r in (renderer, other):
                assert r + '_x86_64.dll' in contents
            shutil.copy2(shot, folder / 'restart.png')
            return dict(pids=sorted(owned), initial=renderer, restarted=other, audio_drivers=drivers,
                        gamma=gamma, private_desktop=name, noninteractive=not isolation.station_desktop()[2])
        finally:
            # On a failed test, release the private engine before removing its profile.
            # This desktop belongs exclusively to this one-client test.
            for pid in window_pids():
                proc = isolation.open_process(0x100001, False, pid)  # TERMINATE | SYNCHRONIZE
                if proc:
                    try:
                        if isolation.wait_for(proc, 0) == 258:
                            isolation.checked(isolation.terminate(proc, 1))
                            if isolation.wait_for(proc, 8000) != 0:
                                raise RuntimeError('Disposable engine did not exit')
                    finally:
                        isolation.close_handle(proc)
            if child.poll() is None:
                child.terminate()
                child.wait(10)
            if log.exists():
                shutil.copy2(log, folder / 'console.log')


def replace_when_available(source, target):
    try:
        source.replace(target)
    except PermissionError:
        return False
    return True


def worker(opts):
    isolation.require_private_desktop()
    harness = runpy.run_path(str(Path(__file__).with_name('test-mp-listen-crowd.py')))
    root = opts.results / 'game'
    base = root / 'base'
    mod = root / 'JediAcademyRemixedMP'
    mod.mkdir(parents=True)
    base.mkdir()
    (root / '.jar-test-runtime').touch()
    with ExitStack() as cleanup:
        cleanup.callback(harness['remove_runtime'], root)
        for i in range(4):
            name = f'assets{i}.pk3'
            harness['link_asset'](opts.game_data / 'base' / name, base / name)
        for path in opts.package.iterdir():
            if path.suffix.lower() in {'.pk3', '.exe', '.dll', '.cfg'}:
                harness['link_asset'](path, mod / path.name)
        exe = 'jar_mp.x86_64.exe'
        harness['link_asset'](opts.package.parent / exe, root / exe)
        cases = {}
        for label, path, renderer in [('engine', mod / exe, 'rdjar-mp-vanilla'),
                                      ('launcher', root / exe, 'rdjar-mp-rend2')]:
            folder = opts.results / label
            folder.mkdir()
            scratch = root / (label + '-test')
            scratch.mkdir()
            try:
                cases[label] = exercise(path, scratch, root, renderer)
            finally:
                for name in ('stdout.log', 'console.log', 'restart.png'):
                    if (scratch / name).is_file():
                        shutil.copy2(scratch / name, folder / name)
        (opts.results / 'private.json').write_text(json.dumps(cases, indent=2) + '\n')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--game-data', required=True, type=Path)
    parser.add_argument('--package', required=True, type=Path)
    parser.add_argument('--results', required=True, type=Path)
    parser.add_argument('--worker', action='store_true', help=argparse.SUPPRESS)
    opts = parser.parse_args()
    opts.results = opts.results.resolve()
    opts.package = opts.package.resolve()
    opts.game_data = opts.game_data.resolve()
    if opts.worker:
        worker(opts)
        return
    if os.name != 'nt':
        parser.error('The Windows input desktop observer is required')
    if not isolation.station_desktop()[2]:
        parser.error('Start the read-only observer outside the isolated worker')
    opts.results.mkdir(parents=True, exist_ok=False)
    seen = set()
    changes = {'samples': 0, 'clip_changes': 0, 'pointer_position_changes': 0}
    ready = threading.Event()
    stop = threading.Event()
    observer_errors = []

    def run_observer():
        try:
            observe(ready, stop, changes, seen)
        except Exception as exc:
            observer_errors.append(exc)
            ready.set()

    watcher = threading.Thread(target=run_observer, daemon=True)
    watcher.start()
    try:
        if not ready.wait(4):
            raise RuntimeError('Desktop observer could not start')
        if observer_errors:
            raise observer_errors[0]
        command = [sys.executable, '-B', str(Path(__file__).resolve()), *sys.argv[1:], '--worker']
        code = isolation.isolated_run(command)
        if code:
            raise SystemExit(code)
    finally:
        stop.set()
        watcher.join()
    if observer_errors:
        raise observer_errors[0]
    if not seen:
        raise RuntimeError('The input desktop had no foreground application to observe')
    cases = json.loads((opts.results / 'private.json').read_text())
    owned = {pid for case in cases.values() for pid in case['pids']}
    assert changes['samples'] and not seen.intersection(owned), 'Test process took foreground or keyboard focus'
    binaries = {}
    for path in (opts.package.parent / 'jar_mp.x86_64.exe', opts.package / 'jar_mp.x86_64.exe',
                 opts.package / 'rdjar-mp-vanilla_x86_64.dll', opts.package / 'rdjar-mp-rend2_x86_64.dll'):
        binaries[str(path.relative_to(opts.package.parent))] = sha256(path.read_bytes()).hexdigest()
    report = dict(cases=cases, observed_test_foreground_or_keyboard_events=0, sha256=binaries, **changes)
    (opts.results / 'result.json').write_text(json.dumps(report, indent=2) + '\n')
    print(opts.results / 'result.json')


if __name__ == '__main__':
    main()
