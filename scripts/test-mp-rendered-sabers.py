# SPDX-License-Identifier: GPL-2.0-only
"""Optional private two-renderer saber trial on the campaign and FFA contact fixture.

Use --modes lock to force the first clash into a lock, freeze the NPC and
compare both demos with the guest's predicted commands. Use --require-timeout
to test idle expiry. With --defend-lock the NPC initiates the clash and the
guest stays idle. A fast server win will fail the timeout coverage check.

Run via the shared playtest lock. The server, both profiles and their maps are
disposable. Keep screenshots, demos and console evidence in a fresh results path.
"""
import argparse
from contextlib import ExitStack
from copy import copy
from functools import partial
import json
import math
import os
from pathlib import Path
import re
import runpy
import shutil
import struct
import subprocess
import time

import jar_test_desktop as guard
from mp_campaign_arrival import HARD_ERRORS, catalog, frame, picture_stats, playable, shot_path, state
from mp_campaign_play import arena, mission
from mp_listen_context_players import ContextWindow
from mp_listen_platforms import place
from mp_local_lab import laboratory, server_status
from mp_network_smoke import SECTION_MAP
from mp_scenario_server import scenario


HERE = Path(__file__).resolve().parent
CONTACT = runpy.run_path(str(HERE / 'test-mp-saber-contact.py'))['CONTACT']
FENCER = 'RebornFencer'


def guard_lane(lumps):
    # Keep an autonomous melee opponent in front of the idle guest.
    # Normal MP Jedi movement uses MASK_PLAYERSOLID. PLAYERCLIP stops
    # both bodies but is outside MASK_SHOT and the saber trace mask.
    # Keep the guest west of the lane, including placement tolerance.
    rails = ((934, -40, 0, 945, 40, 120), (988, -40, 0, 1008, 40, 120),
             (934, -40, 0, 1008, -20, 120), (934, 20, 0, 1008, 40, 120),
             (934, -40, 74, 1008, 40, 120))
    assert len(lumps[2]) == 12*16 and len(lumps[8]) == 12 and len(lumps[9]) == 6*12
    shader = len(lumps[1]) // 72
    lumps[1] += struct.pack('<64sii', b'textures/common/playerclip', 0, 0x10)
    for i, (x0, y0, z0, x1, y1, z1) in enumerate(rails, 1):
        for plane in ((-1, 0, 0, -x0), (1, 0, 0, x1), (0, -1, 0, -y0),
                      (0, 1, 0, y1), (0, 0, -1, -z0), (0, 0, 1, z1)):
            lumps[9] += struct.pack('<3i', len(lumps[2]) // 16, shader, -1)
            lumps[2] += struct.pack('<4f', *plane) + struct.pack('<4f', *(-n for n in plane))
        lumps[6] += struct.pack('<i', i)
        lumps[8] += struct.pack('<3i', 6*i, 6, shader)
    for i, offsets in ((4, (44, 92)), (7, (36,))):
        record = bytearray(lumps[i])
        for offset in offsets:
            struct.pack_into('<i', record, offset, 1 + len(rails))
        lumps[i] = bytes(record)


def rendered_arena(mod, level, campaign, lane=False, fast_opponent=False):
    """Keep the wire fixture's entity layout, collision and NPC. Add one vertex-lit room."""
    # Retail RebornFencer starts in style 1. Jedi_AdjustSaberAnimLevel
    # keeps enemy lieutenants (junior grade) on fast attacks.
    opponent = FENCER if campaign and lane and fast_opponent else 'RebornMaster'
    actors = [('spawner', f'"NPC_type" "{opponent}" "NPC_targetname" "guard" "spawnflags" "1"', 965, 0)]
    arena(mod, level, actors if campaign else [])
    path = mod / 'maps' / (level + '.bsp')
    data = path.read_bytes()
    lumps = [data[start:start+size] for start, size in struct.iter_unpack('<ii', data[8:152])]
    assert data[:8] == b'RBSP\x01\0\0\0' and not lumps[13] and len(lumps[1]) == 72
    # The model bounds cover -8192..8192 horizontally and -128..4096 vertically.
    # Coarse grid points all address one constant ambient/directed light sample.
    assert struct.unpack_from('<6f', lumps[7]) == (-8192, -8192, -128, 8192, 8192, 4096)
    lumps[0] = lumps[0].replace(b'"worldspawn"', b'"worldspawn" "gridsize" "1024 1024 512"', 1)
    lumps[1] += struct.pack('<64sii', b'textures/hoth/floorpanel_01', 0, 0)
    for index, offsets in ((4, (32, 80)), (7, (24,))):  # both leaves and the world model
        record = bytearray(lumps[index])
        for offset in offsets:
            struct.pack_into('<ii', record, offset, 0, 1)
        lumps[index] = bytes(record)
    if campaign and lane:
        guard_lane(lumps)
    lumps[5] = struct.pack('<i', 0)
    styles = bytes((0, 255, 255, 255))
    lumps[15] = bytes((65, 70, 80)) + bytes(9) + bytes((75, 72, 65)) + bytes(9) + styles + bytes((32, 42))
    lumps[16] = struct.pack('<iiB', 1, 1, 1)
    lumps[17] = bytes(17*17*9*2)

    # Clockwise faces when viewed from inside, with repeating stock texture.
    vertices, indices = [], []
    for axis, low, high in ((2, 0, 1024), (0, -2048, 2048), (1, -2048, 2048)):
        for value, normal in ((low, 1), (high, -1)):
            base = len(vertices)
            for u, v in ((0, 0), (0, 1), (1, 1), (1, 0)):
                point, direction, uv = [0]*3, [0]*3, []
                point[axis], direction[axis] = value, normal
                for i, bit in enumerate((u, v), 1):
                    j = (axis+i) % 3
                    point[j] = 1024*bit if j == 2 else 4096*bit-2048
                    uv.append(point[j]/128)
                vertices.append(struct.pack('<16f16B', *point, *uv, *([0]*8), *direction,
                                            128, 133, 145, 255, *([255]*12)))
            winding = (0, 1, 2, 0, 2, 3) if normal == 1 else (0, 2, 1, 0, 3, 2)
            indices.extend(base + i for i in winding)
    lumps[10] = b''.join(vertices)
    lumps[11] = struct.pack(f'<{len(indices)}i', *indices)
    lumps[13] = struct.pack('<7i8B14i12f2i', 1, -1, 3, 0, len(vertices), 0, len(indices),
                            *styles, *styles, -3, -1, -1, -1, *([0]*10), *([0.0]*12), 0, 0)
    header, body = bytearray(data[:8]), bytearray()
    for blob in lumps:
        header.extend(struct.pack('<ii', 152+len(body), len(blob)))
        body.extend(blob)
        body.extend(bytes(-len(body) % 4))
    path.write_bytes(header + body)


def check_session(server, level, players, campaign):
    deadline = time.monotonic() + 25
    while time.monotonic() < deadline:
        fields, roster = server_status(server.port)
        if roster == ['Control', 'Guest'] and fields.get('mapname') == level:
            assert fields.get('g_gametype') == '0' and fields.get('jar_campaign', '0') == str(int(campaign))
            assert not fields.get('jar_remix') and fields.get('jar_sandbox', '0') == '0'
            if not campaign or playable([state(p.text()) for p in players], catalog().index(level)):
                return
        time.sleep(.3)
    raise AssertionError(('Missing playable pair', level, roster))


def diagnostics(text):
    text = re.sub(r'\^[0-9]', '', text)
    assert not HARD_ERRORS.search(text), 'Client reported engine or mission error'
    assert set(re.findall(r'SDL audio driver is "([^"]+)"', text)) == {'dummy'}
    assert 'DUEL_BEGIN' in text and 'DUEL_END' in text
    block = text.split('DUEL_BEGIN', 1)[1].split('DUEL_END', 1)[0]
    corrections = [float(x) for x in re.findall(r'Prediction miss: (\S+)', block)]
    assert all(math.isfinite(x) and x >= 0 for x in corrections)
    warnings = ('prediction error', 'exceeded PACKET_BACKUP', 'WARNING: dropped event', 'WARNING: double event',
                'WARNING: changed predicted event', 'PredictionTeleport', 'Double prediction decay', 'not moved')
    # cg_showMiss prints the command time after prediction. Include
    # negative values. The former saber seed could overwrite that clock.
    clocks = [(int(cmd), int(now)) for cmd, now in re.findall(r'\[(-?\d+) : (-?\d+)\]', block)]
    return dict(predictions=len(clocks), time_outliers=sum(abs(now-cmd) > 2000 for cmd, now in clocks),
                misses=len(corrections), max_correction=max(corrections, default=0),
                over_1=sum(x > 1 for x in corrections), over_10=sum(x > 10 for x in corrections),
                warnings={k: block.count(k) for k in warnings},
                dropped=sum(map(int, re.findall(r'Dropped (\d+) packets', block))),
                blocks=block.count('EV_SABER_BLOCK'), flares=block.count('EV_SABER_CLASHFLARE'),
                hits=block.count('EV_SABER_HIT'))


def samples(output, seat):
    # --alert-demo gives player command activity and position independently
    # of rendered events or keys dispatched on the private desktop.
    frames = {}
    for line in output.splitlines():
        t, slot, hp, armor, firing, blaster, x, y, *actors = line.split()
        assert int(slot) == seat and int(hp) > 0 and blaster == '0', (t, slot, hp, blaster)
        frames[int(t)] = (int(firing), int(hp), float(x), float(y))
    return frames


def blade_frames(reader, demo, seat):
    data = subprocess.check_output([str(reader), '--saber-demo', str(demo)], text=True, timeout=30)
    frames = {}
    for line in data.splitlines():
        columns = line.split()
        tick, cmd, player, hp, firing, weapon, held, move, blocked, timer, anim, flip, torso = map(int, columns[:13])
        assert player == seat and hp > 0 and tick not in frames, (tick, player, hp)
        actors = {seat: (weapon, held, move, anim, flip)}
        for entry in columns[16:]:
            fields = entry.split(',')
            number = int(fields[0])
            assert number not in actors and len(fields) == 9
            actors[number] = tuple(map(int, fields[1:6]))
        frames[tick] = (cmd, firing, blocked, timer, torso, actors)
    return frames


def strong_guards(tracks, ticks, moves):
    # Heavy attacks can take the ordinary directional block path rather
    # than the fast-cut physical resolver. Verify a complete handoff from
    # the guest's pending block to the move observed by both renderers.
    game = HERE.parent / 'codemp/game'
    animations = re.findall(r'^\s*([A-Z0-9_]+)\s*,',
                            (game / 'anims.h').read_text(encoding='utf8').split('typedef enum', 1)[1], re.M)
    shared = (game.parent / 'qcommon/q_shared.h').read_text(encoding='utf8')
    codes = re.findall(r'^\s*(BLOCKED_\w+)\s*,', shared, re.M)
    assert codes[0] == 'BLOCKED_NONE'
    directions = {codes.index('BLOCKED_' + side): moves.index('LS_PARRY_' + move)
                  for side, move in (('UPPER_RIGHT', 'UR'), ('UPPER_LEFT', 'UL'),
                                     ('LOWER_RIGHT', 'LR'), ('LOWER_LEFT', 'LL'), ('TOP', 'UP'))}
    ready = moves.index('LS_READY')
    swings, played = set(), []
    for i, tick in enumerate(ticks):
        _, firing, block, _, _, actors = tracks[1][tick]
        common = actors.keys() & tracks[0][tick][5].keys()
        opponents = common - {0, 1}
        if not opponents or 1 not in common:
            continue
        opponent, = opponents
        clip = animations[actors[opponent][3]]
        if clip.startswith('BOTH_A3_'):
            swings.add(tick)
        if (block not in directions or firing or actors[1][2] != ready or
                not clip.startswith(('BOTH_A3_', 'BOTH_R3_'))):
            continue
        for later in ticks[i+1:]:
            _, pressed, pending, clock, torso, next_actors = tracks[1][later]
            if later-tick > 150 or pressed or pending not in (0, block):
                break
            if pending or 1 not in tracks[0][later][5]:
                continue
            expected = directions[block]
            if clock > 0 and torso > 0 and next_actors[1][2] == expected:
                played.append(dict(at=tick, clip=clip, move=moves[expected], played=later, remaining=clock))
            break
    return dict(strong_ticks=len(swings), responses=played)


def compare_blades(reader, directory, result):
    # Read both demo streams using the client's actual delta decoder. The
    # observer only sees the replicated weapon, holster, move, clip and flip.
    tracks = []
    for seat, name in enumerate(('Control', 'Guest')):
        demo, = directory.glob(f'{name}-duel.dm_*')
        tracks.append(blade_frames(reader, demo, seat))
    ticks = sorted(tracks[0].keys() & tracks[1].keys())
    assert len(ticks) == result['shared_ticks'] and len(ticks) > 20
    seen, changes = {}, {}
    previous, timers, parries = {}, [0, 0], []
    names = move_names()
    guest_guards = []
    for tick in ticks:
        a, b = (track[tick][5] for track in tracks)
        for who in a.keys() & b.keys():
            assert a[who] == b[who], ('Observed saber mismatch', tick, who, a[who], b[who])
            seen[who] = seen.get(who, 0) + 1
            if who in previous and previous[who] != a[who]:
                changes[who] = changes.get(who, 0) + 1
            if who == 1:
                cmd, firing, blocked, timer, torso, actors = tracks[1][tick]
                move = actors[who][2]
                if (0 <= move < len(names) and names[move].startswith('LS_PARRY_') and
                        not firing and not blocked and timer > 0 and torso > 0):
                    guest_guards.append((tick, move, timer))
            previous[who] = a[who]
    assert min(seen.get(i, 0) for i in (0, 1)) > 20
    assert changes.get(1, 0) > 0 and any(count for n, count in changes.items() if n != 1)
    for seat, rows in enumerate(tracks):
        last = None
        for current in rows.values():
            cmd, firing, blocked, timer, torso, actors = current
            if (last and not blocked and not last[2] and actors[seat] == last[5][seat] and
                    0 < cmd-last[0] <= 100 and timer > 0 and abs(last[3]-timer-(cmd-last[0])) <= 1):
                timers[seat] += 1
            last = current
    assert timers[1] > 0 and (result['campaign'] or timers[0] > 0), timers
    for parry in result['server']['parries']:
        # A dropped packet can hide the queued move. Match the first common
        # tick on which the selected parry is playing on both connections.
        move = names.index(parry['move'])
        for tick, playing, timer in guest_guards:
            if 0 <= tick-parry['time'] <= 200 and playing == move and timer <= parry['recovery']:
                parries.append(dict(move=parry['move'], time=parry['time'], tick=tick, remaining=timer))
                break
    report = dict(ticks=len(ticks), matching=seen, changes=changes, countdowns=timers, parries=parries,
                  guard_ticks=len(guest_guards), guard_moves=sorted({names[m] for _, m, _ in guest_guards}))
    if result.get('strong_control'):
        report['directional'] = strong_guards(tracks, ticks, names)
    return report


def move_names():
    # Resolve move numbers against this checkout instead of freezing enum offsets.
    source = (HERE.parent / 'codemp/game/bg_public.h').read_text(encoding='utf8')
    start = re.search(r'\bLS_NONE\s*=\s*0,', source).start()
    names = re.findall(r'^\s*(LS_\w+)\s*(?:=\s*0\s*)?,', source[start:source.index('LS_MOVE_MAX', start)], re.M)
    assert names[4] == 'LS_A_TL2BR' and names[10] == 'LS_A_T2B'
    return names


def fencer_evidence(reader, directory):
    # Verify the active NPC and actual fast cuts on both connections. Master
    # uses CLASS_SHADOWTROOPER. Exclude specials, starts and recoveries.
    game = HERE.parent / 'codemp/game'
    classes = re.findall(r'^\s*(CLASS_\w+)\s*,', (game / 'teams.h').read_text(encoding='utf8'), re.M)
    reborn = classes.index('CLASS_REBORN')
    animations = re.findall(r'^\s*([A-Z0-9_]+)\s*,',
                            (game / 'anims.h').read_text(encoding='utf8').split('typedef enum', 1)[1], re.M)
    start = animations.index('BOTH_A1_T__B_')
    end = animations.index('BOTH_A1_TR_BL')
    assert end-start == 6
    entities, cuts = set(), []
    for name in ('Control', 'Guest'):
        demo, = directory.glob(f'{name}-duel.dm_*')
        output = subprocess.check_output([str(reader), '--actor-combat-demo', str(demo)], text=True, timeout=30)
        observed = set()
        for line in output.splitlines():
            tick, _, _, *entries = line.split()
            for entry in entries:
                if entry.startswith('n,'):
                    actor, kind, _, torso = map(int, entry.split(',')[1:])
                    assert kind == reborn, (name, tick, actor, kind)
                    entities.add(actor)
                    if start <= torso <= end:
                        observed.add((int(tick), animations[torso]))
        cuts.append(observed)
    assert len(entities) == 1, ('Expected a single fencer', entities)
    entity, = entities
    shared = cuts[0] & cuts[1]
    return dict(name=FENCER, entity=entity, shared_fast_ticks=len(shared),
                moves=sorted({move for _, move in shared}))


def contacts(log, guest):
    names = move_names()
    rows = CONTACT.findall(log)
    parries = []
    for row in rows:
        assert 0 <= float(row[7]) <= 1
        if row[3] != '1' or row[13] != '1' or row[10] == row[11]:
            continue
        when, move, recovery = int(row[6]), names[int(row[11])], int(row[14])
        tick = min(guest, key=lambda t: abs(t-when))
        if move.startswith('LS_PARRY_') and abs(tick-when) <= 100 and not guest[tick][0]:
            parries.append(dict(time=when, move=move, recovery=recovery, snapshot=tick))
    return dict(clashes=len(rows), guest_cuts=sum(r[0] == '1' for r in rows), parries=parries)


def release(window):
    window.dispatch_binding(lambda: window.key(ord('K'), False))


def exchange(players, windows, images, label, attacking, seconds):
    # Hold the actual +attack binding through SDL while both client prediction
    # loops run normally. Only queue screenshot commands, never synthetic hits.
    with ExitStack() as held:
        for seat in attacking:
            window = windows[seat]
            window.send_binding(ord('K'), hold=True)
            held.callback(release, window)
        time.sleep(seconds/2)
        pending = [p.queue('screenshot_png ' + label) for p in players]
        for p, done in zip(players, pending):
            p.wait(done, 15)
            images[p.name][label] = picture_stats(frame(shot_path(p, label)))
        time.sleep(seconds/2)


LOCK_CMD = re.compile(
    r'NPC lock prediction (\d+): cmd (\d+) enemy (\d+) frame (\d+) other (\d+) until (\d+)'
    r' result (\d+) expires (\d+) velocity (-?\S+) (-?\S+) (-?\S+) jump (\d+)')


def lock_track(reader, demo, seat):
    output = subprocess.check_output([str(reader), '--lock-demo', str(demo)], text=True, timeout=30)
    frames = {}
    for line in output.splitlines():
        tick, cmd, slot, enemy, pose, until, *rest = line.split()
        assert int(slot) == seat
        actors = dict(tuple(map(int, other.split(','))) for other in rest[6:])
        assert len(rest) >= 6
        frames[int(tick)] = dict(cmd=int(cmd), enemy=int(enemy), pose=int(pose), until=int(until),
                                 v=list(map(float, rest[3:6])), actors=actors)
    return frames


def lock_report(reader, folder):
    spectator, fighter = [lock_track(reader, next(folder.glob(f'{name}-duel.dm_*')), seat)
                          for seat, name in enumerate(('Control', 'Guest'))]
    text = (folder / 'Guest-console.log').read_text(encoding='utf8', errors='replace')
    text = text.split('DUEL_BEGIN', 1)[1].split('DUEL_END', 1)[0]
    commands = LOCK_CMD.findall(text)
    assert commands and len(commands) == text.count('NPC lock prediction '), 'No complete lock predictions'
    live = {t: row for t, row in fighter.items() if row['pose'] and row['until'] > t and row['enemy'] >= 32}
    paired, grounded = [], []
    for t in sorted(live.keys() & spectator.keys()):
        row = live[t]
        npc = row['enemy']
        if not row['actors'].get(npc):
            continue
        observed = spectator[t]['actors']
        if observed.get(1) == row['pose'] and observed.get(npc) == row['actors'][npc]:
            paired.append(t)
            # Lock placement on the ground can still produce sub-unit
            # vertical motion. A draw propels the player in the XY plane.
            if math.hypot(*row['v'][:2]) < 1 and abs(row['v'][2]) < 35:
                grounded.append(t)
    lost, stale, early, timed, stuck, jump = set(), set(), set(), set(), set(), {}
    for raw in commands:
        snap, cmd, enemy, pose, other, until, result, expires = map(int, raw[:8])
        if snap not in live or live[snap]['until'] != until:
            continue
        assert enemy == live[snap]['enemy'] and pose
        vel = list(map(float, raw[8:11]))
        if cmd < until:
            early.add((snap, cmd))
            if not other:
                stale.add((snap, cmd))
            if not result or expires != until:
                lost.add((snap, cmd))
        else:
            timed.add((snap, cmd))
            if result or expires:
                stuck.add((snap, cmd))
        if int(raw[11]) or (vel[2] >= 100 and math.hypot(*vel[:2]) >= 100):
            jump[snap, cmd] = (snap, cmd, vel)
    assert len(paired) >= 10 and len(early) >= 10, (len(paired), len(early), len(commands))
    # A valid win can interrupt the contest early. For a timeout trial,
    # require a paired observation near the deadline and a subsequent
    # acknowledged release. A missing demo tail cannot count as success.
    deadline = live[paired[-1]]['until']
    ended = next((t for t in sorted(fighter) if t > paired[-1]
                  and not fighter[t]['pose'] and not fighter[t]['until']), None)
    assert ended is not None, 'No observed server release'
    return dict(snapshots=len(live), paired=len(paired), grounded=len(grounded), first=paired[0],
                last=paired[-1], deadline=deadline, ended=ended, held_past_expiry=len(stuck),
                predictions=len(commands), early=len(early), old_partner=len(stale), expires=len(timed),
                early_breaks=len(lost), shoves=len(jump), examples=list(jump.values())[:4])


def locked_fight(server, players, windows, images, defend):
    guest = players[1]
    # Start a lock on contact. Hold the NPC after the first observed
    # prediction. A server-side win can still complete before the hold.
    server.command('set g_saberLockFactor 20')
    server.command('set g_saberLocking 1')
    server.command('set g_debugSaberLocks 1')
    if defend:
        server.command('set g_saberLockRandomNess 0')
    # Keep the opponent idle until the server has applied the wake-up
    # command and can respond to the next request. Without separation a
    # hard opponent can finish the contest before the hold command.
    if defend:
        guest.do('notarget')
    server.command('set d_npcfreeze 0')
    if defend:
        time.sleep(.70)
        cue = guest.queue('notarget')
    else:
        windows[1].send_binding(ord('K'), hold=True)
    try:
        # Watch just this game's logfile over a bounded first clash.
        deadline = time.monotonic() + 10
        while 'NPC lock prediction ' not in guest.text():
            assert guest.process.poll() is None
            if time.monotonic() >= deadline:
                raise AssertionError('No predicted campaign lock in the guest log')
            time.sleep(.020)
        server.command('set d_npcfreeze 1')
        if defend:
            guest.wait(cue, 3)
        server.command('set g_debugSaberLocks 0')
        server.command('set g_saberLocking 0')
    finally:
        if not defend:
            release(windows[1])
    exchange(players, windows, images, 'held', [], 9)
    exchange(players, windows, images, 'released', [], 3)



def fight(server, players, campaign, loss, seconds, lane, nudge=None, defend=False):
    owner, guest = players
    windows = [ContextWindow(p) for p in players]
    images = {p.name: {} for p in players}
    for p in players:
        p.do('ui_openmenu jarMPPause', 'ui_openmenu jar_probe_empty', 'togglemenu',
             'bind F8 "execq watch.cfg"', 'bind K "+attack"', 'god', 'weaponclean 3')
    if campaign:
        owner.do('notarget')
        place(owner, 1120, 210, 32, 228)
    else:
        place(owner, 965, 0, 32, 180)
    # A campaign loadout initially holsters the saber. Draw out of reach
    # of any opponent and leave the warm-up outside both measured demos.
    for window in windows[int(campaign):]:
        window.send_binding(ord('K'), hold=True)
        try:
            time.sleep(.45)
        finally:
            release(window)
    place(guest, 915, 0, 32, 0)
    for seat, (p, window) in enumerate(zip(players, windows)):
        p.record('duel')
        p.do('cg_noPredict 0', 'cg_debugEvents 1', 'showdrop 1', f'net_dropsim {loss if seat else 0}')
        window.cvar('g_synchronousClients', 0)
        window.cvar('cg_noPredict', 0)
        window.cvar('cg_debugEvents', 1)
        window.cvar('net_dropsim', loss if seat else 0)
        if nudge is not None and seat:
            p.do(f'cl_timeNudge {nudge}')
            window.cvar('cl_timeNudge', nudge)
        p.do('echo DUEL_BEGIN', 'cg_showMiss 2' if nudge is None else 'cg_showMiss 3')

    if nudge is None:
        free_fight(server, players, windows, images, campaign, seconds, lane)
    else:
        locked_fight(server, players, windows, images, defend)
    for p in players:
        p.do('wait 15', 'cg_showMiss 0', 'echo DUEL_END', 'net_dropsim 0', 'stoprecord')
    return images


def free_fight(server, players, windows, images, campaign, seconds, lane):
    guest = players[1]
    if campaign:
        server.command('set d_npcfreeze 0')
    exchange(players, windows, images, 'defend', [] if campaign else [0], seconds)
    exchange(players, windows, images, 'attack', [1], seconds)
    if campaign:
        # A moving NPC can flank or jump past a stationary guest. Regroup once
        # before the second exchange. Exclude setup teleports from corrections.
        server.command('set d_npcfreeze 1')
        guest.do('cg_showMiss 0')
        position = re.search(r'weapon 3 origin (-?\d+) (-?\d+) ', server.command('jar_squad'))
        assert position, 'Campaign saber opponent missing after first exchange'
        x, y = int(position[1]), int(position[2])
        if lane:
            assert 958 <= x <= 975 and abs(y) <= 7, ('Jedi left the lane', x, y)
            place(guest, 915, 0, 32, 0)
        else:
            place(guest, x-47, y, 32, 0)
        guest.do('wait 20', 'cg_showMiss 2')
        server.command('set d_npcfreeze 0')
        exchange(players, windows, images, 'counter', [1], seconds)
        exchange(players, windows, images, 'guard', [], seconds)
    else:
        exchange(players, windows, images, 'clash', [0, 1], seconds)


def review(server, clients, players, images, campaign, loss):
    tracks, reports = [], {}
    reader = clients.build.resolve() / 'jar_mp_snapshot_tests.exe'
    for seat, p in enumerate(players):
        assert p.process.poll() == 0, (p.name, p.process.poll())
        output = (clients.results / f'{p.name}-stdout.log').read_text(encoding='utf8', errors='replace')
        assert 'SDL audio device shut down.' in output, p.name
        text = (clients.results / f'{p.name}-console.log').read_text(encoding='utf8', errors='replace')
        demo, = clients.results.glob(f'{p.name}-duel.dm_*')
        rows = subprocess.check_output([str(reader), '--alert-demo', str(demo)], text=True, timeout=30)
        track = samples(rows, seat)
        tracks.append(track)
        assert len(track) > 20, (p.name, len(track))
        reports[p.name] = dict(renderer=p.renderer, frames=images[p.name], console=diagnostics(text),
                               snapshots=len(track), firing=sum(t[0] for t in track.values()),
                               min_health=min(t[1] for t in track.values()))
    common = tracks[0].keys() & tracks[1].keys()
    log = (server.results / 'qconsole.log').read_text(encoding='utf8', errors='replace')
    assert not HARD_ERRORS.search(log), 'Server reported engine or mission error'
    result = dict(campaign=campaign, level=server.map_name, guest_loss_percent=loss,
                  clients=reports, shared_ticks=len(common),
                  close_ticks=sum(math.dist(tracks[0][t][2:], tracks[1][t][2:]) <= 80 for t in common),
                  server=contacts(log, tracks[1]))
    if campaign and clients.fast_opponent:
        result['fast_opponent'] = fencer_evidence(reader, clients.results)
        print('Guard lane opponent', result['fast_opponent'], flush=True)
        attackers = {int(r[0]) for r in CONTACT.findall(log) if r[3] == '1'}
        assert attackers <= {result['fast_opponent']['entity']}, ('Unexpected guest attackers', attackers)
    (clients.results.parent / 'result.json').write_text(json.dumps(result, indent=2) + '\n', encoding='utf8')
    return result


def verify(result):
    campaign, server = result['campaign'], result['server']
    assert result['shared_ticks'] > 20, 'No sustained shared snapshots'
    for name, info in result['clients'].items():
        frames = info['frames'].values()
        assert len({f['fingerprint'] for f in frames if f['visible']}) >= 2, (name, 'No visible movement')
        log = info['console']
        assert log['predictions'] > 20, (name, 'Prediction was not active')
        if campaign:
            assert not log['time_outliers'], (name, 'Campaign command clock jumped', log['time_outliers'])
        assert log['blocks'] or log['flares'], (name, 'No rendered saber clash')
        if result.get('defend_lock'):
            assert 'locks' in result and not info['firing'], (name, 'Unexpected attack during idle defense')
        elif name == 'Guest' or not campaign:
            assert 0 < info['firing'] < info['snapshots'], (name, 'Missing attack or release')
        else:
            assert not info['firing'], 'Observer attacked'
    if result['guest_loss_percent']:
        assert result['clients']['Guest']['console']['dropped'], 'Guest loss was not observed'
    if 'locks' in result:
        locks = result['locks']
        assert locks['grounded'] >= 10, 'No sustained, stationary lock on both clients'
        assert not (locks['early_breaks'] or locks['shoves'] or locks['held_past_expiry']), locks
        if result['require_timeout']:
            assert locks['last'] >= locks['deadline']-200, locks
            assert locks['deadline'] <= locks['ended'] <= locks['deadline']+200, locks
        return
    if campaign:
        if result.get('strong_control'):
            direction = result['blades']['directional']
            assert direction['strong_ticks'], 'No common strong cut by the master'
            assert direction['responses'], 'No paired directional guard against a strong swing or return'
            return
        if 'fast_opponent' in result:
            assert result['fast_opponent']['shared_fast_ticks'], 'No common fast cut by the fencer'
        assert server['parries'], 'No guard change for an idle guest matched a server parry'
        assert all(0 < row['recovery'] <= 500 for row in server['parries']), 'Invalid parry recovery'
        assert server['guest_cuts'], 'No guest-initiated clash'
        if 'blades' in result:
            assert result['blades']['parries'], 'Did not see the chosen parry played on both clients'
    else:
        assert not server['clashes'], 'Campaign resolver ran in FFA'
        assert result['close_ticks'] > 10, 'No sustained PvP combat range'


def run(args, mode, rate):
    trial = copy(args)
    trial.results = args.results / f'{mode}-{rate}'
    campaign = mode in ('campaign', 'lock')
    lane = args.guard_lane or mode == 'lock'
    nudge = args.nudge if mode == 'lock' else None
    # Vjun supplies the guest with stock rank-two saber defense.
    level = ('vjun1' if lane else 'hoth3') if campaign else SECTION_MAP
    prepare = partial(rendered_arena, level=level, campaign=campaign, lane=lane,
                      fast_opponent=args.fast_opponent)
    if campaign:
        match = mission(trial, level, fixture=prepare, d_npcfreeze=1, g_npcspskill=2, sv_fps=rate)
    else:
        match = scenario(trial.game_data, trial.build, trial.results / level, level, prepare=prepare,
                         jar_sandbox=0, jar_campaign=0, developer=1, sv_fps=rate)
    clients = copy(trial)
    clients.results = trial.results / 'clients'
    with match as server, laboratory(clients) as lab:
        server.command('set d_saberSPStyleDamage 1')
        server.command('set d_JediAI 1')
        if campaign:
            server.command('set g_saberLocking 0')
            server.command('set g_saberDamageScale .025')
        (lab.mod / 'maps').mkdir()
        bsp = server.mod / 'maps' / (level + '.bsp')
        shutil.copyfile(bsp, lab.mod / 'maps' / bsp.name)
        endpoint = f'connect 127.0.0.1:{server.port}'
        settings = ('set developer 1', 'set con_notifytime 0', 'set cg_thirdPerson 1',
                    'set cl_allowDownload 0', 'set sv_master3 ""', 'set sv_master4 ""',
                    'set sv_master5 ""', f'set snaps {rate}')
        control = lab.client('Control', endpoint, settings=settings)
        lab.suite['Player'] = partial(lab.suite['Player'], renderer='rdjar-mp-rend2')
        guest = lab.client('Guest', endpoint, settings=settings)
        players = control, guest
        for client in players:
            client.wait('SDL audio driver is "dummy".', 5)
            client.wait(f'CM_LoadMap( maps/{level}.bsp', 5)
        check_session(server, level, players, campaign)
        images = fight(server, players, campaign, args.guest_loss, args.seconds, lane, nudge,
                       args.defend_lock and mode == 'lock')
        check_session(server, level, players, campaign)
    result = review(server, clients, players, images, campaign, args.guest_loss)
    if mode == 'lock':
        reader = clients.build.resolve() / 'jar_mp_snapshot_tests.exe'
        result['locks'] = lock_report(reader, clients.results)
        result.update(nudge=nudge, require_timeout=args.require_timeout, defend_lock=args.defend_lock)
        print('Lock predictions', result['locks'], flush=True)
        (trial.results / 'result.json').write_text(json.dumps(result, indent=2) + '\n', encoding='utf8')
    if campaign and args.strong_control:
        result['strong_control'] = True
    if args.compare_demos and mode != 'lock':
        reader = clients.build.resolve() / 'jar_mp_snapshot_tests.exe'
        result['blades'] = compare_blades(reader, clients.results, result)
        (trial.results / 'result.json').write_text(json.dumps(result, indent=2) + '\n', encoding='utf8')
        print('Paired demos', result['blades'], flush=True)
    print(mode, rate, result['server'], {k: v['console'] for k, v in result['clients'].items()}, flush=True)
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('game-data', 'package', 'build', 'results'):
        parser.add_argument('--' + name, type=Path, required=True)
    parser.add_argument('--modes', nargs='+', choices=('campaign', 'ffa', 'lock'), default=['campaign', 'ffa'])
    parser.add_argument('--rates', nargs='+', choices=(20, 30, 40, 60), type=int, default=[40])
    parser.add_argument('--seconds', type=int, choices=range(3, 16), default=5, help='Seconds per exchange')
    parser.add_argument('--compare-demos', action='store_true',
                        help='Compare observed blade moves, recovery and animation changes on the two recordings')
    parser.add_argument('--guard-lane', action='store_true',
                        help='Constrain NPC movement in the Vjun rank-two defense fixture')
    parser.add_argument('--fast-opponent', action='store_true',
                        help='Use retail RebornFencer in the campaign guard lane and verify paired fast attacks')
    parser.add_argument('--strong-control', action='store_true',
                        help='Check directional guards against the master with --guard-lane --compare-demos')
    parser.add_argument('--guest-loss', type=int, choices=(0, 5), default=0, help='Guest net_dropsim percentage')
    parser.add_argument('--nudge', type=int, choices=range(31), default=None,
                        help='Guest cl_timeNudge in lock mode only (default 0)')
    parser.add_argument('--defend-lock', action='store_true',
                        help='Let the NPC initiate the lock and require zero attack samples on both clients')
    parser.add_argument('--require-timeout', action='store_true',
                        help='Require a lock to survive until timeout, excluding early server wins')
    args = parser.parse_args()
    if 'lock' not in args.modes and (args.nudge is not None or args.require_timeout or args.defend_lock):
        parser.error('--nudge, --require-timeout and --defend-lock need lock mode')
    if args.nudge is None:
        args.nudge = 0
    if 'lock' in args.modes and (args.fast_opponent or args.strong_control):
        parser.error('Run the fencer and master controls separately from the lock trial')
    if set(args.modes) == {'lock'} and args.compare_demos:
        parser.error('Lock mode already compares the two lock recordings')
    if args.strong_control and (not args.guard_lane or not args.compare_demos or
                                'campaign' not in args.modes or args.fast_opponent):
        parser.error('--strong-control requires a campaign guard lane with demo comparison and no fast opponent')
    if args.fast_opponent and (not args.guard_lane or 'campaign' not in args.modes):
        parser.error('--fast-opponent requires --guard-lane and a campaign trial')
    if not __debug__:
        raise RuntimeError('Assertions required')
    guard.ensure_test_desktop()
    guard.require_private_desktop()
    assert os.environ.get('JAR_TEST_SILENT') == '1'
    assert os.environ.get('SDL_AUDIODRIVER') == 'dummy' and os.environ.get('ALSOFT_DRIVERS') == 'null'
    os.environ.update(SDL_XINPUT_ENABLED='0', SDL_DIRECTINPUT_ENABLED='0', SDL_JOYSTICK_RAWINPUT='0',
                      SDL_JOYSTICK_HIDAPI='0', SDL_JOYSTICK_WGI='0')
    args.players = 4
    args.results.mkdir(parents=True)
    results = []
    for mode in dict.fromkeys(args.modes):
        for rate in dict.fromkeys(args.rates):
            results.append(run(args, mode, rate))
    # Preserve both sets of evidence even when an NPC failed to engage.
    for result in results:
        verify(result)


if __name__ == '__main__':
    main()
