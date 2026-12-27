# SPDX-License-Identifier: GPL-2.0-only
"""Ride the two Hoth III lifts or approach Alora on foot, then replay the checkpoints.

Use one fresh results directory per run. --remix without a value selects the
lightest gravity and fastest run. --jump sends the host over the approach
while the guest keeps running.
After setup at each approach, both clients use ordinary movement commands.
"""
import argparse
from dataclasses import asdict, dataclass
import hashlib
import json
import math
from pathlib import Path
import re
import runpy
import time

from jar_test_desktop import ensure_test_desktop, require_private_desktop
import mp_campaign_play as play
from mp_campaign_rules import party_items, remix_setting
from mp_network_smoke import send


state = runpy.run_path(str(Path(__file__).with_name('test-campaign-movement.py')))['state']
MOVEMENT = 393216
MAXIMUM = f'{MOVEMENT}:10186:1'
IDLE = 'move 0 0 0'
BAD = (r'Campaign failed|MOD_TELEFRAG|Campaign checkpoint declined|'
       r'Campaign checkpoint world .* failed|invalid affect')
SPAWN = r'spawn_bossintrojaden executed by NPC npc_alora\b'
INTRO = r'\bhoth3/endbattle1 executed\b'
LANES = (8450, 8510)


def markers(server, slot):
    files = (server.mod / 'campaign').glob(f'slot-{slot}-*-commit.dat')
    return {f.name: hashlib.sha256(f.read_bytes()).hexdigest() for f in sorted(files)}


def saved(slot):
    return rf'Campaign checkpoint saved {slot}, ([1-9]\d*) bytes, 2 players\b'


class Hoth(play.Party):
    inputs = None

    def __init__(self, server, remix):
        super().__init__(server, 2)
        self.deadline = time.monotonic() + 80
        self.remix = remix
        self.pump(1)
        self.expected = self.movement()
        self.items = party_items(self.clients, remix)

    def action(self, n):
        return self.inputs[n] if self.inputs else IDLE

    def sample(self):
        pair = [state(c) for c in self.clients]
        assert [s.seat for s in pair] == [0, 1]
        return pair

    def movement(self):
        rows = re.findall(r'Campaign movement hoth3 flags=(\d+) gravity=(\d+) speed=(\d+)', self.log())
        if not self.remix:
            assert not rows, rows
            return 800, 250
        assert len(rows) == 1, rows
        flags, gravity, speed = map(int, rows[0])
        assert flags == MOVEMENT and 600 <= gravity <= 800 and 250 <= speed <= 313, rows
        if self.remix.endswith(':10186:1'):
            assert (gravity, speed) == (600, 313), rows
        return gravity, speed

    def checkpoint(self, slot, before, data):
        log = self.log()
        sizes = re.findall(saved(slot), log)
        assert len(sizes) == 1 and not re.search(BAD, log, re.I), log[-440:]
        data['saved'] = markers(self.server, slot)
        assert data['saved'] and data['saved'] != before
        data['worldBytes'] = int(sizes[0])

    def restore(self, slot, original, timeout, settle):
        assert markers(self.server, slot) == original['saved']
        self.offset += len(self.log())
        send(self.lead, f'campaign jar_campaign_load {slot}')
        cue = f'Campaign checkpoint restored {slot}, 2 returning, 2 players, leader 0'
        self.pump(timeout, cue)
        frames = self.frames.copy()
        self.pump(settle)
        assert all(b > a for a, b in zip(frames, self.frames)) and not self.entering
        log = self.log()
        assert log.count(cue) == 1 and f'Campaign checkpoint loading {slot}' in log
        assert 'Campaign ready hoth3,' in log and self.movement() == self.expected
        assert party_items(self.clients, self.remix) == self.items

    def replayed(self, slot, original):
        log = self.log()
        assert not re.search(saved(slot) + '|' + BAD, log, re.I), log[-440:]
        assert markers(self.server, slot) == original['saved']
        assert party_items(self.clients, self.remix) == self.items


class Gate(Hoth):
    def cross(self, report, key, jump=False):
        trace = report[key] = []
        start = time.monotonic()
        launch = None
        while not re.search(INTRO, self.log(), re.I):
            elapsed = time.monotonic() - start
            assert elapsed < 7, (trace[-3:], self.log()[-380:])
            # The attack button stays clear, including during the jump.
            # Run down the slope first. Jumping from rest under the low
            # overhang sends the leader back uphill as the guest advances.
            if jump and launch is None and trace and trace[-1][0]['position'][1] <= -1250:
                launch = elapsed
            up = 127 if launch is not None and elapsed-launch <= .36 else 0
            self.inputs = [f'gunshot 3 0 {x} -1910 -140 127 0 {vertical} 50'
                           for x, vertical in zip(LANES, (up, 0))]
            self.pump(.032)
            trace.append(list(map(asdict, self.sample())))
        self.inputs = None
        if jump:
            assert launch is not None and any(not a['grounded'] and a['velocity'][2] > 10
                                              for a, b in trace), 'No jump observed'

    def gate(self, report):
        # Settle uphill of t377. Cross the autosave, cage door and intro
        # triggers at full speed without waiting for the actor spawns.
        for x, client in zip(LANES, self.clients):
            send(client, f'setviewpos {x} -1040 -86 270')
        self.pump(1.25)
        pair = self.sample()
        report['initial'] = list(map(asdict, pair))
        for x, s in zip(LANES, pair):
            assert abs(s.position[0]-x) < 15 and -1340 < s.position[1] < -980 and s.grounded, s
            assert (s.gravity, s.base) == self.expected and s.pm == 0, s
        assert not re.search(SPAWN + '|' + INTRO, self.log(), re.I)
        report['before'] = markers(self.server, 0)
        self.offset += len(self.log())
        self.cross(report, 'approach', report['jump'])
        self.pump(4, saved(0))
        self.checkpoint(0, report['before'], report)
        log = self.log()
        for cue in (SPAWN, INTRO):
            assert len(re.findall(cue, log, re.I)) == 1, (cue, log[-400:])
        intro = re.search(INTRO, log, re.I).start()
        assert all(re.search(cue, log, re.I).start() < intro for cue in (SPAWN, saved(0)))

        self.restore(0, report, 32, .38)
        pair = self.sample()
        report['resumed'] = list(map(asdict, pair))
        for s in pair:
            x, y, z = s.position
            assert 8300 < x < 8650 and -1740 < y < -1100 and -230 < z < 15, s
            if not re.search(INTRO, self.log(), re.I):
                assert (s.gravity, s.base) == self.expected and s.pm == 0, s
        self.cross(report, 'replay')
        self.pump(57, 'SET_PAINSCRIPT.*hoth3/preOutro')
        self.pump(6, 'Campaign scene idle')
        self.pump(.15)
        assert len(re.findall(INTRO, self.log(), re.I)) == 1
        self.replayed(0, report)
        until = time.monotonic() + 2
        while True:
            report['alora'] = [self.actors(37, viewer=n) for n in (0, 1)]
            if all(any(x > 7950 for x, y, z in actors) for actors in report['alora']):
                return
            assert time.monotonic() < until, report['alora']
            self.pump(.08)


@dataclass(frozen=True)
class Lift:
    name: str
    x: int
    y: int
    approach: tuple
    start: int
    stop: int
    exit_y: int
    floor: int
    cue: str
    slot: int


# The corridor floors are two and twelve units below the platform stops.
UP = Lift('ascent', 3808, -832, (-1192, 37), 28, 442, -1040, 440,
          r'common/elevator executed by target_scriptrunner t145\b', 0)
DOWN = Lift('descent', 7856, -800, (-1160, 284), 276, -92, -697, -104,
            r'hoth3/elevator executed by target_scriptrunner t345\b', 2)


class Riders(Hoth):
    def step(self, phase, dt=.045):
        assert time.monotonic() < self.deadline, 'Journey timeout'
        self.pump(dt)
        pair = self.sample()
        self.data['trace'].append([phase, *map(asdict, pair)])
        for x, s in zip(self.lanes, pair):
            assert (s.gravity, s.base) == self.expected and s.pm == 0, (phase, s)
            assert abs(s.position[0]-x) < 20, (phase, s)
        return pair

    def walk(self, lift, boarding):
        phase = 'board' if boarding else 'exit'
        target = lift.y if boarding else lift.exit_y
        end = time.monotonic() + 3
        arrived = [False, False]
        while not all(arrived):
            pair = self.step(phase, .03)
            assert time.monotonic() < end, (phase, pair)
            self.inputs = [IDLE, IDLE]
            for n, s in enumerate(pair):
                x, y, z = s.position
                delta = target - y
                if boarding:
                    arrived[n] |= delta < 15
                else:
                    arrived[n] |= y < lift.y-134 if lift is UP else y > lift.y+83
                if not arrived[n]:
                    speed = 127 if abs(delta) > 82 else 68 if abs(delta) > 36 else 46
                    aim = y + math.copysign(350, delta)
                    self.inputs[n] = f'gunshot 3 0 {self.lanes[n]} {aim} {z+26} {speed} 0 0 50'
        self.inputs = None
        for s in self.step(phase + '-settled', .28 if boarding else .6):
            x, y, z = s.position
            if boarding:
                assert abs(y-lift.y) < 34 and abs(z-lift.start) < 7 and s.grounded, s
            else:
                assert (y < lift.y-114 if lift is UP else y > lift.y+79), s
                assert abs(z-lift.floor) < 7 and s.grounded, s

    def ride(self, lift, replay):
        end = time.monotonic() + 7
        heights = []
        while True:
            pair = self.step('ride')
            zs = [s.position[2] for s in pair]
            assert time.monotonic() < end, (lift.name, 'stop not reached', pair)
            assert abs(zs[0]-zs[1]) < 24 and all(abs(s.position[1]-lift.y) < 35 for s in pair), pair
            if replay and not heights:
                low, high = sorted((lift.start, lift.stop))
                assert all(low+12 < z < high-12 for z in zs), pair
                self.data['restoredHeight'] = zs
            heights.append(zs)
            # t380 saves automatically as the first lift rises. Save the
            # second manually before it crosses the t599 trooper trigger.
            if lift is DOWN and not replay and 'manualRequest' not in self.data and max(zs) < 148:
                assert min(zs) > 60, pair
                send(self.lead, 'campaign jar_campaign_save 2')
                self.data['manualRequest'] = zs
            if all(abs(z-lift.stop) < 3 for z in zs):
                break
        self.walk(lift, False)  # The lower stop lasts just one second.
        direction = 1 if lift is UP else -1
        for track in zip(*heights):
            assert all(-8 < direction*(b-a) < 55 for a, b in zip(track, track[1:])), track
            if not replay:
                assert abs(track[0]-lift.start) < 8 and len(track) > 12, track
                assert any(abs(z-(lift.start+lift.stop)/2) < 23 for z in track), track
        self.data['stop'] = zs
        if not replay:
            trace = self.data['trace']
            ride = [a for phase, a, b in trace if phase == 'ride']
            moving = next(a for a in ride if abs(a['position'][2]-lift.start) > 3)
            duration = self.data['motionMs'] = ride[-1]['command'] - moving['command']
            assert 2900 <= duration <= 4600, ('four-second lift motion', duration)
            board = [pair for phase, *pair in trace if phase == 'board']
            peaks = [max(abs(s['velocity'][1]) for s in track) for track in zip(*board)]
            self.data['peakApproach'] = peaks
            assert min(peaks) > 90, peaks

    def lifts(self, journeys):
        for client in self.clients:
            send(client, 'notarget')
        self.pump(.4)
        # Complete both original trips before loading either save. The
        # replays never reposition players and need no developer commands.
        for lift, replay in ((UP, False), (DOWN, False), (DOWN, True), (UP, True)):
            label = lift.name + ('-replay' if replay else '')
            self.data = journeys[label] = dict(trace=[])
            self.lanes = (lift.x-24, lift.x+24)
            if replay:
                original = journeys[lift.name]
                self.restore(lift.slot, original, min(25, self.deadline-time.monotonic()), .16)
            else:
                # Position only on the approach side, before t145 or t345.
                self.offset += len(self.log())
                before = markers(self.server, lift.slot)
                y, z = lift.approach
                for x, client in zip(self.lanes, self.clients):
                    send(client, f'setviewpos {x} {y} {z} 90')
                for s in self.step('start', 1.2):
                    assert s.position[1] < lift.y-104 and abs(s.position[2]-lift.start) < 11, s
                    assert s.grounded and math.hypot(*s.velocity) < 5, s
                assert not re.search(lift.cue, self.log(), re.I)
                self.walk(lift, True)
            self.ride(lift, replay)
            if replay:
                self.replayed(lift.slot, original)
                self.data['saved'] = original['saved']
            else:
                assert re.search(lift.cue, self.log(), re.I), self.log()[-440:]
                assert party_items(self.clients, self.remix) == self.items
                self.checkpoint(lift.slot, before, self.data)
            self.data['passed'] = True
            print(label, self.data['stop'], flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('game-data', 'build', 'package', 'results'):
        parser.add_argument('--' + name, type=Path, required=True)
    parser.add_argument('--case', required=True, choices=('lifts', 'gate'))
    parser.add_argument('--remix', nargs='?', const=MAXIMUM, type=remix_setting)
    parser.add_argument('--jump', action='store_true')
    args = parser.parse_args()
    if not __debug__:
        parser.error('Assertions required')
    if args.jump and args.case != 'gate':
        parser.error('--jump requires --case gate')
    if args.remix and int(args.remix.split(':')[0]) & MOVEMENT != MOVEMENT:
        parser.error('Enable both movement options')
    ensure_test_desktop()
    require_private_desktop()
    args.players = 2
    root = args.results / 'hoth3'
    root.mkdir(parents=True, exist_ok=False)
    lifts = args.case == 'lifts'
    target = root / ('lifts.json' if lifts else 'approach.json')
    report = dict(remix=args.remix, journeys={}) if lifts else dict(remix=args.remix, jump=args.jump)
    report['passed'] = False
    try:
        with play.mission(args, 'hoth3', remix=args.remix) as server:
            p = Riders(server, args.remix) if lifts else Gate(server, args.remix)
            report['expected'] = p.expected
            if lifts:
                p.lifts(report['journeys'])
            else:
                p.gate(report)
            report.update(passed=True, frames=p.frames)
    finally:
        target.write_text(json.dumps(report, indent=2), encoding='utf8')
    print('PASS', root, flush=True)


if __name__ == '__main__':
    main()
