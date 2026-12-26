# SPDX-License-Identifier: GPL-2.0-only
"""Exercise both directions of the co-op version boundary on a private desktop.

Run under the playtest lock. Supply a complete previous development build
with an older co-op token, or use --legacy-release for 1.483.1. Include each
build's own native mission save writer. No installed files are replaced.
Each connection uses a new, disposable player profile.
"""
import argparse
from contextlib import ExitStack
from copy import copy
from functools import partial
import json
import os
from pathlib import Path
import re
import runpy
import shutil
import time

import jar_test_desktop as guard
from mp_campaign_arrival import HARD_ERRORS, catalog, frame, picture_stats, playable, shot_path, state
from mp_campaign_play import CAMPAIGN_VERSION, mission
from mp_listen_context_players import ContextWindow
from mp_listen_pause import main_menu_after_disconnect
from mp_local_lab import laboratory, server_status
from mp_scenario_server import scenario


VERSIONS = {'current': CAMPAIGN_VERSION, 'previous': 'JA:R-coop-2'}
EARLY_VERSION = 'JA:R-coop-1.484'
BASE = 'basejka-1'
LEVEL = 'vjun1'
SETTINGS = ('set developer 1', 'set con_notifytime 0', 'set cl_allowDownload 0', 'set cl_motd 0',
            'set sv_master3 ""', 'set sv_master4 ""', 'set sv_master5 ""')
ARENA = runpy.run_path(str(Path(__file__).with_name('test-mp-rendered-sabers.py')))['rendered_arena']


def check_build(label, build, legacy_release=False):
    guard.verify_graphical_target([(build / 'jar_mp.x86_64.exe').resolve()])
    if legacy_release:
        assert label == 'previous'
        # The release number alone also appears in intermediate builds.
        for name in ('jar_mp.x86_64.exe', 'jar_server.x86_64.exe', 'jampgamex86_64.dll', 'cgamex86_64.dll'):
            data = (build / name).read_bytes()
            assert b'JA:R-coop-' not in data, name
            if name != 'cgamex86_64.dll':
                assert b'Remixed Multiplayer 1.483.1:' in data, name
            if name.endswith('.dll'):
                assert BASE.encode() + b'\0' in data, name
        return BASE
    allowed = {VERSIONS[label]}
    if label == 'previous':
        allowed.add(EARLY_VERSION)
    for name in ('jampgamex86_64.dll', 'cgamex86_64.dll'):
        data = (build / name).read_bytes()
        versions = {s.decode() for s in re.findall(rb'JA:R-coop-[0-9.]+(?=\0)', data)}
        assert len(versions) == 1 and versions <= allowed and BASE.encode() + b'\0' in data, (label, name, versions)
        allowed = versions  # Both modules of one build must agree.
    return next(iter(allowed))


def expected_error(server_label, previous):
    host, guest = (CAMPAIGN_VERSION, previous) if server_label == 'current' else (previous, CAMPAIGN_VERSION)
    if guest in (BASE, EARLY_VERSION):
        return f'Client/Server game mismatch: {BASE}/{host}'
    return ('Co-op version mismatch. Host and guests need the same JA:R build. '
            f'Client {guest}, server {host}.')


def check_rejected(text, events, error):
    assert re.search(r'ERROR: ' + re.escape(error) + r'\s*$', text, re.M), 'Unexpected version error'
    assert not HARD_ERRORS.search(text), 'Unexpected client error'
    assert 'LISTEN_TEST_ENTRY' not in text and 'CL_InitCGame:' not in text, 'Guest entered the game'
    assert f'CM_LoadMap( maps/{LEVEL}.bsp' not in text, 'Guest loaded the campaign map'
    connected = re.search(r'ClientConnect: 1 .*"Mixed', events)
    assert connected, 'Missing guest connection'
    primed = events.find('Going from CS_CONNECTED to CS_PRIMED for Mixed')
    assert connected.start() < primed < events.find('ClientDisconnect: 1'), 'Incomplete handshake or disconnect'
    assert 'CS_ACTIVE for Mixed' not in events and 'ClientBegin: 1' not in events
    assert 'ClientDisconnect: 0' not in events


def roster(server, names, campaign):
    deadline = time.monotonic() + 15
    while time.monotonic() < deadline:
        assert server.proc.poll() is None
        info, actual = server_status(server.port)
        if actual == sorted(names) and info.get('mapname') == server.map_name:
            assert info['g_gametype'] == '0' and info.get('jar_campaign', '0') == str(int(campaign))
            assert info.get('jar_sandbox', '0') == '0'
            assert not info.get('jar_remix'), 'Unexpected randomizer in ordinary match'
            return
        time.sleep(.3)
    raise AssertionError(('Unexpected roster', actual, names))


def reject(server, label, lab, endpoint, previous):
    # lab.client() waits for an active snapshot. A rejected connection must
    # never run activeAction, so monitor this player before that wait.
    log = server.mod / 'qconsole.log'
    offset = log.stat().st_size
    entry = '\n'.join((*SETTINGS, 'set test_step "execq step1.cfg"',
                       'set activeAction "echo LISTEN_TEST_ENTRY; execq watch.cfg"', endpoint))
    guest = lab.suite['Player']('Mixed', lab.mod, lab.game / 'Mixed', lab.results,
                                lab.suite['free_port'](), entry, startup=dict(in_nograb=1), poll_commands=False)
    lab.stack.callback(lab.close, guest)
    error = expected_error(label, previous)
    deadline = time.monotonic() + 50
    while time.monotonic() < deadline:
        assert guest.process.poll() is None, 'Mixed client exited'
        text = guest.text()
        assert 'LISTEN_TEST_ENTRY' not in text and 'CL_InitCGame:' not in text, 'Mixed campaign accepted'
        if f'ERROR: {error}' in text:
            break
        time.sleep(.15)
    else:
        raise AssertionError(('Missing campaign rejection', error))
    roster(server, ['Control'], True)
    # The engine must actually return to a responsive menu. Preserve its
    # error screen before the ordinary private-window shutdown callback.
    main_menu_after_disconnect(guest, ContextWindow(guest), lab.results)
    check_rejected(guest.text(), log.read_bytes()[offset:].decode(errors='replace'), error)
    return guest


def active(player, level, version):
    # Read CS_GAME_VERSION (20) from the live gamestate. Confirm the client
    # can still turn and render after the other build's connection attempt.
    offset = len(player.text())
    player.do('clientinfo', 'configstrings', 'ui_openmenu jarMPPause', 'ui_openmenu jar_probe_empty',
              'togglemenu', 'wait 6', 'viewpos', '+right', 'wait 15', '-right', 'wait 5', 'viewpos')
    text = re.sub(r'\^[0-9]', '', player.text()[offset:])
    assert re.search(r'\bstate: 8\s*$', text, re.M), player.name
    assert re.search(r'\b20: ' + re.escape(version) + r'\s*$', text, re.M), (player.name, version)
    yaw = re.findall(r'maps/' + re.escape(level) + r'\.bsp \(-?\d+ -?\d+ -?\d+\) : (-?\d+)', text)
    assert len(yaw) == 2 and (int(yaw[0])-int(yaw[1])) % 360, (player.name, yaw)
    player.screenshot('active')
    image = picture_stats(frame(shot_path(player, 'active')))
    assert image['visible'], (player.name, image)
    return dict(yaw=list(map(int, yaw)), frame=image)


def trial(args, label, campaign):
    case = copy(args)
    other = 'previous' if label == 'current' else 'current'
    builds = {'previous': args.previous_build, 'current': args.build}
    case.build = builds[label]
    case.results = args.results / (label + ('-campaign' if campaign else '-ffa'))
    case.players = 2
    if campaign:
        # Use the same lit arena for both builds, with no AI or cutscenes.
        match = mission(case, LEVEL, fixture=partial(ARENA, level=LEVEL, campaign=False))
    else:
        match = scenario(args.game_data, case.build, case.results / 'server', 'mp/ffa3',
                         cheats=False, jar_campaign=0, jar_sandbox=0, sv_maxclients=2, developer=1)

    def clients(build_label):
        settings = copy(case)
        settings.build = builds[build_label]
        settings.results = case.results / build_label
        return laboratory(settings)

    def prepare(lab):
        if campaign:
            (lab.mod / 'maps').mkdir()
            source = server.mod / 'maps' / (LEVEL + '.bsp')
            shutil.copyfile(source, lab.mod / 'maps' / source.name)

    # A current client uses the original animation clock on a basejka-1
    # campaign. Only the older guest on a new host must drop in this pair.
    legacy_host = args.legacy_release and label == 'previous'
    version = CAMPAIGN_VERSION if label == 'current' else args.previous_version
    if not campaign:
        version = BASE
    result = dict(server=label, mixed_client=other, version=version, campaign=campaign)
    if args.legacy_release:
        result['previous_release'] = '1.483.1'
    with match as server, clients(label) as local, ExitStack() as guests:
        endpoint = f'connect 127.0.0.1:{server.port}'
        prepare(local)
        owner = local.client('Control', endpoint, settings=SETTINGS)
        roster(server, ['Control'], campaign)
        if campaign and not legacy_host:
            with clients(other) as remote:
                prepare(remote)
                mixed = reject(server, label, remote, endpoint, args.previous_version)
            check_exit(mixed)
            result['rejected'] = expected_error(label, args.previous_version)
            # Reuse the same server and the only available guest seat.
            guest = local.client('Guest', endpoint, settings=SETTINGS)
        else:
            remote = guests.enter_context(clients(other))
            prepare(remote)
            guest = remote.client('Guest', endpoint, settings=SETTINGS)
        roster(server, ['Control', 'Guest'], campaign)
        pair = owner, guest
        if campaign:
            map_id = catalog().index(LEVEL)
            deadline = time.monotonic() + 15
            while not playable([state(p.text()) for p in pair], map_id):
                assert time.monotonic() < deadline, 'Guest could not resume the campaign'
                time.sleep(.2)
        result['active'] = {p.name: active(p, server.map_name, version) for p in pair}
        roster(server, ['Control', 'Guest'], campaign)
        events = (server.mod / 'qconsole.log').read_text(encoding='utf8', errors='replace')
        assert not HARD_ERRORS.search(events)
        assert 'ClientDisconnect: 0' not in events and 'ClientBegin: 1' in events
        assert 'CS_ACTIVE for Mixed' not in events
        assert 'Going from CS_PRIMED to CS_ACTIVE for Guest' in events
    for p in pair:
        check_exit(p)
    return result


def check_exit(player):
    assert player.process.poll() == 0, player.name
    text = (player.evidence / (player.name + '-console.log')).read_text(encoding='utf8', errors='replace')
    assert set(re.findall(r'SDL audio driver is "([^"]+)"', text)) == {'dummy'}
    assert 'SDL audio device shut down.' in text and not HARD_ERRORS.search(text), player.name


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ('game-data', 'package', 'build', 'previous-build', 'results'):
        parser.add_argument('--' + key, type=Path, required=True)
    parser.add_argument('--legacy-release', action='store_true',
                        help='Use a 1.483.1 previous build and accept a current guest on its campaign')
    parser.add_argument('--servers', nargs='+', choices=VERSIONS, default=list(VERSIONS))
    parser.add_argument('--modes', nargs='+', choices=('campaign', 'ffa'), default=['campaign', 'ffa'])
    args = parser.parse_args()
    if not __debug__:
        raise RuntimeError('Assertions required')
    check_build('current', args.build)
    args.previous_version = check_build('previous', args.previous_build, args.legacy_release)
    guard.ensure_test_desktop()
    guard.require_private_desktop()
    assert os.environ.get('JAR_TEST_SILENT') == '1'
    assert os.environ.get('SDL_AUDIODRIVER') == 'dummy' and os.environ.get('ALSOFT_DRIVERS') == 'null'
    os.environ.update(SDL_XINPUT_ENABLED='0', SDL_DIRECTINPUT_ENABLED='0', SDL_JOYSTICK_RAWINPUT='0',
                      SDL_JOYSTICK_HIDAPI='0', SDL_JOYSTICK_WGI='0')
    args.results.mkdir(parents=True)
    results = []
    for label in dict.fromkeys(args.servers):
        for mode in dict.fromkeys(args.modes):
            results.append(trial(args, label, mode == 'campaign'))
            (args.results / 'result.json').write_text(json.dumps(results, indent=2) + '\n', encoding='utf8')
            accepted = 'Accepted mixed legacy campaign' if mode == 'campaign' else 'Accepted mixed FFA'
            print(label, mode, results[-1].get('rejected', accepted), flush=True)


if __name__ == '__main__':
    main()
