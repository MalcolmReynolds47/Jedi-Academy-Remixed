"""Measure single-player NPC walk and run speeds at multiple MP tick rates."""
import collections
import copy
import json
import math
from pathlib import Path
import re
import statistics

from jar_test_desktop import ensure_test_desktop
from mp_campaign_play import Party, arena, mission
from mp_local_lab import arguments
from mp_network_smoke import SECTION_MAP, send
from mp_scenario_server import scenario


def speeds(frames):
    samples = collections.defaultdict(list)
    for data in frames.values():
        for (t, anim, x), (end, other, y) in zip(data, data[1:]):
            if anim != other or not 0 < end-t < 150:
                continue
            speed = math.dist(x, y) * 1000 / (end-t)
            if speed > .2:
                samples[anim].append(speed)
    # Measure a pack because the gait choice and pause times are random.
    # Ignore transitions, shoves and turns by taking the median.
    result = {}
    for animation, target in (('BOTH_WALK1', 100), ('BOTH_RUN1', 300)):
        data = samples[animation]
        if len(data) >= 30:
            result[animation] = [len(data), round(statistics.median(data), 2)]
            assert abs(result[animation][1] - target) < 2, result
    return result


def trial(args, mode, fps, fixed):
    source = (Path(__file__).resolve().parents[1]/'codemp/game/anims.h').read_text()
    animations = re.findall(r'^\s*([A-Z0-9_]+)\s*,', source.split('typedef enum', 1)[1], re.M)
    name = 'academy1' if mode == 'campaign' else SECTION_MAP

    def setup(mod):
        arena(mod, name, [('spawner', '"NPC_type" "howler"', 1000, y) for y in range(-610, 611, 122)])

    settings = dict(d_npcfreeze=1, sv_fps=fps, pmove_fixed=fixed)
    if mode == 'campaign':
        match = mission(args, name, fixture=setup, **settings)
    else:
        match = scenario(args.game_data, args.build, args.results, name, prepare=setup,
                         developer=1, jar_sandbox=int(mode == 'sandbox'), **settings)
    with match as server:
        group = Party(server, 1)
        send(group.lead, 'god')
        group.pump(.45)
        start = int(group.latest[0][1])
        server.command('set d_npcfreeze 0')
        frames = collections.defaultdict(list)
        # Allow time for the opening howl before they approach the player.
        while int(group.latest[0][1]) - start < 15500:
            group.pump(.028)
            now = int(group.latest[0][1]) - start
            for row in group.lead[2].request('arsenal').split()[3].split(';'):
                fields = row.split(',')
                if fields[0] == 'npc' and int(fields[9]) == 13:
                    point = tuple(map(float, fields[5:8]))
                    frames[int(fields[1])].append((now, animations[int(fields[12])], point))
        (server.results/'speed.json').write_text(json.dumps(frames))
        return speeds(frames)


if __name__ == '__main__':
    ensure_test_desktop()
    options = arguments()
    options.players = 4
    modes = [('ffa', 40, 0), ('sandbox', 20, 0), ('campaign', 60, 0),
             ('campaign', 30, 0), ('sandbox', 40, 1), ('ffa', 60, 1)]
    report = {}
    for mode, fps, fixed in modes:
        key = f'{mode}-{fps}-fixed{fixed}'
        args = copy.copy(options)
        args.results = options.results / key
        report[key] = trial(args, mode, fps, fixed)
        print(key, report[key], flush=True)
    for gait in ('BOTH_WALK1', 'BOTH_RUN1'):
        assert sum(gait in row for row in report.values()) >= 5, report
    (options.results/'speeds.json').write_text(json.dumps(report, indent=2) + '\n')
