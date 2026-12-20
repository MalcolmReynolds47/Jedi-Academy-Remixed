"""Rejoin an active party on a different seat, then reload its manual save."""
import json
import re
import time

from mp_local_lab import arguments, laboratory, server_status


def until(check, seconds, reason):
    deadline = time.monotonic() + seconds
    while time.monotonic() < deadline:
        if check():
            return
        time.sleep(.2)
    raise AssertionError(reason)


def run(args):
    with laboratory(args) as test:
        capacity = 3
        settings = ('set developer 1', 'set con_notifytime 0')
        owner = test.client('Control', f'jar_manager_campaign yavin1 {test.port} {capacity} seats 0',
                            test.port, settings=settings)
        control_log = test.host / 'campaign/party-seats' / test.mod.name / 'qconsole.log'

        def events():
            return control_log.read_text(encoding='utf8', errors='replace')

        def joined(names):
            until(lambda: server_status(test.port)[1] == sorted(names), 35, names)

        try:
            guest = test.client('Partner', f'connect 127.0.0.1:{test.port}',
                                settings=(*settings, 'set model jedi_hf', 'set cl_enableGuid 1'))
            joined(['Control', 'Partner'])
            guest.do('cmd jar_campaign_save 1')
            guest.wait('Only the campaign host can do that.', 6)
            assert 'Campaign checkpoint saved 1' not in events()
            owner.do('cmd jar_campaign_save 1')
            until(lambda: 'Campaign checkpoint saved 1' in events(), 10, 'Manual checkpoint')
            guest.do('disconnect')
            joined(['Control'])
            replacement = test.client('NewGuest', f'connect 127.0.0.1:{test.port}', settings=settings)
            joined(['Control', 'NewGuest'])
            # Reuse the same game and profile. A fresh player now occupies
            # the old seat so recovery cannot rely on connection order.
            guest.do(f'connect 127.0.0.1:{test.port}')
            joined(['Control', 'NewGuest', 'Partner'])
            offset = len(events())
            owner.do('cmd jar_campaign_load 1')
            marker = 'Campaign checkpoint restored 1, 2 returning, 3 players'
            until(lambda: marker in events()[offset:], 35, marker)
            joined(['Control', 'NewGuest', 'Partner'])
            for client in (owner, guest, replacement):
                before = len(client.text())
                client.do('clientinfo')
                assert re.search(r'\bstate: 8\s*$', client.text()[before:], re.M)
                client.screenshot('reconnected')
            text = events()[offset:]
            assert 'MOD_TELEFRAG' not in text and 'Campaign failed' not in text
            assert re.search(r'ClientConnect: 1 .*"NewGuest', text) and re.search(r'ClientConnect: 2 .*"Partner', text)
            report = dict(manual=True, guestSaveRejected=True, changedSeat=True, restored=2, extra=1)
            (test.results / 'result.json').write_text(json.dumps(report, indent=2) + '\n')
            print(report, flush=True)
        finally:
            if owner.process.poll() is None:
                test.stop(owner)


if __name__ == '__main__':
    run(arguments())
