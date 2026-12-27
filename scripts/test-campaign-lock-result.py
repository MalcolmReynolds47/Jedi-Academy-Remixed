# SPDX-License-Identifier: GPL-2.0-only
"""Observe a guest and an active campaign Jedi through a saber lock and recovery.

The guest releases attack by default. Use --tap for a 100 ms cycle and
--hold-after to keep attacking after the first break. Run once per rate.
"""
import argparse
from concurrent.futures import ThreadPoolExecutor
import json
import math
from pathlib import Path
import re
import runpy
import time
from zipfile import ZipFile

from jar_test_desktop import ensure_test_desktop
from mp_campaign_play import Party, mission
from mp_network_smoke import send


HERE = Path(__file__).resolve().parent
read_lock = runpy.run_path(str(HERE / 'test-campaign-saber-lock.py'))['read_lock']
lane = runpy.run_path(str(HERE / 'test-campaign-throw-guard.py'))
ANIMS = re.findall(r'^\s*([A-Z0-9_]+)\s*,', (HERE.parent / 'codemp/game/anims.h').read_text()
                   .split('typedef enum', 1)[1], re.M)
RESULTS = {'BOTH_CWCIRCLEBREAK': 'BOTH_V1_BR_S1', 'BOTH_CCWCIRCLEBREAK': 'BOTH_V1_BL_S1',
           'BOTH_A3_T__B_': 'BOTH_KNOCKDOWN4', 'BOTH_K1_S1_T_': 'BOTH_BF1BREAK'}
for axis in ('T', 'S'):
    for kind in ('B', 'SB'):
        stem = f'BOTH_LK_S_S_{axis}_{kind}_1_'
        RESULTS[stem+'W'] = stem+'L'


def durations(game):
    # MP rounds the frame interval before multiplying by the frame count.
    times = {}
    key = 'models/players/_humanoid/animation.cfg'
    for path in sorted((game / 'base').glob('assets?.pk3')):
        with ZipFile(path) as pack:
            if key in pack.namelist():
                for line in pack.read(key).decode('latin1').splitlines():
                    fields = line.split()
                    if len(fields) >= 5 and fields[0] in RESULTS.values():
                        times[fields[0]] = int(fields[2]) * math.ceil(1000 / abs(float(fields[4])))
    return times


def sample(party, seat):
    lock = read_lock(party, seat)
    state = party.clients[seat][2].request('saberstate').split()
    assert state[0] == 'saberstate' and list(map(int, state[1:4])) == [lock['tick'], lock['cmd'], seat]
    events = (event.split(',') for event in state[10].split(';'))
    actors = {int(e[1]): (ANIMS[int(e[4])], e[3]) for e in events if e[0] == 'actor'}
    npc = [slot for slot in actors if slot > 1]
    assert len(npc) <= 1
    return dict(tick=lock['tick'], opponent=npc[0] if npc else None, npc=actors.get(npc[0]) if npc else None,
                guest=ANIMS[lock['torso']] if seat else actors.get(1, (None,))[0],
                frame=lock['frame'], until=lock['until'], enemy=lock['enemy'],
                weapon=int(state[7]), remaining=int(state[9]))


def contest(party, args, streams, worker):
    end = time.monotonic() + 18
    first = released = reset = None
    while time.monotonic() < end:
        party.pump(.007)
        for seat, rows in enumerate(streams):
            if not rows or rows[-1]['tick'] != int(party.latest[seat][1]):
                rows.append(sample(party, seat))
        guest = streams[1][-1]
        now = guest['tick']
        if first is None and guest['frame'] and guest['until']:
            first = guest
            # Do not stall either reader waiting for the server's reply.
            reset = worker.submit(party.server.command, 'set g_debugSaberLocks 0')
            end = time.monotonic() + 14
        if first and released is None and guest['until'] != first['until']:
            assert reset.done(), 'Censored break before the contact assist was confirmed off'
            released = now
        if released and min(rows[-1]['tick'] for rows in streams) >= released + 3000:
            break
        if not streams[0][-1]['npc']:
            party.command = 'move 0 0 0'
            continue
        x, y, z = lane['guard_position'](party)
        if first is None:
            distance = math.dist(read_lock(party, 1)['position'], (x, y, z))
            speed = 118 if distance > 63 else 21 if distance > 49 else 0
            attack = False
        else:
            elapsed = now - first['tick']
            speed = 0
            attack = args.hold_after if released else args.tap and elapsed >= 100 and elapsed % 100 < 50
        party.command = f'gunshot 3 {int(attack)} {x} {y} {z+17} {speed} 0 0'
    if reset:
        reset.result()


def check(streams, rate, times):
    host = {row['tick']: row for row in streams[0]}
    guests = streams[1]
    first = next((r for r in guests if r['frame'] and r['until']), None)
    if not first:
        return dict(censored='no lock')
    assert first['opponent'] == first['enemy']
    start, deadline = first['tick'], first['until']
    i = next((i for i, r in enumerate(guests) if r['tick'] > start and r['until'] != deadline), None)
    if i is None or guests[i]['tick'] >= deadline:
        return dict(censored='missing decisive break or timeout')
    tolerance = 2000 // rate
    r = guests[i]
    if r['tick'] - guests[i-1]['tick'] > tolerance:
        return dict(censored='missed release window')
    assert not (r['until'] or r['frame']), ('replaced active lock', r)
    peer = host.get(r['tick'])
    if not peer or not peer['npc'] or not peer['guest'] or not r['npc']:
        return dict(censored='missing paired release')
    assert peer['opponent'] == r['opponent'] == first['enemy']
    assert (peer['guest'], peer['npc']) == (r['guest'], r['npc']), (peer, r)
    guest, npc = r['guest'], r['npc'][0]
    won = RESULTS.get(guest) == npc
    assert won or RESULTS.get(npc) == guest, ('incompatible break', guest, npc)
    special = '_SB_' in guest
    if not special:
        assert r['remaining'] > 0 and abs(r['remaining'] - r['weapon']) <= tolerance, r

    # A defeated Jedi waits through the pose and another half second.
    # A subsequent lock also respects the one-second pause after pain.
    loser = times[npc] if won else r['remaining']
    ready = loser + 1500
    result = dict(winner='guest' if won else 'npc', superbreak=special, guest=guest, npc=npc,
                  released=r['tick'], remaining=r['remaining'], weapon=r['weapon'], recovery=ready)
    previous = r['tick']
    for row in guests[i:]:
        dt = row['tick'] - r['tick']
        if row['opponent'] != first['enemy'] or row['tick'] - previous > tolerance:
            return dict(result, censored='incomplete recovery')
        if dt + tolerance >= ready:
            return result
        assert not (row['frame'] or row['until']), ('early relock', result, dt)
        previous = row['tick']
        if not special and row['guest'] == guest and dt + tolerance < r['remaining']:
            assert abs(row['remaining'] - row['weapon']) <= tolerance, row
        if won and dt + tolerance < loser + 500:
            clip, move = row['npc']
            assert not (move == 'cut' and re.match(r'BOTH_A[1-7]_', clip)), ('early Jedi counter', result, dt)
    return dict(result, censored='recording ended during recovery')


def run(args):
    if (args.results / 'hoth3').exists():
        raise FileExistsError('Choose a fresh results directory')
    times = durations(args.game_data)
    streams = [[], []]
    with mission(args, 'hoth3', fixture=lane['setup'], sv_fps=args.rate, g_npcspskill=0, remix='31:73:0') as server:
        profiles = {n: ('kyle/default', 'single_1', '4', str(n+1)) for n in range(2)}
        party = Party(server, 2, appearances=profiles)
        party.controller = 1
        for client in party.clients:
            client[2].request('saberstate')
            send(client, 'god')
        send(party.lead, 'notarget')
        send(party.lead, 'setviewpos 2550 270 25 180')
        send(party.clients[1], 'setviewpos 1880 0 25 0')
        party.pump(.7)
        party.hold('gunshot 3 1 2200 0 45 0 0 0', .30)
        party.pump(1.15)
        server.command('set g_debugSaberLocks 1')
        report = dict(rate=args.rate, tap=args.tap, hold_after=args.hold_after, streams=streams)
        try:
            with ThreadPoolExecutor(max_workers=1) as worker:
                contest(party, args, streams, worker)
            outcome = report['outcome'] = check(streams, args.rate, times)
            print(outcome, flush=True)
            assert 'censored' not in outcome, outcome
        finally:
            (server.results / 'lock-result.json').write_text(json.dumps(report) + '\n', encoding='utf8')


if __name__ == '__main__':
    if not __debug__:
        raise RuntimeError('This test requires assertions')
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ('game-data', 'package', 'build', 'results'):
        parser.add_argument('--' + key, type=Path, required=True)
    parser.add_argument('--rate', type=int, choices=(20, 40), default=40)
    parser.add_argument('--tap', action='store_true')
    parser.add_argument('--hold-after', action='store_true')
    options = parser.parse_args()
    ensure_test_desktop()
    options.players = 2
    run(options)
