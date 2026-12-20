"""Rejoin a full campaign without interrupting current players."""
from pathlib import Path
import runpy
import time

import jar_test_desktop as desktop
from mp_local_lab import server_status
from world_return import signal

SETTINGS = ('set developer 1', 'set com_maxfps 16', 'set com_maxfpsUnfocused 16')


def full_party(lab, report):
    desktop.require_private_desktop()
    port = lab.port
    report.update(clients={}, party='seats', drivers={})
    log = lab.host / 'campaign' / 'party-seats' / lab.mod.name / 'qconsole.log'

    def connect(name, launch=None):
        address = launch or f'connect 127.0.0.1:{port}'
        player = lab.client(name, address, port if launch else None, settings=SETTINGS)
        report['pids'].append(player.process.pid)
        return player

    def party(*names):
        deadline = time.monotonic() + 12
        while True:
            fields, actual = server_status(port)
            if fields and sorted(names) == actual:
                assert fields['jar_campaign'] == '1' and fields['sv_maxclients'] == '4'
                assert 'jar_worldId' not in fields
                return
            if time.monotonic() > deadline:
                raise AssertionError((names, actual))
            time.sleep(.2)

    def checkpoint(player, number):
        player.do(f'cmd jar_campaign_save {number}')
        deadline = time.monotonic() + 10
        while f'Campaign checkpoint saved {number}' not in log.read_text(errors='replace'):
            if time.monotonic() > deadline:
                raise AssertionError(('Missing organizer save', number))
            time.sleep(.2)

    owner = connect('Control', f'jar_manager_campaign yavin1 {port} 2 seats 0')
    first = connect('Partner')
    party('Control', 'Partner')
    checkpoint(owner, 1)
    owner.close()
    party('Partner')
    second = connect('Visitor')
    third = connect('Third')
    fourth = connect('Fourth')
    party('Partner', 'Visitor', 'Third', 'Fourth')
    for player in (first, second, third, fourth):
        signal(player, 'cmd jar_campaign_save 2', 'Only the campaign host can do that.')

    # The local Rejoin control must stay usable while all places are occupied.
    pages = runpy.run_path(str(Path(desktop.__file__).with_name('test-mp-shell.py')))
    fresh = pages['Control'](lab, report, 'Return', network=True, settings=SETTINGS)
    fresh.click('campaign', 129, 174)
    fresh.click('manager', 512, 456)
    fresh.check(ui_jarManagerPort=0, ui_jarCampaignPort=port)
    (fresh.p.profile/'resume.cfg').write_text('set shell_continue "vstr shell_poll"\necho SHELL_MAP_ENTERED\nvstr shell_poll\n')
    fresh.p.do('set activeAction "execq resume.cfg;"')
    start = time.monotonic()
    fresh.final_click('rejoin', 493, 180, entry=False)
    fresh.p.wait('JA:R host: Campaign full. Rejoin when a player leaves, or stop the server.', 8)
    report['full_notice_seconds'] = round(time.monotonic()-start, 3)
    fresh.live_shot('full')
    assert 'Server is full.' not in fresh.p.text()
    party('Partner', 'Visitor', 'Third', 'Fourth')
    assert 'Campaign checkpoint saved 2' not in log.read_text(errors='replace')
    second.close()
    party('Partner', 'Third', 'Fourth')
    start = time.monotonic()
    fresh.live_click(493, 180)
    fresh.p.wait('JA:R host: Server ready. Connecting...', 5)
    report['retry_seconds'] = round(time.monotonic()-start, 3)
    fresh.p.wait('SHELL_MAP_ENTERED', 45)
    report['loaded_seconds'] = round(time.monotonic()-start, 3)
    fresh.w.sync_mouse = True
    party('Partner', 'Return', 'Third', 'Fourth')
    checkpoint(fresh.p, 2)
    signal(first, 'cmd jar_campaign_save 3', 'Only the campaign host can do that.')
    assert 'Campaign checkpoint saved 3' not in log.read_text(errors='replace')
    report['organizer_return'] = True
    print('Full party preserved. Rejoin recovered organizer authority after a voluntary exit.', flush=True)
    lab.stop(fresh.p)
