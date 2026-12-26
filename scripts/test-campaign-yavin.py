"""Walk the retail Yavin campaign on an isolated, muted loopback server.

Requires the shipped MP game, a matching native transport probe, and the
player's retail assets. A fresh home is used for the entire party. Nothing
imports a save, edits the world, advances an objective or skips a scene.
"""
import argparse
import json
import math
import re
import select
import shutil
import time
from collections import Counter
from dataclasses import dataclass
from pathlib import Path

from jar_test_desktop import ensure_test_desktop, require_private_desktop
from mp_campaign_rules import party_items, remix_setting
from mp_network_smoke import OOB, send
from mp_scenario_server import PROTOCOL, scenario

IDLE = 'move 0 0 0'
SABER = 3
HOWLER, CULTIST, REMOTE, TROOPER, SABER_DROID = 13, 37, 39, 44, 59


@dataclass
class Pose:
    time: int
    hp: int
    pos: tuple
    eye: float
    yaw: float


class Party:
    def __init__(self, server, size):
        self.server = server
        self.clients = []
        self.started = time.monotonic()
        self.command = [IDLE] * size
        self.sent = [0] * size
        self.entering = set()
        self.pose = [None] * size
        self.maps = [['yavin1'] for _ in range(size)]
        self.frames = [Counter() for _ in range(size)]
        self.milestones = []
        self.log = ''
        self.offset = 0

    def connect(self):
        for player in range(len(self.pose)):
            client = self.server.join(f'Student{player}')
            self.clients.append(client)
            client[2].request('watchlife')
            client[2].request('arsenal')
            self.pump(.3)
        self.until(lambda: all(self.pose), 30, 'initial player snapshots')

    def mark(self, event):
        actors = [[p.hp, *map(round, p.pos)] for p in self.pose if p]
        elapsed = round(time.monotonic() - self.started, 2)
        self.milestones.append(dict(event=event, elapsed=elapsed, hp_xyz=actors))
        print(elapsed, event, actors, flush=True)

    def read_log(self):
        with (self.server.mod / 'qconsole.log').open('rb') as f:
            f.seek(self.offset)
            data = f.read()
        self.offset += len(data)
        self.log += data.decode(errors='replace')
        if 'Campaign failed ' in self.log:
            raise AssertionError('The campaign failed. See qconsole.log.')
        return self.log

    def receive(self, n):
        client = self.clients[n]
        packet = client[1].recv(65535)
        if packet.startswith(OOB):
            return
        fields = client[2].request('read ' + packet.hex()).split()
        if not fields:
            return
        if fields[0] == 'gamestate':
            if self.maps[n][-1] != fields[1]:
                self.maps[n].append(fields[1])
                self.pose[n] = None
            self.entering.add(n)
            send(client, 'enter')
        elif fields[0] == 'snapshot':
            self.entering.discard(n)
            x, y, z, eye = map(float, fields[19].split(','))
            self.pose[n] = Pose(int(fields[1]), int(fields[4]), (x, y, z), eye, float(fields[8]))
            self.frames[n][self.maps[n][-1]] += 1
        elif fields[0] == 'disconnect':
            raise AssertionError((n, fields))

    def pump(self, seconds, stop=None):
        end = time.monotonic() + seconds
        sockets = {client[1]: n for n, client in enumerate(self.clients)}
        while time.monotonic() < end:
            if self.server.proc.poll() is not None:
                raise AssertionError(('server exited', self.server.proc.returncode))
            if stop and stop():
                return True
            now = time.monotonic()
            for n, client in enumerate(self.clients):
                if now - self.sent[n] >= .022:
                    send(client, 'enter' if n in self.entering else self.command[n])
                    self.sent[n] = now
            for sock in select.select(list(sockets), [], [], .008)[0]:
                self.receive(sockets[sock])
        return False

    def until(self, predicate, timeout, context):
        if not self.pump(timeout, predicate) and not predicate():
            raise AssertionError((context, self.maps, self.pose))

    def event(self, pattern, timeout=30):
        regex = re.compile(pattern, re.IGNORECASE)
        check_at = 0

        def seen():
            nonlocal check_at
            if time.monotonic() < check_at:
                return False
            check_at = time.monotonic() + .12
            return regex.search(self.read_log())

        self.until(seen, timeout, pattern)
        self.mark(pattern)

    def map_ready(self, name, timeout):
        self.event('Campaign ready ' + name + ',', timeout)
        self.until(lambda: all(c[name] >= 4 for c in self.frames), 45, 'party entering ' + name)

    # Move durations use server simulation time, even on a busy build host.
    def action(self, n, command, seconds):
        until = self.pose[n].time + round(seconds * 1000)
        self.command[n] = command
        try:
            self.until(lambda: self.pose[n] and self.pose[n].time >= until,
                       seconds + 45, (n, command))
        finally:
            self.command[n] = IDLE

    def walk(self, n, *points, defend=False):
        deadline = self.pose[n].time + 120000
        for x, y, radius in points:
            p = self.pose[n]
            start = p.time
            self.action(n, f'look {x} {y} {p.pos[2] + p.eye}', .09)
            while True:
                p = self.pose[n]
                dx, dy = x - p.pos[0], y - p.pos[1]
                d = math.hypot(dx, dy)
                if d < radius:
                    break
                if p.hp <= 0 or p.time - start > 8000 or (defend and p.time > deadline):
                    raise AssertionError(('walk blocked', n, x, y, radius, p))
                if defend:
                    nearby = self.enemies(n, HOWLER)
                    if nearby and nearby[0][0] < 155:
                        self.fight(n, HOWLER, reach=205)
                        start += self.pose[n].time - p.time
                        continue
                angle = math.atan2(dy, dx) - math.radians(p.yaw)
                speed = 127 if d >= 70 else min(127, max(36, d * 1.25))
                f = round(speed * math.cos(angle))
                r = round(-speed * math.sin(angle))
                self.action(n, f'move {f} {r} 0', .05)
            self.action(n, IDLE, .15)

    # The probe exposes only the NPCs in this player's current snapshot.
    def enemies(self, n, kind):
        fields = self.clients[n][2].request('arsenal').split()
        targets = []
        for entity in fields[3].split(';'):
            row = entity.split(',')
            if row[0] != 'npc' or int(row[9]) != kind or int(row[14]) & (2 | 256):
                continue  # dead or hidden
            xyz = tuple(map(float, row[5:8]))
            targets.append((math.dist(self.pose[n].pos, xyz), int(row[1]), xyz))
        return sorted(targets)

    def fight(self, n, kind, timeout=45, *, reach=math.inf):
        started = self.pose[n].time
        approach = None
        side = 127
        while self.pose[n].time - started < timeout * 1000:
            targets = self.enemies(n, kind)
            if not targets:
                self.action(n, IDLE, .45)
                if not self.enemies(n, kind):
                    return
                continue
            if self.pose[n].hp <= 0:
                raise AssertionError(('down during fight', n, kind, self.pose[n]))
            distance, _, (x, y, z) = targets[0]
            if distance > reach:
                return
            aim = f'{x} {y} {z + 10}'
            # A trooper can take cover across the ridge. If holding forward
            # leaves us in the same place, release the throw and flank on foot.
            if kind == TROOPER and distance > 70:
                p = self.pose[n]
                if approach is None or math.dist(p.pos, approach.pos) > 24:
                    approach = p
                elif p.time - approach.time > 1000:
                    self.action(n, f'gunshot {SABER} 1 {aim} 32 {side} 0', .38)
                    side = -side
                    approach = None
                    continue
            else:
                approach = None
            if distance > 70:
                self.action(n, f'gunshot {SABER} 2 {aim} 127 0 0', .11)
            elif distance > 45:
                self.action(n, f'gunshot {SABER} 1 {aim} 95 0 0', .09)
            else:
                self.action(n, f'gunshot {SABER} 1 {aim}', .12)
        raise AssertionError(('fight timed out', n, kind, self.pose[n], self.enemies(n, kind)))

    def cut(self, target, runner):
        for _ in range(4):
            self.action(0, f'gunshot {SABER} 1 {target}', .72)
            if 'target_scriptrunner ' + runner + ' used by player' in self.read_log():
                break
            self.action(0, IDLE, .2)
        self.event('target_scriptrunner ' + runner + ' used by player', 4)

    def nearest_guest(self, point):
        # Let the student at the front leave first. A fixed slot can start
        # behind two teammates and walk into them on the way to the trail.
        return min(range(1, len(self.clients)), default=0,
                   key=lambda n: math.dist(self.pose[n].pos[:2], point[:2]))

    def student_kill(self, target):
        # A reflected bolt can give any student credit. Match the name to
        # the actual client slot, including guests in the third and fourth seats.
        self.event(rf'Kill: ([0-{len(self.clients) - 1}]) \d+ \d+: Student\1 killed ' + target)

    def arrival(self):
        self.map_ready('yavin1', 45)
        self.map_ready('yavin1b', 360)
        self.event('Campaign event SET_OBJECTIVE_SHOW YAVIN1_OBJ2', 60)

        jungle = ((448, -4760, 40), (880, -4616, 35), (1152, -4400, 36), (950, -4096, 28))
        river = ((1024, -3344, 30), (1090, -3100, 32), (1098, -2878, 32),
                 (894, -2750, 26), (582, -2670, 45), (322, -2679, 35))
        self.walk(0, *jungle, (960, -3670, 25), (1060, -3650, 15), (1080, -3648, 12))
        self.cut('1122 -3648 240', 'tree1_runner')

        # Wait inside the falling tree's clearance volume, then step off.
        # Rosh must reach his mark before the later scene can move him.
        self.action(0, IDLE, .85)
        self.walk(0, (944, -3752, 22), (968, -3870, 32), (1017, -3894, 18))
        self.event('Campaign event SET_OBJECTIVE_SUCCEEDED YAVIN1_OBJ2', 20)
        self.event('Campaign event SET_OBJECTIVE_SHOW YAVIN1_OBJ1')
        self.action(0, IDLE, 2)

        # The Howlers can pursue all the way to the river. Have the
        # guest head out first and defend against either ambush, so
        # guest kills still test the same gate as the host's saber cut.
        fighter = self.nearest_guest(jungle[0])
        if fighter:
            self.walk(fighter, *jungle)
            # Rosh can stop in the middle of the narrow riverbank.
            # Pass on the open side using his current position.
            for _, _, (x, y, z) in self.enemies(fighter, 36):
                if -3850 < y < -3740 and 902 < x < 976 and 145 < z < 180:
                    lane = 966 if x < 936 else 906
                    self.walk(fighter, (lane, -3880, 9), (lane, -3750, 9))
                    break
        self.walk(fighter, (931, -3710, 28), *river, (222, -2912, 35), (225, -3144, 32), defend=True)
        self.fight(fighter, HOWLER)
        for actor in ('howler1', 'howler2'):
            self.event(rf'Kill: {fighter} \d+ \d+: Student{fighter} killed .* \({actor}\) by MOD_SABER')
        if fighter:
            self.walk(0, (920, -3710, 45), *river, (222, -2912, 35))
        else:
            self.walk(0, (251, -2960, 35))
        self.walk(0, (35, -2818, 35), (-336, -2868, 30), (-598, -2814, 28),
                  (-612, -2512, 30), (-678, -2340, 40), (-884, -2224, 28))
        self.action(0, 'look -920 -1960 196', .12)
        self.action(0, 'move 127 0 0', 1.25)
        self.event('Script scripts/yavin1/pre_rosh_puzzle')
        self.regroup(-964, -1938)

    def regroup(self, x, y):
        self.event(f'Campaign event SET_PLAYER_ORIGIN {x}', 65)
        self.until(lambda: all(p and p.hp > 0 and math.dist(p.pos[:2], (x, y)) < 160
                               for p in self.pose), 10, 'party regroup')
        self.action(0, IDLE, 2)

    def climb(self):
        self.walk(0, (-920, -1810, 16), (-920, -1664, 21), (-1062, -1446, 37),
                  (-1288, -1178, 38), (-1152, -864, 37), (-1053, -652, 30),
                  (-715, -570, 35), (-545, -657, 14), (-562, -444, 38),
                  (-511, -347, 42), (-278, -90, 36), (-184, 102, 29), (-135, 324, 38),
                  (-156, 716, 35), (-327, 1032, 56), (-604, 1296, 39), (-746, 1456, 37),
                  (-868, 1744, 36), (-992, 1872, 30))

        # Cross the gap at running speed. Jumping from rest falls short.
        self.walk(0, (-909, 1938, 19))
        self.action(0, 'look -1325 1952 478', .1)
        self.command[0] = 'move 127 0 0'
        self.until(lambda: self.pose[0].pos[0] <= -995, 4, 'running jump')
        self.action(0, 'move 127 0 127', .37)
        self.action(0, 'move 127 0 0', .64)
        self.walk(0, (-1325, 1871, 27), (-1398, 1810, 28), (-1412, 1700, 21),
                  (-1462, 1633, 16), (-1497, 1643, 13))
        self.event('Script scripts/yavin1/roshJump1')
        self.cut('-1552 1672 507', 'tree3_runner')
        self.action(0, IDLE, 3)
        self.walk(0, (-1574, 1691, 21), (-1669, 1789, 20), (-1816, 1944, 32),
                  (-1792, 2200, 32), (-2072, 2392, 34))
        self.event('Script scripts/yavin1/roshCrossTree')

    def ambush(self):
        self.walk(0, (-2328, 2456, 36), (-2584, 2648, 36), (-2720, 2832, 42),
                  (-2756, 3272, 38), (-2660, 3668, 41), (-2464, 3896, 38),
                  (-2408, 4320, 37), (-2160, 4368, 35), (-1984, 4316, 33))
        # Check both the far-bank mark and the follow order after it.
        # The ambush cutscene can reposition Rosh even if he never crossed.
        self.event(r'(?s)npc_roshFollow\(\d+\): set\( "SET_NAVGOAL", "roshLandNav3".*?'
                   r'npc_roshFollow\(\d+\): set\( "SET_LEADER", "player"', 15)
        self.action(0, 'look -1540 4296 768', .2)
        self.action(0, 'move 127 0 0', 1.55)
        self.event('Script scripts/yavin1/preGetDown')
        self.regroup(-1255, 4511)
        self.walk(0, (-1205, 4587, 22), (-1048, 4584, 33), (-800, 4552, 33))
        self.fight(0, TROOPER)
        # A bolt returned with the saber keeps the shooter's weapon type.
        for actor in ('mid_trooper01', 'mid_trooper02'):
            self.student_kill(rf'\S+ \({actor}\) by MOD_(?:SABER|BLASTER)\b')
        self.event('Script scripts/yavin1/spawn_evil_jedi')
        self.until(lambda: self.enemies(0, CULTIST), 10, 'saber cultist')
        self.fight(0, CULTIST)
        self.event(r'Kill: .* \(cultist_01\) by MOD_SABER')
        self.event('Script scripts/yavin1/preOutro')
        self.map_ready('academy1', 360)
        self.map_ready('yavin2', 540)


    def training(self, handoff):
        self.event(r'use\( "act_door1_trig"', 70)
        # Walk around the stone side of the steps. Approaching them
        # diagonally from a rear spawn can pin the guest against the wall.
        approach = ((2410, -5360, 24), (2250, -5336, 30), (2010, -5310, 27), (1910, -5248, 21))
        self.walk(0, *approach)
        self.action(0, IDLE, 1.7)
        self.walk(0, (1730, -5248, 26), (1468, -5376, 36))
        self.event('Script scripts/yavin2/kyleIntro2_cam')
        self.event(r'use\( "Putz_door"', 100)
        student = self.nearest_guest(approach[0])
        if student:
            # A teammate trailing the introduction should still be able to
            # get through both doors and participate in the remote exercise.
            self.walk(student, *approach)
            self.action(student, IDLE, 1.7)
            self.walk(student, (1730, -5248, 26), (1500, -5480, 32), (1164, -5440, 28),
                      (888, -5440, 25), (854, -5510, 12))
        self.walk(0, (1164, -5440, 34), (871, -5440, 28), (718, -5440, 20))
        self.event(r'use\( "remote1"')
        self.remotes()
        self.event('Campaign event SET_OBJECTIVE_SHOW YAVIN2_OBJ1', 70)
        self.event(r'use\( "pit_door"')
        self.action(0, IDLE, 2)
        # The host can fall during the exercise and regroup beside a
        # teammate who is still on the other side of the entrance stairs.
        if handoff:
            if 'Campaign down player 0' not in self.training_log():
                send(self.clients[0], 'kill')
            self.event('Campaign down player 0', 6)
            self.until(lambda: 'Campaign regrouped player 0' in self.training_log(),
                       27, 'fallen host regrouping')
            if self.training_leader() == 0:
                raise AssertionError('No guest took over the story')
            self.mark('host returned after handoff')
        self.until(lambda: all(p.hp > 0 for p in self.pose), 27, 'students returning from the range')
        # A regrouped player returns with 25 HP. Let the healthier
        # student who reached the range take the saber droid.
        runner = 0
        if student and self.pose[student].pos[0] < 1200 and (
                self.pose[0].pos[0] > 1600 or self.pose[student].hp > self.pose[0].hp):
            self.mark(f'Student{student} continues from the range')
            runner = student
        # The last deflection can leave a partner blocking the exit.
        if student:
            partner = 0 if runner else student
            x, y, _ = self.pose[partner].pos
            hx, hy, _ = self.pose[runner].pos
            if -230 < x < hx + 32 and abs(y + 5440) < 64:
                self.walk(partner, (x, -5516 if y < hy else -5364, 16))
        return runner

    def remotes(self):
        # Stagger throws between players. Let a returning saber
        # settle before aiming the next throw.
        started = self.pose[0].time
        while self.pose[0].time - started < 260000:
            if not any(p.hp > 0 for p in self.pose):
                raise AssertionError('No one survived the range.')
            if 'Script scripts/yavin2/afterremotes' in self.read_log():
                break
            elapsed = (self.pose[0].time - started) * .001
            for n, p in enumerate(self.pose):
                self.command[n] = IDLE
                targets = self.enemies(n, REMOTE)
                if not targets or p.hp <= 0:
                    continue
                distance, _, (x, y, z) = targets[0]
                speed = 90 if distance > 175 else -58 if distance < 85 else 0
                if distance <= 65:
                    self.command[n] = f'gunshot {SABER} 1 {x} {y} {z} -36 30 0'
                else:
                    attack = 2 if (elapsed + .68 * n) % 1.8 < .85 else 0
                    self.command[n] = f'gunshot {SABER} {attack} {x} {y} {z} {speed} 0 0'
            self.pump(.055)
        self.command = [IDLE] * len(self.clients)
        self.event('Script scripts/yavin2/afterremotes')
        for index in range(1, 6):
            self.event(rf'remote{index}\(\d+\): set\( "SET_ENEMY", "player"')
            self.student_kill(rf'remote_sp \(remote{index}\) by MOD_(?:SABER|BRYAR_PISTOL)\b')


    def course(self, runner):
        if self.pose[runner].pos[0] > -230:
            self.walk(runner, (-192, -5440, 32))
        self.walk(runner, (-576, -5440, 28), (-738, -5440, 24), (-888, -5440, 30), (-1120, -5504, 34))
        self.event('Script scripts/yavin2/needForceJump')
        self.walk(runner, (-1144, -5790, 28), (-1380, -5780, 24), (-1376, -5408, 26),
                  (-1339, -5240, 9), (-1339, -5136, 10), (-1328, -5060, 12))
        self.action(runner, 'look -1332 -4544 60', .15)
        self.action(runner, 'move 127 0 0', .27)
        self.action(runner, 'move 127 0 127', 1.15)
        self.action(runner, 'move 127 0 0', .35)
        self.action(runner, IDLE, .65)
        self.walk(runner, (-1368, -4536, 33), (-1384, -4352, 36), (-1408, -4032, 30),
                  (-1408, -3548, 27), (-1408, -3408, 28))
        self.event('Script scripts/yavin2/needForcePush')
        self.walk(runner, (-1408, -3232, 30))
        self.action(runner, 'forcepush -1416 -3044 60', .13)
        # The actor named 'player' can change after a death. Assert what
        # the push did, even if another student now holds the story role.
        self.event('Script scripts/tutorial/break_wall executed by target_scriptrunner breakable_wall_script')
        self.event(r'breakable_wall_script\(\d+\): kill\( "breakable_wall" \)')
        self.action(runner, IDLE, 1.4)
        self.action(runner, 'look -1408 -2944 64', .15)
        self.action(runner, 'move 127 0 0', 1.45)
        self.event('Script scripts/yavin2/droid_attack')
        self.event(r'remove\(\s*"fdp"', 100)
        self.until(lambda: self.enemies(runner, SABER_DROID), 10, 'training droid')
        self.fight(runner, SABER_DROID)
        self.event(r'Kill: .* \(npc_saberDroid\) by MOD_SABER')
        self.event(r'use\( "afterdroid_door"')
        self.action(runner, IDLE, 1.6)
        self.walk(runner, (-1170, -2830, 42), (-1020, -2688, 43), (-945, -2450, 38),
                  (-970, -2120, 36), (-1140, -1944, 30), (-1170, -1760, 28),
                  (-1176, -1432, 34), (-978, -1344, 24))
        self.action(runner, 'look -992 -722 58', .15)
        self.action(runner, 'move 127 0 0', 2.1)
        self.event('Script scripts/yavin2/kylePostDroid_cam')
        self.event(r'remove\(\s*"post_droid_jaden"', 90)
        self.regroup(-992, -720)

    def lever(self, runner):
        # The guest can inherit the story role while facing back toward
        # the pit. A companion behind that player then stands between
        # them and the lever room. Have the companion sidestep first.
        for i, pose in enumerate(self.pose):
            x, y = pose.pos[:2]
            if i != runner and abs(x + 992) < 31 and -720 < y < -590:
                side = min((-1, 1), key=lambda d: sum(
                    j != i and abs(p.pos[0] + 992 - 48*d) < 40 and abs(p.pos[1] - y) < 32
                    for j, p in enumerate(self.pose)))
                self.walk(i, (-992 + side*56, y, 9))
        # Step past the front row of students before aiming. At level
        # one a teammate directly between the caster and the switch
        # can intercept the pull.
        self.walk(runner, (-992, -624, 12))
        self.action(runner, 'look -824 -672 48', .2)
        self.action(runner, 'forcepull -824 -672 48', .12)
        self.event('Script scripts/yavin2/open_door')
        self.walk(runner, (-992, -535, 18))
        self.action(runner, IDLE, 2.3)
        self.walk(runner, (-992, -338, 30), (-992, -64, 25), (-930, -64, 13))
        self.action(runner, IDLE, 1.3)
        self.walk(runner, (-776, -64, 21), (-440, -64, 27), (-334, -64, 20))
        self.event('Script scripts/yavin2/needForceSense')


    def platform(self, runner, name, aim, jump, hold, minimum, runup=0):
        self.action(runner, 'look ' + aim, .14)
        if runup:
            self.action(runner, 'move 127 0 0', runup)
        self.action(runner, f'move {jump} 0 127', hold)
        self.action(runner, IDLE, .85)
        self.mark(name)
        if self.pose[runner].pos[2] < minimum:
            raise AssertionError(('missed platform', name, self.pose[runner]))

    def sense(self, runner):
        self.action(runner, 'forcesight -176 -64 -200', .12)
        self.walk(runner, (-148, -64, 18), (-138, -194, 23))
        self.action(runner, 'forcepull -330 -206 -184', .15)
        self.action(runner, IDLE, 1.75)
        # A raised piece of rubble crosses the straight path between
        # the two pulls. Round its west side in both directions.
        self.walk(runner, (-165, -100, 14), (-160, 26, 11), (-106, 40, 11), (-130, 118, 22))
        self.action(runner, 'forcepull -326 126 -106', .15)
        self.action(runner, IDLE, 2.5)
        self.walk(runner, (-106, 40, 11), (-160, 26, 11), (-165, -100, 14), (-128, -204, 11))
        self.platform(runner, 'lower slab', '-274 -205 -140', 127, .82, -146, .18)
        self.platform(runner, 'center ledge', '-296 -60 -56', 127, .77, -110, .08)
        self.walk(runner, (-261, -12, 9))
        self.platform(runner, 'middle slab', '-286 122 -30', 127, .89, -80)

        # The third slab is recessed. Look at the exposed face from the
        # forward corner of the middle slab, then climb to the exit.
        self.walk(runner, (-247, 120, 11), (-224, 172, 8))
        self.action(runner, IDLE, 2.0)
        self.action(runner, 'forcepull -289 236 -60', .16)
        self.action(runner, IDLE, 1.6)
        self.platform(runner, 'upper slab', '-253 236 12', 87, .47, -32)
        self.walk(runner, (-226, 236, 8))
        self.platform(runner, 'upper passage', '-193 420 38', 127, .68, 10, .09)
        self.walk(runner, (-204, 420, 24), (-266, 420, 30), (-645, 420, 34), (-865, 420, 20))
        self.action(runner, IDLE, 1.5)
        self.walk(runner, (-992, 420, 18), (-992, 568, 16))
        self.action(runner, IDLE, 1.7)
        self.walk(runner, (-992, 862, 28), (-992, 1224, 30), (-992, 1468, 28),
                  (-992, 1824, 36), (-992, 2140, 24))
        self.action(runner, IDLE, 1.6)
        self.walk(runner, (-992, 2448, 31), (-992, 2700, 24), (-840, 2792, 31),
                  (-616, 2800, 26), (-608, 2908, 23))
        self.action(runner, IDLE, 1.4)
        self.walk(runner, (-608, 3078, 24))
        self.event('Script scripts/yavin2/needForceSpeed')

    def speed(self, runner):
        self.walk(runner, (-608, 3520, 32), (-608, 4070, 20))
        self.action(runner, IDLE, 1.7)
        self.walk(runner, (-608, 4336, 23), (-489, 4416, 14))

        # Sprint through the right-hand gate while it is sliding shut.
        self.action(runner, 'forcespeed -488 4780 62', .12)
        self.command[runner] = 'move 127 0 0'
        self.until(lambda: self.pose[runner].pos[1] >= 4508, 4, 'gate run-up')
        self.action(runner, f'gunshot {SABER} 0 -215 4864 65 127 0 0', 1.45)
        self.action(runner, IDLE, .22)
        self.event('Script scripts/tutorial/rd_script')
        # Finish the stride to the exit waypoint. The door closes at
        # (-304, 4784). Force Speed can end just before the waypoint.
        self.walk(runner, (-224, 4864, 18))
        if self.pose[runner].pos[1] < 4840:
            raise AssertionError(('missed timed gate', self.pose[runner]))
        self.walk(runner, (-270, 5020, 38), (-348, 5180, 31), (-324, 5300, 22))
        self.action(runner, 'look -64 5340 64', .11)
        self.action(runner, 'move 127 0 0', 1.08)
        self.event('Script scripts/yavin2/preOutro')
        self.event('Script scripts/yavin2/outro')


    def training_log(self):
        return self.read_log().rpartition('Campaign ready yavin2,')[2]

    def training_leader(self):
        lead = 0
        for old, new in re.findall(r'Campaign protagonist handoff (\d+) to (\d+)', self.training_log()):
            if int(old) != lead or not 0 <= int(new) < len(self.clients) or old == new:
                raise AssertionError(('invalid story handoff', lead, old, new))
            lead = int(new)
        return lead

    def tier_menu(self):
        # The level-change target fires before Debrief() saves the result.
        # Every player must see one complete, matching selection.
        # The owner keeps the menu controls. Compare the story leader
        # against the server handoffs and check every student is standing.
        lead = self.training_leader()
        expected_roles = 4 | (2 << (4 * lead)) | sum(1 << (4 * i) for i in range(len(self.clients)))

        def ready():
            serials = []
            for n, client in enumerate(self.clients):
                data = Path(client[2].log.name).read_text(encoding='utf8', errors='replace')
                rows = re.findall(r'jar_mission "([0-9 -]+)" \d+ \d+ (\d+)', data)
                if not rows:
                    return False
                message, roles = rows[-1]
                serial, current, low, high, tier, side, end, selecting, host, pending = map(int, message.split())
                if not selecting:
                    return False
                completed = low | (high << 32)
                expected = sum(1 << i for i in (31, 32, 0, 33))
                if ((current, completed, tier, side, end, host, pending) != (33, expected, 1, 0, 0, int(n == 0), -1)
                        or int(roles) != expected_roles):
                    raise AssertionError(('unexpected mission board', n, message, roles, expected_roles))
                serials.append(serial)
            return len(set(serials)) == 1

        self.until(ready, 20, 'all students choosing the first mission')
        if 'The mission result could not be saved.' in self.read_log():
            raise AssertionError('Yavin completed but failed to save')
        self.mark('Everyone received the Tier 1 mission board')

    def play(self, handoff=False, remix=None):
        self.connect()
        party_items(self.clients, remix)
        self.arrival()
        self.climb()
        self.ambush()
        runner = self.training(handoff)
        self.course(runner)
        runner = self.training_leader()
        if math.dist(self.pose[runner].pos[:2], (-992, -720)) > 20:
            raise AssertionError(('story leader missed the lever room mark', runner, self.pose[runner]))
        self.mark(f'Student{runner} takes the lever')
        self.lever(runner)
        self.sense(runner)
        self.speed(runner)
        self.event(r'Campaign exit \+ingameGotoTier', 360)
        self.tier_menu()
        expected = ['yavin1', 'yavin1b', 'academy1', 'yavin2']
        if any(maps != expected for maps in self.maps):
            raise AssertionError(('unexpected travel', self.maps))
        if 'Campaign checkpoint restored' in self.read_log():
            raise AssertionError('This test must run continuously from a fresh game.')
        party_items(self.clients, remix)
        self.mark('Yavin complete')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('game-data', 'package', 'build', 'results'):
        parser.add_argument('--' + name, type=Path, required=True)
    parser.add_argument('--players', type=int, choices=range(1, 5), default=2)
    parser.add_argument('--range-handoff', action='store_true',
                        help='Have the host fall at the practice range and finish training with a guest leading')
    parser.add_argument('--remix', type=remix_setting, help='Saved campaign rules FLAGS:SEED:MODE')
    args = parser.parse_args()
    if args.range_handoff and args.players < 2:
        parser.error('--range-handoff requires at least two players')
    require_private_desktop()
    packs = sorted(args.package.glob('*.pk3'))
    if not packs:
        raise ValueError('--package must point to the staged JediAcademyRemixedMP folder')
    args.results.mkdir(parents=True)

    def prepare(mod):
        for pack in packs:
            dest = mod / pack.name
            try:
                dest.hardlink_to(pack.resolve())
            except OSError:
                shutil.copy2(pack, dest)

    settings = dict(jar_campaignRandom=args.remix) if args.remix else {}
    with scenario(args.game_data, args.build, args.results, 'yavin1', prepare=prepare, **settings,
                  cheats=False, jar_sandbox=0, jar_campaign=1, jar_campaignParty='intro',
                  jar_campaignHost=0, developer=1, sv_maxclients=args.players) as server:
        party = Party(server, args.players)
        passed = False
        try:
            party.play(args.range_handoff, args.remix)
            passed = True
        finally:
            report = dict(passed=passed, protocol=PROTOCOL, maps=party.maps,
                          range_handoff=args.range_handoff, remix=args.remix,
                          snapshots=party.frames, milestones=party.milestones)
            (args.results / 'report.json').write_text(json.dumps(report, indent=2) + '\n',
                                                       encoding='utf-8')


if __name__ == '__main__':
    ensure_test_desktop()
    main()
