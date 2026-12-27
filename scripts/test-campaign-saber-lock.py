# SPDX-License-Identifier: GPL-2.0-only
"""Save during a guest's saber lock and check both players on restore.

Use real movement and blade contact. Increase the lock chance during setup,
then turn locks off before reloading so a second engagement cannot mask the
first. Player bookmarks do not contain the other half of an NPC lock.
"""
import json
import math
from pathlib import Path
import runpy
import time

from jar_test_desktop import ensure_test_desktop
from mp_arsenal_smoke import frame as actor_frame
from mp_campaign_play import Party, mission
from mp_local_lab import arguments
from mp_network_smoke import player_origin, send


def read_lock(party, seat):
    row = party.clients[seat][2].request('saberlock').split()
    tick, cmd, slot, until, frame, enemy, legs, torso, hand = map(int, row[1:10])
    assert row[0] == 'saberlock' and len(row) == 13
    assert slot == seat and tick == int(party.latest[seat][1])
    return dict(tick=tick, cmd=cmd, until=until, frame=frame, enemy=enemy,
                legs=legs, torso=torso, hand=hand, velocity=list(map(float, row[10:])),
                position=player_origin(party.latest[seat]))


def capture(party, target):
    party.controller = 1
    start = time.monotonic()
    deadline = start + 32
    next_save = 0
    while time.monotonic() < deadline:
        guest = read_lock(party, 1)
        if guest['frame'] and guest['until'] > guest['tick'] + 6000 and guest['tick'] >= next_save:
            # Require the same live lock on either side of the write.
            party.command = 'move 0 0 0'
            next_save = guest['tick'] + 1500
            party.offset += len(party.log())
            send(party.lead, 'campaign jar_campaign_save 1')
            party.pump(5, r'Campaign checkpoint saved 1, \d+ bytes, 2 players')
            party.pump(.025)
            saved = read_lock(party, 1)
            if saved['frame'] and saved['until'] == guest['until'] and saved['enemy'] == guest['enemy']:
                npc, = [row for row in actor_frame(party.clients[1])[2] if row[0] == 'npc']
                assert int(npc[1]) == saved['enemy']
                assert math.dist(guest['position'], saved['position']) < 1
                assert all(abs(v) < 1 for v in saved['velocity'])
                return [read_lock(party, 0), saved]
            continue
        x, y, z = target(party)
        distance = math.dist(guest['position'], (x, y, z))
        forward = 93 if distance > 67 else 40 if distance > 48 else -30 if distance < 37 else 0
        side = int((time.monotonic()-start)/1.3) % 3 - 1
        party.command = f'gunshot 3 1 {x} {y} {z+17} {forward} {side*20} 0'
        party.pump(.022)
    raise AssertionError('No lock survived the checkpoint write')


def run(options):
    lane = runpy.run_path(str(Path(__file__).with_name('test-campaign-throw-guard.py')))
    with mission(options, 'hoth3', fixture=lane['setup'], d_npcfreeze=1,
                 g_npcspskill=2, sv_fps=40, remix='31:73:0') as server:
        server.command('set g_saberLockFactor 20')
        server.command('set g_debugSaberLocks 1')
        profiles = {n: ('kyle/default', 'single_1', '4', str(n+1)) for n in range(2)}
        party = Party(server, 2, appearances=profiles)
        for client in party.clients:
            send(client, 'god')
        send(party.lead, 'notarget')
        send(party.lead, 'setviewpos 2550 270 25 180')
        send(party.clients[1], 'setviewpos 2038 0 25 0')
        party.pump(.84)
        server.command('set d_npcfreeze 0')
        before = capture(party, lane['guard_position'])
        server.command('set g_debugSaberLocks 0')
        server.command('set g_saberLocking 0')
        party.offset += len(party.log())
        send(party.lead, 'campaign jar_campaign_load 1')
        party.pump(24, 'Campaign checkpoint restored 1, 2 returning, 2 players')
        party.pump(.035)
        assert not party.entering
        after = []
        stop = time.monotonic() + 1
        while time.monotonic() < stop:
            samples = [read_lock(party, n) for n in range(2)]
            if not after or all(a['tick'] > b['tick'] for a, b in zip(samples, after[-1])):
                after.append(samples)
                if min(s['tick']-r['tick'] for s, r in zip(samples, after[0])) >= 100:
                    break
            party.pump(.014)
        report = dict(saved=before, restored=after, frames=party.frames)
        (server.results/'locks.json').write_text(json.dumps(report, indent=2)+'\n', encoding='utf8')
        assert len(after) >= 3
        assert all(end['tick'] - start['tick'] >= 100 for start, end in zip(after[0], after[-1]))
        for seats in after:
            for saved, actor in zip(before, seats):
                assert not actor['frame'] and not actor['until']
                assert abs(actor['velocity'][2]) < 30 and math.dist(saved['position'], actor['position']) < 2, actor
            assert seats[1]['torso'] != before[1]['torso'] and seats[1]['legs'] != before[1]['legs']
        assert all(c[2].request('campaignrules').split()[1] == '31:73:0' for c in party.clients)
        print('Lock released at the checkpoint for both players', party.frames, flush=True)


if __name__ == '__main__':
    ensure_test_desktop()
    if not __debug__:
        raise RuntimeError('This test requires assertions')
    args = arguments()
    args.players = 4
    run(args)
