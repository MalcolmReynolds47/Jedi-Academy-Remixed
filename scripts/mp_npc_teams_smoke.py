"""Observe a native NPC switching from hostile players to a hostile NPC."""
import math

from mp_arsenal_smoke import frame, menu_command, selected
from mp_network_smoke import aim, await_state, position_wire_client, send, snapshot
from mp_npc_ammo_smoke import ammo_state, edit
from mp_npc_fire_mode_smoke import EMPLACED, PRIMARY, assign, inspect, refused
from mp_npc_loadout_smoke import clear_world, equip_shooter, npc_weapons, spawn_shooter
from mp_world_smoke import decode

FREE, ENEMY, PLAYER, NEUTRAL = range(4)


def teams(client):
    tag, token, faction, target = client[2].request('npcteams').split()
    assert tag == 'npcteams'
    return tuple(map(int, (token, faction, target)))


def show(client, expected):
    snapshot(client, lambda _: teams(client) == expected)


def set_team(client, token, field, old, value, expected):
    menu_command(client, f'{field} {old} {value} {token}')
    show(client, (token, *expected))


def factions(client):
    return {int(e[1]): int(e[8]) for e in frame(client)[2] if e[0] == 'npc'}


def watch(clients, rcon, actor, mode, quarry=None):
    owner, observer = clients[:2]
    # The new ally follows its owner. Keep that route below the line
    # of fire so the next target stays in the trooper's field of view.
    player_points = ((660, -95, 24), (630, -220, 24), (660, -280, 24))
    for client, origin in zip(clients, player_points):
        # Spawning uses the probe's aim command, which selects the saber.
        # Equip after aiming so a reflected shot cannot kill the actor.
        if frame(client)[0] != 5:
            menu_command(client, 'equip 69736479')
        selected(client, 5)
        send(client, 'move 0 0 0')
        position_wire_client(*client[1:3], origin, 180, 6)
    # Advance the observer to a fresh acknowledged position before NPCs move.
    x, y, z = player_points[1]
    position_wire_client(*observer[1:3], (x + 10, y, z), 180, 6)
    first = int(snapshot(observer)[1])
    shots = {}
    next_ack = first

    def collect(view):
        nonlocal next_ack
        now = int(view[1])
        if now >= next_ack:
            # Context subscribers must drain and acknowledge the server's
            # reliable pose updates even while another client observes fire.
            for peer in clients:
                if peer is not observer:
                    snapshot(peer, lambda received: int(received[1]) >= now - 100)
                send(peer, 'prime')
            next_ack = now + 500
        entries = frame(observer)[2]
        npcs = {int(e[1]): tuple(map(float, e[5:8])) for e in entries if e[0] == 'npc'}
        if actor not in npcs:
            return False
        for e in entries:
            if e[0] != 'missile' or int(e[2]) != 18 or int(e[8]) < first:
                continue
            origin, velocity = tuple(map(float, e[5:8])), tuple(map(float, e[9:12]))
            if math.dist(origin, npcs[actor]) > 90 or abs(math.hypot(*velocity)-1900) > 2:
                continue
            assert mode != 'quiet', (mode, e, npcs)
            def alignment(point):
                offset = tuple(b-a for a,b in zip(origin,point))
                return sum(a*b for a,b in zip(velocity,offset)) / (math.hypot(*velocity)*math.hypot(*offset))
            player_cos = max(alignment(point) for point in player_points[:len(clients)])
            npc_cos = alignment(npcs[quarry]) if quarry in npcs else -1
            wanted, other = (player_cos, npc_cos) if mode == 'player' else (npc_cos, player_cos)
            assert wanted > .98 and wanted > other + .04, (mode, wanted, other, origin, velocity, npcs)
            shots[int(e[8])] = dict(entity=int(e[1]), cosine=round(wanted, 4))
        return int(view[1]) >= first + 3200 if mode == 'quiet' else len(shots) >= 1

    rcon('set d_npcfreeze 0')
    await_state(*observer[1:3], 'snapshot', collect, timeout=20)
    rcon('set d_npcfreeze 1')
    return dict(mode=mode, shots=shots, elapsed=int(snapshot(observer)[1])-first)


def prepare(clients, rcon):
    rcon('set d_npcfreeze 1')
    for client in clients:
        send(client, 'god')
        frame(client)
    actor, token, _ = spawn_shooter(clients[0], (0, 0, 24))
    equip_shooter(clients[0], actor, token, EMPLACED)
    assign(clients[0], token, EMPLACED, PRIMARY)
    return actor, token


def check_npc_teams(clients, world, join_late):
    owner, guest = clients
    rcon, directory = world
    actor, token = prepare(clients, rcon)
    show(owner, (token, ENEMY, PLAYER))
    # The same native trooper type can be an otherwise harmless live target.
    dummy, dummy_token, _ = spawn_shooter(owner, (640, 235, 24))
    equip_shooter(owner, dummy, dummy_token, EMPLACED)
    menu_command(owner, f'npchealth 5000 {dummy_token}')
    count = ammo_state(owner)[-1]
    edit(owner, f'npcsupply {EMPLACED} 1 {dummy_token}', (dummy_token, EMPLACED, 0, 1, count))
    edit(owner, f'npcammo {EMPLACED} {count} 0 {dummy_token}', (dummy_token, EMPLACED, 0, 1, 0))
    set_team(owner, dummy_token, 'npctarget', PLAYER, NEUTRAL, (ENEMY, NEUTRAL))
    first = watch(clients, rcon, actor, 'player', dummy)
    inspect(owner, actor, PRIMARY)
    guest_token = inspect(guest, actor, PRIMARY)
    rcon('set jar_sharedEditing 0')
    refused(guest, f'npcteam {ENEMY} {FREE} {guest_token}', 'Selection changed')
    rcon('set jar_sharedEditing 1')
    refused(owner, f'npctarget {FREE} {NEUTRAL} {token}', 'team setting changed')
    set_team(owner, token, 'npcteam', ENEMY, PLAYER, (PLAYER, PLAYER))
    snapshot(guest, lambda _: factions(guest).get(actor) == PLAYER)
    quiet = watch(clients, rcon, actor, 'quiet', dummy)
    inspect(owner, actor, PRIMARY)
    set_team(owner, token, 'npctarget', PLAYER, ENEMY, (PLAYER, ENEMY))
    menu_command(owner, f'revert {token}')
    show(owner, (token, PLAYER, PLAYER))
    set_team(owner, token, 'npctarget', PLAYER, ENEMY, (PLAYER, ENEMY))
    second = watch(clients, rcon, actor, 'npc', dummy)

    inspect(owner, actor, PRIMARY)
    menu_command(owner, f'copy {token}')
    position_wire_client(*owner[1:3], (-500, 550, 24), 0, 6)
    aim(*owner[1:3], 0, pitch=15)
    menu_command(owner, f'paste {token}')
    snapshot(owner, lambda _: list(npc_weapons(owner).values()) == [EMPLACED] * 3)
    clone, = set(npc_weapons(owner)) - {actor, dummy}
    duplicate_token = inspect(owner, clone, PRIMARY)
    show(owner, (duplicate_token, PLAYER, ENEMY))
    assert '3 objects' in rcon('jar_world_save npcteams')
    records = decode(directory / 'npcteams.0.jrw')['npc_teams']
    assert sorted((x['overrides'], x['faction'], x['target']) for x in records.values()) == [
        (2, None, NEUTRAL), (3, PLAYER, ENEMY), (3, PLAYER, ENEMY)]
    late = join_late()
    snapshot(late, lambda _: sorted(factions(late).values()) == [ENEMY, PLAYER, PLAYER] and
             list(npc_weapons(late).values()) == [EMPLACED] * 3)
    late_token = inspect(late, clone, PRIMARY)
    show(late, (late_token, PLAYER, ENEMY))
    joined = (owner, guest, late)
    clear_world(joined, rcon)
    assert 'Loaded npcteams' in rcon('jar_world_load npcteams')
    snapshot(late, lambda _: sorted(factions(late).values()) == [ENEMY, PLAYER, PLAYER] and
             list(npc_weapons(late).values()) == [EMPLACED] * 3)
    for member, faction in factions(late).items():
        member_token = inspect(late, member, 0 if faction == ENEMY else PRIMARY)
        show(late, (member_token, faction, NEUTRAL if faction == ENEMY else ENEMY))
    return dict(hostile=first, friendly=quiet, retargeted=second, guest_denied=True, stale_denied=True,
                revert=True, clone=clone, saved=records, late_join=True, restored=True)
