"""Check shared saves, interrupted revives and automatic regroup on Taspir.

Start at a prepared mission entry. The host and guest take turns falling
with the normal kill command. Use player input for all rescue attempts.
"""
import argparse
import json
import math
from pathlib import Path

from jar_test_desktop import ensure_test_desktop, require_private_desktop
from mp_campaign_play import Party, mission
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


def main():
    require_private_desktop()
    if not __debug__:
        raise RuntimeError('This test requires assertions')
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('game-data', 'build', 'package', 'results'):
        parser.add_argument('--' + name, type=Path, required=True)
    parser.add_argument('--players', type=int, choices=range(2, 5), default=2)
    args = parser.parse_args()
    args.results.mkdir(parents=True)
    with mission(args, 'taspir2') as server:
        result = exercise(Party(server, args.players, allow_down=True))
    (args.results / 'result.json').write_text(json.dumps(result, indent=2) + '\n', encoding='utf-8')
    print(args.players, 'players recovered and reloaded after three blocked save requests')


if __name__ == '__main__':
    ensure_test_desktop()
    main()
