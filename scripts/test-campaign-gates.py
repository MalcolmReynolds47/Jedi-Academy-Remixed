"""Check Korriban's Force puzzle, grating, supports and exit using MP controls.

Each chamber starts with a development setup position. The entered combination,
saved partial progress, saber hits, Force jumps and travel use normal controls.
"""
import argparse
import json
import math
from pathlib import Path
import time

from jar_test_desktop import ensure_test_desktop
from mp_campaign_play import KorribanRemix, Party, mission
from mp_network_smoke import send


class GateParty(Party):
    defending = False

    def action(self, n):
        if not self.defending or n == self.controller or int(self.latest[n][4]) <= 0:
            return super().action(n)
        pos = list(map(float, self.latest[n][19].split(',')[:3]))
        rows = self.clients[n][2].request('arsenal').split()[3].split(';')
        enemies = []
        for row in rows:
            e = row.split(',')
            if e[0] != 'npc' or int(e[14]) & 258 or int(e[9]) not in (37, 43):
                continue
            xyz = tuple(map(float, e[5:8]))
            if abs(xyz[2] - pos[2]) < 100 and math.dist(pos, xyz) < 600:
                enemies.append((math.dist(pos, xyz), xyz))
        if not enemies:
            return super().action(n)
        d, (x, y, z) = min(enemies)
        return f'gunshot 3 1 {x} {y} {z+34} {127 if d > 56 else 14} 37 0'

    def catch_up(self):
        for member in self.clients[1:]:
            send(member, 'campaign jar_campaign_catchup')
        self.defending = True


def cast(p, target):
    p.hold('look ' + target, .12)
    p.hold('forcepush ' + target, .15)
    p.pump(1.76)


def move(p, x, y, radius=18, swing=False):
    end = time.monotonic() + 7
    p.hold(f'look {x} {y} {p.position()[2]+36}', .09)
    while time.monotonic() < end:
        assert int(p.latest[0][4]) > 0, ('controller down', p.position())
        x0, y0, _ = p.position()
        d = math.hypot(x-x0, y-y0)
        if d <= radius:
            p.pump(.14)
            return
        if swing:
            p.hold(f'gunshot 3 1 {x} {y} {p.position()[2]+36} 127 0 0', .05)
            continue
        angle = math.atan2(y-y0, x-x0) - math.radians(float(p.latest[0][8]))
        speed = 127 if d > 70 else min(127, max(36, d*1.25))
        p.hold(f'move {round(math.cos(angle)*speed)} {round(-math.sin(angle)*speed)} 0', .05)
    raise AssertionError((x, y, p.position()))


def save_combination(p):
    # The other chamber can still be under attack. A guest may fall
    # between the last snapshot and the host's save request.
    deadline = time.monotonic() + 35
    while time.monotonic() < deadline:
        if any(int(p.latest[n][4]) <= 0 for n in range(len(p.clients))):
            p.pump(.15)
            continue
        start = len(p.log())
        send(p.lead, 'campaign jar_campaign_save 1')
        end = time.monotonic() + 9
        while time.monotonic() < end:
            p.pump(.15)
            reply = p.log()[start:]
            if 'Campaign checkpoint saved 1,' in reply:
                return
            if 'Campaign manual save 1 blocked while player ' in reply:
                break
        else:
            raise AssertionError(('No puzzle save response', p.log()[-280:]))
    raise AssertionError(('Party did not recover for puzzle save', p.latest))


def puzzle(p):
    # The puzzle tests Force input and partial checkpoint progress. Hold
    # the guard wave here and let it fight normally in the gate chamber.
    p.server.command('set d_npcfreeze 1')
    send(p.lead, 'setviewpos 194 -32 -1950 0')
    p.pump(1.2)
    for point in ('576 -384 -1973', '64 -384 -1973', '62 322 -1973'):
        cast(p, point)
    p.pump(6, 'Script scripts/kor1/steps executed')
    print('Raised the steps', flush=True)
    send(p.lead, 'setviewpos -396 -32 -2610 180')
    p.pump(1.2)
    # Keep the party together during the puzzle. Leaving idle guests
    # upstairs draws the entire guard wave into the save setup.
    for guest in p.clients[1:]:
        send(guest, 'campaign jar_campaign_catchup')
        p.pump(.22)
    p.pump(.4)
    for z in (-2720, -2592, -2464):
        cast(p, f'-800 -240 {z}')
    p.pump(5, 'Script scripts/kor1/reset_buttons')
    assert 'Script scripts/kor1/spawn_gripped' not in p.log()
    p.pump(.6)
    cast(p, '-800 -240 -2592')
    cast(p, '-800 176 -2464')
    save_combination(p)
    p.pump(.9)
    send(p.lead, 'campaign jar_campaign_load 1')
    p.pump(26, 'Campaign checkpoint restored 1')
    p.pump(.7)
    # Wait for the restored player to have enough Force and a free hand.
    deadline = time.monotonic() + 5
    while time.monotonic() < deadline:
        power = int(p.lead[2].request('campaignstats').split()[4])
        weapon_time = int(p.lead[2].request('pose').split()[5])
        if power >= 20 and weapon_time == 0:
            break
        p.pump(.1)
    else:
        raise AssertionError(('Not ready to push', power, weapon_time))
    cast(p, '-800 176 -2720')
    p.pump(6, 'Script scripts/kor1/spawn_gripped')
    assert p.log().count('Script scripts/kor1/spawn_gripped') == 1
    move(p, -975, -32)
    print('Restored the partial combination and walked through', flush=True)


def gate(p):
    send(p.lead, 'setviewpos 328 -32 -3650 0')
    p.pump(1.2)
    assert p.position()[2] < -3600, p.position()
    # Each link is narrow. Vary the height of the saber cut, checking
    # the script for success rather than assuming a swing made contact.
    for y, offset in ((192, -48), (-256, 48)):
        move(p, 625, y + offset)
        for attempt in range(4):
            p.hold(f'gunshot 3 1 {628 if attempt < 2 else 618} {y} {-3650+attempt*14} 96 0 0', .95)
            if 'Script scripts/kor1/grate_script' in p.log():
                break
            p.pump(.31)
        p.pump(.62)
    p.pump(8, 'Script scripts/kor1/grate_script')
    print('Grating released', p.position(), flush=True)
    move(p, 826, -28, 32)
    move(p, 1172, -28, 27)
    p.offset += len(p.log())
    for y in (-64, 0):
        move(p, 1402, y, 22)
        for z in (-3640, -3632, -3652):
            p.hold(f'gunshot 3 1 1456 {y} {z} 72 0 0', 1.7)
            assert p.position()[0] < 1416
            if 'Script scripts/kor1/exitdoor_fall' in p.log():
                break
            p.pump(.3)
    p.pump(8, 'Script scripts/kor1/exitdoor_fall')
    send(p.lead, 'campaign jar_campaign_save 2')
    p.pump(8, 'Campaign checkpoint saved 2')
    p.pump(18, r'exitdoor_door.*move\([\s\S]*Campaign scene idle')
    p.offset += len(p.log())
    send(p.lead, 'campaign jar_campaign_load 2')
    p.pump(26, 'Campaign checkpoint restored 2')
    p.pump(12, 'Campaign scene idle')
    p.pump(.65)
    assert 'Script scripts/kor1/exitdoor_fall' not in p.log()
    print('Cut both chains and lowered the exit gate', flush=True)


def cross_gate(p):
    # The last Reborn starts at (1376, -24). Stopping at (1348, -32)
    # to turn for the next waypoint leaves the runner in saber reach.
    # The lowered gate admits a standing player's center at Y -64..0.
    guards = [(x, y) for kind in (37, 43) for x, y, z in p.actors(kind)
              if 1190 <= x <= 1570 and abs(y + 32) < 96 and abs(z + 3176) < 80]
    lane = max((-61, -3), key=lambda y: min((abs(y - v) for _, v in guards), default=0))
    print('Gate approach', p.position(), 'guards', guards, 'lane', lane, flush=True)
    # Request Speed once. Keep moving at ordinary speed if Force is low.
    p.hold('forcespeed 1570 -32 -3140', .09)
    for mark in (1348, 1570):
        end = time.monotonic() + 7
        while time.monotonic() < end:
            assert int(p.latest[0][4]) > 0, ('controller down', p.position())
            x, y, z = p.position()
            if math.hypot(mark - x, -32 - y) <= 39:
                break
            assert x <= mark + 39, ('missed gate waypoint', mark, p.position())
            # Account for lateral momentum over the next command interval
            # so Speed doesn't carry the runner into the opposite jamb.
            motion = p.lead[2].request('campaignmove').split()
            assert len(motion) == 15 and motion[0] == 'campaignmove', motion
            aim_y = lane - float(motion[13]) * .07
            # Keep the blade ready to parry. Holding attack blocks defense.
            p.hold(f'gunshot 3 0 {x+40} {aim_y} {z+36} 127 0 0', .04)
        else:
            raise AssertionError(('gate waypoint', mark, lane, p.position()))


def climb(p):
    for x, radius in ((1150, 20), (744, 24), (285, 15)):
        move(p, x, -32, radius, True)
        if x == 1150:
            p.catch_up()
    # Force jump up to the ledge. Hold jump before moving so the player
    # clears the lip above the opening instead of pressing into the wall.
    p.hold('look 285 270 -3600', .25)
    p.hold('move 0 0 127', .55)
    p.hold('move 127 0 127', 1.12)
    p.pump(1)
    assert p.position()[2] > -3380, p.position()
    move(p, 271, 272, 26)
    p.hold('look 278 900 -3190', .2)
    p.hold('move 0 0 127', .36)
    p.hold('move 127 0 127', .84)
    p.pump(1)
    assert p.position()[2] > -3130, p.position()
    p.catch_up()
    print('Reached the upper path', flush=True)
    for x, y in [(340, 585), (432, 621), (574, 607), (665, 535), (804, 319), (874, 147), (901, -32)]:
        move(p, x, y, 30, True)
    move(p, 1190, -96, 39, True)
    cross_gate(p)
    p.command = 'gunshot 3 1 2500 -32 -3140 127 0 0'
    p.pump(10, 'Campaign exit kor2')
    p.command = 'move 0 0 0'
    assert int(p.latest[0][4]) > 0, ('controller down', p.position())
    p.pump(35, f'Campaign ready kor2, {len(p.clients)} places, 33 complete')
    p.pump(30, 'KOR2_OBJ1')
    p.pump(1)
    assert p.log().count('Campaign travel kor2') == 1
    for row in p.latest.values():
        assert int(row[4]) > 0 and float(row[19].split(',')[2]) > -2800, row[19]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('game-data', 'build', 'package', 'results'):
        parser.add_argument('--' + name, type=Path, required=True)
    parser.add_argument('--players', type=int, choices=range(1, 5), default=2)
    parser.add_argument('--remix', metavar='FLAGS:SEED:MODE', help='Verify the same seed through reloads and travel')
    parser.add_argument('--chambers', nargs='+', choices=('gate', 'puzzle'), default=['gate', 'puzzle'])
    args = parser.parse_args()
    args.results.mkdir(parents=True, exist_ok=False)
    # Each chamber has a fresh fixture. The puzzle reload deliberately
    # returns to normal server settings and cannot use developer placement.
    root = args.results
    report = {}
    for name, visit in [('gate', gate), ('puzzle', puzzle)]:
        if name not in args.chambers:
            continue
        args.results = root / name
        remix = KorribanRemix(args.remix)
        with mission(args, 'kor1', remix=args.remix) as server:
            # A companion can be downed while covering the runner.
            # Check the controller on each move and the party on arrival.
            p = GateParty(server, args.players, allow_down=True)
            p.skip_to('KOR1_OBJ1')
            remix.check(p, 'kor1', 'entry')
            visit(p)
            remix.check(p, 'kor1', name, slot=2 if name == 'gate' else 1)
            if name == 'gate':
                climb(p)
                remix.check(p, 'kor2', 'travel')
            report[name] = dict(snapshots=p.frames, players=args.players)
            if remix.checks:
                report[name]['remix'] = remix.checks
            (root / 'result.json').write_text(json.dumps(report, indent=2) + '\n')
            print(name, report[name], flush=True)


if __name__ == '__main__':
    ensure_test_desktop()
    main()
