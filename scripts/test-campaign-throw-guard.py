# SPDX-License-Identifier: GPL-2.0-only
"""Observe campaign Jedi defending against each player's real saber throw.

Use --baseline only with a build predating the loose-hilt filter.
"""
import argparse
import json
import math
from pathlib import Path
import re
import time

from jar_test_desktop import ensure_test_desktop
from mp_arsenal_smoke import frame
from mp_campaign_play import Party, arena, mission
from mp_network_smoke import player_origin, send


PULL = 1342  # BOTH_SABERPULL in codemp/game/anims.h
DECISION = re.compile(
    r'Campaign throw defense (\d+): actor (\d+) owner (\d+) blade (\d+) '
    r'distance (\d+) band (\d+) roll (\d+)')
EVADE = re.compile(r'\((\d+)\) evading attack from height')
TARGET = re.compile(r'NPC (\d+) target (-?\d+).*?weapon 3 origin (-?\d+) (-?\d+) (-?\d+)')


def setup(mod):
    # A fixed lane keeps the flight reproducible. The Jedi still chooses
    # the enemy, whether to react and how to defend on each think.
    folder = mod / 'ext_data/npcs'
    folder.mkdir(parents=True, exist_ok=True)
    (folder / 'lane_guard.npc').write_text(
        'lane_guard\n{\nplayerModel reborn\nclass CLASS_REBORN\nrank ltjg\n'
        'playerTeam TEAM_ENEMY\nenemyTeam TEAM_PLAYER\nweapon WP_SABER\n'
        'saber Reborn\nhealth 1500\nFP_SABER_OFFENSE 2\nFP_SABER_DEFENSE 3\n'
        'walkSpeed 0\nrunSpeed 0\nvisrange 1024\n}\n', encoding='ascii')
    fields = '"NPC_type" "lane_guard" "NPC_targetname" "watch"'
    arena(mod, 'hoth3', [('spawner', fields, 2200, 0)])


def guard_position(party):
    actor, = [r for r in frame(party.clients[0])[2] if r[0] == 'npc']
    return tuple(round(float(v)) for v in actor[5:8])


def place_thrower(party, seat, distance):
    # setviewpos gives a 400-unit/s shove. Send it across the lane so a
    # different number of movement frames barely changes the throw range.
    x, y, _ = guard_position(party)
    send(party.clients[seat], f'setviewpos {x-distance} {y-105} 25 90')
    party.pump(.75)


def acquire(party, seat, distance):
    # A dodge or a throw can knock a stationary guard away from its spawn.
    # Set up the next pass relative to the live fighter, never its old mark.
    x, y, _ = guard_position(party)
    send(party.clients[1-seat], f'setviewpos {x-1600} {y+180} 25 0')
    party.pump(.35)
    place_thrower(party, seat, distance)
    if seat == 1:
        party.server.command('set d_npcfreeze 0')
    deadline = time.monotonic() + 15
    while time.monotonic() < deadline:
        party.pump(.65)
        row, = TARGET.findall(party.server.command('jar_squad'))
        npc, target = map(int, row[:2])
        if target == seat:
            party.pump(.15)
            point = guard_position(party)
            distances = [round(math.dist(player_origin(party.latest[i]), point)) for i in range(2)]
            if abs(distances[seat] - distance) > 3:
                place_thrower(party, seat, distance)
                continue
            assert distances[1-seat] > 1100, distances
            return dict(npc=npc, owner=seat, distances=distances, attempts=[])
    raise AssertionError(('No natural target selection at throw range', seat, distance, row))


def view(client, peer, stage):
    # Both reports describe one decoded network snapshot. Compare the
    # thrower's playerState with the actor sent to the other connection.
    weapon, _, rows = frame(client)
    actor, = [r for r in rows if r[0] == 'npc']
    assert weapon == 3 and int(actor[1]) == stage['npc'] and actor[2] == '3', (weapon, actor)
    assert not int(actor[14]) & 258, actor
    # A disarmed saber becomes a visible ET_MISSILE until recalled.
    drops = [(int(r[1]), int(r[3]), *map(float, r[5:8])) for r in rows
             if r[0] == 'missile' and r[2] == '3']
    state = client[2].request('saberstate').split()
    assert state[0] == 'saberstate' and int(state[3]) == peer, state
    rows = [r.split(',') for r in state[10].split(';')]
    moves = {int(r[1]): r for r in rows if r[0] == 'actor'}
    owner = stage['owner']
    torso = int(state[8] if peer == owner else moves[owner][4])
    npc = moves[stage['npc']]
    position = list(map(float, actor[5:8]))
    # The radius block path doesn't set an owner on EV_SABER_BLOCK.
    # Require the same event and location near this one Jedi on both peers.
    contacts = []
    for r in rows:
        if r[0] not in ('clash', 'hit'):
            continue
        if r[0] == 'hit' and (int(r[2]), int(r[3])) != (owner, stage['npc']):
            continue
        point = list(map(float, r[6:9]))
        if math.dist(point, position) < 90:
            contacts.append((r[0], int(r[1]), *point))
    return dict(tick=int(state[1]), torso=torso, move=npc[3], position=position,
                contacts=contacts, drops=drops)


def decisions(text, stage):
    results = []
    for row in DECISION.findall(text):
        tick, npc, owner, blade, distance, band, roll = map(int, row)
        assert (npc, owner) == (stage['npc'], stage['owner']) and blade > 1, row
        # The server truncates positive distances. A receding blade can
        # produce band zero at any distance. A midrange roll can be zero.
        assert ((band == 100 and distance < 100 and 3 <= roll <= 6) or
                (band == 200 and 100 <= distance < 200 and 0 <= roll <= 8) or
                (band == 0 and roll == 0)), row
        results.append(dict(tick=tick, blade=blade, distance=distance, band=band, roll=roll))
    assert len(results) == text.count('Campaign throw defense '), results
    return results


def assess(attempt):
    # The choice may lead to a push, a failed parry or no action. Never
    # count the diagnostic alone as a successful physical defense.
    pull, parries, clashes, hits = [], set(), set(), set()
    choices = [d['tick'] for d in attempt['decisions'] if d['band'] and d['roll']]
    prior = {p['move'] for p in attempt['before']}
    defended = False
    for a, b in attempt['samples']:
        if abs(a['tick'] - b['tick']) > 50:
            continue
        if a['torso'] == b['torso'] == PULL:
            pull.append(max(a['tick'], b['tick']))
        if not pull:
            continue
        chosen = bool(choices) and min(a['tick'], b['tick']) >= min(choices)
        if a['move'] == b['move'] and a['move'] not in prior and a['move'].startswith('parry-'):
            parries.add(a['move'])
            defended |= chosen
        for event in set(map(tuple, a['contacts'])) & set(map(tuple, b['contacts'])):
            if event[0] == 'clash':
                if event[1] not in clashes:
                    defended |= chosen
                clashes.add(event[1])
            else:
                hits.add(event[1])
    attempt.update(pull=[min(pull), max(pull)] if pull else [],
                   parries=sorted(parries), clashes=sorted(clashes), hits=sorted(hits))
    if not pull:
        return False
    for d in attempt['decisions']:
        assert min(pull)-125 <= d['tick'] <= max(pull)+125, (pull, d)
    return defended


def first_drop_gap(attempt, slot):
    # Compare the first TR_GRAVITY base with the same clash on both peers.
    # A later bounce can replace the base, so never substitute a later frame.
    first = []
    for peer in (0, 1):
        for pair in attempt['samples']:
            p = pair[peer]
            drops = [d for d in p['drops'] if d[0] == slot]
            if drops:
                if drops[0][1] != 6:  # TR_GRAVITY
                    return None
                clashes = {tuple(e) for e in p['contacts'] if e[0] == 'clash'}
                first.append((p['tick'], drops[0][2:], clashes))
                break
    if len(first) != 2 or abs(first[0][0] - first[1][0]) > 50:
        return None
    common = first[0][2] & first[1][2]
    return min((max(math.dist(point, event[2:]) for _, point, _ in first)
                for event in common), default=None)


def recover(party, stage, attempt, aim):
    # When defense outranks throw the defender can disarm the player.
    # DownedSaberThink accepts primary attack after the 3000 ms lockout.
    # Alt fire alone leaves the dropped saber on the floor for 20 seconds.
    peers = attempt['samples'][-1]
    if not any(p['drops'] for p in peers):
        return
    slots = {drop[0] for p in peers for drop in p['drops']}
    assert len(slots) == 1 and attempt['pull'], (peers, attempt['pull'])
    slot, = slots
    assert all(d['blade'] == slot for d in attempt['decisions']), attempt['decisions']
    seen = [max(p['tick'] for p in pair) for pair in attempt['samples']
            if all(any(d[0] == slot for d in p['drops']) for p in pair)]
    assert seen, peers
    recovery = dict(slot=slot, dropped=seen[0], clashGap=first_drop_gap(attempt, slot), samples=[])
    attempt['recovery'] = recovery
    stop = time.monotonic() + 5
    try:
        while time.monotonic() < stop:
            tick = min(p['tick'] for p in peers)
            present = [any(d[0] == slot for d in p['drops']) for p in peers]
            if not any(present):
                recovery.setdefault('released', tick)
                if tick >= recovery['released'] + 750 and all(p['torso'] != PULL for p in peers):
                    return
            press = all(present) and tick >= seen[0] + 3100
            if press:
                recovery.setdefault('primary', tick)
            party.command = f'gunshot 3 {int(press)} {aim}'
            party.pump(.045 if press else .1)
            peers = [view(c, i, stage) for i, c in enumerate(party.clients)]
            recovery['samples'].append(peers)
    finally:
        party.command = 'move 0 0 0'
    raise AssertionError(('Hilt recovery stalled', stage['owner'], slot, peers))


def resting_hilt(attempt):
    # Require a full second of paired TR_STATIONARY samples inside the
    # 256-unit defense scan before primary input recalls this same blade.
    r = attempt.get('recovery')
    if not r or 'primary' not in r:
        return False
    gap = first_drop_gap(attempt, r['slot'])
    if gap is None:
        return False
    # MIN_SABER_SLICE_DISTANCE plus two units for the snapped event origin.
    assert gap <= 52, ('Dropped hilt jumped away from clash', r['slot'], r['dropped'], gap)
    start = None
    for pair in r['samples']:
        ticks = [p['tick'] for p in pair]
        if len(ticks) != 2 or max(ticks) > r['primary']:
            break
        if not all(any(slot == r['slot'] and trajectory == 0 and math.dist(point, p['position']) < 256
                       for slot, trajectory, *point in p['drops']) for p in pair):
            start = None
            continue
        if start is None:
            start = max(ticks)
        if min(ticks) >= start + 1000:
            return True
    return False


def late_evades(recovery, evades):
    # Ignore the initial clash and stop before issuing the recall. A lit
    # returning blade can still legitimately draw a defensive reaction.
    return [t for t in evades if recovery['dropped'] + 800 <= t < recovery['primary']]


def check_hilts(stages, text, baseline):
    evades = list(map(int, EVADE.findall(text)))
    late = []
    active = False
    for stage in stages:
        rests = [resting_hilt(a) for a in stage['attempts']]
        assert any(rests), ('No paired clash and resting hilt', stage['owner'])
        for attempt in stage['attempts']:
            if attempt['pull']:
                start, end = attempt['pull']
                active |= any(start - 125 <= t <= end + 125 for t in evades)
            r = attempt.get('recovery')
            if r and 'primary' in r:
                assert r['dropped'] + 3000 <= r['primary'] < r['released'], r['slot']
                # Both players stand idle with only this hilt in the lane.
                late.extend((stage['owner'], t) for t in late_evades(r, evades))
    assert active, 'Missing live throw diagnostics from d_JediAI'
    if baseline:
        assert late, 'The loose-hilt baseline did not reproduce'
    else:
        assert not late, ('Jedi reacted to a loose hilt before recall', late)
    print('Late loose-hilt reactions', len(late), flush=True)


def cast(party, stage):
    owner = stage['owner']
    party.controller = owner
    client = party.clients[owner]
    actor, = [r for r in frame(client)[2] if r[0] == 'npc']
    x, y, z = map(float, actor[5:8])
    aim = f'{x} {y} {z+14}'
    party.hold(f'gunshot 3 0 {aim}', .25)
    before = [view(c, i, stage) for i, c in enumerate(party.clients)]
    assert all(p['torso'] != PULL and not p['contacts'] and not p['drops'] for p in before), before
    offset = len(party.log())
    attempt = dict(before=before, samples=[])
    stage['attempts'].append(attempt)
    start = time.monotonic()
    try:
        while time.monotonic() < start + 1.65:
            trigger = 2 if time.monotonic() < start + .26 else 0
            party.command = f'gunshot 3 {trigger} {aim}'
            party.pump(.035)
            peers = [view(c, i, stage) for i, c in enumerate(party.clients)]
            attempt['samples'].append(peers)
            if time.monotonic() >= start + 1.15 and all(p['torso'] != PULL for p in peers):
                break
    finally:
        party.command = 'move 0 0 0'
    attempt['decisions'] = decisions(party.log()[offset:], stage)
    passed = assess(attempt)
    print('Owner', owner, {k: v for k, v in attempt.items() if k not in ('before', 'samples')}, flush=True)
    recover(party, stage, attempt, aim)
    if 'recovery' in attempt:
        r = attempt['recovery']
        if 'primary' in r:
            r['lateEvades'] = late_evades(r, map(int, EVADE.findall(party.log()[offset:])))
        print('Recall', owner, {k: v for k, v in r.items() if k != 'samples'}, flush=True)
    return passed


def check(args):
    if not __debug__:
        raise RuntimeError('Throw guard checks require Python assertions')
    with mission(args, 'hoth3', fixture=setup, d_npcfreeze=1, g_npcspskill=2, sv_fps=40) as server:
        server.command('set g_debugDamage 2')
        server.command('set d_JediAI 1')
        party = Party(server, 2)
        initial = party.frames.copy()
        for i, client in enumerate(party.clients):
            client[2].request('saberstate')
            party.controller = i
            party.hold('gunshot 3 0 2200 0 40', .6)
        stages = []
        try:
            for seat in (1, 0):
                # Keep the old loose-hilt control at its original range. At
                # 189 the radius block can precede the first trajectory update.
                distance = 211 if seat or args.baseline else 189
                stage = acquire(party, seat, distance)
                stages.append(stage)
                assert stage['npc'] == stages[0]['npc']
                defended = False
                for _ in range(6):
                    defended |= cast(party, stage)
                    if defended and any(map(resting_hilt, stage['attempts'])):
                        break
                assert defended, ('No shared throw defense', seat, party.frames)
            check_hilts(stages, party.log(), args.baseline)
            assert 'MOD_TELEFRAG' not in party.log() and not party.entering
            assert all(b > a + 20 for a, b in zip(initial, party.frames)), party.frames
            print('Two-player throw guard snapshots', party.frames, flush=True)
        finally:
            report = dict(stages=stages, frames=party.frames, baseline=args.baseline)
            (server.results / 'throw-guard.json').write_text(json.dumps(report, indent=2) + '\n', encoding='utf8')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ('game-data', 'package', 'build', 'results'):
        parser.add_argument('--' + key, type=Path, required=True)
    parser.add_argument('--baseline', action='store_true', help='Expect the old loose-hilt reactions')
    options = parser.parse_args()
    ensure_test_desktop()
    options.players = 4
    check(options)
