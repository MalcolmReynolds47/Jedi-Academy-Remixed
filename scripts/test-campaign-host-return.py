# SPDX-License-Identifier: GPL-2.0-only
"""Exercise a host returning to a live three-person co-op party on another seat."""
from hashlib import sha256
import json
from pathlib import Path
import re
import runpy
import secrets
import time

import jar_test_desktop
from mp_campaign_arrival import HARD_ERRORS, MISSION
from mp_local_lab import arguments, laboratory, server_status


HERE = Path(__file__).resolve().parent
arrival = runpy.run_path(str(HERE / 'test-campaign-arrivals.py'))
until = arrival['until']
LEVEL = 't1_rail'
SETTINGS = ('set developer 1', 'set con_notifytime 0', 'set cl_enableGuid 1', 'set cl_allowDownload 0',
            'set sv_master3 ""', 'set sv_master4 ""')


def mission(peer):
    rows = MISSION.findall(peer.text())
    if not rows:
        return None
    record, actions, _, roles = rows[-1]
    fields = [int(x) for x in record.split()]
    return dict(serial=fields[0], decision=fields[8], actions=int(actions), roles=int(roles))


def roster(peers, organizer, previous=None):
    # The first connection is the host, the second the partner. After
    # departure the partner leads and a new guest takes the first seat.
    rows = [mission(p) for p in peers]
    if not all(rows):
        return None
    row = rows[0]
    if row['serial'] == previous or len({r['serial'] for r in rows}) != 1 or len({r['roles'] for r in rows}) != 1:
        return None
    roles = [(row['roles'] >> (seat*4)) & 15 for seat in range(4)]
    if [i for i, mask in enumerate(roles) if mask & 1] != sorted(peers.values()):
        return None
    if [i for i, mask in enumerate(roles) if mask & 4] != ([] if organizer is None else [organizer]):
        return None
    decision = 1 if organizer is None else organizer
    for result, seat in zip(rows, peers.values()):
        if result['decision'] != (seat == decision) or not result['actions'] & 8:
            return None
        if bool(result['actions'] & 16) != (seat == organizer):
            return None
        if bool(result['actions'] & 4) != (organizer is None and seat == decision):
            return None
    return row['serial']


def refused(peer, serial, warning='Only the campaign host can do that.'):
    start = len(peer.text())
    peer.do(f'cmd jar_campaign_restart {serial} 31:73:0')
    until(lambda: warning in peer.text()[start:], 'No refusal for ' + peer.name, 8)


def run(args):
    with laboratory(args) as lab:
        party = 'return_' + secrets.token_hex(4)
        writer = (args.build or Path('build/jar/Release')).resolve() / 'jar_mp_campaign_save_tests.exe'
        profile, progress = arrival['fixture'](lab, writer, LEVEL, party)
        journal = profile / 'campaign'

        def seals(slot):
            return {p.name: sha256(p.read_bytes()).hexdigest() for p in journal.glob(f'slot-{slot}*')}

        def server_log():
            return (profile/'qconsole.log').read_text(encoding='utf8', errors='replace')

        def rules(peers, expected):
            fields, names = server_status(lab.port)
            assert names == sorted(p.name for p in peers) and fields.get('mapname') == LEVEL, (names, fields)
            assert fields.get('jar_remix', '') == expected, fields
            for peer in peers:
                offset = len(peer.text())
                peer.do('ui_jarRemixActive', 'clientinfo')
                output = re.sub(r'\^[0-9]', '', peer.text()[offset:])
                assert f'Cvar ui_jarRemixActive = "{expected}"' in output, output[-480:]
                assert re.search(r'\bstate: 8\s*$', output, re.M), output[-480:]

        endpoint = f'connect 127.0.0.1:{lab.port}'
        current = lab.client('Control', f'jar_manager_campaign {LEVEL} {lab.port} 3 {party} 1',
                             lab.port, settings=SETTINGS)
        try:
            guest = lab.client('Partner', endpoint, settings=SETTINGS)
            peers = {current: 0, guest: 1}
            first = until(lambda: roster(peers, 0), 'Initial party did not get a mission entry')
            rules(peers, '')
            current.do('cmd jar_campaign_save 2')
            until(lambda: 'Campaign checkpoint saved 2' in server_log(), 'Manual checkpoint unavailable')
            manual, automatic = seals(2), seals(0)
            assert manual and automatic
            current.close()
            away = until(lambda: roster({guest: 1}, None, first), 'The remaining player did not lead')
            refused(guest, away)
            # Let the normal two-second disconnect grace elapse before reuse.
            time.sleep(2.2)
            replacement = lab.client('NewGuest', endpoint, settings=SETTINGS)
            peers = {guest: 1, replacement: 0}
            while_away = until(lambda: roster(peers, None), 'Old host seat was not reused by a guest')
            refused(replacement, while_away)
            rules(peers, '')
            current = lab.client('Rejoin', f'jar_manager_attach {lab.port}', settings=SETTINGS)
            peers[current] = 2
            returning = until(lambda: roster(peers, 2, while_away), 'Host did not return on the third seat')
            refused(guest, returning)
            refused(replacement, returning)
            refused(current, first, 'Check the settings and confirm the current mission again.')
            assert 'Campaign restarting' not in server_log()
            assert seals(0) == automatic and seals(2) == manual
            rules(peers, '')
            print('Verified acting leader, replacement, returning host and stale confirmation', flush=True)
            offsets = {p: len(p.text()) for p in peers}
            active = '524287:16777217:1'
            # Send a stale and a current confirmation in the same client
            # frame. Both must reach the bounded campaign menu handler.
            current.do(f'cmd jar_campaign_restart {first} 31:73:0',
                       f'cmd jar_campaign_restart {returning} {active}')
            until(lambda: 'Campaign restarting ' + LEVEL in server_log(), 'Returning host could not restart')
            for peer, offset in offsets.items():
                until(lambda: f'CM_LoadMap( maps/{LEVEL}.bsp' in peer.text()[offset:], peer.name+' did not reload', 45)
            restarted = until(lambda: roster(peers, 2, returning), 'Incorrect ownership after reload', 45)
            rules(peers, active)
            assert seals(0) != automatic and seals(2) == manual
            assert server_log().count('Campaign restarting ') == 1
            assert not HARD_ERRORS.search(server_log())
            report = dict(map=LEVEL, completed=progress, host_seat=[0, 2], substitute=1, replacement=0,
                          serials=[first, away, while_away, returning, restarted], manual_unchanged=True,
                          rules=active, clients=len(peers))
            (lab.results/'result.json').write_text(json.dumps(report, indent=2)+'\n', encoding='utf8')
            print(report, flush=True)
        finally:
            if current.process.poll() is not None:
                current = lab.client('Cleanup', f'jar_manager_attach {lab.port}', settings=SETTINGS)
            lab.stop(current)


if __name__ == '__main__':
    if not __debug__:
        raise RuntimeError('Assertions required')
    jar_test_desktop.ensure_test_desktop()
    run(arguments())
