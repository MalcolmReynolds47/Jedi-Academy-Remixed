# SPDX-License-Identifier: GPL-2.0-only
"""Exercise real campaign saber throws against both seats on a private server."""
from collections import Counter
import json
import math
import re
import time

from jar_test_desktop import ensure_test_desktop
from mp_arsenal_smoke import frame
from mp_campaign_play import Party, arena, mission
from mp_local_lab import arguments
from mp_network_smoke import player_origin, send


CONTACT = re.compile(
    r'Campaign saber (\d+): actor (\d+) victim (\d+) raw (\d+) wound (\d+) motion (\w+) '
    r'move -?\d+ anim -?\d+ flight (\d+) blade (\d+) outbound (\d+) rank (\d+) '
    r'class \d+ type (\w+) source (\w+)')
DAMAGE = re.compile(r'(\d+): client:([01]) health:\d+ damage:(\d+) armor:(\d+)')


def setup(mod):
    # Desann favors ranged attacks. At ltjg the ordinary midrange decision
    # can throw without rolling for other Force powers. Keep the actor still.
    folder = mod / 'ext_data/npcs'
    folder.mkdir(parents=True, exist_ok=True)
    (folder / 'throw_guard.npc').write_text(
        'throw_guard\n{\nplayerModel reborn\nclass CLASS_DESANN\nrank ltjg\n'
        'playerTeam TEAM_ENEMY\nenemyTeam TEAM_PLAYER\nweapon WP_SABER\n'
        'saber Reborn\nsaberStyle 4\nhealth 300\nFP_SABER_OFFENSE 3\nFP_SABER_DEFENSE 1\n'
        'FP_SABERTHROW 3\nwalkSpeed 0\nrunSpeed 0\nvisrange 1024\n}\n', encoding='ascii')
    actor = '"NPC_type" "throw_guard" "NPC_targetname" "watch"'
    arena(mod, 'hoth3', [('spawner', actor, 2200, 0)])


def audit(text, npc):
    # Each seat gets the boss allowance independently. At the default 40 Hz
    # the first eligible tick after a 48 ms allowance expires is at 50 ms.
    windows, hits, due = {}, [], Counter()
    for row in CONTACT.findall(text):
        tick, actor, seat, raw, wound = map(int, row[:5])
        flight, blade, outbound, rank = map(int, row[6:10])
        source = row[11]
        assert actor == npc and seat in (0, 1) and row[10].lower() == 'throw_guard', row
        assert row[5] == 'throw' and flight == 1 and blade > 1 and rank == 3, row
        assert source in ('hilt', 'blade') and raw > 0 and outbound in (0, 1), row
        if source == 'hilt':
            assert raw == 30, row
        if outbound:
            start, used = windows.get(seat, (tick, 0))
            if tick - start >= 50:
                start, used = tick, 0
            assert wound == min(raw, 7 - used), (row, start, used)
            windows[seat] = start, used + wound
        else:
            # This stock hilt stops spinning as it returns.
            assert wound == 0, row
            start = None
        if wound:
            due[tick, seat] += 1
        hits.append(dict(tick=tick, seat=seat, blade=blade, source=source, outbound=outbound,
                         raw=raw, wound=wound, window=start))
    assert len(hits) == len(re.findall(r'Campaign saber \d+:', text)), hits
    actual = [tuple(map(int, row)) for row in DAMAGE.findall(text)]
    # Catch direct G_Damage calls bypassing the allowance, including a
    # suppressed contact accidentally converted into a minimum 1 HP hit.
    assert Counter((t, s) for t, s, _, _ in actual) == due, (hits, actual)
    for tick, seat, damage, armor in actual:
        assert 0 < damage + armor <= 9, (tick, seat, damage, armor)  # 7 * 1.3 head
    return hits, actual


def approach(party, seat):
    # setviewpos adds a forward impulse. Measure the resting distance instead
    # of assuming the same command causes the same travel on both clients.
    send(party.clients[1-seat], 'setviewpos 600 180 25 0')
    party.pump(.35)  # Vacate the old target's spot before swapping seats.
    launch = 1885
    for _ in range(3):
        send(party.clients[seat], f'setviewpos {launch} 0 25 0')
        party.pump(.75)
        distances = [round(math.dist(player_origin(party.latest[i]), (2200, 0, 24))) for i in range(2)]
        if 192 <= distances[seat] <= 217 and distances[1-seat] > 1100:
            return distances
        launch += distances[seat] - 205
    raise AssertionError(('Could not reach throw range', seat, distances))


def observe(party, peer, npc, victim):
    weapon, _, rows = frame(party.clients[peer])
    actor, = [r for r in rows if r[0] == 'npc' and not int(r[14]) & 258]
    assert int(actor[1]) == npc and actor[2] == '3' and weapon == 4, (actor, weapon)
    state = party.clients[peer][2].request('saberstate').split()
    assert state[0] == 'saberstate' and int(state[3]) == peer, state
    events = [r.split(',') for r in state[10].split(';')]
    # Observe EV_SABER_HIT with the same owner and victim on each client.
    impacts = [int(r[1]) for r in events if r[0] == 'hit' and int(r[2]) == npc and int(r[3]) == victim]
    return dict(tick=int(state[1]), hp=int(party.latest[peer][4]), position=player_origin(party.latest[peer]),
                npcPosition=list(map(float, actor[5:8])), torso=int(actor[13]), holster=int(actor[15]),
                alt=bool(int(actor[14]) & 1024), angles=list(map(float, actor[16:18])), impacts=impacts)


def watch(party, stage):
    # The NPC picks its own target and attack. Record both client views even
    # on a miss so we can separate bad aim from no attack or a focus change.
    seat = stage['target']
    npc = stage['npc']
    start = time.monotonic()
    # Pump during the rcon cooldown so the first network event is retained.
    check_focus = max(start, party.server.last_command + .62)
    acquired = struck = None
    seen = [set(), set()]
    while time.monotonic() < start + 30:
        if time.monotonic() >= check_focus:
            row, = re.findall(r'NPC (\d+) target (-?\d+).*?weapon 3 origin (-?\d+) (-?\d+) (-?\d+)',
                              party.server.command('jar_squad'))
            actor, focus, x, y, z = map(int, row)
            assert actor == npc, (row, npc)
            stage['focus'].append([int(party.latest[0][1]), focus, x, y, z])
            if focus == seat and acquired is None:
                acquired = time.monotonic()
            check_focus = time.monotonic() + .7
        party.pump(.06)
        peers = [observe(party, i, npc, seat) for i in range(2)]
        stage['samples'].append(peers)
        for i, peer in enumerate(peers):
            seen[i].update(peer['impacts'])
        if struck is None and re.search(
                rf'Campaign saber \d+: actor {npc} victim {seat} .*?motion throw .*?outbound 1 .*?source hilt',
                party.log()):
            struck = time.monotonic()
        if struck is not None and acquired is not None and seen[0] & seen[1] and time.monotonic() >= struck + .45:
            stage['impacts'] = sorted(seen[0] & seen[1])
            return
        if time.monotonic() >= (acquired or start) + 15:
            break
    raise AssertionError(('Inconclusive throw', seat, stage['focus'], 'hit events', seen,
                          'alt samples', sum(rows[0]['alt'] for rows in stage['samples']),
                          'torso animations', sorted({rows[0]['torso'] for rows in stage['samples']})))


def check(args):
    if not __debug__:
        raise RuntimeError('Throw checks require Python assertions')
    with mission(args, 'hoth3', fixture=setup, d_npcfreeze=1) as server:
        server.command('set g_debugDamage 2')
        party = Party(server, 2)
        initial = party.frames.copy()
        for seat, client in enumerate(party.clients):
            # Use the standard pistol without firing. No god mode or
            # player saber blocks to obscure the native damage records.
            client[2].request('saberstate')
            party.controller = seat
            party.hold('gunshot 4 0 2200 0 40', .8)
            assert frame(client)[0] == 4 and int(party.latest[seat][2]) == seat
        report = dict(stages=[])
        for seat in (1, 0):
            # The Reborn blade leaves over 100 units beyond the NPC's reach
            # here. Draw aggro inside 220 and stay within the initial 500 ms
            # of an ordinary tap throw. Don't retreat past the auto-return.
            distances = approach(party, seat)
            npc, = [int(r[1]) for r in frame(party.clients[seat])[2] if r[0] == 'npc']
            stage = dict(npc=npc, target=seat, distances=distances, focus=[], samples=[])
            report['stages'].append(stage)
            if seat == 1:
                server.command('set d_npcfreeze 0')
            try:
                watch(party, stage)
                assert npc == report['stages'][0]['npc']
                hits, actual = audit(party.log(), npc)
                assert any(h['seat'] == seat and h['wound'] for h in hits), hits
                assert any(h['seat'] == seat and h['source'] == 'hilt' and h['outbound'] for h in hits), hits
                report.update(hits=hits, damage=actual)
                stage.update(frames=party.frames.copy(), health=[int(party.latest[i][4]) for i in range(2)])
                print('Target', seat, 'distances', distances, 'shared events', stage['impacts'], hits, flush=True)
            finally:
                (server.results / 'jedi-throw.json').write_text(json.dumps(report, indent=2) + '\n', encoding='utf8')
        assert 'MOD_TELEFRAG' not in party.log() and not party.entering
        assert all(b > a + 20 for a, b in zip(initial, party.frames)), party.frames
        shared = {(h['seat'], h['window']) for h in hits if h['source'] == 'blade'} & {
            (h['seat'], h['window']) for h in hits if h['source'] == 'hilt' and h['outbound']}
        print('Shared hilt/blade windows', len(shared), 'damage including armor', actual, flush=True)


if __name__ == '__main__':
    ensure_test_desktop()
    options = arguments()
    options.players = 4
    check(options)
