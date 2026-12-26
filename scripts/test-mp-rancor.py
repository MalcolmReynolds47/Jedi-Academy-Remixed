"""Check a Rancor's first capture and the mutant's directed breath on two clients."""
import copy
import json
import math
import re
import time
from pathlib import Path

from jar_test_desktop import ensure_test_desktop
from mp_campaign_play import Party, arena, mission
from mp_local_lab import arguments
from mp_network_smoke import SECTION_MAP, send
from mp_scenario_server import scenario

names = re.findall(r'^\s*([A-Z0-9_]+)\s*,',
                   (Path(__file__).resolve().parents[1] / 'codemp/game/anims.h').read_text()
                   .split('typedef enum', 1)[1], re.M)


def examine(args, mode, seat, kind, rate):
    campaign = mode == 'campaign'
    name = 't1_danger' if campaign else SECTION_MAP
    mutant = kind == 'breath'

    def setup(mod):
        entity = ('Monster_Rancor', '"spawnflags" "1"') if mutant else ('spawner', '"NPC_type" "rancor" "spawnflags" "1"')
        # Only players can take damage here. The test subject uses god mode
        # to reach the grab, but a restored character would have no protection.
        hazard = (220, -1000, 0, 2400, 1000, 6) if kind == 'blocked' else None
        arena(mod, name, [(entity[0], entity[1] + ' "NPC_targetname" "test_grip"', 965, 0)],
              hurt_brush=hazard, hurt_flags=6)

    settings = dict(d_npcfreeze=1, g_npcspskill=2, sv_fps=rate)
    if campaign:
        match = mission(args, name, fixture=setup, **settings)
    else:
        match = scenario(args.game_data, args.build, args.results, name, prepare=setup,
                         jar_sandbox=int(mode == 'sandbox'), developer=1, **settings)
    with match as server:
        party = Party(server, 2)
        if kind == 'blocked':
            def manual():
                return {f.name: f.read_bytes() for f in (server.mod / 'campaign').glob('slot-1*')}

            send(party.lead, 'campaign jar_campaign_save 1')
            party.pump(8, 'Campaign checkpoint saved 1,')
            previous = manual()
            assert previous
        player = party.clients[seat]
        partner = party.clients[1-seat]
        send(partner, 'notarget')
        send(partner, 'setviewpos 1500 1300 25 180')
        send(player, 'god')
        send(player, f'setviewpos {355 if mutant else 675} 0 25 0')
        party.pump(.7)
        party.controller = seat
        player[2].request('arsenal')
        start = int(party.latest[seat][1])
        server.command('set d_npcfreeze 0')
        deadline = time.monotonic() + 105
        history = []
        seen = set()
        held = False
        release = None
        directed = None
        reposition = 0
        damage = 0
        maximum = 0
        swing = None
        placed = False
        while time.monotonic() < deadline:
            party.pump(.04)
            state = party.latest[seat]
            elapsed = int(state[1]) - start
            if elapsed > 90000:
                break
            rows = player[2].request('arsenal').split()[3].split(';')
            actors = [r.split(',') for r in rows if r.startswith('npc,') and r.split(',')[9] == '54']
            if not actors:
                continue
            npc = actors[0]
            x, y, z = map(float, state[19].split(',')[:3])
            mx, my = map(float, npc[5:7])
            actor = names[int(npc[12])]
            pose = names[int(player[2].request('pose').split()[1])]
            loop = int(npc[20])
            hp = int(state[4])
            assert names[int(partner[2].request('pose').split()[1])] != 'BOTH_SWIM_IDLE1'
            if not history or [actor, pose, loop] != history[-1][1:4] or hp < history[-1][-1]:
                history.append([elapsed, actor, pose, loop, int(mx), int(my), int(x), int(y), int(z), hp])
            seen.add(actor)
            if mutant:
                assert int(npc[21]) > 100, npc
                if loop and actor == 'BOTH_ATTACK4' and directed is None:
                    directed = elapsed
                    # Place the subject on the center line of the moving spray.
                    angle = math.radians(float(npc[17]))
                    tx = mx + 610*math.cos(angle) + 14*math.sin(angle)
                    ty = my + 610*math.sin(angle) - 14*math.cos(angle)
                    send(player, f'setviewpos {tx:.0f} {ty:.0f} 25 {float(npc[17])+180:.0f}')
                    send(player, 'god')
                    initial = hp
                if directed is not None:
                    damage = initial - hp
                    if not loop:
                        break
                elif math.hypot(x-mx, y-my) < 430 and elapsed > reposition:
                    send(player, f'setviewpos {mx-660:.0f} {my:.0f} 25 0')
                    reposition = elapsed + 650
            else:
                # Move the subject into the follow-through. The middle of this
                # swing can randomly knock a stationary player away.
                if actor == 'BOTH_ATTACK2' and not held:
                    if swing is None:
                        swing = elapsed
                    if not placed and elapsed >= swing + 625:
                        send(player, f'setviewpos {mx-89:.0f} {my-106:.0f} 25 -90')
                        placed = True
                        reposition = elapsed + 1100
                else:
                    swing = None
                    placed = False
                if pose == 'BOTH_SWIM_IDLE1':
                    maximum = max(maximum, z)
                    if not held and z > 55:
                        held = True
                        if kind in ('restore', 'blocked'):
                            send(party.lead, 'campaign jar_campaign_save 1')
                            if kind == 'blocked':
                                party.pump(8, 'Campaign checkpoint declined 1, previous generation retained')
                                assert manual() == previous
                            else:
                                party.pump(8, 'Campaign checkpoint saved 1,')
                            send(party.lead, 'campaign jar_campaign_load 1')
                            party.pump(26, 'Campaign checkpoint restored 1,')
                            party.pump(.3)
                            if kind == 'blocked':
                                assert float(party.latest[seat][19].split(',')[0]) < 200
                            start = int(party.latest[seat][1]) - elapsed
                            release = elapsed
                        elif kind == 'leave':
                            assert seat == 1
                            send(player, 'disconnect')
                            party.clients.pop()
                            party.pump(1.4)
                            assert 'target 1 ' not in server.command('jar_squad')
                            assert 'ClientDisconnect: 1' in party.log()
                            break
                        elif kind == 'death':
                            send(partner, 'endgrip')
                elif held and release is None and z < 42:
                    release = elapsed
                if release is not None and elapsed - release > 450:
                    break
                # A leap can land inside the grab radius. Back the player
                # into reach or the only legal attack is a ground slam.
                gap = math.hypot(x-mx, y-my)
                party.command = 'move 0 0 0'
                if not held and swing is None and gap < 148 and elapsed > reposition:
                    party.command = f'gunshot 3 0 {mx} {my} 50 -85 0 0'
                if not held and gap > 250 and elapsed > reposition:
                    send(player, f'setviewpos {mx-290:.0f} {my:.0f} 25 0')
                    reposition = elapsed + 800

        (server.results / 'rancor.json').write_text(json.dumps(history, indent=2) + '\n')
        if mutant:
            assert directed is not None and 4000 < elapsed - directed < 4900, history
            assert damage > 0, history
        else:
            assert held and maximum > 55, history
            if kind == 'idle':
                assert {'BOTH_ATTACK2', 'BOTH_HOLD_SNIFF', 'BOTH_HOLD_DROP'} <= seen, history
            if kind != 'leave':
                assert release is not None and pose != 'BOTH_SWIM_IDLE1' and z < 42, history
                party.hold(f'gunshot 3 0 {mx} {my} 50 -127 0 0', .45)
                px, py = map(float, party.latest[seat][19].split(',')[:2])
                assert math.hypot(px-x, py-y) > 15, history
        print(mode, seat, kind, rate, 'passed', round(maximum), damage, flush=True)


if __name__ == '__main__':
    ensure_test_desktop()
    options = arguments()
    options.players = 4
    trials = (
        ('campaign', 1, 'idle', 40), ('sandbox', 0, 'idle', 20), ('ffa', 1, 'idle', 60),
        ('campaign', 1, 'restore', 40), ('campaign', 1, 'leave', 40), ('ffa', 0, 'death', 40),
        ('campaign', 0, 'breath', 40), ('sandbox', 1, 'breath', 20), ('ffa', 1, 'breath', 60),
    )
    for game, target, action, tick in trials:
        local = copy.copy(options)
        local.results = options.results / f'{game}-{target}-{action}-{tick}'
        examine(local, game, target, action, tick)
