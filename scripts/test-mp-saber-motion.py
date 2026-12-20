"""Check the length of NPC saber moves from actual multiplayer snapshots."""
import copy
import json
import math
import re
import statistics
import time
import zipfile
from pathlib import Path

from jar_test_desktop import ensure_test_desktop
from mp_arsenal_smoke import frame
from mp_campaign_play import Party, arena, mission
from mp_local_lab import arguments
from mp_network_smoke import SECTION_MAP, send
from mp_scenario_server import scenario


def saber_moves(game_data):
    names = re.findall(r'^\s*([A-Z0-9_]+)\s*,',
                       (Path(__file__).resolve().parents[1] / 'codemp/game/anims.h').read_text()
                       .split('typedef enum', 1)[1], re.M)
    durations = {}
    for path in sorted((game_data / 'base').glob('assets?.pk3')):
        with zipfile.ZipFile(path) as retail:
            key = 'models/players/_humanoid/animation.cfg'
            if key not in retail.namelist():
                continue
            for line in retail.read(key).decode('latin1').splitlines():
                match = re.match(r'^\s*(BOTH_[ASRT][1-7]_[A-Z_0-9]+)\s+\d+\s+(\d+)\s+-?\d+\s+(-?[\d.]+)', line)
                if match and float(match[3]):
                    durations[match[1]] = int(match[2]) * 1000 / abs(float(match[3]))
    assert durations
    return names, durations


def duel(args, animations, mode, opponent, rate, seat):
    name = 'academy1' if mode == 'campaign' else SECTION_MAP
    names, durations = animations

    def setup(mod):
        # A named actor stays unique when the second player joins.
        fields = f'"NPC_type" "{opponent}" "NPC_targetname" "blade_subject" "spawnflags" "1"'
        arena(mod, name, [('spawner', fields, 965, 0)])

    settings = dict(d_npcfreeze=1, g_npcspskill=2, sv_fps=rate)
    if mode == 'campaign':
        match = mission(args, name, fixture=setup, **settings)
    else:
        match = scenario(args.game_data, args.build, args.results, name, prepare=setup,
                         jar_sandbox=int(mode == 'sandbox'), developer=1, **settings)
    with match as server:
        party = Party(server, 2)
        opponents = [party.clients[seat], party.clients[1-seat]]
        for client, x, yaw in zip(opponents, (820, 1110), (0, 180)):
            send(client, 'god')
            send(client, f'setviewpos {x} 0 25 {yaw}')
        party.pump(.7)
        frame(opponents[0])
        start = int(party.latest[seat][1])
        server.command('set d_npcfreeze 0')
        changes = []
        regroup = 2400
        deadline = time.monotonic() + 42
        while time.monotonic() < deadline:
            party.pump(.012)
            elapsed = int(party.latest[seat][1]) - start
            if elapsed > 20000:
                break
            actors = [r for r in frame(opponents[0])[2] if r[0] == 'npc']
            if not actors:
                continue
            actor, = actors
            pose = names[int(actor[13])]
            if not changes or changes[-1][1] != pose:
                changes.append((elapsed, pose))
            if elapsed > regroup:
                # Return displaced sparring partners to a free spot on
                # either side. Stay clear of the other player's hitbox.
                x, y = map(float, actor[5:7])
                positions = [list(map(float, party.latest[n][19].split(',')[:2]))
                             for n in (seat, 1-seat)]
                for i, player in enumerate(opponents):
                    if math.dist(positions[i], (x, y)) <= 100:
                        continue
                    for side in ((1, -1) if i else (-1, 1)):
                        dest = (round(x + side * 130), round(y))
                        if math.dist(dest, positions[1-i]) > 100:
                            send(player, f'setviewpos {dest[0]} {dest[1]} 25 {180 if side > 0 else 0}')
                            positions[i] = dest
                            break
                regroup += 2500

        # Ignore the incomplete first/last clip and interruptions such
        # as knockdowns. Style and weapon modifiers can speed up playback.
        measures = [(pose, end-begin, round((end-begin) / durations[pose], 3))
                    for (begin, pose), (end, following) in zip(changes[1:], changes[2:])
                    if durations.get(pose, 0) > 200 and
                    (following in durations or following.endswith('_STANCE'))]
        report = dict(mode=mode, opponent=opponent, rate=rate, moves=changes, samples=measures)
        (server.results / 'strikes.json').write_text(json.dumps(report, indent=2) + '\n')
        assert len(measures) >= 6, changes
        fraction = statistics.median(value for _, _, value in measures)
        assert fraction > .65, (opponent, fraction, measures[:12])
        assert sum(value < .5 for _, _, value in measures) <= len(measures) // 3, measures
        # A master with an open arena should not repeat only the
        # overhead strike while the two targets hold still.
        cuts = [pose[8:] for _, pose in changes if re.fullmatch(r'BOTH_A[1-7]_[LRTB_]{5}', pose)]
        if opponent in ('RebornMaster', 'reborn_staff') and len(cuts) >= 8:
            assert len(set(cuts)) >= 2, (opponent, cuts)
        print(mode, rate, opponent, len(measures), 'moves, median playback fraction', fraction, flush=True)


if __name__ == '__main__':
    ensure_test_desktop()
    options = arguments()
    options.players = 4
    clips = saber_moves(options.game_data)
    for game, actor, tick, player in (
            ('campaign', 'RebornMaster', 40, 1), ('sandbox', 'reborn_staff', 20, 0),
            ('ffa', 'alora_dual', 60, 1), ('campaign', 'reborn_new', 30, 0)):
        local = copy.copy(options)
        local.results = options.results / f'{game}-{actor}-{tick}'
        duel(local, clips, game, actor, tick, player)
