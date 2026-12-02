"""Verify native mounted weapons restore both portable handheld inventory bits."""
import math

from mp_arsenal_smoke import frame, menu_command, selected
from mp_network_smoke import aim, position_wire_client, send, snapshot, step
from mp_world_smoke import decode


def check_portable_seats(clients, world):
    owner, observer = clients
    rcon, directory = world
    evidence = {}
    cards = ((93840071, 70695701, 27, 2300), (96166652, 77104763, 28, 6000))
    portable_bits = (1 << 27) | (1 << 28)
    position_wire_client(*observer[1:3], (-400, 600, 24), 0, 8)
    frame(observer)
    for _, card, weapon, _ in cards:
        menu_command(owner, f'equip {card}')
        selected(owner, weapon)

    for emplaced, card, handheld, mounted_speed in cards:
        # The native use predicate checks angle, height and distance from the
        # actual deployed rig. Use the saved transform as the map supplies it.
        position_wire_client(*owner[1:3], (-500, -300, 24), 0, 6)
        aim(*owner[1:3], 0, pitch=18)
        menu_command(owner, f'equip {card}')
        before = selected(owner, handheld)
        before_inventory = frame(owner)[1]
        assert before_inventory & portable_bits == portable_bits
        menu_command(owner, f'spawn {emplaced}')
        snapshot(owner, lambda f: int(f[42]) == int(before[42]) + 1)
        save_name = f'seat_{handheld}'
        assert 'Saved ' in rcon(f'jar_world_save {save_name}')
        saved = decode(directory / f'{save_name}.0.jrw')
        node, = [n for n in saved['nodes'] if n[0] == emplaced]
        x, y, z = node[7:10]
        yaw = node[11]
        direction = math.cos(math.radians(yaw)), math.sin(math.radians(yaw))
        seat = (x - 51 * direction[0], y - 51 * direction[1], 24)
        position_wire_client(*owner[1:3], seat, yaw, 5)
        control = f'{x} {y} {z + 22}'
        send(owner, 'use ' + control)
        mounted = snapshot(owner, lambda _: frame(owner)[0] == 17)
        assert frame(owner)[1] & portable_bits == portable_bits
        assert frame(owner)[1] & (1 << 17)
        snapshot(observer, lambda _: any(e[:3] == ['player', str(owner[3]['slot']), '17'] for e in frame(observer)[2]))
        target = f'{x + 1000 * direction[0]} {y + 1000 * direction[1]} {z + 55}'
        send(owner, 'gunshot 17 0 ' + target)
        snapshot(owner, lambda f: int(f[1]) >= int(mounted[1]) + 250)

        def matching_missiles():
            return [e for e in frame(observer)[2] if e[0] == 'missile' and int(e[2]) == 18 and int(e[8]) >= int(mounted[1])]
        view = snapshot(owner)
        for _ in range(35):
            view = step(owner, view, 'gunshot 17 1 ' + target)
            assert frame(owner)[0] == 17, (emplaced, seat, node[7:13], view[19], frame(owner))
            snapshot(observer, lambda f: int(f[1]) >= int(view[1]) - 40)
            if matching_missiles():
                break
        assert matching_missiles(), (emplaced, view[19], target, frame(observer))
        shot = matching_missiles()[0]
        speed = round(math.hypot(*map(float, shot[9:12])))
        assert abs(speed - mounted_speed) <= 2, (emplaced, speed, mounted_speed)
        send(owner, 'gunshot 17 0 ' + target)
        snapshot(owner, lambda f: int(f[1]) >= int(mounted[1]) + 750)
        send(owner, 'use ' + control)
        selected(owner, handheld)
        assert frame(owner)[1] == before_inventory
        snapshot(observer, lambda _: any(e[:3] == ['player', str(owner[3]['slot']), str(handheld)] for e in frame(observer)[2]))
        menu_command(owner, 'undo')
        snapshot(owner, lambda f: f[42] == before[42])
        evidence[str(emplaced)] = dict(handheld=handheld, inventory_restored=before_inventory, mounted_slot=17,
                                       mounted_missile=int(shot[1]), missile_speed=speed)
    return evidence
