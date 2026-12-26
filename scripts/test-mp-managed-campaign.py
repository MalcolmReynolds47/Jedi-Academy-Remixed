"""Exercise campaign profile discovery and lifecycle on a private test desktop."""
import argparse
import json
from pathlib import Path
import re
import secrets
import socket
import subprocess
import time

from mp_listen_context_players import replace_watch

from mp_local_lab import OOB, check_status, laboratory, server_status


def index_slots(player, party, occupied=0):
    offset = len(player.text())
    player.do('jar_campaign_index ' + party, 'ui_jarCampaignOccupied',
              *(f'ui_jarCampaignSlot{n}' for n in range(10)))
    report = re.sub(r'\^[0-9]', '', player.text()[offset:])
    values = dict(re.findall(r'Cvar ui_jarCampaignSlot([0-9]) = "([^"]*)"', report))
    assert len(values) == 10, report[-2000:]
    mask = re.search(r'Cvar ui_jarCampaignOccupied = "(\d+)"', report)
    assert mask and int(mask[1]) == occupied, (party, occupied, report[-1600:])
    return [values[str(i)] for i in range(10)]


def index_test(test, build):
    root = test.game / 'frontend'
    catalog = root / 'campaign/party-test_party' / test.mod.name / 'campaign'
    catalog.mkdir(parents=True)
    # Write genuine journals, then simulate interrupted writes, stale
    # displays and a slot copied over another. Never touch a user profile.
    tool = build / 'jar_mp_campaign_save_tests.exe'
    lines = subprocess.check_output([str(tool.resolve()), '--index'], text=True)
    files = {}
    for line in lines.splitlines():
        name, data = line.split()
        assert re.fullmatch(r'campaign/slot-\d(?:-[ab](?:-commit)?\.dat|\.txt)', name)
        files[Path(name).name] = bytes.fromhex(data)
    assert len(files) == 50
    del files['slot-1.txt']
    files['slot-2.txt'] = b'kor2 34 4\n'
    files['slot-3.txt'] = b'bad summary\0extra\n'
    del files['slot-4-b-commit.dat']
    files['slot-5-b.dat'] = files['slot-5-b.dat'][:-1]
    files['slot-6-b-commit.dat'] = files['slot-6-b-commit.dat'][1:]
    for bank in ('a', 'b'):
        del files[f'slot-7-{bank}.dat']
        for suffix in ('.dat', '-commit.dat'):
            key = f'-{bank}{suffix}'
            files['slot-8' + key] = files['slot-0' + key]
            del files['slot-9' + key]
    for name, data in files.items():
        (catalog / name).write_bytes(data)
    player = test.suite['Player']('Index', test.mod, root, test.results, test.suite['free_port'](), 'wait 2')
    test.stack.callback(test.close, player)
    player.wait('LISTEN_TEST_ENTRY')
    expected = ['t1_inter 6 2'] * 4 + ['t1_inter 6 1'] * 3 + [''] * 3
    assert index_slots(player, 'TeSt_Party', 1023) == expected
    assert index_slots(player, 'OtherParty') == [''] * 10
    assert index_slots(player, 'test_party', 1023) == expected
    assert index_slots(player, '../test_party') == [''] * 10
    # A stale display file must not hide a seed or supply a fake one.
    remix = '524287:2147483647:1'
    seeded = root / 'campaign/party-seeded' / test.mod.name / 'campaign'
    seeded.mkdir(parents=True)
    lines = subprocess.check_output([str(tool.resolve()), '--remix', 't1_inter', 'seeded', remix], text=True)
    for line in lines.splitlines():
        name, data = line.split()
        assert re.fullmatch(r'campaign/slot-0(?:-a(?:-commit)?\.dat|\.txt)', name)
        (seeded / Path(name).name).write_bytes(bytes.fromhex(data))
    (seeded / 'slot-0.txt').write_text('kor2 34 4\n')
    assert index_slots(player, 'seeded', 1) == [f't1_inter 6 1 {remix}'] + [''] * 9
    assert index_slots(player, 'test_party', 1023) == expected
    # Distinguish abandoned bodies from empty slots even if no index or
    # commit survived the write. A newer world format cannot be continued.
    extra = root / 'campaign/party-otherparty' / test.mod.name / 'campaign'
    extra.mkdir(parents=True)
    for suffix in ('4-a.dat', '9-b.dat'):
        (extra / ('slot-' + suffix)).write_bytes(b'incomplete')
    assert index_slots(player, 'OtherParty', (1 << 4) | (1 << 9)) == [''] * 10
    newer = subprocess.check_output([str(tool.resolve()), '--newer-world'], text=True)
    for line in newer.splitlines():
        name, data = line.split()
        assert re.fullmatch(r'campaign/slot-0(?:-a(?:-commit)?\.dat|\.txt)', name)
        (extra / Path(name).name).write_bytes(bytes.fromhex(data))
    assert (extra / 'slot-0.txt').read_text().startswith('t1_inter ')
    assert index_slots(player, 'otherparty', (1 << 4) | (1 << 9) | 1) == [''] * 10
    player.do(f'jar_manager_campaign mp/ffa3 {test.port} 2 test_party 0')
    player.wait('Choose an installed retail campaign mission.')
    player.do(f'jar_manager_campaign academy3 {test.port} 2 test_party 0')
    player.wait('Start a new campaign on Yavin 4 or load an existing party.')
    player.do(f'jar_manager_campaign yavin1 {test.port} 3 test_party 1 9')
    player.wait('That save slot is empty or has changed.')
    # No new rules on solo, a load, a masked-out category or an invalid seed.
    for tail in ('1 test_party 0 0 31:73:0', '4 test_party 1 0 31:73:0',
                 '2 test_party 0 0 32:73:0', '2 test_party 0 0 31:2147483648:0'):
        offset = len(player.text())
        player.do(f'jar_manager_campaign yavin1 {test.port} {tail}')
        assert 'Choose valid randomizer settings' in player.text()[offset:]
    assert server_status(test.port) == ({}, [])
    player.close()
    assert {p.name: p.read_bytes() for p in catalog.iterdir()} == files
    print('Ten slots, recovery, party isolation and safe launch rejection passed', flush=True)


def campaign_status(test, players, names, timeout=20):
    deadline = time.perf_counter() + timeout
    while time.perf_counter() < deadline:
        fields, actual = server_status(test.port)
        if fields and actual == sorted(names):
            assert fields.get('sv_maxclients') == str(players), fields
            assert fields.get('jar_campaign') == '1' and fields.get('jar_sandbox') == '0', fields
            assert not fields.get('jar_worldId') and not fields.get('jar_worldSession'), fields
            return fields['mapname']
        time.sleep(.2)
    raise AssertionError((names, actual, fields))


def check_solo(test, owner):
    campaign_status(test, 1, [owner.name])
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as probe:
        probe.settimeout(.4)
        probe.connect(('127.0.0.1', test.port))
        probe.send(OOB + b'getinfo solo\n')
        try:
            raise AssertionError('Solo server appeared in LAN discovery: ' + repr(probe.recv(4096)))
        except socket.timeout:
            pass
    owner.queue('disconnect')
    owner.wait('JA:R host: Server stopped.', 20)
    assert server_status(test.port) == ({}, [])
    print('Solo campaign shut down normally on disconnect', flush=True)

    # Start Sandbox from the same client to catch leaked campaign cvars.
    owner.do('set activeAction "echo RESUMED_SANDBOX; execq watch.cfg"')
    watch = owner.profile / 'watch.cfg'
    original = watch.read_text()
    replace_watch(watch, f'echo CAMPAIGN_TEST_LAUNCHING_SANDBOX\njar_manager_start mp/ffa3 {test.port}\n')
    owner.wait('CAMPAIGN_TEST_LAUNCHING_SANDBOX')
    replace_watch(watch, original)
    owner.wait('RESUMED_SANDBOX', 35)
    fields = check_status(test.port, [owner.name])
    assert fields.get('jar_campaign', '0') == '0', fields
    assert (test.profiles / 'world-1' / test.mod.name / 'qconsole.log').is_file()
    test.stop(owner)
    print('Returned to Sandbox with isolated settings and profile', flush=True)


def client_rules(player, expected):
    offset = len(player.text())
    player.do('ui_jarRemixActive')
    output = re.sub(r'\^[0-9]', '', player.text()[offset:])
    assert f'Cvar ui_jarRemixActive = "{expected or ""}"' in output, output[-650:]


def check_hosted(test, owner, capacity, rules):
    guest = test.client('Partner', f'connect 127.0.0.1:{test.port}', settings=('set developer 1',))
    campaign_status(test, capacity, [owner.name, guest.name])
    assert server_status(test.port)[0].get('jar_remix', '') == (rules or '')
    for peer in (owner, guest):
        client_rules(peer, rules)
    # Inspect a verified manual save while both clients are present.
    # Only the organizer receives the checkpoint list.
    offset = len(guest.text())
    owner.do('cmd jar_campaign_save 2')
    owner.wait(' : jar_campaign_slots ', 18)
    start = len(owner.text())
    owner.do('ui_jarCampaignSlot2', 'ui_jarCampaignSlotsReady')
    response = re.sub(r'\^[0-9]', '', owner.text()[start:])
    expected = 'yavin1 0 2' + (' ' + rules if rules else '')
    assert f'Cvar ui_jarCampaignSlot2 = "{expected}"' in response, response[-650:]
    assert 'Cvar ui_jarCampaignSlotsReady = "1"' in response, response[-650:]
    assert ' : jar_campaign_slots ' not in guest.text()[offset:]
    guest.do('cmd jar_campaign_save 4')
    guest.wait('Only the campaign host can do that.', 6)
    owner.do('cmd jar_world_create mp/ffa3')
    owner.wait('Server Worlds is available in Sandbox.')
    owner.close()
    campaign_status(test, capacity, [guest.name])
    # The remaining guest may advance the story but cannot take over
    # the server's save slots or change the active rules.
    offset = len(guest.text())
    guest.do('cmd jar_campaign_save 5', 'wait 30')
    assert 'Only the campaign host can do that.' in guest.text()[offset:]
    client_rules(guest, rules)
    guest.close()
    campaign_status(test, capacity, [])
    time.sleep(3.5)
    campaign_status(test, capacity, [])
    control = test.client('Rejoin', f'jar_manager_attach {test.port}')
    campaign_status(test, capacity, [control.name])
    client_rules(control, rules)
    test.stop(control)
    print('Campaign survived the owner leaving and all slots becoming vacant', flush=True)


def run(args):
    with laboratory(args) as test:
        index_test(test, args.build or Path('build/jar/Release'))
        report = dict(index=True)
        if not args.only_index:
            party = 'team_' + secrets.token_hex(4)
            name = args.map
            command = f'jar_manager_campaign {name} {test.port} {args.players} {party} 0'
            if args.remix:
                command += f' 0 {args.remix}'
            owner = test.client('Control', command, test.port,
                                settings=('set developer 1', 'set sv_hostname "Campaign test"'))
            profile = test.host / 'campaign' / ('party-' + party) / test.mod.name
            assert (profile / 'qconsole.log').is_file()
            if args.players == 1:
                check_solo(test, owner)
            else:
                check_hosted(test, owner, 4, args.remix)
                assert not any((profile / 'campaign').glob('slot-[45]*'))
            report.update(mission=name, remix=args.remix, capacity=1 if args.players == 1 else 4, independent=True)
        (test.results / 'result.json').write_text(json.dumps(report, indent=2) + '\n')
        print(report, flush=True)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--game-data', type=Path, required=True)
    parser.add_argument('--package', type=Path, required=True)
    parser.add_argument('--build', type=Path)
    parser.add_argument('--results', type=Path, required=True)
    parser.add_argument('--only-index', action='store_true')
    parser.add_argument('--players', type=int, choices=range(1, 5), default=1)
    parser.add_argument('--map', default='yavin1')
    parser.add_argument('--remix', help='New hosted campaign rules FLAGS:SEED:MODE')
    args = parser.parse_args()
    if args.remix is not None and (args.players < 2 or
            not re.fullmatch(r'[1-9][0-9]{0,9}:(0|[1-9][0-9]{0,9}):[01]', args.remix)):
        parser.error('Use a canonical FLAGS:SEED:MODE value and a hosted party')
    run(args)
