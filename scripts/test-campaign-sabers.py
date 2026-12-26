"""Test Hoth, Vjun, Taspir and Korriban encounters with a native MP server.

The fixture loads a synthetic mission checkpoint and positions the leader near
the encounter. All interactions use ordinary networked player inputs. No map
scripts, damage callbacks, actor spawns or objectives are forced.
"""
import argparse
import json
import math
import re
from pathlib import Path

from jar_test_desktop import ensure_test_desktop
from mp_campaign_play import Party, mission
from mp_campaign_rules import party_items, remix_setting
from mp_network_smoke import send


class HothParty(Party):
    def __init__(self, server, size):
        self.moves = {}
        super().__init__(server, size, allow_down=True)

    def duel(self):
        # Only the approach is positioned. Walk through the second trigger
        # so the level spawns the duel and its cinematic doubles in order.
        send(self.lead, 'setviewpos 8450 -1390 -150 270')
        self.pump(8, 'spawn_bossintrojaden executed by NPC npc_alora')
        self.pump(.9)
        self.hold('look 8460 -1740 -143', .18)
        self.hold('move 127 0 0', .94)
        self.pump(10, 'endbattle1 executed')
        self.pump(70, 'SET_PAINSCRIPT.*hoth3/preOutro')
        self.pump(6, 'Campaign scene idle')
        for tick in range(800):
            if 'scripts/hoth3/outro executed' in self.log().lower():
                break
            self.moves.clear()
            assert any(int(row[4]) > 0 for row in self.latest.values()), 'Party wiped in the duel'
            for n, row in self.latest.items():
                if int(row[4]) <= 0:
                    continue
                targets = [v for v in self.actors(37, viewer=n) if v[0] > 7950]
                if not targets:
                    continue
                pos = tuple(map(float, row[19].split(',')[:3]))
                x, y, z = min(targets, key=lambda v: math.dist(v, pos))
                d = math.dist((x, y, z), pos)
                forward = 127 if d > 68 else 60 if d > 48 else -40 if d < 33 else 0
                right = 0 if d > 76 else (72 if tick % 48 < 24 else -72) * (-1 if n % 2 else 1)
                self.moves[n] = f'gunshot 3 1 {x} {y} {z+33} {forward} {right} 0'
            self.pump(.09)
        else:
            raise AssertionError('The fight did not trigger the ending scene')
        self.moves.clear()

    def action(self, n):
        return self.moves.get(n, super().action(n))


def hoth(args):
    with mission(args, 'hoth3', remix=args.remix) as server:
        party = HothParty(server, args.players)
        party.pump(1)
        party_items(party.clients, args.remix)
        party.duel()
        party.pump(95, 'Campaign ready academy3,')
        before = party.frames.copy()
        party.pump(2)
        log = party.log()
        assert 'scripts/hoth3/preoutro executed' in log.lower()
        assert log.lower().count('scripts/hoth3/outro executed') == 1
        for actor in ('npc_aloraend1', 'npc_jadenend1'):
            assert re.search(actor + r'\(\d+\): sound\("CHAN_VOICE_GLOBAL"', log, re.I), actor
        assert not re.search('invalid affect|Campaign failed|MOD_TELEFRAG', log, re.I)
        assert log.count('Campaign exit academy3') == 1
        assert not party.entering and all(b > a for a, b in zip(before, party.frames))
        party_items(party.clients, args.remix)
        return dict(snapshots=party.frames, dialogue=True, destination='academy3')


def guest_holster(party):
    # Rosh's script polls the protagonist's saber. A real partner changing
    # theirs during the decision must leave the choice open for the host.
    def holster(n):
        state = party.clients[n][2].request('campaignstats').split()
        assert state[0] == 'campaignstats' and state[1] == '3', state
        return int(state[2])

    assert holster(0) == 0
    party.controller = 1
    try:
        for state in (0, 2):
            for _ in range(4):
                if holster(1) == state:
                    break
                party.hold('holster -7680 -1320 2416', .1)
                party.pump(.85)
            assert holster(1) == state
        party.pump(.5)
        assert holster(0) == 0 and 'LIGHTSIDE_OBJ' not in party.log()
    finally:
        party.controller = 0


def host_fall(party):
    # The host still owns the choice after gameplay leadership transfers.
    # Leave the new leader's saber off across the entire rescue countdown.
    guest_holster(party)
    party.allow_down = True
    try:
        send(party.clients[0], 'kill')
        party.pump(5, 'Campaign down player 0')
        party.pump(.35)
        assert int(party.latest[0][4]) <= 0 and int(party.latest[1][4]) > 0
        assert 'Campaign protagonist handoff 0 to 1' in party.log()
        start = int(party.latest[0][1])
        party.pump(22, 'Campaign regrouped player 0 helper -1')
        party.pump(.45)
        elapsed = int(party.latest[0][1]) - start
        assert 19300 <= elapsed < 21800 and int(party.latest[0][4]) == 25, (elapsed, party.latest[0])
        assert 'LIGHTSIDE_OBJ' not in party.log() and 'Campaign failed' not in party.log()
        assert party.clients[0][2].request('campaignstats').split()[:3] == ['campaignstats', '3', '0']
        assert party.clients[1][2].request('campaignstats').split()[:3] == ['campaignstats', '3', '2']
        print('Taspir decision still open after host regroup', elapsed, party.position(), flush=True)
    finally:
        party.allow_down = False


def decide(party, side, args, items):
    party.offset += len(party.log())
    send(party.lead, 'campaign jar_campaign_load 1')
    size = len(party.clients)
    party.pump(24, f'Campaign checkpoint restored 1, {size} returning, {size} players, leader 0')
    party.pump(.9)
    assert party_items(party.clients, args.remix) == items
    rosh = [xyz for xyz in party.actors(18) if math.dist(xyz, (-7681, -1320, 2416)) < 96]
    assert rosh, ('Rosh missing at decision', party.position())
    assert 'LIGHTSIDE_OBJ' not in party.log()
    light = 'Campaign event SET_OBJECTIVE_SUCCEEDED_NO_UPDATE LIGHTSIDE_OBJ'
    dark = 'Campaign event SET_OBJECTIVE_FAILED LIGHTSIDE_OBJ'
    if args.host_fall:
        host_fall(party)
        assert party_items(party.clients, args.remix) == items
    elif args.guest_holster:
        guest_holster(party)
    if side == 'light':
        # A one-packet keypress can share a server tick with idle input.
        # Hold across consecutive frames, release, then check before retrying.
        for _ in range(4):
            party.hold('holster -7680 -1320 2416', .10)
            party.pump(.8)
            if light in party.log():
                break
        party.pump(4, light)
        party.pump(120, r'npc_alorals3.*"SET_BEHAVIOR_STATE".*"BS_DEFAULT"')
        assert dark not in party.log()
    else:
        x, y, z = rosh[0]
        for _ in range(22):
            if dark in party.log():
                break
            forward = 127 if math.dist(rosh[0], party.position()) > 43 else 0
            party.hold(f'gunshot 3 1 {x} {y} {z+12} {forward} 0 0', .17)
        party.pump(7, dark)
        party.pump(125, r'npc_aloraChoice1.*"SET_ENEMY".*"player"')
        assert light not in party.log()
    # The live opponent should reach the platform after her scripted jump.
    # The cinematic doubles can be deleted by the authored sequence.
    party.pump(8, 'Campaign scene idle')
    # Check shortly after the landing. An idle leader can die once she attacks.
    party.pump(1.5)
    alora = [v for v in party.actors(37) if -8200 < v[0] < -7000 and
             -2800 < v[1] < -620 and 2360 <= v[2] < 2600]
    assert alora, (side, 'Alora unavailable', party.actors(37), party.position())
    assert not re.search(r'npc_aloraChoice1.*MOD_FALLING|AloraDeath executed', party.log(), re.I)
    print('Taspir', side, 'fight available', alora, flush=True)
    return alora


def taspir(args):
    with mission(args, 'taspir2', remix=args.remix) as server:
        party = Party(server, args.players)
        party.skip_to('TASPIR2_OBJ1')
        send(party.lead, 'setviewpos -7648 1276 2496 270')
        party.pump(8, 'confrontationRunner')
        party.skip_to('LSDS_CHOICE')
        items = party_items(party.clients, args.remix)
        assert 'LIGHTSIDE_OBJ' not in party.log()
        send(party.lead, 'campaign jar_campaign_save 1')
        party.pump(12, 'Campaign checkpoint saved 1')
        party.pump(1.2)
        print('Saved active decision', flush=True)
        fights = {side: decide(party, side, args, items) for side in args.sides}
        return dict(snapshots=party.frames, alora=fights, guest_holster=args.guest_holster or args.host_fall,
                    host_fall=args.host_fall)


def korriban(args):
    with mission(args, 'kor1', remix=args.remix) as server:
        party = Party(server, 1 if args.mid_join else args.players)
        party.skip_to('KOR1_OBJ1')
        items = party_items(party.clients, args.remix)
        send(party.lead, 'setviewpos 1230 -64 -3650 0')
        party.pump(.8)
        assert party.position()[0] < 1416
        party.offset += len(party.log())
        opened = 'Script scripts/kor1/exitdoor_fall'
        for target_y in (-64, 0):
            for _ in range(10):
                x, y, z = party.position()
                if abs(y - target_y) < 14:
                    break
                party.hold(f'look 1600 {y} {z+36}', .07)
                party.hold(f'move 0 {-94 if y < target_y else 94} 0', .085)
                party.pump(.1)
            for dz in (0, 8, -12):
                party.hold(f'gunshot 3 1 1456 {target_y} {-3640+dz} 96 0 0', 1.7)
                if opened in party.log():
                    break
                assert party.position()[0] < 1416, ('crossed player clip', party.position())
                party.pump(.4)
        party.pump(7, opened)
        if args.mid_join:
            # This short shot opens the door without moving the leader.
            # A joining guest cannot issue a catch-up during the cinematic.
            party.pump(6, 'Campaign scene active')
            guest = server.join('Guest')
            party.clients.append(guest)
            party.frames.append(0)
            guest[2].request('watchlife')
            guest[2].request('arsenal')
            assert 'Campaign scene idle' not in party.log(), 'missed door shot'
            send(party.lead, 'campaign jar_campaign_save 2')
            party.pump(8, 'Campaign checkpoint saved 2, [0-9]+ bytes, 2 players')
            assert 'Campaign scene idle' not in party.log(), 'missed mid-scene save'
        party.pump(10, r'exitdoor_door.*move\(')
        party.pump(16, 'Campaign scene idle')
        print('Korriban exit door opened', flush=True)
        result = dict(snapshots=party.frames, door='opened')
        if args.mid_join:
            def separation(label):
                party.pump(.85)
                assert party_items(party.clients, args.remix) == items
                lead = party.position()
                guest = list(map(float, party.latest[1][19].split(',')[:3]))
                distance = round(math.dist(lead, guest), 1)
                print(label, 'lead', lead, 'guest', guest, 'distance', distance, flush=True)
                assert lead[0] > 1200 and lead[2] < -3500
                return distance

            result['afterJoin'] = separation('After door shot')
            party.offset += len(party.log())
            send(party.lead, 'campaign jar_campaign_load 2')
            party.pump(25, 'Campaign checkpoint restored 2, 2 returning, 2 players')
            party.pump(16, 'Campaign scene idle')
            result['afterLoad'] = separation('After checkpoint')
            assert max(result['afterJoin'], result['afterLoad']) < 160, result
        return result


def vjun1(args):
    """Restore Kyle exactly once when a player uses the bomber cannon."""
    with mission(args, 'vjun1', remix=args.remix) as server:
        party = Party(server, args.players)
        party.skip_to('SET_OBJECTIVE_SHOW VJUN1_OBJ1')
        party.pump(1)
        party.offset += len(party.log())
        # Cross the control room entrance so the authored script removes
        # the original companion and replaces its cinematic doubles.
        send(party.lead, 'setviewpos 6240 4352 760 180')
        party.pump(.75)
        party.hold('gunshot 3 0 5900 4352 760 96 0 0', 1)
        party.pump(15, 'vjun1/kyle_control_room executed')
        party.pump(55, 'SET_PLAYER_ORIGIN 5616')
        assert 'remove("kyle")' in party.log().lower()
        party.offset += len(party.log())
        # Station a guest at the chair. The companion is restored by the
        # first successful use. Approaching the gun alone must do nothing.
        party.controller = len(party.clients) - 1
        gunner = party.clients[party.controller]
        send(gunner, 'setviewpos 5024 5342 1120 90')
        party.pump(.75)
        party.hold('gunshot 3 0 5024 5536 1148 72 0 0', .38)
        party.pump(.3)
        assert 'vjun1/ongun' not in party.log().lower()
        party.hold('use 5024 5536 1128', .14)
        party.pump(.6)
        assert int(gunner[2].request('arsenal').split()[1]) == 17  # WP_EMPLACED_GUN
        party.pump(6, 'vjun1/kyle_follows executed by NPC kyle')
        party.pump(.4)
        log = party.log().lower()
        assert log.count('vjun1/ongun executed') == 1
        assert log.count('vjun1/kyle_follows executed by npc kyle') == 1
        assert 'bs_follow_leader' in log
        party_items(party.clients, args.remix)
        return dict(snapshots=party.frames, gunner=party.controller, companion='following')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('game-data', 'build', 'package', 'results'):
        parser.add_argument('--' + name, type=Path, required=True)
    parser.add_argument('--players', type=int, choices=range(1, 5), default=2)
    parser.add_argument('--mid-join', action='store_true', help='Join during the Korriban exit shot and reload it')
    parser.add_argument('--maps', nargs='+', choices=('kor1', 'taspir2', 'vjun1', 'hoth3'), default=['kor1', 'taspir2'])
    parser.add_argument('--sides', nargs='+', choices=('light', 'dark'), default=['light', 'dark'])
    parser.add_argument('--remix', type=remix_setting, help='Saved campaign rules FLAGS:SEED:MODE')
    parser.add_argument('--guest-holster', action='store_true', help='Try a guest saber choice before the host decides')
    parser.add_argument('--host-fall', action='store_true', help='Down and regroup the host during the saber choice')
    args = parser.parse_args()
    if args.host_fall and (args.players != 2 or 'taspir2' not in args.maps):
        parser.error('--host-fall requires --players 2 and taspir2')
    if args.guest_holster and (args.players < 2 or 'taspir2' not in args.maps):
        parser.error('--guest-holster requires a guest and taspir2')
    if args.mid_join and (args.players != 2 or args.maps != ['kor1']):
        parser.error('--mid-join requires --maps kor1 --players 2')
    args.results.mkdir(parents=True, exist_ok=True)
    summary = {}
    for name in args.maps:
        summary[name] = {'kor1': korriban, 'taspir2': taspir, 'vjun1': vjun1, 'hoth3': hoth}[name](args)
        summary[name]['remix'] = args.remix
        assert all(n > 0 for n in summary[name]['snapshots'])
    (args.results / 'result.json').write_text(json.dumps(summary, indent=2) + '\n', encoding='utf-8')
    print(summary)


if __name__ == '__main__':
    ensure_test_desktop()
    main()
