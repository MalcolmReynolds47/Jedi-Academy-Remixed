"""Check a two-player duel where the player outside the NPC's focus swings."""
import math
import re
import time

from jar_test_desktop import ensure_test_desktop
from mp_arsenal_smoke import frame
from mp_campaign_play import Party, arena, mission
from mp_local_lab import arguments
from mp_network_smoke import send


def side_point(x, y, fx, fy):
    # Leave the opponent in place. Make room for both 30-unit player hulls
    # even if the line of attack is diagonal to the world axes.
    facing = math.atan2(fy - y, fx - x)
    for offset in (.82, -.82, .94, -.94):
        yaw = facing + offset
        u, v = round(x + 62 * math.cos(yaw)), round(y + 62 * math.sin(yaw))
        if max(abs(fx - u), abs(fy - v)) >= 37:
            return u, v
    return None


def guard(args):
    def setup(mod):
        fields = '"NPC_type" "RebornMaster" "NPC_targetname" "guard" "spawnflags" "1"'
        arena(mod, 'hoth3', [('spawner', fields, 965, 0)])

    with mission(args, 'hoth3', fixture=setup, d_npcfreeze=1, g_npcspskill=2, sv_fps=40) as server:
        party = Party(server, 2)
        for client in party.clients:
            send(client, 'god')
        send(party.clients[0], 'setviewpos 880 0 25 0')
        send(party.clients[1], 'setviewpos 2400 400 25 180')
        party.pump(.7)
        server.command('set g_saberDamageScale .025')
        server.command('set d_JediAI 1')
        server.command('set d_npcfreeze 0')
        before = party.frames.copy()
        deadline = time.monotonic() + 40
        next_round = 0
        opponents = []
        while time.monotonic() < deadline:
            party.pump(.045)
            log = party.log()
            match = re.search(r'Jedi side guard (\d+) opponent (\d+) attacker (\d+)', log)
            if match:
                npc, opponent, attacker = match.groups()
                assert {opponent, attacker} == {'0', '1'}, match.groups()
                assert f'Jedi prediction {npc} target {attacker} ' in log[:match.start()]
                assert 'MOD_TELEFRAG' not in log
                assert not party.entering and all(b > a for a, b in zip(before, party.frames))
                print('Guarded against', attacker, 'while facing', opponent, 'snapshots', party.frames)
                return
            regroup = time.monotonic() >= next_round
            if regroup:
                # Read the AI's own selection, never force a scripted target.
                target, = re.findall(r'NPC \d+ target (-?\d+)', server.command('jar_squad'))
                focus = int(target)
                opponents.append(focus)
                next_round = time.monotonic() + 2.5
                if focus not in (0, 1):
                    party.command = 'move 0 0 0'
                    continue
                party.controller = 1 - focus
                party.command = 'move 0 0 0'
                party.pump(.09)
            actors = [row for row in frame(party.lead)[2] if row[0] == 'npc']
            if not actors:
                continue
            actor, = actors
            x, y, z = map(float, actor[5:8])
            if regroup:
                fx, fy = map(float, party.latest[focus][19].split(',')[:2])
                dest = side_point(x, y, fx, fy)
                if dest:
                    send(party.clients[party.controller], f'setviewpos {dest[0]} {dest[1]} 25 0')
            if opponents and opponents[-1] in (0, 1):
                u, v = map(float, party.latest[party.controller][19].split(',')[:2])
                move = 60 if math.hypot(x - u, y - v) > 66 else 0
                party.command = f'gunshot 3 1 {x} {y} {z+18} {move} 0 0'
        raise AssertionError(('No off-target defense', opponents, party.frames))


if __name__ == '__main__':
    ensure_test_desktop()
    options = arguments()
    options.players = 4
    guard(options)
