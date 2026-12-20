"""Measure actual NPC steps and turns on the wire after a scripted freeze."""
import collections
import copy
import json
import math
import time

from jar_test_desktop import ensure_test_desktop
from mp_campaign_play import Party, arena, mission
from mp_local_lab import arguments
from mp_network_smoke import SECTION_MAP, send
from mp_scenario_server import scenario


def capture(party, traces, action, seconds):
    party.command = action
    end = time.monotonic() + seconds
    previous = None
    while time.monotonic() < end:
        party.pump(.006)
        now = int(party.latest[0][1])
        if now == previous:
            continue
        previous = now
        for row in party.lead[2].request('arsenal').split()[3].split(';'):
            f = row.split(',')
            if f[0] == 'npc' and int(f[9]) == 44 and not int(f[14]) & 258:
                traces[int(f[1])][now] = (*map(float, f[5:8]), float(f[17]))


def measure(traces, fps):
    step, turn = collections.Counter(), collections.Counter()
    fastest = 0
    for frames in traces.values():
        times = sorted(frames)
        last_step = last_turn = None
        for a, b in zip(times, times[1:]):
            src, dst = frames[a], frames[b]
            distance = math.dist(src[:3], dst[:3])
            fastest = max(fastest, 1000 * distance / (b - a))
            if distance > .2:
                if last_step is not None:
                    step[b-last_step] += 1
                last_step = b
            if abs((dst[3]-src[3]+180) % 360 - 180) > .05:
                if last_turn is not None:
                    turn[b-last_turn] += 1
                last_turn = b
    report = dict(actors=len(traces), peak_speed=round(fastest, 1), steps=step, turns=turn)
    # A stale command on release used to move a trooper 120+ units in a
    # single snapshot. Check the first step too, before any steady run.
    assert len(traces) >= 3 and fastest < 400, report
    for samples in (step, turn):
        assert samples[1000 // fps] >= max(20, sum(samples.values()) * .6), report
    return report


def run(args, campaign, fps, fixed):
    name = 'academy1' if campaign else SECTION_MAP
    actors = [('Stormtrooper', '', 900, 0), ('Stormtrooper', '', 870, 220),
              ('Stormtrooper', '', 1020, -220)]

    def setup(mod):
        arena(mod, name, actors)

    settings = dict(sv_fps=fps, d_npcfreeze=1, pmove_fixed=fixed)
    if campaign:
        context = mission(args, name, fixture=setup, **settings)
    else:
        context = scenario(args.game_data, args.build, args.results, name, prepare=setup,
                           jar_sandbox=1, developer=1, **settings)
    with context as server:
        group = Party(server, 2 if campaign else 1)
        for i, client in enumerate(group.clients):
            send(client, 'god')
            if i:
                send(client, 'notarget')
        traces = collections.defaultdict(dict)
        capture(group, traces, 'move 0 0 0', .5)
        server.command('set d_npcfreeze 0')
        capture(group, traces, 'move -80 -85 0', 2.4)
        capture(group, traces, 'move 50 95 0', 2.25)
        capture(group, traces, 'move 108 -98 0', 1.4)
        (server.results/'motion.json').write_text(json.dumps(traces))
        return measure(traces, fps)


if __name__ == '__main__':
    ensure_test_desktop()
    options = arguments()
    options.players = 4
    report = {}
    for mode in ('sandbox', 'campaign'):
        for fixed in (0, 1):
            for fps in (40, 60, 20, 30):
                key = f'{mode}-{fps}-fixed{fixed}'
                args = copy.copy(options)
                args.results = options.results / key
                report[key] = run(args, mode == 'campaign', fps, fixed)
                print(key, report[key], flush=True)
                (options.results/'timing.json').write_text(json.dumps(report, indent=2) + '\n')
