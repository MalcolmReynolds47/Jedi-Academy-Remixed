"""Exercise multiplayer NPC loadouts through the same commands and snapshots as the Context menu."""
from mp_arsenal_smoke import frame, menu_command
from mp_network_smoke import aim, await_state, position_wire_client, snapshot
from mp_world_smoke import decode

STORMTROOPER = 36798905
PRISM = 21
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

    # Only the restored NPCs can fire. Group bolts by muzzle and launch time,
    # then require three distinct velocities to prove this was one Prism shot.
    # Both copies face east on restoration. Place a target ahead of them to
    # exercise firing independently of patrol turns and rearward detection.
    position_wire_client(*owner[1:3], (950, 0, 24), 180, 6)
    position_wire_client(*guest[1:3], (900, 260, 24), 180, 6)
    rcon('set d_npcfreeze 0')

    def volley():
        shots = {}
        for e in frame(guest)[2]:
            if e[0] == 'missile' and int(e[2]) == 7:
                shots.setdefault(tuple(e[5:9]), {})[tuple(e[9:12])] = int(e[1])
        return next((sorted(group.values()) for group in shots.values() if len(group) >= 3), [])

    await_state(*guest[1:3], 'snapshot', lambda _: volley(), timeout=15)
    return dict(spawned=actor, native_weapon=native, equipped_weapon=PRISM, shared_guest_edit=True,
                private_guest_edit_rejected=True, late_join_gun=True, copied_npcs=copies,
                restored_npcs=restored, prism_missiles=volley())
