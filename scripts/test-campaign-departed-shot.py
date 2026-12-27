# SPDX-License-Identifier: GPL-2.0-only
"""Track a teammate's shot from both launch snapshots through a disconnect and impact."""
import argparse
from copy import copy
import json
import math
from pathlib import Path
import time

from jar_test_desktop import ensure_test_desktop, require_private_desktop
from mp_arsenal_smoke import frame
from mp_campaign_play import Party, arena, mission
from mp_network_smoke import player_origin, send


LEVEL = 't1_fatal'
# Rules, equipped weapon, actual projectile, whether to aim past the player.
CASES = {'blaster': (None, 5, 5, False), 'repeater': ('64:74:0', 5, 8, False),
         'rocket': (None, 11, 11, True)}


def setup(mod):
    rocket = '{ "classname" "weapon_rocket_launcher" "origin" "-256 0 48" "wait" "-1" }'
    arena(mod, LEVEL, [], wall=True, extra_entities=[rocket])


def vitality(client):
    row = client[2].request('campaignpack').split()
    assert row[0] == 'campaignpack'
    return list(map(int, row[4:6]))


def missile(client, weapon):
    rows = [r for r in frame(client)[2] if r[0] == 'missile' and int(r[2]) == weapon]
    assert len(rows) <= 1, rows
    return rows[0] if rows else None


def fire(party, case, leave):
    rules, weapon, projectile, splash = CASES[case]
    host, guest = party.clients
    x, y, z = player_origin(party.latest[0])
    travel = x - player_origin(party.latest[1])[0]
    assert 255 < travel < 1400 and abs(z - 24) < 5, (travel, x, y, z)
    # The blaster muzzle starts six units to the side. Account for it
    # when centering the seeded repeater's actual 1.4 degree spread.
    aim = '1024 0 40' if splash else f'{x} {y+6} {z+8}'
    party.controller = 1
    party.hold(f'gunshot {weapon} 0 {aim}', .95)
    assert frame(guest)[0] == weapon and frame(host)[0] == 5
    assert all(missile(c, projectile) is None for c in party.clients)
    before = vitality(host)
    stamp = len(party.log())
    party.command = f'gunshot {weapon} 1 {aim} 0 0 0 50'
    deadline = time.monotonic() + 3
    while time.monotonic() < deadline:
        party.pump(.018)
        shots = [missile(c, projectile) for c in party.clients]
        if any(shots):
            party.command = 'move 0 0 0'
        if all(shots):
            break
    else:
        raise AssertionError(('No shared launch', case, shots, party.log()[stamp:][-400:]))
    assert shots[0] == shots[1], shots
    if rules:
        assert 'source=WP_BLASTER/primary chosen=repeater-bolt' in party.log()[stamp:]
    launch = int(party.latest[0][1])
    if leave:
        send(guest, 'disconnect')
        party.clients.pop()
    party.controller = 0
    departed = None
    while time.monotonic() < deadline:
        party.pump(.024)
        tick = int(party.latest[0][1])
        rows = frame(host)[2]
        visible = any(r[:2] == ['player', '1'] for r in rows)
        if not visible and missile(host, projectile):
            if departed is None:
                departed = tick
        impacts = [r for r in rows if r[0] == 'impact' and r[1:3] == shots[0][1:3]]
        if impacts:
            break
    else:
        raise AssertionError(('No impact', case, leave, shots[0], rows))
    impact, = impacts
    assert int(impact[8]) == (-1 if splash else 0), impact
    distance = math.dist((x, y, z), map(float, impact[5:8]))
    assert distance < (120 if splash else 48), (distance, impact)
    assert visible != leave and (departed is not None) == leave, (visible, leave, departed)
    assert not leave or launch < departed < tick
    party.pump(.35)
    after = vitality(host)
    report = dict(case=case, rules=rules, leave=leave, launch=launch, departed=departed,
                  hit=tick, distance=distance, projectile=shots[0], impact=impact,
                  before=before, after=after, damage=sum(before)-sum(after))
    print(case, 'departed' if leave else 'connected', 'health and armor', before, after,
          'flight', tick-launch, 'ms', flush=True)
    return report


def trial(args, case):
    options = copy(args)
    options.results /= case
    options.players = 2
    with mission(options, LEVEL, fixture=setup, remix=CASES[case][0], sv_fps=40) as server:
        party = Party(server, 2, allow_down=True)
        for c in party.clients:
            assert c[2].request('impacts') == 'impacts'
            tag, active, _ = c[2].request('campaignrules').split()
            assert tag == 'campaignrules' and active == (CASES[case][0] or '-'), (tag, active)
        # Keep the whole repeater cone within the intended target.
        # Reject any wall hit or departure after impact in fire().
        mark = {'rocket': '908 78', 'blaster': '690 0', 'repeater': '80 0'}[case]
        send(party.lead, f'setviewpos {mark} 25 0')
        send(party.clients[1], 'setviewpos -256 0 25 0')
        party.hold('gunshot 5 0 2400 0 40', 1.15)
        launches = [fire(party, case, leave) for leave in (False, True)]
        assert min(party.frames) > 20
        assert 'Campaign failed' not in party.log()
        return dict(shots=launches, frames=party.frames)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ('game-data', 'build', 'package', 'results'):
        parser.add_argument('--' + key, type=Path, required=True)
    parser.add_argument('--baseline', action='store_true', help='Require damage from the departing shot')
    parser.add_argument('--case', nargs='+', choices=CASES, default=list(CASES))
    options = parser.parse_args()
    if not __debug__:
        raise RuntimeError('The projectile checks require assertions')
    require_private_desktop()
    options.results.mkdir(parents=True)
    report = {}
    for case in options.case:
        report[case] = trial(options, case)
        (options.results / 'result.json').write_text(json.dumps(report, indent=2) + '\n', encoding='utf8')
    for case, row in report.items():
        regular, departing = row['shots']
        assert regular['damage'] == 0, regular
        if options.baseline:
            assert departing['damage'] > 0, departing
        else:
            assert departing['damage'] == 0, departing


if __name__ == '__main__':
    ensure_test_desktop()
    main()
