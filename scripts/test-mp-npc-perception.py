"""Two players enter a creature's ambush radius from behind a solid wall."""
import copy
import json
import re

from jar_test_desktop import ensure_test_desktop
from mp_campaign_play import Party, arena, mission
from mp_local_lab import arguments
from mp_network_smoke import SECTION_MAP, send
from mp_scenario_server import scenario


def check(args, game, exposed):
    name = 'academy1' if game == 'campaign' else SECTION_MAP

    def setup(mod):
        arena(mod, name, [('spawner', '"NPC_type" "minemonster"', 965, 0)], wall=True)

    settings = dict(d_npcfreeze=1, g_spawnInvulnerability=0)
    if game == 'campaign':
        match = mission(args, name, fixture=setup, **settings)
    else:
        match = scenario(args.game_data, args.build, args.results, name, prepare=setup,
                         jar_sandbox=int(game == 'sandbox'), developer=1, **settings)
    with match as server:
        party = Party(server, 2)
        for seat, client in enumerate(party.clients):
            send(client, f'setviewpos 1120 {seat * 112 - 56} 25 180')
        party.pump(.8)
        assert all(1072 < float(view[19].split(',')[0]) < 1190 for view in party.latest.values())

        def armor():
            return [int(client[2].request('campaignpack').split()[5]) for client in party.clients]

        def target():
            report = server.command('jar_squad')
            entries = re.findall(r'NPC \d+ target (-?\d+) ', report)
            assert len(entries) == 1, report
            return int(entries[0])

        before = armor()
        server.command('set d_npcfreeze 0')
        party.pump(1.15)
        assert target() == -1 and armor() == before
        send(party.clients[exposed], 'setviewpos 835 0 25 0')
        party.pump(.65)
        selected = target()
        assert selected == exposed, (selected, exposed, party.latest[exposed][19])
        party.pump(2.25)
        after = armor()
        loss = [a - b for a, b in zip(before, after)]
        assert loss[exposed] >= 5 and loss[1 - exposed] == 0, (before, after)
        record = dict(mode=game, target=exposed, armor_loss=loss)
        (server.results / 'perception.json').write_text(json.dumps(record) + '\n')
        print(record, flush=True)


if __name__ == '__main__':
    ensure_test_desktop()
    options = arguments()
    options.players = 4
    for mode in ('campaign', 'sandbox', 'ffa'):
        for slot in (1, 0):
            trial = copy.copy(options)
            trial.results = options.results / f'{mode}-{slot}'
            check(trial, mode, slot)
