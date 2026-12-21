"""Observe live campaign scaling on an isolated server with changing connections."""
import collections
import json
import math
import re

from jar_test_desktop import ensure_test_desktop
from mp_campaign_play import Party, arena, mission
from mp_local_lab import arguments
from mp_network_smoke import send


class LiveParty(Party):
    def __init__(self, server):
        self.arrivals = 0
        self.steps = []
        super().__init__(server, 1)
        send(self.lead, 'god')
        self.pump(.45)

    def action(self, n):
        if self.command == 'move 0 0 0':
            return 'look -3900 0 52'
        return super().action(n)

    def join(self):
        self.arrivals += 1
        seat = len(self.clients)
        guest = self.server.join(f'Guest{self.arrivals}', ('kyle/default', 'single_1', '4', str(seat + 1)))
        self.clients.append(guest)
        self.frames.append(0)
        guest[2].request('watchlife')
        guest[2].request('arsenal')
        send(guest, 'god')
        self.pump(1.2)

    def leave(self):
        send(self.clients.pop(), 'disconnect')
        self.frames.pop()
        self.latest.pop(len(self.clients))
        self.entering.discard(len(self.clients))
        self.pump(.8)

    def reload(self):
        send(self.lead, 'campaign jar_campaign_save 1')
        self.pump(10, 'Campaign checkpoint saved 1,')
        self.pump(.5)
        self.offset += len(self.log())
        send(self.lead, 'campaign jar_campaign_load 1')
        size = len(self.clients)
        self.pump(24, f'Campaign checkpoint restored 1, {size} returning, {size} players')
        self.pump(.8)

    def sample(self, label):
        log = self.server.command('jar_squad')
        found = re.findall(r'NPC (\d+) target -?\d+ action \w+ squad \d+ rank \d+ '
                           r'health (\d+)/(\d+) weapon \d+ origin (-?\d+) (-?\d+) (-?\d+)', log)
        actors = {int(n): tuple(map(int, values)) for n, *values in found}
        assert actors, log
        self.steps.append(dict(label=label, players=len(self.clients), actors=actors))
        (self.server.results / 'encounters.json').write_text(json.dumps(self.steps, indent=2) + '\n')
        return actors


def arrivals(args):
    # A party regrouping at a wall switch must leave the leader room to
    # turn back into the doorway. Check late joins and manual catch-up.
    class WalkParty(LiveParty):
        action = Party.action

    with mission(args, 'kor1', fixture=lambda mod: arena(mod, 'kor1', [])) as server:
        party = WalkParty(server)

        def check():
            x, y, _ = party.position()
            yaw = math.radians(float(party.latest[0][8]))
            points = [(x, y)]
            for n in range(1, len(party.clients)):
                u, v = map(float, party.latest[n][19].split(',')[:2])
                forward = (u-x)*math.cos(yaw) + (v-y)*math.sin(yaw)
                assert forward < -30 and math.hypot(u-x, v-y) <= 97, (yaw, points, u, v)
                assert all(max(abs(u-a), abs(v-b)) >= 31 for a, b in points)
                points.append((u, v))

        send(party.lead, 'setviewpos 320 0 25 0')
        party.pump(.85)
        for _ in range(3):
            party.join()
            check()
        send(party.lead, 'setviewpos -450 20 25 117')
        party.pump(.85)
        for guest in party.clients[1:]:
            send(guest, 'campaign jar_campaign_catchup')
            party.pump(.25)
        check()
        x, y, z = party.position()
        party.hold(f'look {x-320} {y} {z+36}', .15)
        party.hold('move 127 0 0', .8)
        assert party.position()[0] < x - 100, (x, party.position())
        assert 'MOD_TELEFRAG' not in party.log()
        print('Three guests arrived behind the leader and left the exit clear.')


def soldiers(args):
    actors = [('Stormtrooper', '', 930, y) for y in (-465, -155, 155, 465)]
    actors += [('Stormtrooper', '"NPC_targetname" "one_actor" "health" "140"', 960, 810),
               ('Stormtrooper', '"NPC_target" "death_once" "health" "145"', 960, -810),
               ('Jawa', '', -1500, 400)]
    with mission(args, 'hoth3', fixture=lambda mod: arena(mod, 'hoth3', actors), sv_zombietime=1) as server:
        server.command('set d_npcfreeze 1')
        party = LiveParty(server)

        def expect(label, count):
            rows = party.sample(label)
            actual = collections.Counter(row[1] for row in rows.values())
            assert actual == {30: count, 140: 1, 145: 1, 10: 1}, (label, actual)
            return rows

        original = expect('solo', 4)
        # Let the guards reach the ground without acquiring a target.
        # Population must not depend on the patrol's recognition delay.
        send(party.lead, 'notarget')
        party.pump(.2)
        server.command('set d_npcfreeze 0')
        party.pump(1.5)
        server.command('set d_npcfreeze 1')
        send(party.lead, 'notarget')
        party.pump(.2)
        for count in (6, 7, 8):
            party.join()
            full = expect('join', count)
            # The new guards must not receive the players' locations.
            report = server.command('jar_squad')
            patrol = re.findall(r'NPC \d+ target (-?\d+) [^\n]*health 30/30 ', report)
            assert patrol == ['-1'] * count, report
        # Strike from the outside of the most distant reinforcement. The
        # entire party looks away on departure so unseen support can retire.
        _, _, x, y, z = max((row for n, row in full.items() if n not in original), key=lambda row: row[2])
        send(party.lead, f'setviewpos {x+45} {y} {z+3} 180')
        party.pump(.45)
        # A glancing first swing can leave the trooper wounded. Keep
        # attacking that single target until its death is recorded.
        party.command = f'gunshot 3 1 {x} {y} {z+25} 0 0 0'
        party.pump(3, 'MOD_SABER')
        party.command = 'move 0 0 0'
        send(party.lead, 'setviewpos -480 0 25 180')
        party.pump(.8)
        survivors = expect('defeated', 7)
        assert set(original) <= set(survivors)
        health = sorted(row[:2] for row in survivors.values())
        assert 'MOD_SABER' in party.log() and 'MOD_TELEFRAG' not in party.log()
        party.reload()
        assert sorted(row[:2] for row in expect('restored', 7).values()) == health
        for _ in range(3):
            party.leave()
        expect('alone', 4)
        party.reload()
        expect('still alone', 4)
        for _ in range(3):
            party.join()
        party.pump(1)
        assert sorted(row[:2] for row in expect('returned', 7).values()) == health
        assert 'MOD_TELEFRAG' not in party.log()
        print('Ordinary troops 4, 6, 7, 8. Named actors unchanged. Defeated support stayed gone.')


def duel(args):
    actors = [('Tavion_New', '"NPC_targetname" "npc_tavion_firstboss_LS" "spawnflags" "1" "health" "500"', 700, 0),
              ('Tavion_New', '"NPC_targetname" "intro_enemy" "health" "500"', 700, 400)]
    with mission(args, 'kor2', fixture=lambda mod: arena(mod, 'kor2', actors), sv_zombietime=1) as server:
        server.command('set d_npcfreeze 1')
        party = LiveParty(server)

        def check(label):
            boss, other = sorted(party.sample(label).values(), key=lambda row: row[3])
            assert other[:2] == (500, 500)
            expected = 500 + 175 * (len(party.clients) - 1)
            assert boss[:2] == ((wounded * expected + 250) // 500, expected), (label, boss, wounded)
            return boss

        wounded = 500
        _, _, x, y, z = check('start')
        send(party.lead, f'setviewpos {x-42} {y} {z+2} 0')
        party.hold(f'look {x} {y} {z+24}', .4)
        party.hold(f'gunshot 3 1 {x} {y} {z+30} 0 0 0', .55)
        party.pump(.65)
        wounded = min(row[0] for row in party.sample('hurt').values())
        assert 1 < wounded < 500
        for _ in range(3):
            party.join()
            check('join')
        party.reload()
        check('restored')
        for _ in range(3):
            party.leave()
            check('leave')
        print('Boss retained its wound through all party sizes and a reload', wounded)


def rescue(args):
    actors = [('Monster_Rancor', '"NPC_targetname" "npc_rancor1" "spawnflags" "48"', 900, -450),
              ('spawner', '"NPC_type" "rancor" "NPC_targetname" "the_rancor"', 900, 0),
              ('Monster_Rancor', '"NPC_targetname" "other"', 900, 450)]
    with mission(args, 't2_rancor', fixture=lambda mod: arena(mod, 't2_rancor', actors),
                 sv_zombietime=1, d_npcfreeze=1) as server:
        party = LiveParty(server)

        def check(label):
            first, replacement, ordinary = sorted(party.sample(label).values(), key=lambda row: row[3])
            expected = 2000 + 700 * (len(party.clients) - 1)
            assert first[:2] == replacement[:2] == (expected, expected), (label, first, replacement)
            assert ordinary[:2] == (2000, 2000), (label, ordinary)

        check('start')
        for _ in range(3):
            party.join()
            check('join')
        party.reload()
        check('restored')
        for _ in range(3):
            party.leave()
            check('leave')
        print('Both rescue Rancors followed the party size. The unrelated creature stayed at 2000.')


if __name__ == '__main__':
    ensure_test_desktop()
    options = arguments()
    options.players = 4
    arrivals(options)
    soldiers(options)
    duel(options)
    rescue(options)
