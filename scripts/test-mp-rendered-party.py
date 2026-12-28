# SPDX-License-Identifier: GPL-2.0-only
"""Optional four-renderer campaign guard test. Run under the shared playtest lock.

Use a fresh results directory. Only setup uses placement and an idle NPC.
All measured motion and attacks come from the four private profiles.
"""
import argparse
from copy import copy
from functools import partial
import json
import math
import os
from pathlib import Path
import re
import runpy
import shutil
import subprocess
import time

import jar_test_desktop as guard
from mp_campaign_arrival import HARD_ERRORS, catalog, frame, picture_stats, same_scene, shot_path, state
from mp_campaign_play import CONTACT, mission
from mp_listen_platforms import place
from mp_player_motion import motion_frames
import mp_local_lab as local


TOOLS = runpy.run_path(str(Path(local.__file__).with_name('test-mp-rendered-sabers.py')))
LEVEL, SEED = 'hoth3', '8822:74:0'
NAMES = ('Control', 'Scout', 'Wing', 'Guest')
# Approach from the sides and the west. The guest crosses the host's
# sightline, then the west rail stops both players 38 units apart.
START = ((590, 51, 32, 315), (965, 280, 32, 270), (965, -280, 32, 90), (695, 13, 32, 0))


def together(players, *commands, host=()):
    marks = [p.queue(*commands, *(host if i == 0 else ())) for i, p in enumerate(players)]
    for p, mark in zip(players, marks):
        p.wait(mark, 12)


def ready(server, players):
    until = time.monotonic() + 15
    while time.monotonic() < until:
        fields, names = local.server_status(server.port)
        views = [state(p.text()) for p in players]
        if (names == sorted(NAMES) and fields.get('mapname') == LEVEL and
                all(same_scene([views[0], v]) for v in views) and views[0]['roles'] == 0x1117 and
                all(not (v['choosing'] or v['locked'] or v['hide_hud']) and v['fade_to'] < .95 for v in views)):
            assert fields['sv_maxclients'] == '4' and fields['g_gametype'] == '0'
            assert fields['jar_campaign'] == '1' and fields.get('jar_sandbox', '0') == '0'
            assert views[0]['mission'] == catalog().index(LEVEL)
            assert [v['controller'] for v in views] == [1, 0, 0, 0]
            assert [v['actions'] & 28 for v in views] == [24, 8, 8, 8]
            return views
        time.sleep(.25)
    raise AssertionError(('Missing playable party', names, views))


def fight(server, players):
    images = {p.name: {} for p in players}

    def capture(label):
        together(players, 'screenshot_png ' + label)
        for p in players:
            images[p.name][label] = picture_stats(frame(shot_path(p, label)))

    original = ready(server, players)
    together(players, 'ui_openmenu jarMPPause', 'ui_openmenu jar_probe_empty', 'togglemenu',
             'weaponclean 3', 'cg_noPredict 0', 'cg_debugEvents 1', 'showdrop 1', 'net_dropsim 0')
    together(players, '+attack', 'wait 22', '-attack')
    for p, start in zip(players, START):
        place(p, *start)
    together(players, 'wait 24')
    assert ready(server, players) == original
    for p in players:
        p.record('duel')
    settings = dict(g_synchronousClients=0, cg_noPredict=0, cg_debugEvents=1, net_dropsim=0)
    offsets = [len(p.text()) for p in players]
    together(players, *settings)
    for p, start in zip(players, offsets):
        block = re.sub(r'\^[0-9]', '', p.text()[start:])
        for key, value in settings.items():
            assert f'Cvar {key} = "{value}"' in block, (p.name, key)
    capture('before')
    together(players, 'echo DUEL_BEGIN', 'cg_showMiss 2')
    server.command('set d_npcfreeze 0')
    try:
        # Facing southeast, the host runs east with forward and left together.
        together(players, '+forward', host=('+moveleft',))
        time.sleep(.55)
        together(players, '+attack')
        # The three nearer players reach their rail about half a second
        # before the host. Plant their feet there instead of running
        # into a wall through the attack and the server's first reply.
        time.sleep(.2)
        together(players[1:], '-forward')
        time.sleep(.32)
        together(players[:1], '-forward', '-moveleft')
        time.sleep(2.83)
    finally:
        together(players, '-forward', '-attack', host=('-moveleft',))
    together(players, 'wait 22', 'cg_showMiss 0', 'echo DUEL_END', 'stoprecord')
    capture('after')
    ready(server, players)
    return images


def compare(tracks, positions, contacts):
    common = sorted(set.intersection(*(set(track) for track in tracks)))
    names = TOOLS['move_names']()
    cuts, timers = [0]*4, [0]*4
    near, simultaneous, screens, responses = 0, 0, [], []
    assert common, 'No simultaneous snapshots'
    enemy, = tracks[0][common[0]][5].keys() - set(range(4))
    for t in common:
        rows = [track[t] for track in tracks]
        actors = rows[0][5]
        assert all(r[5] == actors for r in rows), ('Pose disagreement', t)
        assert actors.keys() == {0, 1, 2, 3, enemy} and enemy >= 32
        npc, *players = [p[t][-2:] for p in positions]
        ranges = [math.dist(p, npc) for p in players]
        swinging = [4 <= actors[i][2] <= 10 for i in range(4)]
        for i in range(4):
            cuts[i] += swinging[i]
        if all(r[1] for r in rows) and max(ranges) <= 160:
            near += 1
            simultaneous += sum(swinging) >= 2
            dx, dy = players[0][0]-npc[0], players[0][1]-npc[1]
            x, y = players[3][0]-npc[0], players[3][1]-npc[1]
            distance = ranges[0]
            assert distance > 0
            along, across = (dx*x+dy*y)/distance, abs(dx*y-dy*x)/distance
            if 20 < along < distance-20 and across < 12 and ranges[3] < 96:
                screens.append(dict(tick=t, across=across, along=along, distance=distance,
                                    moves=[actors[i][2] for i in (0, 1, 2, 3, enemy)]))
    for i, track in enumerate(tracks):
        for a, b in zip(track.values(), list(track.values())[1:]):
            elapsed = b[0] - a[0]
            if (not a[2] and not b[2] and a[5][i] == b[5][i] and b[3] > 0 and
                    0 < elapsed <= 100 and abs(a[3]-b[3]-elapsed) <= 1):
                timers[i] += 1
    # A server contact can be replaced by another move between two
    # snapshots. Count only the reactions actually seen by all four.
    for row in contacts:
        tick = int(row[6])
        if not common[0] <= tick <= common[-1]:
            continue
        assert 0 <= float(row[7]) <= 1
        assert enemy in (int(row[0]), int(row[3])), ('Unexpected party contact', row)
        for actor, before, after, blocked in ((0, 8, 9, 12), (3, 10, 11, 13)):
            who, move = int(row[actor]), int(row[after])
            if row[before] == row[after] or row[blocked] != '1':
                continue
            if names[move].startswith(('LS_PARRY_', 'LS_D1_', 'LS_B1_', 'LS_V1_')):
                seen = next((t for t in common if tick <= t <= tick+250 and tracks[0][t][5][who][2] == move), None)
                if seen:
                    responses.append(dict(time=tick, actor=who, move=names[move], seen=seen))
    return dict(shared=len(common), near=near, simultaneous=simultaneous, cuts=cuts, timers=timers,
                screens=screens, responses=responses)


def compare_motion(views):
    # Each demo has its own player state and three remote entities. Verify
    # that the screen seen by the server is also in the same place on every
    # client. Local movement prediction is checked separately in the logs.
    assert len(views) == 4
    common = set.intersection(*(set(view) for view in views))
    assert common, 'No simultaneous motion snapshots'
    matches = 0
    for tick in sorted(common):
        players = [view[tick][0] for view in views]
        assert all(row.keys() == {0, 1, 2, 3} for row in players), ('Missing player', tick)
        for observer, row in enumerate(players):
            for seat, pose in row.items():
                if seat != observer:
                    # Teleport flag, origin, velocity and view angles.
                    own = players[seat][seat]
                    assert pose == own, ('Motion disagreement', tick, observer, seat, pose, own)
                    matches += 1
    return matches


def review(args, players, images):
    reader = args.build.resolve() / 'jar_mp_snapshot_tests.exe'
    directory = args.results / 'clients'
    tracks, coordinates, opponents, views, clients = [], [], [], [], {}
    log = (args.results / LEVEL / 'qconsole.log').read_text(encoding='utf8', errors='replace')
    assert not HARD_ERRORS.search(log) and 'MOD_TELEFRAG' not in log
    rules = re.findall(r'Campaign randomizer flags (\d+) seed (\d+) mode (\d+) next shot', log)
    assert [':'.join(v) for v in rules] == ([SEED] if args.seeded else [])
    for i, p in enumerate(players):
        assert p.process.poll() == 0, p.name
        assert 'SDL audio device shut down.' in (directory / (p.name+'-stdout.log')).read_text(errors='replace')
        text = (directory / (p.name+'-console.log')).read_text(encoding='utf8', errors='replace')
        demo, = directory.glob(p.name+'-duel.dm_*')
        rows = subprocess.check_output([str(reader), '--alert-demo', str(demo)], text=True, timeout=30)
        track = TOOLS['blade_frames'](reader, demo, i)
        pos = TOOLS['samples'](rows, i)
        view = motion_frames(reader, demo, '--portal-travel-demo')
        npc = {int(r[0]): tuple(map(float, r[-1].split(',')[-2:]))
               for r in map(str.split, rows.splitlines()) if len(r) == 9}
        assert track.keys() == pos.keys() == npc.keys() == view.keys()
        assert not opponents or all(opponents[0][t] == npc[t] for t in opponents[0].keys() & npc.keys())
        tracks.append(track)
        views.append(view)
        coordinates.append(pos)
        opponents.append(npc)
        coords = list(pos.values())
        clients[p.name] = dict(renderer=p.renderer, frames=images[p.name], console=TOOLS['diagnostics'](text),
                               snapshots=len(track), firing=sum(v[0] for v in coords), hp=min(v[1] for v in coords),
                               travel=sum(math.dist(a[2:], b[2:]) for a, b in zip(coords, coords[1:])))
    stats = compare(tracks, [opponents[0], *coordinates], CONTACT.findall(log))
    stats['motionMatches'] = compare_motion(views)
    result = dict(rate=args.rate, rules=rules, clients=clients, demo=stats)
    (args.results / 'result.json').write_text(json.dumps(result, indent=2)+'\n', encoding='utf8')
    print('Four-player guard', stats['shared'], 'common ticks,', len(stats['screens']),
          'screened,', stats['simultaneous'], 'with simultaneous cuts,', len(stats['responses']),
          'shared reactions', flush=True)
    assert stats['shared'] > 40 and stats['near'] and stats['simultaneous']
    assert stats['screens'] and stats['responses'] and min(stats['cuts']) and min(stats['timers'])
    assert any(sum(4 <= move <= 10 for move in row['moves'][:4]) >= 2 for row in stats['screens']), stats['screens']
    for name, seat in clients.items():
        diag = seat['console']
        assert seat['travel'] > 160 and 0 < seat['firing'] < seat['snapshots'], name
        assert diag['predictions'] > 20 and not diag['time_outliers'], name
        for key in ('prediction error', 'exceeded PACKET_BACKUP', 'WARNING: dropped event',
                    'WARNING: double event', 'WARNING: changed predicted event'):
            assert not diag['warnings'][key], (name, diag)
        assert not diag['misses'] and not diag['dropped'] and (diag['blocks'] or diag['flares']), (name, diag)
        assert len({s['fingerprint'] for s in seat['frames'].values() if s['visible']}) >= 2, name


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('game-data', 'build', 'package', 'results'):
        parser.add_argument('--'+name, required=True, type=Path)
    parser.add_argument('--rate', type=int, choices=(20, 40), default=20)
    parser.add_argument('--seeded', action='store_true')
    args = parser.parse_args()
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
    clients = copy(args)
    clients.results = args.results / 'clients'
    prepare = partial(TOOLS['rendered_arena'], level=LEVEL, campaign=True, lane=True)
    match = mission(args, LEVEL, fixture=prepare, d_npcfreeze=1, sv_fps=args.rate,
                    remix=SEED if args.seeded else None)
    with match as server, local.laboratory(clients) as lab:
        server.command('set d_JediAI 1')
        (lab.mod / 'maps').mkdir()
        bsp = server.mod / 'maps' / (LEVEL+'.bsp')
        shutil.copyfile(bsp, lab.mod / 'maps' / bsp.name)
        endpoint = f'connect 127.0.0.1:{server.port}'
        settings = ('set developer 1', 'set con_notifytime 0', 'set cg_thirdPerson 1',
                    'set cl_allowDownload 0', 'set sv_master3 ""', 'set sv_master4 ""',
                    'set sv_master5 ""', f'set snaps {args.rate}')
        players = []
        for name in NAMES:
            if name == 'Guest':
                lab.suite['Player'] = partial(lab.suite['Player'], renderer='rdjar-mp-rend2')
            player = lab.client(name, endpoint, settings=settings)
            players.append(player)
            player.wait('SDL audio driver is "dummy".', 5)
            player.wait(f'CM_LoadMap( maps/{LEVEL}.bsp', 5)
        images = fight(server, players)
    review(args, players, images)


if __name__ == '__main__':
    main()
