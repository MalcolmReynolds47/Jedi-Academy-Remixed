"""Four real network seats, input edges and a changing cinematic electorate."""
import json
import shutil

from jar_test_desktop import ensure_test_desktop
from mp_campaign_play import Party
from mp_local_lab import arguments
from mp_network_smoke import send
from mp_scenario_server import scenario


def run(args, departure=False):
    def prepare(mod):
        for source in args.package.glob('*.pk3'):
            try:
                (mod / source.name).hardlink_to(source.resolve())
            except OSError:
                shutil.copyfile(source, mod / source.name)

    def ballots(n):
        lines = (args.results / f'Crew{n}-wire.log').read_text(errors='replace').splitlines()
        return [s.split(' ', 1)[1] for s in lines if s.startswith('jar_skipvote ')]

    with scenario(args.game_data, args.build, args.results, 'yavin1', prepare=prepare,
                  jar_sandbox=0, jar_campaign=1, jar_campaignHost=0, jar_campaignParty='test',
                  developer=1, cheats=False) as server:
        if departure:
            # Losing a nonvoter lowers the threshold immediately. Keeping
            # Use down through the cut must not skip the next scene too.
            p = Party(server, 3)
            assert all('0 3 0 0' in ballots(n) for n in range(3))
            p.controller = 1
            p.command = 'use 0 0 160'
            p.pump(.6)
            assert ballots(0)[-1] == '1 3 0 0', ballots(0)
            assert ballots(1)[-1] == '1 3 1 0'
            send(p.clients.pop(), 'disconnect')
            p.pump(2.7)
            assert '1 2 0 1' in ballots(0)
            assert '1 2 1 1' in ballots(1)
            assert ballots(1)[-1] == '0 2 0 0'
            assert ballots(0).count('1 2 0 1') == 1
            p.command = 'move 0 0 0'
            p.pump(.4)
            p.hold('use 0 0 160', .4)
            p.pump(.3)
            assert ballots(0).count('1 2 0 1') == 2, ballots(0)
            print('A single vote passed after a departure. Releasing Use rearmed the vote.')
            return
        p = Party(server, 4)
        assert all('0 4 0 0' in ballots(n) for n in range(4))
        p.controller = 3
        p.hold('use 0 0 160', .36)
        p.pump(.12)
        p.hold('use 0 0 160', .24)
        assert ballots(3).count('1 4 1 0') == 1
        assert all(ballots(n)[-1] == '1 4 0 0' for n in range(3))
        send(p.clients.pop(), 'disconnect')
        p.pump(.55)
        assert all(ballots(n)[-1] == '0 3 0 0' for n in range(3))
        p.controller = 1
        p.hold('use 0 0 160', .22)
        assert ballots(1)[-1] == '1 3 1 0'
        assert ballots(0)[-1] == '1 3 0 0'
        send(p.clients[2], 'campaign jar_campaign_skip')
        p.pump(.55)
        assert '2 3 0 1' in ballots(0)
        assert all('2 3 1 1' in ballots(n) for n in (1, 2))
        p.pump(1.8)
        assert ballots(0)[-1] == '0 3 0 0'
        # Two guests pass the new camera vote without help from the host.
        for n in (1, 2):
            p.controller = n
            p.hold('use 0 0 160', .25)
        p.pump(.35)
        assert ballots(0).count('2 3 0 1') == 2
        report = {n: ballots(n) for n in range(4)}
        (args.results / 'result.json').write_text(json.dumps(report, indent=2) + '\n')
        print(report)


if __name__ == '__main__':
    ensure_test_desktop()
    args = arguments()
    run(args)
    args.results = args.results / 'departure'
    run(args, departure=True)
