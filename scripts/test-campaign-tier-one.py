"""Exercise retail tier-one co-op missions on an isolated local server.

A production save writer supplies mission starts. Developer commands position
players and suppress incidental attacks. Normal player inputs must activate
switches and doors, move the cart, release the droid and defeat the guards.
No test-specific game module or direct script activation is used.
"""
import argparse
import json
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


CASES = {
    'repairs': ('t1_danger', 4), 'handoff': ('t1_danger', 3), 'carry': ('t1_danger', 2),
    'solo': ('t1_fatal', 1), 'shared': ('t1_fatal', 2), 'burst': ('t1_fatal', 4),
    'manual': ('t1_fatal', 4), 'auto': ('t1_fatal', 4),
    'rescue': ('t1_surprise', 4), 'hatch': ('t1_surprise', 4),
    'train': ('t1_rail', 2), 'briefing': ('t1_inter', 2), 'hangar': ('t1_sour', 2),
}


class Party:
    def __init__(self, server, case, remix=None):
        self.case = case
        self.mission, self.size = CASES[case]
        self.remix = remix
        self.checks = {}
        self.server = server
        self.clients = []
        self.slots = {}
        self.entering = set()
        self.frames = [0] * self.size
        self.origins = [None] * self.size

    def log(self):
        return (self.server.mod / 'qconsole.log').read_text(encoding='utf8', errors='replace')

    def check_rules(self, milestone, *, movement=False):
        if not self.remix:
            return
        seats = list(self.slots.values())
        party_items([self.clients[i] for i in seats], self.remix)
        self.checks[milestone] = dict(seats=seats)
        if not movement:
            return
        # Only sample movement during ordinary play. Cameras and cutscenes
        # temporarily return control of the players to the mission script.
        flags = int(self.remix.split(':')[0]) & (131072 | 262144)
        gravity, speed = 0, 0
        if flags and self.size > 1 and self.mission in ('t1_fatal', 't1_sour'):
            rolls = set(re.findall(rf'Campaign movement {self.mission} flags={flags} '
                                   r'gravity=(\d+) speed=(\d+)', self.log()))
            assert len(rolls) == 1, (milestone, rolls)
            gravity, speed = map(int, rolls.pop())
            assert (600 <= gravity <= 800 if flags & 131072 else gravity == 0), gravity
            assert (250 <= speed <= 313 if flags & 262144 else speed == 0), speed
        for i in seats:
            row = self.clients[i][2].request('campaignmove').split()
            assert len(row) == 15 and row[0] == 'campaignmove' and row[8] == '0', (milestone, row)
            assert tuple(map(int, row[3:6])) == (i, gravity or 800, speed or 250), (milestone, row)
        self.checks[milestone].update(gravity=gravity or 800, speed=speed or 250)

    def command(self, index, text):
        send(self.clients[index], text)

    def vote_skip(self):
        active = list(self.slots.values())
        for i in active[:(len(active)+1)//2]:
            self.command(i, 'campaign jar_campaign_skip')

    def advance(self, seconds, until=None, actions=None):
        finish = time.monotonic() + seconds
        # A checkpoint write can stall even a loopback client. Keep sending
        # each input until all the players have fresh snapshots for that phase.
        deadline = finish + (0 if until else 15)
        received = {i: self.frames[i] for i in self.slots.values()}
        fresh = max(2, min(8, int(seconds * 12)))
        check = update = 0
        while time.monotonic() < deadline:
            assert self.server.proc.poll() is None, self.server.proc.poll()
            now = time.monotonic()
            if not until and now >= finish and all(self.frames[i] >= n + fresh for i, n in received.items()):
                return
            if until and now > check:
                if until in self.log():
                    return
                check = now + .08
            if now > update:
                for i in self.slots.values():
                    action = (actions or {}).get(i, 'move 0 0 0')
                    self.command(i, 'enter' if i in self.entering else action)
                update = now + .025
            for sock in select.select(list(self.slots), [], [], .008)[0]:
                packet = sock.recv(65535)
                if packet.startswith(OOB):
                    continue
                i = self.slots[sock]
                row = self.clients[i][2].request('read ' + packet.hex()).split()
                if not row:
                    continue
                if row[0] == 'gamestate':
                    assert row[1] == self.mission
                    self.entering.add(i)
                    self.command(i, 'enter')
                elif row[0] == 'snapshot':
                    self.entering.discard(i)
                    assert int(row[4]) > 0
                    self.frames[i] += 1
                    self.origins[i] = tuple(map(float, row[19].split(',')[:3]))
                elif row[0] == 'disconnect':
                    raise AssertionError(row)
        assert until and until in self.log(), (self.case, until, self.frames, self.log()[-600:])

    def join(self):
        i = len(self.clients)
        client = self.server.join('Crew' + str(i))
        self.clients.append(client)
        self.slots[client[1]] = i
        client[2].request('arsenal')
        self.advance(.26)
        return i

    def leave(self, i):
        self.command(i, 'disconnect')
        del self.slots[self.clients[i][1]]

    def position(self, i, where):
        self.command(i, 'setviewpos ' + where)
        self.advance(.6)

    def press(self, *switches, start=0):
        for index, (where, _) in enumerate(switches, start):
            self.command(index, 'setviewpos ' + where)
        self.advance(.6)
        for mode, delay in [('look', .15), ('use', .52)]:
            self.advance(delay, actions={i: mode + ' ' + aim for i, (_, aim) in enumerate(switches, start)})
        self.advance(.2)

    def restore(self, slot):
        if slot:
            self.command(0, f'campaign jar_campaign_save {slot}')
            self.advance(10, f'Campaign checkpoint saved {slot},')
            self.advance(.3)
        self.command(0, f'campaign jar_campaign_load {slot}')
        self.advance(30, f'Campaign checkpoint restored {slot}, {self.size} returning, {self.size} players')

    def actors(self, i):
        # NPC class, entity number and world position, excluding corpses.
        frame = self.clients[i][2].request('arsenal').split()[3]
        actors = {}
        for line in frame.split(';'):
            row = line.split(',')
            if row[0] == 'npc' and not int(row[14]) & 2:
                actors[int(row[1])] = (int(row[9]), tuple(int(float(x)) for x in row[5:8]))
        return actors

    def fight(self, roles, points):
        """Locate each guard in the snapshot and aim the saber at the moving target."""
        for turn, point in enumerate(points):
            i = turn % 2
            x, y, z = point
            target = None
            for dx, dy, yaw in [(69, 0, 180), (0, -69, 90), (-69, 0, 0), (0, 69, 270)]:
                # The previous fighter can see a guard who has walked into
                # our next setup position. Never displace them with setviewpos.
                nearby = [self.origins[j] for j in self.slots.values() if j != i]
                for j in self.slots.values():
                    nearby.extend(loc for _, loc in self.actors(j).values())
                if any(abs(z+5-pz) < 72 and (x+dx-px)**2 + (y+dy-py)**2 < 50**2
                       for px, py, pz in nearby):
                    continue
                self.position(i, f'{x+dx} {y+dy} {z+5} {yaw}')
                actors = self.actors(i)
                if target is None:
                    distances = [(sum((u-v)**2 for u, v in zip(loc, point)), number)
                                 for number, (role, loc) in actors.items() if role in roles]
                    if not distances or min(distances)[0] >= 180**2:
                        continue
                    target = min(distances)[1]
                for attack in range(19):
                    actors = self.actors(i)
                    if target not in actors:
                        break
                    x, y, z = actors[target][1]
                    px, py, _ = self.origins[i]
                    forward = 44 if (x-px)**2 + (y-py)**2 > 70**2 else 0
                    self.advance(.22, actions={i: f'gunshot 3 1 {x} {y} {z+11} {forward} 0 0'})
                    if attack % 4 == 3:
                        self.advance(.07)
                if target not in self.actors(i):
                    break


# Standing position and aim point for each bomb.
BOMBS = (
    ('-844 448 4819 180', '-900 448 4817'),
    ('404 -76 4304 180', '348 -76 4289'),
    ('3488 2028 4539 0', '3544 2028 4537'),
    ('-2336 3428 4883 0', '-2280 3428 4881'),
    ('-2984 -804 4883 180', '-3040 -804 4881'),
)


def bakura(p):
    p.press(('-2744 -2512 4539 180', '-2800 -2512 4540'))
    p.advance(.6)
    p.advance(.32, actions={0: 'move -18 0 0'})
    p.advance(6, 'Campaign event SET_OBJECTIVE_SHOW T1_FATAL_OBJ1')
    p.position(0, '-2652 -2480 4539 0')
    p.advance(12, 'numBombsDisarmed')
    p.advance(.45)
    p.check_rules('bombs', movement=True)

    if p.case == 'shared':
        p.press(BOMBS[0], ('-900 392 4827 90', BOMBS[0][1]))
        p.advance(5.8)
        assert 'SET_OBJECTIVE_SHOW T1_FATAL_OBJ2' in p.log()
        assert 'SET_OBJECTIVE_SHOW T1_FATAL_OBJ3' not in p.log()
        p.press(*BOMBS[1:3])
        p.advance(1.8)
        p.press(*BOMBS[3:])
    else:
        for index in range(0, len(BOMBS), p.size):
            p.press(*BOMBS[index:index + p.size])
            if p.size == 1:
                p.advance(4.1)
            elif index == 0:
                p.advance(12, 'Campaign event SET_OBJECTIVE_SHOW T1_FATAL_OBJ2')
    # Confirm that the intended controls actually fired before testing the
    # queue. The second control press on a shared bomb may be coalesced.
    p.advance(1.3)
    active = re.findall(r'\((\d+)\): use\( "bomb_runner" \); \[(\d+)\]', p.log())
    assert len({row[0] for row in active}) == 5, active
    if p.size == 4:
        assert int(active[3][1]) - int(active[0][1]) < 4000, active
    if p.case in ('auto', 'manual'):
        # The first four land together. The fifth is committed before
        # the second disarm's automatic checkpoint. Three are pending.
        p.advance(7, 'Campaign event SET_OBJECTIVE_SHOW T1_FATAL_OBJ3')
        p.vote_skip()
        p.advance(.15)
        assert 'SET_OBJECTIVE_SHOW T1_FATAL_OBJ5' not in p.log()
        p.restore(int(p.case == 'manual'))
        before = p.frames.copy()
    p.advance(25, 'Campaign event SET_OBJECTIVE_SHOW T1_FATAL_OBJ6')
    if p.case in ('auto', 'manual'):
        assert all(n > old + 10 for n, old in zip(p.frames, before))
        p.check_rules('restored')
    else:
        p.position(0, '-1776 -4608 4608 270')
        p.advance(22, 'Campaign exit +ingameMissionSelect')
    text = p.log()
    assert text.count('Campaign event SET_OBJECTIVE_SUCCEEDED T1_FATAL_OBJ1') == 1
    times = [int(t) for t in re.findall(r'(\d+) Script scripts/t1_fatal/disarmBomb executed', text)]
    assert len(times) == 5 and all(b - a >= 4000 for a, b in zip(times, times[1:])), times
    return dict(disarms=times)


# Blenjeel wreckage and each corresponding installation point at the ship.
PARTS = ('-3251 640 810 180', '-1318 -279 876 180', '2380 -2140 825 180', '-130 -1488 816 180')
SHIP = ('-3834 -3264 1148 180', '-3828 -2960 1148 180', '-3574 -2940 1148 0', '-3564 -3048 1148 0')


def repairs(p):
    p.advance(100, 'SET_OBJECTIVE_SHOW T1_DANGER_OBJ5')
    p.advance(.45)
    if p.case == 'repairs':
        # Collect four different parts together before the first script's wait.
        for i, where in enumerate(PARTS):
            p.command(i, 'setviewpos ' + where)
        p.advance(9, 'use( "activate_return')
        p.advance(.35)
        picks = re.findall(r'use\( "activate_return(\d)"', p.log())
        assert len(picks) == 1 and p.log().count('t1_danger/piece_pickup executed') == 1, picks
        first = int(picks[0]) - 1
        order = [first] + [n for n in range(4) if n != first]
        for i, where in enumerate(('-3712 -2664', '-3746 -2630', '-3760 -2664', '-3712 -2712')):
            p.command(i, 'setviewpos ' + where + ' 1113 45')
        p.advance(.65)
        p.position(3, SHIP[(first + 1) % 4])
        assert 'piece_returned executed' not in p.log()
        p.position(3, '-3712 -2712 1113 45')
    else:
        order = [1, 2, 3, 0]
    for turn, index in enumerate(order):
        if p.case == 'repairs':
            hunter, installer = index, 1 + index % 3
        elif p.case == 'handoff':
            hunter, installer = int(turn > 0), 2
        else:
            hunter, installer = 0, 0
        if turn or p.case != 'repairs':
            p.position(hunter, PARTS[index])
            p.advance(8, f'use( "activate_return{index+1}"')
        if p.case == 'handoff' and not turn:
            assert 'player(0): set( "SET_COUNT", "2.000000" )' in p.log()
            p.leave(0)
            p.advance(10, 'Campaign protagonist handoff 0 to 1')
            assert 'piece_returned executed' not in p.log()
        if p.case == 'carry' and index == 0:
            # The first three are ordinary deliveries. Save while carrying
            # the last part, then walk the second player to the pad.
            p.position(1, '-3590 -3264 1148 180')
            p.restore(1)
            p.advance(.4)
            assert 'SET_OBJECTIVE_SUCCEEDED T1_DANGER_OBJ1' not in p.log()
            p.advance(1.5, actions={1: 'move 80 0 0'})
        else:
            p.position(installer, SHIP[index])
        p.advance(9, f'Campaign event SET_OBJECTIVE_SUCCEEDED T1_DANGER_OBJ{index+1}')
        if p.case == 'handoff' and not turn:
            after = p.log().split('Campaign protagonist handoff 0 to 1', 1)[1]
            assert 'player(1): set( "SET_COUNT", "0.000000" )' in after
            assert 'piece_pickup executed' not in after
        p.advance(2.8)
    p.advance(18, 'Campaign exit +ingameMissionSelect')
    text = p.log()
    for script in ('piece_pickup', 'piece_returned'):
        assert text.count(f't1_danger/{script} executed') == 4, script
    for objective in range(1, 6):
        assert text.count(f'Campaign event SET_OBJECTIVE_SUCCEEDED T1_DANGER_OBJ{objective}') == 1
    return dict(part_order=[n+1 for n in order])


def train(p):
    p.advance(20, 'SET_OBJECTIVE_SHOW T1_RAIL_OBJ1')
    # The guest operates the power switch. Walk the host through the
    # caboose doors only after the camera has returned control.
    p.press(('-2868 110 42 90', '-2868 166 46'), start=1)
    p.advance(14, 'use( "unlocked" )')
    p.advance(3.5)
    p.position(0, '-3276 0 36 0')
    assert p.origins[0][0] < -3040, p.origins
    p.advance(1.35, actions={0: 'move 105 0 0'})
    assert p.origins[0][0] > -2990, p.origins
    # The two lift seats have different floor heights. Both riders must
    # rise and descend together over the full 224 units of travel.
    p.command(0, 'setviewpos 10048 -108 103 90')
    p.command(1, 'setviewpos 10048 -54 103 90')
    p.advance(8, 't1_rail/elevator executed')
    p.advance(.7)
    base = [loc[2] for loc in p.origins]
    rise = []
    for _ in range(56):
        p.advance(.2)
        rise.append([loc[2] - z for loc, z in zip(p.origins, base)])
        if 'use( "el_act" )' in p.log():
            break
    assert any(min(h) >= 220 for h in rise) and max(map(abs, rise[-1])) < 5, rise
    p.position(0, '16748 -2 145 0')
    p.advance(16, 'SET_OBJECTIVE_SHOW T1_RAIL_OBJ2')
    p.press(('17535 -9 75 90', '17535 47 87'))
    p.advance(25, 'SET_OBJECTIVE_SHOW T1_RAIL_OBJ3')
    p.position(1, '18110 0 145 0')
    p.advance(.7)
    p.press(('23334 0 220 0', '23500 0 235'))
    p.advance(25, 'Campaign exit +ingameMissionSelect')
    for event in ('SET_OBJECTIVE_SUCCEEDED T1_RAIL_OBJ2', 'use( "bomb_off" )',
                  't1_rail/talk_jaden_3 executed'):
        assert p.log().count(event) == 1, event
    return {}


def rescue(p):
    p.advance(20, 'SET_OBJECTIVE_SHOW T1_SURPRISE_OBJ1')
    p.position(0, '565 -5550 270 90')
    p.advance(8, 'SET_OBJECTIVE_SHOW T1_SURPRISE_OBJ2')
    p.position(0, '5780 3680 340 90')
    p.advance(8, 'SET_OBJECTIVE_SUCCEEDED T1_SURPRISE_OBJ1')
    p.position(0, '2471 4752 399 180')
    p.advance(8, 'scripts/t1_surprise/useme executed')
    p.position(1, '1946 5136 395 90')
    p.advance(.2, actions={1: 'look 1946 5398 414'})
    p.advance(.26, actions={1: 'forcepull 1946 5398 414'})
    p.advance(1)
    p.press(('1796 5380 395 90', '1796 5436 388'), ('1852 5436 395 180', '1796 5436 388'))
    p.advance(12, '04jak008.mp3')
    p.position(1, '1872 5120 395 90')
    p.advance(34, 'SET_NAVGOAL", "droid_goal2')
    p.position(0, '2560 5996 280 90')
    guest = p.join()
    p.command(guest, 'notarget')
    p.advance(.3)
    p.check_rules('late-join')
    hatch = p.case == 'hatch'
    if hatch:
        p.position(guest, '2128 5440 395 0')
        p.restore(1)
    else:
        p.position(guest, '2456 5872 270 90')
    p.advance(24, 'SET_NAVGOAL", "droid_goal4')
    # Host and late arrival must both receive the moving droid in the lower
    # corridor. Reaching a navigation script is insufficient on its own.
    travel = []
    if hatch:
        p.advance(1)
        x, y, z = p.origins[guest]
        assert x < 2290 and abs(y-5440) < 20 and z > 365, (x, y, z)
    for _ in range(80):
        # Walk the late player through the actual doorway and hatch on the
        # restored server. A logged use alone would miss a solid door.
        walking = hatch and p.origins[guest][2] > 340
        p.advance(.2, actions={guest: 'move 54 0 0'} if walking else None)
        peer = p.actors(guest)
        for number, (role, (x, y, z)) in p.actors(0).items():
            if role == 35 and number in peer and 2300 <= x <= 2400 and z < 250:
                kind, (gx, gy, gz) = peer[number]
                if kind == role and max(abs(x-gx), abs(y-gy), abs(z-gz)) < 24:
                    travel.append(y)
        if len(travel) >= 4 and travel[-1] > 6100:
            break
    assert travel and min(travel) < 5700 and max(travel) > 6100, travel
    if hatch:
        x, y, z = p.origins[guest]
        assert 2310 < x < 2380 and abs(y-5440) < 30 and 200 < z < 245, (x, y, z)
    text = p.log()
    for event in ('04jak008.mp3', 'use( "droid_door" )', 'use( "tube_door" )'):
        assert text.count(event) == 1, event
    if p.case == 'rescue':
        p.fight((61,), [(2904, 6920, 256), (3288, 6512, 256), (3144, 6744, 256),
                        (2136, 6856, 256), (1688, 6360, 256), (1688, 6232, 256)])
        p.advance(12, 'scripts/t1_surprise/outro executed')
        p.advance(60, 'Campaign exit +ingameMissionSelect')
        assert p.log().count('(final_tuskins) by MOD_SABER') == 6
    return dict(shared_tunnel=[min(travel), max(travel)])


def hangar(p):
    p.position(0, '9585 -1744 77 180')
    p.advance(.9)
    p.fight((44, 48), [(9256, -1496, 40), (8648, -2696, 24), (9000, -2568, 24),
                       (8600, -1128, 40), (7688, -960, 24)])
    p.advance(10, 't1_sour/locked_door2 executed')
    p.advance(7)
    p.fight((44, 48), [(8072, -944, 40), (8336, -1104, 40)])
    p.advance(26, 'SET_OBJECTIVE_SHOW T1_SOUR_OBJ3')
    p.advance(1.2)
    p.check_rules('courtyard', movement=True)
    p.position(1, '4970 -2034 68 0')
    p.advance(12, 't1_sour/midgame02 executed')
    p.advance(45, 'use( "takeThat" )')
    p.advance(10, 'signal( "pseudoplayer escaped" )')
    p.advance(7)
    assert all(abs(x-4693) < 125 and abs(y+1624) < 125 for x, y, z in p.origins), p.origins
    p.press(('6856 -3000 499 180', '6800 -3000 517'), ('7096 -3383 499 270', '7096 -3439 517'))
    p.advance(15, 'SET_OBJECTIVE_SHOW T1_SOUR_OBJ4')
    for event in ('SET_OBJECTIVE_SUCCEEDED T1_SOUR_OBJ2', 'SET_OBJECTIVE_SUCCEEDED T1_SOUR_OBJ3',
                  'SET_OBJECTIVE_SHOW T1_SOUR_OBJ4'):
        assert p.log().count(event) == 1, event
    p.position(1, '7164 -3204 52 270')
    p.advance(20, 'use( "chew_live_door" )')
    p.position(0, '7196 -4644 55 270')
    p.advance(1.2)
    p.check_rules('hangar', movement=True)
    p.fight((40, 44), [(5392, -3568, 24), (5808, -3464, 32), (5648, -5000, 40),
                       (6176, -5088, 40), (5064, -3960, 40), (5376, -4648, 40)])
    p.advance(14, 't1_sour/end_cin executed')
    p.advance(110, 'Campaign exit +ingameMissionSelect')
    text = p.log()
    assert text.split('SET_OBJECTIVE_SHOW T1_SOUR_OBJ3')[0].count(' by MOD_SABER') == 7
    # Chewie can finish a hangar guard. Count the six actual mission NPCs
    # (two share a target name) and verify both players fought alongside him.
    guards = re.findall(r'Kill: \d+ (\d+) \d+: (\S+) killed \w+ \(npc_falconattacker\d+\) '
                        r'by MOD_(SABER|BOWCASTER)', text)
    assert len({n for n, _, _ in guards}) == len(guards) == 6, guards
    assert {name for _, name, method in guards if method == 'SABER'} == {'Crew0', 'Crew1'}, guards
    return dict(hangar_guards=len(guards))


ROUTES = {
    't1_fatal': bakura, 't1_rail': train, 't1_surprise': rescue,
    't1_sour': hangar, 't1_danger': repairs,
}


def exercise(args, case):
    name, size = CASES[case]

    def prepare(mod):
        for src in args.package.glob('*.pk3'):
            try:
                (mod / src.name).hardlink_to(src.resolve())
            except OSError:
                shutil.copyfile(src, mod / src.name)
        writer = args.build / 'jar_mp_campaign_save_tests.exe'
        command = (['--remix', name, 'test', args.remix] if args.remix else ['--mission', name])
        data = subprocess.check_output([str(writer.resolve()), *command], text=True)
        (mod / 'campaign').mkdir()
        expected = {'campaign/slot-0-a-commit.dat', 'campaign/slot-0-a.dat', 'campaign/slot-0.txt'}
        for line in data.splitlines():
            path, body = line.split()
            expected.remove(path)
            (mod / path).write_bytes(bytes.fromhex(body))
        assert not expected

    with scenario(args.game_data, args.build, args.results / case, name, prepare=prepare,
                  sv_maxclients=size, jar_sandbox=0, jar_campaign=1, jar_campaignHost=0,
                  jar_campaignParty='test', jar_campaignLoad=1, jar_campaignSlot=0,
                  developer=1) as server:
        p = Party(server, case, args.remix)
        for _ in range(size - int(name == 't1_surprise')):
            p.join()
        p.advance(8, 'Campaign scene active')
        p.check_rules('arrival')
        if name == 't1_inter':
            p.advance(120, 'Campaign exit +ingameMissionSelect1')
            result = {}
        else:
            if name in ('t1_sour', 't1_rail'):
                p.vote_skip()
            p.advance(90, 'Campaign scene idle')
            for i in range(len(p.clients)):
                p.command(i, 'notarget')
            p.advance(.3)
            p.check_rules('play', movement=True)
            result = ROUTES[name](p)
        if args.remix:
            p.check_rules('finish')
            result.update(remix=args.remix, checks=p.checks)
        text = p.log()
        assert 'Campaign failed' not in text and 'MOD_TELEFRAG' not in text
        assert min(p.frames) > 10
        return dict(case=case, frames=p.frames, **result)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('game-data', 'package', 'build', 'results'):
        parser.add_argument('--' + name, type=Path, required=True)
    parser.add_argument('--case', choices=tuple(CASES), nargs='+')
    parser.add_argument('--remix', type=remix_setting, help='Saved campaign rules FLAGS:SEED:MODE')
    args = parser.parse_args()
    args.results.mkdir(parents=True)
    reports = []
    for case in args.case or CASES:
        result = exercise(args, case)
        reports.append(result)
        (args.results / 'result.json').write_text(json.dumps(reports, indent=2) + '\n')
        print(result, flush=True)


if __name__ == '__main__':
    ensure_test_desktop()
    main()
