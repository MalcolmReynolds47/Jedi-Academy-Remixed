"""Exercise the Wampa's grip, hanging counter and recovery with two clients."""
import copy
import json
import re
import time
from pathlib import Path

from jar_test_desktop import ensure_test_desktop
from mp_campaign_play import Party, arena, mission
from mp_local_lab import arguments
from mp_network_smoke import SECTION_MAP, send
from mp_scenario_server import scenario


def encounter(args, game, seat, response, rate):
    name = 't1_danger' if game == 'campaign' else SECTION_MAP

    def setup(mod):
        arena(mod, name, [('spawner', '"NPC_type" "wampa" "NPC_targetname" "test_grip" "spawnflags" "1"', 965, 0)])

    settings = dict(d_npcfreeze=1, g_npcspskill=2, sv_fps=rate)
    if game == 'campaign':
        match = mission(args, name, fixture=setup, **settings)
    else:
        match = scenario(args.game_data, args.build, args.results, name, prepare=setup,
                         jar_sandbox=int(game == 'sandbox'), developer=1, **settings)

    with match as server:
        party = Party(server, 2)
        captive = party.clients[seat]
        other = party.clients[1 - seat]
        send(other, 'setviewpos 1500 0 25 180')
        send(captive, 'setviewpos 800 0 25 0')
        send(captive, 'god')
        party.pump(.68)
        party.controller = seat
        party.hold('gunshot 3 0 965 0 50', .3)
        start = int(party.latest[seat][1])
        server.command('set d_npcfreeze 0')
        peak = 0
        history = []
        seen = set()
        reacted = None
        release = None
        deadline = time.monotonic() + 52
        while time.monotonic() < deadline and int(party.latest[seat][1]) - start < 42000:
            party.pump(.04)
            view = party.latest[seat]
            t = int(view[1]) - start
            x, y, z = map(float, view[19].split(',')[:3])
            fields = captive[2].request('arsenal').split()
            rows = [v.split(',') for v in fields[3].split(';')] if len(fields) >= 4 else []
            wampas = [r for r in rows if r[0] == 'npc' and r[9] == '55']
            actor = pose(wampas[0][12]) if wampas else 'gone'
            student = pose(captive[2].request('pose').split()[1])
            partner = pose(other[2].request('pose').split()[1])
            if not history or (actor, student) != tuple(history[-1][1:3]):
                history.append([t, actor, student, round(x), round(y), round(z)])
            seen.update((actor, student))
            assert partner not in ('BOTH_GRABBED', 'BOTH_HANG_IDLE', 'BOTH_HANG_ATTACK')
            if student == 'BOTH_HANG_IDLE':
                peak = max(peak, z)
                if reacted is None:
                    reacted = t
                    if response == 'saber':
                        party.command = 'gunshot 3 1 965 0 50'
                    elif response == 'death':
                        send(other, 'endwampa')
                    elif response == 'restore':
                        send(party.lead, 'campaign jar_campaign_save 1')
                        party.pump(6, 'Campaign checkpoint saved 1,')
                        send(party.lead, 'campaign jar_campaign_load 1')
                        party.pump(20, 'Campaign checkpoint restored 1,')
                        party.pump(.2)
                        # The server clock restarted on the restored map.
                        start = int(party.latest[seat][1]) - t
                        release = t
                    elif response == 'leave':
                        assert seat == 1
                        send(captive, 'disconnect')
                        party.clients.pop()
                        party.pump(1.1)
                        assert 'target 1 ' not in server.command('jar_squad')
                        party.pump(1)
                        assert 'ClientDisconnect: 1' in party.log()
                        break
            if student == 'BOTH_RELEASED' and release is None:
                release = t
                party.command = 'move 0 0 0'
            if release is not None and t > release + 950:
                break
        record = dict(mode=game, rate=rate, seat=seat, response=response, peak=round(peak),
                      reaction=reacted, release=release, history=history)
        (server.results / 'hand.json').write_text(json.dumps(record, indent=2) + '\n')
        assert reacted and peak > 60 and 'BOTH_HOLD_START' in seen and 'BOTH_GRABBED' in seen, history
        if response == 'saber':
            assert 'BOTH_HANG_ATTACK' in seen, history
            health = re.search(r'health (\d+)/(\d+)', server.command('jar_squad'))
            assert health and int(health[1]) < int(health[2]), history
        if response == 'idle':
            assert {'BOTH_HOLD_END', 'BOTH_HOLD_SNIFF', 'BOTH_HOLD_DROP'} <= seen, history
        if response != 'leave':
            assert release is not None and z < 42 and 'HANG' not in student, history
            if response == 'death':
                assert release - reacted < 1000, history
            party.hold('gunshot 3 0 965 0 50 -127 0 0', .45)
            px, py, _ = map(float, party.latest[seat][19].split(',')[:3])
            assert abs(x - px) + abs(y - py) > 15, (history, px, py)
        print(game, seat, rate, response, 'passed', flush=True)


def pose(number):
    return names[int(number)]


names = re.findall(r'^\s*([A-Z0-9_]+)\s*,',
                   (Path(__file__).resolve().parents[1] / 'codemp/game/anims.h').read_text()
                   .split('typedef enum', 1)[1], re.M)


if __name__ == '__main__':
    ensure_test_desktop()
    options = arguments()
    options.players = 4
    tests = (
        ('campaign', 1, 'saber', 20), ('sandbox', 0, 'saber', 40), ('ffa', 1, 'saber', 60),
        ('sandbox', 1, 'idle', 30), ('campaign', 0, 'idle', 40), ('ffa', 0, 'death', 40),
        ('campaign', 1, 'leave', 40), ('campaign', 0, 'restore', 40), ('campaign', 1, 'restore', 40),
    )
    for mode, slot, action, tick in tests:
        local = copy.copy(options)
        local.results = options.results / f'{mode}-{slot}-{action}-{tick}'
        encounter(local, mode, slot, action, tick)
