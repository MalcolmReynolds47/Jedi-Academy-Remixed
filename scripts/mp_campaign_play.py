"""Private dedicated campaign fixture with player input and snapshot capture."""
import re
import select
import shutil
import subprocess
import time

from mp_network_smoke import OOB, section_map_data, send
from mp_scenario_server import scenario


def arena(mod, name, actors, *, wall=False, extra_entities=(), wall_height=220, wall_half_width=160,
          hurt_brush=None, hurt_flags=12):
    # Include the OPAQUE flag used by the campaign's solid world brushes.
    # Give the initial gamestate a static entity baseline before the
    # delayed NPC spawners run. Keep it outside the combat area.
    entities = ['{ "classname" "info_player_start" "origin" "0 0 24" }',
                '{ "classname" "misc_model_breakable" "model" "models/map_objects/imp_mine/crate.md3" '
                '"spawnflags" "9" "health" "50" "origin" "4000 500 32" }']
    entities.extend(extra_entities)
    for kind, keys, x, y in actors:
        entities.append(f'{{ "classname" "NPC_{kind}" "origin" "{x} {y} 36" "angle" "180" {keys} }}')
    path = mod / 'maps' / f'{name}.bsp'
    path.parent.mkdir(parents=True)
    path.write_bytes(section_map_data(extra_entities=entities, opaque_floor=True, wall=wall,
                                      wall_height=wall_height, wall_half_width=wall_half_width,
                                      hurt_brush=hurt_brush, hurt_flags=hurt_flags))


def mission(args, name, *, dark=False, fixture=None, remix=None, **settings):
    if dark and remix is not None:
        raise ValueError('Choose either the dark route fixture or a seeded mission entry')

    def prepare(mod):
        for source in args.package.glob('*.pk3'):
            target = mod / source.name
            try:
                target.hardlink_to(source.resolve())
            except OSError:
                shutil.copyfile(source, target)
        (mod / 'campaign').mkdir()
        writer = args.build / 'jar_mp_campaign_save_tests.exe'
        command = (['--remix', name, 'test', remix] if remix is not None else
                   ['--mission-dark' if dark else '--mission', name])
        entry = subprocess.check_output([str(writer.resolve()), *command], text=True)
        expected = {'campaign/slot-0-a-commit.dat', 'campaign/slot-0-a.dat', 'campaign/slot-0.txt'}
        for line in entry.splitlines():
            path, data = line.split()
            expected.remove(path)
            (mod / path).write_bytes(bytes.fromhex(data))
        assert not expected
        if fixture:
            fixture(mod)

    return scenario(args.game_data, args.build, args.results / name, name, prepare=prepare,
                    sv_maxclients=args.players, jar_sandbox=0, jar_campaign=1, jar_campaignHost=0,
                    jar_campaignParty='test', jar_campaignLoad=1, jar_campaignSlot=0, developer=1, **settings)


class Party:
    def __init__(self, server, size, allow_down=False, *, appearances=None):
        self.allow_down = allow_down
        self.server = server
        self.clients, self.frames, self.latest = [], [0] * size, {}
        self.entering = set()
        self.offset = 0
        self.command = 'move 0 0 0'
        self.controller = 0
        self.last = 0
        # A busy load can flush several queued host queries at once.
        time.sleep(1.4)
        for index in range(size):
            who = f'Crew{index}'
            client = server.join(who, appearances[index]) if appearances and index in appearances else server.join(who)
            self.clients.append(client)
            self.clients[-1][2].request('watchlife')
            self.clients[-1][2].request('arsenal')
            self.pump(.32)
        self.pump(.7)
        self.lead = self.clients[0]

    def log(self):
        path = self.server.mod / 'qconsole.log'
        return path.read_text(encoding='utf-8', errors='replace')[self.offset:]

    def action(self, n):
        return self.command if n == self.controller else 'move 0 0 0'

    def pump(self, seconds, pattern=None):
        end = time.monotonic() + seconds
        poll = 0
        while time.monotonic() < end:
            now = time.monotonic()
            assert self.server.proc.poll() is None, self.server.proc.poll()
            if pattern and now >= poll:
                if re.search(pattern, self.log(), re.I):
                    return
                poll = now + .08
            if now - self.last >= .026:
                for n, client in enumerate(self.clients):
                    action = self.action(n)
                    send(client, 'enter' if n in self.entering else action)
                self.last = now
            sockets = [c[1] for c in self.clients]
            for sock in select.select(sockets, [], [], .009)[0]:
                n = sockets.index(sock)
                packet = sock.recv(65535)
                if packet.startswith(OOB):
                    continue
                client = self.clients[n]
                fields = client[2].request('read ' + packet.hex()).split()
                if not fields:
                    continue
                if fields[0] == 'snapshot':
                    self.frames[n] += 1
                    self.entering.discard(n)
                    self.latest[n] = fields
                    assert self.allow_down or int(fields[4]) > 0, ('player down', n)
                elif fields[0] == 'gamestate':
                    self.entering.add(n)
                    send(client, 'enter')
                elif fields[0] == 'disconnect':
                    raise AssertionError((n, fields))
        if pattern:
            assert re.search(pattern, self.log(), re.I), (pattern, self.log()[-280:])

    def hold(self, action, seconds):
        self.command = action
        self.pump(seconds)
        self.command = 'move 0 0 0'

    def vote_skip(self):
        for player in self.clients[:(len(self.clients)+1)//2]:
            send(player, 'campaign jar_campaign_skip')

    def skip_to(self, cue):
        end = time.monotonic() + 195
        while cue not in self.log():
            assert time.monotonic() < end, cue
            self.pump(1)
            if cue not in self.log():
                self.vote_skip()
                self.pump(.6)
        self.pump(1)

    def actors(self, npc_class, viewer=None):
        client = self.lead if viewer is None else self.clients[viewer]
        rows = client[2].request('arsenal').split()[3].split(';')
        result = []
        for row in rows:
            fields = row.split(',')
            if fields[0] != 'npc' or int(fields[9]) != npc_class:
                continue
            if int(fields[14]) & ((1 << 1) | (1 << 8)):  # EF_DEAD or EF_NODRAW
                continue
            result.append([float(v) for v in fields[5:8]])
        return result

    def position(self):
        return [float(x) for x in self.latest[0][19].split(',')[:3]]
