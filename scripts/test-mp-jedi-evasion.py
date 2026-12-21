"""Check displacement from staff spins and rolling saber attacks."""
import copy
import math
import re
import time

from jar_test_desktop import ensure_test_desktop
from mp_arsenal_smoke import frame
from mp_campaign_play import Party, arena, mission
from mp_local_lab import arguments
from mp_network_smoke import SECTION_MAP, send
from mp_scenario_server import scenario


def evade(args, mode, tick, spin):
    name = 'hoth3' if mode == 'campaign' else SECTION_MAP

    def setup(mod):
        fields = '"NPC_type" "RebornMaster" "NPC_targetname" "duelist" "spawnflags" "1"'
        arena(mod, name, [('spawner', fields, 965, 0)])

    settings = dict(d_npcfreeze=1, g_npcspskill=2, sv_fps=tick)
    if mode == 'campaign':
        test = mission(args, name, fixture=setup, **settings)
    else:
        test = scenario(args.game_data, args.build, args.results, name, prepare=setup,
                        jar_sandbox=int(mode == 'sandbox'), developer=1, **settings)
    with test as server:
        hilt = 'dual_1' if spin else 'single_1'
        party = Party(server, 2, appearances={1: ('kyle/default', hilt, '4')})
        host, guest = party.clients
        party.controller = 1
        for client in party.clients:
            send(client, 'god')
        send(host, 'setviewpos 2400 400 25 180')
        send(guest, 'setviewpos 870 0 25 0' if spin else 'setviewpos 630 0 25 0')
        party.pump(.75)
        server.command('set g_saberDamageScale .025')
        server.command('set d_JediAI 1')
        server.command('set d_npcfreeze 0')
        start = int(party.latest[1][1])
        deadline = time.monotonic() + 55
        attempt = -1
        observed = []
        count = 0
        best = 0
        while time.monotonic() < deadline:
            party.pump(.04)
            clock = int(party.latest[1][1]) - start
            actors = [row for row in frame(guest)[2] if row[0] == 'npc']
            if not actors:
                continue
            actor, = actors
            x, y, z = map(float, actor[5:8])
            guest_pos = list(map(float, party.latest[1][19].split(',')[:3]))
            dx, dy = x-guest_pos[0], y-guest_pos[1]
            distance = math.hypot(dx, dy)
            cycle, phase = divmod(clock, 2600 if spin else 3450)
            if cycle != attempt:
                attempt = cycle
                dest = round(x) - (95 if spin else 255), round(y)
                away = list(map(float, party.latest[0][19].split(',')[:2]))
                if math.dist(away, dest) > 120 and (not spin or distance > 160):
                    send(guest, f'setviewpos {dest[0]} {dest[1]} 25 0')
            if spin:
                attack = 430 <= phase < 1550
                advance, duck = attack or distance > 115, phase < 1450
            else:
                attack = 670 <= phase < 1800
                advance, duck = phase < 1180, 490 <= phase < 1150
            party.command = (f'gunshot 3 {int(attack)} {x} {y} {z+25} '
                             f'{127 if advance else 0} 0 {-127 if duck else 0}')

            log = party.log()
            decisions = re.findall(r'Jedi evasion \d+ (spin retreat|roll jump|roll sidestep)', log)
            if len(decisions) > count and distance:
                count = len(decisions)
                observed.append((clock, decisions[-1], x, y, z, dx/distance, dy/distance))
            for when, move, x0, y0, z0, ux, uy in observed:
                if clock - when > 900 or move.startswith('spin') != spin:
                    continue
                if move == 'spin retreat':
                    gain = (x-x0)*ux + (y-y0)*uy
                elif move == 'roll jump':
                    gain = z-z0
                else:
                    gain = abs((y-y0)*ux - (x-x0)*uy)
                best = max(best, gain)
                if gain >= 40:
                    print(mode, tick, move, round(gain, 1), 'units in', clock-when, 'ms', flush=True)
                    return
        raise AssertionError((mode, observed[-5:], best))


if __name__ == '__main__':
    ensure_test_desktop()
    options = arguments()
    options.players = 4
    for game, rate, staff in (('sandbox', 40, True), ('ffa', 60, False), ('campaign', 40, False)):
        trial = copy.copy(options)
        trial.results = options.results / game
        evade(trial, game, rate, staff)
