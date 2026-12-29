# SPDX-License-Identifier: GPL-2.0-only
"""Two peers see a campaign Jedi ignore a flyby but react to sight or a hit."""
import json
import math
import re
import time

from jar_test_desktop import ensure_test_desktop
from mp_arsenal_smoke import frame
from mp_campaign_play import Party, arena, mission
from mp_local_lab import arguments
from mp_network_smoke import player_origin, send

MAP = 't1_fatal'
HEIGHT = 224
AWAY = 'gunshot 5 0 5000 0 38'
STATUS = re.compile(r'NPC (\d+) target (-?\d+) action \w+ .*?health (\d+)/(\d+)')


def status(server, actor=None):
    row, = [row for row in STATUS.findall(server.command('jar_squad'))
            if actor is None or int(row[0]) == actor]
    return tuple(map(int, row))


def watch(party, actor, command, seconds, views):
    party.command = command
    end = time.monotonic() + seconds
    while time.monotonic() < end:
        party.pump(.02)
        for n, client in enumerate(party.clients):
            tick = int(party.latest[n][1])
            if views[n] and views[n][-1][0] == tick:
                continue
            rows = frame(client)[2]
            npc, = [r for r in rows if r[0] == 'npc' and int(r[1]) == actor]
            shots = [r[1:12] for r in rows if r[0] == 'missile' and r[2] == '5']
            views[n].append((tick, int(npc[1]), list(map(float, npc[5:8])), int(npc[15]), shots))


def exercise(args, shooter, flags, hit):
    def setup(mod):
        entity = ('{ "classname" "NPC_Reborn_New" "spawnflags" "%d" '
                  '"origin" "-2000 0 %d" "angle" "0" }' % (flags, HEIGHT))
        arena(mod, MAP, [], extra_entities=[entity])

    with mission(args, MAP, fixture=setup, d_npcfreeze=1, sv_fps=40) as server:
        party = Party(server, 2)
        for n, client in enumerate(party.clients):
            client[2].request('impacts')
            send(client, 'god')
            send(client, f'setviewpos 0 {150 if n == shooter else 0} 25 0')
        party.controller = shooter
        party.hold(AWAY, 1)
        before = status(server)
        actor, target, hp, maximum = before
        assert target == -1 and hp == maximum > 0, before
        # Looking directly at the ambusher would itself reveal it. Stage
        # the launch, turn away, then let the AI think during the flyby.
        flight, approach = [[], []], [[], []]
        # Aim at the actual hanging actor. A bolt near the ground would
        # miss vertically and would no longer exercise the flyby check.
        aim = f'-5 {HEIGHT + 13}' if hit else f'90 {HEIGHT + 20}'
        watch(party, actor, f'gunshot 5 1 -2000 {aim} 0 0 0 50', .14, flight)
        watch(party, actor, AWAY, .18, flight)
        server.command('set d_npcfreeze 0')
        watch(party, actor, AWAY, 2.2, flight)
        after = status(server, actor)
        seen = None
        if not hit:
            send(party.clients[1-shooter], 'setviewpos -1670 0 25 180')
            watch(party, actor, AWAY, 1.2, approach)
            seen = status(server, actor)

    report = dict(shooter=shooter, flags=flags, before=before, after=after, seen=seen,
                  flight=flight, approach=approach)
    (args.results / 'ambush.json').write_text(json.dumps(report) + '\n')
    launch, = {tuple(shot) for view in flight for *_, shots in view for shot in shots}
    x, y, z, start, vx, vy, vz = map(float, launch[4:11])
    assert vx < 0
    for view, reveal in zip(flight, approach):
        origin = view[0][2]
        assert origin == [-2000, 0, HEIGHT], origin
        t = (origin[0] - x) / vx
        miss = abs(y + vy*t - origin[1])
        crossing = start + t*1000
        assert 0 < t < 1.2 and abs(z + vz*t - origin[2]) < 48
        assert any(shots and tick < crossing - 200 for tick, *_, shots in view)
        assert view[-1][0] > crossing + 1000
        if hit:
            assert miss < 10 and after[:2] == (actor, shooter) and 0 < after[2] < hp, after
            draw = min(tick for tick, _, _, off, _ in view if off == 0)
            assert draw >= crossing - 50, (draw, crossing)
            continue
        assert 60 < miss < 150 and any(shots and tick >= crossing for tick, *_, shots in view)
        assert after == before, (shooter, before, after)
        assert all((entity, pos, off) == (actor, origin, 2) for _, entity, pos, off, _ in view)
        assert seen[:2] == (actor, 1-shooter), seen
        draw = min(tick for tick, _, _, off, _ in reveal if off == 0)
        # Half gravity during the SP drop. The blade must light in the
        # air and the actor must descend through intermediate positions.
        assert any(HEIGHT - 5 < pos[2] <= HEIGHT for tick, _, pos, _, _ in reveal if tick == draw)
        assert any(HEIGHT - 65 < pos[2] < HEIGHT - 20 for tick, _, pos, _, _ in reveal
                   if 400 <= tick - draw <= 475)
    result = (f'direct hit for {hp - after[2]} damage, drew against shooter' if hit else
              f'{miss:.1f}-unit miss, no damage or early draw, then drew against player {1-shooter}')
    print(f'Shooter {shooter}, flags {flags}, both clients saw a draw. Server confirmed {result}')


def sight(args, observer, weapon, nearer=True, hilt=None):
    """Check the actual sight line without firing, approaching or waking the guard by sound."""
    # Start after the saber upgrade for the two multi-blade configurations.
    name = 't3_hevil' if hilt else MAP
    appearance = {observer: ('jedi_hm/default', hilt, '4')} if hilt else None

    def setup(mod):
        entity = ('{ "classname" "NPC_Reborn_New" "spawnflags" "18" '
                  '"origin" "-2000 0 %d" "angle" "0" }' % HEIGHT)
        arena(mod, name, [], extra_entities=[entity])

    phases = {}
    with mission(args, name, fixture=setup, d_npcfreeze=1, sv_fps=40) as server:
        party = Party(server, 2, appearances=appearance)
        for n, client in enumerate(party.clients):
            client[2].request('impacts')
            # Both players face away. Place the partner closer in the tower
            # layout and farther away in the long, unobstructed lane.
            if nearer:
                place = '-1550 0' if n == observer else '-1640 115'
            else:
                place = '0 0' if n == observer else '0 1200'
            send(client, f'setviewpos {place} 25 0')
        party.controller = observer
        away = f'gunshot {weapon} 0 5000 0 38'
        party.hold(away, 1.5)
        if hilt:
            guest = party.clients[observer][2]

            def blades():
                return tuple(map(int, guest.request('campaignstats').split()[1:3]))

            if blades() != (3, 2):
                party.hold('holster 5000 0 38', .085)
            party.hold(away + ' 0 0 -127', 1)
            assert blades() == (3, 2)
        before = status(server)
        actor, target, health, maximum = before
        assert target == -1 and health == maximum > 0, before
        start = [player_origin(party.latest[n]) for n in range(2)]
        dist = [math.hypot(x + 2000, y) for x, y, _ in start]
        assert min(dist) > (410 if nearer else 1900) and (dist[1-observer] < dist[observer]) == nearer, dist
        server.command('set d_JediAI 2')
        server.command('set d_npcfreeze 0')
        if hilt:
            # Beyond the quiet crouch radius, direct aim alone should not
            # give away a player holding an unlit weapon.
            views = [[], []]
            watch(party, actor, f'gunshot 3 0 -2000 0 {HEIGHT} 0 0 -127', .9, views)
            phases['unlit'] = dict(views=views, after=status(server, actor))
            assert blades() == (3, 2)
            party.hold(away + ' 0 0 -127', .3)
            party.hold('holster 5000 0 38', .085)
            party.hold(away, .95)
            assert blades() == (3, 0)
            party.hold('stance 5000 0 38', .085)
            party.hold(away + ' 0 0 -127', .95)
            assert blades() == (3, 1)
        for label, y, z in [('wide', 1820, HEIGHT), ('low', 0, HEIGHT - 224),
                            ('side', 200 if nearer else 680, HEIGHT), ('direct', 0, HEIGHT)]:
            views = [[], []]
            # Query during the drop, before normal pursuit resumes on landing.
            command = f'gunshot {weapon} 0 -2000 {y} {z}' + (' 0 0 -127' if hilt else '')
            watch(party, actor, command, .79 if label == 'direct' else 1.1, views)
            if hilt:
                assert blades() == (3, 1)
            phases[label] = dict(views=views, after=status(server, actor))
            assert all(math.dist(pos, player_origin(party.latest[n])) < 1 for n, pos in enumerate(start))
            assert int(party.clients[observer][2].request('campaignstats').split()[1]) == weapon

        initial = re.findall(rf'Jedi ambush {actor} against (\d+) at (\d+)', party.log())

    report = dict(observer=observer, weapon=weapon, hilt=hilt, start=start, before=before, initial=initial, phases=phases)
    (args.results / 'sight.json').write_text(json.dumps(report) + '\n')
    assert len(initial) == 1 and int(initial[0][0]) == observer, initial
    for label, phase in phases.items():
        a, b = [{r[0]: r[1:] for r in view} for view in phase['views']]
        common = a.keys() & b.keys()
        assert len(common) > 12 and all(a[t] == b[t] for t in common)
        for view in phase['views']:
            assert all(not shots for *_, shots in view)
            if label == 'direct':
                assert phase['after'] == (actor, observer, health, maximum), phase['after']
                draw = min(t for t, _, _, off, _ in view if off == 0)
                assert 0 <= draw - int(initial[0][1]) <= 100
                assert 40 < view[-1][2][2] < HEIGHT
            else:
                assert phase['after'] == before, (label, phase['after'])
                assert all(pos == [-2000, 0, HEIGHT] and off == 2 for _, _, pos, off, _ in view)
    print(f'Observer {observer}, weapon {weapon}, both peers saw the guard wait for direct aim')


def main():
    ensure_test_desktop()
    if not __debug__:
        raise RuntimeError('Assertions required')
    args = arguments()
    args.players = 2
    parent = args.results
    parent.mkdir(parents=True, exist_ok=False)
    for shooter, flags, hit in ((1, 17, False), (0, 18, False), (1, 17, True)):
        args.results = parent / ('direct-hit' if hit else f'shooter-{shooter}')
        args.results.mkdir()
        exercise(args, shooter, flags, hit)
    for observer, weapon, nearer in ((1, 3, True), (0, 5, True), (1, 5, False)):
        args.results = parent / (f'sight-{observer}' if nearer else 'long-sight')
        args.results.mkdir()
        sight(args, observer, weapon, nearer)
    for hilt, label in (('single_1+single_2', 'dual'), ('dual_1', 'staff')):
        args.results = parent / f'primary-{label}'
        args.results.mkdir()
        sight(args, 1, 3, nearer=False, hilt=hilt)


if __name__ == '__main__':
    main()
