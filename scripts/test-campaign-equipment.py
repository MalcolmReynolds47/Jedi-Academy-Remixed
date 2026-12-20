"""Click through a briefing and check two different kits across travel and reload."""
import json
import re
import subprocess
import time
from pathlib import Path

from mp_listen_context_players import ContextWindow, VK_F8, WM_CHAR
from mp_local_lab import arguments, laboratory, server_status


def until(query, description, timeout=30):
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        value = query()
        if value:
            return value
        time.sleep(.2)
    raise AssertionError(description)


def row(player, command, start=0):
    rows = re.findall(r' : ' + command + r' "([-\d ]+)"', player.text()[start:])
    return list(map(int, rows[-1].split())) if rows else []


def briefing(profile, build, fixture='--briefing'):
    # The test executable emits a fresh synthetic profile via the same save
    # writer used on a host. This test never accesses an installed save.
    source = build / 'jar_mp_campaign_save_tests.exe'
    records = subprocess.check_output([str(source.resolve()), fixture], text=True)
    expected = {'campaign/slot-0-a-commit.dat', 'campaign/slot-0-a.dat', 'campaign/slot-0.txt'}
    (profile / 'campaign').mkdir(parents=True)
    for line in records.splitlines():
        name, data = line.split()
        expected.remove(name)
        (profile / name).write_bytes(bytes.fromhex(data))
    assert not expected


def full_party(args):
    with laboratory(args) as lab:
        profile = lab.host / 'campaign/party-equipment' / lab.mod.name
        briefing(profile, args.build or Path('build/jar/Release'), '--full-party')
        host = lab.client('Control', f'jar_manager_campaign t1_inter {lab.port} 2 equipment 1',
                          lab.port, settings=('set developer 1',))
        try:
            # A live seat is available but all 16 persistent records belong
            # to other characters. The newcomer cannot replace one.
            guest = lab.suite['Player'](
                'Newcomer', lab.mod, lab.game / 'Newcomer', lab.results, lab.suite['free_port'](),
                f'set developer 1\nset test_step "execq step1.cfg"\nbind F8 "toggleconsole"\n'
                f'set cl_enableGuid 1\nconnect 127.0.0.1:{lab.port}', poll_commands=False)
            lab.stack.callback(lab.close, guest)
            guest.wait('This party has no room for new characters.', 40)
            guest.wait('DISCONNECTED', 15)
            window = ContextWindow(guest)
            window.focus()
            # activeAction never fires for a declined connection. Start
            # the existing test command loop in its private window.
            window.key(VK_F8, True)
            window.key(VK_F8, False)
            time.sleep(.4)
            for ch in 'toggleconsole;execq watch.cfg':
                window.post(WM_CHAR, ord(ch), 1)
            window.key(0x0d, True)
            window.key(0x0d, False)
            time.sleep(.8)
            guest.screenshot('party-full')
            until(lambda: server_status(lab.port)[1] == ['Control'], 'Host remains connected')
            host.do('cmd jar_campaign_save 4')
            log = profile / 'qconsole.log'
            until(lambda: 'Campaign checkpoint saved 4' in log.read_text(encoding='utf8', errors='replace'),
                  'Save after refusal')
            assert (profile / 'campaign/slot-4.txt').read_text().split() == ['t1_inter', '6', '1']
            print('Organizer returned, 17th character declined, host could still save', flush=True)
        finally:
            if host.process.poll() is None:
                lab.stop(host)


def run(args):
    with laboratory(args) as lab:
        profile = lab.host / 'campaign/party-equipment' / lab.mod.name
        briefing(profile, args.build or Path('build/jar/Release'))
        settings = ('set developer 1', 'set con_notifytime 0', 'set cl_enableGuid 1')
        host = lab.client('Control', f'jar_manager_campaign t1_inter {lab.port} 2 equipment 1',
                          lab.port, settings=settings)

        def event(marker):
            log = profile / 'qconsole.log'
            until(lambda: marker in log.read_text(encoding='utf8', errors='replace'), marker, 40)

        try:
            guest = lab.client('Guest', f'connect 127.0.0.1:{lab.port}', settings=(*settings, 'set model jedi_hf'))
            host.do('cmd jar_campaign_skip')
            until(lambda: row(host, 'jar_mission')[7:8] == [1], 'Mission selection')
            menu = row(host, 'jar_mission')
            assert menu[1] == 12 and menu[8] and not row(guest, 'jar_mission')[8]
            guest.do(f'cmd jar_campaign_choose {menu[0]} 10')
            guest.wait('Only the campaign host can do that.', 6)
            assert not row(host, 'jar_loadout')
            windows = [ContextWindow(player, sync_mouse=True) for player in (host, guest)]
            windows[0].click(153, 349)
            host.screenshot('merchant-rescue')
            windows[0].click(515, 455)
            choices = []
            for index, (player, window) in enumerate(zip((host, guest), windows)):
                offer = until(lambda: row(player, 'jar_loadout'), 'Equipment offer')
                assert len(offer) == 21 and offer[1:3] == [10, 3] and not offer[5]
                assert offer[13+index] < 3
                player.screenshot('equipment')
                ranks = offer[13:]
                ranks[index] += 1
                choices.append(dict(gear=([5, 6, 12], [7, 9, 14])[index], ranks=ranks))
                # A duplicate gun is not a valid selection. A corrected
                # Ready immediately afterwards must still reach the server.
                player.do(f'cmd jar_loadout {offer[0]} 5 5 12 {index} {offer[11]} 0')
                assert not row(player, 'jar_loadout')[5]
                if index:
                    window.click(75, 183)
                    window.click(225, 183)
                    window.click(174, 307)
                window.click(372+144*index, 154)
                player.screenshot('choices')
                window.click(514, 456)
                if not index:
                    until(lambda: row(host, 'jar_loadout')[5], 'Host ready')
                    assert not row(guest, 'jar_loadout')[5]
            event('Campaign ready t1_danger')

            def check():
                for player, choice in zip((host, guest), choices):
                    until(lambda: row(player, 'jar_mission')[1:2] == [10], 'Arrived on Blenjeel')
                    offset = len(player.text())
                    player.do('cmd jar_loadout show')
                    kit = until(lambda: row(player, 'jar_loadout', offset), 'Read current kit')
                    assert kit[:2] == [0, 10] and kit[7:10] == choice['gear'] and kit[13:] == choice['ranks'], kit

            check()
            host.do('cmd jar_campaign_save 3')
            event('Campaign checkpoint saved 3')
            host.do('cmd jar_campaign_load 3')
            event('Campaign checkpoint restored 3, 2 returning')
            check()
            report = dict(choices=choices, guestChoiceDenied=True, duplicateRejected=True,
                          confirmedWithMouse=True, traveled=True, restored=True)
            (lab.results / 'result.json').write_text(json.dumps(report, indent=2) + '\n')
            print(report, flush=True)
        finally:
            if host.process.poll() is None:
                lab.stop(host)


if __name__ == '__main__':
    options = arguments()
    run(options)
    options.results = options.results / 'full-party'
    full_party(options)
