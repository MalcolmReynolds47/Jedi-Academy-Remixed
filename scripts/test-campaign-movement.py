"""Check seeded movement, normal jumps and checkpoint reloads on two UDP clients."""
import argparse
from copy import copy
from dataclasses import asdict, dataclass
import json
import math
from pathlib import Path
import re
import time
import uuid

from jar_test_desktop import ensure_test_desktop
from mp_campaign_play import Party, mission
from mp_network_smoke import send


# Stock, unobstructed lanes. Teleport momentum must expire before measurement.
# Each pair advances in +X, 80 units apart. No movement or physics cvar writes.
LANES = {
    't1_fatal': (-1682, -4530, 4574),
    't1_sour': (8694, -4130, 30),
    't2_rogue': (1726, -2194, -546),
    't3_byss': (544, 16, 30),
    't3_bounty': (-8064, -820, -258),
}
CASES = {
    # Map, advertised row, gravity and base speed expected in both playerStates.
    'stock': ('t1_fatal', None, 800, 250),
    # Generated content stays off while live physics use the accepted seed.
    'live': ('t1_fatal', None, 690, 286),
    'fixed': ('t1_fatal', '393216:73:0', 690, 286),
    'varying': ('t1_sour', '393216:73:1', 606, 294),
    'excluded': ('t2_rogue', '393216:73:0', 800, 250),
    'gravity': ('t1_fatal', '131072:73:0', 690, 250),
    'speed': ('t1_fatal', '262144:73:0', 800, 286),
    # Both map-specific seeds select the lightest gravity and fastest run.
    'byss': ('t3_byss', '393216:6923:1', 600, 313),
    'bounty': ('t3_bounty', '393216:11995:1', 600, 313),
    'stock-byss': ('t3_byss', None, 800, 250),
    'stock-bounty': ('t3_bounty', None, 800, 250),
}
IDLE = 'move 0 0 0'


@dataclass
class State:
    snapshot: int
    command: int
    seat: int
    gravity: int
    base: int
    speed: float
    grounded: int
    pm: int
    position: tuple
    velocity: tuple


def state(client):
    row = client[2].request('campaignmove').split()
    assert len(row) == 15 and row[0] == 'campaignmove', row
    return State(*map(int, row[1:6]), float(row[6]), *map(int, row[7:9]),
                 tuple(map(float, row[9:12])), tuple(map(float, row[12:15])))


def measure(frames, gravity, speed):
    """Measure the flight from actual command times, independent of sv_fps."""
    for s in frames:
        assert (s.gravity, s.base, s.pm) == (gravity, speed, 0), s
    air = [s for s in frames if not s.grounded]
    assert len(air) >= 5 and air[0].velocity[2] > 0 and air[-1].velocity[2] < 0, air
    assert frames[0].grounded and frames[-1].grounded
    apex = max(s.position[2] for s in air) - frames[0].position[2]
    assert apex > 18 and abs(frames[0].position[2] - frames[-1].position[2]) < 2, apex
    # Ignore any initial Force boost. Integrating whole time steps rounds each
    # velocity separately, so the measured acceleration has a small tolerance.
    top = min(air, key=lambda s: abs(s.velocity[2]))
    dt = air[-1].command - top.command
    assert dt >= 100, (dt, air)
    fall = (top.velocity[2] - air[-1].velocity[2]) * 1000 / dt
    assert abs(fall - gravity) < 45, (fall, gravity, air)
    distance = frames[-1].position[0] - frames[0].position[0]
    peak = max(s.velocity[0] for s in frames)
    assert distance > 45 and abs(peak - speed) < 4, (distance, peak, speed)
    return dict(height=apex, fall=round(fall, 1), distance=round(distance, 1), peak=peak)


class Movement(Party):
    commands = None

    def action(self, n):
        return self.commands[n] if self.commands else super().action(n)

    def standing(self, remix, gravity, speed):
        players = [state(c) for c in self.clients]
        for i, (c, s) in enumerate(zip(self.clients, players)):
            assert c[2].request('campaignrules').split()[1] == (remix or '-')
            assert (s.seat, s.gravity, s.base, s.pm) == (i, gravity, speed, 0), s
            assert s.grounded and math.hypot(*s.velocity) < 2, s
        return players

    def traverse(self, traces):
        for phase in ('jump', 'run'):
            # Release jump on the first airborne snapshot for each seat.
            self.commands = ['move 0 0 127 50' if phase == 'jump' else 'move 127 0 0 50'] * 2
            deadline = time.monotonic() + 5
            while True:
                self.pump(.017)
                for i, client in enumerate(self.clients):
                    s = state(client)
                    if s.command <= traces[i][-1].command:
                        continue
                    traces[i].append(s)
                    if phase == 'jump' and not s.grounded:
                        self.commands[i] = IDLE
                    if phase == 'run' and s.position[0] - traces[i][0].position[0] >= 72:
                        self.commands[i] = IDLE
                if all(a == IDLE for a in self.commands) and all(t[-1].grounded for t in traces):
                    break
                assert time.monotonic() < deadline, (phase, [t[-1] for t in traces])
            self.commands = None
            self.pump(.65)

    def checkpoint(self, action):
        self.offset += len(self.log())
        send(self.lead, f'campaign jar_campaign_{action} 2')
        cue = 'saved 2,' if action == 'save' else 'restored 2, 2 returning, 2 players'
        self.pump(30, 'Campaign checkpoint ' + cue)
        self.pump(1)


def exercise(args, case):
    name, remix, gravity, speed = CASES[case]
    trial = copy(args)
    trial.players = 2
    trial.results /= case
    # A checkpoint reload uses map, losing the initial devmap permission.
    # Only the fixed case positions a player again after that reload.
    settings = {'jar_hostCheats': 1} if case == 'fixed' else {}
    with mission(trial, name, remix=remix, **settings) as server:
        p = Movement(server, 2)
        p.pump(8, 'Campaign scene active')
        if name in ('t1_sour', 't3_byss', 't3_bounty'):
            p.vote_skip()
        deadline = time.monotonic() + (130 if name == 't3_bounty' else 95)
        while not p.log().rsplit('Campaign scene ', 1)[-1].startswith('idle'):
            assert time.monotonic() < deadline, p.log()[-300:]
            p.pump(.25)
        if remix:
            marker = (f'Campaign movement {name} flags={remix.split(":")[0]} '
                      f'gravity={gravity if gravity != 800 else 0} speed={speed if speed != 250 else 0}')
            assert marker in p.log(), marker
        else:
            assert 'Campaign movement ' not in p.log()
        for c in p.clients:
            send(c, 'notarget')
        p.pump(.4)
        x, y, z = LANES[name]
        for i, c in enumerate(p.clients):
            send(c, f'setviewpos {x} {y-40+80*i} {z} 0')
        p.pump(1.25)
        def apply_movement(target):
            def snapshot(c):
                log = Path(c[2].log.name).read_text(encoding='utf8',errors='replace')
                return re.findall(r'jar_rules (\d+) (\d) 0:0:0 ([\d:]+)',log)[-1]
            serial, allowed, _ = snapshot(p.lead)
            assert allowed == '1'
            send(p.lead, f'campaign jar_campaign_apply {serial} {target}')
            p.pump(.8)
            pair = [snapshot(c) for c in p.clients]
            assert pair[0][0] == pair[1][0] != serial and pair[0][1:] == ('1',target)
            assert pair[1][1:] == ('0',target)

        if case == 'live':
            before = p.standing(None,800,250)
            apply_movement('393216:73:0')
            assert 'Campaign movement t1_fatal flags=393216 gravity=690 speed=286' in p.log()
            assert all(math.dist(s.position,t.position)<2 for s,t in zip(before,p.standing(None,gravity,speed)))
        start = p.standing(remix, gravity, speed)
        for i, s in enumerate(start):
            assert abs(s.position[1] - (y-40+80*i)) < 2 and abs(s.position[2] - (z-6)) < 2, s
        p.checkpoint('save')
        results = []
        for run in ('outbound', 'restored'):
            if run == 'restored':
                p.checkpoint('load')
            now = p.standing(remix, gravity, speed)
            for before, after in zip(start, now):
                assert math.dist(before.position, after.position) < 2, (before, after)
            traces = [[s] for s in now]
            try:
                p.traverse(traces)
            finally:
                (server.results / f'{run}.json').write_text(json.dumps(
                    [[asdict(s) for s in trace] for trace in traces], indent=2) + '\n')
            results.append([measure(t, gravity, speed) for t in traces])
            p.standing(remix, gravity, speed)
        if case == 'live':
            apply_movement('0:0:0')
            p.standing(None,800,250)
        if case == 'fixed':
            # The checkpoint must still permit a normal use action to unlock
            # the first Bakura objective with the host profile active.
            send(p.lead, 'setviewpos -2744 -2512 4539 180')
            p.pump(.6)
            host = state(p.lead)
            assert math.dist(host.position, (-2744, -2512, 4536)) < 48, ('Bakura console', host)
            p.hold('look -2800 -2512 4540', .15)
            p.hold('use -2800 -2512 4540', .52)
            p.pump(.8)
            p.hold('move -18 0 0', .32)
            p.pump(6, 'Campaign event SET_OBJECTIVE_SHOW T1_FATAL_OBJ1')
        log = (server.mod / 'qconsole.log').read_text(encoding='utf-8', errors='replace')
        assert 'Campaign failed' not in log and 'MOD_TELEFRAG' not in log
        print(case, remix or 'off', gravity, speed, results, flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for arg in ('game-data', 'package', 'build', 'results'):
        parser.add_argument('--' + arg, type=Path, required=True)
    parser.add_argument('--case', choices=tuple(CASES), nargs='+')
    args = parser.parse_args()
    args.results /= 'campaign-movement-' + uuid.uuid4().hex[:12]
    print(args.results, flush=True)
    for case in args.case or CASES:
        exercise(args, case)


if __name__ == '__main__':
    ensure_test_desktop()
    main()
