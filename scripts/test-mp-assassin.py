"""Compare shield charge, ion hits and contact damage on live droid actors."""
import copy
import json
import re

from jar_test_desktop import ensure_test_desktop
from mp_arsenal_smoke import frame
from mp_campaign_play import Party, mission
from mp_local_lab import arguments
from mp_network_smoke import SECTION_MAP, section_map_data, send
from mp_scenario_server import scenario


def check(args, mode, case, seat, skill, rate):
    name = 'academy1' if mode == 'campaign' else SECTION_MAP

    def setup(mod):
        entities = ['{ "classname" "info_player_start" "origin" "0 0 24" }',
                    '{ "classname" "weapon_demp2" "origin" "360 0 32" }',
                    '{ "classname" "weapon_blaster" "origin" "360 0 32" }',
                    '{ "classname" "NPC_spawner" "NPC_type" "assassin_droid" '
                    '"NPC_targetname" "sentinel" "health" "1500" "origin" "900 0 36" "angle" "180" }']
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
        send(other, 'setviewpos 1450 0 25 180')
        send(guest, 'setviewpos 360 0 25 0')
        send(guest, 'notarget')
        party.pump(.7)
        records = []

        def sample():
            state = party.latest[seat]
            armor, shocked = map(int, guest[2].request('shock').split()[1:3])
            actor, = [r for r in frame(guest)[2] if r[0] == 'npc' and r[9] == '56']
            x, y, z = map(float, state[19].split(',')[:3])
            guard = bool(int(actor[10]) & 4096)
            assert int(other[2].request('shock').split()[2]) <= int(state[1])
            row = [int(state[1]), int(state[4]), armor, shocked, guard, round(x), round(float(actor[5]))]
            records.append(row)
            return row

        def health():
            status = server.command('jar_squad')
            return int(re.search(r'health (\d+)/\d+ ', status)[1])

        try:
            start = sample()
            initial = health()
            server.command('set d_npcfreeze 0')
            party.pump(.35)
            before = sample()
            assert before[4], before
            if case == 'ion':
                assert frame(guest)[1] & (1 << 9)
                party.hold('gunshot 5 0 900 0 36', .7)
                party.hold('gunshot 5 1 900 0 36', .32)
                party.hold('gunshot 5 0 900 0 36', .6)
                assert sample()[4] and health() == initial
                party.hold('gunshot 9 0 900 0 36', .8)
                party.hold('gunshot 9 1 900 0 36', .18)
                party.hold('gunshot 9 0 900 0 36', .64)
                exposed = sample()
                hit = health()
                assert not exposed[4] and 0 < hit < initial, (exposed, hit, initial)
                for _ in range(88):
                    party.pump(.22)
                    if sample()[4]:
                        break
                restored = records[-1]
                assert restored[4] and 8000 < restored[0] - exposed[0] < 19000, restored
                print(mode, case, initial, hit, restored[0] - exposed[0], flush=True)
            else:
                send(guest, f'setviewpos {before[6]-115} 0 25 0')
                party.pump(.5)
                send(guest, 'notarget')
                for _ in range(46):
                    party.pump(.04)
                    now = sample()
                    if now[3] > now[0]:
                        break
                delta = sum(before[1:3]) - sum(now[1:3])
                assert now[4] and 800 <= now[3]-now[0] <= 1050, (before, now)
                assert delta >= (1+skill)*5, (before, now)
                print(mode, case, rate, skill, delta, now[3]-now[0], flush=True)
        finally:
            (server.results / 'shield.json').write_text(json.dumps(records) + '\n')


if __name__ == '__main__':
    ensure_test_desktop()
    options = arguments()
    options.players = 4
    for mode, seat, skill, rate in (('campaign', 1, 2, 40), ('sandbox', 0, 0, 20), ('ffa', 1, 1, 60)):
        for case in ('touch', 'ion'):
            trial = copy.copy(options)
            trial.results = options.results / f'{mode}-{case}'
            check(trial, mode, case, seat, skill, rate)
