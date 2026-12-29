"""Load synthetic co-op arrivals on Classic and Rend2 in a silent, isolated desktop."""
import argparse
from datetime import datetime, timezone
from hashlib import sha256
import json
import os
from pathlib import Path
import re
import runpy
import secrets
import subprocess
import sys
import tempfile
import threading
import time
from zipfile import ZipFile

import jar_test_desktop as guard
from mp_campaign_arrival import (BRIEFINGS, catalog, diagnostics, frame, hud_pixels, party_ready,
                                 picture_stats, playable, shot_path, state, turn)
from mp_local_lab import laboratory, server_status


MONITOR = runpy.run_path(str(Path(__file__).with_name('test-mp-desktop-lifecycle.py')))
ENGINES = ('rdjar-mp-vanilla', 'rdjar-mp-rend2')
ROLE = ('Control', 'Guest')


def now():
    return datetime.now(timezone.utc).isoformat(timespec='milliseconds')


def write(path, value):
    path.write_text(json.dumps(value, indent=2) + '\n', encoding='utf8')


def until(query, message, seconds=15):
    deadline = time.monotonic() + seconds
    while time.monotonic() < deadline:
        value = query()
        if value:
            return value
        time.sleep(.15)
    raise AssertionError(message)


def fixture(lab, generator, level, party):
    # Use only the native test writer. Its records are restricted to a fresh
    # synthetic slot zero in this disposable controller's home directory.
    guard.require_private_desktop()
    profile = lab.host / f'campaign/party-{party}' / lab.mod.name
    (profile/'campaign').mkdir(parents=True)
    with tempfile.TemporaryFile(dir=lab.game) as output:
        proc = guard.game_popen([generator, '--mission', level, party], stdin=subprocess.DEVNULL,
                                stdout=output, cwd=generator.parent)
        try:
            assert proc.wait(15) == 0, 'Native checkpoint writer failed'
        finally:
            if proc.poll() is None:
                proc.terminate()
                proc.wait(10)
        output.seek(0)
        records = output.read().decode('ascii').splitlines()
    expected = {'campaign/slot-0-a-commit.dat', 'campaign/slot-0-a.dat', 'campaign/slot-0.txt'}
    for line in records:
        name, value = line.split()
        expected.remove(name)
        (profile/name).write_bytes(bytes.fromhex(value))
    assert not expected
    name, complete, size = (profile/'campaign/slot-0.txt').read_text().split()
    assert name == level and size == '1'
    return profile, int(complete)


def start(lab, level, role, renderer, audit, party):
    guard.require_private_desktop()
    owner = role == ROLE[0]
    port = lab.port if owner else lab.suite['free_port']()
    while not owner and lab.port <= port < lab.port + 8:
        port = lab.suite['free_port']()
    command = (f'jar_manager_campaign {level} {lab.port} 2 {party} 1' if owner
               else f'connect 127.0.0.1:{lab.port}')
    # Player.ready() intentionally hides the HUD for prop tests. Keep the
    # actual campaign UI here and check active snapshots and HUD ourselves.
    entry = '\n'.join(('set developer 1', 'set con_notifytime 0', 'set cl_enableGuid 1',
                       'set cg_draw2D 1', 'set cg_drawGun 1', 'set cg_drawStatus 1',
                       'set cg_jarSubtitles 1', 'set com_maxfps 45', 'set com_maxfpsUnfocused 45',
                       'set com_maxfpsMinimized 45', 'set sv_master3 ""', 'set sv_master4 ""',
                       'set sv_master5 ""', 'set test_step "execq step1.cfg"',
                       'set activeAction "echo LISTEN_TEST_ENTRY; execq watch.cfg"', command))
    launch = now()
    client = lab.suite['Player'](
        role, lab.mod, lab.host if owner else lab.game/role, lab.results, port, entry, renderer,
        startup=dict(in_joystick=0, in_nograb=1, r_ignorehwgamma=1,
                     cl_motd=0, cl_allowDownload=0, sv_maxclients=4),
        poll_commands=False)
    info = audit[role] = dict(pid=client.process.pid, launch=launch, expected_renderer=renderer)

    def finish():
        try:
            lab.close(client)
        finally:
            info.update(finished=now(), code=client.process.poll())

    lab.stack.callback(finish)
    if owner:
        client.wait('JA:R host: Server ready.', 65)
    client.wait('LISTEN_TEST_ENTRY', 65)
    client.wait('CL_InitCGame', 35)
    client.wait(f'CM_LoadMap( maps/{level}.bsp', 12)
    client.do('clientinfo', 'cl_renderer', 'in_joystick', 'r_ignorehwgamma', 'cg_draw2D', 'cg_drawStatus')
    text = re.sub(r'\^[0-9]', '', client.text())
    assert re.search(r'\bstate: 8\s*$', text, re.M), role
    for key, value in (('in_joystick', 0), ('r_ignorehwgamma', 1), ('cg_draw2D', 1), ('cg_drawStatus', 1)):
        assert f'Cvar {key} = "{value}"' in text, (role, key)
    assert set(re.findall(r'SDL audio driver is "([^"]+)"', text)) == {'dummy'}
    info['active'] = now()
    return client


def positions(players, level):
    commands = ('viewpos', '+right', 'wait 10', '-right', 'wait 3', 'viewpos',
                '+left', 'wait 10', '-left', 'wait 3', 'viewpos')
    offsets = [len(p.text()) for p in players]
    pending = [p.queue(*commands) for p in players]
    result = {}
    for p, marker, offset in zip(players, pending, offsets):
        p.wait(marker, 15)
        result[p.name] = turn(p.text()[offset:], level)
    return result


def states(players):
    for player in players:
        assert player.process.poll() is None, player.name + ' exited'
    return [state(p.text()) for p in players]


def capture(players, history, label, show=True):
    # Queue on both clients before waiting on either one. Use separate
    # frames for cvar changes and captures to include the renderer update.
    queued = [p.queue(f'cg_drawStatus {int(show)}', 'wait 4', 'clientinfo',
                      'viewpos', 'screenshot_png ' + label) for p in players]
    pair = {}
    for p, marker in zip(players, queued):
        p.wait(marker, 15)
        pair[p.name] = frame(shot_path(p, label))
    history[label] = {name: picture_stats(pic) for name, pic in pair.items()}
    return pair


def arrival(players, map_id, report):
    frames = report['frames'] = {}
    for n in range(8):
        if n:
            time.sleep(1.05)
        pair = states(players)
        if not party_ready(pair, map_id):
            continue
        label = 'arrival' if not n else f'arrival{n}'
        capture(players, frames, label)
        ready = not report['briefing'] or pair[0]['locked'] or pair[0]['choosing']
        if ready and all(data['visible'] for data in frames[label].values()):
            report.update(first_visible=label, arrival=pair)
            return
    raise AssertionError('Both renderers need a visible arrival after the initial fade')


def slots(control, offset):
    def latest():
        rows = re.findall(r' : jar_campaign_slots ([0-9 ]+)', control.text()[offset:])
        return list(map(int, rows[-1].split())) if rows else []

    return until(latest, 'No campaign slot response', 12)


def check_slots(control, map_id, report):
    offset = len(control.text())
    control.do('cmd jar_campaign_slots')
    values = slots(control, offset)
    report['initial_slots'] = values
    assert values[:2] == [map_id+1, report['completed']] and values[2] in (1, 2)
    assert values[3:] == [0]*27, 'Unexpected data in a fresh manual slot'
    offset = len(control.text())
    control.do('ui_jarCampaignSlotsReady', *(f'ui_jarCampaignSlot{i}' for i in range(10)))
    text = re.sub(r'\^[0-9]', '', control.text()[offset:])
    fields = dict(re.findall(r'Cvar (\w+) = "([^"]*)"', text))
    assert fields.get('ui_jarCampaignSlotsReady') == '1'
    assert fields.get('ui_jarCampaignSlot0') == f"{report['map']} {report['completed']} {values[2]}"
    assert all(fields.get(f'ui_jarCampaignSlot{n}') == '' for n in range(1, 10))


def verify_generation(folder, bank, generation):
    seal = (folder/f'slot-3-{bank}-commit.dat').read_bytes()
    assert len(seal) == 64 and seal[:4] == b'JACS'
    assert seal[8:10] == bytes((3, 'ab'.index(bank)))
    assert int.from_bytes(seal[12:20], 'little') == generation
    assert (folder/f'slot-3-{bank}.dat').stat().st_size > 0
    return seal


def manual_save(control, guest, profile, report, args):
    # Deliberately choose a nondefault slot on the actual Save page.
    from PIL import ImageChops
    from mp_listen_context_players import ContextWindow, VK_ESCAPE
    from mp_listen_pause import tap
    guard.require_private_desktop()
    window = ContextWindow(control, sync_mouse=True)
    tap(window, VK_ESCAPE)
    control.screenshot('pause')
    window.click(504, 351)
    control.screenshot('campaign-panel')
    offset = len(control.text())
    window.click(149, 177)
    assert slots(control, offset)[3:] == [0]*27
    control.screenshot('empty-slots')
    window.click(166, 211)  # Manual slot 3
    control.screenshot('selected-slot')
    offset = len(control.text())
    window.click(485, 455)
    folder = profile/'campaign'
    summary = folder/'slot-3.txt'
    until(lambda: summary.exists() or 'Could not save this scene.' in control.text()[offset:],
          'Waiting for the selected slot to commit', 12)
    control.do('wait 16')
    control.screenshot('saved-slot')
    readings = [list(map(int, row.split())) for row in
                re.findall(r' : jar_campaign_slots ([0-9 ]+)', control.text()[offset:])]
    report['save_responses'] = readings
    assert summary.is_file(), 'Slot 3 did not commit'
    assert summary.read_text().split() == [report['map'], str(report['completed']), '2']
    assert all(not (folder/f'slot-{i}.txt').exists() for i in range(1, 10) if i != 3)
    expected = [report['map_id']+1, report['completed'], 2]
    assert readings and all(row[9:12] == expected for row in readings), ('Stale slot list', readings)
    first = verify_generation(folder, 'a', 1)
    # A committed record must also replace the empty panel with its preview.
    box = (501, 152, 714, 364)
    blank = frame(shot_path(control, 'selected-slot')).crop(box)
    filled = frame(shot_path(control, 'saved-slot')).crop(box)
    diff = ImageChops.difference(blank, filled).convert('L')
    report['preview_pixels'] = sum(diff.histogram()[24:])
    assert report['preview_pixels'] > 1500, 'The Save page still shows an empty slot after the commit'
    report['save_slot'] = 3
    if not args.overwrite:
        return

    # Confirming an occupied slot takes two clicks. The first click must
    # leave the previous generation intact without sending a save request.
    second = folder/'slot-3-b-commit.dat'
    time.sleep(1.1)
    offset = len(control.text())
    window.click(485, 455)
    control.screenshot('overwrite-confirmation')
    assert not second.exists() and first == verify_generation(folder, 'a', 1)
    assert ' : jar_campaign_slots ' not in control.text()[offset:]
    if args.regroup:
        def both_see(roles):
            return all((state(p.text()) or {}).get('roles') == roles for p in (control, guest))

        # The low nibble is the standing host and leader. The guest goes
        # from present to down and back while the host keeps this page open.
        assert both_see(0x17)
        guest.do('kill')
        until(lambda: both_see(0x97), 'Guest did not fall', 7)
        control.do('wait 10')
        control.screenshot('blocked-save')
        window.click(485, 455)
        control.do('wait 8')
        assert not second.exists() and first == verify_generation(folder, 'a', 1)
        assert ' : jar_campaign_slots ' not in control.text()[offset:]

        # Model a request already on the wire when someone fell. The server
        # must decline it and send the unchanged slot list back to the menu.
        offset = len(control.text())
        control.do('cmd jar_campaign_save 3')
        assert slots(control, offset)[9:12] == expected
        assert 'Revive downed players or wait for them to regroup before saving.' in control.text()[offset:]
        assert not second.exists() and first == verify_generation(folder, 'a', 1)
        until(lambda: both_see(0x17), 'Guest did not regroup', 26)
        control.do('wait 10')
        control.screenshot('after-regroup')
        assert not second.exists() and first == verify_generation(folder, 'a', 1)
        offset = len(control.text())
        window.click(485, 455)
        control.screenshot('confirm-again')
        assert not second.exists() and first == verify_generation(folder, 'a', 1)
        assert ' : jar_campaign_slots ' not in control.text()[offset:]
        report['regroup_before_overwrite'] = True
    window.click(485, 455)
    assert slots(control, offset)[9:12] == expected
    assert first == verify_generation(folder, 'a', 1)
    verify_generation(folder, 'b', 2)
    control.screenshot('overwritten-slot')
    report['overwrite_generation'] = 2


def restart_rules(lab, players, profile, report, args):
    """Exercise both directions through the actual co-op pause menu."""
    from mp_listen_context_players import ContextWindow, VK_ESCAPE, WM_CHAR
    from mp_listen_pause import tap
    guard.require_private_desktop()
    host, guest = players
    level, map_id = report['map'], report['map_id']
    trials = report['restart_rules'] = []
    server_log = profile/'qconsole.log'

    def restarts():
        return server_log.read_text(encoding='utf8', errors='replace').count(
            f'Campaign restarting {level} from mission entry.')

    def generations():
        return {p.name: sha256(p.read_bytes()).hexdigest()
                for p in (profile/'campaign').glob('slot-0-*-commit.dat')}

    def active_rules():
        info, names = server_status(lab.port)
        assert info.get('mapname') == level and names == list(ROLE)
        return info.get('jar_remix', '')

    def updated(previous_serial):
        pair = states(players)
        return party_ready(pair, map_id, restarted=True) and pair[0]['serial'] != previous_serial

    for action, old, new in [('enable', '', '255:73:1'), ('disable', '255:73:1', '')]:
        before = states(players)
        assert playable(before, map_id, restarted=bool(trials))
        assert before[0]['actions'] & 16 and not before[1]['actions'] & 16
        serial = before[0]['serial']
        count, seals = restarts(), generations()
        assert seals and active_rules() == old
        # Try the same command from the guest before the host opens any menu.
        offset = len(guest.text())
        guest.do(f'cmd jar_campaign_restart {serial} 31:123:0')
        until(lambda: 'Only the campaign host can do that.' in guest.text()[offset:],
              'The guest was not denied a rules change')
        window = ContextWindow(host, sync_mouse=True)
        tap(window, VK_ESCAPE)
        window.click(504, 351)
        host.screenshot(action+'-control')
        window.click(472, 456)
        host.screenshot(action+'-draft')
        if new:
            window.click(516, 378)
            window.click(472, 143)
            window.click(168, 143)
            for ch in '73':
                window.post(WM_CHAR, ord(ch), 1)
            window.cvar('ui_jarRemixSeed', '73')
            tap(window, 0x0d)
        else:
            window.cvar('ui_jarRemixSeed', '73')
            window.click(273, 456)
        window.click(366, 456)  # Review restart, separate from non-disruptive Apply.
        host.screenshot(action+'-review')
        assert generations() == seals and restarts() == count and active_rules() == old
        offsets = [len(p.text()) for p in players]
        window.click(273, 456)
        until(lambda: restarts() == count+1, 'Host confirmation did not restart exactly once')
        for p, offset in zip(players, offsets):
            until(lambda: f'CM_LoadMap( maps/{level}.bsp' in p.text()[offset:], p.name+' did not reload', 45)
        until(lambda: updated(serial), 'The new mission did not reach both clients', 30)
        for p in players:
            ContextWindow(p, sync_mouse=True).cvar('ui_jarRemixActive', new)
        assert active_rules() == new and generations() != seals and restarts() == count+1
        trial = dict(previous=old, current=new, previous_serial=serial, frames={})
        trials.append(trial)
        gameplay(players, level, map_id, trial, args, restart=action)
        assert trial['after'][0]['actions'] & 16 and not trial['after'][1]['actions'] & 16


def apply_rules(lab, players, profile, report, args):
    """Leave the map intact on Apply, then reload a manual checkpoint and restart."""
    from mp_listen_context_players import ContextWindow, VK_ESCAPE, WM_CHAR
    from mp_listen_pause import tap
    guard.require_private_desktop()
    host, guest = players
    hw, gw = [ContextWindow(p, sync_mouse=True) for p in players]
    level, map_id = report['map'], report['map_id']
    results = report['apply_rules'] = {}
    folder = profile/'campaign'
    log = profile/'qconsole.log'
    target = f'{1|256|8192|16384|131072|262144}:73:0'

    def seals(slot):
        return {p.name: sha256(p.read_bytes()).hexdigest() for p in folder.glob(f'slot-{slot}*')}

    def server(cue):
        return cue in log.read_text(encoding='utf8', errors='replace')

    def check_rules(generated, accepted):
        info, names = server_status(lab.port)
        assert info.get('mapname') == level and names == list(ROLE)
        assert info.get('jar_remix', '') == generated, info.get('jar_remix')
        for w in (hw, gw):
            w.cvar('ui_jarRemixActive', generated)
            w.cvar('ui_jarRemixTarget', accepted)
            w.cvar('ui_jarRemixEdit', str(int(w is hw)))
            w.cvar('ui_jarRemixMovementMap', '1')

    def views(stage, offsets):
        values = []
        for p, offset in zip(players, offsets):
            m = until(lambda: re.search(r'Campaign view t1_fatal flags=24576 fov=(\d+) brightness=([\d.]+)',
                                       p.text()[offset:]), 'Missing live view on '+p.name, 25)
            values.append(m.groups())
            p.screenshot(stage+'-play')
        assert values[0] == values[1] and values[0] != ('80','1.000'), values
        results[stage] = values

    check_rules('', '0:0:0')
    initial = seals(0)
    assert initial and not seals(3)
    serial = states(players)[0]['serial']
    offsets = [len(p.text()) for p in players]
    for w in (hw,gw):
        tap(w,VK_ESCAPE)
    gw.click(90,129)
    hw.click(295,129)
    hw.click(143,208)  # One pickup class
    hw.click(250,88)
    hw.click(143,208)  # Effects
    hw.click(395,88)
    hw.click(143,208)
    hw.click(475,208)  # Brightness and FOV
    hw.click(542,88)
    hw.click(515,378)  # Both movement options
    hw.click(168,143)
    for ch in '73':
        hw.post(WM_CHAR, ord(ch), 1)
    hw.cvar('ui_jarRemixSeed','73')
    tap(hw,0x0d)
    host.screenshot('live-draft')
    # Exercise the actual server busy/ready pair while the editor stays
    # open. A save records the accepted rules, never an unsent draft.
    start = len(host.text())
    assert not seals(4)
    host.do('cmd jar_campaign_save 4')
    until(lambda: server('Campaign checkpoint saved 4,'), 'Draft-time checkpoint did not commit')
    until(lambda: re.search(fr'jar_rules {serial} 0 0:0:0 0:0:0 .*?jar_rules {serial} 1 0:0:0 0:0:0 ',
                            host.text()[start:], re.S), 'Host did not receive the checkpoint edit transition')
    check_rules('', '0:0:0')
    hw.cvar('ui_jarRemixSeed','73')
    hw.cvar('ui_jarCampaignSlot4', f"{level} {report['completed']} 2")
    before_apply = seals(4)
    assert before_apply
    host.screenshot('live-draft-after-save')
    hw.click(520,455)
    hw.cvar('ui_jarRemixResult', f'{serial} 1')
    check_rules('',target)
    host.screenshot('live-applied')
    guest.screenshot('live-this-map')
    gw.click(510,455)
    guest.screenshot('live-next-map')
    for w in (hw,gw):
        tap(w,VK_ESCAPE)
        tap(w,VK_ESCAPE)
    views('applied', offsets)
    assert all('CM_LoadMap(' not in p.text()[i:] for p,i in zip(players,offsets))
    assert not server('Campaign restarting') and initial == seals(0) and not seals(3)
    results.update(target=target, same_map=True, initial_unchanged=True)

    host.do('cmd jar_campaign_save 3')
    until(lambda: server('Campaign checkpoint saved 3,'), 'Manual save did not commit')
    manual = seals(3)
    assert manual and (folder/'slot-3.txt').read_text().split() == [level,str(report['completed']),'2']
    until(lambda: playable(states(players),map_id), 'Menu not ready after save')
    hw.cvar('ui_jarRemixEdit','1')
    # The server and the local party index must describe the same manual
    # save, including a selection made after the map was generated.
    preview = f"{level} {report['completed']} 2 0:0:0/{target}"
    hw.cvar('ui_jarCampaignSlot3', preview)
    host.do('set ui_jarCampaignSlot3 ""', 'jar_campaign_index ' + report['party'])
    hw.cvar('ui_jarCampaignSlot3', preview)
    results['saved_preview'] = preview
    host.do(f"cmd jar_campaign_apply {states(players)[0]['serial']} 0:0:0")
    check_rules('', '0:0:0')
    offsets = [len(p.text()) for p in players]
    host.do('cmd jar_campaign_load 3')
    # A slower renderer can join after the checkpoint's peer grace period.
    # Require a new load and matching rule snapshot on BOTH clients.
    restore = until(lambda: re.search(r'Campaign checkpoint restored 3, ([12]) returning, \1 players',
                                      log.read_text(encoding='utf8', errors='replace')),
                    'Manual checkpoint did not restore', 45)
    results['at_restore'] = int(restore[1])
    until(lambda: all(f'CM_LoadMap( maps/{level}.bsp' in p.text()[i:] and
                      '0:0:0 '+target in p.text()[i:] for p,i in zip(players,offsets)),
          'A player did not receive the checkpoint rules on re-entry', 40)
    until(lambda: playable(states(players),map_id,restarted=True), 'Players did not resume after load', 25)
    check_rules('',target)
    views('reloaded',offsets)
    assert results['applied'] == results['reloaded'] and seals(3) == manual
    guest.screenshot('restored-guest')
    hw.cvar('ui_jarRemixEdit','1')
    offsets = [len(p.text()) for p in players]
    host.do('cmd jar_campaign_restart')
    until(lambda: server(f'Campaign restarting {level} from mission entry.'), 'Missing explicit restart')
    until(lambda: server_status(lab.port)[0].get('jar_remix') == target,
          'Queued world and sound rules were not promoted on restart', 45)
    until(lambda: all(target+' '+target in p.text()[i:] for p,i in zip(players,offsets)),
          'Players did not receive the promoted settings', 40)
    until(lambda: party_ready(states(players),map_id,restarted=True), 'Party did not return', 35)
    trial = results['restart'] = dict(frames={})
    gameplay(players, level, map_id, trial, args, restart='promoted')
    check_rules(target,target)
    assert seals(3) == manual
    assert seals(4) == before_apply
    results.update(promoted=True, manual_unchanged=True, draft_preserved=True)


def gameplay(players, level, map_id, report, args, restart=None):
    prefix = restart + '-' if restart else ''
    restarted = restart is not None
    deadline = time.monotonic() + args.timeout
    last_skip = 0
    skips = report['skips'] = []
    stable = None
    while time.monotonic() < deadline:
        pair = states(players)
        stamp = time.monotonic()
        if playable(pair, map_id, restarted=restarted):
            if stable is None:
                stable = stamp
            elif stamp - stable >= 1.1:
                break
        else:
            stable = None
            if (not args.no_skip and party_ready(pair, map_id, restarted=restarted)
                    and pair[0]['actions'] & 1 and pair[0]['locked']
                    and stamp - last_skip > 1.8 and len(skips) < 8):
                skips.append(dict(movie=pair[0]['movie'], camera=pair[0]['camera'], time=now()))
                players[0].do('cmd jar_campaign_skip')
                last_skip = stamp
        time.sleep(.2)
    else:
        report['blocked'] = states(players)
        capture(players, report['frames'], prefix+'blocked')
        raise AssertionError('Did not reach unlocked gameplay with the HUD enabled')

    report['play'] = pair
    shots = report['frames']
    before = capture(players, shots, prefix+'play')
    hidden = capture(players, shots, prefix+'hidden', False)
    restored = capture(players, shots, prefix+'restored')
    report['hud'] = {p.name: hud_pixels(before[p.name], hidden[p.name], restored[p.name]) for p in players}
    report['turns'] = positions(players, level)
    report['after'] = states(players)
    assert playable(report['after'], map_id, restarted=restarted), 'Scene changed during the HUD check'
    assert all(item['visible'] for item in shots[prefix+'play'].values()), 'Blank gameplay frame'
    for name, hud in report['hud'].items():
        assert min(hud.values()) >= 120, ('HUD region did not respond', name, hud)
        angles = report['turns'][name]
        assert angles['right'] <= -4 and angles['left'] >= 4, ('Turn blocked', name, angles)


def inspect_logs(folder, report):
    for name, info in report['clients'].items():
        log = folder / f'{name}-stdout.log'
        text = re.sub(r'\^[0-9]', '', log.read_text(encoding='utf8', errors='replace'))
        info['audio'] = re.findall(r'SDL audio driver is "([^"]+)"', text)
        info['audio_closed'] = text.count('SDL audio device shut down.')
        info['renderers'] = sorted(set(re.findall(r'Trying to load "(rd[^"]+\.dll)"', text)))
    report['logs'] = diagnostics(sorted(folder.glob('*-engine.log')))


def worker(args):
    guard.ensure_test_desktop()
    guard.require_private_desktop()
    assert len(args.maps) == 1
    assert os.environ.get('JAR_TEST_SILENT') == '1'
    assert os.environ.get('SDL_AUDIODRIVER') == 'dummy' and os.environ.get('ALSOFT_DRIVERS') == 'null'
    os.environ.update(SDL_XINPUT_ENABLED='0', SDL_DIRECTINPUT_ENABLED='0', SDL_JOYSTICK_RAWINPUT='0',
                      SDL_JOYSTICK_HIDAPI='0', SDL_JOYSTICK_WGI='0')
    level = args.maps[0]
    map_id = catalog().index(level)
    engines = ENGINES[::-1] if args.swap else ENGINES
    # Hosts reserve names across private desktops. The save header,
    # profile directory and manager must agree on the same party.
    party = 'qa' + secrets.token_hex(6)
    audit = {}
    report = dict(map=level, map_id=map_id, party=party, briefing=level in BRIEFINGS, private=True,
                  clients=audit, passed=False)
    try:
        with laboratory(args) as lab:
            profile, completed = fixture(lab, args.fixture, level, party)
            report['completed'] = completed
            control = start(lab, level, ROLE[0], engines[0], audit, party)
            try:
                guest = start(lab, level, ROLE[1], engines[1], audit, party)
                players = control, guest
                windows = MONITOR['window_pids']()
                assert windows == {p.process.pid for p in players}, 'Unexpected private SDL window ownership'
                report['windows'] = len(windows)
                until(lambda: party_ready(states(players), map_id), 'Mission, roles and scene mismatch')
                fields, names = server_status(lab.port)
                assert fields.get('mapname') == level and names == list(ROLE), (level, names)
                expected = f'Campaign ready {level}, 4 places, {completed} complete'
                assert expected in (profile/'qconsole.log').read_text(encoding='utf8', errors='replace')
                arrival(players, map_id, report)
                check_slots(control, map_id, report)
                if level not in BRIEFINGS:
                    gameplay(players, level, map_id, report, args)
                    if args.save:
                        manual_save(control, guest, profile, report, args)
                    if args.restart_rules:
                        restart_rules(lab, players, profile, report, args)
                    if args.apply_rules:
                        apply_rules(lab, players, profile, report, args)
                else:
                    first = report['arrival'][0]
                    assert first['locked'] or first['choosing'], 'Briefing has no scene or decision'
                for p in players:
                    start_at = len(p.text())
                    p.do('clientinfo')
                    assert re.search(r'\bstate: 8\s*$', p.text()[start_at:], re.M), p.name
                fields, names = server_status(lab.port)
                assert fields.get('mapname') == level and names == list(ROLE)
            finally:
                if control.process.poll() is None:
                    lab.stop(control)
                    report['server_stopped'] = True
        assert not MONITOR['window_pids'](), 'Private client survived shutdown'
        inspect_logs(args.results, report)
        assert not any(log['errors'] for log in report['logs'].values()), 'Engine diagnostics require review'
        for name, info in audit.items():
            assert info['renderers'] == [info['expected_renderer']+'_x86_64.dll'], name
            assert info['code'] == 0 and set(info['audio']) == {'dummy'} and info['audio_closed'], name
        report['passed'] = True
    finally:
        if args.results.is_dir():
            try:
                if 'logs' not in report:
                    inspect_logs(args.results, report)
            finally:
                write(args.results/'private.json', report)


def supervise(args, level):
    folder = args.results / level
    changes = dict(samples=0, clip_changes=0, pointer_position_changes=0)
    ready, stop = threading.Event(), threading.Event()
    errors, seen = [], set()

    def observe():
        try:
            MONITOR['observe'](ready, stop, changes, seen)
        except Exception as exc:
            errors.append(exc)
            ready.set()

    watcher = threading.Thread(target=observe, daemon=True)
    watcher.start()
    try:
        if not ready.wait(5) or errors or not watcher.is_alive():
            raise RuntimeError('The input desktop observer could not start') from next(iter(errors), None)
        command = [sys.executable, '-B', str(Path(__file__).resolve()), '--worker',
                   '--game-data', args.game_data, '--package', args.package, '--results', folder,
                   '--fixture', args.fixture, '--maps', level, '--timeout', str(args.timeout)]
        if args.build:
            command += ['--build', args.build]
        if args.swap:
            command.append('--swap')
        if args.no_skip:
            command.append('--no-skip')
        if args.save:
            command.append('--save')
        if args.overwrite:
            command.append('--overwrite')
        if args.regroup:
            command.append('--regroup')
        if args.restart_rules:
            command.append('--restart-rules')
        if args.apply_rules:
            command.append('--apply-rules')
        result = guard.isolated_run(command)
    finally:
        stop.set()
        watcher.join()
    if errors:
        raise errors[0]
    report = json.loads((folder/'private.json').read_text(encoding='utf8'))
    owned = {p['pid'] for p in report['clients'].values()}
    changes['test_focus_events'] = len(owned.intersection(seen))
    report['observer'] = changes
    write(folder/'result.json', report)
    assert seen and changes['samples'] and owned and report['private']
    assert not changes['test_focus_events'], 'A test window reached the user desktop'
    assert not changes['clip_changes'], 'The input desktop clipping changed during observation'
    for name, info in report['clients'].items():
        assert set(info['audio']) == {'dummy'}, (level, name, 'Unconfirmed silent audio')
    passed = not result and report['passed']
    print(level, 'PASS' if passed else 'REVIEW', changes, flush=True)
    return dict(map=level, passed=passed, briefing=report['briefing'], observer=changes)


def main():
    if not __debug__:
        raise RuntimeError('This test requires assertions')
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--game-data', type=Path, required=True)
    parser.add_argument('--package', type=Path, required=True)
    parser.add_argument('--build', type=Path, help='Optional MP engine, server and game DLL overrides')
    parser.add_argument('--fixture', type=Path, help='Path to jar_mp_campaign_save_tests.exe')
    parser.add_argument('--results', type=Path, required=True)
    group = parser.add_mutually_exclusive_group(required=True)
    group.add_argument('--maps', nargs='+', metavar='MAP', choices=catalog())
    group.add_argument('--all', action='store_true')
    parser.add_argument('--swap', action='store_true', help='Put Rend2 on the controller and Classic on the guest')
    parser.add_argument('--save', action='store_true', help='Select empty slot 3 in the host UI on playable maps')
    parser.add_argument('--overwrite', action='store_true', help='Also confirm a second generation in slot 3')
    parser.add_argument('--regroup', action='store_true', help='Down the guest during overwrite confirmation and retry after regrouping')
    parser.add_argument('--restart-rules', action='store_true', help='Enable and disable the randomizer in the host pause menu')
    parser.add_argument('--apply-rules', action='store_true', help='Apply live, save, reload and promote rules on t1_fatal')
    parser.add_argument('--no-skip', action='store_true', help='Let playable introductions run to completion')
    parser.add_argument('--timeout', type=int, default=60, help='Seconds to wait for control after the arrival')
    parser.add_argument('--worker', action='store_true', help=argparse.SUPPRESS)
    args = parser.parse_args()
    args.overwrite = args.overwrite or args.regroup
    args.save = args.save or args.overwrite
    args.maps = catalog() if args.all else args.maps
    if args.apply_rules and (args.maps != ['t1_fatal'] or args.restart_rules or args.save):
        parser.error('Choose --maps t1_fatal without a second save or restart scenario')
    if args.restart_rules and (args.save or any(level in BRIEFINGS for level in args.maps)):
        parser.error('Choose playable maps without a save action for the restart check')
    if len(args.maps) != len(set(args.maps)) or args.timeout < 1:
        parser.error('Choose distinct levels and a positive timeout')
    args.package = args.package.resolve()
    args.game_data = args.game_data.resolve()
    args.results = args.results.resolve()
    if args.build:
        args.build = args.build.resolve()
    args.fixture = (args.fixture or (args.build or args.package)/'jar_mp_campaign_save_tests.exe').resolve()
    if not args.fixture.is_file() or args.fixture.name != 'jar_mp_campaign_save_tests.exe':
        parser.error('The native mission fixture writer is required')
    if args.worker:
        guard.require_private_desktop()
        worker(args)
        return
    if os.name != 'nt' or not guard.station_desktop()[2]:
        parser.error('Start the read-only observer on the Windows input desktop')
    with ZipFile(args.game_data/'base/assets0.pk3') as pak:
        names = {n.lower() for n in pak.namelist()}
        assert all(f'maps/{level}.bsp' in names for level in args.maps)
    binaries = [args.fixture] + [(args.build or args.package)/name for name in (
        'jar_mp.x86_64.exe', 'jar_server.x86_64.exe', 'jampgamex86_64.dll', 'cgamex86_64.dll', 'uix86_64.dll')]
    guard.verify_graphical_target([binaries[1]])
    for renderer in ENGINES:
        name = renderer+'_x86_64.dll'
        binaries.append((args.build if args.build and (args.build/name).is_file() else args.package)/name)
    summary = dict(sha256={p.name: sha256(p.read_bytes()).hexdigest() for p in binaries}, results=[])
    args.results.mkdir(parents=True)
    for level in args.maps:
        summary['results'].append(supervise(args, level))
        write(args.results/'summary.json', summary)
    if not all(case['passed'] for case in summary['results']):
        raise SystemExit(1)


if __name__ == '__main__':
    main()
