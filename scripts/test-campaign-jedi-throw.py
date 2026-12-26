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
        'saber Desann\nhealth 300\nFP_SABER_OFFENSE 3\nFP_SABER_DEFENSE 1\n'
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
            party.controller = seat
            party.hold('gunshot 4 0 2200 0 40', .8)
            assert frame(client)[0] == 4 and int(party.latest[seat][2]) == seat
        stages = []
        for seat, launch in ((1, 1830), (0, 1790)):
            send(party.clients[1-seat], 'setviewpos 600 180 25 0')
            send(party.clients[seat], 'setviewpos 1930 0 25 0')
            party.pump(.75)
            if not stages:
                server.command('set d_npcfreeze 0')
            # Cross the patrol threshold first. Withdraw to throw range
            # only after the server has independently chosen this opponent.
            deadline = time.monotonic() + 15
            while time.monotonic() < deadline:
                party.pump(.55)
                row, = re.findall(r'NPC (\d+) target (-?\d+).*?weapon 3 origin (-?\d+) (-?\d+) (-?\d+)',
                                  server.command('jar_squad'))
                npc, focus, x, y, z = map(int, row)
                if focus == seat:
                    break
            else:
                raise AssertionError(('Failed to acquire', seat, row))
            assert not stages or npc == stages[0]['npc']
            send(party.clients[seat], f'setviewpos {launch} 0 25 0')
            party.pump(.75)
            distances = [round(math.dist(player_origin(party.latest[i]), (x, y, z))) for i in range(2)]
            assert 215 < distances[seat] < 360 and distances[1-seat] > 1100, distances
            for client in party.clients:
                weapon, _, entities = frame(client)
                visible, = [int(r[1]) for r in entities if r[0] == 'npc' and not int(r[14]) & 258]
                assert visible == npc and weapon == 4, (npc, visible, weapon)
            pattern = rf'Campaign saber \d+: actor {npc} victim {seat} .*?motion throw .*?outbound 1 .*?source hilt'
            party.pump(16, pattern)
            party.pump(.45)
            hits, actual = audit(party.log(), npc)
            assert any(h['seat'] == seat and h['wound'] for h in hits), hits
            assert any(h['seat'] == seat and h['source'] == 'hilt' and h['outbound'] for h in hits), hits
            stages.append(dict(npc=npc, target=seat, distances=distances, frames=party.frames.copy(),
                               health=[int(party.latest[i][4]) for i in range(2)]))
            (server.results / 'jedi-throw.json').write_text(
                json.dumps(dict(stages=stages, hits=hits, damage=actual), indent=2) + '\n', encoding='utf8')
            print(stages[-1], hits, flush=True)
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
