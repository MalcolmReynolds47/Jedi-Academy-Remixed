"""Verify server-owned NPC firing modes by observing real combat on a remote client."""
import math
from collections import defaultdict
from pathlib import Path

from mp_arsenal_smoke import frame, menu_command, selected
from mp_network_smoke import aim, await_state, position_wire_client, send, snapshot
from mp_npc_loadout_smoke import clear_world, equip_shooter, npc_weapons, select, spawn_shooter
from mp_world_smoke import decode

EMPLACED = 27
TURRET = 28
BRYAR = 4
DISRUPTOR = 6
NATIVE, PRIMARY, ALTERNATE = range(3)


def mode(client):
    tag, identity, weapon, fire = client[2].request('loadoutmode').split()
    assert tag == 'loadoutmode'
    return int(identity), int(weapon), int(fire)


def actors(client):
    return {int(e[1]): (int(e[2]), tuple(map(float, e[5:8]))) for e in frame(client)[2] if e[0] == 'npc'}


def inspect(client, number, expected):
    weapon, (x, y, _) = actors(client)[number]
    dx, dy = ((-135, -50), (-95, 125), (-155, -125))[client[3]['slot']]
    position_wire_client(*client[1:3], (x + dx, y + dy, 24), 24, 6)
    token = select(client, number, weapon)
    snapshot(client, lambda _: mode(client) == (token, weapon, expected))
    return token


def assign(client, token, weapon, value):
    menu_command(client, f'npcfire {weapon} {value} {token}')
    snapshot(client, lambda _: mode(client) == (token, weapon, value))


def refused(client, command, reason):
    log = Path(client[2].log.name)
    before = log.read_text().count(reason)
    menu_command(client, command)
    snapshot(client, lambda _: log.read_text().count(reason) > before)


def equip_observer(client):
    menu_command(client, 'equip 74417838')
    selected(client, 20)  # Toolgun, no automatic deflection


def firing_positions(clients):
    for client, point in zip(clients, ((950, -370, 24), (950, 550, 24), (900, 0, 24))):
        position_wire_client(*client[1:3], point, 180, 6)


def prepare_targets(clients):
    firing_positions(clients)
    # An active saber can kill the shooter with a reflected bolt between
    # the two mode checks, even with player damage disabled.
    for client in clients:
        if frame(client)[0] != 20:
            equip_observer(client)


def observer_time(client):
    # An observer socket can contain earlier snapshots while the owner edits.
    # Acknowledging a new server-side position establishes a live frame boundary.
    position_wire_client(*client[1:3], (980, 550, 24), 180, 6)
    position_wire_client(*client[1:3], (950, 550, 24), 180, 6)
    return int(snapshot(client)[1])


def watch_portables(client, rcon, expected):
    started = observer_time(client)
    twins = defaultdict(dict)
    observed = {}

    def shots(_):
        sources = actors(client)
        for e in frame(client)[2]:
            if e[0] != 'missile' or int(e[8]) < started:
                continue
            number, effect, trajectory = map(int, e[1:4])
            origin = tuple(map(float, e[5:8]))
            velocity = tuple(map(float, e[9:12]))
            near = [(math.dist(origin, point), actor, gun) for actor, (gun, point) in sources.items()]
            if not near:
                continue
            distance, actor, gun = min(near)
            if distance > 90:
                continue
            launch = int(e[8])
            speed = math.hypot(*velocity)
            details = dict(npc=actor, missile=number, trajectory=trajectory, speed=round(speed), launched=launch)
            if gun == EMPLACED and effect == 8:
                underlying = math.hypot(velocity[0], velocity[1], velocity[2] - 100)
                assert expected[gun] == ALTERNATE and trajectory == 6 and e[12] == '1' and abs(underlying - 1100) < 2, e
                observed[gun] = details
            elif effect == 18:
                assert trajectory == 2
                if gun == TURRET and abs(speed - 2150) < 2:
                    assert expected[gun] == ALTERNATE, (gun, expected, e)
                    pair = twins[actor, launch, velocity]
                    pair[number] = origin
                    if len(pair) == 2:
                        assert 12 <= math.dist(*pair.values()) <= 16
                        observed[gun] = dict(details, twin_bolts=sorted(pair))
                else:
                    assert expected[gun] == PRIMARY and abs(speed - {EMPLACED: 1900, TURRET: 2350}[gun]) < 2, (expected, gun, e)
                    observed[gun] = details
        return observed.keys() == expected.keys()

    rcon('set d_npcfreeze 0')
    await_state(*client[1:3], 'snapshot', shots, timeout=20)
    rcon('set d_npcfreeze 1')
    return observed


def watch_stock(clients, rcon, gun):
    owner, observer, _ = clients
    clear_world(clients, rcon)
    actor, token, _ = spawn_shooter(owner, (0, 0, 24))
    equip_shooter(owner, actor, token, gun)
    results = {}
    previous = NATIVE
    for value in (PRIMARY, ALTERNATE):
        token = inspect(owner, actor, previous)
        assign(owner, token, gun, value)
        previous = value
        prepare_targets(clients)
        started = observer_time(observer)
        seen = {}

        def fire(_):
            for e in frame(observer)[2]:
                if gun == DISRUPTOR:
                    if e[0] == ('beam' if value == PRIMARY else 'sniper') and int(e[8]) == actor:
                        seen.update(event=e[0], shooter=actor, entity=int(e[1]))
                        return True
                elif e[0] == 'missile' and int(e[2]) == BRYAR and int(e[8]) >= started:
                    alternate, charge = map(int, e[12:14])
                    if alternate == (value == ALTERNATE) and (not alternate or charge >= 1):
                        seen.update(missile=int(e[1]), alternate=alternate, charge=charge)
                        return True
            return False

        rcon('set d_npcfreeze 0')
        await_state(*observer[1:3], 'snapshot', fire, timeout=20)
        rcon('set d_npcfreeze 1')
        results[value] = seen
    return results


def check_npc_fire_mode(clients, world, join_late):
    owner, guest = clients
    rcon, directory = world
    # Invulnerability keeps the target alive across the distinct automatic
    # firing patterns. Notarget is toggled separately for the no-enemy check.
    rcon('set d_npcfreeze 1')
    for client in clients:
        send(client, 'god')
        send(client, 'notarget')
        frame(client)
    heavy, heavy_id, _ = spawn_shooter(owner, (0, -400, 24))
    equip_shooter(owner, heavy, heavy_id, EMPLACED)
    assign(owner, heavy_id, EMPLACED, PRIMARY)
    twin, twin_id, _ = spawn_shooter(owner, (0, 400, 24))
    equip_shooter(owner, twin, twin_id, TURRET)
    assign(owner, twin_id, TURRET, ALTERNATE)
    assign(owner, twin_id, TURRET, NATIVE)
    assign(owner, twin_id, TURRET, PRIMARY)
    menu_command(owner, f'revert {twin_id}')
    snapshot(owner, lambda _: mode(owner) == (twin_id, TURRET, NATIVE))
    assign(owner, twin_id, TURRET, ALTERNATE)

    snapshot(guest, lambda _: npc_weapons(guest).get(twin) == TURRET)
    guest_token = inspect(guest, twin, ALTERNATE)
    rcon('set jar_sharedEditing 0')
    refused(guest, f'npcfire {TURRET} {PRIMARY} {guest_token}', 'Selection changed')
    refused(owner, f'npcfire {EMPLACED} {PRIMARY} {twin_id}', 'currently equipped gun')
    assert mode(owner) == (twin_id, TURRET, ALTERNATE)
    inspect(owner, heavy, PRIMARY)
    refused(owner, f'npcfire {EMPLACED} {ALTERNATE} {twin_id}', 'Selection changed')
    inspect(owner, heavy, PRIMARY)
    rcon('set jar_sharedEditing 1')
    inspect(owner, twin, ALTERNATE)
    menu_command(owner, f'copy {twin_id}')
    position_wire_client(*owner[1:3], (0, 750, 24), 0, 6)
    aim(*owner[1:3], 0, pitch=15)
    menu_command(owner, f'paste {twin_id}')
    snapshot(owner, lambda _: sorted(npc_weapons(owner).values()) == [EMPLACED, TURRET, TURRET])
    duplicate, = set(npc_weapons(owner)) - {heavy, twin}
    inspect(owner, duplicate, ALTERNATE)

    assert '3 objects' in rcon('jar_world_save npcfire')
    journal = decode(directory / 'npcfire.0.jrw')
    expected = {EMPLACED: PRIMARY, TURRET: ALTERNATE}
    assert journal['npc_fire_modes'] == {i: expected[wp] for i, wp in journal['npc_loadouts'].items()}
    late = join_late()
    send(late, 'god')
    send(late, 'notarget')
    frame(late)
    snapshot(late, lambda _: npc_weapons(late) == npc_weapons(owner))
    for n, gun in npc_weapons(late).items():
        inspect(late, n, expected[gun])
    joined = (owner, guest, late)
    clear_world(joined, rcon)
    assert 'Loaded npcfire' in rcon('jar_world_load npcfire')
    snapshot(owner, lambda _: sorted(npc_weapons(owner).values()) == [EMPLACED, TURRET, TURRET])
    for n, gun in npc_weapons(owner).items():
        inspect(owner, n, expected[gun])

    prepare_targets(joined)
    start = int(snapshot(guest)[1])
    rcon('set d_npcfreeze 0')

    def no_shots(view):
        assert not any(e[0] == 'missile' for e in frame(guest)[2]), 'NPC fired without an eligible enemy'
        return int(view[1]) >= start + 1600

    snapshot(guest, no_shots)
    rcon('set d_npcfreeze 1')
    for client in joined:
        send(client, 'notarget')
    first = watch_portables(guest, rcon, expected)
    reversed_modes = {EMPLACED: ALTERNATE, TURRET: PRIMARY}
    for n, gun in npc_weapons(owner).items():
        token = inspect(owner, n, expected[gun])
        assign(owner, token, gun, reversed_modes[gun])
    prepare_targets(joined)
    second = watch_portables(guest, rcon, reversed_modes)
    return dict(first=first, reversed=second, no_target_ms=1600, permission_denied=True,
                stale_weapon_denied=True, stale_identity_denied=True, revert=True,
                saved_modes=journal['npc_fire_modes'], duplicate=duplicate, late_join=True,
                disruptor=watch_stock(joined, rcon, DISRUPTOR), bryar=watch_stock(joined, rcon, BRYAR))
