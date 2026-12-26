# SPDX-License-Identifier: GPL-2.0-only
"""Compare two-client campaign saber reach through movement and combat barriers.

Run through the shared playtest lock. The server saves per-tick evidence and
health measurements for every case before testing the obstruction rules.
"""
import argparse
from copy import copy
from functools import partial
import json
import math
from pathlib import Path
import re
import struct
import time

from jar_test_desktop import ensure_test_desktop
from mp_arsenal_smoke import frame
from mp_campaign_play import Party, arena, mission
from mp_network_smoke import player_origin, send


LEVEL = 'vjun1'
SOLID, PLAYERCLIP, SHOTCLIP = 1, 0x10, 0x80
CASES = dict(open=0, playerclip=PLAYERCLIP, shotclip=PLAYERCLIP | SHOTCLIP, solid=SOLID, door=SOLID)
LANES = {case: 512*i for i, case in enumerate(CASES)}
HULL = 15
TARGET = 965
GAP = 50
LEFT, RIGHT = 939, 941
SQUAD = re.compile(r'NPC (\d+) target -?\d+ action \w+ squad \d+ rank \d+ '
                   r'health (\d+)/\d+ weapon (\d+) origin (-?\d+) (-?\d+) (-?\d+)')


def setup(mod, cases):
    # Named campaign enemies cannot join the reinforcement pool. No saber,
    # armor or autonomous firing. Keep enough health for both directions.
    folder = mod / 'ext_data/npcs'
    folder.mkdir(parents=True, exist_ok=True)
    (folder / 'cover_guard.npc').write_text(
        'cover_guard\n{\nplayerModel stormtrooper\nclass CLASS_STORMTROOPER\n'
        'playerTeam TEAM_ENEMY\nenemyTeam TEAM_PLAYER\nweapon WP_BLASTER\n'
        f'health 4000\nwidth {HULL}\nwalkSpeed 0\nrunSpeed 0\n}}\n', encoding='ascii')
    actors = [('spawner', f'"NPC_type" "cover_guard" "NPC_targetname" "guard_{case}"',
               TARGET, LANES[case]) for case in cases]
    # A named door has no proximity trigger and requires explicit activation.
    door = '{ "classname" "func_door" "model" "*1" "angle" "-1" "targetname" "gate" }'
    arena(mod, LEVEL, actors, extra_entities=[door] if 'door' in cases else [])
    path = mod / 'maps' / (LEVEL + '.bsp')
    data = path.read_bytes()
    lumps = [bytearray(data[a:a+n]) for a, n in struct.iter_unpack('<II', data[8:152])]
    assert len(lumps[8]) == 12 and len(lumps[7]) == 40 and len(lumps[1]) == 72
    for name, contents in (('playerclip', PLAYERCLIP), ('shotclip', PLAYERCLIP | SHOTCLIP), ('caulk', SOLID)):
        lumps[1] += struct.pack('<64sii', ('textures/common/'+name).encode('ascii'), 0, contents)

    def brush(box, material, inline=False):
        index = len(lumps[8])//12
        shader = {PLAYERCLIP: 1, PLAYERCLIP | SHOTCLIP: 2, SOLID: 3}[material]
        for axis in range(3):
            for sign in (-1, 1):
                normal = [0, 0, 0]
                normal[axis] = sign
                plane = (*normal, sign*box[axis + (3 if sign > 0 else 0)])
                lumps[9] += struct.pack('<3i', len(lumps[2])//16, shader, -1)
                lumps[2] += struct.pack('<4f', *plane) + struct.pack('<4f', *(-x for x in plane))
        lumps[8] += struct.pack('<3i', 6*index, 6, shader)
        if inline:
            lumps[7] += struct.pack('<6f4i', *box, 0, 0, index, 1)
        else:
            lumps[6] += struct.pack('<i', index)

    for case in cases:
        y = LANES[case]
        # Stop the setviewpos impulse behind the attacker. Neither backstop
        # lies between a blade and its target, even in the open control.
        brush((895, y-32, 0, 900, y+32, 128), PLAYERCLIP)
        brush((1030, y-32, 0, 1035, y+32, 128), PLAYERCLIP)
        if case not in ('open', 'door'):
            brush((LEFT, y-192, 0, RIGHT, y+192, 160), CASES[case])
    # The two leaves and world model include only static brushes. The gate
    # is a separate native mover, with no duplicate wall in world collision.
    for i, offsets in ((4, (44, 92)), (7, (36,))):
        for offset in offsets:
            struct.pack_into('<i', lumps[i], offset, len(lumps[6])//4)
    if 'door' in cases:
        y = LANES['door']
        brush((LEFT, y-192, 0, RIGHT, y+192, 160), SOLID, inline=True)
    header, body = bytearray(data[:8]), bytearray()
    for blob in lumps:
        header += struct.pack('<ii', 152+len(body), len(blob))
        body += blob
        body += bytes(-len(body) % 4)
    path.write_bytes(header + body)


def vitals(party, y):
    rows = SQUAD.findall(party.server.command('jar_squad'))
    matching = [tuple(map(int, row)) for row in rows if int(row[4]) == y]
    assert len(matching) == 1, (y, rows)
    actor, hp, weapon, x, _, z = matching[0]
    assert hp > 0 and weapon == 5 and x == TARGET, rows
    party.pump(.1)
    return dict(actor=actor, hp=hp, z=z, tick=int(party.latest[1][1]))


def capture(party, seat, actor):
    client = party.clients[seat]
    stamp = int(party.latest[seat][1])
    weapon, _, rows = frame(client)
    # EF_FIRING or a projectile would invalidate the passive-target control.
    assert not any(r[0] == 'missile' or (r[0] == 'npc' and int(r[14]) & (1 << 9)) for r in rows)
    npc, = [r for r in rows if r[0] == 'npc' and int(r[1]) == actor]
    assert npc[2] == '5' and not int(npc[14]) & 258, npc
    saber = client[2].request('saberstate').split()
    assert int(saber[1]) == stamp and int(saber[3]) == seat, saber
    entries = [entry.split(',') for entry in saber[10].split(';')]
    if seat == 1:
        assert weapon == 3
        player = player_origin(party.latest[seat])
        move, kind = saber[4:6]
    else:
        remote, = [r for r in rows if r[:2] == ['player', '1']]
        player = tuple(map(float, remote[5:8]))
        move, kind = next(row[2:4] for row in entries if row[:2] == ['actor', '1'])
    hits = [','.join(r) for r in entries if r[0] == 'hit' and r[2] == '1' and int(r[3]) == actor]
    return dict(player=player, target=tuple(map(float, npc[5:8])), move=int(move), cut=kind == 'cut', hits=hits)


def measure(p, case, same_side, duration):
    y = LANES[case]
    # Start the guest about four units from the stop. Rotate only after
    # settling. This gives both controls identical separation and pitch.
    p.command = 'move 0 0 0'
    send(p.clients[1], f'setviewpos {1011 if same_side else 919} {y} 25 {0 if same_side else 180}')
    p.pump(.55)
    aim = f'{TARGET} {y} 44'
    p.hold('gunshot 3 0 '+aim, .35)
    before = vitals(p, y)
    tracks = [{}, {}]
    start = before['tick']
    stop = time.monotonic() + duration + 6
    while time.monotonic() < stop:
        elapsed = int(p.latest[1][1]) - start
        if elapsed >= duration*1000 + 900:
            break
        p.command = f'gunshot 3 {int(elapsed < duration*1000)} {aim}'
        p.pump(.008)
        for seat, track in enumerate(tracks):
            tick = int(p.latest[seat][1])
            if tick not in track:
                track[tick] = capture(p, seat, before['actor'])
    else:
        raise AssertionError(('Snapshot timeout', case))
    p.command = 'move 0 0 0'
    after = vitals(p, y)
    assert before['actor'] == after['actor'] and before['z'] == after['z'], (before, after)
    tag = case + ('-same-side' if same_side else '-across')
    (p.server.results / (tag+'.json')).write_text(json.dumps(tracks) + '\n', encoding='utf8')
    result = summarize(case, same_side, before, after, tracks)
    print(tag, 'HP', before['hp'], after['hp'], 'shared cuts', result['cuts'],
          'shared hit events', result['hits'], 'reach', result['reach'], flush=True)
    return result


def summarize(case, same_side, before, after, tracks):
    common = tracks[0].keys() & tracks[1].keys()
    cuts = 0
    reach, hits = [], [set(), set()]
    y = LANES[case]
    for seat, track in enumerate(tracks):
        for tick, row in track.items():
            x, py, pz = row['player']
            nx, ny, nz = row['target']
            assert abs(py-y) <= 1 and abs(ny-y) <= 1 and abs(nx-TARGET) <= 1, (case, tick, row)
            assert abs(pz-nz) <= 3, (case, tick, row)
            # Require air on both sides of the barrier for the full cut.
            assert nx-HULL > RIGHT and (x-HULL > RIGHT if same_side else x+HULL < LEFT), (case, tick, row)
            reach.append(round(math.dist(row['player'], row['target']), 2))
            hits[seat].update(row['hits'])
    for tick in common:
        a, b = (t[tick] for t in tracks)
        assert math.dist(a['player'], b['player']) <= 2 and math.dist(a['target'], b['target']) <= 2
        if a['cut'] and b['cut'] and a['move'] == b['move']:
            cuts += 1
    return dict(before=before, after=after, samples=list(map(len, tracks)), shared=len(common), cuts=cuts,
                reach=[min(reach), max(reach)], hits=len(hits[0] & hits[1]), seen=list(map(len, hits)),
                damage=before['hp']-after['hp'])


def verify(results):
    failures = []
    for case, report in results.items():
        if (report['stop'] <= RIGHT if case == 'open' else abs(report['stop']-(LEFT-HULL)) > 1):
            failures.append((case, 'unexpected body stop', report['stop']))
        for lane in ('across', 'same_side'):
            r = report[lane]
            if r['shared'] < 15 or r['cuts'] < 3 or not all(abs(d-GAP) <= 2 for d in r['reach']):
                failures.append((case, lane, 'no matched cuts at the expected reach', r))
            if lane == 'same_side' or case in ('open', 'playerclip'):
                if r['damage'] <= 0 or not r['hits']:
                    failures.append((case, lane, 'no confirmed damage', r))
            elif r['damage'] or any(r['seen']):
                failures.append((case, lane, 'saber penetrated cover', r))
    assert not failures, failures


def run(args, rate):
    trial = copy(args)
    trial.players = 2
    trial.results = args.results / str(rate)
    cases = list(dict.fromkeys(args.cases))
    with mission(trial, LEVEL, fixture=partial(setup, cases=cases), d_npcfreeze=1,
                 g_knockback=0, sv_fps=rate) as server:
        p = Party(server, 2)
        p.controller = 1
        host, guest = p.clients
        for client in p.clients:
            client[2].request('saberstate')
        p.hold('gunshot 3 1 965 0 44', .4)
        p.pump(1)
        assert frame(guest)[0] == 3
        if 'door' in cases:
            assert re.search(r'ET_MOVER\s+func_door\b', server.command('entitylist')), 'Missing native door'
        reports = {}
        for case in cases:
            # Probe movement 120 units off the blade line, outside the
            # backstops. This also checks the door is closed in the game.
            send(host, f'setviewpos 900 {LANES[case]+120} 25 0')
            p.pump(.7)
            stop = player_origin(p.latest[0])[0]
            reports[case] = dict(stop=stop, across=measure(p, case, False, args.seconds),
                                 same_side=measure(p, case, True, args.seconds))
            (server.results / 'cover.json').write_text(json.dumps(reports, indent=2) + '\n', encoding='utf8')
        assert not p.entering and 'MOD_TELEFRAG' not in p.log()
    return reports


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ('game-data', 'package', 'build', 'results'):
        parser.add_argument('--' + key, type=Path, required=True)
    parser.add_argument('--cases', nargs='+', choices=CASES, default=list(CASES))
    parser.add_argument('--rates', nargs='+', type=int, choices=(20, 30, 40, 60), default=[40])
    parser.add_argument('--seconds', type=int, choices=range(2, 11), default=3)
    options = parser.parse_args()
    if not __debug__:
        raise RuntimeError('Assertions required')
    ensure_test_desktop()
    options.results.mkdir(parents=True)
    # Finish measuring every lane and rate before failing on a leak.
    for result in [run(options, rate) for rate in dict.fromkeys(options.rates)]:
        verify(result)
