# SPDX-License-Identifier: GPL-2.0-only
"""Check distant disruptor recognition on two headless co-op connections.

Run through the shared playtest lock. Use --baseline with a build predating
defended beam acquisition. All hit, range and prior-opponent checks still run.
"""
import argparse
import json
import math
from pathlib import Path
import re
import time

from jar_test_desktop import ensure_test_desktop
from mp_arsenal_smoke import frame
from mp_campaign_play import Party, arena, mission
from mp_network_smoke import player_origin, send


LEVEL = 't1_surprise'  # Both players start with the standard disruptor kit.
TARGET = re.compile(r'NPC (\d+) target (-?\d+) action \w+ squad \d+ rank \d+ '
                    r'health (\d+)/\d+ weapon (\d+) origin (-?\d+) (-?\d+) (-?\d+)')


def setup(mod):
    # As in the patrol return test, keep normal Jedi decisions but no pursuit.
    # The name excludes this one authored actor from reinforcement spawns.
    folder = mod / 'ext_data/npcs'
    folder.mkdir(parents=True, exist_ok=True)
    (folder / 'beam_guard.npc').write_text(
        'beam_guard\n{\nplayerModel reborn\nclass CLASS_REBORN\n'
        'playerTeam TEAM_ENEMY\nenemyTeam TEAM_PLAYER\nweapon WP_SABER\n'
        'health 300\nFP_SABER_OFFENSE 2\nFP_SABER_DEFENSE 3\n'
        'walkSpeed 0\nrunSpeed 0\nvisrange 1024\n}\n', encoding='ascii')
    actor = '"NPC_type" "beam_guard" "NPC_targetname" "watch"'
    arena(mod, LEVEL, [('spawner', actor, 2200, 0)])


def cells(client):
    return int(client[2].request('campaignpack').split()[2])


def view(client):
    # Both reports read the same most recent native snapshot. "clash" is
    # EV_SABER_BLOCK, and "beam" is EV_DISRUPTOR_MAIN_SHOT with its shooter.
    _, _, rows = frame(client)
    actor, = [r for r in rows if r[0] == 'npc']
    assert actor[2] == '3' and not int(actor[14]) & 258, actor
    state = client[2].request('saberstate').split()
    assert state[0] == 'saberstate'
    sabers = [r.split(',') for r in state[10].split(';')]
    move, = [int(r[2]) for r in sabers if r[0] == 'actor' and r[1] == actor[1]]
    return dict(tick=int(state[1]), npc=int(actor[1]), position=list(map(float, actor[5:8])),
                yaw=float(actor[17]), holster=int(actor[15]), move=move,
                beams=[(int(r[1]), int(r[8]), *map(float, r[5:8])) for r in rows if r[0] == 'beam'],
                blocks=[(int(r[1]), *map(float, r[6:9])) for r in sabers if r[0] == 'clash'])


def observe(party):
    low = int(party.latest[0][1])
    row, = TARGET.findall(party.server.command('jar_squad'))
    npc, focus, hp, weapon, x, y, z = map(int, row)
    assert hp > 0 and weapon == 3 and focus in (-1, 0, 1), row
    party.pump(.1)
    peers = [view(c) for c in party.clients]
    origin = (x, y, z)
    assert all(p['npc'] == npc and math.dist(origin, p['position']) < 12 for p in peers), peers
    assert all(p['tick'] > low for p in peers), (low, peers)
    players = [player_origin(party.latest[i]) for i in range(2)]
    return dict(window=[low, max(p['tick'] for p in peers)], npc=npc, target=focus, hp=hp,
                position=origin, players=players, distances=[round(math.dist(origin, p)) for p in players],
                peers=peers)


def fire(party, shooter, point):
    client = party.clients[shooter]
    assert frame(client)[0] == 6
    before = [cells(c) for c in party.clients]
    party.controller = shooter
    party.command = 'gunshot 6 1 ' + ' '.join(map(str, point)) + ' 0 0 0 50'
    seen = [None, None]
    stop = time.monotonic() + 2
    while time.monotonic() < stop:
        party.pump(.02)
        if cells(client) < before[shooter]:
            party.command = 'move 0 0 0'
        for i, peer in enumerate(party.clients):
            if seen[i] is None:
                current = view(peer)
                if current['beams']:
                    seen[i] = current
        if all(seen):
            break
    party.command = 'move 0 0 0'
    party.pump(.4)
    spent = [n - cells(c) for n, c in zip(before, party.clients)]
    return dict(shooter=shooter, aim=point, spent=spent, peers=seen)


def check_shot(sample, baseline):
    stage, pre, shot, post = (sample[k] for k in ('stage', 'before', 'shot', 'after'))
    shooter = shot['shooter']
    assert pre['npc'] == post['npc'] and pre['distances'][shooter] > 1024
    assert post['distances'][shooter] > 1024
    assert not any(p['beams'] or p['blocks'] for p in pre['peers']), 'Old impact still present'
    assert shot['spent'] == [5 if i == shooter else 0 for i in range(2)], shot
    a, b = shot['peers']
    assert a and b and a['beams'] == b['beams'] and a['blocks'] == b['blocks'], shot
    assert len(a['beams']) == 1, shot
    beam, = a['beams']
    assert beam[1] == shooter, beam
    end = beam[2:]
    for before, peer, after in zip(pre['peers'], (a, b), post['peers']):
        assert before['tick'] < peer['tick'] <= after['tick'], peer
        assert peer['npc'] == pre['npc'] and math.dist(peer['position'], pre['position']) < 12, peer
        assert math.dist(peer['position'], pre['players'][shooter]) > 1024, peer
        x, y, _ = before['position']
        sx, sy, _ = pre['players'][shooter]
        bearing = math.atan2(sy-y, sx-x)
        facing = math.cos(math.radians(before['yaw']) - bearing)
        assert (facing < -.5 if stage == 'damage' else facing > .5), (stage, facing, before)
    if stage in ('miss', 'acquire'):
        assert min(pre['distances']) > 1024 and pre['target'] == -1, pre
    else:
        assert pre['target'] == 1 - shooter and pre['distances'][1-shooter] < 1024, pre
    if stage == 'miss':
        assert math.dist(end, pre['position']) > 150 and not a['blocks'], shot
        assert pre['hp'] == post['hp'] and post['target'] == -1, post
        return
    assert math.dist(end, pre['position']) < 48, (end, pre)
    if stage == 'damage':
        assert not a['blocks'] and post['hp'] < pre['hp'], sample
        return
    assert len(a['blocks']) == 1, ('No unique defense', sample)
    block, = a['blocks']
    # G_TempEntity snaps the beam and the block from the very same trace.
    # A near miss, a generic alert or a pain reaction cannot satisfy this.
    assert block[0] != beam[0] and block[1:] == end and pre['hp'] == post['hp'], sample
    expected = (-1 if baseline else shooter) if stage == 'acquire' else pre['target']
    assert post['target'] == expected, (stage, 'expected focus', expected, 'observed', post['target'])


def trial(args):
    with mission(args, LEVEL, fixture=setup, d_npcfreeze=1, sv_fps=40) as server:
        if args.hull:
            server.command('set d_projectileGhoul2Collision 0')
        p = Party(server, 2)
        first = p.frames.copy()
        host, guest = p.clients
        for seat, client in enumerate(p.clients):
            client[2].request('saberstate')
            send(client, 'god')
            p.controller = seat
            p.hold('gunshot 6 0 2200 0 30', .85)
            assert frame(client)[0] == 6 and cells(client) >= 10, seat

        # The patrol draws at 330 units and attacks at 220. After the
        # setviewpos impulse stops, prove that neither player drew aggro.
        send(host, 'setviewpos 350 170 25 0')
        start = 1810
        for _ in range(3):
            send(guest, f'setviewpos {start} 0 25 0')
            p.pump(.75)
            # Compensate for the launch impulse before releasing the AI.
            error = 1925 - round(player_origin(p.latest[1])[0])
            if abs(error) <= 32:
                break
            start += error
        else:
            raise AssertionError(('Could not reach the neutral watch distance', error))
        server.command('set d_npcfreeze 0')
        p.pump(1.1)
        wake = observe(p)
        assert wake['target'] == -1 and 220 < wake['distances'][1] < 330, wake
        assert all(peer['holster'] == 0 for peer in wake['peers']), wake
        send(guest, 'setviewpos 750 0 25 0')
        p.pump(.85)
        history = dict(baseline=args.baseline, hull=args.hull, wake=wake, shots=[])

        def record(stage, shooter):
            pre = observe(p)
            x, y, z = pre['position']
            point = (x, y + (400 if stage == 'miss' else 0), z+6)
            shot = fire(p, shooter, point)
            post = observe(p)
            sample = dict(stage=stage, before=pre, shot=shot, after=post, frames=p.frames.copy())
            history['shots'].append(sample)
            (server.results / 'beam.json').write_text(json.dumps(history, indent=2) + '\n', encoding='utf8')
            print(stage, 'shooter', shooter, 'distance', pre['distances'][shooter],
                  'health', pre['hp'], post['hp'], 'target', pre['target'], post['target'],
                  'blocks', [len(s['blocks']) if s else None for s in shot['peers']], flush=True)
            check_shot(sample, args.baseline)

        record('miss', 1)
        record('acquire', 1)
        # Establish a valid nearby opponent in both builds, including the
        # baseline where the first defended beam left the guard unengaged.
        send(guest, f'setviewpos {start+100} -55 25 0')
        p.pump(.85)
        challenge = observe(p)
        assert challenge['target'] == 1 and challenge['distances'][1] < 220, challenge
        history['challenge'] = challenge
        send(guest, 'setviewpos 1480 -85 25 0')
        p.pump(1.1)
        record('retain', 0)
        # Same weapon and defender. Shoot from behind the guard, outside
        # the forward block cone. This must produce a real loss of health.
        send(host, 'setviewpos 3770 70 25 180')
        p.pump(.85)
        record('damage', 0)
        assert not p.entering and 'MOD_TELEFRAG' not in p.log()
        assert all(b > a + 60 for a, b in zip(first, p.frames)), p.frames


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ('game-data', 'package', 'build', 'results'):
        parser.add_argument('--' + key, type=Path, required=True)
    parser.add_argument('--baseline', action='store_true', help='Expect the old missed acquisition only')
    parser.add_argument('--hull', action='store_true', help='Use native hull traces instead of Ghoul2 hits')
    options = parser.parse_args()
    if not __debug__:
        raise RuntimeError('Assertions required')
    ensure_test_desktop()
    options.players = 4
    options.results.mkdir(parents=True)
    trial(options)
