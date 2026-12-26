"""Exercise the five tier-three encounters on an isolated MP dedicated server.

Load an isolated campaign slot, use devmap placement and god mode to reach and
survive the encounter, then operate each station or fight through usercmds.
The optional movement cases also ride the Byss gunroom lift and check remote
gun controls. No direct NPC placement, script commands or damage injection.
"""
import argparse
import json
import math
import re
import time
from pathlib import Path

from jar_test_desktop import ensure_test_desktop, require_private_desktop
from mp_campaign_play import Party, mission
from mp_network_smoke import send

IDLE = 'move 0 0 0'
SHOWN = 'Campaign event SET_OBJECTIVE_SHOW '
DONE = 'Campaign event SET_OBJECTIVE_SUCCEEDED '
RETURN = 'Campaign exit +ingameMissionSelect'
# Same maximum-effect seeds as the two-client jump and checkpoint cases.
MOVEMENT = {'t3_byss': '393216:6923:1', 't3_bounty': '393216:11995:1'}


class Crew(Party):
    def __init__(self, server, size, movement=None):
        self.movement = movement
        self.inputs = {}
        self.cover_ship = False
        self.trace = []
        super().__init__(server, size)

    def action(self, n):
        if self.cover_ship and n in (0, 3) and n not in self.inputs:
            here = self.locate(n)[:3]
            if n == 3 and here[2] > 270 and (
                    int(self.latest[0][4]) <= 0 or self.locate(0)[2] < 40):
                # A rocket can throw the defender into the trench below
                # the ship. Cross the west ramp from the sniper ledge.
                jump = 127 if here[1] > 750 else 0
                return f'gunshot 3 0 -3780 320 120 127 0 {jump}'
            targets = list(self.enemies(n, {52}, lambda x, y, z: True))
            if targets:
                target = min(targets, key=lambda item: math.dist(item[1], here))[1]
                x, y, z = target
                side = 0
                if n == 0 and -3850 < here[0] < -3500 and -610 < here[1] < -250:
                    side = 90 if int(self.latest[n][1]) // 430 % 2 else -90
                return f'gunshot 6 1 {x} {y} {z+12} 0 {side} 0'
        return self.inputs.get(n, super().action(n))

    def hold_all(self, commands, seconds):
        self.inputs = commands
        try:
            self.pump(seconds)
        finally:
            self.inputs = {}

    def note(self, event, **data):
        t = int(self.latest[0][1])
        self.trace.append(dict(t=t, event=event, **data))
        if event != 'tracking':
            print(t, event, data, flush=True)

    def locate(self, n=0):
        return tuple(map(float, self.latest[n][19].split(',')))

    def check_movement(self, stage, *, camera=False):
        if not self.movement:
            return
        gravity, speed = (800, 250) if camera else (600, 313)
        for n, client in enumerate(self.clients):
            assert client[2].request('campaignrules').split()[1] == self.movement
            row = client[2].request('campaignmove').split()
            assert len(row) == 15 and row[0] == 'campaignmove', (stage, row)
            assert tuple(map(int, row[3:6])) == (n, gravity, speed), (stage, row)
            assert camera or row[8] == '0', (stage, row)
        self.note(stage, gravity=gravity, speed=speed, players=len(self.clients))

    def place(self, n, x, y, z, yaw):
        send(self.clients[n], f'setviewpos {round(x)} {round(y)} {round(z)} {yaw}')

    def rows(self, n):
        return [s.split(',') for s in self.clients[n][2].request('arsenal').split()[3].split(';')]

    def start(self, cue):
        if 'STAMP' in cue:
            self.pump(10, 'Campaign scene active')
            self.vote_skip()
        self.pump(130, cue)
        self.pump(.65)
        self.note('intro', positions=[self.locate(n) for n in range(len(self.clients))],
                  loadout=self.lead[2].request('arsenal').split()[1:3])
        for client in self.clients:
            send(client, 'god')
        self.pump(.4)

    def enemies(self, slot, classes, area):
        for row in self.rows(slot):
            if row[0] != 'npc' or int(row[9]) not in classes or int(row[14]) & (2 | 256):
                continue
            point = tuple(map(float, row[5:8]))
            if area(*point):
                yield int(row[1]), point

    def battle(self, classes, area, goal, seconds=50, *, hangar=False, confirm=None):
        def complete():
            log = self.log()
            return goal in log and (confirm is None or confirm(log))

        end = time.monotonic() + seconds
        seen = set()
        attacks = [0] * len(self.clients)
        last = 0
        while time.monotonic() < end and not complete():
            commands = {}
            for n in range(len(self.clients)):
                if int(self.latest[n][4]) <= 0:
                    continue
                here = self.locate(n)[:3]
                targets = list(self.enemies(n, classes, area))
                if not targets:
                    continue
                key, pos = min(targets, key=lambda r: math.dist(r[1], here))
                seen.add(key)
                x, y, z = pos
                distance = math.dist(here, pos)
                up = 127 if z - here[2] > 48 and distance < 200 else 0
                step = 127 if distance > 49 else 0
                if hangar and distance > 100:
                    # A straight saber charge can end under a balcony or
                    # against a crate. Strafe for a firing angle and keep
                    # some distance from the elevated squad.
                    side = 100 if (attacks[n] // 12 + n) % 2 else -100
                    gap = math.hypot(x-here[0], y-here[1])
                    step = -80 if gap < 160 else 100 if gap > 360 else 0
                    commands[n] = f'gunshot 6 1 {x} {y} {z+12} {step} {side} 0'
                elif classes == {52} and distance > 130:
                    # Dodge the hunter's rockets while firing. Keep a
                    # shooter on the upper ledge if the target drops.
                    side = (82 if (attacks[n] // 5) % 2 else -82) if self.allow_down and here[2] < 600 else 0
                    commands[n] = f'gunshot 6 1 {x} {y} {z+14} 0 {side} 0'
                else:
                    commands[n] = f'gunshot 3 1 {x} {y} {z + 12} {step} 0 {up}'
                attacks[n] += 1
            if time.monotonic() - last > .6:
                self.note('tracking', players=[self.locate(n) for n in range(len(self.clients))],
                          commands=commands, targets=sorted(seen))
                last = time.monotonic()
            self.hold_all(commands, .14)
        self.note('combat', enemies=sorted(seen), attacks=attacks)
        assert complete(), (goal, self.trace[-3:])
        assert seen and sum(attacks)
        return sorted(seen)

    def detonate(self, coords):
        # TeleportPlayer gives a forward shove. Arm as each player moves
        # through the button volume before that momentum carries them past.
        for n, (x, y, z) in enumerate(coords):
            self.place(n, x - 30, y, z + 35, 0)
        self.pump(.042)
        self.note('stations', locations=[self.locate(n) for n in range(len(coords))])
        actions = {n: f'use {x+4} {y} {z+12}' for n, (x, y, z) in enumerate(coords)}
        self.hold_all(actions, .34)
        self.pump(.12)


def hevil(p):
    p.start(SHOWN + 'T3_HEVIL_OBJ1')
    p.place(0, 512, 640, 2490, 0)
    p.pump(10, SHOWN + 'T3_HEVIL_OBJ2')
    assert DONE + 'T3_HEVIL_OBJ1' in p.log()
    coords = [(714, -304, 2432), (714, -720, 2432), (302, -716, 2432), (298, -304, 2432)]
    n = len(p.clients)
    finish = 'Script scripts/t3_hevil/finishObjective1 executed'
    for first in range(0, len(coords), n):
        assert finish not in p.log()
        p.detonate(coords[first:first + n])
    p.pump(12, finish)
    p.pump(25, re.escape(RETURN))
    assert p.log().count(finish) == 1
    assert p.log().count(DONE + 'T3_HEVIL_OBJ1') == 1
    assert p.log().count(DONE + 'T3_HEVIL_OBJ2') == 1
    return dict(planted=len(coords), exit=RETURN)


def bounty(p):
    p.start('Campaign scene idle')
    p.check_movement('on deck')
    assert SHOWN + 'T3_BOUNTY_OBJ3' in p.log()
    coords = [(512, 1900, 336), (1448, 620, 1), (-504, -3232, 112),
              (-9736, -1552, 0), (-7872, -468, -288), (-7764, 1576, 0)]
    crew = len(p.clients)
    # After loading, normal map rules apply. One player must enter the
    # ship volume, two must arm the last caches and a fourth needs a
    # sightline to the high ledge even if the boss stays behind cover.
    remaining = {
        # A defender can be knocked below the ship by a rocket. Exercise
        # both the normal position and a checkpoint in that trench.
        0: (-3029, -546, -117, 90) if p.lower_deck else (-3712, -540, 90, 90),
        1: (-7872, -596, -253, 90),
        2: (-7764, 1448, 35, 90),
        3: (-2980, 787, 875, 90),
    }
    for i in range(0, len(coords), crew):
        group = coords[i:i + crew]
        p.detonate(group)
        for n in range(len(group)):
            p.pump(4, f'target_scriptrunner bomb{i + n + 2} used by ')
            if crew == 4 and i == 0:
                p.place(n, *remaining[n])
            elif i == 0 and n < 2:
                # A reduced crew resumes here to verify running timers.
                # Wait at the next controls, out of the hunter's line of
                # fire, instead of standing idle in the open hangar.
                p.place(n, *remaining[n + 1])
            else:
                p.place(n, -3450 + n * 72, -865, 95, 45)
        if i == 0:
            if crew == 4:
                p.pump(.75)
                p.note('standby', locations=[p.locate(n) for n in remaining])
            send(p.lead, 'campaign jar_campaign_save 1')
            p.pump(4, 'Campaign checkpoint saved 1')
            assert not re.search(r'bomb\d\(\d+\): use\( "bomb\d_exp"', p.log())
            if crew == 4:
                for n in remaining:
                    p.place(n, -3450 + n * 72, -865, 95, 45)
        p.pump(6.3)
        p.note('caches', triggered=re.findall(r'bomb(\d)\(\d+\): use\( "(bomb\d_exp)"', p.log(), re.I),
               objectives=re.findall(SHOWN + r'T3_BOUNTY_OBJ(\d+)', p.log()))
    p.pump(10, SHOWN + 'T3_BOUNTY_OBJ2')
    assert DONE + 'T3_BOUNTY_OBJ1' in p.log()
    for i in range(2, 8):
        for event in (rf'use\( "bomb{i}_exp"', rf'remove\("cache{i}"', rf'use\( "bomb{i}_clip"'):
            assert len(re.findall(rf'bomb{i}\(\d+\): {event}', p.log(), re.I)) == 1, (i, event)
    for i in (3, 4, 5, 6, 7, 8, 2):
        assert p.log().count(SHOWN + f'T3_BOUNTY_OBJ{i}') == 1, i
    # The order can differ from entity slot and charge number. Match the
    # objective ordinal to its authored runner on both sides of the reload.
    ordinal = r'bomb(\d)\(\d+\): set\( "SET_OBJECTIVE_SHOW", "T3_BOUNTY_OBJ(\d+)"'
    by_runner = dict(re.findall(ordinal, p.log()))
    assert set(by_runner.values()) == set('456782') and len(by_runner) == 6
    p.place(0, -3296, -192, 136, 90)
    p.pump(9, SHOWN + 'T3_BOUNTY_OBJ9')
    p.pump(10, r'SET_DEATHSCRIPT.*t3_bounty/pre_Outro')
    p.pump(.5)
    # Reach the upper sniping ledge. Shooting from under the overhang
    # cannot hit the bounty hunter if he takes cover at the back.
    for n in range(len(p.clients)):
        p.place(n, -3288 + n*85, 787, 875, 90)
    p.pump(.45)
    fought = p.battle({52}, lambda x, y, z: True, 'Script scripts/t3_bounty/outro executed')
    p.pump(65, DONE + 'T3_BOUNTY_OBJ9')
    # Check reduced-party recovery with two or three players. Keep the
    # fourth player for the rematch so both ship objectives are covered.
    if 1 < crew < 4:
        send(p.clients.pop(), 'disconnect')
        p.pump(.24)
    size = len(p.clients)
    p.note('restore countdown', before=crew, after=size)
    p.offset += len(p.log())
    send(p.lead, 'campaign jar_campaign_load 1')
    p.pump(32, f'Campaign checkpoint restored 1, {size} returning, {size} players, leader 0')
    p.pump(8, SHOWN + f'T3_BOUNTY_OBJ{3 + crew}')
    p.pump(.7)
    p.check_movement('restored countdown')
    assert not re.search('MOD_TELEFRAG|Campaign failed', p.log())
    for i in range(2, 2+crew):
        assert len(re.findall(rf'bomb{i}\(\d+\): use\( "bomb{i}_exp"', p.log(), re.I)) == 1, i
        assert len(re.findall(rf'bomb{i}\(\d+\): remove\("cache{i}"', p.log(), re.I)) == 1, i
        assert p.log().count(SHOWN + f'T3_BOUNTY_OBJ{i+2}') == 1
    assert DONE + 'T3_BOUNTY_OBJ1' not in p.log()
    restored = dict(re.findall(ordinal, p.log()))
    assert restored == {str(i): by_runner[str(i)] for i in range(2, 2 + crew)}
    p.note('restored ordinals', assignments=restored)
    result = dict(caches=6, boss=fought, activeTimers=crew, returning=size)
    if crew == 4:
        p.note('loaded operators', locations=[p.locate(n) for n in remaining])
        if p.lower_deck:
            assert p.locate(0)[2] < 40 and p.locate(3)[2] > 270
        # This is a normal, vulnerable party after loading. A surviving
        # operator can win while a teammate is waiting for a revival.
        p.allow_down = True
        # The hunter can pick off an idle defender before the timers
        # expire. Cover the operators while they arm the last pair.
        p.cover_ship = True
        controls = {n: f'use {x} {y} {z+12}' for n, (x,y,z) in enumerate(coords[4:], 1)}
        p.pump(1.1)
        approach = {n: f'gunshot 3 0 {x} {y} {z + 20} 127 0 0'
                    for n, (x, y, z) in enumerate(coords[4:], 1)}
        p.hold_all(approach, .2)
        p.note('arm last pair', locations=[p.locate(n) for n in (1, 2)])
        p.hold_all(controls, 1.2)
        p.note('used last pair', locations=[p.locate(n) for n in (1, 2)])
        p.pump(8, SHOWN + 'T3_BOUNTY_OBJ2')
        assert DONE + 'T3_BOUNTY_OBJ1' in p.log()
        for i in (6, 7):
            assert len(re.findall(rf'bomb{i}\(\d+\): use\( "bomb{i}_exp"', p.log(), re.I)) == 1
        # The hunter can knock the operator outside the volume before
        # the countdown ends. Run back in or wait for a regroup.
        limit = time.monotonic() + 36
        while SHOWN + 'T3_BOUNTY_OBJ9' not in p.log() and time.monotonic() < limit:
            commands = {}
            for slot in (0, 3):
                if int(p.latest[slot][4]) > 0:
                    x, y, z = p.locate(slot)[:3]
                    if z < 40:
                        # The ship trigger starts at z=64. Climb the ramp
                        # at the west end before turning toward the ship.
                        commands[slot] = f'gunshot 3 0 -3730 {y} 72 127 0 0'
                    elif z < 270 and (x < -3830 or x > -2540 or y < -580 or y > 500):
                        commands[slot] = 'gunshot 3 0 -3420 -280 100 127 0 0'
            p.hold_all(commands, .15)
        p.cover_ship = False
        p.note('ship defense', locations=[p.locate(n) for n in remaining],
               health=[int(p.latest[n][4]) for n in remaining])
        assert SHOWN + 'T3_BOUNTY_OBJ9' in p.log()
        p.pump(10, r'SET_DEATHSCRIPT.*t3_bounty/pre_Outro')
        # The final runner locks both entrances. The cache operators
        # must arrive beside a defender without moving the ledge guard.
        p.pump(5, 'Campaign ship regroup player 2 with ')
        p.pump(.3)
        p.note('restored finale', locations=[p.locate(n) for n in remaining])
        for n in (1, 2):
            assert p.log().count(f'Campaign ship regroup player {n} with ') == 1
            assert -4368 < p.locate(n)[0] < -2072
        assert not re.search('Campaign ship regroup player [03] with ', p.log())
        # The hunter may take cover and both defenders may need to
        # regroup. Give the returning players time to rejoin the fight.
        rematch = p.battle({52}, lambda x, y, z: True, 'Script scripts/t3_bounty/outro executed', seconds=110)
        p.pump(65, DONE + 'T3_BOUNTY_OBJ9')
        p.pump(18, re.escape(RETURN))
        assert not re.search('MOD_TELEFRAG|Campaign failed', p.log())
        assert any(int(p.latest[n][4]) > 0 for n in range(crew))
        result.update(restoredBoss=rematch, exit=RETURN)
    return result


def rift(p):
    p.start(SHOWN + 'T3_RIFT_OBJ1')
    p.place(0, 2412, -2176, -2712, 90)
    p.pump(1.5)
    for n in range(len(p.clients)):
        p.place(n, 2400 + n * 55, -352, -2150, 90)
    p.pump(8, SHOWN + 'T3_RIFT_OBJ2')
    p.pump(1)
    # Only the staff wielder (b3) triggers the objective. If that guard
    # falls first, let the players finish fighting the other two.
    def guards_defeated(log):
        kills = re.findall(r'Kill: .* killed reborn_\w+ \((b[123])\) by MOD_SABER', log)
        return set(kills) == {'b1', 'b2', 'b3'}

    enemies = p.battle({37}, lambda x, y, z: 1750 < x < 3100 and -400 < y < 3000,
                       DONE + 'T3_RIFT_OBJ2', confirm=guards_defeated)
    assert DONE + 'T3_RIFT_OBJ1' in p.log() and len(enemies) >= 3
    # Activate the plates from opposite sides, each through a different player.
    for i, (x, eye, plate) in enumerate(((2256, 2176, 2146), (2544, 2624, 2654))):
        n = i % len(p.clients)
        p.place(n, x, 2586, -2072, 90)
        p.pump(.6)
        p.note('plate', player=n, point=p.locate(n))
        action = 'forcesight' if n == i else 'look'
        p.hold_all({n: f'{action} {eye} 2728 -2008'}, .14)
        p.hold_all({n: f'look {eye} 2728 -2008'}, .65)
        p.hold_all({n: f'forcepush {plate} 2728 -2036'}, .35)
        p.pump(1.05)
    p.place(0, 2400, 870, -2104, 270)
    p.pump(20, SHOWN + 'T3_RIFT_OBJ3')
    p.pump(30, r'use\( "quake"')
    p.place(0, 2400, 612, -2112, 270)
    p.pump(.48)
    p.hold('gunshot 3 0 2400 -1000 -2112 127 0 0', .84)
    p.note('escape gate', point=p.locate())
    p.pump(.42)
    p.place(0, 2400, -2550, -2130, 270)
    p.hold('gunshot 3 0 2400 -3100 -2100 127 0 0', .58)
    p.pump(25, re.escape(RETURN))
    return dict(guards=enemies, switches=2, exit=RETURN)


# Each entry pairs the interior control volume with its exterior gun and yaw.
SEATS = (
    ((896, 1488, 2482), (896, 1584, 2497), 90),
    ((1344, 1216, 2156), (1456, 1216, 2093), 0),
    ((450, 1216, 2156), (336, 1216, 2093), 180),
    ((1344, 320, 2156), (1456, 320, 2093), 0),
)


def normal(v):
    return (v + 180) % 360 - 180


def eye_target(xyz, pitch, yaw):
    pitch = math.radians(pitch)
    yaw = math.radians(yaw)
    x, y, z, h = xyz
    x += math.cos(yaw) * math.cos(pitch) * 100
    y += math.sin(yaw) * math.cos(pitch) * 100
    z += h - math.sin(pitch) * 100
    return f'{x} {y} {z}'


def aim_panel(p, n, panel, targets, history):
    now = int(p.latest[n][1])
    _, center, heading = SEATS[n]
    assert int(panel[16]) == int(p.latest[n][2]), ('camera owner', n, panel)
    assert math.dist(center, tuple(map(float, panel[8:11]))) <= 30, (center, panel)
    pitch, yaw = map(float, panel[11:13])
    assert abs(normal(yaw-heading)) <= 60.1 and abs(normal(pitch)) <= 45.1
    options = []
    for tie in targets:
        number = int(tie[1])
        point = tuple(map(float, tie[5:8]))
        when, previous = history.get(number, (now, point))
        if when != now:
            lead = math.dist(center, point) / 20000 + .01
            if math.dist(point, previous) < (now - when) * 2.6:
                ahead = [a + (a-b) * 1000 * lead / (now-when) for a, b in zip(point, previous)]
            else:
                ahead = point
        else:
            ahead = point
        history[number] = now, point
        dx, dy, dz = (a - b for a, b in zip(ahead, center))
        bearing = math.degrees(math.atan2(dy, dx))
        elevation = -math.degrees(math.atan2(dz, math.hypot(dx, dy)))
        if abs(normal(bearing-heading)) > 60 or abs(elevation) > 45:
            continue
        options.append((math.dist(center, ahead), number, normal(elevation-pitch), normal(bearing-yaw)))
    if not options:
        return IDLE, None
    _, target, dp, dy = min(options)
    # The server preserves body view on a remote panel. Encode the same mouse
    # deltas a client would send, using the panel angles from that client's PVS.
    total_pitch = max(-80, min(80, normal(float(p.latest[n][6])) + dp))
    total_yaw = float(p.latest[n][8]) + dy
    eye = eye_target(p.locate(n), total_pitch, total_yaw)
    return f'gunshot 3 1 {eye}', target


def gunroom_lift(p):
    # Board the two sides of the unmodified retail platform. The lower
    # trigger starts the 216-unit ascent after a 2.2 s boarding delay.
    for n, x in enumerate((482, 542)):
        p.place(n, x, -212, 2238, 90)
    p.pump(.8)
    start = [p.locate(n)[2] for n in (0, 1)]
    p.note('boarded lift', positions=[p.locate(n) for n in (0, 1)])
    assert all(abs(z - 2232) < 6 for z in start), start
    p.check_movement('lift ready')
    # Observe both riders on the same round trip without replacing a
    # missed ride with a teleport. The upper stop lasts only one second.
    at_top = False
    end = time.monotonic() + 10
    while time.monotonic() < end:
        p.pump(.14)
        rise = [p.locate(n)[2] - start[n] for n in (0, 1)]
        p.note('tracking', lift=rise)
        if not at_top and all(abs(d - 216) < 4 for d in rise):
            at_top = True
            p.check_movement('lift top')
        elif at_top and all(abs(d) < 4 for d in rise):
            p.check_movement('lift return')
            assert 'Script scripts/t3_byss/gunroom_elevator1_up executed' in p.log()
            return
    raise AssertionError(('gunroom lift', at_top, p.trace[-3:]))


def turrets(p):
    seats = SEATS[:len(p.clients)]
    for n, (seat, _, yaw) in enumerate(seats):
        x, y, z = seat
        p.place(n, x - 24*math.cos(math.radians(yaw)), y - 24*math.sin(math.radians(yaw)), z, yaw)
    p.pump(.05)
    p.note('panel seats', views=[p.locate(n) for n in range(len(seats))])
    p.hold_all({n: 'use ' + eye_target(p.locate(n), 0, yaw)
                for n, (_, _, yaw) in enumerate(seats)}, .23)
    p.pump(.5)
    p.check_movement('turret control', camera=True)
    panels, aimed, seen = {}, set(), set()
    histories = [{} for _ in seats]
    end = time.monotonic() + 68
    next_log = 0
    while time.monotonic() < end and DONE + 'T3_BYSS_OBJ2' not in p.log():
        assert 'Script scripts/t3_byss/hahayoulose' not in p.log()
        commands = {}
        tracking = []
        for n in range(len(seats)):
            rows = p.rows(n)
            views = [s for s in rows if s[0] == 'panel']
            targets = [s for s in rows if s[0] == 'tie']
            assert len(views) == 1, ('panel missing', n, p.locate(n), views)
            view = views[0]
            panels[n] = int(view[14])
            seen.update(int(t[1]) for t in targets)
            commands[n], target = aim_panel(p, n, view, targets, histories[n])
            if target is not None:
                aimed.add(target)
            tracking.append(dict(angles=view[11:13], gun=panels[n], health=view[15], firing=target,
                                 visible=[t[1] for t in targets]))
        if time.monotonic() >= next_log:
            p.note('tracking', guns=tracking)
            next_log = time.monotonic()+.38
        p.hold_all(commands, .051)
    p.note('panel combat', guns=panels, aimed=sorted(aimed), visible=sorted(seen))
    assert len(set(panels.values())) == len(seats)
    assert DONE + 'T3_BYSS_OBJ2' in p.log() and len(aimed) >= 6, p.trace[-3:]
    p.hold_all({n: 'move -127 0 0' for n in range(len(seats))}, .18)
    p.pump(.45)
    assert all(not any(s[0] == 'panel' for s in p.rows(n)) for n in range(len(seats)))
    p.check_movement('left turrets')
    return sorted(aimed)


def byss(p):
    p.start(SHOWN + 'T3_BYSS_OBJ1')
    if p.movement:
        p.pump(60, 'Campaign scene idle')
        gunroom_lift(p)
    p.place(0, 673, 3256, 314, 0)
    p.pump(.08)
    p.hold('use 747 3256 300', .3)
    p.pump(27, DONE + 'T3_BYSS_OBJ1')
    p.place(0, -164, 1988, 330, 90)
    p.pump(12, SHOWN + 'T3_BYSS_OBJ2')
    shot = turrets(p)
    p.pump(25, SHOWN + 'T3_BYSS_OBJ3')
    p.place(0, 1360, -512, 320, 90)
    p.pump(8, 'Script scripts/t3_byss/kyle_battle')
    p.pump(1)
    p.place(0, 1056, -456, 324, 180)
    p.pump(5, 'Script scripts/t3_byss/no_invincible')
    p.pump(.75)
    # Start on the open side of the hangar so even a solo player can
    # approach the officer from the aisle around the cargo.
    for n, spot in enumerate([(1280, 256, 32, 0), (256, 256, 32, 180),
                              (660, 220, 42, 90), (308, -145, 32, 180)][:len(p.clients)]):
        p.place(n, *spot)
    p.pump(.45)
    defeated = p.battle({14, 44}, lambda x, y, z: -160 < x < 1620 and -330 < y < 550 and z < 400,
                        'set( "SET_VIDEO_PLAY", "ja08"', hangar=True)
    kills = re.findall(r'Kill: .* killed \S+ \(((?:st|imp)_battle_\d+)\) by (\S+)', p.log())
    assert {name for name, _ in kills} == {'imp_battle_1', *(f'st_battle_{i}' for i in range(1, 7))}
    assert all(cause != 'MOD_TELEFRAG' for _, cause in kills)
    return dict(ties=shot, hangar=defeated, kills=kills)


def stamp(p):
    p.start(SHOWN + 'T3_STAMP_OBJ2')
    p.pump(12, r'beast\(.*SET_LOCKED_ENEMY", "false"')
    trace = []
    def observe():
        beast = next((row for n in range(len(p.clients)) for row in p.rows(n)
                      if row[0] == 'npc' and int(row[9]) == 54 and not (int(row[14]) & 256)), None)
        point = tuple(map(float, beast[5:8])) if beast else None
        p.note('tracking', beast=point, pose=beast[12:15] if beast else None,
               positions=[p.locate(n) for n in range(len(p.clients))])
        if point:
            trace.append(point)
        return point

    def lead(x, y, z=118, timeout=25, distance=650):
        for n in range(len(p.clients)):
            p.place(n, x - (n % 2) * 46, y + (n // 2) * 46, z, 180)
        end = time.monotonic() + timeout
        p.pump(.55)
        while time.monotonic() < end:
            point = observe()
            if point and math.dist((x, y), point[:2]) < distance:
                return
            commands = {}
            if point:
                u, v, w = point
                commands[0] = f'gunshot 4 1 {u} {v} {w+125}'
                # Clear ambushers drawn into the chase.
                for n in range(1, len(p.clients)):
                    nearby = list(p.enemies(n, {37}, lambda a,b,c: math.dist((a,b,c), point)<450))
                    if nearby:
                        _, (a,b,c) = min(nearby, key=lambda r: math.dist(r[1], point))
                        commands[n] = f'gunshot 6 1 {a} {b} {c+18}'
            p.hold_all(commands, .5)
        raise AssertionError(('beast stalled', (x,y), p.trace[-3:]))

    def press_crane(number, variant=''):
        # A player who just fired, staggered or switched weapons cannot Use
        # yet. Keep aiming and pressing until the server acknowledges the panel.
        start = len(p.log())
        cue = f'Script scripts/t3_stamp/end_crane_{number}{variant} executed'
        spot, target = {
            1: ((-4306, -3648, 98, 0), '-4266 -3648 94'),
            2: ((-7168, -4078, 98, 270), '-7168 -4118 94'),
            3: ((-8112, -3360, 474, 90), '-8042 -3152 470'),
        }[number]
        p.place(0, *spot)
        p.pump(.33)
        # The setviewpos impulse sometimes stops just short of the high
        # panel. Walk the final few steps before reaching for the switch.
        x, y, z = map(int, target.split())
        if number == 3:
            # A Reborn steps out directly in front of the third switch.
            # Fight from the walkway rather than placing a client on him.
            p.hold('gunshot 3 1 -8110 -3152 483 48 0 0', 2.6)
            p.pump(.35)
            p.note('walk', point=p.locate())
            p.hold('gunshot 3 1 -8056 -3152 483 48 0 0', 4.2)
            p.pump(1.1)
            p.note('approach', point=p.locate(),
                   actors=[r for r in p.rows(0) if r[0] == 'npc' and
                           math.dist(tuple(map(float,r[5:8])), (x, y, z)) < 120])
        for _ in range(18):
            if math.dist(p.locate()[:2], (x, y)) <= 40:
                break
            p.hold(f'gunshot 3 0 {x} {y} {z + 24} 48 0 0', .09)
        p.pump(.14)
        for _ in range(16):
            p.hold('use ' + target, .24)
            if cue in p.log()[start:]:
                p.note('crane', number=number, variant=variant, point=p.locate())
                return
        raise AssertionError((cue, p.locate(), p.log()[-300:]))

    p.note('mutant', spawn=observe())
    for point in [(740,-370), (730,-1370), (760,-2420), (745,-3400), (-232,-3450),
                  (-1008,-3336), (-1824,-3478), (-2900,-3412), (-3530,-3338),
                  (-3600,-2360), (-3704,-1380), (-3592,-284), (-3624,740),
                  (-3824,1080), (-4572,1090), (-4652,250), (-4652,-800),
                  (-4652,-1980), (-4668,-3312)]:
        lead(*point)
    press_crane(1)
    p.pump(22, r'switch1.*camera\( DISABLE')
    p.pump(40, r'switch2.*SET_USESCRIPT.*t3_stamp/end_crane_2')
    for point in [(-5420,-3620), (-6510,-3620), (-7140,-3700)]:
        lead(*point)
    press_crane(2)
    p.pump(32, SHOWN + 'T3_STAMP_OBJ4')
    if p.retry_trap:
        press_crane(3)
        p.pump(8, r'signal\( "missed_him"')
        p.pump(12, SHOWN + 'T3_STAMP_OBJ3')
        assert 'signal( "got_him"' not in p.log()
        p.pump(52, r'switch2.*SET_USESCRIPT.*t3_stamp/end_crane_2_no_cam')
        p.note('resetting trap', position=p.locate())
        saved = p.offset
        p.offset += len(p.log())
        try:
            press_crane(2, '_no_cam')
            p.pump(8, 'Script scripts/t3_stamp/end_crane_2_no_cam executed')
            p.pump(22, r'switch3.*SET_USESCRIPT.*t3_stamp/end_crane_3')
        finally:
            p.offset = saved
    lead(-7632, -2600, 315, 22, 220)
    press_crane(3)
    p.pump(8, r'signal\( "got_him"')
    p.pump(40, re.escape(RETURN))
    log = p.log()
    assert 'MOD_TELEFRAG' not in log
    for i in (1, 2, 3):
        assert log.count(f'Script scripts/t3_stamp/end_crane_{i} executed') == 1 + int(i == 3 and p.retry_trap)
    assert re.search(r'fake_player\(\d+\): set\( "SET_WATCHTARGET", "beast"', log)
    assert any(y < -3200 and x > -1000 for x, y, _ in trace)
    assert any(y > 700 and x < -3350 for x, y, _ in trace)
    assert any(y < -3200 and x < -4500 for x, y, _ in trace)
    assert -7872 < trace[-1][0] < -7360 and -3488 < trace[-1][1] < 512
    return dict(samples=len(trace), retry=p.retry_trap, start=trace[0], end=trace[-1], exit=RETURN)


MAPS = {'t3_hevil': hevil, 't3_bounty': bounty, 't3_byss': byss, 't3_rift': rift, 't3_stamp': stamp}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('game-data', 'build', 'package', 'results'):
        parser.add_argument('--' + name, type=Path, required=True)
    parser.add_argument('--players', type=int, choices=range(1, 5), default=2)
    parser.add_argument('--maps', nargs='+', choices=tuple(MAPS))
    parser.add_argument('--movement', action='store_true',
                        help='Use maximum seeded movement on retail Byss and Ord Mantell')
    parser.add_argument('--retry-trap', action='store_true', help='Miss and reset the conveyor trap first')
    parser.add_argument('--lower-deck', action='store_true',
                        help='Resume the four-player bounty defense with a defender below the ship')
    args = parser.parse_args()
    if not args.maps:
        args.maps = list(MOVEMENT if args.movement else MAPS)
    if args.movement and (args.players < 2 or not set(args.maps) <= MOVEMENT.keys()):
        parser.error('--movement requires two to four players on t3_byss or t3_bounty')
    if args.lower_deck and (args.players != 4 or 't3_bounty' not in args.maps):
        parser.error('--lower-deck requires four players and t3_bounty')
    args.results.mkdir(parents=True, exist_ok=True)
    summary = {}
    for name in args.maps:
        print('Mission', name, flush=True)
        movement = MOVEMENT[name] if args.movement else None
        with mission(args, name, remix=movement) as server:
            party = Crew(server, args.players, movement)
            party.retry_trap = args.retry_trap
            party.lower_deck = args.lower_deck
            try:
                outcome = MAPS[name](party)
                summary[name] = dict(snapshots=party.frames, **outcome)
                assert all(n > 0 for n in party.frames)
                print(summary[name], flush=True)
            finally:
                text = json.dumps(party.trace, indent=2) + '\n'
                (args.results/name/'trace.json').write_text(text, encoding='utf-8')
        (args.results/'result.json').write_text(json.dumps(summary, indent=2) + '\n', encoding='utf-8')


if __name__ == '__main__':
    ensure_test_desktop()
    require_private_desktop()
    main()
