"""Disable the two walker guns with ion fire and check the surviving mount and close shots."""
import copy
import json

from jar_test_desktop import ensure_test_desktop
from mp_arsenal_smoke import frame
from mp_campaign_play import Party, mission
from mp_local_lab import arguments
from mp_network_smoke import SECTION_MAP, section_map_data, send
from mp_scenario_server import scenario


def check(args, mode, case, seat, skill, rate, restore):
    name = 'academy1' if mode == 'campaign' else SECTION_MAP

    def setup(mod):
        entities = ['{ "classname" "info_player_start" "origin" "0 0 24" }',
                    '{ "classname" "weapon_demp2" "origin" "360 0 32" }',
                    '{ "classname" "NPC_spawner" "NPC_type" "atst" '
                    '"NPC_targetname" "sentinel" "health" "4000" "origin" "1520 0 36" "angle" "180" }']
        path = mod / 'maps' / f'{name}.bsp'
        path.parent.mkdir(parents=True)
        path.write_bytes(section_map_data(extra_entities=entities, opaque_floor=True))

    settings = dict(d_npcfreeze=1, g_npcspskill=skill, sv_fps=rate)
    if mode == 'campaign':
        match = mission(args, name, fixture=setup, **settings)
    else:
        match = scenario(args.game_data, args.build, args.results, name, prepare=setup,
                         jar_sandbox=int(mode == 'sandbox'), developer=1, **settings)
    with match as server:
        party = Party(server, 2, allow_down=True)
        guest, other = party.clients[seat], party.clients[1-seat]
        party.controller = seat
        send(other, 'notarget')
        send(other, 'setviewpos -340 250 25 180')
        send(guest, 'setviewpos 360 0 25 0')
        send(guest, 'notarget')
        party.pump(.7)
        assert frame(guest)[1] & (1 << 9)
        captures = []
        left, right = 1 << 29, 1 << 28

        def actor(client):
            row, = (r for r in frame(client)[2] if r[0] == 'npc' and int(r[9]) == 1)
            return row

        def surfaces(mask):
            values = [int(actor(c)[11]) & (left | right) for c in party.clients]
            assert values == [mask, mask], (mode, case, mask, values)

        def disable(bit):
            aim = '-37 213' if bit == left else '43 214'
            party.hold('gunshot 9 0 1480 ' + aim, .75)
            party.hold('gunshot 9 1 1480 ' + aim, .21)
            party.hold('gunshot 9 0 1480 ' + aim, .84)

        try:
            surfaces(0)
            disabled = 0
            for bit in {'left': (left,), 'right': (right,), 'both': (left, right)}[case]:
                disable(bit)
                disabled |= bit
                surfaces(disabled)
            send(guest, 'setviewpos 720 0 25 0')
            party.pump(.6)
            if restore:
                send(guest, 'notarget')
                party.pump(.2)
                send(party.clients[0], 'campaign jar_campaign_save 1')
                party.pump(8, 'Campaign checkpoint saved 1,')
                server.command('set d_npcfreeze 0')
                send(party.clients[0], 'campaign jar_campaign_load 1')
                party.pump(26, 'Campaign checkpoint restored 1, 2 returning, 2 players')
            else:
                send(guest, 'god')
                send(guest, 'notarget')
                server.command('set d_npcfreeze 0')
            seen = set()
            for step in range(380):
                party.pump(.018)
                for row in frame(guest)[2]:
                    if row[0] != 'missile' or int(row[2]) not in (11, 18) or row[8] in seen:
                        continue
                    seen.add(row[8])
                    speed = round(sum(float(s)**2 for s in row[9:12]) ** .5)
                    x, y, z = (round(float(s)) for s in row[5:8])
                    captures.append((int(row[8]), int(row[2]), speed, x, y, z))
                    assert min(abs(speed-n) for n in (600, 1300, 4000)) <= 2, captures
                if captures and captures[-1][2] > 3900:
                    break
            print(mode, 'restored' if restore else 'live', case, rate, captures, flush=True)
            assert captures and captures[-1][2] >= 3998, (mode, case, captures)
            assert captures[-1][1] == 18 and captures[-1][3] < 1520
            if case == 'both':
                assert len(captures) == 1, captures
            else:
                assert len(captures) >= 2, captures
                _, weapon, speed, x, y, z = captures[0]
                assert x < 1520 and z > 175, captures
                if case == 'left':
                    assert weapon == 11 and abs(speed - 600) <= 2 and y > 0, captures
                else:
                    assert weapon == 18 and abs(speed - 1300) <= 2 and y < 0, captures
            surfaces(disabled)
        finally:
            (server.results / 'walker.json').write_text(json.dumps(captures) + '\n')


if __name__ == '__main__':
    ensure_test_desktop()
    options = arguments()
    options.players = 4
    for mode, seat, skill, rate, restore in (('campaign', 1, 2, 40, False),
                                             ('campaign', 1, 2, 40, True),
                                             ('sandbox', 0, 0, 20, False),
                                             ('ffa', 1, 1, 60, False)):
        for case in ('left', 'right', 'both'):
            trial = copy.copy(options)
            prefix = 'restored' if restore else mode
            trial.results = options.results / f'{prefix}-{case}'
            check(trial, mode, case, seat, skill, rate, restore)
