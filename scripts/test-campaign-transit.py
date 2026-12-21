"""Exercise campaign doors and lifts with two independent players on a private dedicated server.

A synthetic mission checkpoint and initial positions isolate each approach.
The party uses ordinary movement and combat inputs. The host reloads a real
manual checkpoint before approaching the switch again and an autosave made
while both players are riding a lift.
"""
import argparse
import json
import math
from pathlib import Path
import time

from jar_test_desktop import ensure_test_desktop
from mp_campaign_play import Party, mission
from mp_network_smoke import send


class Riders(Party):
    def __init__(self, server):
        self.targets = {}
        self.fighting = False
        self.samples = []
        super().__init__(server, 2)

    def xyz(self, n):
        return [float(x) for x in self.latest[n][19].split(',')[:3]]

    def action(self, n):
        if self.fighting:
            if int(self.latest[n][4]) <= 0:
                return 'move 0 0 0'
            foes = [q for q in self.actors(37) if 1380 < q[0] < 2390 and
                    750 < q[1] < 2530 and 80 < q[2] < 550]
            if not foes:
                return 'move 0 0 0'
            x, y, z = foes[0]
            gap = math.dist(self.xyz(n)[:2], (x, y))
            if n == 1:
                speed = 90 if gap > 645 else -65 if gap < 112 else 0
                return f'gunshot 6 1 {x} {y} {z + 17} {speed} {40 if gap < 135 else 0} 0'
            speed = 127 if gap > 78 else 55 if gap > 45 else 0
            return f'gunshot 3 1 {x} {y} {z + 14} {speed} {-112 if gap < 75 else 0} 0'
        if n not in self.targets:
            return super().action(n)
        x, y = self.targets[n]
        a, b, z = self.xyz(n)
        gap = math.hypot(x - a, y - b)
        if gap < 14:
            return 'move 0 0 0'
        return f'gunshot 3 0 {x} {y} {z + 26} {127 if gap > 92 else 52} 0 0'

    def until(self, check, seconds):
        end = time.monotonic() + seconds
        while not check():
            assert time.monotonic() < end, [self.xyz(n) for n in (0, 1)]
            self.pump(.06)

    def walk(self, targets, seconds=4):
        self.targets = targets
        self.until(lambda: all(math.dist(self.xyz(n)[:2], xy) < 22 for n, xy in targets.items()), seconds)
        self.targets = {}
        self.pump(.25)

    def sample(self, label):
        self.samples.append([label, [self.xyz(n) for n in (0, 1)]])

    def start(self, x, y, z, yaw):
        for n in (0, 1):
            send(self.clients[n], f'setviewpos {x + (-26 if n == 0 else 26)} {y} {z} {yaw}')
            self.pump(.74)
        self.sample('approach')


def water_room(p):
    p.pump(35, 'SET_OBJECTIVE_SHOW VJUN2_OBJ1')
    # Walk through the hall door. Its opentarget creates the three
    # opponents, their death counter and Kyle's companion script.
    for n, y in enumerate((2222, 2274)):
        send(p.clients[n], f'setviewpos 1320 {y} 220 0')
        p.pump(.74)
    p.walk({0: (1770, 2225), 1: (1770, 2271)})
    p.pump(6, 'vjun2/kyleFight1 executed')
    p.walk({0: (1798, 1856), 1: (1850, 1856)})
    p.allow_down = p.fighting = True
    p.pump(74, 'vjun2/endKyleFight1 executed')
    p.fighting = False
    p.pump(18, 'canuselockeddoornow1')
    p.until(lambda: all(int(p.latest[n][4]) > 0 for n in (0, 1)), 24)
    p.allow_down = False
    p.sample('fight complete')
    p.walk({0: (1794, 2248), 1: (1846, 2248)}, 8)
    p.walk({0: (1390, 2228), 1: (1390, 2268)})
    p.offset += len(p.log())
    send(p.lead, 'campaign jar_campaign_save 2')
    p.pump(8, 'Campaign checkpoint saved 2, .* bytes, 2 players')
    p.pump(.25)
    # Stand side by side on the approach trigger, leaving room on both
    # sides. After reloading, try again closer to the switch.
    for y, gap in ((1942, 26), (1910, 23)):
        p.offset += len(p.log())
        if y == 1910:
            send(p.lead, 'campaign jar_campaign_load 2')
            p.pump(40, 'Campaign checkpoint restored 2, 2 returning, 2 players')
            p.pump(.5)
        p.walk({0: (1412 - gap, y), 1: (1412 + gap, y)})
        p.sample('waiting')
        p.pump(5, 'vjun2/usedoornow executed')
        p.pump(12, 'vjun2/player_near_me executed')
        p.pump(7, r'use\( "kyleDoor1"')
        p.sample('door open')
        assert all(abs(p.xyz(n)[1] - y) < 30 for n in (0, 1))
    # Enter the encounter with both players. Reaching the trigger
    # takes camera control, so the expected result is the script cue.
    p.targets = {0: (1393, 1676), 1: (1431, 1676)}
    p.pump(7, 'vjun2/pipeEncounter executed')
    p.targets = {}
    # The runner must find all four actors before sending its opening cues.
    p.pump(3, 'signal[(] "waterkyle go"')
    lines = p.log().splitlines()
    for name in ('npc_waterKyle1', 'npc_waterPlayer1', 'npc_tempKyle', 'npc_fakePlayer2'):
        assert any(name + '(' in row and 'waitsignal(' in row for row in lines), name
    p.pump(67, r'use\( "pipeClipModelHurt"')
    p.pump(10, 'Campaign scene idle')
    p.pump(1)
    p.sample('in pump room')

    def pull(n, target, pump):
        p.controller = n
        p.hold('look ' + target, .2)
        p.hold('forcepull ' + target, .22)
        p.pump(3, f'Pump{pump}_Forcebrush_nix executed')
        p.sample(f'pump {pump}')

    p.walk({0: (1308, 730), 1: (1392, 988)})
    pull(0, '1164 800 268', 1)
    p.walk({1: (1372, 1012)})
    pull(1, '1232 1013 268', 2)
    p.walk({1: (1350, 1320), 0: (1386, 954)})
    p.offset += len(p.log())
    pull(1, '1173 1238 268', 3)
    p.pump(6, 'water_remove_dan executed')
    p.pump(41, 'Campaign scene idle')
    p.pump(10, r'npc_tempKyle.*use\( "kyle_block"')
    p.pump(4, 'npc_tempKyle.*BS_FOLLOW_LEADER')
    assert any(x > 1620 and z > 490 for x, y, z in p.actors(19))
    p.sample('Kyle in upper vent')


def summit(p):
    p.pump(45, 'SET_OBJECTIVE_SHOW VJUN3_OBJ1')
    p.start(-9528, 58, 2200, 270)
    p.offset += len(p.log())
    p.walk({0: (-9554, -288), 1: (-9502, -288)})
    p.sample('boarded')
    p.pump(13, 'Campaign checkpoint saved 0, .* bytes, 2 players')

    def exit_lift():
        p.until(lambda: all(p.xyz(n)[2] > 3725 for n in (0, 1)), 10)
        p.walk({0: (-9210, -314), 1: (-9210, -262)})
        p.sample('upper corridor')
        assert all(p.xyz(n)[2] > 3680 for n in (0, 1))

    exit_lift()
    p.offset += len(p.log())
    send(p.lead, 'campaign jar_campaign_load 0')
    p.pump(40, 'Campaign checkpoint restored 0, 2 returning, 2 players')
    p.until(lambda: all(3100 < p.xyz(n)[2] < 3600 for n in (0, 1)), 3)
    p.sample('restored in motion')
    exit_lift()


def ice(p):
    p.skip_to('SET_OBJECTIVE_SUCCEEDED HOTH2_OBJ1')
    p.start(6484, -5896, 538, 270)
    for n, x in enumerate((6458, 6510)):
        p.walk({n: (x, -6200)})
        p.sample('boarded')
        p.until(lambda: p.xyz(n)[2] > 943, 12)
        p.walk({n: (x, -6390)})
        p.sample('off lift')
        if n == 0:
            assert p.xyz(1)[2] < 600
            p.pump(8)  # Allow the automatic return trip.
    assert all(p.xyz(n)[1] < -6320 and p.xyz(n)[2] > 900 for n in (0, 1))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('game-data', 'build', 'package', 'results'):
        parser.add_argument('--' + name, type=Path, required=True)
    routes = {'hoth2': ice, 'vjun2': water_room, 'vjun3': summit}
    parser.add_argument('--maps', choices=routes, nargs='+', default=list(routes))
    parser.add_argument('--rate', type=int, choices=(20, 25, 30, 40, 50, 60), default=40,
                        help='Server tick rate for testing the vent jump and moving platforms')
    args = parser.parse_args()
    args.players = 2
    args.results.mkdir(parents=True, exist_ok=True)
    summary = {}
    for name in args.maps:
        with mission(args, name, sv_fps=args.rate) as server:
            party = Riders(server)
            routes[name](party)
            summary[name] = dict(rate=args.rate, frames=party.frames, positions=party.samples)
        (args.results / 'result.json').write_text(json.dumps(summary, indent=2) + '\n', encoding='utf-8')


if __name__ == '__main__':
    ensure_test_desktop()
    main()
