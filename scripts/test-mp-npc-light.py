"""Compare the same patrol in shadow and light with the saber on and off."""
import copy
import json
import re
import struct

from jar_test_desktop import ensure_test_desktop
from mp_campaign_play import Party, arena, mission
from mp_local_lab import arguments
from mp_network_smoke import SECTION_MAP, send
from mp_scenario_server import scenario


def courtyard(mod, name, light):
    arena(mod, name, [('spawner', '"NPC_type" "stormtrooper"', 675, 0)])
    path = mod / 'maps' / f'{name}.bsp'
    data = path.read_bytes()
    lumps = [data[start:start+length] for start, length in struct.iter_unpack('<2i', data[8:152])]
    # Non-default grid. Zero light is a valid sample. A missing grid must
    # use the normal unlit map fallback instead of leaving the AI blind.
    lumps[0] = lumps[0].replace(b'"worldspawn"', b'"worldspawn" "gridsize" "512 512 512"')
    if light != 'absent':
        level = 4 if light == 'shadow' else 255
        lumps[15] = bytes(12) + bytes([2, level, 1]) + bytes(9) + bytes([0, 255, 255, 255, 0, 0])
        # 33 x 33 x 9 for (-8192,-8192,-128) to (8192,8192,4096).
        lumps[17] = bytes(33 * 33 * 9 * 2)
    header = bytearray(data[:8])
    at = 152
    for lump in lumps:
        header += struct.pack('<2i', at, len(lump))
        at += len(lump)
    path.write_bytes(header + b''.join(lumps))


def trial(args, mode, light, seat):
    name = 't1_sour' if mode == 'campaign' else SECTION_MAP

    def prepare(mod):
        courtyard(mod, name, light)

    if mode == 'campaign':
        match = mission(args, name, fixture=prepare, d_npcfreeze=1)
    else:
        match = scenario(args.game_data, args.build, args.results, name, prepare=prepare,
                         jar_sandbox=int(mode == 'sandbox'), d_npcfreeze=1, developer=1)
    with match as server:
        party = Party(server, 2)
        party.controller = seat
        player, other = party.clients[seat], party.clients[1-seat]
        for client in party.clients:
            send(client, 'god')
        party.pump(.3)
        send(other, 'setviewpos 3800 -800 24 180')
        send(player, 'setviewpos 80 0 24 0')
        party.pump(.8)

        def saber(on):
            def state():
                return tuple(map(int, player[2].request('campaignstats').split()[1:3]))
            if state() != (3, 0 if on else 2):
                party.hold('holster 675 0 60', .085)
                party.pump(.55)
            assert state() == (3, 0 if on else 2), state()

        def targets(wait=False):
            values = []
            # A guard scanning away from the player can enter the
            # 4.5 to 8.5 second suspicion phase before challenging.
            for _ in range(40 if wait else 5):
                party.pump(.24)
                active = re.findall(r'NPC \d+ target (-?\d+)', server.command('jar_squad'))
                assert active
                values.append(max(map(int, active)))
                if wait and values[-2:] == [seat, seat]:
                    break
            return values

        saber(False)
        server.command('set d_npcfreeze 0')
        dark = targets(light != 'shadow')
        saber(True)
        lit = targets(True)
        result = dict(mode=mode, lighting=light, seat=seat, holstered=dark, drawn=lit)
        print(result, flush=True)
        (server.results / 'sight.json').write_text(json.dumps(result, indent=2) + '\n')
        if light == 'shadow':
            assert set(dark) == {-1}, result
        else:
            assert dark[-1] == seat, result
        assert lit[-1] == seat, result


if __name__ == '__main__':
    ensure_test_desktop()
    options = arguments()
    options.players = 4
    for game in ('campaign', 'ffa', 'sandbox'):
        for lighting in ('shadow', 'bright', 'absent'):
            case = copy.copy(options)
            case.results = options.results / f'{game}-{lighting}'
            trial(case, game, lighting, int(game != 'sandbox'))
