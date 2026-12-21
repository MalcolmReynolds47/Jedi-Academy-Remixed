"""Exercise the bounty hunter at close range and behind solid cover."""

import copy
import re

from jar_test_desktop import ensure_test_desktop
from mp_arsenal_smoke import frame
from mp_campaign_play import Party, arena, mission
from mp_local_lab import arguments
from mp_network_smoke import SECTION_MAP, section_map_data, send
from mp_scenario_server import scenario


def exercise(options, mode, seat):
    name = 'academy1' if mode == 'campaign' else SECTION_MAP

    def prepare(mod):
        arena(mod, name, [('spawner', '"NPC_type" "boba_fett"', 965, 0)], wall=True)

    if mode == 'campaign':
        match = mission(options, name, fixture=prepare, d_npcfreeze=1)
    else:
        match = scenario(options.game_data, options.build, options.results, name, prepare=prepare,
                         jar_sandbox=int(mode == 'sandbox'), d_npcfreeze=1, developer=1)
    with match as server:
        server.command('set g_debugDamage 1')
        party = Party(server, 2)
        send(party.clients[1 - seat], 'notarget')
        send(party.clients[1 - seat], 'setviewpos 300 290 25 0')
        send(party.clients[seat], 'setviewpos 780 0 25 0')
        party.pump(3.4)
        start = int(party.latest[seat][1])
        server.command('set d_npcfreeze 0')
        poses = [[], []]
        cover = None
        while int(party.latest[seat][1]) - start < 5600:
            party.pump(.045)
            for i, client in enumerate(party.clients):
                npc, = [a for a in frame(client)[2] if a[0] == 'npc' and a[9] == '52']
                pose = int(npc[13])
                now = int(party.latest[i][1])
                if not poses[i] or poses[i][-1][1] != pose:
                    poses[i].append((now, pose))
            if not cover and any(pose == 1337 and now - t >= 900 for t, pose in poses[seat]):
                send(party.clients[seat], 'setviewpos 1150 0 25 180')
                cover = now
        hits = [tuple(map(int, row)) for row in re.findall(
            rf'(\d+): client:{seat} health:\d+ damage:(\d+) armor:(\d+)', party.log())]
        print(mode, seat, start, poses, cover, hits, flush=True)
        assert cover and float(party.latest[seat][19].split(',')[0]) > 1072
        for changes in poses:
            bursts = [changes[i+1][0]-t for i, (t, pose) in enumerate(changes[:-1]) if pose == 1337]
            assert len(bursts) == 1 and 2850 <= bursts[0] <= 3200, changes
        assert hits and all(1 <= hp <= 5 and not armor and t < cover + 100 for t, hp, armor in hits)
        assert all(b[0]-a[0] >= 90 for a, b in zip(hits, hits[1:]))


def routing(options, mode):
    sniper = mode == 'sniper'

    def prepare(mod):
        path = mod / 'maps' / 't3_bounty.bsp'
        path.parent.mkdir(parents=True)
        pos = '1492 0 36' if sniper else '780 -590 36'
        actors = [
            '{ "classname" "info_player_start" "origin" "0 0 24" }',
            '{ "classname" "misc_model_breakable" "model" "models/map_objects/imp_mine/crate.md3" '
            '"spawnflags" "9" "health" "50" "origin" "4000 500 32" }',
            '{ "classname" "NPC_spawner" "NPC_type" "boba_fett" "NPC_targetname" "bobafett" '
            f'"angle" "180" "health" "10" "origin" "{pos}" }}',
            '{ "classname" "point_combat" "origin" "1520 625 32" "spawnflags" "32" }',
            '{ "classname" "point_combat" "origin" "1332 -450 32" "spawnflags" "2" }',
            '{ "classname" "point_combat" "origin" "1450 -310 32" "spawnflags" "2" }',
        ]
        path.write_bytes(section_map_data(extra_entities=actors, opaque_floor=True, wall=True))

    with mission(options, 't3_bounty', fixture=prepare, d_npcfreeze=1) as server:
        party = Party(server, 2)
        for client in party.clients:
            send(client, 'god')
        send(party.lead, 'notarget')
        send(party.lead, 'setviewpos 300 470 25 0')
        target = party.clients[1]
        send(target, 'setviewpos 501 0 25 0' if sniper else 'setviewpos 415 -590 25 0')
        party.pump(3)
        start = int(party.latest[1][1])
        if not sniper:
            # Hit the protected hunter before his death script is armed.
            party.controller = 1
            party.hold('gunshot 6 1 780 -590 39', 1.1)
        server.command('set d_npcfreeze 0')
        samples = []
        beams = 0
        moved = False
        while int(party.latest[1][1]) - start < (9500 if sniper else 20400):
            party.pump(.05)
            rows = frame(target)[2]
            npc, = [a for a in rows if a[0] == 'npc' and a[9] == '52']
            beams += sum(a[0] == 'sniper' for a in rows)
            x, y = (round(float(v)) for v in npc[5:7])
            now = int(party.latest[1][1]) - start
            samples.append((now, int(npc[2]), x, y, int(npc[14]) & 8))
            if not sniper and not moved and now >= 2700:
                # One player can see the far side of the wall even if
                # the current target has lost sight of the retreat.
                if mode == 'hidden':
                    send(party.lead, 'setviewpos 440 510 25 0')
                else:
                    send(party.lead, 'setviewpos 510 -510 25 0')
                send(target, 'setviewpos 440 610 25 0')
                moved = True
        changes = [b for a, b in zip(samples, samples[1:]) if a[4] != b[4]]
        print(mode, samples[::45], changes, beams, flush=True)
        if sniper:
            assert any(w == 6 and x > 1440 and y >= 570 for _, w, x, y, _ in samples)
            assert beams and not changes
        else:
            assert any(x > 1280 and y < -410 and t < 5300 for t, _, x, y, _ in samples)
            if mode == 'hidden':
                assert len(changes) == 1 and 11900 <= changes[0][0] < 18300
                assert changes[0][2] > 1400 and -345 <= changes[0][3] <= -215
            else:
                assert not changes


if __name__ == '__main__':
    ensure_test_desktop()
    args = arguments()
    args.players = 4
    for mode, seat in [('campaign', 1), ('sandbox', 0), ('ffa', 1)]:
        opts = copy.copy(args)
        opts.results = args.results / mode
        exercise(opts, mode, seat)
    for mode in ('sniper', 'hidden', 'observed'):
        opts = copy.copy(args)
        opts.results = args.results / mode
        routing(opts, mode)
