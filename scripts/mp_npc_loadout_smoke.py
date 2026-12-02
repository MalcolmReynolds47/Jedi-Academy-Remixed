"""Exercise multiplayer NPC loadouts through the same commands and snapshots as the Context menu."""
import math

from mp_arsenal_smoke import frame, menu_command
from mp_network_smoke import aim, await_state, position_wire_client, snapshot
from mp_world_smoke import decode

STORMTROOPER = 36798905
PRISM = 21
BLOOM = 23
PISTOL = 4


def npc_weapons(client):
    return {int(e[1]): int(e[2]) for e in frame(client)[2] if e[0] == 'npc'}


def loadout_ack(client):
    tag, identity, weapon = client[2].request('loadout').split()
    assert tag == 'loadout'
    return int(identity), int(weapon)


def select(client, actor, weapon):
    menu_command(client, f'select {actor}')
    selected = snapshot(client, lambda f: int(f[10]) == actor and int(f[11]) and int(f[12]) == STORMTROOPER)
    identity = int(selected[11])
    snapshot(client, lambda _: loadout_ack(client) == (identity, weapon))
    return identity


def observe_volleys(client):
    prism = []
    seeds = {}
    blooms = {}
    bloom = None

    def observe(_):
        nonlocal prism, bloom
        split = {}
        for e in frame(client)[2]:
            if e[0] != 'missile':
                continue
            number, weapon = int(e[1]), int(e[2])
            origin, launched = tuple(map(float, e[5:8])), int(e[8])
            velocity = tuple(map(float, e[9:12]))
            key = launched, origin
            if weapon == 7:
                split.setdefault(key, {})[velocity] = number
            elif weapon == 10:
                speed = math.hypot(*velocity)
                if abs(speed - 780) < 2:
                    seeds[number, launched] = origin, velocity
                elif abs(speed - 1250) < 2:
                    blooms.setdefault(key, {})[velocity] = number
        if not prism:
            prism = next((sorted(group.values()) for group in split.values() if len(group) == 3), [])
        for (burst_time, burst_origin), bolts in blooms.items():
            if len(bolts) != 8:
                continue
            for (seed, seed_time), (start, velocity) in seeds.items():
                delay = burst_time - seed_time
                if 230 <= delay <= 300:
                    expected = [p + v * delay / 1000 for p, v in zip(start, velocity)]
                    if math.dist(expected, burst_origin) < 30:
                        bloom = dict(seed=seed, delay_ms=delay, bolts=sorted(bolts.values()))
                        return bool(prism)
        return False

    await_state(*client[1:3], 'snapshot', observe, timeout=20)
    return prism, bloom


def check_npc_loadout(clients, save, join_late):
    owner, guest = clients
    rcon, directory = save
    # Keep the shooter stationary until everyone has inspected the weapon.
    rcon('set d_npcfreeze 1')
    position_wire_client(*guest[1:3], (0, -400, 24), 90, 6)
    position_wire_client(*owner[1:3], (0, 0, 24), 0, 6)
    aim(*owner[1:3], 0, pitch=15)
    for client in clients:
        frame(client)
    menu_command(owner, f'spawn {STORMTROOPER}')
    snapshot(owner, lambda f: f[42] == '1' and len(npc_weapons(owner)) == 1)
    actor, = npc_weapons(owner)
    snapshot(owner, lambda _: 0 < npc_weapons(owner).get(actor, 0) < PRISM)
    native = npc_weapons(owner)[actor]
    identity = select(owner, actor, native)
    menu_command(owner, f'npcweapon {PRISM} {identity}')
    snapshot(owner, lambda _: loadout_ack(owner) == (identity, PRISM) and npc_weapons(owner).get(actor) == PRISM)
    snapshot(guest, lambda _: npc_weapons(guest).get(actor) == PRISM)
    # First prove the exact guest command succeeds, then revoke sharing while
    # that guest still has the actor selected. Reusing its token must now fail.
    guest_id = select(guest, actor, PRISM)
    menu_command(guest, f'npcweapon {PISTOL} {guest_id}')
    snapshot(owner, lambda _: npc_weapons(owner).get(actor) == PISTOL)
    menu_command(owner, f'npcweapon {PRISM} {identity}')
    snapshot(guest, lambda _: npc_weapons(guest).get(actor) == PRISM)
    rcon('set jar_sharedEditing 0')
    menu_command(guest, f'npcweapon {PISTOL} {guest_id}')
    start = int(snapshot(owner)[1])
    def check_denied(f):
        assert npc_weapons(owner).get(actor) == PRISM, "Guest edited another player's NPC after sharing was disabled"
        return int(f[1]) >= start + 500
    snapshot(owner, check_denied)

    late = join_late()
    frame(late)
    snapshot(late, lambda _: npc_weapons(late).get(actor) == PRISM)
    # Copy the selected actor and paste onto clear floor away from its source.
    menu_command(owner, f'copy {identity}')
    aim(*owner[1:3], 90, pitch=15)
    menu_command(owner, f'paste {identity}')
    for client in (owner, guest, late):
        snapshot(client, lambda _: len(npc_weapons(client)) == 2 and set(npc_weapons(client).values()) == {PRISM})
    copies = sorted(npc_weapons(owner))
    assert '2 objects' in rcon('jar_world_save npcgear')
    journal = decode(directory / 'npcgear.0.jrw')
    assert [node[0] for node in journal['nodes']] == [STORMTROOPER, STORMTROOPER]
    assert journal['npc_loadouts'] == {0: PRISM, 1: PRISM}, journal['npc_loadouts']
    assert 'world cleared' in rcon('jar_world_clear')
    for client in (owner, guest, late):
        snapshot(client, lambda _: not npc_weapons(client))
    assert 'Loaded npcgear' in rcon('jar_world_load npcgear')
    for client in (owner, guest, late):
        snapshot(client, lambda _: len(npc_weapons(client)) == 2 and set(npc_weapons(client).values()) == {PRISM})
    restored = sorted(npc_weapons(owner))

    # Keep one restored Prism and rearm its partner with the Bloom Launcher.
    # The fixture's east-facing shooters have clear sight of three idle players.
    bloom_actor = restored[1]
    restored_identity = select(owner, bloom_actor, PRISM)
    menu_command(owner, f'npcweapon {BLOOM} {restored_identity}')
    snapshot(guest, lambda _: npc_weapons(guest).get(bloom_actor) == BLOOM)
    position_wire_client(*owner[1:3], (950, 0, 24), 180, 6)
    position_wire_client(*guest[1:3], (900, 260, 24), 180, 6)
    position_wire_client(*late[1:3], (950, -220, 24), 180, 6)
    rcon('set d_npcfreeze 0')
    prism, bloom = observe_volleys(guest)
    return dict(spawned=actor, native_weapon=native, equipped_weapon=PRISM, shared_guest_edit=True,
                private_guest_edit_rejected=True, late_join_gun=True, copied_npcs=copies,
                restored_npcs=restored, prism_missiles=prism, bloom_actor=bloom_actor, bloom=bloom)
