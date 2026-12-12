"""Verify finite NPC ammo with exclusive, weapon-specific projectile observations."""
import math

from mp_arsenal_smoke import frame, menu_command, selected
from mp_network_smoke import aim, await_state, position_wire_client, send, snapshot
from mp_npc_fire_mode_smoke import ALTERNATE, DISRUPTOR, EMPLACED, PRIMARY, actors, assign, firing_positions, inspect, observer_time, refused
from mp_npc_loadout_smoke import clear_world, equip_shooter, npc_weapons, spawn_shooter
from mp_world_smoke import decode


def prepare_observer(client):
    send(client, 'god')
    equip_observer(client)


def equip_observer(client):
    menu_command(client, 'equip 74417838')
    selected(client, 20)  # Toolgun, no automatic deflection


def ammo_state(client):
    tag, token, gun, fire, manual, count = client[2].request('loadoutammo').split()
    assert tag == 'loadoutammo'
    return tuple(map(int, (token, gun, fire, manual, count)))


def edit(client, command, expected):
    menu_command(client, command)
    snapshot(client, lambda _: ammo_state(client) == expected)


def observe_combat(clients, rcon, actor, trigger, budget, unlimited=False):
    owner, observer = clients[:2]
    firing_positions(clients)
    start = observer_time(observer)
    assert all(frame(client)[0] == 20 for client in clients), 'Observer switched away from Toolgun'
    volleys = set()

    def collect(view):
        actor_position = actors(observer).get(actor)
        assert actor_position, f'Observed NPC {actor} left the scene after {len(volleys)} shots'
        for e in frame(observer)[2]:
            if e[0] != 'missile' or int(e[8]) < start:
                continue
            # A saber can reflect a paid shot and restart its trajectory.
            # Count only projectiles originating at the observed shooter.
            if math.dist(tuple(map(float, e[5:8])), actor_position[1]) > 90:
                continue
            launch = int(e[8])
            effect, trajectory = map(int, e[2:4])
            if trigger == ALTERNATE:
                assert (effect, trajectory, e[12]) == (8, 6, '1'), e
            else:
                assert (effect, trajectory) == (18, 2) and abs(math.hypot(*map(float, e[9:12])) - 1900) < 2, e
            volleys.add(launch)
        if unlimited:
            return len(volleys) >= budget
        assert len(volleys) <= budget, f'NPC exceeded its ammunition: {sorted(volleys)}'
        # This spans several native cooldowns and AI decisions after the last
        # paid shot. Both combatants remain alive and visible to the gunner.
        return len(volleys) == budget and int(view[1]) >= max(volleys, default=start) + 2600

    rcon('set d_npcfreeze 0')
    await_state(*observer[1:3], 'snapshot', collect, timeout=22)
    rcon('set d_npcfreeze 1')
    token = inspect(owner, actor, trigger)
    identity, gun, fire, manual, remaining = ammo_state(owner)
    assert (identity, gun, fire, manual) == (token, EMPLACED, trigger, 1)
    return dict(shots=sorted(volleys), remaining=remaining)


def check_charged_disruptor(clients, rcon):
    owner, observer = clients[:2]
    clear_world(clients, rcon)
    actor, token, _ = spawn_shooter(owner, (0, 0, 24))
    equip_shooter(owner, actor, token, DISRUPTOR)
    assign(owner, token, DISRUPTOR, ALTERNATE)
    count = ammo_state(owner)[-1]
    state = (token, DISRUPTOR, ALTERNATE, 1)
    edit(owner, f'npcsupply {DISRUPTOR} 1 {token}', (*state, count))
    results = []
    for amount in (6, -1):
        edit(owner, f'npcammo {DISRUPTOR} {count} {amount} {token}', (*state, amount))
        firing_positions(clients)
        next_ack = observer_time(observer)
        seen, present = [], set()

        def fire(view):
            nonlocal next_ack
            now = int(view[1])
            if now >= next_ack:
                # Idle clients still acknowledge the server's Context updates.
                for peer in clients:
                    if peer is not observer:
                        snapshot(peer, lambda received: int(received[1]) >= now - 100)
                    send(peer, 'prime')
                next_ack = now + 500
            events = {int(e[1]) for e in frame(observer)[2] if e[0] == 'sniper' and int(e[8]) == actor}
            # A penetrating Disruptor shot creates one beam event per hit
            # in this same server frame. Count those segments as one shot.
            if events - present:
                seen.append((int(view[1]), sorted(events - present)))
            present.clear()
            present.update(events)
            if amount == -1:
                return len(seen) >= 2
            assert len(seen) <= 1, seen
            return seen and int(view[1]) >= seen[-1][0] + 2600

        rcon('set d_npcfreeze 0')
        await_state(*observer[1:3], 'snapshot', fire, timeout=22)
        rcon('set d_npcfreeze 1')
        inspect(owner, actor, ALTERNATE)
        count = ammo_state(owner)[-1]
        assert count == (0 if amount == 6 else -1), (amount, count)
        results.append(dict(start=amount, remaining=count, scoped_shots=seen))
    return results


def check_npc_ammo(clients, world, join_late):
    rcon, directory = world
    owner, guest = clients
    rcon('set d_npcfreeze 1')
    for client in clients:
        prepare_observer(client)
    actor, token, _ = spawn_shooter(owner, (0, 0, 24))
    # The probe's aim command in spawn_shooter selects a saber again.
    equip_observer(owner)
    equip_shooter(owner, actor, token, EMPLACED)
    assign(owner, token, EMPLACED, ALTERNATE)
    native = ammo_state(owner)
    assert native[:4] == (token, EMPLACED, ALTERNATE, 0)
    armed = (token, EMPLACED, ALTERNATE, 1)
    edit(owner, f'npcsupply {EMPLACED} 1 {token}', (*armed, native[-1]))
    edit(owner, f'revert {token}', native)
    edit(owner, f'npcsupply {EMPLACED} 1 {token}', (*armed, native[-1]))
    edit(owner, f'npcammo {EMPLACED} {native[-1]} 8 {token}', (*armed, 8))
    edit(owner, f'revert {token}', (*armed, native[-1]))
    edit(owner, f'npcammo {EMPLACED} {native[-1]} 8 {token}', (*armed, 8))
    refused(owner, f'npcammo {EMPLACED} 7 500 {token}', 'ammo count changed')
    assert ammo_state(owner) == (*armed, 8)
    snapshot(guest, lambda _: npc_weapons(guest).get(actor) == EMPLACED)
    guest_token = inspect(guest, actor, ALTERNATE)
    rcon('set jar_sharedEditing 0')
    refused(guest, f'npcammo {EMPLACED} 8 500 {guest_token}', 'Selection changed')
    rcon('set jar_sharedEditing 1')

    # The alternate gun costs six. The remaining two rounds cannot buy
    # another shell but can still buy a primary bolt.
    alternate = observe_combat(clients, rcon, actor, ALTERNATE, 1)
    assert alternate['remaining'] == 2
    assign(owner, token, EMPLACED, PRIMARY)
    primary = observe_combat(clients, rcon, actor, PRIMARY, 1)
    assert primary['remaining'] == 0
    primed = (token, EMPLACED, PRIMARY, 1)
    # Re-equipping the exact same gun must not grant a hidden refill.
    equip_shooter(owner, actor, token, EMPLACED)
    empty = observe_combat(clients, rcon, actor, PRIMARY, 0)
    assert empty['remaining'] == 0
    edit(owner, f'npcammo {EMPLACED} 0 4 {token}', (*primed, 4))
    refill = observe_combat(clients, rcon, actor, PRIMARY, 2)
    assert refill['remaining'] == 0
    edit(owner, f'npcammo {EMPLACED} 0 -1 {token}', (*primed, -1))
    unlimited = observe_combat(clients, rcon, actor, PRIMARY, 4, unlimited=True)
    assert unlimited['remaining'] == -1

    # Preserve two distinct managed pools through switching and copying. The
    # all-bits-set sentinel and a large finite integer travel as signed ints.
    alternate_gun = 28
    equip_shooter(owner, actor, token, alternate_gun)
    existing = ammo_state(owner)
    assert existing[:4] == (token, alternate_gun, PRIMARY, 1)
    edit(owner, f'npcammo {alternate_gun} {existing[-1]} 2147483647 {token}', (*existing[:-1], 2147483647))
    equip_shooter(owner, actor, token, EMPLACED)
    assert ammo_state(owner) == (*primed, -1)
    menu_command(owner, f'copy {token}')
    position_wire_client(*owner[1:3], (0, 550, 24), 0, 6)
    aim(*owner[1:3], 0, pitch=15)
    menu_command(owner, f'paste {token}')
    snapshot(owner, lambda _: sorted(npc_weapons(owner).values()) == [EMPLACED, EMPLACED])
    clone, = set(npc_weapons(owner)) - {actor}
    copy_token = inspect(owner, clone, PRIMARY)
    assert ammo_state(owner) == (copy_token, EMPLACED, PRIMARY, 1, -1)

    assert '2 objects' in rcon('jar_world_save npcammo')
    records = decode(directory / 'npcammo.0.jrw')['npc_ammo']
    assert len(records) == 2
    for record in records.values():
        assert record['manual'] and record['pools'][4] == -1 and record['pools'][2] == 2147483647
    late = join_late()
    prepare_observer(late)
    snapshot(late, lambda _: len(npc_weapons(late)) == 2)
    for member in npc_weapons(late):
        late_token = inspect(late, member, PRIMARY)
        assert ammo_state(late) == (late_token, EMPLACED, PRIMARY, 1, -1)
    joined = (owner, guest, late)
    clear_world(joined, rcon)
    assert 'Loaded npcammo' in rcon('jar_world_load npcammo')
    snapshot(owner, lambda _: sorted(npc_weapons(owner).values()) == [EMPLACED, EMPLACED])
    for member in npc_weapons(owner):
        restored = inspect(owner, member, PRIMARY)
        assert ammo_state(owner) == (restored, EMPLACED, PRIMARY, 1, -1)
        equip_shooter(owner, member, restored, alternate_gun)
        assert ammo_state(owner) == (restored, alternate_gun, PRIMARY, 1, 2147483647)
    return dict(permissions=True, stale_amount_denied=True, amount_and_supply_reverted=True,
                alternate=alternate, primary=primary, empty=empty, refill=refill, unlimited=unlimited,
                saved_pools=records, clone=clone, late_join=True, restored=True,
                disruptor=check_charged_disruptor(joined, rcon))
