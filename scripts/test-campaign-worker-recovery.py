# SPDX-License-Identifier: GPL-2.0-only
"""Recover the last verified co-op checkpoint after losing a managed worker.

Everything runs under a private test desktop. Both clients disconnect before
the test ends its own empty worker. No installed game or live profile is used.
"""
import argparse
from copy import copy
from hashlib import sha256
import json
from pathlib import Path
import re
import runpy
import secrets

import jar_test_desktop as desktop
from mp_local_lab import HERE, laboratory, server_status

managed = runpy.run_path(str(HERE / 'test-mp-managed-worlds.py'))
index_slots = runpy.run_path(str(HERE / 'test-mp-managed-campaign.py'))['index_slots']
host = runpy.run_path(str(HERE / 'test-campaign-host-return.py'))
until = host['until']
require = managed['require']
LEVEL = host['LEVEL']
SETTINGS = host['SETTINGS']
RULES = '524287:16777217:1'
REGISTRATION = re.compile(r'JA:R QA worker=(\d+) thread=(\d+) born=(\d+) manager=(\d+) owner=(\d+) session=([0-9a-f]{32})')


def logs(profile):
    path = profile / 'qconsole.log'
    return path.read_text(encoding='utf8', errors='replace') if path.exists() else ''


def snapshot(profile, slot):
    return {f.name: f.read_bytes() for f in (profile / 'campaign').glob(f'slot-{slot}*')}


def stage(args, name):
    sub = copy(args)
    sub.results = args.results / name
    return laboratory(sub)


def current(lab, names, rules):
    fields, players = server_status(lab.port)
    return bool(fields and sorted(names) == players and fields.get('jar_campaign') == '1' and
                fields.get('jar_sandbox') == '0' and fields.get('mapname') == LEVEL and
                fields.get('jar_remix', '') == rules)


def confirm(peers, expected):
    for peer in peers:
        offset = len(peer.text())
        peer.do('ui_jarRemixActive', 'clientinfo')
        output = re.sub(r'\^[0-9]', '', peer.text()[offset:])
        assert f'Cvar ui_jarRemixActive = "{expected}"' in output, output[-480:]
        assert re.search(r'\bstate: 8\s*$', output, re.M)


def players(lab, owner, endpoint):
    guest = lab.client('Partner', endpoint, settings=SETTINGS)
    pair = {owner: 0, guest: 1}
    serial = until(lambda: host['roster'](pair, 0), 'Missing host or mission entry', 30)
    until(lambda: current(lab, ('Control', 'Partner'), ''), 'Unexpected initial campaign')
    confirm(pair, '')
    return guest, pair, serial


def write_manual(args, party):
    # This loader starts at an actual manual world, not an entry in slot 0.
    with stage(args, 'create') as lab:
        writer = args.build / 'jar_mp_campaign_save_tests.exe'
        profile, progress = host['arrival']['fixture'](lab, writer, LEVEL, party)
        endpoint = f'connect 127.0.0.1:{lab.port}'
        owner = lab.client('Control', f'jar_manager_campaign {LEVEL} {lab.port} 2 {party} 1',
                           lab.port, settings=SETTINGS)
        try:
            players(lab, owner, endpoint)
            owner.do('cmd jar_campaign_save 2')
            until(lambda: 'Campaign checkpoint saved 2' in logs(profile), 'No manual save')
            files = snapshot(profile, 2)
            assert len(files) == 4 and len(files['slot-2-a.dat']) > 1024
            assert files['slot-2.txt'].decode().split() == [LEVEL, str(progress), '2']
            return files
        finally:
            lab.stop(owner)


class EmptyCampaignWorker(managed['Worker']):
    """Reuse the managed tests' process, thread, job and private desktop checks."""

    def __init__(self, lab, owner, party):
        require(re.fullmatch(r'recover_[0-9a-f]{8}', party), 'Unexpected party')
        self.test, self.owner = lab, owner
        self.profile = lab.host / 'campaign' / ('party-' + party) / lab.mod.name
        require(self.profile.resolve() == lab.game.resolve() / 'controller' / 'campaign' /
                ('party-' + party) / lab.mod.name, 'Profile must be under this disposable controller')
        record, = REGISTRATION.findall(logs(self.profile))
        self.pid, self.thread, self.born, self.manager, controller = map(int, record[:5])
        self.session = record[5]
        require(controller == owner.process.pid and len({self.pid, controller, self.manager}) == 3,
                'Expected a dedicated worker owned by this controller')

    def interrupt(self):
        desktop.require_private_desktop()
        until(lambda: current(self.test, [], RULES), 'Expected an empty campaign on the selected seed', 6)
        handle = desktop.checked(desktop.open_process(0x101001, False, self.pid))
        try:
            self.validate(handle)
            until(lambda: current(self.test, [], RULES), 'Campaign changed during verification', 6)
            self.validate(handle)
            desktop.checked(desktop.terminate(handle, 89))
            require(desktop.wait_for(handle, 5000) == 0, 'Disposable worker did not exit')
        finally:
            desktop.close_handle(handle)

    def replaced(self):
        matches = REGISTRATION.findall(logs(self.profile))
        if not matches:
            return False
        pid, _, born, manager, controller, session = matches[-1]
        if (int(pid), int(born)) == (self.pid, self.born):
            return False
        require(self.session == session and int(manager) == self.manager and
                int(controller) == self.owner.process.pid, 'Unexpected management session')
        return True


def recover(args, party, manual):
    with stage(args, 'recover') as lab:
        profile = lab.host / 'campaign' / ('party-' + party) / lab.mod.name
        (profile / 'campaign').mkdir(parents=True)
        for name, content in manual.items():
            (profile / 'campaign' / name).write_bytes(content)
        endpoint = f'connect 127.0.0.1:{lab.port}'
        owner = lab.client('Control', f'jar_manager_campaign {LEVEL} {lab.port} 2 {party} 1 2',
                           lab.port, settings=SETTINGS)
        try:
            guest, peers, first = players(lab, owner, endpoint)
            assert 'Campaign checkpoint restored 2' in logs(profile)
            host['refused'](guest, first)
            owner.do(f'cmd jar_campaign_restart {first} {RULES}')
            until(lambda: 'Campaign restarting ' + LEVEL in logs(profile), 'No verified reroll')
            until(lambda: current(lab, ('Control', 'Partner'), RULES), 'No seeded server', 40)
            serial = until(lambda: host['roster'](peers, 0, first), 'Missing new campaign roster', 45)
            confirm(peers, RULES)
            auto = snapshot(profile, 0)
            assert auto and snapshot(profile, 2) == manual and RULES in index_slots(owner, party, 5)[0]
            print('Verified manual launch and host-only restart', first, serial, flush=True)
            for peer in (guest, owner):
                peer.do('disconnect')
            until(lambda: current(lab, [], RULES), 'Expected both clients to disconnect')
            worker = EmptyCampaignWorker(lab, owner, party)
            (lab.results / 'original.log').write_text(logs(profile), encoding='utf8')
            worker.interrupt()
            until(worker.replaced, 'Manager did not register a replacement', 50)
            expected = '' if args.baseline else RULES
            until(lambda: current(lab, [], expected), 'Incorrect worker restart settings', 15)
            offsets = {peer: len(peer.text()) for peer in peers}
            for peer in peers:
                peer.do(endpoint)
                until(lambda: 'CL_InitCGame' in peer.text()[offsets[peer]:], peer.name + ' did not rejoin', 30)
            until(lambda: current(lab, ('Control', 'Partner'), expected), 'Missing returning party', 30)
            until(lambda: all(host['MISSION'].search(p.text()[offsets[p]:]) for p in peers) and
                  host['roster'](peers, 0), 'Incomplete party roles', 45)
            confirm(peers, expected)
            after = logs(profile)
            assert ('Campaign checkpoint restored 2' in after) == args.baseline
            assert (f'Campaign worker resuming {LEVEL} from slot 0.' in after) != args.baseline
            assert 'Campaign failed' not in after and not host['HARD_ERRORS'].search(after)
            assert snapshot(profile, 2) == manual and snapshot(profile, 0) == auto
            host['refused'](guest, host['roster'](peers, 0))
            owner.do('cmd jar_campaign_save 3')
            until(lambda: 'Campaign checkpoint saved 3' in logs(profile), 'Owner cannot save after return')
            index = index_slots(owner, party, 13)[3].split()
            assert index[0] == LEVEL and index[2:] == (['2', expected] if expected else ['2']), index
            assert snapshot(profile, 2) == manual and snapshot(profile, 0) == auto
            report = dict(map=LEVEL, players=2, startingSlot=2, initial='', rerolled=RULES, recovered=expected,
                          replaced=True, after=index, verified={k: sha256(v).hexdigest()
                                                               for k, v in {**manual, **auto}.items()})
            (args.results / 'result.json').write_text(json.dumps(report, indent=2) + '\n', encoding='utf8')
            print('Replacement rules', expected or 'off', 'saved by returning host', index, flush=True)
        finally:
            lab.stop(owner)


if __name__ == '__main__':
    require(__debug__, 'Assertions required')
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ('game-data', 'package', 'build', 'results'):
        parser.add_argument('--' + key, type=Path, required=True)
    parser.add_argument('--baseline', action='store_true', help='Require the prior launch-slot regression')
    args = parser.parse_args()
    desktop.ensure_test_desktop()
    args.results.mkdir(parents=True)
    tag = 'recover_' + secrets.token_hex(4)
    recover(args, tag, write_manual(args, tag))
