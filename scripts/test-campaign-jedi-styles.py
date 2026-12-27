# SPDX-License-Identifier: GPL-2.0-only
"""Verify authored cultist styles before and during two-player saber combat.

The two-bit fireflag controls client animation speed. Only use it to
distinguish the three standard styles on these known single-saber actors.
"""
import collections
import json
import math
import re
import time

from jar_test_desktop import ensure_test_desktop
from mp_arsenal_smoke import frame
from mp_campaign_play import Party, arena, mission
from mp_local_lab import arguments
from mp_network_smoke import send


STYLES = {0: 1, 1: 2, 2: 3, 4: None}  # fast, medium, strong, all
FLAGS = [form + throw for throw in (0, 8) for form in STYLES]
CHOICE = re.compile(r'Campaign saber style entity=(\d+) type=(\w+) source=(\w+) requested=(-?\d+) chosen=(\d+)')


def lineup(mod):
    # Keep authored actors out of the reinforcement and remix pools.
    actors = [('Cultist_Saber', f'"NPC_targetname" "form_{flag}" "spawnflags" "{flag}"',
               440, 96*i-336) for i, flag in enumerate(FLAGS)]
    arena(mod, 'hoth3', actors)


def capture(party, expected, samples):
    for seat, (_, _, probe, *_) in enumerate(party.clients):
        row = probe.request('saberstate').split()
        tick = int(row[1])
        assert int(row[3]) == seat and tick == int(party.latest[seat][1])
        if tick in samples[seat]:
            continue
        actors = {}
        for fields in (s.split(',') for s in row[10].split(';')):
            if fields[0] != 'actor' or int(fields[1]) not in expected:
                continue
            assert len(fields) == 6, 'Use the updated transport test probe'
            actors[int(fields[1])] = (int(fields[5]), fields[3])
        samples[seat][tick] = actors


def results(samples, ids):
    shared = sorted(samples[0].keys() & samples[1].keys())
    seen = {k: collections.Counter() for k in ids}
    cuts = collections.Counter()
    for tick in shared:
        left, right = [s[tick] for s in samples]
        for number in left.keys() & right.keys():
            assert left[number] == right[number], (tick, number, left[number], right[number])
            style, move = left[number]
            seen[number][style] += 1
            if move == 'cut':
                cuts[ids[number]] += 1
    return {ids[k]: dict(counts) for k, counts in seen.items()}, dict(cuts)


def run(options):
    with mission(options, 'hoth3', fixture=lineup, d_npcfreeze=1, g_npcspskill=2, sv_fps=40) as server:
        server.command('set d_JediAI 2')
        server.command('set g_saberDamageScale .025')
        party = Party(server, 2)
        for n, client in enumerate(party.clients):
            client[2].request('saberstate')
            send(client, 'god')
            send(client, f'setviewpos 110 {220 if n else -220} 25 0')
        party.pump(.55)
        by_id = {}
        for client in party.clients:
            actors = [r for r in frame(client)[2] if r[0] == 'npc' and r[2] == '3']
            current = {}
            for actor in actors:
                x, y, _ = map(float, actor[5:8])
                i = round((y+336)/96)
                assert 0 <= i < len(FLAGS) and math.dist((x, y), (440, 96*i-336)) < 32, actor
                current[int(actor[1])] = FLAGS[i]
            assert sorted(current.values()) == sorted(FLAGS), current
            assert not by_id or current == by_id
            by_id = current
        phases = {}
        for name, duration in (('initial', 1), ('active', 15)):
            if name == 'active':
                for n, client in enumerate(party.clients):
                    send(client, f'setviewpos 320 {192 if n else -192} 25 0')
                server.command('set d_npcfreeze 0')
            samples = [{}, {}]
            stop = time.monotonic() + duration
            while time.monotonic() < stop:
                party.pump(.018)
                capture(party, by_id, samples)
            phases[name], cuts = results(samples, by_id)
            print(name, phases[name], flush=True)
        choices = [(by_id[int(k)], who, stage, int(req), int(actual))
                   for k, who, stage, req, actual in CHOICE.findall(party.log()) if int(k) in by_id]
        report = dict(flags=by_id, snapshots=party.frames, shared=phases, attackFrames=cuts, choices=choices)
        (options.results/'result.json').write_text(json.dumps(report, indent=2) + '\n', encoding='utf8')
        for flag in FLAGS:
            first, fight = (phases[n][flag] for n in ('initial', 'active'))
            assert sum(first.values()) >= 10 and sum(fight.values()) >= 40, (flag, first, fight)
            fixed = STYLES[flag & 7]
            assert set(first) == {fixed or 2}, (flag, first)
            assert set(fight) <= ({fixed} if fixed else {1, 2, 3}), (flag, fight)
        # A frozen patrol would also have the right openings. Require
        # actual swings and a later AI decision by a strong cultist.
        assert cuts and any(flag & 2 and stage == 'adjust' for flag, _, stage, _, _ in choices)
        for flag, who, stage, request, chosen in choices:
            if stage != 'adjust':
                continue
            fixed = STYLES[flag & 7]
            assert chosen == (fixed or min(3, max(1, request))), (who, request, chosen)


if __name__ == '__main__':
    ensure_test_desktop()
    if not __debug__:
        raise RuntimeError('This test requires assertions')
    args = arguments()
    args.players = 4
    run(args)
