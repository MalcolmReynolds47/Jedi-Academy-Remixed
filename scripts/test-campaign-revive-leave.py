# SPDX-License-Identifier: GPL-2.0-only
"""Test co-op disconnects while holding Use, including the regroup boundary.

Use an empty room, with developer commands disabled. Walk into rescue
range, use the ordinary kill command for the initial down, then verify
each rescue through the prompts, both clients' clocks and the saved slot.
"""
import argparse
from copy import copy
from importlib import import_module
import json
import math
from pathlib import Path

from jar_test_desktop import ensure_test_desktop, require_private_desktop
from mp_campaign_play import arena, mission
from mp_campaign_rules import party_items, remix_setting
from mp_network_smoke import send

Party = import_module('test-campaign-kit-return').Party
join = import_module('test-campaign-offline').join
CASES = ('helper', 'target', 'last', 'late', 'release', 'departure')


def state(c):
    move = c[2].request('campaignmove').split()
    pack = list(map(int, c[2].request('campaignpack').split()[1:]))
    return dict(t=int(move[1]), cmd=int(move[2]), xyz=list(map(float, move[9:12])),
                inventory=pack, health=pack[3], armor=pack[4])


def member(p, name, slot):
    c = join(p, name, slot + 1)
    c[2].request('watchlife')
    assert c[3]['slot'] == slot
    return c


def approach(p, owner, guest, other):
    """Form a triangle on the flat test floor by moving with the saber at rest."""
    def xy(c):
        return state(c)['xyz'][:2]

    def walk(c, target):
        for _ in range(20):
            here = state(c)
            left = math.dist(here['xyz'][:2], target)
            if left < 10:
                break
            # The probe's aimed move accepts attack = 0, no shot or swing.
            power = min(98, max(25, int(left * 2)))
            command = f"gunshot 3 0 {target[0]} {target[1]} {here['xyz'][2]+24} {power} 0 0"
            p.wait(lambda: state(c)['t'] >= here['t'] + 100, 3, c, command)
        p.advance(.32)
        assert math.dist(xy(c), target) < 20, (c[0], xy(c), target)

    x, y = xy(owner)
    gx, gy = xy(guest)
    if not other:
        d = math.hypot(gx-x, gy-y)
        assert d > 0
        if not 44 <= d <= 70:
            walk(guest, (x + 57*(gx-x)/d, y + 57*(gy-y)/d))
    else:
        if math.dist(xy(owner), xy(other)) > 90:
            # Walk the third player toward an open side of the host.
            goal = max(((x+dx, y+dy) for dx, dy in ((55, 0), (-55, 0), (0, 55), (0, -55))),
                       key=lambda t: math.dist(t, xy(guest)) - math.dist(t, xy(other)))
            walk(other, goal)
        ax, ay = xy(other)
        d = math.hypot(ax-x, ay-y)
        assert 28 <= d <= 95, (xy(owner), xy(other))
        # Aim for a position 58 units from each helper, on the approaching side.
        h = math.sqrt(58**2 - (d/2)**2)
        candidates = [((x+ax)/2 + side*h*(ay-y)/d, (y+ay)/2 - side*h*(ax-x)/d)
                      for side in (-1, 1)]
        walk(guest, min(candidates, key=lambda t: math.dist(t, (gx, gy))))
        gx, gy = xy(guest)
        assert abs((gx-x)*(ay-y) - (gy-y)*(ax-x)) / d > 20
        assert 32 <= math.dist(xy(other), xy(guest)) <= 85
    assert 32 <= math.dist(xy(owner), xy(guest)) <= 85


def exercise(p, case, rules):
    owner = member(p, 'Owner', 0)
    guest = member(p, 'Guest', 1)
    late = case in ('late', 'release', 'departure')
    other = member(p, 'Ally', 2) if late or case == 'helper' else None
    p.advance(1.3)
    events = []

    def record(label):
        data = {c[0]: state(c) for c in p.members.values()}
        events.append(dict(step=label, players=data))
        print(case, label, {k: (v['t'], v['health'], v['xyz']) for k, v in data.items()}, flush=True)
        return data

    def save(slot):
        send(owner, 'campaign jar_campaign_save ' + str(slot))
        p.wait(lambda: f'Campaign checkpoint saved {slot},' in p.log(), 10)
        p.advance(.3)

    def manual():
        return {f.name: f.read_bytes() for f in (p.server.mod / 'campaign').glob('slot-2*')}

    record('arrived')
    approach(p, owner, guest, other)
    start = record('start')
    table = party_items(list(p.members.values()), rules)
    save(2)
    previous = manual()
    assert previous
    helper, body = (guest, owner) if case == 'last' else (owner, guest)
    down = body[3]['slot']
    send(body, 'kill')
    p.wait(lambda: f'Campaign down player {down}' in p.log(), 5)
    p.wait(lambda: state(body)['health'] <= 0, 3)
    fell_at = state(body)['t']
    p.advance(.32)
    s = record('down')
    assert s[body[0]]['health'] <= 0
    where = s[body[0]]['xyz']
    for c in p.members.values():
        if c is not body:
            assert 0 < math.dist(s[c[0]]['xyz'], where) <= 112
    action = 'use ' + ' '.join(map(str, where))

    def prompts(client):
        text = Path(client[2].log.name).read_text(encoding='utf-8', errors='replace')
        return dict(near=text.count('Hold USE to revive your teammate.'),
                    started=text.count('Reviving teammate...'))

    # The nearby hint can be rate-limited for 1.8 s. Await it before holding.
    p.wait(lambda: prompts(helper)['near'] > 0, 4)
    cues = {}

    # Measure server-acknowledged command time and the live party's snapshots.
    def hold(client, ms):
        assert not prompts(client)['started']
        began = state(client)
        p.wait(lambda: state(client)['t'] - began['t'] >= ms, 4, client, action)
        after = state(client)
        assert ms - 200 <= after['cmd'] - began['cmd']
        assert ms <= after['t'] - began['t'] < 1200
        assert state(body)['health'] <= 0 and 'Campaign revived' not in p.log()
        cues[client[0]] = prompts(client)
        assert cues[client[0]]['started'] == 1, cues
        return began['t']

    elapsed = offset = None
    if case == 'departure':
        # The first helper leaves after the deadline. A second player
        # is still standing, but cannot start another hold at this point.
        p.wait(lambda: state(guest)['t'] >= fell_at + 19175, 22)
        began = hold(owner, 1000)
        offset = began - fell_at
        assert 19000 <= offset <= 19400
        record('holding past deadline')
        p.leave(owner)
        disconnected = state(guest)['t']
        p.wait(lambda: state(guest)['health'] > 0, 2, other, action)
        assert not prompts(other)['started']
    else:
        if late:
            p.wait(lambda: state(body)['t'] >= fell_at + 18350, 23)
        hold(helper, 750)
        record('holding')
        departed = body if case == 'target' else helper
        p.leave(departed)
        p.wait(lambda: f"ClientDisconnect: {departed[3]['slot']}" in p.log(), 4)
        disconnected = state(guest if other else owner)['t']
        record('departure')

    fallback = case in ('release', 'departure')
    if other:
        if case != 'departure':
            if late:
                p.wait(lambda: state(body)['t'] >= fell_at + 19175, 3)
            began = hold(other, 1000)
            offset = began - fell_at
            if late:
                assert 19000 <= offset <= 19400, offset
            record('replacement still holding')
            if case == 'release':
                p.wait(lambda: state(body)['health'] > 0, 2)
            else:
                p.wait(lambda: state(body)['health'] > 0, 3, other, action)
        elapsed = state(body)['t'] - began
        p.advance(.35)
        end = record('recovery')
        if fallback:
            assert 1000 <= elapsed < 1250, elapsed
            assert p.log().count('Campaign regrouped player 1 helper -1') == 1
        else:
            assert 1225 <= elapsed <= 1800, elapsed
            assert p.log().count('Campaign revived player 1 helper 2') == 1
        health = 25 if fallback else 50
        assert end['Guest']['health'] == health and end['Guest']['armor'] == 0
        p.wait(lambda: state(guest)['t'] >= disconnected + 2700, 4)
        owner = member(p, 'Returned', 0)
        p.advance(.8)
        end = record('host returned')
        assert end['Returned']['inventory'] == start['Owner']['inventory']
        assert end['Guest']['health'] == health
        save(3)
    elif case == 'target':
        # Holding past the original deadline with the target gone must
        # never complete an abandoned rescue or prevent a normal save.
        until = state(owner)['t'] + 825
        p.wait(lambda: state(owner)['t'] >= until, 3, owner, action)
        p.advance(.25)
        save(3)
        p.advance(.75)
        p.wait(lambda: state(owner)['t'] >= disconnected + 2700, 4)
        member(p, 'Returned', 1)
        p.advance(.7)
        end = record('rejoined')
        items = start['Guest']['inventory'][:]
        items[3:5] = [25, 0]
        assert end['Returned']['inventory'] == items, (end, items)
        save(4)
    else:
        p.wait(lambda: 'Campaign failed MISSIONFAILED' in p.log(), 5)
        p.wait(lambda: 'Campaign checkpoint restored 2, 1 returning, 1 players' in p.log(), 22)
        p.advance(.85)
        restored = record('retried')
        assert restored['Owner']['inventory'] == start['Owner']['inventory']
        member(p, 'Returned', 1)
        p.advance(.8)
        end = record('returned after retry')
        assert end['Returned']['inventory'] == start['Guest']['inventory']
        save(3)

    log = p.log()
    assert all(v['health'] > 0 for v in end.values())
    assert party_items(list(p.members.values()), rules) == table
    assert log.count('Campaign failed') == log.count('Campaign checkpoint restored') == int(case == 'last')
    assert log.count('Campaign revived') == int(bool(other) and not fallback)
    assert log.count('Campaign regrouped') == int(fallback) and log.count('Campaign down player') == 1
    assert manual() == previous
    return dict(events=events, prompts=cues, hold_ms=elapsed, manual_files=len(previous),
                first_down_ms=fell_at, hold_offset=offset, regroups=log.count('Campaign regrouped'),
                failures=log.count('Campaign failed'), revives=log.count('Campaign revived'), remix=rules)


def main():
    require_private_desktop()
    if not __debug__:
        raise RuntimeError('Assertions are required')
    parser = argparse.ArgumentParser(description=__doc__)
    for arg in ('game-data', 'build', 'package', 'results'):
        parser.add_argument('--' + arg, type=Path, required=True)
    parser.add_argument('--case', choices=CASES, nargs='+', default=CASES)
    parser.add_argument('--remix', type=remix_setting)
    args = parser.parse_args()
    args.results.mkdir(parents=True)
    results = {}
    for case in args.case:
        opt = copy(args)
        opt.results = args.results / case
        opt.players = 2 if case in ('target', 'last') else 3
        with mission(opt, 'kor1', cheats=False, remix=args.remix,
                     fixture=lambda mod: arena(mod, 'kor1', [])) as server:
            results[case] = exercise(Party(server), case, args.remix)
        (args.results / 'result.json').write_text(json.dumps(results, indent=2) + '\n', encoding='utf-8')


if __name__ == '__main__':
    ensure_test_desktop()
    main()
