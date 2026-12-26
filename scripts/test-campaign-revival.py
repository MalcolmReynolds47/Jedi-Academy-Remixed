"""Check revives and shared saves on Taspir or weapon recovery on Dosuun.

Start at a prepared mission entry. The host and guest take turns falling
with the normal kill command. Use player input for all rescue attempts.
"""
import argparse
import json
import math
from pathlib import Path

from jar_test_desktop import ensure_test_desktop, require_private_desktop
from mp_arsenal_smoke import frame
from mp_campaign_play import Party, mission
from mp_campaign_rules import party_items, remix_setting
from mp_network_smoke import send


def exercise(p):
    count = len(p.clients)
    events = []

    def record(step):
        event = dict(t=int(p.latest[0][1]), step=step,
                     health=[int(p.latest[i][4]) for i in range(count)],
                     pos=[tuple(map(float, p.latest[i][19].split(',')[:3])) for i in range(count)])
        events.append(event)
        return event

    def manual():
        return {f.name: f.read_bytes() for f in (p.server.mod / 'campaign').glob('slot-2*')}

    def fall(player):
        p.offset += len(p.log())
        send(p.clients[player], 'kill')
        p.pump(5, f'Campaign down player {player}')
        p.pump(.35)
        down = record('down')
        assert down['health'][player] <= 0
        # A stale click can still reach the server while the menu updates.
        send(p.lead, 'campaign jar_campaign_save 2')
        p.pump(4, f'Campaign manual save 2 blocked while player {player} is down')
        assert manual() == previous
        return down

    def rescue(player, body, seconds):
        p.controller = player
        x, y, z = p.latest[body][19].split(',')[:3]
        p.hold(f'use {x} {y} {z}', seconds)
        p.pump(.15)

    p.skip_to('TASPIR2_OBJ1')
    p.pump(2)
    send(p.lead, 'campaign jar_campaign_save 2')
    p.pump(10, 'Campaign checkpoint saved 2')
    p.pump(1.3)
    previous = manual()
    assert previous
    positions = record('start')['pos']
    helper = min(range(1, count), key=lambda i: math.dist(positions[0], positions[i]))

    fall(0)
    assert 'Campaign protagonist handoff 0 to ' in p.log()
    rescue(helper, 0, .52)
    p.pump(.4)
    rescue(helper, 0, .91)
    assert record('interrupted')['health'][0] <= 0 and 'Campaign revived' not in p.log()
    p.pump(.41)
    rescue(helper, 0, 1.65)
    p.pump(2, f'Campaign revived player 0 helper {helper}')
    assert record('revived host')['health'][0] == 50 and manual() == previous

    fall(helper)
    rescue(0, helper, 1.68)
    p.pump(2, f'Campaign revived player {helper} helper 0')
    assert record('revived guest')['health'][helper] == 50 and manual() == previous

    lost = count - 1
    began = fall(lost)['t']
    p.pump(17.5)
    assert record('waiting')['health'][lost] <= 0 and 'Campaign regrouped' not in p.log()
    p.pump(5, f'Campaign regrouped player {lost} helper -1')
    p.pump(.25)
    recovered = record('regrouped')
    elapsed = recovered['t'] - began
    assert 19300 <= elapsed < 21800, elapsed
    assert recovered['health'][lost] == 25 and min(recovered['health']) > 0
    assert manual() == previous and 'Campaign checkpoint saved 2' not in p.log()

    # Recovery must not submit an old overwrite. A new request must work.
    send(p.lead, 'campaign jar_campaign_save 2')
    p.pump(9, 'Campaign checkpoint saved 2')
    p.pump(.55)
    assert manual() != previous
    send(p.lead, 'campaign jar_campaign_load 2')
    p.pump(18, 'Campaign checkpoint restored 2')
    p.pump(2.5)
    assert record('reloaded')['health'] == recovered['health']
    log = (p.server.mod / 'qconsole.log').read_text(encoding='utf-8', errors='replace')
    assert 'Campaign failed' not in log and log.count('Campaign manual save 2 blocked') == 3
    assert log.count('Campaign checkpoint saved 2,') == 2
    return dict(events=events, helper=helper, snapshots=p.frames, elapsed=elapsed, blocked=3)


def dosuun(p):
    """Acquire the prison rifle, revive away from the rack, then reload."""
    owner, guest = p.clients
    blaster = 1 << 5
    p.skip_to('SET_OBJECTIVE_SHOW T2_DPREDICAMENT_OBJ1')
    for client in p.clients:
        send(client, 'notarget')
    p.pump(.35)
    send(guest, 'setviewpos -1920 -4422 40 270')
    p.pump(8, 'SET_OBJECTIVE_SUCCEEDED T2_DPREDICAMENT_OBJ1')
    assert not any(frame(c)[1] & blaster for c in p.clients)
    send(guest, 'setviewpos -1778 -4272 38 270')
    p.pump(.6)
    p.controller = 1
    p.hold('look -1778 -4346 50', .22)
    p.hold('move 78 0 0', .6)
    p.hold('gunshot 5 0 -1778 -4346 50', .65)

    def gear(client):
        return (*frame(client)[:2], int(client[2].request('campaignpack').split()[1]))

    acquired = gear(guest)
    assert acquired[0] == 5 and acquired[1] & blaster and acquired[2] > 0, acquired

    # Stay clear of the shared rack. A loose rifle at the body would let
    # someone else collect a second copy of the guest's equipment.
    send(guest, 'setviewpos -1860 -4270 108 90')
    send(owner, 'setviewpos -1920 -4270 108 90')
    p.pump(1.1)
    where = [float(v) for v in p.latest[1][19].split(',')[:3]]
    assert math.dist(p.position(), where) < 112

    def nearby_items():
        return {row[1] for row in frame(owner)[2] if row[0] == 'item'
                and math.dist(where, [float(v) for v in row[5:8]]) < 112}

    items = nearby_items()
    send(guest, 'kill')
    p.pump(5, 'Campaign down player 1')
    p.pump(.25)
    assert int(p.latest[1][4]) <= 0
    assert not nearby_items() - items
    p.controller = 0
    target = ' '.join(p.latest[1][19].split(',')[:3])
    p.hold(f'use {target}', 1.7)
    p.pump(3, 'Campaign revived player 1 helper 0')
    p.pump(.4)
    before = [gear(c) for c in p.clients]
    assert int(p.latest[1][4]) == 50 and before[1] == acquired, before
    assert not before[0][1] & blaster
    # ClientSpawn clears notarget. Stage the firing position before saving
    # because an ordinary checkpoint load leaves developer movement disabled.
    send(guest, 'notarget')
    p.pump(.2)
    send(guest, 'setviewpos -222 -1856 672 180')
    p.pump(.8)
    position = [float(v) for v in p.latest[1][19].split(',')[:3]]
    assert math.dist(position, [-288, -1856, 672]) < 128, position
    send(owner, 'campaign jar_campaign_save 2')
    p.pump(10, 'Campaign checkpoint saved 2')
    p.pump(.5)
    send(owner, 'campaign jar_campaign_load 2')
    p.pump(25, 'Campaign checkpoint restored 2, 2 returning, 2 players')
    p.pump(1.2)
    after = [gear(c) for c in p.clients]
    assert before == after and int(p.latest[1][4]) == 50, after
    restored = [float(v) for v in p.latest[1][19].split(',')[:3]]
    assert math.dist(position, restored) < 16, (position, restored)
    # Confirm the recovered gun can still activate the authored field switch.
    p.offset += len(p.log())
    p.controller = 1
    p.hold('gunshot 5 1 -288 -1856 672', 1.85)
    assert gear(guest)[2] < acquired[2]
    p.pump(4, 'forcefield4_sounds')
    p.offset = 0
    assert 'MOD_TELEFRAG' not in p.log() and 'Campaign failed' not in p.log()
    return dict(revived=before, restored=after, fieldSwitch=True, snapshots=p.frames)


def main():
    require_private_desktop()
    if not __debug__:
        raise RuntimeError('This test requires assertions')
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('game-data', 'build', 'package', 'results'):
        parser.add_argument('--' + name, type=Path, required=True)
    parser.add_argument('--players', type=int, choices=range(2, 5), default=2)
    parser.add_argument('--dosuun', action='store_true', help='Check the two-player prison rifle recovery')
    parser.add_argument('--remix', type=remix_setting, help='Saved campaign rules FLAGS:SEED:MODE')
    args = parser.parse_args()
    if args.dosuun and args.players != 2:
        parser.error('--dosuun requires two players')
    args.results.mkdir(parents=True)
    with mission(args, 't2_dpred' if args.dosuun else 'taspir2', remix=args.remix) as server:
        party = Party(server, args.players, allow_down=True)
        items = party_items(party.clients, args.remix)
        result = dosuun(party) if args.dosuun else exercise(party)
        assert party_items(party.clients, args.remix) == items
        result['remix'] = args.remix
    (args.results / 'result.json').write_text(json.dumps(result, indent=2) + '\n', encoding='utf-8')
    print('Dosuun rifle retained through revive and reload' if args.dosuun else
          f'{args.players} players recovered and reloaded after three blocked save requests')


if __name__ == '__main__':
    ensure_test_desktop()
    main()
