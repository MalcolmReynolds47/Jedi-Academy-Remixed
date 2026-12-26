"""One loopback dedicated server for isolated scenario and campaign tests."""
from contextlib import contextmanager, ExitStack
from pathlib import Path
import re
import secrets
import shutil
import socket
import subprocess
import tempfile
import time

from jar_test_desktop import game_popen, require_private_desktop
from mp_network_smoke import open_wire_client, OOB, send, snapshot

ROOT = Path(__file__).resolve().parents[1]
PROTOCOL = int(re.search(r'^#define\s+PROTOCOL_VERSION\s+(\d+)\b',
               (ROOT/'codemp/qcommon/qcommon.h').read_text(), re.M)[1])


class Scenario:
    def __init__(self, build, results, stack):
        self.build, self.results, self.stack = build, results, stack
        self.sock = stack.enter_context(socket.socket(socket.AF_INET, socket.SOCK_DGRAM))
        self.sock.bind(('127.0.0.1', 0))
        self.sock.settimeout(.18)
        with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as port:
            port.bind(('127.0.0.1', 0))
            self.port = port.getsockname()[1]
        self.password = secrets.token_hex(16)
        self.last_command = 0

    def send(self, text):
        self.sock.sendto(OOB + text.encode() + b'\n', ('127.0.0.1', self.port))

    def wait_map(self, name):
        until = time.monotonic()+45
        # The dedicated server drains queued requests together after a
        # slow map load. Leave room for the party's initial connections.
        while self.proc.poll() is None and time.monotonic() < until - 15:
            try:
                if b'InitGame:' in (self.mod / 'qconsole.log').read_bytes():
                    break
            except (FileNotFoundError, PermissionError):
                pass
            time.sleep(.1)
        while self.proc.poll() is None and time.monotonic() < until:
            self.send('getstatus scenario')
            try:
                packet = self.sock.recv(65535)
                if b'statusResponse' in packet and ('\\mapname\\'+name+'\\').encode() in packet:
                    self.map_name = name
                    return
            except (socket.timeout, ConnectionResetError):
                pass
            time.sleep(.1)
        raise AssertionError(f'Server failed loading {name}, exit {self.proc.poll()}')

    def command(self, text):
        time.sleep(max(0, self.last_command+.62-time.monotonic()))
        self.send(f'rcon {self.password} {text}')
        self.last_command = time.monotonic()
        packets = []
        # A busy worker can receive the first packet late. Pace subsequent
        # commands from its reply. Only a read-only sample may be repeated.
        retry_sample = text == 'jar_squad'
        deadline = self.last_command+15
        while self.proc.poll() is None and time.monotonic() < deadline:
            try:
                msg = self.sock.recv(65535)
                if msg.startswith(OOB+b'print'):
                    packets.append(msg[9:])
                    self.last_command = time.monotonic()
            except socket.timeout:
                if packets:
                    break
                if retry_sample and time.monotonic() >= self.last_command+1.1:
                    self.send(f'rcon {self.password} {text}')
                    retry_sample = False
        result = b''.join(packets).decode(errors='replace')
        with (self.results/'commands.log').open('a', encoding='utf8') as f:
            f.write(f'{text}\n{result}\n')
        assert packets, (text, self.proc.poll())
        return result

    def join(self, name, appearance=None):
        client = (name, *open_wire_client(self.stack, self.port, self.build/'jar_mp_transport_tests.exe',
                                          self.results, PROTOCOL, name, map_name=self.map_name,
                                          appearance=appearance))
        send(client, 'enter')
        data = snapshot(client)
        assert int(data[2]) == client[3]['slot'] and int(data[4]) > 0
        client[3].update(snapshot_time=int(data[1]), snapshot_entities=int(data[3]), health=int(data[4]))
        return client


@contextmanager
def scenario(game_data, build, results, name, prepare=None, *, cheats=True, **extra):
    require_private_desktop()
    build = Path(build).resolve()
    results = Path(results).resolve()
    results.mkdir(parents=True, exist_ok=True)
    with ExitStack() as stack:
        server = Scenario(build, results, stack)
        home = Path(stack.enter_context(tempfile.TemporaryDirectory(dir=results, prefix='run-')))
        (home/'.jar-test-runtime').touch()
        server.mod = mod = home/'JediAcademyRemixedMP'
        mod.mkdir()
        shutil.copy2(build/'jampgamex86_64.dll', mod)
        if prepare:
            prepare(mod)
        settings = dict(fs_homepath=home, fs_basepath=Path(game_data).resolve(), fs_game=mod.name,
                        dedicated=1, net_ip='127.0.0.1', net_port=server.port, net_enabled=1,
                        sv_master1='', sv_master2='', rconPassword=server.password, logfile=2,
                        sv_pure=0, sv_maxclients=4, sv_fps=40, fraglimit=0, timelimit=0, bot_enable=0,
                        g_gametype=0, g_teamAutoJoin=1, g_forceClientUpdateRate=0, sv_floodProtect=0)
        settings.update(extra)
        # Com_ParseCommandLine counts the initial line and the final +map.
        # A truncated launch otherwise looks like a 45-second network timeout.
        if len(settings) > 30:
            raise ValueError('Move non-startup settings into server.command() before joining')
        command = [str(build/'jar_server.x86_64.exe')]
        for key, val in settings.items():
            command.extend(['+set', key, str(val)])
        command.extend(['+devmap' if cheats else '+map', name])
        with (home/'server.log').open('wb') as stream:
            server.proc = game_popen(command, cwd=home, stdout=stream, stderr=subprocess.STDOUT)
            try:
                server.wait_map(name)
                yield server
            finally:
                if server.proc.poll() is None:
                    time.sleep(max(0, server.last_command+.65-time.monotonic()))
                    server.send(f'rcon {server.password} quit')
                    try:
                        server.proc.wait(timeout=8)
                    except subprocess.TimeoutExpired:
                        server.proc.terminate()
                        server.proc.wait(timeout=5)
                stream.flush()
                for log in [home/'server.log', mod/'qconsole.log']:
                    if log.is_file():
                        (results/log.name).write_bytes(log.read_bytes().replace(server.password.encode(), b'<removed>'))
