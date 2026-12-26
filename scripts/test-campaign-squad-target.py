"""Observe a campaign squad split and regroup on both loopback clients."""
import json
import math
import re
import time

from jar_test_desktop import ensure_test_desktop
from mp_arsenal_smoke import frame
from mp_campaign_play import Party, arena, mission
from mp_local_lab import arguments
from mp_network_smoke import send


def roster(client):
    # jar_squad reports the nearby fireteam. Use the native commander
    # lines to tell when the actual combat roster has changed.
    # d_npcai draws one blue line from each commander to each member,
    # including a zero-length line to the commander itself.
    actors = {int(r[1]): tuple(map(float, r[5:7])) for r in frame(client)[2]
              if r[0] == 'npc' and r[9] == '44' and not int(r[14]) & 258}
    tag, lines = client[2].request('testlines').split()
    assert tag == 'testlines'
    edges = set()
    if len(actors) == 2 and lines != '-':
        for entry in lines.split(';'):
            fields = entry.split(',')
            if fields[1:3] != ['255', '100']:
                continue
            endpoints = []
            for k in (3, 6):
                point = tuple(map(float, fields[k:k+2]))
                distance, actor = min((math.dist(point, pos), n) for n, pos in actors.items())
                if distance <= 64:
                    endpoints.append(actor)
            if len(endpoints) == 2:
                edges.add(tuple(endpoints))
    return actors, sorted(edges)


def formation(actors, edges):
    # Old events remain in a snapshot for 300 ms. Wait out mixed frames.
    if len(actors) == 2 and len(edges) == 2 and {b for _, b in edges} == set(actors):
        if {a for a, _ in edges} == set(actors) and all(a == b for a, b in edges):
            return 'split'
        if len({a for a, _ in edges}) == 1:
            return 'together'
    return 'changing'


def approach(actors, edges, host):
    # Let the commander keep the host. A lit saber within 100 units
    # identifies the guest, but the second guard needs a 20% improvement
    # to leave its visible target. Check the entire approach lane.
    assert formation(actors, edges) == 'together', (actors, edges)
    commander = edges[0][0]
    selected, = set(actors) - {commander}
    x, y = actors[selected]
    wing = actors[commander]
    assert abs(wing[1] - y) > .8 * math.dist(wing, host) + 32, (actors, host)
    assert abs(host[1] - y) > 60 and .8 * math.dist((x, y), host) > 100, (actors, host)
    # Native setviewpos adds a 400 units/s impulse (about 95 units on
    # this floor). Travel toward the guard and settle roughly 62 away.
    return selected, f'setviewpos {round(x - 157)} {round(y)} 25 0'


def check(args):
    def setup(mod):
        # Prevent flanking from collapsing the lanes during the initial
        # group validation. Keep ordinary stormtrooper sight, targeting
        # and squad AI active, with enough sight range to identify the
        # host immediately instead of entering a random interrogation.
        folder = mod / 'ext_data/npcs'
        folder.mkdir(parents=True, exist_ok=True)
        (folder / 'squad_guard.npc').write_text(
            'squad_guard\n{\nplayerModel stormtrooper\nclass CLASS_STORMTROOPER\n'
            'playerTeam TEAM_ENEMY\nenemyTeam TEAM_PLAYER\nweapon WP_BLASTER\n'
            'health 300\nwalkSpeed 0\nrunSpeed 0\nvisrange 4096\n}\n')
        # Named actors stay out of the campaign reinforcement pool.
        actors = [('spawner', f'"NPC_type" "squad_guard" "NPC_targetname" "guard_{n}"', 920, y)
                  for n, y in enumerate((-185, 185))]
        arena(mod, 'hoth3', actors, wall=True, wall_half_width=1400)

    with mission(args, 'hoth3', fixture=setup, d_npcfreeze=1, d_npcai=1, sv_fps=40) as server:
        party = Party(server, 2)
        before = party.frames.copy()
        for seat, client in enumerate(party.clients):
            send(client, 'god')
            client[2].request('testlines')
            send(client, 'setviewpos 800 0 25 180' if not seat else 'setviewpos 1250 0 25 0')
        party.pump(.65)
        for seat, client in enumerate(party.clients):
            if client[2].request('campaignstats').split()[2] != '0':
                party.controller = seat
                party.hold('holster 920 0 55', .085)
                party.pump(.55)
            assert client[2].request('campaignstats').split()[1:3] == ['3', '0']
        server.command('set d_npcfreeze 0')
        history = []

        def wait_for(stage, expected, timeout, stable=0):
            deadline = time.monotonic() + timeout
            seen = switched = None
            while time.monotonic() < deadline:
                # Rcon samples are throttled to 620 ms. After the target
                # switch, watch both live snapshots inside the 450 ms
                # roster deadline instead of waiting for a second query.
                party.pump(.04 if switched is not None else .49)
                peers = [roster(c) for c in party.clients]
                if switched is None:
                    report = server.command('jar_squad')
                    targets = {int(n): int(t) for n, t in re.findall(r'NPC (\d+) target (-?\d+)', report)}
                states = [formation(*p) for p in peers]
                now = int(party.latest[0][1])
                history.append(dict(stage=stage, time=now, targets=targets, sampled=switched is None,
                                    peers=peers, states=states, players=[party.latest[i][19] for i in range(2)]))
                (server.results / 'squad-target.json').write_text(json.dumps(history, indent=2) + '\n')
                desired = 'split' if stage == 'guest' else 'together'
                correct = (len(targets) == 2 and set(targets) == set(peers[0][0]) and
                           all(t == expected(n) for n, t in targets.items()))
                if stage != 'host' and correct and switched is None:
                    switched = now
                # One event lifetime and a server think. Never wait for
                # periodic validation to repair an incorrect group later.
                if switched is not None and now - switched > 450:
                    raise AssertionError(('stale combat roster', history[-3:]))
                if correct and states == [desired, desired] and peers[0][1] == peers[1][1]:
                    if seen is None:
                        seen = now
                    if now - seen >= stable:
                        print(stage, targets, peers[0][1], now, flush=True)
                        return
                else:
                    seen = None
            raise AssertionError(history[-3:])

        # A patrol can still have its original idle group for two seconds.
        wait_for('host', lambda n: 0, 28, stable=2250)
        party.pump(.12)
        host = party.position()[:2]
        actors, edges = roster(party.lead)
        selected, command = approach(actors, edges, host)
        send(party.clients[1], command)
        wait_for('guest', lambda n: int(n == selected), 6)
        guest = tuple(map(float, party.latest[1][19].split(',')[:2]))
        assert 32 < math.dist(guest, actors[selected]) < 100, (actors, guest)

        # Remove only line of sight. Neither player's eligibility changes.
        send(party.clients[1], 'setviewpos 1250 0 25 0')
        party.pump(.18)
        assert float(party.latest[1][19].split(',')[0]) > 1072
        send(party.lead, command)
        wait_for('return', lambda n: 0, 8)
        assert 32 < math.dist(party.position()[:2], actors[selected]) < 100, (actors, party.position())
        assert 'MOD_TELEFRAG' not in party.log() and not party.entering
        assert all(b > a + 10 for a, b in zip(before, party.frames)), party.frames
        print('Snapshots', party.frames, flush=True)


if __name__ == '__main__':
    ensure_test_desktop()
    options = arguments()
    options.players = 4
    check(options)
