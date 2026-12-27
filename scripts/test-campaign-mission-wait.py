# SPDX-License-Identifier: GPL-2.0-only
"""Wait under fire during mission selection, reload the result, then travel."""
import argparse
from copy import copy
import json
from pathlib import Path
import re

from jar_test_desktop import ensure_test_desktop, require_private_desktop
from mp_arsenal_smoke import frame
from mp_campaign_play import Party, arena, exit_arena, mission
from mp_campaign_rules import party_items
from mp_network_smoke import send


def setup(mod):
    change = ('{ "classname" "target_level_change" "targetname" "go" '
              '"mapname" "+ingameMissionSelect" }')
    enemies = [('spawner', f'"NPC_type" "stormtrooper" "NPC_targetname" "red{n}"', 835, y)
               for n, y in enumerate((-164, -58, 58, 164))]
    exit_arena(mod, 't1_fatal', change, enemies)
    # No opening scene on the destination. A held trigger must work again.
    arena(mod, 't1_rail', [])


def board(party, selecting=True, gear=False):
    rows = []
    for seat, client in enumerate(party.clients):
        text = Path(client[2].log.name).read_text(encoding='utf8', errors='replace')
        raw, actions, roles = re.findall(r'jar_mission "([0-9 -]+)" (\d+) \d+ (\d+)', text)[-1]
        serial, current, low, high, tier, side, end, choice, authority, pending = map(int, raw.split())
        assert (current, tier, side, end, choice, authority, pending) == (
            11 if selecting else 13, 1, 0, 0, int(selecting), int(seat == 0), -1
        ), (seat, raw)
        assert bool(int(actions) & 2) == gear and int(roles) == 23, (raw, actions, roles)
        rows.append((serial, low | (high << 32)))
    assert rows[0] == rows[1] and rows[0][1].bit_count() == 8, rows
    return rows[0]


def state(party):
    return [(int(party.latest[n][4]), frame(c)[0], c[2].request('campaignpack').split()[1:])
            for n, c in enumerate(party.clients)]


def charge(player):
    # A free pistol shot cannot be detected by looking at ammo alone.
    row = player[2].request('campaigncharge').split()
    assert len(row) == 6 and row[0] == 'campaigncharge'
    return list(map(int, row[1:]))


def crossing(args):
    # Korriban preserves vitals. Send one lethal target and the actual map
    # exit from the same trigger, reversing the order as a control.
    rules = '64:73:1' if args.mixed else None
    hit = '{ "classname" "target_kill" "targetname" "go" }'
    leave = '{ "classname" "target_level_change" "targetname" "go" "mapname" "kor2" }'
    for label, targets in (('before', [hit, leave]), ('after', [leave, hit]), ('safe', [leave])):
        def fixtures(mod):
            exit_arena(mod, 'kor1', '\n'.join(targets))
            arena(mod, 'kor2', [])

        trial = copy(args)
        trial.results /= label
        with mission(trial, 'kor1', fixture=fixtures, dark=args.crossing == 'dark', remix=rules) as server:
            p = Party(server, 2, allow_down=True, appearances={1: ('kyle/default', 'single_1', '4', '2')})
            initial = state(p)
            send(p.clients[1], 'setviewpos 502 0 25 0')
            p.pump(25, 'Campaign ready kor2, 2 places, 33 complete')
            p.pump(1.1)
            arrived = state(p)
            party_items(p.clients, rules)
            # Each peer gets the reliable hold on the old map, and an
            # ordinary live row when control returns on the next one.
            for client in p.clients:
                wire = Path(client[2].log.name).read_text(encoding='utf8', errors='replace')
                rows = re.findall(r'jar_mission "\d+ (\d+) [0-9 -]+" \d+ \d+ \d+( 1)?', wire)
                assert ('8', ' 1') in rows and rows[-1] == ('9', ''), rows
            story = p.log()
            assert story.count('Campaign exit kor2') == story.count('Campaign travel kor2') == 1
            assert 'Campaign failed ' not in story and 'Campaign travel held' not in story
            assert all(row[0] == 100 and row[2][4] == '100' for row in initial)
            assert arrived[0][0] == 100 and arrived[0][2][4] == '100'
            if label == 'before':
                assert 0 <= story.find('Kill: ') < story.index('Campaign exit kor2')
                assert (arrived[1][0], arrived[1][2][4]) == (25, '0'), arrived
            else:
                assert 'Kill: ' not in story and (arrived[1][0], arrived[1][2][4]) == (100, '100'), arrived
            report = dict(order=label, side=args.crossing, rules=rules, frames=p.frames,
                          start=initial, arrived=arrived)
            (server.results / 'crossing.json').write_text(json.dumps(report, indent=2) + '\n', encoding='utf8')
            print(json.dumps(report), flush=True)


def run(args):
    rules = '64:73:1' if args.mixed else None
    with mission(args, 't1_fatal', fixture=setup, sv_fps=40, d_npcfreeze=1,
                 g_npcspskill=2, remix=rules) as server:
        p = Party(server, 2, appearances={1: ('kyle/default', 'single_1', '4', '2')})
        p.controller = 1
        equip = 'gunshot 5 0 -2100 128 624 0 0 0 50'
        fire = 'gunshot 5 1 -2100 128 624 0 0 0 50'
        guest = p.clients[1]
        if args.charge:
            weapon, button = (4, 2) if args.charge == 'pistol' else (12, 1)
            p.hold(f'gunshot {weapon} 0 -2100 128 624', .95)
            p.command = f'gunshot {weapon} {button} -2100 128 624'
            p.pump(.28)
            held = charge(guest)
            assert held[:2] == [weapon, button] and held[2] > 0 and held[3:] == [0, 0], held
            thermals = state(p)[1][2][2]
        else:
            p.hold(equip, .95)
            assert frame(guest)[0] == 5
        send(p.lead, 'setviewpos 502 0 25 0')
        p.pump(12, r'Campaign exit \+ingameMissionSelect')
        p.pump(.8)
        root = server.mod / 'campaign'

        def files():
            return {f.name: f.read_bytes() for f in root.glob('slot-*')}

        original = files()
        assert original['slot-0.txt'].split() == [b't1_fatal', b'8', b'2']
        result = dict(rules=rules, checkpoints=[])
        if args.charge:
            # The guest is still holding the button as the results arrive.
            released = charge(guest)
            assert released == [weapon, 0, 0, 1, 0], (held, released)
            assert state(p)[1][2][2] == thermals
            result.update(held=held, released=released)
            p.command = 'move 0 0 0'
        for stage in ('direct', 'restored'):
            if stage == 'restored':
                server.command('set d_npcfreeze 1')
                p.offset += len(p.log())
                send(p.lead, 'campaign jar_campaign_load 0')
                p.pump(25, 'Campaign ready t1_fatal, 2 places, 8 complete')
                p.pump(1.6)
            serial, complete = board(p)
            party_items(p.clients, rules)
            before = state(p)
            assert all(health == 100 for health, _, _ in before) and int(before[1][2][0]) > 0
            start = len(p.log())
            p.hold(equip, .9)
            p.hold(fire, 1.85)
            p.hold('move 127 0 0', .65)
            assert state(p) == before, (stage, before, state(p))
            if stage == 'direct':
                # Leave live opponents time to shoot the exposed host.
                server.command('set d_npcfreeze 0')
                p.pump(10.5)
            assert board(p) == (serial, complete) and state(p) == before, stage
            # A deflected bolt can hit a trooper while the party is safe.
            elapsed = p.log()[start:]
            assert not re.search(r'Kill: \d+ [01] ', elapsed), stage
            for token in ('Campaign failed ', 'Campaign shot player=', 'Campaign travel '):
                assert token not in elapsed, (stage, token)
            assert files() == original
            result['checkpoints'].append(dict(stage=stage, serial=serial, players=before, frames=p.frames.copy()))

        send(p.lead, f'campaign jar_campaign_choose {serial} 13')
        p.pump(.65)
        board(p, gear=True)
        p.hold(fire, .75)
        assert state(p) == before and files() == original
        send(p.lead, 'campaign jar_campaign_defaults')
        p.pump(24, 'Campaign ready t1_rail, 2 places, 8 complete')
        p.pump(1.25)
        assert board(p, selecting=False)[1] == complete
        party_items(p.clients, rules)
        p.hold(equip, 1.25)
        loaded = state(p)
        p.hold(fire, .95)
        fired = state(p)
        assert loaded[1][1] == fired[1][1] == 5 and int(loaded[1][2][0]) > int(fired[1][2][0]), (loaded, fired)
        assert p.log().count('Campaign travel t1_rail') == 1
        assert ('Campaign shot player=1 mode=1 sequence=0 ' in p.log()) == args.mixed
        result.update(destination='t1_rail', frames=p.frames, loaded=loaded, fired=fired)
        (server.results / 'result.json').write_text(json.dumps(result, indent=2) + '\n', encoding='utf8')
        print(json.dumps(result), flush=True)


if __name__ == '__main__':
    ensure_test_desktop()
    require_private_desktop()
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ('game-data', 'build', 'package', 'results'):
        parser.add_argument('--' + key, required=True, type=Path)
    trial = parser.add_mutually_exclusive_group()
    trial.add_argument('--crossing', choices=('light', 'dark'), help='Check direct Korriban travel instead')
    trial.add_argument('--charge', choices=('pistol', 'thermal'), help='Hold a guest charge through the exit')
    parser.add_argument('--mixed', action='store_true', help='Use random shots, seed 73, per event')
    args = parser.parse_args()
    if not __debug__:
        raise RuntimeError('Requires Python assertions')
    args.players = 2
    if args.crossing:
        crossing(args)
    else:
        run(args)
