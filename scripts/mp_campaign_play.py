"""Private dedicated campaign fixture with player input and snapshot capture."""
import math
import re
import select
import shutil
import subprocess
import time

from mp_campaign_rules import include_weapon_items
from mp_network_smoke import OOB, section_map_data, send
from mp_scenario_server import scenario


CAMPAIGN_VERSION = 'JA:R-coop-3'


CONTACT = re.compile(
    r'Jedi contact (\d+):(\d+):(\d+) vs (\d+):(\d+):(\d+) at (\d+) t ([\d.]+) '
    r'moves (\d+)>(\d+) (\d+)>(\d+) blocked (\d+) (\d+) recovery (-?\d+)')


def blade_vectors(log, campaign=True):
    """Pair the two authoritative responses with full precision pose diagnostics."""
    if not __debug__:
        raise RuntimeError("Blade diagnostics require Python assertions")
    contacts = CONTACT.findall(log)
    traces = [line.split('Jedi blade ', 1)[1] for line in log.splitlines() if 'Jedi blade ' in line]
    assert len(contacts) == len(traces) and bool(traces) == campaign, (len(contacts), len(traces))
    recovered = 0
    for clash, trace in zip(contacts, traces):
        parts = iter(trace.split())

        def field(label, size=1):
            assert next(parts) == label, trace
            values = tuple(float(next(parts)) for _ in range(size))
            assert all(map(math.isfinite, values)), trace
            return values[0] if size == 1 else values

        assert next(parts) == 'v1', trace
        at, prev, t = field('at'), field('prev'), field('t')
        assert 0 <= prev <= at == int(clash[6]) and 0 <= t <= 1 and abs(float(clash[7])-t) <= .000501, trace
        field('point', 3)
        field('normal', 3)
        prior = field('recovered')
        assert prior in (0, 1), trace
        recovered += int(prior)
        for i, role in enumerate(('a', 'd')):
            assert next(parts) == role and next(parts) == ':'.join(clash[i*3:i*3+3]), trace
            field('type')
            assert next(parts) == 'move' and next(parts) == '>'.join(clash[8+2*i:10+2*i]), trace
            assert field('blocked') == int(clash[12+i]), trace
            recovery = field('recovery')
            assert not i or recovery == int(clash[14]), trace
            field('yaw')
            field('origin', 3)
            field('height')
            field('motion', 3)
            assert abs(math.hypot(*field('axis', 3))-1) < .001, trace
            sample, trail = field('sample', 2)
            assert 0 < sample <= at and field('length') > 0, trace
            assert not (i and prior) or sample == trail == prev, trace
            field('old', 6)
            field('new', 6)
        assert next(parts, None) is None, trace
    return dict(contacts=len(traces), priorMotion=recovered)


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
    path.parent.mkdir(parents=True, exist_ok=True)
    data = section_map_data(extra_entities=entities, opaque_floor=True, wall=wall,
                            wall_height=wall_height, wall_half_width=wall_half_width,
                            hurt_brush=hurt_brush, hurt_flags=hurt_flags)
    with path.open('xb') as bsp:
        bsp.write(data)


def exit_arena(mod, name, target, enemies=()):
    """Make the single brush on the east side fire target 'go' once."""
    arena(mod, name, enemies, extra_entities=[target], hurt_brush=(400, -96, 0, 700, 96, 128))
    bsp = mod / 'maps' / f'{name}.bsp'
    data = bsp.read_bytes()
    old = b'"trigger_hurt" "model" "*1" "dmg" "9999" "spawnflags" "12"'
    new = b'"trigger_once" "model" "*1" "target" "go"'
    assert data.count(old) == 1 and len(new) <= len(old)
    bsp.write_bytes(data.replace(old, new.ljust(len(old))))


def mission(args, name, *, dark=False, fixture=None, remix=None, **settings):
    def prepare(mod):
        for source in args.package.glob('*.pk3'):
            target = mod / source.name
            try:
                target.hardlink_to(source.resolve())
            except OSError:
                shutil.copyfile(source, target)
        (mod / 'campaign').mkdir()
        writer = args.build / 'jar_mp_campaign_save_tests.exe'
        command = (['--remix-dark' if dark else '--remix', name, 'test', remix]
                   if remix is not None else ['--mission-dark' if dark else '--mission', name])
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


class KorribanRemix:
    """Compare fresh mission loads with each client's advertised campaign rules."""

    # Only loose shields and the blaster pack can roll. The named fight_2
    # shield (470), healing and scripted actors must remain intact.
    shields = {
        'kor1': {'sm': (171,), 'lrg': (174, 1104, 1108, 1111)},
        'kor2': {'sm': (243, 245, 247, 249), 'lrg': (232, 234, 236, 238, 241, 251, 333, 469)},
    }

    def __init__(self, rules):
        if rules is not None and not __debug__:
            raise RuntimeError('Remix checks require Python assertions')
        self.rules = rules
        self.cursor = 0
        self.baseline = {}
        self.fixed = {}
        self.checks = []

    def check(self, party, name, stage, *, slot=None, places=None, pending_weapons=0, returning=None):
        if self.rules is None:
            return
        # Keep the gameplay script's cue window independent. A repeated
        # check must see a new map load, never a previous checkpoint.
        window = party.log()
        log = window[max(0, self.cursor - party.offset):]
        self.cursor = party.offset + len(window)
        count = len(party.clients)
        done = 34 if stage == 'ending' else {'kor1': 32, 'kor2': 33}[name]
        ready = re.findall(r'Campaign ready (\w+), (\d+) places, (\d+) complete', log)
        assert ready == [(name, str(places if places is not None else count), str(done))], (stage, ready)
        if slot is not None:
            # A profile can rejoin even if it had no body in the saved world.
            bodies = count if returning is None else returning
            assert f'Campaign checkpoint restored {slot}, {bodies} returning, {count} players' in log, stage

        flags, seed, mode = map(int, self.rules.split(':'))
        applied = re.findall(r'Campaign randomizer flags (\d+) seed (\d+) mode (\d+) next shot', log)
        expected = [(str(flags), str(seed), str(mode))] if flags else []
        assert applied == expected and 'Campaign enemy map ' not in log, (stage, applied)
        views = [client[2].request('campaignrules').split() for client in party.clients]
        assert all(row == views[0] for row in views), (stage, views)
        tag, rules, items = views[0]
        assert tag == 'campaignrules' and rules == (':'.join(expected[0]) if flags else '-'), (stage, rules)
        assert '1' in items and set(items) <= {'0', '1'}, (stage, items)

        sources = {}
        if flags & 4:  # JAR_CR_SUPPLIES
            for size, ids in self.shields[name].items():
                sources.update(dict.fromkeys(ids, f'item_shield_{size}_instant'))
        if name == 'kor2' and flags & 2:  # JAR_CR_AMMO
            sources[26] = 'ammo_blaster'
        rolls = re.findall(r'Campaign pickup map (\w+) ordinal (\d+) source (\w+) choice (\w+)', log)
        assert len(rolls) == len(sources) and {int(row[1]): row[2] for row in rolls} == sources, (stage, rolls)
        for world, ordinal, source, choice in rolls:
            assert world == name, (stage, world)
            if flags & 32:  # JAR_CR_WIDE
                assert choice != source, (stage, ordinal, choice)
            elif source == 'ammo_blaster':
                assert choice in ('ammo_blaster', 'ammo_metallic_bolts'), choice
            else:
                assert choice in ('item_shield_sm_instant', 'item_shield_lrg_instant', 'item_medpak_instant'), choice
            if mode == 0:
                assert self.fixed.setdefault(source, choice) == choice, (stage, ordinal, choice)
        if pending_weapons:
            # Only the absent guest's weapons may be missing. Confirm that
            # all present kits are registered before filling that gap.
            assert name == 'kor2' and count + 1 == places
            held = [int(c[2].request('campaignpack').split()[6]) for c in party.clients]
            assert include_weapon_items(items, held) == items, (stage, held, items)
            items = include_weapon_items(items, [pending_weapons])
        state = (items, sorted(rolls))
        assert self.baseline.setdefault(name, state) == state, (stage, state)
        self.checks.append(dict(map=name, stage=stage, players=count, rules=rules, pickups=len(rolls),
                                changed=sum(source != choice for _, _, source, choice in rolls)))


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
