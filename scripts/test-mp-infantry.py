"""Verify multiplayer squad decisions, SP class dispatch and combat on remote snapshots."""
import argparse
import json
from pathlib import Path
import re
import struct

from jar_test_desktop import ensure_test_desktop
from mp_scenario_server import ROOT, scenario
from mp_network_smoke import SECTION_MAP, write_section_map, position_wire_client, aim, send, snapshot
from mp_arsenal_smoke import menu_command, frame, selected

# Verify the actual catalog, including variants and nonhuman models.
CARDS = {name: int(num) for num, name in re.findall(
    r'\{(\d+),2,1,"([^"]+)"', (ROOT/'codemp/game/jar_mp_catalog.h').read_text())}
CASES = {
    'stormtrooper': (44, 640, 5500),
    'imperial': (14, 420, 9800),
    'rodian': (40, 680, 12500),
    'assassin_droid': (56, 300, 6500),
    'hazardtrooper': (57, 640, 7100),
    'hazardtrooperofficer': (57, 570, 3600),
    'hazardtrooperconcussion': (57, 570, 3600),
    'rockettrooper2': (58, 660, 7700),
    'rockettrooper2officer': (58, 660, 7700),
    'saber_droid': (59, 43, 5400),
    # A recruit can pause for up to four seconds after each swing.
    # Observe three complete attempts after the wake-up animation.
    'saber_droid_training': (59, 43, 15800),
    'sand_creature': (60, 168, 6100),
    'sand_creature_fast': (60, 168, 6100),
    'tusken': (61, 82, 5500),
    'tuskensniper': (61, 680, 6200),
}


def units(client):
    return {int(row[1]): row for row in frame(client)[2] if row[0] == 'npc'}


def position(client, point, yaw=180):
    send(client, 'move 0 0 0')
    return position_wire_client(*client[1:3], point, yaw, 6)


def summon(client, name, point):
    before = set(units(client))
    position(client, point, 0)
    aim(*client[1:3], 0, pitch=15)
    menu_command(client, f'spawn {CARDS[name]}')
    snapshot(client, lambda _: len(units(client)) > len(before))
    actor, = set(units(client)) - before
    now = int(snapshot(client)[1])
    snapshot(client, lambda v: int(v[1]) > now + 500)
    return actor


def match(server, invulnerable):
    owner = server.join('Builder')
    guest = server.join('Guest')
    frame(owner)
    frame(guest)
    assert guest[2].request('watchlife') == 'watchlife'
    send(owner, 'god')
    send(owner, 'notarget')
    if invulnerable:
        send(guest, 'god')
    # No saber auto-blocks while observing the rifle and melee attacks.
    menu_command(guest, 'equip 69736479')
    selected(guest, 5)
    position(guest, (-900, 500, 24))
    server.command('set d_npcfreeze 1')
    return owner, guest


def observe(server, owner, guest, duration, *, movement=None):
    server.command('set d_npcfreeze 0')
    start = int(snapshot(guest)[1])
    next_ack = start
    capture, choices = [], []
    while True:
        view = snapshot(guest)
        now = int(view[1])
        elapsed = now - start
        if now >= next_ack:
            snapshot(owner, lambda state: int(state[1]) >= now - 100)
            send(owner, 'prime')
            send(guest, 'move 0 0 0')
            next_ack = now + 450
        if movement:
            movement(guest, elapsed, view)
        rows = frame(guest)[2]
        capture.append((elapsed, int(view[4]), units(guest),
                        [x for x in rows if x[0] in ('sniper', 'missile', 'beam')]))
        if not choices or elapsed >= choices[-1][0] + 1050:
            choices.append((elapsed, server.command('jar_squad')))
        if elapsed >= duration or int(view[4]) <= 0:
            break
    return capture, choices


def combat(args, name):
    npc_class, distance, duration = CASES[name]
    with scenario(args.game_data, args.build, args.results/name, SECTION_MAP,
                  write_section_map, g_spawnInvulnerability=0) as server:
        owner, guest = match(server, npc_class < 59)
        actor = summon(owner, name, (-250, 0, 24))
        if name in ('stormtrooper', 'hazardtrooper'):
            wing = summon(owner, name, (-250, 125, 24))
        original = units(owner)
        assert all(int(v[9]) == npc_class for v in original.values()), original
        x, y = map(float, original[actor][5:7])
        position(owner, (-800, 550, 24))
        position(guest, (x+distance, y, 24))

        def run(client, elapsed, view):
            # Walk up to the breach, then stop in reach during the bite.
            # A sustained run can legitimately clear the impact zone.
            if elapsed < 2100:
                dx = float(view[19].split(',')[0]) - x
                send(client, 'move 50 0 0' if dx > 64 else 'move 0 0 0')

        history, reports = observe(server, owner, guest, duration, movement=run if npc_class == 60 else None)
        states = [rows[actor] for _, _, rows, _ in history if actor in rows]
        attacks = {tuple(shot[:3]+shot[8:9]) for _, _, _, shots in history for shot in shots}
        points = [tuple(map(float, s[5:8])) for s in states]
        minimum = min(hp for _, hp, _, _ in history)
        details = dict(npc_class=npc_class, weapon=int(states[0][2]), events=len(attacks),
                       visible_frames=len(states), min_health=minimum,
                       height=round(max(p[2] for p in points)-min(p[2] for p in points), 1))
        print(name, details, flush=True)
        assert any('target 1 ' in text for _, text in reports), reports
        if name == 'stormtrooper':
            # A guard may move to clear their lane as the wing crosses it.
            assert any('action flank squad 2 rank 1' in text for _, text in reports), reports
            assert any('action guard squad 2 rank 0' in text for _, text in reports), reports
            flank = max(actor, wing)
            lateral = [float(rows[flank][6]) for _, _, rows, _ in history if flank in rows]
            assert max(lateral) - min(lateral) > 80, (min(lateral), max(lateral))
            assert attacks
        elif name == 'imperial':
            # An officer starts on patrol with the weapon put away.
            assert any(int(s[2]) == 4 for s in states), details
            assert any(shot[0] == 'missile' and int(shot[2]) == 4 for shot in attacks), attacks
        elif name == 'rodian':
            assert any(int(s[14]) & 1024 for s in states), details
            assert any(shot[0] == 'sniper' and int(shot[3]) == actor for shot in attacks), attacks
        elif npc_class == 56:
            assert any(int(s[10]) & 4096 for s in states)
            assert any(int(s[11]) & 4096 for s in states)
            assert attacks
        elif npc_class == 57:
            assert int(states[0][2]) > 0
            if name == 'hazardtrooper':
                for number in [actor, wing]:
                    poses = [rows[number] for _, _, rows, _ in history if number in rows]
                    assert any(int(s[12]) == 1543 for s in poses)
                    assert max(float(s[5]) for s in poses) > x + 40
                assert attacks
        elif npc_class == 58:
            assert details['height'] >= 72 and max(abs(p[1]) for p in points) > 64
            assert attacks
        elif npc_class == 59:
            assert any(int(s[15]) == 0 for s in states)
            # The saber droid has a single full-body track. A player
            # stance on the torso leaves only incidental blade contact.
            swings = {127, 131, 209, 281}
            strikes = [s for s in states if int(s[12]) in swings or int(s[13]) in swings]
            assert strikes and all(s[12] == s[13] for s in strikes)
            # The stationary target is on +X. Muzzle-based aim offsets
            # rotate short melee swings away from this target.
            assert max(abs((float(s[17]) + 180) % 360 - 180) for s in strikes) < 5
            first = states.index(strikes[0])
            assert any(s[12] == s[13] == '1324' for s in states[:first])
            assert any(int(s[12]) not in swings for s in states[first:]) or minimum <= 0
            hits = sum(a[1] - b[1] > 1 for a, b in zip(history, history[1:]))
            assert hits >= 2 or minimum <= 0, (hits, minimum)
            assert minimum < 114, details
        elif npc_class == 60:
            assert any(int(s[14]) & 256 for s in states)
            assert any(not (int(s[14]) & 256) for s in states)
            assert minimum < 114, details
        elif name == 'tuskensniper':
            assert any(int(s[14]) & 1024 for s in states)
            assert any(x[0] == 'sniper' and int(x[3]) == actor for x in attacks), attacks
            assert minimum < 114, details
        else:
            assert minimum < 117 and len({s[13] for s in states}) >= 2
        return details


def courtyard(mod):
    # Caulk wall for the visibility trial. The shared physics fixture
    # only sets SOLID. The eye trace uses the separate OPAQUE material bit.
    write_section_map(mod, wall=True)
    path = mod/'maps'/f'{SECTION_MAP}.bsp'
    data = bytearray(path.read_bytes())
    shader, = struct.unpack_from('<i', data, 16)
    assert data[shader:shader+21].startswith(b'textures/common/caulk')
    struct.pack_into('<I', data, shader+68, 0x8001)
    path.write_bytes(data)


def tactics(args, case):
    with scenario(args.game_data, args.build, args.results/case, SECTION_MAP,
                  courtyard, g_spawnInvulnerability=0) as server:
        owner, guest = match(server, True)
        start = (550, 222, 24) if case in ('cover', 'report') else (-300, 0, 24)
        number = summon(owner, 'stormtrooper', start)
        if case == 'report':
            wing = summon(owner, 'stormtrooper', (550, -182, 24))
            print('Squad starts', units(owner)[number][5:8], units(owner)[wing][5:8], flush=True)
        if case == 'cover':
            menu_command(owner, f'select {number}')
            view = snapshot(owner, lambda v: int(v[10]) == number and int(v[11]) > 0)
            token = int(view[11])
            menu_command(owner, f'npchealth 9 {token}')
            snapshot(owner)
        origin = tuple(map(float, units(owner)[number][5:8]))
        position(owner, (-850, 650, 24))
        point = {'cover': (1320, 222, 24), 'report': (1320, 222, 24),
                 'close': (104, 0, 24), 'switch': (795, 0, 24),
                 'quiet': (760, 0, 24), 'sound': (-155, -247, 24),
                 'pair': (370, 270, 24)}[case]
        position(guest, point, 90 if case == 'sound' else 180)
        if case == 'sound':
            # Cross behind the sentry without entering its visual cone.
            # Let setviewpos's brief forward impulse end first.
            for _ in range(25):
                send(guest, 'move 0 0 0')
                snapshot(guest)
        if case == 'pair':
            # A closer crouched player at the edge of the patrol's
            # sight must not hide the player directly in front of it.
            menu_command(owner, 'equip 69736479')
            selected(owner, 5)
            position(owner, (635, 0, 24))
            send(owner, 'notarget')
        if case in ('quiet', 'pair'):
            for _ in range(16):
                send(guest, 'move 0 0 -127')
                if case == 'pair':
                    send(owner, 'move 0 0 0')
                    snapshot(owner)
                crouched = snapshot(guest)
            assert int(crouched[19].split(',')[3]) <= 16, crouched[19]
        if case == 'switch':
            send(owner, 'notarget')
        server.command('set d_npcfreeze 0')
        captured = []
        for i in range(6 if case == 'quiet' else 4):
            now = int(snapshot(guest)[1])
            latest = []
            stop = now + (520 if i == 0 else 1040)
            while now < stop:
                view = snapshot(guest)
                now = int(view[1])
                latest = units(guest)
                # A sentry can look away while we crouch. Stand for a
                # second, then approach in the open until close enough
                # to be noticed even during the edge of a patrol scan.
                approach = case == 'quiet' and i >= 3 and (
                    float(view[19].split(',')[0]) > float(latest[number][5]) + 30)
                send(guest, 'move 127 0 0' if approach or (case == 'sound' and i == 0) else
                     'move 0 0 -127' if case == 'pair' or (case == 'quiet' and i < 2) else 'move 0 0 0')
            snapshot(owner, lambda state: int(state[1]) > now - 90)
            send(owner, 'prime')
            report = server.command('jar_squad')
            print(case, now, view[19], report.strip(), flush=True)
            captured.append(report)
            if case == 'switch' and i == 0:
                position(owner, (546, 65, 24))
        whole = ''.join(captured)
        print('Observed', case, number, origin, latest[number][5:8], flush=True)
        if case == 'close':
            assert 'action withdraw' in whole or float(latest[number][5]) < origin[0] - 50, whole
        elif case == 'cover':
            assert 'action cover' in whole and 'health 9/30' in whole, whole
        elif case == 'report':
            assert re.search(fr'NPC {wing} [^\n]* report [1-9]', whole), whole
        elif case == 'sound':
            assert re.search(fr'NPC {number} [^\n]* heard [1-9]', whole), whole
        elif case == 'switch':
            assert f'NPC {number} target 1 ' in captured[0] and f'NPC {number} target 0 ' in whole, whole
        elif case == 'pair':
            assert f'NPC {number} target 0 ' in captured[0], whole
        elif case == 'quiet':
            assert all(f'NPC {number} target -1 ' in row for row in captured[:2]), whole
            assert any(f'NPC {number} target 1 ' in row for row in captured[2:]), whole
        return dict(origin=origin, last=latest[number][5:8], decisions=captured)


SCENES = ['close', 'switch', 'quiet', 'pair', 'cover', 'report', 'sound']


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--game-data', required=True, type=Path)
    parser.add_argument('--build', required=True, type=Path)
    parser.add_argument('--results', required=True, type=Path)
    parser.add_argument('--cases', nargs='+', choices=list(CASES)+SCENES)
    args = parser.parse_args()
    ensure_test_desktop()
    report = {}
    for name in args.cases or list(CASES)+SCENES:
        report[name] = tactics(args, name) if name in SCENES else combat(args, name)
        (args.results/'infantry.json').write_text(json.dumps(report, indent=2)+'\n')


if __name__ == '__main__':
    main()
