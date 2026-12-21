"""A real footfall behind a sentry can be heard only across an open lane."""
import copy
import json
import re

from jar_test_desktop import ensure_test_desktop
from mp_campaign_play import Party, arena, mission
from mp_local_lab import arguments
from mp_network_smoke import SECTION_MAP, send
from mp_scenario_server import scenario


def check(args, mode, seat, wall, rate):
    name = 'academy1' if mode == 'campaign' else SECTION_MAP

    def setup(mod):
        arena(mod, name, [('stormtrooper', '"NPC_targetname" "listening_guard"', 960, 0)], wall=wall)

    config = dict(d_npcfreeze=1, g_npcspskill=2, sv_fps=rate)
    if mode == 'campaign':
        match = mission(args, name, fixture=setup, **config)
    else:
        match = scenario(args.game_data, args.build, args.results, name, prepare=setup,
                         jar_sandbox=int(mode == 'sandbox'), developer=1, **config)
    with match as server:
        party = Party(server, 2)
        party.controller = seat
        runner, other = party.clients[seat], party.clients[1-seat]
        send(other, 'notarget')
        send(other, 'setviewpos 1400 1150 25 180')
        # Run behind the patrol, staying inside its 256-unit hearing radius.
        send(runner, 'setviewpos 1136 -205 25 90')
        party.pump(.85)

        def read():
            status = server.command('jar_squad')
            matches = re.findall(r'NPC \d+ target (-?\d+) action (\w+).*? heard (\d+)', status)
            assert len(matches) == 1, status
            target, action, heard = matches[0]
            x, y = map(float, party.latest[seat][19].split(',')[:2])
            return int(target), action, int(heard), round(x), round(y)

        server.command('set d_npcfreeze 0')
        party.pump(.28)
        before = read()
        party.hold('move 127 0 0', .68)
        party.pump(.22)
        after = read()
        print('Hearing', mode, seat, wall, rate, before, after, flush=True)
        (server.results / 'hearing.json').write_text(json.dumps([before, after]) + '\n')
        assert before[0] == -1 and before[2] == 0
        assert 1090 < after[3] < 1190 and after[4] - before[4] > 85
        if wall:
            assert after[0] == -1 and after[2] == 0
        else:
            assert after[2] > 0


if __name__ == '__main__':
    ensure_test_desktop()
    args = arguments()
    args.players = 4
    for game, seat, rate in (('campaign', 1, 40), ('sandbox', 0, 20), ('ffa', 1, 60)):
        for wall in (False, True):
            trial = copy.copy(args)
            trial.results = args.results / (game + ('-blocked' if wall else '-open'))
            check(trial, game, seat, wall, rate)
