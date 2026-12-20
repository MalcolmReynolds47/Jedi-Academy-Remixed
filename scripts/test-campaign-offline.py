"""Check saved co-op gear after a party member disconnects."""
import argparse
from importlib import import_module
import json
from pathlib import Path
import shutil
import subprocess
import time

from jar_test_desktop import ensure_test_desktop
from mp_network_smoke import send
from mp_scenario_server import scenario

kits = import_module('test-campaign-kit-return')


def pack(client):
    return list(map(int, client[2].request('campaignpack').split()[1:]))


def start(args, folder, mission, records=None, slot=0, fresh=False):
    def prepare(mod):
        for src in args.package.glob('*.pk3'):
            try:
                (mod / src.name).hardlink_to(src.resolve())
            except OSError:
                shutil.copyfile(src, mod / src.name)
        campaign = mod / 'campaign'
        campaign.mkdir()
        if records is not None:
            for name, data in records.items():
                (campaign / name).write_bytes(data)
        elif not fresh:
            writer = args.build / 'jar_mp_campaign_save_tests.exe'
            data = subprocess.check_output([str(writer.resolve()), '--mission', mission], text=True)
            expected = {'campaign/slot-0-a-commit.dat', 'campaign/slot-0-a.dat', 'campaign/slot-0.txt'}
            for line in data.splitlines():
                file, blob = line.split()
                expected.remove(file)
                (mod / file).write_bytes(bytes.fromhex(blob))
            assert not expected

    # Use developer movement only to reach the first encounter. Every
    # restart and the separate new campaign run on ordinary servers.
    return scenario(args.game_data, args.build, args.results / folder, mission, prepare=prepare,
                    cheats=records is None and not fresh, sv_zombietime=1, jar_sandbox=0, jar_campaign=1,
                    jar_campaignHost=0, jar_campaignParty='fresh' if fresh else 'test',
                    jar_campaignLoad=int(not fresh), jar_campaignSlot=slot)


def join(party, label, profile, alternate=False):
    # The test clients share their display name. A returning client
    # deliberately requests another hilt and model with the same profile.
    settings = [
        ['jedi_hm/default', 'single_1', '#3366AA'],
        ['jedi_tf/default', 'single_4', '#BC7153'],
        ['jedi_rm/default', 'single_2', '#55AACC'],
        ['jedi_zf/default', 'single_3', '#CCAACC'],
    ]
    return party.join(label, [*settings[3 if alternate else profile-1], str(profile)])


def intro(p, owner):
    p.wait(lambda: 'Campaign scene active' in p.log())
    send(owner, 'campaign jar_campaign_skip')
    p.wait(lambda: 'Campaign scene idle' in p.log(), 90)
    p.advance(.6)


def earn(p, guest):
    # Reach the encounter and engage the Trandoshan using normal input.
    guest[2].request('arsenal')
    send(guest, 'setviewpos 9585 -1744 77 180')
    p.advance(1.4)
    send(guest, 'setviewpos 9256 -1565 52 90')
    p.advance(.35)
    deadline = time.monotonic() + 12
    while time.monotonic() < deadline and kits.stats(guest)[4] == 0:
        actors = (row.split(',') for row in guest[2].request('arsenal').split()[3].split(';'))
        targets = [row for row in actors if row[0] == 'npc' and row[9] == '48' and float(row[5]) > 9000]
        if not targets:
            p.advance(.15)
            continue
        x, y, z = map(float, targets[0][5:8])
        end = time.monotonic() + .22
        p.wait(lambda: time.monotonic() > end, 3, guest, f'gunshot 5 1 {x} {y} {z+11}')
    assert kits.stats(guest)[4] > 0 and pack(guest)[0] < 300
    assert 'by MOD_BLASTER' in p.log() and 'Campaign failed' not in p.log()
    send(guest, 'setviewpos 9080 -4848 48 90')
    p.advance(.5)
    p.wait(lambda: kits.stats(guest)[0] == 3, 6, guest, 'gunshot 3 0 100 100 100')
    p.advance(.55)
    kits.act(p, guest, 'holster', lambda s: s[1] == 0)
    p.advance(.6)
    kits.act(p, guest, 'forcespeed', lambda s: s[3] < 80)
    return kits.stats(guest), pack(guest)


def save_reload(p, owner, slot, count, leader=0):
    send(owner, f'campaign jar_campaign_save {slot}')
    p.wait(lambda: f'Campaign checkpoint saved {slot}' in p.log())
    send(owner, f'campaign jar_campaign_load {slot}')
    event = f'Campaign checkpoint restored {slot}, {count} returning, {count} players, leader {leader}'
    p.wait(lambda: event in p.log())
    p.advance(.4)


def check(p, guest, stats, stock, active_peer=None):
    p.advance(.35)
    current = kits.stats(guest)
    assert current[:3] == stats[:3] and current[4] == stats[4], (stats, current)
    # Force begins recharging on the very first live frame.
    assert stats[3] <= current[3] < 90, (stats, current)
    assert pack(guest) == stock, (stock, pack(guest))
    for observer in p.members.values():
        assert kits.look(observer, guest[3]['slot']) == ['jedi_tf/default', 'single_4', '#BC7153', 'f']
        if observer is not guest:
            holster = 0 if observer is active_peer else 2
            assert kits.stats(observer)[:5] == [3, holster, 2, 100, 0]
    return current


def exercise(args):
    with start(args, 'save', 't1_sour') as server:
        p = kits.Party(server)
        owner = join(p, 'Owner', 1)
        guest = join(p, 'Guest', 2)
        intro(p, owner)
        stats, stock = earn(p, guest)
        p.leave(guest)
        p.wait(lambda: 'ClientDisconnect: 1' in p.log())
        p.advance(1.5)
        peer = join(p, 'Other', 3)
        p.advance(.4)
        assert peer[3]['slot'] == guest[3]['slot'] == 1
        assert kits.stats(peer)[:5] == [3, 2, 2, 100, 0] and pack(peer)[0] == 300
        assert kits.look(owner, 1)[:3] == ['jedi_rm/default', 'single_2', '#55AACC']
        # Have the replacement inherit the protagonist's role. The owner
        # will substitute for that missing lead on the cold restart below.
        p.leave(owner)
        p.wait(lambda: 'Campaign protagonist handoff 0 to 1' in p.log())
        p.advance(1.5)
        owner = join(p, 'RejoinedOwner', 1)
        p.advance(.6)
        assert owner[3]['slot'] == 0
        kits.act(p, peer, 'holster', lambda s: s[1] == 0)
        # Leave the guest offline through two consecutive saves.
        save_reload(p, owner, 3, 2, leader=1)
        records = {f.name: f.read_bytes() for f in (server.mod/'campaign').glob('slot-3*')}
        save_reload(p, owner, 4, 2, leader=1)
        member = join(p, 'Returned', 2, alternate=True)
        assert member[3]['slot'] == 2
        late = check(p, member, stats, stock, active_peer=peer)
        assert p.log().count('"Pilot^7"') >= 4
        # All three now have active bodies. Saving again must not retain a
        # stale second copy of the returning guest's personal state.
        save_reload(p, owner, 5, 3, leader=1)
        active = check(p, member, stats, stock, active_peer=peer)
        return records, dict(earned=stats, inventory=stock, late=late, all_present=active)


def resume(args, records, result):
    with start(args, 'resume', 't1_sour', records=records, slot=3) as server:
        p = kits.Party(server)
        owner = join(p, 'Owner', 1)
        guest = join(p, 'Guest', 2, alternate=True)
        # Of the two players already here when the saved world resumes,
        # only the organizer had an active body at the checkpoint.
        event = 'Campaign checkpoint restored 3, 1 returning, 2 players, leader 0'
        p.wait(lambda: event in p.log())
        result['early'] = check(p, guest, result['earned'], result['inventory'])
        peer = join(p, 'Other', 3, alternate=True)
        p.advance(.4)
        assert kits.look(peer, 2)[:3] == ['jedi_rm/default', 'single_2', '#55AACC']
        assert kits.stats(peer)[:5] == [3, 0, 2, 100, 0] and pack(peer)[0] == 300
        # A downed member is never an eligible saved body. Leaving while
        # down must not replay the guest's previous live state.
        guest[2].request('watchlife')
        send(guest, 'kill')
        p.wait(lambda: 'Campaign down player 1' in p.log())
        send(owner, 'campaign jar_campaign_save 4')
        p.wait(lambda: 'Campaign manual save 4 blocked while player 1 is down.' in p.log())
        p.advance(.15)
        assert pack(guest)[3] <= 0 and not list((server.mod/'campaign').glob('slot-4*'))
        p.leave(guest)
        p.wait(lambda: 'ClientDisconnect: 1' in p.log())
        p.advance(1.5)
        save_reload(p, owner, 4, 2)
        again = join(p, 'Again', 2)
        p.advance(.4)
        assert kits.stats(again)[:5] == [3, 2, 2, 100, 0]
        assert pack(again)[3] > 0 and pack(again)[:3] == result['inventory'][:3]
        result['after_death'] = kits.stats(again)


def fresh(args, result):
    with start(args, 'new', 'yavin1', fresh=True) as server:
        p = kits.Party(server)
        owner = join(p, 'Owner', 1)
        guest = join(p, 'Guest', 2, alternate=True)
        p.advance(.4)
        assert kits.stats(guest)[:5] == [3, 2, 2, 100, 0]
        assert pack(guest) == [0, 0, 0, 100, 100, 8, 0]
        assert kits.look(owner, 1)[:3] == ['jedi_zf/default', 'single_3', '#CCAACC']
        result['new_party'] = kits.stats(guest)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('game-data', 'package', 'build', 'results'):
        parser.add_argument('--' + name, type=Path, required=True)
    args = parser.parse_args()
    args.results.mkdir(parents=True)
    records, result = exercise(args)
    resume(args, records, result)
    fresh(args, result)
    report = json.dumps(result, indent=2)
    (args.results / 'offline.json').write_text(report + '\n', encoding='utf8')
    print('PASS', json.dumps(result))


if __name__ == '__main__':
    ensure_test_desktop()
    main()
