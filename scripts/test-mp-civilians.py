"""Check civilian fear and optional wounded infantry surrender on two clients."""

import copy
import json

from jar_test_desktop import ensure_test_desktop
from mp_arsenal_smoke import frame
from mp_campaign_play import Party, arena, mission
from mp_local_lab import arguments
from mp_network_smoke import SECTION_MAP, send
from mp_scenario_server import scenario


def threat(options, game, seat, kind, state):
    armed = kind in ('imperial', 'stormtrooper')
    name = 'kor2' if game == 'campaign' else SECTION_MAP

    def prepare(mod):
        keys = f'"NPC_type" "{kind}" "NPC_targetname" "test_civilian" "health" "{30 if armed else 250}"'
        arena(mod, name, [('spawner', keys, 870, 0)], wall=state == 'wall')

    if game == 'campaign':
        match = mission(options, name, fixture=prepare, d_npcfreeze=1)
    else:
        match = scenario(options.game_data, options.build, options.results, name, prepare=prepare,
                         jar_sandbox=int(game == 'sandbox'), d_npcfreeze=1, developer=1)
    with match as server:
        if state == 'enabled':
            server.command('set g_AIsurrender 1')
        party = Party(server, 2)
        for client in party.clients:
            send(client, 'god')

        party.pump(.5)
        place = '1240 0 25 180' if state == 'wall' else '672 0 25 0'
        if armed:
            # Beyond the close-range pain exception in the original AI.
            place = '410 0 25 0'
        send(party.clients[seat], 'setviewpos ' + place)
        send(party.clients[1 - seat], 'setviewpos 400 -300 25 0')
        party.controller = seat
        party.pump(1.5)
        send(party.clients[1 - seat], 'notarget')
        aim = 'gunshot 4 0 870 0 30'
        away = 'gunshot 4 0 0 500 40'
        sight = away if state == 'away' else aim
        party.hold(sight, .95)
        assert frame(party.clients[seat])[0] == 4
        server.command('set d_npcfreeze 0')
        if armed:
            party.hold('gunshot 4 1 870 0 28', .18)
        start = int(party.latest[seat][1])
        history = [[], []]
        duration = 11000 if state == 'direct' else 2500
        while (elapsed := int(party.latest[seat][1]) - start) < duration:
            party.hold(sight if elapsed < 2000 else away, .055)
            for slot, client in enumerate(party.clients):
                actors = [row for row in frame(client)[2] if row[0] == 'npc']
                if actors:
                    row, = actors
                    history[slot].append([elapsed, float(row[5]), *map(int, row[12:14]), int(row[2])])

        (server.results / 'civilian.json').write_text(json.dumps(history) + '\n')
        for samples in history:
            assert len(samples) > 18
            if kind == 'jawa':
                held = [t for t, x, legs, torso, weapon in samples if legs == torso == 1377]
            else:
                held = [t for t, x, legs, torso, weapon in samples if torso == 1409]
            distance = max(x - 870 for t, x, legs, torso, weapon in samples)
            print(game, seat, kind, state, len(held), distance, flush=True)
            if state == 'enabled':
                assert held and len(held) > 15 and not samples[-1][4]
            elif state == 'default':
                assert not held and all(row[4] for row in samples)
            elif state == 'direct':
                assert held and min(held) < 500 and max(held) - min(held) > 1800
                if kind == 'jawa':
                    assert any(legs == torso == 1378 for t, x, legs, torso, weapon in samples)
                assert distance > 80
            else:
                assert not held


if __name__ == '__main__':
    ensure_test_desktop()
    args = arguments()
    args.players = 4
    for mode in ('campaign', 'sandbox', 'ffa'):
        for npc in ('imperial', 'stormtrooper', 'jawa', 'ugnaught'):
            situations = ('direct', 'wall', 'away') if npc in ('jawa', 'ugnaught') else ('default', 'enabled')
            for situation in situations:
                trial = copy.copy(args)
                trial.results = args.results / f'{mode}-{npc}-{situation}'
                threat(trial, mode, int(mode != 'sandbox'), npc, situation)
