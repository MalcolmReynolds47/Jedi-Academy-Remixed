"""Check independent hosting with real JA:R clients, a manager and a worker."""
import json
import time
from mp_local_lab import arguments, check_status, clock, laboratory


def run(args):
    with laboratory(args) as test:
        start = clock()
        owner = test.start()
        boot = clock() - start
        status = check_status(test.port, [owner.name])
        session = status['jar_worldSession']
        assert status.get('jar_worldBasePort') == str(test.port)
        assert status.get('jar_playerTools') == '0', status
        assert status.get('jar_sharedEditing') == '1', status
        worker_log = test.profiles / 'world-1' / test.mod.name / 'qconsole.log'
        assert f'JA:R world 1 ready on UDP {test.port}' in worker_log.read_text(errors='replace')
        guest = test.client('Guest', f'connect 127.0.0.1:{test.port}')
        check_status(test.port, [owner.name, guest.name], session=session)
        guest.do('jar_manager_stop')
        guest.wait('Attach to your manager before stopping it.')
        owner.close()
        assert owner.process.returncode == 0
        check_status(test.port, [guest.name], session=session)
        time.sleep(1.1)
        guest.do('say guest-still-playing')
        guest.wait('guest-still-playing')
        rejoined = test.client('Return', f'jar_manager_attach {test.port}')
        check_status(test.port, [guest.name, rejoined.name], session=session)
        guest.do('say returned-host-check')
        rejoined.wait('returned-host-check')
        guest.close()
        check_status(test.port, [rejoined.name], session=session)
        test.stop(rejoined)
        result = dict(port=test.port, ready_seconds=round(boot, 3), server_survived_owner_exit=True,
                      guest_played_during_absence=True, control_reattached=True, graceful_stop=True)
        (test.results / 'result.json').write_text(json.dumps(result, indent=2) + '\n')
        print(result, flush=True)


if __name__ == '__main__':
    run(arguments())
