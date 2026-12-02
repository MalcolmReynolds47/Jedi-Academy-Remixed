"""Verify ordinary NPC armor, including real weapon impacts, through emitted server state."""
import math
import time

from mp_arsenal_smoke import frame, menu_command, selected
from mp_network_smoke import aim, position_wire_client, send, snapshot, step
from mp_npc_fire_mode_smoke import actors, inspect, refused
from mp_npc_loadout_smoke import clear_world, npc_weapons, spawn_shooter
from mp_world_smoke import decode

TURRET_CARD = 77104763


def click(client, command):
    # A slow observer may still have old snapshots buffered after live
    # combat. Space real requests as well as snapshot timestamps.
    time.sleep(.14)
    menu_command(client, command)


def armor(client):
    tag, token, actor, hp, amount = client[2].request('armor').split()
    assert tag == 'armor'
    return tuple(map(int, (token, actor, hp, amount)))


def expect(client, token, actor, amount):
    snapshot(client, lambda _: armor(client)[:2] == (token, actor) and armor(client)[3] == amount)
    return armor(client)[2:]


def modify(client, token, actor, before, after):
    click(client, f'npcarmor {before} {after} {token}')
    return expect(client, token, actor, after)


def hit(owner, victim):
    # Accept exactly one player-origin primary bolt, then release the trigger
    # before a second shot. Let its full flight finish before reading armor.
    x, y, z = actors(owner)[victim][1]
    view = position_wire_client(*owner[1:3], (x + 440, y, 24), 180, 6)
    target = f'{x} {y} {z + 9}'
    # After Context use the idle client can be several native fire intervals
    # behind. Catch up with buttons released before sending a single press.
    view = step(owner, view, f'gunshot 28 0 {target}')
    ready = int(view[1]) + 500
    while int(view[1]) < ready:
        view = step(owner, view, f'gunshot 28 0 {target}')
    start = int(view[1])
    view = step(owner, view, f'gunshot 28 1 {target}')
    view = step(owner, view, f'gunshot 28 0 {target}')

    def missiles():
        return [e for e in frame(owner)[2] if e[0] == 'missile' and int(e[2]) == 18
                and int(e[8]) >= start and abs(math.hypot(*map(float, e[9:12])) - 2350) < 2]

    snapshot(owner, lambda _: bool(missiles()))
    bolts = missiles()
    assert len(bolts) == 1, ('Expected a single Turret Blaster shot', bolts)
    snapshot(owner, lambda f: int(f[1]) >= int(view[1]) + 450)
    return dict(missile=int(bolts[0][1]), launch=int(bolts[0][8]))


def check_shields(clients, rcon):
    owner = clients[0]
    result = {}
    for name, catalog in (('Galak Mech', 38088277), ('Swoop', 4001)):
        clear_world(clients, rcon)
        position_wire_client(*owner[1:3], (0, 0, 24), 0, 6)
        aim(*owner[1:3], 0, pitch=15)
        click(owner, f'spawn {catalog}')
        snapshot(owner, lambda _: len(npc_weapons(owner)) == 1)
        member, = npc_weapons(owner)
        click(owner, f'select {member}')
        snapshot(owner, lambda f: int(f[10]) == member and int(f[12]) == catalog)
        token, actor, hp, value = armor(owner)
        assert token > 0 and actor == member and value == -1, (name, hp, value)
        click(owner, f'npcarmor 0 41 {token}')
        click(owner, f'select {member}')
        snapshot(owner, lambda f: int(f[10]) == member and int(f[12]) == catalog)
        assert armor(owner)[3] == -1
        result[name] = value
    return result


def check_npc_armor(clients, world, join_late):
    owner, guest = clients
    rcon, directory = world
    rcon('set d_npcfreeze 1')
    for client in clients:
        send(client, 'notarget')
        frame(client)
    actor, token, weapon = spawn_shooter(owner, (0, 0, 24))
    native = expect(owner, token, actor, 0)
    # Two users see the same base value. A server with shared editing disabled
    # must reject an otherwise well-formed request from the guest.
    snapshot(guest, lambda _: npc_weapons(guest).get(actor) == weapon)
    gtoken = inspect(guest, actor, 0)
    rcon('set jar_sharedEditing 0')
    refused(guest, f'npcarmor 0 39 {gtoken}', 'Selection changed')
    rcon('set jar_sharedEditing 1')
    inspect(owner, actor, 0)
    modify(owner, token, actor, 0, 2147483647)
    rcon('set d_npcfreeze 0')
    start = int(snapshot(owner)[1])
    snapshot(owner, lambda f: int(f[1]) >= start + 2200)
    rcon('set d_npcfreeze 1')
    inspect(owner, actor, 0)
    expect(owner, token, actor, 2147483647)
    click(owner, f'revert {token}')
    expect(owner, token, actor, 0)
    click(owner, f'equip {TURRET_CARD}')
    selected(owner, 28)
    modify(owner, token, actor, 0, 58)
    refused(owner, f'npcarmor 0 100 {token}', 'NPC armor changed. Check the current amount.')
    before = expect(owner, token, actor, 58)
    position_wire_client(*guest[1:3], (-750, 400, 24), 180, 6)
    first_shot = hit(owner, actor)
    inspect(owner, actor, 0)
    hp, balance = armor(owner)[2:]
    assert hp == before[0] and 0 < balance <= before[1] - 8, (before, hp, balance)
    refused(owner, f'revert {token}', 'Revert requires an unchanged property')
    expect(owner, token, actor, balance)

    click(owner, f'copy {token}')
    position_wire_client(*owner[1:3], (0, 550, 24), 0, 6)
    aim(*owner[1:3], 0, pitch=15)
    click(owner, f'paste {token}')
    snapshot(owner, lambda _: list(npc_weapons(owner).values()) == [weapon] * 2)
    clone, = set(npc_weapons(owner)) - {actor}
    copy_token = inspect(owner, clone, 0)
    expect(owner, copy_token, clone, balance)
    copy_hp, _ = modify(owner, copy_token, clone, balance, 1)
    second_shot = hit(owner, clone)
    inspect(owner, clone, 0)
    after_hp, _ = expect(owner, copy_token, clone, 0)
    assert 0 < after_hp < copy_hp, (copy_hp, after_hp)

    late = join_late()
    joined = (owner, guest, late)
    snapshot(late, lambda _: list(npc_weapons(late).values()) == [weapon] * 2)
    for member, amount in ((actor, balance),(clone, 0)):
        lid = inspect(late, member, 0)
        expect(late, lid, member, amount)
    assert '2 objects' in rcon('jar_world_save npcarmor')
    stored = decode(directory / 'npcarmor.0.jrw')['npc_armor']
    assert sorted(stored.values()) == [0, balance], stored
    clear_world(joined, rcon)
    assert 'Loaded npcarmor' in rcon('jar_world_load npcarmor')
    snapshot(late, lambda _: list(npc_weapons(late).values()) == [weapon] * 2)
    restored = []
    for member in npc_weapons(late):
        lid = inspect(late, member, 0)
        snapshot(late, lambda _: armor(late)[:2] == (lid, member) and armor(late)[3] >= 0)
        restored.append(armor(late)[3])
    assert sorted(restored) == [0, balance], restored
    return dict(native=native, upper_bound_held_ms=2200, upper_bound=2147483647,
                stale_apply_denied=True, denied_guest=True, unspent_reverted=True, spent_revert_denied=True,
                protected=dict(before=before, after=(hp, balance), **first_shot),
                depleted=dict(before=(copy_hp, 1), after=(after_hp, 0), **second_shot),
                copied_balance=balance, persisted=stored, late_join=True, restored=sorted(restored),
                shield_exclusions=check_shields(joined, rcon))
