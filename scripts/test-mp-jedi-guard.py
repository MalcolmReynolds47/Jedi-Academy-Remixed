"""Verify actual defensive blade selection against a guest's attacks."""
import collections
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


def check_response(log, campaign):
    predictions = re.findall(r'Jedi prediction \d+ target 1 lead ([\d.]+) direction '
                             r'([-\d.]+) ([-\d.]+) ([-\d.]+)\n', log)
    recoveries = re.findall(r'Jedi recovery \d+ target 1 evasion (\d+) delay (-?\d+) skill (\d+)\n', log)
    assert bool(predictions) == campaign and bool(recoveries) == campaign, (predictions, recoveries)
    for lead, *direction in predictions:
        assert 0 <= float(lead) <= 150, lead
        assert abs(math.hypot(*map(float, direction)) - 1) < .002, direction
    for evasion, delay, skill in recoveries:
        # Cartwheels use their animation timer. Even the fastest ordinary
        # parry has a 50 ms recovery on the hardest setting.
        assert (0 if int(evasion) == 8 else 50) <= int(delay) <= 2000, (evasion, delay, skill)
    return len(predictions), len(recoveries)


def guard(args, mode, fighter, saber, rate, expected):
    name = 'hoth3' if mode == 'campaign' else SECTION_MAP

    def setup(mod):
        fields = f'"NPC_type" "{fighter}" "NPC_targetname" "guard" "spawnflags" "1"'
        arena(mod, name, [('spawner', fields, 965, 0)])

    settings = dict(d_npcfreeze=1, g_npcspskill=2, sv_fps=rate)
    if mode == 'campaign':
        match = mission(args, name, fixture=setup, **settings)
    else:
        match = scenario(args.game_data, args.build, args.results, name, prepare=setup,
                         jar_sandbox=int(mode == 'sandbox'), developer=1, **settings)
    with match as server:
        party = Party(server, 2, appearances={1: ('kyle/default', saber, '4')})
        party.controller = 1
        host, guest = party.clients
        for client in party.clients:
            send(client, 'god')
        send(host, 'setviewpos 2400 400 25 180')
        send(guest, 'setviewpos 870 0 25 0')
        party.pump(.7)
        server.command('set g_saberDamageScale .025')
        server.command('set d_JediAI 1')
        server.command('set d_npcfreeze 0')
        before = party.frames.copy()
        deadline = time.monotonic() + 32
        sample = regroup = 0
        choices = collections.Counter()
        while time.monotonic() < deadline:
            party.pump(.04)
            now = time.monotonic()
            actors = [row for row in frame(guest)[2] if row[0] == 'npc']
            if not actors:
                continue
            actor, = actors
            x, y, z = map(float, actor[5:8])
            origin = list(map(float, party.latest[1][19].split(',')[:3]))
            distance = math.dist(origin, (x, y, z))
            party.command = f'gunshot 3 1 {x} {y} {z+18} {85 if distance > 65 else 0} 0 0'
            if distance > 195 and now > regroup:
                regroup = now + 2
                dest = (round(x)-95, round(y))
                other = list(map(float, party.latest[0][19].split(',')[:2]))
                if math.dist(other, dest) > 100:
                    send(guest, f'setviewpos {dest[0]} {dest[1]} 25 0')
            if now < sample:
                continue
            sample = now + .5
            log = party.log()
            checks = re.findall(r'Jedi guard \d+ target 1 saber (\d+) blade (\d+) length ([\d.]+) distance ([\d.]+)', log)
            choices = collections.Counter((int(s), int(b)) for s, b, _, _ in checks)
            assert all(0 < float(length) and 0 <= float(gap) <= 75 for _, _, length, gap in checks), checks[-5:]
            if set(choices) == expected and min(choices.values()) >= 3 and 'Keep parry choice' in log:
                predictions, recoveries = check_response(log, mode == 'campaign')
                assert not party.entering and all(b > a for a, b in zip(before, party.frames))
                print(mode, fighter, saber, dict(choices), 'predictions', predictions,
                      'recoveries', recoveries, 'snapshots', party.frames, flush=True)
                return
        raise AssertionError((mode, fighter, choices))


if __name__ == '__main__':
    ensure_test_desktop()
    options = arguments()
    options.players = 4
    for game, actor, hilts, tick, blades in (
            ('sandbox', 'reborn_staff', 'dual_1', 40, {(0, 0), (0, 1)}),
            ('ffa', 'alora_dual', 'single_1+single_2', 60, {(0, 0), (1, 0)}),
            ('campaign', 'RebornMaster', 'single_1', 40, {(0, 0)})):
        trial = copy.copy(options)
        trial.results = options.results / game
        guard(trial, game, actor, hilts, tick, blades)
