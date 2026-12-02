"""Observe dedicated-server NPC orders through actual remote snapshots and player commands."""
import math

from mp_arsenal_smoke import frame
from mp_network_smoke import aim, await_state, position_wire_client, send, snapshot
from mp_npc_armor_smoke import click
from mp_npc_fire_mode_smoke import EMPLACED, PRIMARY, actors, inspect, refused
from mp_npc_loadout_smoke import clear_world, npc_weapons, spawn_shooter
from mp_npc_teams_smoke import ENEMY, PLAYER, prepare, set_team, watch

AUTONOMOUS, WAIT, FOLLOW = range(3)


def state(client):
    tag, token, rev, mode, distance, leader = client[2].request('order').split()
    assert tag == 'order'
    return int(token), int(rev), int(mode), float(distance), int(leader)


def read(client, token, mode, distance, leader):
    snapshot(client, lambda _: state(client)[0] == token and state(client)[2:] == (mode, distance, leader))
    return state(client)[1]


def edit(client, token, field, value, expected):
    revision = state(client)[1]
    click(client, f'{field} {revision} {value} {token}')
    new_revision = read(client, token, *expected)
    assert new_revision != revision
    return new_revision


def player_point(client, point):
    # A repeated destination can already exist in buffered UDP snapshots while
    # the other editor is active. Require an acknowledged different origin first.
    x, y, z = point
    # Send real idle input before teleporting, as a connected player would.
    # Reliable acknowledgements alone do not refresh the native AFK timer.
    snapshot(client)
    send(client, 'move 0 0 0')
    position_wire_client(*client[1:3], (x + 24, y, z), 180, 6)
    view = position_wire_client(*client[1:3], point, 180, 6)
    return tuple(map(float, view[19].split(',')[:3]))


def observe(observer, rcon, actor, duration, peers=(), quarry=None):
    start = int(snapshot(observer)[1])
    samples, shots = [], {}
    next_ack = start

    def record(view):
        nonlocal next_ack
        now = int(view[1])
        if now >= next_ack:
            # Normal clients acknowledge reliable Context updates while idle.
            # Drain each independent socket without adding movement or buttons.
            for peer in peers:
                snapshot(peer, lambda received: int(received[1]) >= now - 100)
                send(peer, 'prime')
            send(observer, 'prime')
            next_ack = now + 500
        entries = frame(observer)[2]
        position = next((tuple(map(float, row[5:8])) for row in entries
                         if row[0] == 'npc' and int(row[1]) == actor), None)
        assert position is not None, (actor, now)
        samples.append((now, position))
        for row in entries:
            if row[0] != 'missile' or int(row[8]) < start:
                continue
            origin = tuple(map(float, row[5:8]))
            if math.dist(position, origin) >= 90:
                continue
            alignment = None
            if quarry is not None:
                target = actors(observer)[quarry][1]
                delta = tuple(b - a for a, b in zip(origin, target))
                velocity = tuple(map(float, row[9:12]))
                assert int(row[2]) == 18 and abs(math.hypot(*velocity) - 1900) < 2
                alignment = sum(a * b for a, b in zip(delta, velocity)) / (math.hypot(*delta) * math.hypot(*velocity))
                assert alignment > .98, (origin, target, velocity, alignment)
            shots[int(row[8]), int(row[1])] = alignment
        return now >= start + duration

    rcon('set d_npcfreeze 0')
    await_state(*observer[1:3], 'snapshot', record, timeout=duration / 1000 + 8)
    rcon('set d_npcfreeze 1')
    return samples, shots


def still(observer, rcon, actor, peers):
    samples, shots = observe(observer, rcon, actor, 2400, peers)
    displacement = max(math.dist(samples[0][1], point) for _, point in samples)
    assert displacement <= 4 and not shots, (displacement, shots)
    return dict(elapsed_ms=samples[-1][0] - samples[0][0], max_displacement=round(displacement, 2), shots=0)


def travel(owner, guest, rcon, actor, goal, radius, extra=()):
    destination = player_point(guest, goal)
    player_point(owner, (-800, -420, 24))
    samples, shots = observe(owner, rcon, actor, 11000, (guest, *extra))
    distances = [(t, math.dist(point[:2], destination[:2])) for t, point in samples]
    initial, final = distances[0][1], distances[-1][1]
    tail = [distance for t, distance in distances if t >= distances[-1][0] - 800]
    assert initial - final > 60 and abs(final - radius) <= 15, (initial, final, radius, destination, samples[::20])
    assert max(tail) - min(tail) <= 4 and not shots, (tail, shots)
    return dict(initial=round(initial, 1), settled=round(final, 1), standoff=radius,
                settled_variation=round(max(tail) - min(tail), 1))


def defend(owner, guest, late, rcon, actor, token):
    # Keep the issuer still. A second NPC, expressly ordered to wait, gives the
    # follower a clear valid hostile without contributing any bullets of its own.
    x, y, _ = actors(owner)[actor][1]
    target, target_token, _ = spawn_shooter(owner, (x + 10, y + 220, 24))
    menu = read(owner, target_token, AUTONOMOUS, 0, -1)
    click(owner, f'npcorder {menu} {WAIT} {target_token}')
    read(owner, target_token, WAIT, 0, -1)
    click(owner, f'npchealth 5000 {target_token}')
    inspect(owner, actor, PRIMARY)
    set_team(owner, token, 'npctarget', PLAYER, ENEMY, (PLAYER, ENEMY))
    player_point(owner, (-800, -420, 24))
    samples, shots = observe(owner, rcon, actor, 3200, (guest, late), quarry=target)
    drift = max(math.dist(samples[0][1], point) for _, point in samples)
    assert shots and drift <= 4, (samples[::10], shots, actors(owner)[target], npc_weapons(owner))
    click(owner, 'undo')
    snapshot(owner, lambda _: target not in npc_weapons(owner))
    inspect(owner, actor, PRIMARY)
    set_team(owner, token, 'npctarget', ENEMY, PLAYER, (PLAYER, PLAYER))
    read(owner, token, FOLLOW, 0, guest[3]['slot'])
    return dict(volleys=len(shots), min_alignment=round(min(shots.values()), 4), max_displacement=round(drift, 2))


def special_controllers(clients, rcon):
    owner = clients[0]
    result = {}
    for label, catalog in (('Kyle cinematic', 37572814), ('Phase Warden', 3013)):
        clear_world(clients, rcon)
        player_point(owner, (0, 0, 24))
        aim(*owner[1:3], 0, pitch=15)
        click(owner, f'spawn {catalog}')
        snapshot(owner, lambda _: len(npc_weapons(owner)) == 1)
        member, = npc_weapons(owner)
        click(owner, f'select {member}')
        data = snapshot(owner, lambda f: int(f[10]) == member and int(f[12]) == catalog)
        token = int(data[11])
        assert state(owner)[0] == 0
        refused(owner, f'npcorder 0 1 {token}', 'Orders require a living NPC with available movement controls.')
        result[label] = 'native controller retained'
    clear_world(clients, rcon)
    return result


def check_npc_orders(clients, world, join_late):
    owner, guest = clients
    rcon, _ = world
    rcon('set d_npcfreeze 1')
    specialists = special_controllers(clients, rcon)
    actor, token = prepare(clients, rcon)
    revision = read(owner, token, AUTONOMOUS, 0, -1)
    denied = f'npcorder {revision} {FOLLOW} {token}'
    refused(owner, denied, "Set the NPC's allegiance")
    snapshot(guest, lambda _: npc_weapons(guest).get(actor) == EMPLACED)
    guest_token = inspect(guest, actor, PRIMARY)
    read(guest, guest_token, AUTONOMOUS, 0, -1)
    rcon('set jar_sharedEditing 0')
    refused(guest, f'npcorder {revision} {WAIT} {guest_token}', 'Selection changed')
    rcon('set jar_sharedEditing 1')
    changed = edit(owner, token, 'npcorder', WAIT, (WAIT, 0, -1))
    assert changed != revision
    refused(owner, f'npcdistance {revision} 900 {token}', 'NPC order changed. Check the current settings.')
    player_point(guest, (880, -470, 24))
    player_point(owner, (940, -580, 24))
    held = still(owner, rcon, actor, (guest,))

    inspect(owner, actor, PRIMARY)
    click(owner, f'revert {token}')
    read(owner, token, AUTONOMOUS, 0, -1)
    shooting = watch(clients, rcon, actor, 'player')
    inspect(owner, actor, PRIMARY)
    set_team(owner, token, 'npcteam', ENEMY, PLAYER, (PLAYER, PLAYER))
    # The guest issues this order to an NPC owned by the other player.
    inspect(guest, actor, PRIMARY)
    edit(guest, guest_token, 'npcdistance', 240, (AUTONOMOUS, 240, -1))
    edit(guest, guest_token, 'npcorder', FOLLOW, (FOLLOW, 240, guest[3]['slot']))
    broad = travel(owner, guest, rcon, actor, (900, 460, 24), 240)
    late = join_late()
    snapshot(late, lambda _: actor in actors(late))
    late_token = inspect(late, actor, PRIMARY)
    read(late, late_token, FOLLOW, 240, guest[3]['slot'])
    player_point(late, (-630, 640, 24))

    # Returning the stored distance to zero should use the normal native range.
    inspect(guest, actor, PRIMARY)
    edit(guest, guest_token, 'npcdistance', 0, (FOLLOW, 0, guest[3]['slot']))
    default = travel(owner, guest, rcon, actor, (260, -590, 24), 112, (late,))
    reverse = travel(owner, guest, rcon, actor, (860, 490, 24), 112, (late,))
    guard = defend(owner, guest, late, rcon, actor, token)
    inspect(owner, actor, PRIMARY)
    set_team(owner, token, 'npcteam', PLAYER, ENEMY, (ENEMY, PLAYER))
    player_point(guest, (870, -440, 24))
    player_point(owner, (930, -550, 24))
    unaligned = still(owner, rcon, actor, (guest, late))
    inspect(owner, actor, PRIMARY)
    set_team(owner, token, 'npcteam', ENEMY, PLAYER, (PLAYER, PLAYER))
    inspect(guest, actor, PRIMARY)
    read(guest, guest_token, FOLLOW, 0, guest[3]['slot'])
    player_point(guest, (950, 650, 24))
    player_point(owner, (-900, -470, 24))

    def after_disconnect():
        inspect(owner, actor, PRIMARY)
        read(owner, token, FOLLOW, 0, -1)
        player_point(owner, (-900, -470, 24))
        return still(owner, rcon, actor, (late,))

    return dict(native_specialists=specialists, stale_denied=True, guest_denied=True, hostile_follow_denied=True,
                wait=held, autonomous_after_revert=shooting, followed_guest=broad, default_follow=default, reverse_default=reverse,
                late_join=True, defended_standoff=guard, unaligned_leader=unaligned), after_disconnect
