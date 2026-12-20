"""Test Vjun, Taspir and Korriban encounters with a native MP server.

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
from mp_network_smoke import send


def decide(party, side):
    party.offset += len(party.log())
    send(party.lead, 'campaign jar_campaign_load 1')
    size = len(party.clients)
    party.pump(24, f'Campaign checkpoint restored 1, {size} returning, {size} players, leader 0')
    party.pump(.9)
    rosh = [xyz for xyz in party.actors(18) if math.dist(xyz, (-7681, -1320, 2416)) < 96]
    assert rosh, ('Rosh missing at decision', party.position())
    assert 'LIGHTSIDE_OBJ' not in party.log()
    light = 'Campaign event SET_OBJECTIVE_SUCCEEDED_NO_UPDATE LIGHTSIDE_OBJ'
    dark = 'Campaign event SET_OBJECTIVE_FAILED LIGHTSIDE_OBJ'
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
    with mission(args, 'taspir2') as server:
        party = Party(server, args.players)
        party.skip_to('TASPIR2_OBJ1')
        send(party.lead, 'setviewpos -7648 1276 2496 270')
        party.pump(8, 'confrontationRunner')
        party.skip_to('LSDS_CHOICE')
        assert 'LIGHTSIDE_OBJ' not in party.log()
        send(party.lead, 'campaign jar_campaign_save 1')
        party.pump(12, 'Campaign checkpoint saved 1')
        party.pump(1.2)
        print('Saved active decision', flush=True)
        fights = {side: decide(party, side) for side in args.sides}
        return dict(snapshots=party.frames, alora=fights)


def korriban(args):
    with mission(args, 'kor1') as server:
        party = Party(server, args.players)
        party.skip_to('KOR1_OBJ1')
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
        party.pump(10, r'exitdoor_door.*move\(')
        party.pump(16, 'Campaign scene idle')
        print('Korriban exit door opened', flush=True)
        return dict(snapshots=party.frames, door='opened')


def vjun1(args):
    """Restore Kyle exactly once when a player uses the bomber cannon."""
    with mission(args, 'vjun1') as server:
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
        return dict(snapshots=party.frames, gunner=party.controller, companion='following')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('game-data', 'build', 'package', 'results'):
        parser.add_argument('--' + name, type=Path, required=True)
    parser.add_argument('--players', type=int, choices=range(1, 5), default=2)
    parser.add_argument('--maps', nargs='+', choices=('kor1', 'taspir2', 'vjun1'), default=['kor1', 'taspir2'])
    parser.add_argument('--sides', nargs='+', choices=('light', 'dark'), default=['light', 'dark'])
    args = parser.parse_args()
    args.results.mkdir(parents=True, exist_ok=True)
    summary = {}
    for name in args.maps:
        summary[name] = {'kor1': korriban, 'taspir2': taspir, 'vjun1': vjun1}[name](args)
        assert all(n > 0 for n in summary[name]['snapshots'])
    (args.results / 'result.json').write_text(json.dumps(summary, indent=2) + '\n', encoding='utf-8')
    print(summary)


if __name__ == '__main__':
    ensure_test_desktop()
    main()
