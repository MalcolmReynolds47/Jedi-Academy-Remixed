"""Exercise real Windows desktop assignment, directed input, restarts and job cleanup without a game."""
import json
import os
import shutil
from pathlib import Path
import subprocess
import sys
import tempfile
import time

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / 'scripts'))
import jar_test_desktop as desktop


def child_argv(phase, folder):
    return [sys.executable, '-B', str(Path(__file__).resolve()), phase, str(folder)]


def edit_on_private_desktop():
    from ctypes import create_unicode_buffer
    from ctypes import wintypes as W

    station, name = desktop.require_private_desktop()
    assert os.environ['JAR_TEST_SILENT'] == '1'
    assert os.environ['SDL_AUDIODRIVER'] == 'dummy' and os.environ['ALSOFT_DRIVERS'] == 'null'
    create = desktop.api(desktop.user, 'CreateWindowExW', W.HWND, W.DWORD, W.LPCWSTR, W.LPCWSTR,
                         W.DWORD, W.INT, W.INT, W.INT, W.INT, W.HWND, W.HMENU, W.HINSTANCE, W.LPVOID)
    send = desktop.api(desktop.user, 'SendMessageW', W.LPARAM, W.HWND, W.UINT, W.WPARAM, W.LPARAM)
    destroy = desktop.api(desktop.user, 'DestroyWindow', W.BOOL, W.HWND)
    text = desktop.api(desktop.user, 'GetWindowTextW', W.INT, W.HWND, W.LPWSTR, W.INT)
    show = desktop.api(desktop.user, 'ShowWindow', W.BOOL, W.HWND, W.INT)
    style = desktop.api(desktop.user, 'GetWindowLongW', W.LONG, W.HWND, W.INT)
    # This control is visible only on the noninteractive test desktop. No global
    # keystroke, cursor move, desktop switch or foreground change is necessary.
    hwnd = desktop.checked(create(0, 'EDIT', '', 0x90000000, 10, 10, 150, 30, None, None, None, None))
    try:
        show(hwnd, 4)  # SW_SHOWNOACTIVATE on the already-verified test desktop
        assert style(hwnd, -16) & 0x10000000  # WS_VISIBLE, even with an invisible desktop ancestor
        send(hwnd, 0x0102, ord('q'), 0)  # WM_CHAR directed to our own control
        buf = create_unicode_buffer(16)
        assert text(hwnd, buf, len(buf)) == 1 and buf.value == 'q'
    finally:
        desktop.checked(destroy(hwnd))
    return {'pid': os.getpid(), 'station': station, 'desktop': name, 'private_window_input': True}


def worker(folder):
    station, name = desktop.require_private_desktop()
    old_game = folder / 'jar_mp.x86_64.exe'
    shutil.copyfile(sys.executable, old_game)
    try:
        desktop.game_popen([old_game, '-V'])
    except RuntimeError as error:
        assert 'lacks the verified' in str(error)
    else:
        raise AssertionError('An unqualified graphical binary was launched')
    for number in range(2):
        output = folder / f'child-{number}.json'
        with output.open('w') as log, desktop.game_popen(child_argv('window', folder), stdout=log) as child:
            assert child.wait(10) == 0
            pid = child.pid
        result = json.loads(output.read_text())
        assert result == {'pid': pid, 'station': station, 'desktop': name, 'private_window_input': True}
    # A test exiting early must leave its unfinished process in the supervisor's kill-on-close job.
    child = desktop.game_popen(child_argv('sleeper', folder))
    deadline = time.monotonic() + 6
    while not (folder / 'ready').exists():
        if child.poll() is not None or time.monotonic() > deadline:
            raise RuntimeError('Cleanup probe did not start')
        time.sleep(.02)
    (folder / 'owned-pid').write_text(str(child.pid))


def verify():
    if os.name != 'nt':
        return
    with tempfile.TemporaryDirectory(prefix='jar-test-desktop-') as tmp:
        folder = Path(tmp)
        false_env = dict(os.environ, JAR_TEST_STATION='wrong', JAR_TEST_DESKTOP='JAR-QA-' + '0' * 32)
        refused = subprocess.run(child_argv('guard', folder), env=false_env,
                                 creationflags=subprocess.CREATE_NO_WINDOW, capture_output=True)
        assert refused.returncode != 0 and b'verified noninteractive' in refused.stderr
        assert desktop.isolated_run(child_argv('worker', folder)) == 0
        pid = int((folder / 'owned-pid').read_text())
        proc = desktop.open_process(0x100000, False, pid)  # SYNCHRONIZE
        if proc:
            try:
                assert desktop.wait_for(proc, 5000) == 0, 'A test descendant survived its job'
            finally:
                desktop.close_handle(proc)
        print('Private Windows desktop verified across two directed-input window lifecycles and child cleanup.')


if __name__ == '__main__':
    if len(sys.argv) == 1:
        verify()
    elif sys.argv[1] == 'guard':
        desktop.require_private_desktop()
    elif sys.argv[1] == 'worker':
        worker(Path(sys.argv[2]))
    elif sys.argv[1] == 'window':
        print(json.dumps(edit_on_private_desktop()))
    elif sys.argv[1] == 'sleeper':
        desktop.require_private_desktop()
        Path(sys.argv[2], 'ready').touch()
        time.sleep(120)
