"""Exercise shared retail tier-two encounters with real loopback clients.

Start each party from a production-format save. Developer positioning skips
long travel and notarget suppresses incidental enemy attacks. Activation,
combat, boarding, driving, switches and pickups use normal player input.
Optional long drives cover the opening route with cheats off (journey)
and the final turbo jump from a parked bike (chasm).
"""
import argparse
import json
import math
from pathlib import Path
import re
import runpy
import shutil
import subprocess
import time

from jar_test_desktop import ensure_test_desktop, require_private_desktop
from mp_scenario_server import scenario

CASES = {
    'rack': ('t2_dpred', 4), 'late': ('t2_dpred', 4), 'restore': ('t2_dpred', 4),
    'escape': ('t2_dpred', 4),
    'ride': ('t2_trip', 2), 'skip': ('t2_trip', 2),
    'journey': ('t2_trip', 2), 'chasm': ('t2_trip', 2),
    'ford': ('t2_trip', 3), 'finish': ('t2_trip', 2),
    'fleet': ('t2_trip', 4), 'fleetresume': ('t2_trip', 4),
    'fields': ('t2_rogue', 3), 'bombs': ('t2_wedge', 4), 'bombsave': ('t2_wedge', 4),
}

# Reuse the existing wire pump and retail encounter interactions.
wire = runpy.run_path(str(Path(__file__).with_name('test-campaign-tier-one.py')))
wire['CASES'].update(CASES)


class Party(wire['Party']):
    def seat(self, i):
        _, vehicle, gun, x, y, z = self.clients[i][2].request('seat').split()
        return int(vehicle), int(gun), tuple(round(float(c)) for c in (x, y, z))

    def weapons(self, i):
        _, active, mask, _ = self.clients[i][2].request('arsenal').split()
        return int(active), int(mask)

    def state(self):
        return [(self.seat(i), self.weapons(i)) for i in self.slots.values()]

    def wait_for(self, pattern, seconds, start=0):
        deadline = time.monotonic() + seconds
        while time.monotonic() < deadline:
            if re.search(pattern, self.log()[start:], re.I):
                return
            self.advance(.15)
        raise AssertionError((pattern, self.state(), self.log()[-300:]))

    def idle(self, seconds=12):
        deadline = time.monotonic() + seconds
        while time.monotonic() < deadline:
            self.advance(.23)
            if self.log().rsplit('Campaign scene ', 1)[-1].startswith('idle'):
                return
        raise AssertionError(('scene', self.state(), self.log()[-300:]))

    def show(self, label):
        print(label, self.state(), flush=True)

    def steer(self, index, towards, seconds, speed=127):
        self.advance(.22, actions={index: 'look ' + towards})
        self.advance(seconds, actions={index: f'move {speed} 0 0'})
        self.advance(.12)

    def mount(self, i, vehicle):
        x, y, z = self.actors(i)[vehicle][1]
        for dx, dy, yaw in ((48, 0, 180), (-48, 0, 0), (0, 62, 270), (0, -62, 90)):
            self.position(i, f'{x+dx} {y+dy} {z-18} {yaw}')
            self.advance(.15, actions={i: f'look {x} {y} {z}'})
            self.advance(.11, actions={i: f'use {x} {y} {z}'})
            self.advance(.2)
            self.show('board')
            if self.seat(i)[0] == vehicle:
                return
        raise AssertionError(('boarding', vehicle, self.actors(i), self.state()))


def rack(p):
    p.wait_for('SET_OBJECTIVE_SHOW T2_DPREDICAMENT_OBJ1', 8)
    if p.case == 'escape':
        # Jump out of the actual prison cell as a guest. No positioning.
        actor = 1
        x, y, z = p.seat(actor)[2]
        p.advance(.18, actions={actor: f'look {x} -4300 {z+24}'})
        p.advance(1.13, actions={actor: 'move 86 0 127'})
        p.advance(.8)
        landed = p.seat(actor)[2]
        assert landed[1] < -3958 and landed[2] >= 20, (landed, p.state())
        return dict(start=[x, y, z], landed=landed)
    p.position(1, '-1920 -4422 40 270')
    p.wait_for('SET_OBJECTIVE_SUCCEEDED T2_DPREDICAMENT_OBJ1', 8)
    blaster = 1 << 5
    assert not any(p.weapons(i)[1] & blaster for i in p.slots.values()), p.state()
    found = []
    for i in range(p.size):
        if i == 3 and p.case == 'late':
            p.join()
            p.command(i, 'notarget')
            p.advance(.35)
            assert not p.weapons(i)[1] & blaster, p.state()
        if i == 3 and p.case == 'restore':
            # A restored game uses ordinary movement from here on.
            p.position(i, '-1778 -4238 38 90')
            p.restore(1)
            p.advance(.8)
            assert all(p.weapons(j)[1] & blaster for j in (0, 1, 2)), p.state()
            assert not p.weapons(i)[1] & blaster, p.state()
            p.steer(i, '-1778 -4346 50', 1.6)
        else:
            p.position(i, '-1778 -4272 38 270')
            p.steer(i, '-1778 -4346 50', .6, 78)
        p.show('touch')
        found.append(bool(p.weapons(i)[1] & blaster))
        if i + 1 < p.size:
            # The prison worker walks across the waiting area. Start
            # above head height to avoid telefragging him with setviewpos.
            p.position(i, f'{-1860 - i*46} -4270 108 90')
    assert all(found), (found, p.state())
    if p.case == 'restore':
        return dict(blasters=found)
    for i, where, target, event in (
        (2, '-222 -1856 672 180', '-288 -1856 672', 'forcefield4_sounds'),
        (3, '222 -1984 672 0', '288 -1984 672', 'forcefield3_sounds'),
        (1, '556 -2250 61 90', '556 -2170 79', 'target1Runner.+ladygun_on')
    ):
        start = len(p.log())
        p.position(i, where)
        p.advance(1.85, actions={i: 'gunshot 5 1 ' + target})
        p.wait_for(event, 4, start)
    return dict(blasters=found)


def lineup(p):
    fleet = {n: pos for n, (kind, pos) in p.actors(0).items()
             if kind == 53 and math.dist(pos, (-5568, -22304, 1724)) < 490}
    print('lineup', fleet, flush=True)
    assert len(fleet) == p.size, fleet
    riders = {p.seat(i)[0] for i in range(p.size)}
    unmounted = [i for i in range(p.size) if not p.seat(i)[0]]
    empty = sorted(set(fleet) - riders, key=fleet.get, reverse=True)
    for i, bike in zip(unmounted, empty):
        p.mount(i, bike)
    before = [p.seat(i) for i in range(p.size)]
    assert {n for n, _, _ in before} == set(fleet)
    if p.case == 'fleetresume':
        p.restore(1)
        p.advance(.75)
        p.show('resume')
        # The checkpoint may remap entity numbers. Match each pilot to the
        # parked bike's location, and require four distinct valid seats.
        assert all(math.dist(p.seat(i)[2], before[i][2]) < 16 for i in range(p.size)), p.state()
    seats = {p.seat(i)[0] for i in range(p.size)}
    assert 0 not in seats and len(seats) == p.size
    p.advance(.45, actions={i: f'look {-5568-128*i} -20900 1724' for i in range(p.size)})
    p.advance(1, actions={i: 'move 127 0 0' for i in range(p.size)})
    p.show('ride together')
    moves = [p.seat(i)[2][1] - before[i][2][1] for i in range(p.size)]
    assert min(moves) > 50 and {p.seat(i)[0] for i in range(p.size)} == seats, moves
    return dict(mounts=len(fleet), forward=moves)


ROAD = [
    (-5632, -21184), (-6580, -20460), (-7840, -20640),
    (-9130, -20608), (-9928, -20672), (-11368, -20944),
    (-12528, -21360), (-12512, -22568), (-14544, -22704),
    (-16408, -22736), (-18240, -22912), (-19160, -21900),
    (-19632, -21288), (-19688, -20488), (-19616, -19392),
    (-19624, -18104), (-19136, -16992), (-18160, -16320),
    (-16836, -15616), (-14752, -14816), (-13776, -14672),
    (-12956, -14312), (-12640, -13200), (-12496, -12032),
    (-12928, -10832), (-13484, -9644), (-13720, -8704),
    (-14432, -9072),
]


def journey(p):
    """Drive the original first half with a party member deliberately left behind."""
    pilot = next(i for i in range(p.size) if p.seat(i)[0])
    seat, _, last = p.seat(pilot)
    start = len(p.log())
    distance = 0
    for k, (x, y) in enumerate(ROAD):
        near = 320 if k in (0, len(ROAD) - 1) else 430
        for _ in range(49):
            bike, _, pos = p.seat(pilot)
            assert bike == seat, ('seat lost', k, p.state())
            distance += math.dist(last, pos)
            last = pos
            # The bend can leave the bike beside the wall before it is
            # inside the final waypoint circle. Bail out ahead of the wall.
            if k == len(ROAD) - 1 and pos[0] <= -14000:
                break
            if math.dist(pos[:2], (x, y)) < near:
                break
            # Use turbo on the two long straights to open a gap on pursuers.
            trigger = 2 if k in (3, 17) else 0
            p.advance(.118, actions={pilot: f'gunshot 3 {trigger} {x} {y} {pos[2]+24} 127 0 0'})
        else:
            raise AssertionError(('missed waypoint', k, p.state()))
    p.show('gate')
    for attempt in range(3):
        z = p.seat(pilot)[2][2]
        action = (f'gunshot 3 0 -14598 -9196 {z+24} 0 0 127'
                  if not attempt else f'use -14436 -9196 {z+24}')
        p.advance(.12, actions={pilot: action})
        p.advance(.58)
        if not p.seat(pilot)[0]:
            break
    assert not p.seat(pilot)[0], ('cannot dismount', p.state())

    def approach(x, y, stop):
        previous = 1e9
        for step in range(52):
            pos = p.seat(pilot)[2]
            d = math.dist(pos[:2], (x, y))
            if d < stop or 'Campaign scene active' in p.log()[start:]:
                break
            if step % 8 == 0:
                if previous - d < 5:
                    break
                previous = d
            speed = min(127, max(30, int(d * .9)))
            p.advance(.09, actions={pilot: f'gunshot 3 0 {x} {y} {pos[2]+24} {speed} 0 0'})
        p.advance(.28)

    # Keep the bike out of the jump line. If a pursuer knocks the pilot
    # off the small lower ledge, make another low jump before climbing.
    if p.seat(pilot)[2][2] < 1575:
        approach(-14436, -9196, 20)
    p.show('approach')
    for turn in range(7):
        x, y, z = p.seat(pilot)[2]
        if x < -14854:
            break
        low = z < 1575
        if low and (x < -14490 or abs(y+9196) > 50):
            approach(-14436, -9196, 20)
        elif -14684 < x < -14537 and 1575 <= z < 1730:
            approach(-14585, -9196, 9)
        goal = -14598 if low else -15100
        for frame in range(11):
            x, _, z = p.seat(pilot)[2]
            forward = 127 if frame >= (2 if low else 5) and x > goal + 30 else 0
            p.advance(.1, actions={pilot: f'gunshot 3 0 {goal} -9196 {z+24} {forward} 0 127'})
        p.advance(.3)
        p.show('gate jump')
    approach(-15580, -9232, 50)
    p.wait_for('SET_CINEMATIC_SKIPSCRIPT.+midgame_skip', 4, start)
    p.wait_for('Campaign scene active', 3, start)
    p.vote_skip()
    p.wait_for('SET_OBJECTIVE_SHOW T2_TRIP_OBJ2', 10, start)
    p.idle()
    p.advance(1)
    p.show('regroup')
    assert all(not p.seat(i)[0] and math.dist(p.seat(i)[2], (-18240, -5888, 1696)) < 200
               for i in range(p.size)), p.state()
    p.wait_for('notgoingback executed', 5, start)
    assert not re.search(r'clientCommand: .+ : (setviewpos|notarget|god)\b', p.log())
    return dict(pilot=pilot, traveled=round(distance), waypoints=len(ROAD))


def finish_trigger(p):
    """An unoccupied swoop cannot spend the party's only exit trigger."""
    guest = 1
    # Keep the student outside the north edge at Y=-7944. A console
    # vehicle spawn places the bike 64 units ahead of the player.
    p.position(guest, '3350 -7900 1530 0')
    p.advance(.65)
    x, y, z = p.seat(guest)[2]
    p.advance(.3, actions={guest: f'look {x} -8570 {z+24}'})
    before = set(p.actors(guest))
    start = len(p.log())
    p.command(guest, 'npcspawn swoop')
    p.advance(1.4)
    seen = p.actors(guest)
    bikes = [n for n, (kind, pos) in seen.items()
             if n not in before and kind == 53 and 1544 < pos[0] < 5384 and -8472 < pos[1] < -7944]
    assert bikes and p.seat(guest)[2][1] > -7928, (p.state(), seen)
    assert 'endCin executed' not in p.log()[start:]
    p.position(guest, '3608 -7900 1616 270')
    p.wait_for('endCin executed', 5, start)
    p.wait_for(r'Campaign exit \+ingameMissionSelect', 40, start)
    return dict(ignored=bikes, finisher=guest)


def chasm(p):
    """Board the parked approach bike, clear the jump and ride into the finale."""
    guest = 1
    p.position(guest, '15328 -14976 2120 180')
    p.advance(.25)
    bikes = {n: pos for n, (kind, pos) in p.actors(guest).items()
             if kind == 53 and math.dist(pos, (15136, -14976, 1960)) < 80}
    assert len(bikes) == 1, bikes
    bike = next(iter(bikes))
    p.mount(guest, bike)
    p.advance(.5)
    return finish_ride(p, guest, bike)


def finish_ride(p, guest, bike):
    start = len(p.log())
    route = (
        (14128, -16480), (12432, -16508), (11024, -17072), (9936, -17520),
        (8944, -17920), (5592, -19648), (3696, -20624), (3216, -18024),
        (3432, -16104), (6016, -15120), (8016, -14100), (8848, -10064),
        (9696, -8168), (9600, -6656), (9288, -4800), (7568, -3910),
        (5144, -3952), (4504, -4920), (3904, -6160), (3608, -8392),
    )
    airborne = None
    for k, (x, y) in enumerate(route):
        for _ in range(58):
            # The ending scene ejects the pilot as soon as they touch
            # the final trigger, sometimes before reaching its center.
            if k == len(route) - 1 and 'endCin executed' in p.log()[start:]:
                break
            occupied, _, point = p.seat(guest)
            assert occupied == bike, ('dismounted', k, p.state())
            if math.dist(point[:2], (x, y)) < 440:
                break
            # Press alt-fire at the ramp lip. The bike's turbo lasts two
            # seconds. Starting the boost at the first hint can run it out.
            turbo = 2 if k == 5 and point[0] < 8750 else 0
            if turbo and 6350 < point[0] < 7500:
                airborne = point
            p.advance(.123, actions={guest: f'gunshot 3 {turbo} {x} {y} {point[2]+24} 127 0 0'})
        else:
            raise AssertionError(('missed waypoint', k, p.state()))
    assert airborne and airborne[2] > 1500, airborne
    p.wait_for('MENUS_USE_TURBO', 3, start)
    p.wait_for('endCin executed', 6, start)
    p.wait_for(r'Campaign exit \+ingameMissionSelect', 40, start)
    assert 'setviewpos' not in p.log()[start:]
    return dict(pilot=guest, crossed=airborne)


def ford(p):
    # Let the second guest trip the retail t538 ambush out of sight.
    # Then give the ambusher a visible opponent across shallow water.
    p.position(2, '-5176 13688 1510 270')
    p.advance(.75)
    p.position(1, '-9032 5216 1520 270')
    p.command(1, 'notarget')
    tracks = {}
    for _ in range(27):
        p.advance(.15)
        for n, (kind, point) in p.actors(1).items():
            if kind != 53:
                continue
            if n in tracks or math.dist(point[:2], (-9344, 3120)) < 500:
                tracks.setdefault(n, []).append(point)
    advance = [round(math.dist(path[0], path[-1])) for path in tracks.values()]
    # A swimmer barely gets 350 units in four seconds. A hovering swoop
    # reaches its ordinary attack distance north of the shallow crossing.
    assert advance and max(advance) > 1000, (tracks, p.state())
    assert any(path[-1][1] > 4300 for path in tracks.values()), tracks
    return dict(advance=max(advance))


def ride(p):
    p.wait_for('SET_OBJECTIVE_SHOW T2_TRIP_OBJ1', 5)
    if p.case == 'ford':
        return ford(p)
    if p.case == 'chasm':
        return chasm(p)
    if p.case == 'finish':
        return finish_trigger(p)
    if p.case == 'journey':
        return journey(p)
    if p.case in ('fleet', 'fleetresume'):
        return lineup(p)
    pilot = next((i for i in range(p.size) if p.seat(i)[0]), 0)
    scout = 1 - pilot
    fleet = {n: pos for n, (kind, pos) in p.actors(pilot).items() if kind == 53}
    print('fleet', fleet, flush=True)
    bike = min(fleet, key=lambda x: math.dist(fleet[x], (-5568, -22304, 1724)))
    if not p.seat(pilot)[0]:
        p.mount(pilot, bike)
    before = p.seat(pilot)[2]
    p.steer(pilot, '-5568 -20900 1732', .72)
    after = p.seat(pilot)[2]
    p.show('drive')
    assert p.seat(pilot)[0] == bike and math.dist(before, after) > 50, (before, after)
    p.position(scout, '-14432 -9232 1728 180')
    p.advance(.85)
    start = len(p.log())
    p.position(scout, '-15520 -8208 1512 270')
    p.wait_for('midgame executed|SET_CINEMATIC_SKIPSCRIPT.+midgame_skip', 5, start)
    p.wait_for('Campaign scene active', 5, start)
    if p.case == 'skip':
        p.vote_skip()
    p.wait_for('SET_OBJECTIVE_SHOW T2_TRIP_OBJ2', 15 if p.case == 'skip' else 68, start)
    p.idle(18)
    p.advance(.8)
    p.show('midpoint')
    assert not any(p.seat(i)[0] for i in range(p.size)), p.state()
    assert all(math.dist(p.seat(i)[2], (-18240, -5888, 1696)) < 200
               for i in range(p.size)), p.state()
    p.wait_for('notgoingback executed', 5, start)
    for i in range(p.size):
        abandoned = [pos for kind, pos in p.actors(i).values()
                     if kind == 18 and math.dist(pos, (-18448, -6162, 1696)) < 16]
        assert not abandoned, ('lingering stand-in', abandoned)
    # The scout can resume directly behind the pilot. Have the pilot
    # step aside so the scout can walk to the exit without pushing.
    x, y, z = p.seat(pilot)[2]
    sx, sy, _ = p.seat(scout)[2]
    if y > sy and abs(sx - x) < 40:
        p.steer(pilot, f'{x - 180} {y} {z + 24}', .38)
    p.steer(scout, '-18240 -4670 1716', 3.9)
    p.show('exit room')
    assert p.seat(scout)[2][1] > -5240, p.state()
    fleet = {n: pos for n, (kind, pos) in p.actors(scout).items() if kind == 53}
    print('new fleet', fleet, flush=True)
    available = [n for n, pos in fleet.items() if math.dist(pos, (-18230, -4980, 1700)) < 230]
    assert len(available) >= 2, fleet
    p.mount(scout, available[0])
    return dict(start_bike=bike, displacement=round(math.dist(before, after)), fresh_bikes=len(available))


def fields(p):
    p.wait_for('SET_OBJECTIVE_SHOW T2_ROGUE_OBJ2', 12)
    posts = (-864, -672, -1184)
    for i, x in enumerate(posts):
        p.position(i, f'{x-48} -1832 -142 60')
    p.advance(1.9, actions={i: f'gunshot 5 1 {x-2} -1752 -160' for i, x in enumerate(posts)})
    p.show('fire')
    p.advance(1.0)
    hits = re.findall(r'DEBUG: (field[123])\(\d+\): sound.+forcefield_off', p.log(), re.I)
    assert sorted(hits) == ['field1', 'field2', 'field3'], hits
    p.idle(22)
    p.position(2, '2800 2144 744 180')
    p.wait_for('findRacto executed', 6)
    p.wait_for('assassinDroidSpawn executed by NPC assassinDroidfr', 36)
    p.idle(37)
    p.advance(.75)
    guards = [pos for kind, pos in p.actors(0).values() if kind == 56]
    print('guards', guards, flush=True)
    assert len(guards) == 4, p.state()
    # The shield opens when a droid sees an enemy. Let the guards see
    # the whole party and use the disruptors in the mission loadout.
    for slot, x in enumerate((1760, 1900, 2040)):
        p.position(slot, f'{x} 1930 736 90')
    p.advance(.3)
    for slot in p.slots.values():
        assert p.weapons(slot)[1] & (1 << 6), p.state()
        p.command(slot, 'notarget')
    shielded = set()
    deadline = time.monotonic() + 48
    while time.monotonic() < deadline and 'preOutro executed' not in p.log():
        commands = {}
        for slot, origin in enumerate(p.origins):
            rows = p.clients[slot][2].request('arsenal').split()[3]
            targets = []
            for record in rows.split(';'):
                row = record.split(',')
                if row[0] != 'npc' or row[9] != '56' or int(row[14]) & 2:
                    continue
                pos = tuple(map(float, row[5:8]))
                bubble = bool(int(row[10]) & 4096)
                if bubble:
                    shielded.add(row[1])
                targets.append((bubble, math.dist(origin, pos), pos))
            if targets:
                bubble, distance, (x, y, z) = min(targets)
                advance = 72 if distance > 470 else 0
                fire = int(not bubble)
                commands[slot] = f'gunshot 6 {fire} {x} {y} {z+14} {advance} 0 0'
        p.advance(.12, actions=commands)
    p.wait_for('preOutro executed', 8)
    assert len(shielded) == 4, shielded
    assert p.log().count('(assassinDroidfr) by MOD_DISRUPTOR') == 4
    p.wait_for('Campaign exit \\+ingameMissionSelect', 109)
    return dict(fields=len(hits), assassins=len(guards))


def bombs(p):
    devices = ((1, 4608, -1824, 704), (4, 4789, 549, 640), (5, 4480, 2176, 800),
               (2, 192, 2560, 585), (3, 2560, 48, -2504), (6, 2560, 168, 208))
    for i, (device, x, y, z) in enumerate(devices, 1):
        p.wait_for(f'SET_OBJECTIVE_SHOW T2_WEDGE_OBJ{i}', 12)
        p.idle(22)
        slot = i % p.size
        # setviewpos has forward momentum. Hold USE while crossing the
        # one-shot volume, before the player can run past it.
        p.command(slot, f'setviewpos {x + 40} {y} {z + 32} 180')
        p.advance(.63, actions={slot: f'use {x} {y} {z + 8}'})
        signal = f'beacon1 executed by target_scriptrunner beacon{device}'
        if signal not in p.log():
            # A fast arrival can slide through a narrow volume before the
            # next use tick. Walk back to it and press USE on the ground.
            for _ in range(22):
                player = p.seat(slot)[2]
                if math.dist(player[:2], (x, y)) < 24:
                    break
                p.advance(.10, actions={slot: f'gunshot 3 0 {x} {y} {z+48} 55 0 0'})
            p.advance(.16)
            p.advance(.53, actions={slot: f'use {x} {y} {z+8}'})
        p.wait_for(signal, 6)
        p.wait_for(f'SET_OBJECTIVE_SUCCEEDED T2_WEDGE_OBJ{i}', 30)
        p.show('beacon ' + str(device))
    p.wait_for('SET_OBJECTIVE_SHOW T2_WEDGE_OBJ9', 18)
    p.idle()
    # Four people disarm the four different charges on the same input frame.
    start = len(p.log())
    ports = ((-1912, 2544, -144), (-1978, 508, -144), (70, -1544, -144), (2938, -1548, 144))
    # Landing on top of a bomb leaves the panel below Use range. Start
    # just above the floor and verify all four approaches before pressing.
    for i, (x, y, dx) in enumerate(ports):
        p.command(i, f'setviewpos {x+dx} {y} -100 {180 if dx > 0 else 0}')
    p.advance(.65)
    # The initial shove from setviewpos can stop short. Walk the remaining
    # distance before sending USE to every player on the same frame.
    for i, (x, y, dx) in enumerate(ports):
        for _ in range(4):
            px, py, pz = p.seat(i)[2]
            if math.dist((px, py), (x, y)) <= 64:
                break
            p.steer(i, f'{x} {y} -102', .16, 90)
        px, py, pz = p.seat(i)[2]
        assert -115 <= pz <= -109 and 25 <= math.dist((px, py), (x, y)) <= 64, p.state()
    aim = {i: f'{x} {y} -102' for i, (x, y, _) in enumerate(ports)}
    p.advance(.18, actions={i: 'look ' + point for i, point in aim.items()})
    p.advance(.08 if p.case == 'bombsave' else .52,
              actions={i: 'use ' + point for i, point in aim.items()})
    p.show('disarm')
    if p.case == 'bombsave':
        p.restore(1)
        text = p.log()[start:]
        saved = text.index('Campaign checkpoint saved 1,')
        assert 'T2_WEDGE_OBJ12' not in text[:saved]
        start += text.index('Campaign checkpoint restored 1,')
    p.wait_for('SET_OBJECTIVE_SHOW T2_WEDGE_OBJ8', 18, start)
    log = p.log()[start:]
    if p.case == 'bombsave':
        for objective in (12, 8):
            assert log.count(f'Campaign event SET_OBJECTIVE_SHOW T2_WEDGE_OBJ{objective}') == 1
        assert log.count('Campaign event SET_OBJECTIVE_SUCCEEDED T2_WEDGE_OBJ7') == 1
        return dict(beacons=len(devices), resumed=True)
    ticks = [int(t) for t in re.findall(r'(\d+) Script scripts/t2_wedge/bombdisarmed executed', log, re.I)]
    assert len(ticks) == 4 and all(b > a for a, b in zip(ticks, ticks[1:])), ticks
    for objective in (10, 11, 12, 8):
        assert log.count(f'Campaign event SET_OBJECTIVE_SHOW T2_WEDGE_OBJ{objective}') == 1
    assert log.count('Campaign event SET_OBJECTIVE_SUCCEEDED T2_WEDGE_OBJ7') == 1
    p.position(3, '6336 754 -104 270')
    p.steer(3, '6336 514 -96', .7)
    p.wait_for('Campaign exit \\+ingameMissionSelect', 45)
    return dict(beacons=len(devices), disarm_ticks=ticks)


ROUTES = dict(t2_dpred=rack, t2_trip=ride, t2_rogue=fields, t2_wedge=bombs)


def exercise(args, case):
    name, size = CASES[case]

    def prepare(mod):
        for src in args.package.glob('*.pk3'):
            try:
                (mod / src.name).hardlink_to(src.resolve())
            except OSError:
                shutil.copyfile(src, mod / src.name)
        writer = args.build / 'jar_mp_campaign_save_tests.exe'
        data = subprocess.check_output([str(writer.resolve()), '--mission', name], text=True)
        (mod / 'campaign').mkdir()
        expected = {'campaign/slot-0-a-commit.dat', 'campaign/slot-0-a.dat', 'campaign/slot-0.txt'}
        for line in data.splitlines():
            path, body = line.split()
            expected.remove(path)
            (mod / path).write_bytes(bytes.fromhex(body))
        assert not expected

    require_private_desktop()
    with scenario(args.game_data, args.build, args.results / case, name, prepare=prepare,
                  sv_maxclients=size, jar_sandbox=0, jar_campaign=1, jar_campaignHost=0,
                  jar_campaignParty='test', jar_campaignLoad=1, jar_campaignSlot=0,
                  cheats=case != 'journey', developer=1) as server:
        p = Party(server, case)
        for _ in range(size - int(case == 'late')):
            p.join()
        p.advance(8, 'Campaign scene active')
        if name in ('t2_dpred', 't2_wedge'):
            p.vote_skip()
            if name == 't2_wedge':
                p.advance(.75)
                p.vote_skip()
        p.idle(95)
        if case != 'journey':
            for i in p.slots.values():
                p.command(i, 'notarget')
        p.advance(.35)
        p.show('ready')
        result = ROUTES[name](p)
        text = p.log()
        assert 'Campaign failed' not in text and 'MOD_TELEFRAG' not in text
        assert min(p.frames) > 10
        return dict(case=case, frames=p.frames, **result)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('game-data', 'package', 'build', 'results'):
        parser.add_argument('--' + name, type=Path, required=True)
    parser.add_argument('--case', choices=tuple(CASES), nargs='+')
    args = parser.parse_args()
    args.results.mkdir(parents=True)
    reports = []
    for case in args.case or [c for c in CASES if c not in ('journey', 'chasm')]:
        result = exercise(args, case)
        reports.append(result)
        (args.results / 'result.json').write_text(json.dumps(reports, indent=2) + '\n')
        print(result, flush=True)


if __name__ == '__main__':
    ensure_test_desktop()
    main()
