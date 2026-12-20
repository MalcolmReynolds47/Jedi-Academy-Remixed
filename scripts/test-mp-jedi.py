"""Check single-player Jedi patrol decisions from both sides of a live server."""
import copy
import json
import re

from jar_test_desktop import ensure_test_desktop
from mp_campaign_play import Party, arena, mission
from mp_local_lab import arguments
from mp_network_smoke import SECTION_MAP, send
from mp_scenario_server import scenario


def challenge(args, mode, seat, wall):
    name = 'academy1' if mode == 'campaign' else SECTION_MAP

    def setup(mod):
        # This measures one sentry. Keep a co-op reinforcement from
        # noticing the second player before the sentry does.
        actor = '"NPC_type" "reborn_new" "NPC_targetname" "patrol_sentry"'
        arena(mod, name, [('spawner', actor, 950, 0)], wall=wall)

    if mode == 'campaign':
        match = mission(args, name, fixture=setup, d_npcfreeze=1)
    else:
        match = scenario(args.game_data, args.build, args.results, name, prepare=setup,
                         jar_sandbox=int(mode == 'sandbox'), d_npcfreeze=1, developer=1)
    with match as server:
        party = Party(server, 2)
        near, other = party.clients[seat], party.clients[1 - seat]
        for client in party.clients:
            send(client, 'god')
        party.pump(.25)
        send(near, 'setviewpos 520 0 25 0')
        # The solid brush occupies x=1024..1072. A hidden player is
        # inside the immediate attack range, in the same visible cluster.
        send(other, 'setviewpos 1115 0 25 180' if wall else 'setviewpos 300 300 25 0')
        party.pump(.5)
        server.command('set d_npcfreeze 0')

        def targets(count):
            result = []
            for _ in range(count):
                party.pump(.2)
                status = server.command('jar_squad')
                target, = re.findall(r'NPC \d+ target (-?\d+)', status)
                result.append(int(target))
            return result

        # Both seats should get the same warning. Closing within 220
        # units triggers combat. In the open, put BOTH clients in range.
        warning = targets(10)
        server.command('set d_npcfreeze 1')
        send(near, 'setviewpos 760 0 25 0' if wall else 'setviewpos 815 0 25 0')
        if not wall:
            send(other, 'setviewpos 780 100 25 0')
        party.pump(.5)
        server.command('set d_npcfreeze 0')
        close = targets(5)
        record = dict(mode=mode, seat=seat, wall=wall, warning=warning, close=close)
        (server.results/'targets.json').write_text(json.dumps(record, indent=2) + '\n')
        print(record, flush=True)
        assert set(warning) == {-1}, record
        assert set(close) <= {-1, seat} and close[-3:] == [seat] * 3, record


if __name__ == '__main__':
    ensure_test_desktop()
    options = arguments()
    options.players = 4
    for game in ('campaign', 'sandbox', 'ffa'):
        for blocked in (False, True):
            for player in (0, 1):
                trial = copy.copy(options)
                trial.results = options.results / f'{game}-{int(blocked)}-{player}'
                challenge(trial, game, player, blocked)
