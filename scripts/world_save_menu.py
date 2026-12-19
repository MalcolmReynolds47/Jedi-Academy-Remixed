"""Use the managed world's actual save policy, even when local preferences differ."""
import time

import jar_test_desktop as desktop
from mp_listen_context_players import ContextWindow, VK_ESCAPE
from mp_listen_pause import tap
from mp_local_lab import check_status
from mp_world_smoke import decode
from world_return import Worker, create, PROP


def check_menu(lab, report, args):
    desktop.require_private_desktop()
    enabled = args.save_policy == 'on'
    report['policy'] = args.save_policy
    owner = lab.start(settings=('set developer 1', 'set jar_worldIdleSeconds 0',
                                f'set jar_worldAutoSave {120 if enabled else 0}'))
    report['pids'].append(owner.process.pid)
    session = check_status(lab.port, [owner.name])['jar_worldSession']
    worker = Worker(lab, 1, owner, session)
    report['managers'].append(worker.manager)
    report['workers'].append(worker.pid)
    create(owner)
    # Simulate a reattached client with unrelated local preferences.
    owner.do(f'set jar_worldAutoSave {0 if enabled else 120}', 'ui_openmenu jarMPPause',
             'ui_openmenu jar_probe_empty', 'togglemenu', 'cg_draw2D 1', 'cg_drawGun 0', 'con_notifytime 0',
             'bind F8 "execq watch.cfg"')
    window = ContextWindow(owner, sync_mouse=True)
    tap(window, VK_ESCAPE)
    owner.wait(' : jar_world_list 1 1 1', 10)
    window.cvar('ui_jarWorldAdmin', 1)
    owner.screenshot('save-policy')

    folder = worker.profile / 'jar/worlds'
    assert not list(folder.glob('auto_*.jrw'))
    for index, (key, x) in enumerate((('now', 107), ('copy', 288)), 1):
        if index > 1:
            tap(window, VK_ESCAPE)
        window.point(x, 130)
        owner.screenshot('hover-' + key)
        # Pause the command-file poller before the click so queued save
        # actions run. Dismiss the menu so F8 can resume the poller.
        def click():
            window.sync_mouse = False
            try:
                window.press_mouse(x, 130)
            finally:
                window.sync_mouse = True
            time.sleep(.2)
            window.key(VK_ESCAPE, True)
            window.key(VK_ESCAPE, False)
            time.sleep(.2)

        window.dispatch_binding(click)
        deadline = time.monotonic() + (4 if enabled else .75)
        while time.monotonic() < deadline:
            files = sorted(folder.glob('auto_*.jrw'))
            if len(files) >= index:
                break
            time.sleep(.1)
        report[key] = [f.name for f in files]
        print(key, report[key], flush=True)
        assert len(files) == (index if enabled else 0), report[key]
        if enabled:
            for file in files:
                assert [n[0] for n in decode(file)['nodes']] == [PROP]
    if enabled:
        assert any('copy1' in p for p in report['copy'])
    window.cvar('ui_jarWorldSaving', int(enabled))
    worker.validate(worker.handle)
    lab.stop(owner)
