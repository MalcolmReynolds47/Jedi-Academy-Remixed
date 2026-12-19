"""Run Windows game tests on an invisible window station with process-local silent audio."""
import os
from pathlib import Path
import re
import subprocess
import sys
import uuid

if os.name == 'nt':
    import ctypes as C
    from ctypes import wintypes as W
    from contextlib import ExitStack

    user = C.WinDLL('user32', use_last_error=True)
    kernel = C.WinDLL('kernel32', use_last_error=True)

    def api(lib, name, result, *args):
        func = getattr(lib, name)
        func.argtypes = args
        func.restype = result
        return func

    create_station = api(user, 'CreateWindowStationW', W.HANDLE, W.LPCWSTR, W.DWORD, W.DWORD, W.LPVOID)
    set_station = api(user, 'SetProcessWindowStation', W.BOOL, W.HANDLE)
    current_station = api(user, 'GetProcessWindowStation', W.HANDLE)
    create_desktop = api(user, 'CreateDesktopW', W.HANDLE, W.LPCWSTR, W.LPCWSTR, W.LPVOID, W.DWORD, W.DWORD, W.LPVOID)
    set_desktop = api(user, 'SetThreadDesktop', W.BOOL, W.HANDLE)
    thread_desktop = api(user, 'GetThreadDesktop', W.HANDLE, W.DWORD)
    thread_id = api(kernel, 'GetCurrentThreadId', W.DWORD)
    object_info = api(user, 'GetUserObjectInformationW', W.BOOL, W.HANDLE, C.c_int, W.LPVOID, W.DWORD, W.LPDWORD)
    close_handle = api(kernel, 'CloseHandle', W.BOOL, W.HANDLE)
    create_job = api(kernel, 'CreateJobObjectW', W.HANDLE, W.LPVOID, W.LPCWSTR)
    set_job = api(kernel, 'SetInformationJobObject', W.BOOL, W.HANDLE, C.c_int, W.LPVOID, W.DWORD)
    assign_job = api(kernel, 'AssignProcessToJobObject', W.BOOL, W.HANDLE, W.HANDLE)
    open_process = api(kernel, 'OpenProcess', W.HANDLE, W.DWORD, W.BOOL, W.DWORD)

    class UserFlags(C.Structure):
        _fields_ = [('inherit', W.BOOL), ('reserved', W.BOOL), ('flags', W.DWORD)]

    class BasicLimits(C.Structure):
        _fields_ = [('process_time', C.c_int64), ('job_time', C.c_int64), ('flags', W.DWORD),
                    ('min_working_set', C.c_size_t), ('max_working_set', C.c_size_t),
                    ('active_limit', W.DWORD), ('affinity', C.c_size_t), ('priority', W.DWORD),
                    ('scheduling', W.DWORD)]

    class JobLimits(C.Structure):
        _fields_ = [('basic', BasicLimits), ('io_counters', C.c_uint64 * 6),
                    ('memory_limits_and_peaks', C.c_size_t * 4)]

    def checked(value):
        if not value:
            raise C.WinError(C.get_last_error())
        return value

    def information(handle, kind, buf):
        needed = W.DWORD()
        checked(object_info(checked(handle), kind, C.byref(buf), C.sizeof(buf), C.byref(needed)))
        return buf

    def station_desktop():
        station = checked(current_station())
        desktop = checked(thread_desktop(thread_id()))
        return (information(station, 2, C.create_unicode_buffer(256)).value,
                information(desktop, 2, C.create_unicode_buffer(256)).value,
                bool(information(station, 1, UserFlags()).flags & 1))

    def require_private_desktop():
        station, desktop, visible = station_desktop()
        expected = os.environ.get('JAR_TEST_DESKTOP', '')
        if (visible or station != os.environ.get('JAR_TEST_STATION') or desktop != expected
                or not re.fullmatch(r'JAR-QA-[0-9a-f]{32}', desktop)):
            raise RuntimeError('Game test requires its own verified noninteractive Windows desktop.')
        return station, desktop


    class StartupInfo(C.Structure):
        _fields_ = [('cb', W.DWORD), ('reserved', W.LPWSTR), ('desktop', W.LPWSTR), ('title', W.LPWSTR),
                    ('x', W.DWORD), ('y', W.DWORD), ('width', W.DWORD), ('height', W.DWORD),
                    ('cols', W.DWORD), ('rows', W.DWORD), ('fill', W.DWORD), ('flags', W.DWORD),
                    ('show', W.WORD), ('padding', W.WORD), ('reserved2', W.LPVOID),
                    ('stdin', W.HANDLE), ('stdout', W.HANDLE), ('stderr', W.HANDLE)]

    class StartupInfoEx(C.Structure):
        _fields_ = [('info', StartupInfo), ('attributes', W.LPVOID)]

    class ProcessInfo(C.Structure):
        _fields_ = [('process', W.HANDLE), ('thread', W.HANDLE), ('pid', W.DWORD), ('tid', W.DWORD)]

    init_attrs = api(kernel, 'InitializeProcThreadAttributeList', W.BOOL, W.LPVOID, W.DWORD, W.DWORD, C.POINTER(C.c_size_t))
    update_attrs = api(kernel, 'UpdateProcThreadAttribute', W.BOOL, W.LPVOID, W.DWORD, C.c_size_t, W.LPVOID, C.c_size_t, W.LPVOID, W.LPVOID)
    delete_attrs = api(kernel, 'DeleteProcThreadAttributeList', None, W.LPVOID)
    create_process = api(kernel, 'CreateProcessW', W.BOOL, W.LPCWSTR, W.LPWSTR, W.LPVOID, W.LPVOID,
                         W.BOOL, W.DWORD, W.LPVOID, W.LPCWSTR, C.POINTER(StartupInfoEx), C.POINTER(ProcessInfo))
    wait_for = api(kernel, 'WaitForSingleObject', W.DWORD, W.HANDLE, W.DWORD)
    exit_code = api(kernel, 'GetExitCodeProcess', W.BOOL, W.HANDLE, W.LPDWORD)
    terminate = api(kernel, 'TerminateProcess', W.BOOL, W.HANDLE, W.UINT)

    class GameProcess:
        """Native process handle and PID, including when the program exits very early."""
        def __init__(self, process, args):
            self.handle = process.process
            self.pid = process.pid
            self.args = args
            self.returncode = None

        def wait(self, timeout=None):
            if self.returncode is None:
                millis = 0xffffffff if timeout is None else min(0xfffffffe, max(0, int(timeout * 1000)))
                result = wait_for(self.handle, millis)
                if result == 258:
                    raise subprocess.TimeoutExpired(self.args, timeout)
                if result != 0:
                    raise C.WinError(C.get_last_error())
                code = W.DWORD()
                checked(exit_code(self.handle, C.byref(code)))
                self.returncode = code.value
                close_handle(self.handle)
                self.handle = None
            return self.returncode

        def poll(self):
            try:
                return self.wait(0)
            except subprocess.TimeoutExpired:
                return None

        def terminate(self):
            if self.poll() is None and not terminate(self.handle, 1) and self.poll() is None:
                raise C.WinError(C.get_last_error())

        kill = terminate

        def __enter__(self):
            return self

        def __exit__(self, *unused):
            self.wait()

        def __del__(self):
            if self.handle:
                close_handle(self.handle)


    def graphical_capability(path):
        version = C.WinDLL('version', use_last_error=True)
        size_of = api(version, 'GetFileVersionInfoSizeW', W.DWORD, W.LPCWSTR, W.LPDWORD)
        read = api(version, 'GetFileVersionInfoW', W.BOOL, W.LPCWSTR, W.DWORD, W.DWORD, W.LPVOID)
        query = api(version, 'VerQueryValueW', W.BOOL, W.LPCVOID, W.LPCWSTR, C.POINTER(W.LPVOID), W.PUINT)
        size = size_of(str(path), None)
        if not size:
            return None
        buf = C.create_string_buffer(size)
        value = W.LPVOID()
        length = W.UINT()
        key = r'\StringFileInfo\040904b0\JARTestIsolation'
        if read(str(path), 0, size, buf) and query(buf, key, C.byref(value), C.byref(length)) and length.value:
            return C.wstring_at(value, length.value - 1)
        return None

    def verify_graphical_target(command):
        # Earlier graphical runtimes can bypass SDL's audio driver. A forwarding
        # launcher must also pass the test desktop to the private runtime.
        path = Path(command[0])
        name = path.name.casefold()
        if name in {'jar_sp.x86_64.exe', 'jasp.exe', 'jamp.exe', 'openjk.x86_64.exe', 'openjk_sp.x86_64.exe'}:
            raise RuntimeError(f'{name} has no verified process-local silent test mode')
        if name != 'jar_mp.x86_64.exe':
            return
        if not path.is_absolute():
            raise ValueError('Use the absolute path to the multiplayer test executable')
        capability = graphical_capability(path)
        if capability == 'mp-engine-v1':
            return
        if capability == 'mp-launcher-v1':
            if graphical_capability(path.parent / 'JediAcademyRemixedMP' / path.name) == 'mp-engine-v1':
                return
        raise RuntimeError(f'Game or launcher lacks the verified private-desktop and silent-audio capability: {path.name}')


def game_popen(command, *, stdin=None, stdout=None, stderr=None, creationflags=0, env=None, cwd=None):
    """Create the real engine on the tester's desktop, preserving file-based I/O."""
    if os.name != 'nt':
        raise RuntimeError('Automated game launches require a verified private Windows desktop.')
    import msvcrt
    station, desktop = require_private_desktop()
    verify_graphical_target(command)
    if Path(command[0]).name.casefold() == 'jar_mp.x86_64.exe':
        # Keep desktop gamma untouched even when SDL reports hardware ramp
        # support on the private station. Set this before the first renderer
        # and leave the user's own game configuration outside the test.
        command = [command[0], '+set', 'r_ignorehwgamma', '1', *command[1:]]
    child_env = dict(os.environ if env is None else env)
    child_env.update(JAR_TEST_STATION=station, JAR_TEST_DESKTOP=desktop, JAR_TEST_SILENT='1',
                     SDL_AUDIODRIVER='dummy', ALSOFT_DRIVERS='null')
    block = C.create_unicode_buffer('\0'.join(f'{k}={v}' for k, v in sorted(child_env.items(), key=lambda kv: kv[0].upper())) + '\0')
    line = C.create_unicode_buffer(subprocess.list2cmdline([os.fspath(x) for x in command]))
    with ExitStack() as handles:
        def stream_handle(stream, default, mode):
            if stream is None:
                stream = default
            if stream is None or stream == subprocess.DEVNULL:
                stream = handles.enter_context(open(os.devnull, mode))
            fd = os.dup(stream.fileno())
            handles.callback(os.close, fd)
            handle = msvcrt.get_osfhandle(fd)
            os.set_handle_inheritable(handle, True)
            return handle

        si = StartupInfoEx()
        si.info.cb = C.sizeof(si)
        si.info.desktop = station + '\\' + desktop
        si.info.flags = 0x180  # STARTF_USESTDHANDLES | STARTF_FORCEOFFFEEDBACK
        si.info.stdin = stream_handle(stdin, sys.stdin, 'rb')
        si.info.stdout = stream_handle(stdout, sys.stdout, 'wb')
        si.info.stderr = si.info.stdout if stderr == subprocess.STDOUT else stream_handle(stderr, sys.stderr, 'wb')
        inherited = list(dict.fromkeys((si.info.stdin, si.info.stdout, si.info.stderr)))
        array = (W.HANDLE * len(inherited))(*inherited)
        size = C.c_size_t()
        init_attrs(None, 1, 0, C.byref(size))
        storage = C.create_string_buffer(size.value)
        checked(init_attrs(storage, 1, 0, C.byref(size)))
        handles.callback(delete_attrs, storage)
        checked(update_attrs(storage, 0, 0x20002, C.byref(array), C.sizeof(array), None, None))
        si.attributes = C.cast(storage, W.LPVOID)
        pi = ProcessInfo()
        flags = creationflags | subprocess.CREATE_NO_WINDOW | 0x00080000 | 0x00000400
        checked(create_process(None, line, None, None, True, flags, block, os.fspath(cwd) if cwd else None,
                               C.byref(si), C.byref(pi)))
        close_handle(pi.thread)
        return GameProcess(pi, command)


def bootstrap(command):
    # The supervising process assigns our job before sending this byte. Never
    # start a game if the calling test was interrupted during startup.
    if sys.stdin.buffer.read(1) != b'1':
        return 2
    name = 'JAR-QA-' + uuid.uuid4().hex
    station = checked(create_station(None, 0, 0x02000000, None))  # standard user: Windows names the station for this logon
    if information(station, 1, UserFlags()).flags & 1:
        raise RuntimeError('Windows supplied an interactive window station for a test.')
    checked(set_station(station))
    desktop = checked(create_desktop(name, None, None, 0, 0x000F01FF, None))
    checked(set_desktop(desktop))
    os.environ['JAR_TEST_STATION'] = information(station, 2, C.create_unicode_buffer(256)).value
    os.environ['JAR_TEST_DESKTOP'] = name
    require_private_desktop()
    # Windows releases our attached station and desktop on process exit.
    with game_popen(command, stdin=subprocess.DEVNULL) as test:
        return test.wait()


def isolated_run(command):
    if os.name != 'nt':
        raise RuntimeError('This test runner requires a private Windows desktop.')
    if 'JAR_TEST_DESKTOP' in os.environ or 'JAR_TEST_STATION' in os.environ:
        require_private_desktop()
        with game_popen(command) as test:
            return test.wait()
    with ExitStack() as handles:
        job = checked(create_job(None, None))
        handles.callback(close_handle, job)
        limits = JobLimits()
        limits.basic.flags = 0x2000  # JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE
        checked(set_job(job, 9, C.byref(limits), C.sizeof(limits)))
        args = [sys.executable, str(Path(__file__).resolve()), '--bootstrap', *command]
        test = subprocess.Popen(args, stdin=subprocess.PIPE, creationflags=subprocess.CREATE_NO_WINDOW)
        try:
            # The bootstrap is waiting on stdin and cannot have spawned anything yet.
            proc = checked(open_process(0x0101, False, test.pid))  # SET_QUOTA | TERMINATE
            try:
                checked(assign_job(job, proc))
            finally:
                close_handle(proc)
            test.stdin.write(b'1')
            test.stdin.close()
            return test.wait()
        finally:
            if test.poll() is None:
                test.kill()
            test.stdin.close()
            test.wait()


def ensure_test_desktop():
    """Place the entire test (including its window-message sender) on a private desktop."""
    if os.name != 'nt':
        raise RuntimeError('Automated game launches require a verified private Windows desktop.')
    if 'JAR_TEST_DESKTOP' in os.environ or 'JAR_TEST_STATION' in os.environ:
        require_private_desktop()
        return
    raise SystemExit(isolated_run([sys.executable, *sys.orig_argv[1:]]))


if __name__ == '__main__':
    if len(sys.argv) < 3 or sys.argv[1] not in ('--bootstrap', '--run'):
        raise SystemExit('Usage: jar_test_desktop.py --run executable [arguments ...]')
    if sys.argv[1] == '--bootstrap':
        raise SystemExit(bootstrap(sys.argv[2:]))
    raise SystemExit(isolated_run(sys.argv[2:]))
