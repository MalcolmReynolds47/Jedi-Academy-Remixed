"""Exercise native campaign joins and mid-scene saves with retail maps and real snapshots."""
import argparse
import csv
import json
import re
import select
import subprocess
import stat
import time
from pathlib import Path

from jar_test_desktop import ensure_test_desktop
from mp_network_smoke import OOB, send
from mp_scenario_server import scenario

ROOT = Path(__file__).resolve().parents[1]


def exercise(args, name, size):
    result = args.results / f'{size}p-{name}'

    def prepare(mod):
        for source in args.package.glob('*.pk3'):
            target = mod / source.name
            try:
                target.hardlink_to(source.resolve())
            except OSError:
                import shutil
                shutil.copyfile(source, target)

        if name == 'yavin1':
            return
        # Use a fresh journal created with the production progression and
        # save writer. The actual server still enforces its Yavin start.
        source = args.build / 'jar_mp_campaign_save_tests.exe'
        command = (['--remix', name, 'test', args.remix] if args.remix else ['--mission', name])
        records = subprocess.check_output([str(source.resolve()), *command], text=True)
        expected = {'campaign/slot-0-a-commit.dat', 'campaign/slot-0-a.dat', 'campaign/slot-0.txt'}
        (mod / 'campaign').mkdir()
        for line in records.splitlines():
            item, data = line.split()
            expected.remove(item)
            (mod / item).write_bytes(bytes.fromhex(data))
        assert not expected

    # A restored mission must keep its own rules even if an administrator
    # has selected another seed for the next new party.
    settings = {}
    if args.remix:
        settings['jar_campaignRandom'] = args.remix if name == 'yavin1' else '1:17:0'
    with scenario(args.game_data, args.build, result, name, prepare=prepare,
                  sv_maxclients=size, jar_sandbox=0, jar_campaign=1, jar_campaignHost=0,
                  jar_campaignParty='test', jar_campaignLoad=int(name != 'yavin1'),
                  jar_campaignSlot=0, developer=1, **settings) as server:
        path = server.mod / 'qconsole.log'
        clients, frames, live = {}, {}, {}
        transitions = []
        entering = set()
        # The worker has validated the checkpoint before sending a new
        # gamestate. Simulate an unavailable disk during client arrival.
        body = server.mod / 'campaign/slot-1-a.dat'
        deferred = body.with_suffix('.held')
        clock = time.monotonic

        def log():
            return path.read_text(encoding='utf8', errors='replace')

        def rules():
            views = [client[2].request('campaignrules').split() for client in clients.values()]
            assert all(row == views[0] for row in views), (name, views)
            tag, applied, items = views[0]
            assert tag == 'campaignrules' and applied == (args.remix or '-'), (name, applied)
            assert '1' in items and set(items) <= {'0', '1'}, (name, items)
            return items

        def pump(seconds, match=None):
            deadline = clock() + seconds
            sample = command = 0
            while clock() < deadline:
                assert server.proc.poll() is None, (name, server.proc.poll())
                if match and clock() >= sample:
                    found = re.search(match, log())
                    if found:
                        return found
                    sample = clock() + .08
                if clock() >= command:
                    for client in clients.values():
                        send(client, 'enter' if client[0] in entering else 'move 0 0 0')
                    command = clock() + .04
                for sock in select.select(list(clients), [], [], .012)[0]:
                    packet = sock.recv(65535)
                    if packet.startswith(OOB):
                        continue
                    client = clients[sock]
                    row = client[2].request('read ' + packet.hex()).split()
                    if not row:
                        continue
                    if row[0] == 'snapshot':
                        entering.discard(client[0])
                        assert int(row[2]) == client[3]['slot']
                        frames[client[0]] += 1
                        if int(row[4]) > 0:
                            live[client[0]] += 1
                    elif row[0] == 'gamestate':
                        assert row[1] == ('yavin1b' if args.test_retry else name), (name, row)
                        if args.test_arrival and not transitions:
                            assert (server.mod.parent / '.jar-test-runtime').is_file()
                            assert body.is_file() and not deferred.exists()
                            body.rename(deferred)
                        transitions.append(client[0])
                        entering.add(client[0])
                        send(client, 'enter')
                    elif row[0] == 'disconnect':
                        raise AssertionError(row)
            if match:
                raise AssertionError((name, size, match, log()[-600:]))

        for index in range(size):
            client = server.join(f'Crew{index}')
            clients[client[1]] = client
            frames[client[0]] = live[client[0]] = 0
            pump(.25)
        host = next(iter(clients.values()))
        pump(2.2)
        assert all(live.values()), live
        initial_items = rules()
        if args.test_retry:
            # Only the test profile is touched. Make the inactive journal
            # file read-only, leaving the valid automatic save in place.
            saved = server.mod / 'campaign/slot-0-a.dat'
            current = saved.read_bytes()
            marker = server.mod / 'campaign/slot-0-b.dat'
            marker.touch(exist_ok=False)
            marker.chmod(stat.S_IREAD)
            try:
                # The movie and the in-engine introduction are separate.
                # Space requests by simulated time so loading the second
                # scene cannot queue every skip on the same server frame.
                for _ in range(5):
                    start = frames[host[0]]
                    for voter in list(clients.values())[:(len(clients)+1)//2]:
                        send(voter, 'campaign jar_campaign_skip')
                    deadline = clock() + 12
                    while frames[host[0]] - start < 28 and clock() < deadline:
                        pump(.1)
                        if 'Campaign travel held' in log():
                            break
                    if 'Campaign travel held' in log():
                        break
                    assert frames[host[0]] - start >= 28, 'No live frames between attempts'
                pump(7, 'Campaign travel held')
                pump(.6)
                assert current == saved.read_bytes()
                attempts = log().count('Campaign travel held')
                assert attempts == 1, ('Repeated writes without player input', attempts)
            finally:
                marker.chmod(stat.S_IREAD | stat.S_IWRITE)
            pump(.8)
            status = server.command('jar_campaign_status')
            offer = re.search(r' next (\d+) gear -1 serial (\d+) ending 0', status)
            assert offer and 'Campaign travel yavin1b' not in log(), status
            send(host, f'campaign jar_campaign_choose {offer[2]} {offer[1]}')
            pump(20, 'Campaign ready yavin1b,')
            before = live.copy()
            pump(2.5)
            assert set(transitions) == set(live) and all(live[p] >= before[p] + 5 for p in live)
            rules()
            return dict(map=name, players=size, frames=frames, live=live, remix=args.remix,
                        restored='Travel held once and retried', reloads=transitions)
        if size > 1:
            send(client, 'campaign jar_campaign_save 8')
            pump(.30)
            assert not (server.mod / 'campaign/slot-8.txt').exists()
        send(host, 'campaign jar_campaign_save 1')
        saved = pump(12, rf'Campaign checkpoint saved 1, (\d+) bytes, {size} players')
        summary = (server.mod / 'campaign/slot-1.txt').read_text().split()
        assert summary[0] == name and int(summary[2]) == size and int(saved[1]) > 0, summary
        pump(1.4)
        send(host, 'campaign jar_campaign_load 1')
        restored = pump(22, rf'Campaign checkpoint restored 1, {size} returning, {size} players, leader (\d+)')
        assert int(restored[1]) == host[3]['slot'], restored[0]
        if args.test_arrival:
            assert deferred.is_file() and not body.exists()
            deferred.rename(body)
        assert sorted(transitions) == sorted(clients[c][0] for c in clients), transitions
        before = live.copy()
        pump(1.4)
        assert all(live[p] >= before[p] + 5 for p in live), (live, before)
        assert rules() == initial_items, (name, 'Item precache changed after restore')
        assert not re.search('MOD_TELEFRAG|Campaign failed|Campaign could not|Campaign checkpoint saved 8', log())
        return dict(map=name, players=size, frames=frames, live=live, remix=args.remix,
                    items=initial_items.count('1'),
                    archiveBytes=int(saved[1]), restored=restored[0], reloads=transitions)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--game-data', type=Path, required=True)
    parser.add_argument('--package', type=Path, required=True)
    parser.add_argument('--build', type=Path, required=True)
    parser.add_argument('--results', type=Path, required=True)
    parser.add_argument('--players', type=int, nargs='+', default=[1, 2, 3, 4], choices=range(1, 5))
    parser.add_argument('--maps', nargs='+')
    parser.add_argument('--remix', help='Use a saved host ruleset FLAGS:SEED:MODE for the selected maps')
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument('--test-arrival', action='store_true',
                      help='Withhold a synthetic save after verification until the party is in game')
    mode.add_argument('--test-retry', action='store_true', help='Retry a failed write at the Yavin exit')
    args = parser.parse_args()
    if args.remix is not None and not re.fullmatch(r'[1-9][0-9]{0,9}:(0|[1-9][0-9]{0,9}):[01]', args.remix):
        parser.error('Expected a canonical FLAGS:SEED:MODE value')
    if args.test_retry:
        args.maps, args.players = ['yavin1'], [2]
    with (ROOT / 'docs/JAR-campaign-audit.csv').open(encoding='utf-8-sig', newline='') as source:
        maps = [row['map'] for row in csv.DictReader(source)]
    assert len(set(maps)) == len(maps) == 34
    assert all(name in maps for name in args.maps or [])
    args.results.mkdir(parents=True)
    results = []
    for size in args.players:
        for name in args.maps or maps:
            report = exercise(args, name, size)
            results.append(report)
            (args.results / 'result.json').write_text(json.dumps(results, indent=2) + '\n')
            print(name, size, report['restored'], sum(report['frames'].values()), flush=True)


if __name__ == '__main__':
    ensure_test_desktop()
    main()
