"""Exercise multiplayer NPC loadouts through the same commands and snapshots as the Context menu."""
import math
from pathlib import Path

from mp_arsenal_smoke import frame, menu_command
from mp_network_smoke import aim, await_state, position_wire_client, snapshot
from mp_world_smoke import decode

STORMTROOPER = 36798905
PRISM = 21
BLOOM = 23
PISTOL = 4
PORTABLES = ((27, "emplaced", "emplaced", 1900), (28, "turretwp", "turret", 2350))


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


def spawn_shooter(owner, point):
    previous = set(npc_weapons(owner))
    position_wire_client(*owner[1:3], point, 0, 6)
    aim(*owner[1:3], 0, pitch=15)
    menu_command(owner, f'spawn {STORMTROOPER}')
    snapshot(owner, lambda _: len(set(npc_weapons(owner)) - previous) == 1)
    actor, = set(npc_weapons(owner)) - previous
    snapshot(owner, lambda _: 0 < npc_weapons(owner).get(actor, 0) < PRISM)
    native = npc_weapons(owner)[actor]
    return actor, select(owner, actor, native), native


def equip_shooter(owner, actor, identity, slot):
    menu_command(owner, f'npcweapon {slot} {identity}')
    snapshot(owner, lambda _: loadout_ack(owner) == (identity, slot) and npc_weapons(owner).get(actor) == slot)


def clear_world(clients, rcon):
    assert 'world cleared' in rcon('jar_world_clear')
    for client in clients:
        snapshot(client, lambda _: not npc_weapons(client))


def check_portable_loadout(clients, save, portable):
    owner, guest, late = clients
    rcon, directory = save
    slot, legacy_name, portable_name, speed = portable
    rcon('set d_npcfreeze 1')
    clear_world(clients, rcon)
    # A crate created before the two NPCs makes partial world restoration observable.
    position_wire_client(*owner[1:3], (-700, 600, 24), 0, 6)
    aim(*owner[1:3], 0, pitch=15)
    menu_command(owner, 'spawn 1001')
    snapshot(owner, lambda f: f[42] == '1')
    actor, identity, native = spawn_shooter(owner, (0, 0, 24))
    disable = f'disable_weapon_{legacy_name}'
    # Wait for the server reply before lifting a rule. The probe can have
    # queued snapshots that predate the command. Weapon masks latch on restart,
    # while disable_<classname> can change on this running server.
    log = Path(owner[2].log.name)
    def rejected(command):
        previous = log.read_text().count('disabled by the server')
        menu_command(owner, command)
        snapshot(owner, lambda _: log.read_text().count('disabled by the server') > previous)
    rules = (disable, f'disable_weapon_portable_{portable_name}')
    for name in rules:
        rcon(f'set {name} 1')
        rejected(f'npcweapon {slot} {identity}')
        assert npc_weapons(owner)[actor] == native and loadout_ack(owner) == (identity, native), name
        rcon(f'set {name} 0')
    equip_shooter(owner, actor, identity, slot)
    menu_command(owner, f'copy {identity}')
    aim(*owner[1:3], 90, pitch=15)
    rcon(f'set {disable} 1')
    rejected(f'paste {identity}')
    assert npc_weapons(owner) == {actor: slot} and 'World: 2 objects' in rcon('jar_world_status')
    rcon(f'set {disable} 0')
    menu_command(owner, f'paste {identity}')

    def pair(client):
        weapons = npc_weapons(client)
        return len(weapons) == 2 and set(weapons.values()) == {slot}

    for client in clients:
        snapshot(client, lambda _: pair(client))
    copies = sorted(npc_weapons(owner))
    name = f'portable_{slot}'
    assert '3 objects' in rcon(f'jar_world_save {name}')
    path = directory / f'{name}.0.jrw'
    journal = decode(path)
    catalog = [n[0] for n in journal['nodes']]
    assert sorted(catalog) == [1001, STORMTROOPER, STORMTROOPER]
    assert journal['npc_loadouts'] == {i: slot for i, item in enumerate(catalog) if item == STORMTROOPER}
    saved = path.read_bytes()
    clear_world(clients, rcon)
    rcon(f'set {disable} 1')
    assert 'disabled by the server' in rcon(f'jar_world_load {name}')
    assert 'World: 0 objects' in rcon('jar_world_status') and path.read_bytes() == saved
    rcon(f'set {disable} 0')
    assert f'Loaded {name}' in rcon(f'jar_world_load {name}')
    for client in clients:
        snapshot(client, lambda _: pair(client))
    restored = sorted(npc_weapons(owner))
    # Only this pair can shoot. Match the newly launched native turret bolt's
    # velocity and muzzle against the shooters in the guest's own snapshot.
    position_wire_client(*owner[1:3], (950, 0, 24), 180, 6)
    position_wire_client(*guest[1:3], (900, 260, 24), 180, 6)
    position_wire_client(*late[1:3], (950, -220, 24), 180, 6)
    began = int(snapshot(guest)[1])
    rcon('set d_npcfreeze 0')
    observed = {}

    def shot(_):
        entities = frame(guest)[2]
        actors = [(int(e[1]), tuple(map(float, e[5:8]))) for e in entities if e[0] == 'npc' and int(e[2]) == slot]
        for e in entities:
            if e[0] == 'missile' and int(e[2]) == 18 and int(e[8]) >= began:
                muzzle = tuple(map(float, e[5:8]))
                velocity = math.hypot(*map(float, e[9:12]))
                for n, origin in actors:
                    if abs(velocity - speed) < 2 and math.dist(muzzle, origin) < 90:
                        observed.update(npc=n, missile=int(e[1]), speed=round(velocity), launch_time=int(e[8]))
                        return True
        return False

    await_state(*guest[1:3], 'snapshot', shot, timeout=20)
    rcon('set d_npcfreeze 1')
    return dict(copied=copies, restored=restored, disabled_rules=rules, rejected_paste=True,
                rejected_world_load=True, journal_preserved=True, shot=observed)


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

    # Copy the selected actor and paste onto clear floor away from its source.
    menu_command(owner, f'copy {identity}')
    aim(*owner[1:3], 90, pitch=15)
    menu_command(owner, f'paste {identity}')
    for client in (owner, guest):
        snapshot(client, lambda _: len(npc_weapons(client)) == 2 and set(npc_weapons(client).values()) == {PRISM})
    copies = sorted(npc_weapons(owner))
    assert '2 objects' in rcon('jar_world_save npcgear')
    journal = decode(directory / 'npcgear.0.jrw')
    assert [node[0] for node in journal['nodes']] == [STORMTROOPER, STORMTROOPER]
    assert journal['npc_loadouts'] == {0: PRISM, 1: PRISM}, journal['npc_loadouts']
    # Join only after every requested weapon has an active wielder in the world.
    expected = npc_weapons(owner)
    for spec, y in zip(PORTABLES, (-700, 700)):
        n, token, _ = spawn_shooter(owner, (0, y, 24))
        equip_shooter(owner, n, token, spec[0])
        expected[n] = spec[0]
    late = join_late()
    frame(late)
    snapshot(late, lambda _: npc_weapons(late) == expected)
    assert 'world cleared' in rcon('jar_world_clear')
    for client in (owner, guest, late):
        snapshot(client, lambda _: not npc_weapons(client))
    assert 'Loaded npcgear' in rcon('jar_world_load npcgear')
    for client in (owner, guest, late):
        snapshot(client, lambda _: len(npc_weapons(client)) == 2 and set(npc_weapons(client).values()) == {PRISM})
    restored = sorted(npc_weapons(owner))

    # Keep one restored Prism and rearm its partner with the Bloom Launcher.
    # The fixture's east-facing shooters have clear sight of three idle players.
    position_wire_client(*owner[1:3], (0, 0, 24), 0, 6)
    bloom_actor = restored[1]
    restored_identity = select(owner, bloom_actor, PRISM)
    menu_command(owner, f'npcweapon {BLOOM} {restored_identity}')
    snapshot(guest, lambda _: npc_weapons(guest).get(bloom_actor) == BLOOM)
    position_wire_client(*owner[1:3], (950, 0, 24), 180, 6)
    position_wire_client(*guest[1:3], (900, 260, 24), 180, 6)
    position_wire_client(*late[1:3], (950, -220, 24), 180, 6)
    rcon('set d_npcfreeze 0')
    prism, bloom = observe_volleys(guest)
    portable = {spec[0]: check_portable_loadout((owner, guest, late), save, spec) for spec in PORTABLES}
    return dict(portable=portable, late_join_loadouts=expected, spawned=actor, native_weapon=native, equipped_weapon=PRISM, shared_guest_edit=True,
                private_guest_edit_rejected=True, late_join_gun=True, copied_npcs=copies,
                restored_npcs=restored, prism_missiles=prism, bloom_actor=bloom_actor, bloom=bloom)
