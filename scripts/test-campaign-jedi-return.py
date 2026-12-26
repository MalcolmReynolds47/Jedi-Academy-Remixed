"""Measure a Jedi's guest -> host -> guest focus changes on a dedicated server."""
import json
import math
import re
import time

from jar_test_desktop import ensure_test_desktop
from mp_arsenal_smoke import frame
from mp_campaign_play import Party, arena, mission
from mp_local_lab import arguments
from mp_network_smoke import send


def setup(mod):
    # Keep the same sight lines and the standard Jedi behavior throughout.
    # Naming the actor excludes it from the campaign reinforcement pool.
    folder = mod / 'ext_data/npcs'
    folder.mkdir(parents=True, exist_ok=True)
    (folder / 'reborn_watch.npc').write_text(
        'reborn_watch\n{\nplayerModel reborn\nclass CLASS_REBORN\n'
        'playerTeam TEAM_ENEMY\nenemyTeam TEAM_PLAYER\nweapon WP_SABER\n'
        'health 300\nFP_SABER_OFFENSE 2\nFP_SABER_DEFENSE 1\n'
        'walkSpeed 0\nrunSpeed 0\nvisrange 1024\n}\n')
    actor = '"NPC_type" "reborn_watch" "NPC_targetname" "watch"'
    arena(mod, 'hoth3', [('spawner', actor, 2200, 0)])


def read_target(report):
    rows = re.findall(r'NPC (\d+) target (-?\d+) action \w+ squad \d+ rank \d+ '
                      r'health (\d+)/\d+ weapon (\d+) origin (-?\d+) (-?\d+) (-?\d+)', report)
    assert len(rows) == 1, report
    npc, focus, health, weapon, x, y, z = map(int, rows[0])
    assert health > 0 and weapon == 3 and focus in (-1, 0, 1), rows
    return npc, focus, (x, y, z)


def check(args):
    if not __debug__:
        raise RuntimeError('Jedi target checks require Python assertions')
    with mission(args, 'hoth3', fixture=setup, d_npcfreeze=1, sv_fps=40) as server:
        party = Party(server, 2)
        host, guest = party.clients
        before = party.frames.copy()
        history = []
        far = 'setviewpos 820 -110 25 0'
        for client in party.clients:
            send(client, 'god')
        # setviewpos adds about 100 units of forward travel on this floor.
        send(host, far)
        send(guest, 'setviewpos 1940 48 25 0')
        party.pump(.7)
        server.command('set d_npcfreeze 0')

        def observe(stage, wanted, window, stable, valid, *, prior=None):
            start = int(party.latest[0][1])
            first = None
            deadline = time.monotonic() + window / 1000 + 5
            while time.monotonic() < deadline:
                # Leave room for the server's 620 ms query interval. Bracket
                # its target report with actual snapshot times in milliseconds.
                party.pump(.48)
                low = int(party.latest[0][1])
                npc, focus, origin = read_target(server.command('jar_squad'))
                party.pump(.07)
                high = int(party.latest[0][1])
                players = [tuple(map(float, party.latest[i][19].split(',')[:3])) for i in range(2)]
                distances = [round(math.dist(origin, p)) for p in players]
                row = dict(stage=stage, elapsed=[low-start, high-start], npc=npc, target=focus,
                           origin=origin, players=players, distances=distances, frames=party.frames.copy())
                history.append(row)
                (server.results / 'jedi-return.json').write_text(json.dumps(history, indent=2) + '\n')
                previous = history[-2]['frames'] if len(history) > 1 else before
                assert high > low and all(b > a for a, b in zip(previous, party.frames)), row
                assert npc == history[0]['npc'] and valid(*distances), row
                for client in party.clients:
                    actor, = [r for r in frame(client)[2] if r[0] == 'npc']
                    assert int(actor[1]) == npc and not int(actor[14]) & 258, actor
                    assert math.dist(origin, tuple(map(float, actor[5:8]))) < 12, (actor, row)
                assert all(p[0] < origin[0] for p in players), row
                assert focus == wanted or (first is None and focus == prior), row
                if high - start > window:
                    break
                if focus == wanted:
                    if first is None:
                        first = high
                    if not stable or low - first >= stable:
                        print(stage, 'seat', focus, 'first seen by', first-start, 'ms, sampled over',
                              max(0, low-first), 'ms, distances', distances, flush=True)
                        return
            raise AssertionError(('Jedi target window expired', stage, wanted, history[-3:]))

        observe('challenge', 1, 6500, 500, lambda h, g: h > 1100 and 90 < g < 220, prior=-1)
        # Both players stay alive, in the same PVS and outside the 220-unit
        # patrol trigger from here on. No attacks or scripted enemy changes.
        send(guest, 'setviewpos 1400 115 25 0')
        observe('withdraw', 1, 3500, 0, lambda h, g: h > 1100 and 600 < g < 800)
        send(host, 'setviewpos 1660 -110 25 0')
        observe('approach', 0, 16500, 500, lambda h, g: 340 < h < 550 and 600 < g < 800, prior=1)
        # The previous opponent is closer again. Check that the ordinary
        # choice still wins over a full 1-3 second reassessment interval.
        send(host, 'setviewpos 1220 -110 25 0')
        observe('hold', 0, 7000, 3500, lambda h, g: 600 < g < 800 and g + 75 < h < 1000)
        send(host, far)
        observe('return', 1, 7000, 500, lambda h, g: h > 1100 and 600 < g < 800, prior=0)
        assert 'MOD_TELEFRAG' not in party.log() and not party.entering
        assert all(b > a + 20 for a, b in zip(before, party.frames)), party.frames
        print('Snapshots', party.frames, flush=True)


if __name__ == '__main__':
    ensure_test_desktop()
    options = arguments()
    options.players = 4
    check(options)
