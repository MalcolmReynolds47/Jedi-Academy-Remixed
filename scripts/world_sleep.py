"""Check that manager-local ownership survives verified worker hibernation only."""
import re
import shutil
import time

import jar_test_desktop as desktop
from mp_local_lab import check_status
from mp_world_smoke import decode
from world_return import Worker, PROP, configure, create, signal, snapshot, travel, undo


def sleep_return(lab, report, args):
    desktop.require_private_desktop()

    def register(player):
        report['pids'].append(player.process.pid)
        return player

    def inspect(worker):
        report['workers'].append(worker.pid)
        if worker.manager not in report['managers']:
            report['managers'].append(worker.manager)
        return worker

    def record(key, value):
        report[key] = value
        print(key, value, flush=True)
        return value

    level = 'gm_flatgrass'

    def place(player, x):
        player.do(f'setviewpos {x} -1100 48 90')
        time.sleep(.6)
        return create(player)

    def select_prop(player, x, allowed=True):
        player.do(f'setviewpos {x} -1100 48 90')
        time.sleep(.6)
        start = len(player.text())
        signal(player, f'cmd jar_select ray_{x}_-945_24_0_1_0', ' : jarselection ')
        time.sleep(.35)
        row = re.findall(r' : jarselection ([^\r\n]+)', player.text()[start:])[-1].split()
        if allowed:
            assert int(row[5]) == PROP, row
        else:
            assert row[0] == '-1', row
        return row

    def edit_prop(player, row, operation):
        start = len(player.text())
        player.do(f'cmd jar_property {operation} {row[3]}')
        time.sleep(.6)
        outcome = re.findall(r' : jarselection ([^\r\n]+)', player.text()[start:])[-1].split()
        assert int(outcome[5]) == PROP, outcome
        player.do('cmd jar_select close')
        return float(outcome[9])

    def sleep(worker):
        marker = f'jar_world_info 2 {level} {lab.port + 1} sleeping'
        deadline = time.monotonic() + 40
        while time.monotonic() < deadline:
            start = len(owner.text())
            owner.do('cmd jar_world_list')
            time.sleep(.5)
            if marker in owner.text()[start:]:
                break
        else:
            raise AssertionError(marker)
        assert desktop.wait_for(worker.handle, 100) == 0
        files = sorted((worker.profile / 'jar/worlds').glob('sleep_*.jrw'))
        assert files
        saved = max(files, key=lambda p: p.stat().st_mtime_ns)
        nodes = decode(saved)['nodes']
        observed = sorted(round(node[7]) for node in nodes)
        positions = report.setdefault('positions', [])
        expected = ([-512, 0, 512], [-512, 0], [0, 768])[len(positions)]
        assert observed == expected, (observed, expected)
        positions.append(observed)
        assert all(n[0] == PROP for n in nodes)
        report.setdefault('slept', []).append(len(nodes))
        print('Asleep with', len(nodes), 'saved props at', observed, flush=True)
        return saved

    def wake(player):
        seconds = travel(player, 2)
        report.setdefault('resumes_s', []).append(seconds)
        check_status(lab.port + 1, [player.name], slot=2, session=session, level=level)
        awake = inspect(Worker(lab, 2, owner, session))
        assert awake.manager == first.manager and awake.pid != second.pid
        print('Awake after', seconds, 's', flush=True)
        return awake

    settings = ('set developer 1', 'set jar_hostCheats 1', 'set jar_sharedEditing 0', 'set jar_playerTools 1',
                'set jar_mapActorEditing 0', 'set jar_worldAutoSave 120', 'set jar_worldAutoLoad 1',
                'set jar_worldIdleSeconds 8', f'set jar_cleanupDisconnect {int(args.cleanup)}')
    owner = register(lab.start(settings=settings))
    session = check_status(lab.port, [owner.name])['jar_worldSession']
    first = inspect(Worker(lab, 1, owner, session))
    guest = register(lab.client('Guest', f'connect 127.0.0.1:{lab.port}', settings=('set developer 1',)))
    defaults = snapshot(guest)
    entry = configure(guest, 2.5, 27, 0)
    signal(owner, f'cmd jar_world_create {level}', f'jar_world_offer 2 {level}', 40)
    check_status(lab.port + 1, [], slot=2, session=session, level=level)
    second = inspect(Worker(lab, 2, owner, session))
    travel(guest, 2)
    before = configure(guest, 3.75, 42, 0)
    place(guest, -512)
    travel(owner, 2)
    configure(owner, 1.75, 36, 1)
    owner_state = place(owner, 0)
    travel(owner, 1)
    assert snapshot(owner) == defaults
    baseline = record('before_sleep', place(guest, 512))
    assert baseline == dict(before, mine=2, props=3)
    if args.property:
        selected = select_prop(guest, -512)
        original_mass = record('original_mass', float(selected[9]))
        assert original_mass != 17
        assert record('edited_mass', edit_prop(guest, selected, 'mass_17')) == 17
    travel(guest, 1)
    assert snapshot(guest) == entry
    sleep(second)
    second = wake(guest)
    first_wake = record('after_sleep', snapshot(guest))
    if first_wake != baseline:
        lab.stop(owner)
        raise AssertionError((first_wake, baseline))
    # Return to this already awakened world after a refused transfer.
    if args.rollback:
        folder = lab.profiles / 'world-3' / lab.mod.name
        folder.mkdir(parents=True)
        (folder / 'autoexec.cfg').write_text('set g_password "isolated-test-decline"\n')
        signal(owner, 'cmd jar_world_create mp/ffa3', 'jar_world_offer 3 mp/ffa3', 40)
        check_status(lab.port + 2, [], slot=3, session=session)
        inspect(Worker(lab, 3, owner, session))
        record('rollback_s', travel(guest, 3, rollback=True))
        assert record('after_rollback', snapshot(guest)) == baseline
    if args.property:
        select_prop(guest, 0, allowed=False)
        guest.do('cmd jar_select close')
        selected = select_prop(guest, -512)
        assert float(selected[9]) == 17 and int(selected[6]) & 1024, selected
        assert record('restored_mass', edit_prop(guest, selected, 'property_undo')) == original_mass
    older, message = undo(guest)
    assert 'last spawned' in message and older == dict(before, mine=1, props=2), older
    record('undo_first', older)
    travel(guest, 1)
    latest = sleep(second)
    if args.fallback:
        # Withhold only this run's newest disposable revision. The
        # previous verified file is still a valid map, with other slots.
        root = lab.game.resolve()
        assert (root / '.jar-test-runtime').is_file() and root.parent == lab.results.resolve()
        assert latest.resolve().is_relative_to(root) and latest.name.startswith('sleep_')
        destination = lab.results / 'withheld.jrw'
        assert not destination.exists()
        latest.rename(destination)
        second = wake(guest)
        fallback = record('fallback', snapshot(guest))
        assert fallback == dict(defaults, props=3, settings=defaults['settings'][:5] + [0, 1])
        unchanged, message = undo(guest)
        assert 'no spawned' in message and unchanged == fallback
        guest.close()
        lab.stop(owner)
        return
    second = wake(guest)
    assert record('second_wake', snapshot(guest)) == older
    remaining, message = undo(guest)
    assert 'last spawned' in message and remaining == dict(before, mine=0, props=1)
    record('undo_second', remaining)
    # Quit in the entry world while a claim is asleep in the other one.
    place(guest, 768)
    travel(guest, 1)
    sleep(second)
    guest.close()
    check_status(lab.port, [owner.name], session=session)
    time.sleep(1.5)
    second = wake(owner)
    after_quit = record('after_quit', snapshot(owner))
    assert after_quit == dict(owner_state, props=1 if args.cleanup else 2)
    owner.do('cmd jar_world_save_now')
    time.sleep(.8)
    lab.stop(owner)
    assert desktop.wait_for(second.handle, 5000) == 0
    owner.close()

    # Give a fresh manager the exact same on-disk journals, including the
    # sleep revisions. It must never inherit a builder, even for a player
    # whose name, assigned local role and original map slot all match.
    source = second.profile / 'jar/worlds'
    lab.host = lab.game / 'Fresh'
    lab.profiles = lab.host / 'hosts' / str(lab.port)
    destination = lab.profiles / 'world-2' / lab.mod.name / 'jar/worlds'
    destination.mkdir(parents=True)
    for journal in source.glob('*.jrw'):
        shutil.copyfile(journal, destination / journal.name)
        assert journal.read_bytes() == (destination / journal.name).read_bytes()
    assert list(destination.glob('auto_*.jrw')) and list(destination.glob('sleep_*.jrw'))
    fresh = register(lab.client('Fresh', f'jar_manager_start mp/ffa3 {lab.port}', lab.port,
                                settings=(*settings, 'set name Control', 'set sv_hostname "Fresh test"')))
    new_session = check_status(lab.port, ['Control'])['jar_worldSession']
    assert new_session != session
    inspect(Worker(lab, 1, fresh, new_session))
    signal(fresh, f'cmd jar_world_create {level}', f'jar_world_offer 2 {level}', 40)
    check_status(lab.port + 1, [], slot=2, session=new_session, level=level)
    inspect(Worker(lab, 2, fresh, new_session))
    travel(fresh, 2)
    current = record('new_manager', snapshot(fresh))
    assert current == dict(defaults, props=after_quit['props'])
    unchanged, message = undo(fresh)
    assert 'no spawned' in message and unchanged == current
    lab.stop(fresh)
