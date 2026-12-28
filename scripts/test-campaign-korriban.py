"""Play both multiplayer finale routes with the native network test clients.

A synthetic mission arrival and three setup positions place the party on the
route to the tomb. Doors, saved worlds, boss phases, attacks and the result
menu use the normal game code. No health or objective commands are used.
"""
import argparse
from copy import copy
import json
import math
from pathlib import Path
import re
import time

from jar_test_desktop import ensure_test_desktop
from mp_campaign_play import KorribanRemix, Party, blade_vectors, mission
from mp_campaign_rules import party_items
from mp_network_smoke import player_origin, send


STYLES = {1: 'fast', 2: 'medium', 3: 'strong'}


def finale_menu(wire, seat, size):
    """Verify who controls the party during the fight and return the final menu."""
    party = sum(1 << (4 * n) for n in range(size))
    rows = re.findall(r'jar_mission "([0-9 -]+)" (\d+) \d+ (\d+)', wire)
    assert rows and int(rows[-1][2]) & 0x1111 == party, seat
    for raw, actions, roles in rows:
        if int(roles) & 0x1111 != party:
            continue  # A cold restore can start without the last guest.
        # A downed host can lose the lead while retaining decisions and saves.
        assert int(roles) & 0x4444 == 4, (seat, roles)
        assert int(raw.split()[8]) == int(seat == 0), (seat, raw)
        if size > 1:
            assert bool(int(actions) & 16) == (seat == 0 and bool(int(actions) & 8)), (seat, actions)
    return list(map(int, rows[-1][0].split()))


def stair_approach(seat, origin, target=None):
    """Walk around the altar's side ledge on the way in or out."""
    x, y, z = origin
    offset = x - 14112
    side = -1 if offset < 0 else 1
    # There is a 112-unit rise from the floor. A target already down
    # on the floor, or a player on the stairs, needs no intervention.
    if z > -3234 or abs(offset) < 150:
        return None
    if target is not None:
        tx, ty, tz = target
        if ty > -1290 or abs(tx-14112) > 196 or tz < -3220 or tz-z < 44:
            return None
    elif y >= -1195:
        return None
    # Clear the altar's projecting corners, then pass between the side
    # pillars and the steps. Separate lanes prevent teammates blocking
    # each other on the approach. Use ordinary movement all the way.
    if y < -1440 and abs(offset) < 305:
        return 14112 + side * 359, min(y, -1640)
    if y < -1290:
        return 14112 + side * 319, -1280
    if y < -1195:
        return 14112 + side * 220, -1100
    return 14112 + (seat * 2 - 3) * 29, -1100


def check_pit_falls(text, players):
    # The map removes some duelists later. Until then a fighter thrown
    # into the pit must not continue fighting through lethal damage.
    # Ignore players, who can legitimately respawn, and reset on load.
    falls = 0
    for section in text.split('Campaign ready kor2,'):
        recent = {}
        for tick, actor in re.findall(r'(\d+): client:(\d+) health:\d+ damage:7777 armor:', section):
            tick, actor = int(tick), int(actor)
            if actor < players:
                continue
            falls += 1
            hits = recent.setdefault(actor, [])
            hits.append(tick)
            assert len(hits) < 3 or tick - hits[-3] > 1000, ('repeated pit damage', actor, hits[-3:])
    return falls


def saber_wounds(text, players):
    # These are the totals presented to G_Damage. Armor, hit location and
    # party size can still affect the amount taken from a player's health.
    impacts = re.findall(r'Campaign saber (-?\d+): actor (\d+) victim (\d+) raw (\d+) wound (\d+)'
                         r'(?: motion (\w+) move -?\d+ anim -?\d+)?', text)
    totals = [dict(contacts=0, limited=0, suppressed=0, peakRaw=0, peakWound=0, byMotion={})
              for _ in range(players)]
    for line in impacts:
        _, actor, seat, raw, wound = map(int, line[:5])
        assert actor >= players and seat < players and 0 <= wound <= raw, line
        row = totals[seat]
        row['contacts'] += 1
        row['limited'] += int(wound < raw)
        row['suppressed'] += int(wound == 0)
        row['peakRaw'] = max(row['peakRaw'], raw)
        row['peakWound'] = max(row['peakWound'], wound)
        motion = line[5] or 'unspecified'
        group = row['byMotion'].setdefault(motion, dict(contacts=0, peak=0))
        group['contacts'] += 1
        group['peak'] = max(group['peak'], wound)
    return totals


class Duel(Party):
    def __init__(self, server, size, *, profiles=False):
        self.moves = {}
        self.seen = set()
        # Anonymous seats receive fresh identities on a new server.
        appearances = {n: ('kyle/default', 'single_1', '4', str(n+1)) for n in range(size)} if profiles else None
        super().__init__(server, size, allow_down=True, appearances=appearances)

    def action(self, n):
        return self.moves.get(n, super().action(n))

    def target(self, n):
        pos = [float(x) for x in self.latest[n][19].split(',')[:3]]
        rows = self.clients[n][2].request('arsenal').split()[3].split(';')
        candidates = []
        for row in rows:
            e = row.split(',')
            if e[0] != 'npc' or int(e[14]) & 258 or int(e[2]) not in (1, 2, 3):
                continue
            xyz = tuple(map(float, e[5:8]))
            if xyz[0] > 13200 and xyz[1] < 200:
                self.seen.add(int(e[13]))
                candidates.append((math.dist(pos, xyz), xyz))
        return min(candidates) if candidates else None

    def sample_fight(self, attempt, phase, issued):
        # A phase can time out because the party cannot reach the target
        # even when the actor and its script are still running. Observe
        # health, positions, gear and current moves without changing them.
        seats = []
        for n, client in enumerate(self.clients):
            frame = self.latest[n]
            saber = client[2].request('saberstate').split()
            assert saber[0] == 'saberstate' and int(saber[3]) == n
            seats.append(dict(seat=n, time=int(frame[1]), health=int(frame[4]),
                              origin=list(map(float, frame[19].split(',')[:3])),
                              move=saber[5], remaining=int(saber[7]),
                              stats=client[2].request('campaignstats').split()[1:],
                              target=self.target(n), input=issued.get(n)))
        roster = self.server.command('jar_squad')
        nearby = []
        for line in roster.splitlines():
            point = re.search(r'origin (-?\d+) (-?\d+) (-?\d+)', line)
            if point and int(point[1]) > 13200 and int(point[2]) < 200:
                nearby.append(line.strip())
        path = self.server.results / 'tomb-combat.jsonl'
        with path.open('a', encoding='utf8') as output:
            output.write(json.dumps(dict(attempt=attempt, phase=phase, seats=seats, actors=nearby)) + '\n')

    def fight(self, until, timeout=75, *, altar=False, trace=None):
        tick = 0
        ward = 0
        observe_at = 0
        end = time.monotonic() + timeout
        while not re.search(until, (events := self.log()), re.I):
            t = int(self.latest[0][1])
            if not ward and 'Campaign Sith sword recharge started' in events:
                ward = t + 14050
                # A large party can reach the recharge near the end of
                # its first combat window. Give the fight after the ward
                # the same time allowance, once per attempt.
                end = time.monotonic() + 14.05 + timeout
            assert time.monotonic() < end, (until, self.position())
            self.moves.clear()
            for n in range(len(self.clients)):
                if int(self.latest[n][4]) <= 0:
                    continue
                enemy = self.target(n)
                if not enemy:
                    continue
                distance, (x, y, z) = enemy
                if t < ward:
                    # Stop attacking the shield. Run around the inner aisle
                    # with party members spaced a quarter circle apart.
                    angle = n * math.pi / 2 + (t-ward) / 1150
                    a, b = 14112 + 227*math.cos(angle), -790 + 335*math.sin(angle)
                    # Running straight towards the circle can pin both
                    # players against a ledge for the entire ward.
                    origin = list(map(float, self.latest[n][19].split(',')[:3]))
                    a, b = stair_approach(n, origin) or (a, b)
                    self.moves[n] = f'gunshot 3 0 {a} {b} {origin[2]+28} 127 0 0'
                    continue
                if altar:
                    origin = list(map(float, self.latest[n][19].split(',')[:3]))
                    waypoint = stair_approach(n, origin, (x, y, z))
                    if waypoint:
                        self.moves[n] = f'gunshot 3 0 {waypoint[0]} {waypoint[1]} {origin[2]+28} 127 0 0'
                        continue
                forward = 127 if distance > 65 else 50 if distance > 48 else -34 if distance < 36 else 0
                right = 0 if distance > 76 else (1 if n % 2 == 0 else -1) * (83 if tick % 42 < 21 else -76)
                self.moves[n] = f'gunshot 3 1 {x} {y} {z+34} {forward} {right} 0'
            if trace and t >= observe_at:
                self.sample_fight(*trace, self.moves)
                observe_at = t + 1200
            self.pump(.09)
            tick += 1
            if all(int(row[4]) <= 0 for row in self.latest.values()):
                self.moves.clear()
                return False
        self.moves.clear()
        self.pump(.25)
        return True

    def styles(self):
        return [STYLES.get(int(c[2].request('campaignstats').split()[3])) for c in self.clients]

    def choose_styles(self, requested):
        # A toggle can arrive on a tick that was already processed.
        # Wait for a new snapshot before deciding whether to send another.
        for _ in range(7):
            current = self.styles()
            if current == requested:
                return
            for n, wanted in enumerate(requested):
                if current[n] != wanted:
                    send(self.clients[n], 'stance 6148 4816 -3768')
            self.pump(.65)
        assert self.styles() == requested, (requested, self.styles())

    def tomb(self, side, styles=None):
        self.skip_to('KOR2_OBJ1')
        if styles:
            self.choose_styles(styles)
        send(self.lead, 'setviewpos 6148 4816 -3768 270')
        self.pump(8, f'master_fight_{side}')
        send(self.lead, 'setviewpos 9856 2672 -2432 0')
        self.pump(7, 'KOR2_OBJ2')
        send(self.lead, 'setviewpos 14112 1712 -3104 270')
        self.pump(8, 'Script scripts/kor2/open_doors')
        self.pump(.5)
        # Walk through the door's approach and the autosave trigger.
        self.hold('gunshot 3 0 14112 512 -3100 127 0 0', 4.4)
        self.pump(9, 'Campaign checkpoint saved 0')
        self.pump(12, f'encounter1_{side[0]} executed')
        self.pump(155, f'firsttavion{side[0]}s_spawn executed')
        self.pump(8, 'Campaign scepter (?:beam|slam) started')
        attack = 'beam fired' if 'Campaign scepter beam started' in self.log() else 'slam landed'
        self.pump(.12)
        send(self.lead, 'campaign jar_campaign_save 1')
        self.pump(9, 'Campaign checkpoint saved 1')
        self.pump(.25)
        # Reconnect into the live warmup. It must fire once and retire.
        self.offset += len(self.log())
        send(self.lead, 'campaign jar_campaign_load 1')
        self.pump(28, 'Campaign checkpoint restored 1')
        self.pump(5, 'Campaign scepter ' + attack)
        assert not re.search('Campaign scepter (?:beam|slam) started', self.log())
        assert self.log().count('Campaign scepter ' + attack) == 1

    def guest_gear(self):
        pack = self.clients[-1][2].request('campaignpack').split()
        # Scepter hits can change armor and health during the join.
        return dict(ammo=list(map(int, pack[1:4])), weapons=int(pack[6]), items=int(pack[7]),
                    style=self.styles()[-1])

    def tavion_health(self, limit):
        # Only count a living boss in the tomb, not a cinematic double.
        pattern = rf'NPC (\d+) target -?\d+ .*?health (\d+)/{limit} weapon .*?origin 1[34]\d{{3}} -\d+ '
        row, = re.findall(pattern, self.server.command('jar_squad'))
        return tuple(map(int, row))

    def save_after_departure(self, branch, expected):
        """Save three players with a fourth character and an injured boss on file."""
        self.server.command('set g_debugDamage 2')
        actor, hp = self.tavion_health(820)
        assert hp == 820
        if not self.fight(rf'client:{actor} health:820 damage:[1-9]', timeout=35):
            raise AssertionError('Party fell before the first wound')
        self.pump(.72)  # Let the last swing finish.
        who, hp = self.tavion_health(820)
        assert who == actor and 40 < hp < 820, (who, hp)
        assert all(int(self.latest[i][4]) > 0 for i in range(4))
        assert self.guest_gear() == expected and not self.entering
        send(self.clients.pop(), 'disconnect')
        self.frames.pop()
        del self.latest[3]
        # Nearest whole point for the three-player limit. Scaling back
        # from this rounded value alone can add or lose a point.
        reduced = (hp * 680 + 410) // 820
        label = 'Campaign boss npc_tavion_firstboss_' + branch.upper()
        self.pump(4, f'{label} players 3 health {reduced}/680')
        self.pump(.25)
        assert self.tavion_health(680) == (actor, reduced)
        send(self.lead, 'campaign jar_campaign_save 3')
        self.pump(9, 'Campaign checkpoint saved 3, .*?, 3 players')
        self.pump(.25)
        assert self.tavion_health(680) == (actor, reduced)
        print('Boss health before departure and at save', hp, reduced, flush=True)
        return hp, reduced

    def load_tomb(self, slot, saved_players, cast=None):
        self.offset += len(self.log())
        count = len(self.clients)
        returning = min(saved_players, count)  # The same profiles return in order.
        send(self.lead, f'campaign jar_campaign_load {slot}')
        self.pump(27, f'Campaign checkpoint restored {slot}, {returning} returning, {count} players')
        if cast:
            self.pump(7, 'Campaign scepter ' + cast)
            assert self.log().count('Campaign scepter ' + cast) == 1
            assert not re.search('Campaign scepter (?:beam|slam) started', self.log())
        else:
            self.pump(.35)
        return returning

    def check_full_restore(self, branch, wound, gear):
        """All four players are connected but only three bodies were saved."""
        boss = 'Campaign boss npc_tavion_firstboss_' + branch.upper()
        limits = re.findall(boss + r' players (\d+) health (\d+)/(\d+)', self.log())
        assert limits == [('4', str(wound[0]), '820')], limits
        assert self.tavion_health(820)[1] == wound[0]
        assert self.guest_gear() == gear and not self.entering
        assert all(int(self.latest[i][4]) > 0 for i in range(4))
        gap = min(math.dist(player_origin(self.latest[i]), player_origin(self.latest[3])) for i in range(3))
        assert gap < 256, gap
        return round(gap, 2)

    def rejoin_tomb(self, branch, expected, wound=None):
        """Wait for a partial restore before reconnecting the last saved character."""
        seat = len(self.clients)
        slot = 3 if wound else 1
        assert f'Campaign checkpoint restored {slot}, {seat} returning, {seat} players' in self.log()
        boss = 'Campaign boss npc_tavion_firstboss_' + branch.upper()
        # Tavion starts with 400 health and gains 35% per additional player.
        before, after = 400 + 140 * (seat-1), 400 + 140 * seat
        health = after
        changes = [(str(seat), str(before), str(before))]
        if wound:
            health, reduced = wound
            # No scaling event on a restore with the same party size.
            assert self.tavion_health(before)[1] == reduced
            changes = []
        else:
            self.pump(3, f'{boss} players {seat} health {before}/{before}')
        guest = self.server.join(f'Crew{seat}', ('kyle/default', 'single_1', '4', str(seat+1)))
        self.clients.append(guest)
        assert [c[3]['slot'] for c in self.clients] == list(range(seat + 1))
        self.frames.append(0)
        guest[2].request('watchlife')
        guest[2].request('arsenal')
        self.pump(4, f'{boss} players {seat+1} health {health}/{after}')
        self.pump(.45)
        views = [c[2].request('campaignrules').split() for c in self.clients]
        gear = self.guest_gear()
        gap = min(math.dist(player_origin(self.latest[n]), player_origin(self.latest[seat])) for n in range(seat))
        limits = re.findall(boss + r' players (\d+) health (\d+)/(\d+)', self.log())
        print('Tomb guest', gear, 'saved', expected, 'distance', round(gap), 'boss', limits, flush=True)
        assert limits == changes + [(str(seat+1), str(health), str(after))], limits
        assert all(row == views[0] for row in views) and '1' in views[0][2], views
        assert gear == expected and gear['style'] and gear['weapons'] & (1 << 3), (gear, expected)
        assert self.frames[seat] and int(self.latest[seat][4]) > 0 and gap < 256, gap
        return dict(seat=seat, gear=gear, distance=round(gap, 2), rules=views[0][1], boss=limits)

    def result_rows(self, expected):
        status = self.server.command('jar_campaign_status')
        assert f'ending {expected}' in status
        index = (self.server.mod / 'campaign' / 'slot-0.txt').read_text().split()
        assert index == ['kor2', '34', str(len(self.clients))], index
        rows = []
        for n in range(len(self.clients)):
            wire = (self.server.results / f'Crew{n}-wire.log').read_text(errors='replace')
            row = finale_menu(wire, n, len(self.clients))
            assert row[5:8] == [expected, expected, 0] and row[-1] == -1, row
            assert (row[2] | row[3] << 32).bit_count() == 34
            rows.append(row)
        return rows

    def await_regroup(self, cue):
        # Kyle spawns before the camera releases the party. A player
        # knocked down during the scepter fight can still be waiting
        # for regroup then. Light side spawns its boss after release.
        self.pump(5, re.escape(cue) + r'[\s\S]*?Campaign scene idle')
        start = self.frames.copy()
        end = time.monotonic() + 4
        while not all(self.frames[n] > previous and int(self.latest[n][4]) > 0
                      for n, previous in enumerate(start)):
            assert time.monotonic() < end, ('regroup', self.frames, self.latest)
            self.pump(.05)

    def final_phase(self, branch, attempt, args, remix):
        """Optionally retry the last opponent without replaying the first boss."""
        spawn = 'kyleboss_spawn executed' if branch == 'ds' else 'tavion_ragnos_spawn executed'
        self.pump(175, spawn)
        cue = f'script scripts/kor2/midboss_{branch}_2 executed'
        if args.phase_reloads:
            assert self.log().lower().count(cue) == 1
            self.await_regroup(cue)
            send(self.lead, 'campaign jar_campaign_save 2')
            self.pump(9, 'Campaign checkpoint saved 2')
            self.pump(.25)
            saved = {p.name: p.read_bytes() for p in (self.server.mod / 'campaign').glob('slot-2*')}
            assert 'slot-2.txt' in saved and any(n.endswith('-commit.dat') for n in saved)
        for trial in range(1, max(1, args.phase_reloads) + 1):
            tag = 'final'
            if args.phase_reloads:
                self.offset += len(self.log())
                send(self.lead, 'campaign jar_campaign_load 2')
                self.pump(27, f'Campaign checkpoint restored 2, {args.players} returning')
                self.pump(.25)
                tag = f'final-{trial}'
                remix.check(self, 'kor2', f'{tag}-attempt-{attempt}', slot=2)
                assert all((self.server.mod / 'campaign' / k).read_bytes() == v for k, v in saved.items())
                print(branch, 'final checkpoint', attempt, trial, flush=True)
            won = self.fight(f'endgame_{branch}(?:_2)? executed by', altar=branch == 'ls',
                             trace=(attempt, tag) if args.trace_fights else None)
            if args.phase_reloads:
                assert cue not in self.log().lower() and spawn not in self.log()
                assert 'KOR2_OBJ1' not in self.log() and 'Campaign scepter ' not in self.log()
            if won:
                return trial
            self.pump(7, 'Campaign failed')
        return 0

    def ending(self, side, *, resumed=False):
        expected = 1 if side == 'light' else 2
        self.pump(360, 'Campaign exit SET_CLOSINGCREDITS')
        self.pump(1)
        assert self.log().count('Campaign exit SET_CLOSINGCREDITS') == 1
        # A final-phase reload starts after the one verified handoff.
        for phase, count in (('midboss', int(not resumed)), ('endgame', 1)):
            assert self.log().lower().count(f'script scripts/kor2/{phase}_{side[0]}s_2 executed') == count
        rows = self.result_rows(expected)

        def saves():
            return {p.name: p.read_bytes() for p in (self.server.mod / 'campaign').glob('slot-*')}

        # A duplicate continue, restart or save cannot regrant the ending.
        completed = saves()
        self.offset += len(self.log())
        send(self.lead, f'campaign jar_campaign_choose {rows[0][0]} {rows[0][1]}')
        self.pump(.3)
        send(self.lead, 'campaign jar_campaign_restart')
        self.pump(.3)
        send(self.lead, 'campaign jar_campaign_save 9')
        self.pump(.6)
        assert saves() == completed
        send(self.lead, 'campaign jar_campaign_load 0')
        self.pump(24, f'Campaign ready kor2, {len(rows)} places, 34 complete')
        self.pump(3)
        restored = self.result_rows(expected)
        assert [r[1:] for r in restored] == [r[1:] for r in rows]
        assert 'Campaign exit' not in self.log() and 'Campaign travel' not in self.log()
        assert 'KOR2_OBJ1' not in self.log() and saves() == completed
        return rows


def play(args, side):
    dark = side == 'dark'
    # Check the full table even for a late join with randomization off.
    remix = KorribanRemix(args.remix or ('0:0:0' if args.late_guest else None))
    pending_weapons = 0
    slot = 3 if args.save_after_drop else 1
    saved_players = args.players - int(args.save_after_drop)
    cast = None
    wound = None
    manual = {}
    if args.cold_resume:
        initial = copy(args)
        initial.results = args.results / 'warmup'
        with mission(initial, 'kor2', dark=dark, remix=args.remix) as server:
            first = Duel(server, args.players, profiles=True)
            remix.check(first, 'kor2', 'initial')
            first.tomb(side, args.styles)
            remix.check(first, 'kor2', 'warmup', slot=1)
            if args.late_guest:
                guest_gear = first.guest_gear()
                pending_weapons = guest_gear['weapons']
                expected = None if remix.rules.startswith('0:') else remix.rules
                full_items = party_items(first.clients, expected)
            cast = re.search(r'Campaign scepter (beam fired|slam landed)', first.log())[1]
            if args.save_after_drop:
                wound = first.save_after_departure(side[0] + 's', guest_gear)
            manual = {p.name: p.read_bytes() for p in (server.mod / 'campaign').glob(f'slot-{slot}*')}
            assert set(manual) == {f'slot-{slot}' + suffix for suffix in
                                   ('.txt', '-a.dat', '-a-commit.dat', '-a-entry.dat')}
            assert manual[f'slot-{slot}.txt'].split() == [b'kor2', b'33', str(saved_players).encode()]
        remix.cursor = 0

    def prepare(mod):
        for name, data in manual.items():
            (mod / 'campaign' / name).write_bytes(data)

    with mission(args, 'kor2', dark=dark, remix=args.remix, fixture=prepare) as server:
        if args.trace_fights:
            server.command('set g_debugDamage 2')
        if args.vectors:
            server.command('set d_JediAI 2')
        duel = Duel(server, args.players - int(args.late_guest), profiles=args.cold_resume)
        remix.check(duel, 'kor2', 'entry', places=args.players, pending_weapons=pending_weapons)
        branch = side[0] + 's'
        for attempt in range(1, args.attempts+1):
            if attempt == 1 and not args.cold_resume:
                duel.tomb(side, args.styles)
                returning = args.players
            else:
                returning = duel.load_tomb(slot, saved_players, None if wound else cast)
                if args.cold_resume:
                    assert all((server.mod / 'campaign' / k).read_bytes() == v for k, v in manual.items())
            stage = 'wounded' if wound else 'scepter'
            remix.check(duel, 'kor2', f'{stage}-{attempt}', slot=slot, places=args.players,
                        pending_weapons=pending_weapons, returning=returning)
            if args.late_guest and attempt == 1:
                before = party_items(duel.clients, expected)
                joined = duel.rejoin_tomb(branch, guest_gear, wound)
                assert party_items(duel.clients, expected) == full_items
                joined['preloaded'] = [i for i, flag in enumerate(before) if flag != full_items[i]]
                pending_weapons = 0
                if wound:
                    # Exercise a full-party retry even if the first fight succeeds.
                    returning = duel.load_tomb(slot, saved_players)
                    remix.check(duel, 'kor2', 'four-back', slot=slot, returning=returning)
            if wound:
                joined['retryDistance'] = duel.check_full_restore(branch, wound, guest_gear)
                assert party_items(duel.clients, expected) == full_items
            if args.styles:
                assert duel.styles() == args.styles, ('scepter', attempt, duel.styles())
            print(side, 'attempt', attempt, 'styles', duel.styles(), flush=True)
            if not duel.fight(f'midboss_{branch}(?:_2)? executed by',
                              trace=(attempt, 'scepter') if args.trace_fights else None):
                duel.pump(7, 'Campaign failed')
                continue
            final_trial = duel.final_phase(branch, attempt, args, remix)
            if final_trial:
                break
        else:
            raise AssertionError((side, 'party wiped'))
        watch = 'Campaign Sith sword recharge '
        assert duel.log().count(watch + 'started') == duel.log().count(watch + 'complete') == int(not dark)
        result = duel.ending(side, resumed=bool(args.phase_reloads))
        remix.check(duel, 'kor2', 'ending')
        report = dict(snapshots=duel.frames, result=result, attempts=attempt,
                      animations=sorted(duel.seen), recharges=int(not dark))
        if args.cold_resume:
            assert all((server.mod / 'campaign' / k).read_bytes() == v for k, v in manual.items())
            report['coldResume'] = dict(profiles=args.players, warmup=cast, manualPreserved=True)
        if args.late_guest:
            report['lateGuest'] = joined
            if wound:
                report['healthBeforeAndAfterDrop'] = wound
                report['healthFromRoundedValue'] = (wound[1] * 820 + 340) // 680
        if args.phase_reloads:
            report['finalCheckpointTrial'] = final_trial
        if args.trace_fights or args.vectors:
            text = (server.mod / 'qconsole.log').read_text(encoding='utf8', errors='replace')
            if args.trace_fights:
                report['saberWounds'] = saber_wounds(text, args.players)
                report['pitFalls'] = check_pit_falls(text, args.players)
            if args.vectors:
                report['vectors'] = blade_vectors(text)
        if args.styles:
            report['styles'] = args.styles
        if remix.checks:
            report['remix'] = remix.checks
        return report


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('game-data', 'build', 'package', 'results'):
        parser.add_argument('--' + name, type=Path, required=True)
    parser.add_argument('--players', type=int, choices=range(1, 5), default=4)
    parser.add_argument('--sides', choices=('light', 'dark'), nargs='+', default=['light', 'dark'])
    parser.add_argument('--styles', nargs='+', choices=tuple(STYLES.values()),
                        help='Choose one saber stance per seat and verify it on every scepter reload')
    parser.add_argument('--cold-resume', action='store_true',
                        help='Reopen the mid-attack manual save on a fresh server with the same characters')
    parser.add_argument('--late-guest', action='store_true',
                        help='Rejoin the last character after a cold restore and the first scepter hit')
    parser.add_argument('--save-after-drop', action='store_true',
                        help='Have player four leave after wounding Tavion, then save with three players')
    parser.add_argument('--vectors', action='store_true',
                        help='Record both blade trajectories and check contact and recovery diagnostics')
    parser.add_argument('--trace-fights', action='store_true',
                        help='Log the two boss encounters, including timeouts and failed attempts')
    parser.add_argument('--phase-reloads', type=int, choices=range(0, 7), default=0,
                        help='Save after the handoff and make up to this many attempts from slot 2')
    parser.add_argument('--attempts', type=int, default=3)
    parser.add_argument('--remix', metavar='FLAGS:SEED:MODE', help='Verify the same seed through combat and credits')
    args = parser.parse_args()
    if args.late_guest and (not args.cold_resume or args.players < 2):
        parser.error('--late-guest requires --cold-resume and at least two players')
    if args.save_after_drop and (not args.late_guest or args.players != 4):
        parser.error('--save-after-drop requires four players, --cold-resume and --late-guest')
    if args.styles and len(args.styles) != args.players:
        parser.error('Choose one style for each player')
    root = args.results
    root.mkdir(parents=True, exist_ok=False)
    report = {}
    for side in args.sides:
        args.results = root / side
        report[side] = play(args, side)
        (root / 'result.json').write_text(json.dumps(report, indent=2) + '\n')
        print(side, report[side], flush=True)


if __name__ == '__main__':
    ensure_test_desktop()
    main()
