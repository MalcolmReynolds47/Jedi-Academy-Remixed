"""Check the advertised co-op settings on two native UDP connections."""
import argparse
import json
from pathlib import Path
import shutil

from jar_test_desktop import ensure_test_desktop, require_private_desktop
from mp_campaign_play import Party, arena, mission
from mp_network_smoke import send
from mp_scenario_server import scenario


def inspect(party, expected, campaign=True):
    version = 'JA:R-coop-1.484' if campaign else 'basejka-1'
    for client in party.clients:
        assert client[2].request('gameversion').split() == ['gameversion', version]
    rows = [client[2].request('campaignrules').split() for client in party.clients]
    for tag, rules, items in rows:
        assert tag == 'campaignrules' and rules == (expected or '-'), rows
        assert items and '1' in items and set(items) <= set('01'), items
    assert rows[0] == rows[-1], rows
    return rows[0][2]


def late_join(server, expected, campaign=True):
    p = Party(server, 1)
    items = inspect(p, expected, campaign)
    # This is the administrator's next launch preference. Mutating it after
    # spawn must not change either the active game or the guest's gamestate.
    server.command('set jar_campaignRandom 1:999:0')
    guest = server.join('Guest')
    guest[2].request('watchlife')
    guest[2].request('arsenal')
    p.clients.append(guest)
    p.frames.append(0)
    p.pump(.7)
    assert min(p.frames) > 0
    assert inspect(p, expected, campaign) == items
    return p


def restart_map(party, rules):
    # An operator can change the next launch preference without reloading
    # this party. Exercise both restart paths, then a genuinely new game.
    server = party.server
    for change in (False, True):
        if change:
            server.command('set sv_maxclients 3')
        before = party.frames.copy()
        server.command('map_restart 0')
        party.pump(3)
        assert all(a > b for a, b in zip(party.frames, before)), (before, party.frames)
        inspect(party, rules)
    guest = server.join('Late')
    guest[2].request('watchlife')
    guest[2].request('arsenal')
    party.clients.append(guest)
    party.frames.append(0)
    party.pump(1)
    assert party.frames[-1] > 0
    inspect(party, rules)
    before = party.frames.copy()
    server.command('map yavin1')
    party.pump(3)
    assert all(a > b for a, b in zip(party.frames, before)), (before, party.frames)
    inspect(party, '1:999:0')


def start(args, campaign, rules):
    name = 'yavin1' if campaign else 'mp/ffa3'

    def prepare(mod):
        for source in args.package.glob('*.pk3'):
            try:
                (mod / source.name).hardlink_to(source.resolve())
            except OSError:
                shutil.copyfile(source, mod / source.name)

    with scenario(args.game_data, args.build, args.results, name, prepare=prepare, cheats=False,
                  sv_maxclients=2, jar_sandbox=0, jar_campaign=int(campaign), jar_campaignHost=0,
                  jar_campaignParty='test', jar_campaignLoad=0, jar_campaignRandom=rules or '0',
                  developer=1) as server:
        p = late_join(server, rules if campaign else None, campaign)
        if campaign:
            restart_map(p, rules)
        return dict(rules=rules if campaign else None, snapshots=p.frames)


def replay(args, rules):
    name = 't1_rail'
    # Deliberately conflict with the loaded slot. Even a legacy slot on a
    # server previously running a remix must resume as an ordinary game.
    with mission(args, name, fixture=lambda mod: arena(mod, name, []), remix=rules,
                 jar_campaignRandom='7:97:0') as server:
        p = late_join(server, rules)
        items = inspect(p, rules)
        campaign = server.mod / 'campaign'
        for command in ('random 7 54 1', 'save 2', 'restart', 'load 0'):
            send(p.clients[1], 'campaign jar_campaign_' + command)
            p.pump(.35)
        assert not list(campaign.glob('slot-2*'))
        assert 'Campaign restarting' not in p.log() and 'Campaign checkpoint loading' not in p.log()
        assert inspect(p, rules) == items
        for slot in (2, 3):
            p.offset += len(p.log())
            send(p.lead, f'campaign jar_campaign_save {slot}')
            p.pump(10, f'Campaign checkpoint saved {slot}')
            p.pump(.25)
            send(p.lead, f'campaign jar_campaign_load {slot}')
            p.pump(25, f'Campaign checkpoint restored {slot}, 2 returning, 2 players')
            p.pump(1.25)
            assert inspect(p, rules) == items
        manual = {f: f.read_bytes() for f in campaign.glob('slot-[23]*')}
        assert len(manual) == 8
        p.offset += len(p.log())
        send(p.lead, 'campaign jar_campaign_restart')
        p.pump(10, 'Campaign restarting t1_rail from mission entry')
        p.pump(25, 'Campaign ready t1_rail')
        previous = p.frames.copy()
        p.pump(3)
        assert all(a > b for a, b in zip(p.frames, previous))
        assert inspect(p, rules) == items
        assert all(f.read_bytes() == data for f, data in manual.items())
        return dict(rules=rules, snapshots=p.frames, saves=2, loads=2, manualFiles=len(manual))


def main():
    require_private_desktop()
    if not __debug__:
        raise RuntimeError('Assertions required')
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('game-data', 'build', 'package', 'results'):
        parser.add_argument('--'+name, type=Path, required=True)
    cases = ('new', 'default', 'pvp', 'resume', 'legacy')
    parser.add_argument('--case', nargs='+', choices=cases, default=cases)
    args = parser.parse_args()
    args.players = 2
    output = {}
    root = args.results
    root.mkdir(parents=True)
    for case in args.case:
        args.results = root / case
        if case in ('resume', 'legacy'):
            result = replay(args, '255:2147483647:1' if case == 'resume' else None)
        else:
            result = start(args, case != 'pvp', None if case == 'default' else '31:16777217:0')
        output[case] = result
        (root / 'results.json').write_text(json.dumps(output, indent=2)+'\n', encoding='utf-8')
        print(case, result, flush=True)


if __name__ == '__main__':
    ensure_test_desktop()
    main()
