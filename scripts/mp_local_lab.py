"""Private graphical clients, isolated player profiles and local server monitoring."""
import argparse
from contextlib import ExitStack, contextmanager
from pathlib import Path
import re
import runpy
import shutil
import socket
import time

import jar_test_desktop

HERE = Path(jar_test_desktop.__file__).resolve().parent
OOB = b'\xff' * 4


def clock():
    return time.perf_counter_ns() / 1_000_000_000


def arguments():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--game-data', type=Path, required=True)
    parser.add_argument('--package', type=Path, required=True, help='Packaged JediAcademyRemixedMP directory')
    parser.add_argument('--build', type=Path, help='Override binaries with this development build')
    parser.add_argument('--results', type=Path, required=True)
    return parser.parse_args()


def open_ports(count=8):
    for _ in range(64):
        with ExitStack() as handles:
            try:
                first = handles.enter_context(socket.socket(socket.AF_INET, socket.SOCK_DGRAM))
                first.bind(('127.0.0.1', 0))
                port = first.getsockname()[1]
                if port + count > 65536:
                    continue
                for index in range(1, count):
                    sock = handles.enter_context(socket.socket(socket.AF_INET, socket.SOCK_DGRAM))
                    sock.bind(('127.0.0.1', port + index))
                return port
            except OSError:
                continue
    raise RuntimeError('No unused UDP port range')


def server_status(port):
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as peer:
        peer.settimeout(.22)
        peer.connect(('127.0.0.1', port))
        peer.send(OOB + b'getstatus hostcheck\n')
        try:
            packet = peer.recv(65535)
        except (socket.timeout, ConnectionResetError):
            return {}, []
        prefix = OOB + b'statusResponse\n'
        if not packet.startswith(prefix):
            return {}, []
        rows = packet[len(prefix):].decode(errors='replace').rstrip('\0').splitlines()
        fields = rows[0].strip('\\').split('\\')
        names = [re.sub(r'\^[0-9]', '', m[1]) for row in rows[1:] if (m := re.search(r'"(.*)"', row))]
        return dict(zip(fields[0::2], fields[1::2])), sorted(names)


def check_status(port, names, slot=1, level='mp/ffa3', session=None, timeout=12):
    deadline = clock() + timeout
    while True:
        fields, actual = server_status(port)
        if actual == sorted(names) and fields.get('mapname') == level:
            assert fields.get('jar_worldId') == str(slot), fields
            assert fields.get('jar_sandbox') == '1', fields
            assert fields.get('sv_maxclients') == '4', fields
            assert re.fullmatch('[0-9a-f]{32}', fields['jar_worldSession'])
            if session:
                assert fields['jar_worldSession'] == session
            return fields
        if clock() > deadline:
            raise AssertionError((names, actual, fields))
        time.sleep(.25)


class Laboratory:
    def __init__(self, args, stack):
        jar_test_desktop.require_private_desktop()
        self.suite = runpy.run_path(str(HERE / 'test-mp-listen-crowd.py'))
        self.results = args.results.resolve()
        self.results.mkdir(parents=True)
        self.game = self.results / 'game'
        self.game.mkdir()
        (self.game / '.jar-test-runtime').touch()
        self.stack = stack
        stack.callback(self.suite['remove_runtime'], self.game)
        stack.callback(self.copy_logs)
        self.mod = self.game / 'JediAcademyRemixedMP'
        self.mod.mkdir()
        (self.game / 'base').mkdir()
        for i in range(4):
            name = f'assets{i}.pk3'
            self.suite['link_asset'](args.game_data / 'base' / name, self.game / 'base' / name)
        replacements = ('jar_mp.x86_64.exe', 'jar_server.x86_64.exe', 'jampgamex86_64.dll',
                        'cgamex86_64.dll', 'uix86_64.dll')
        # Exercise the renderers from the same build as cgame when present.
        if args.build:
            replacements += tuple(p.name for p in args.build.glob('rdjar-mp-*_x86_64.dll'))
        for path in args.package.iterdir():
            if args.build and path.name in replacements:
                continue
            if path.suffix.lower() in ('.exe', '.dll', '.cfg', '.pk3'):
                self.suite['link_asset'](path, self.mod / path.name)
        if args.build:
            for name in replacements:
                self.suite['link_asset'](args.build / name, self.mod / name)
        self.port = open_ports()
        self.host = self.game / 'controller'
        self.profiles = self.host / 'hosts' / str(self.port)
        print('Manager base port', self.port, flush=True)

    def copy_logs(self):
        for log in self.game.glob('**/qconsole.log'):
            key = '-'.join(log.relative_to(self.game).parts[:-2])
            shutil.copyfile(log, self.results / (key + '-engine.log'))

    def client(self, name, command, port=None, *, settings=()):
        # A waiting watch.cfg would delay command-buffer work until a test
        # step intervened. Start polling only at the first active snapshot.
        entry = '\n'.join((*settings,
                           'set test_step "execq step1.cfg"',
                           'set activeAction "echo LISTEN_TEST_ENTRY; execq watch.cfg"',
                           command))
        startup = dict(in_nograb=1, sv_maxclients=4)
        if port is None:
            for _ in range(32):
                port = self.suite['free_port']()
                if not self.port <= port < self.port + 8:
                    break
            else:
                raise RuntimeError('Could not allocate a separate client port')
        player = self.suite['Player'](name, self.mod, self.host if name == 'Control' else self.game / name,
                                      self.results, port, entry,
                                      startup=startup, poll_commands=False)
        self.stack.callback(self.close, player)
        if command.startswith('jar_manager_'):
            deadline = clock() + 60
            while clock() < deadline:
                status = re.findall(r'JA:R host: ([^\r\n]+)', player.text())
                if status and status[-1].startswith('Server ready.'):
                    break
                if status and not status[-1].startswith('Starting the independent server'):
                    raise AssertionError('Manager startup failed: ' + status[-1])
                if player.process.poll() is not None:
                    raise AssertionError('Controller exited before startup completed')
                time.sleep(.1)
        player.ready()
        print('Active client', name, flush=True)
        return player

    @staticmethod
    def close(player):
        if player.process.poll() is not None:
            return
        if 'LISTEN_TEST_ENTRY' not in player.text():
            from mp_listen_context_players import ContextWindow
            from mp_listen_pause import close_private_window
            close_private_window(player, ContextWindow(player))
        player.close()

    def start(self, *, settings=()):
        return self.client('Control', f'jar_manager_start mp/ffa3 {self.port}', self.port, settings=(
            'set sv_hostname "Managed test"', 'set jar_sharedEditing 1', 'set jar_playerTools 0',
            'set jar_mapActorEditing 1', 'set jar_worldEditing 1', *settings))

    def stop(self, player):
        player.do('jar_manager_stop')
        player.wait('JA:R host: Server stopped.', 25)
        assert server_status(self.port) == ({}, [])


@contextmanager
def laboratory(args):
    jar_test_desktop.ensure_test_desktop()
    with ExitStack() as stack:
        yield Laboratory(args, stack)
