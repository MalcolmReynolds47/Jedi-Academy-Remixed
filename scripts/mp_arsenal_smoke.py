"""Check real weapon grants, replicated missiles/beams, pickups and late joins."""
from pathlib import Path
import re
from mp_network_smoke import player_origin, position, send, snapshot, step


def frame(client):
    tag, weapon, inventory, wire = client[2].request('arsenal').split()
    assert tag == 'arsenal'
    entities = [entry.split(',') for entry in wire.split(';')] if wire != '-' else []
    return int(weapon), int(inventory), entities


def menu_command(client, command):
    # Respect the same 100 ms debounce as menu clicks from the graphical UI.
    current = int(snapshot(client)[1])
    snapshot(client, lambda next_frame: int(next_frame[1]) >= current + 125)
    send(client, command)


def selected(client, slot):
    return snapshot(client, lambda _: frame(client)[0] == slot and frame(client)[1] & (1 << slot))


def check_arsenal(clients, join_late):
    owner, observer = clients
    source = (Path(__file__).resolve().parents[1] / 'codemp/game/jar_mp_catalog.h').read_text()
    names = ('prism_carbine', 'bankshot_pistol', 'bloom_launcher', 'arc_relay', 'vector_driver', 'gravity_mortar')
    ids = [int(re.search(r'\{(\d+),4,2,"weapon_' + name + r'",', source)[1]) for name in names]
    frame(owner)
    frame(observer)
    # Put players clear of each other on the fixture's flat floor.
    position(owner, (-600, -500, 30))
    position(observer, (-600, 500, 30))
    owner_slot = owner[3]['slot']
    evidence = {}
    for slot, (name, ident) in enumerate(zip(names, ids), 21):
        menu_command(owner, f'equip {ident}')
        view = selected(owner, slot)
        snapshot(observer, lambda _: any(e[:3] == ['player', str(owner_slot), str(slot)] for e in frame(observer)[2]))
        # Aim slightly above the horizon so all projectile types have flight time.
        x, y, z = player_origin(view)
        target = f'{x + 1200} {y} {z + 190}'
        mode_evidence = []
        for trigger in (1, 2):
            native = {21:7, 22:4, 23:10, 24:24, 25:25, 26:8}[slot]
            kind = 'beam' if slot in (24, 25) else 'missile'
            previous = {e[1] for e in frame(observer)[2] if e[0] == kind}
            seen = set()
            minimum = {21:3, 23:8}.get(slot, 1)
            for attempt in range(68):
                view = step(owner, view, f'gunshot {slot} {trigger if attempt % 4 == 0 else 0} {target}')
                # Catch up the observer to this shot without inspecting stale frames.
                snapshot(observer, lambda f: int(f[1]) >= int(view[1]) - 30)
                seen.update(e[1] for e in frame(observer)[2] if e[0] == kind and int(e[2]) == native and e[1] not in previous)
                if len(seen) >= minimum:
                    break
            assert len(seen) >= minimum, (name, trigger, minimum, seen, frame(observer))
            mode_evidence.append(len(seen))
        evidence[name] = mode_evidence
    all_guns = sum(1 << slot for slot in range(21, 27))
    assert frame(owner)[1] & all_guns == all_guns
    # Switch away, then select the first acquired gun through a normal usercmd.
    for attempt in range(45):
        view = step(owner, view, f'gunshot 21 0 {target}')
        if frame(owner)[0] == 21:
            break
    assert frame(owner)[0] == 21 and frame(owner)[1] & all_guns == all_guns
    late = join_late()
    frame(late)
    snapshot(late, lambda _: any(e[:3] == ['player', str(owner_slot), '21'] for e in frame(late)[2]))
    # The menu's right-click sends jar_spawn with the same stable ID. Check each
    # new ground entity on both peers and then run a different player through it.
    for slot, ident in enumerate(ids, 21):
        before = {e[1] for e in frame(owner)[2] if e[0] == 'item'}
        menu_command(owner, f'spawn {ident}')
        def dropped():
            return [e for e in frame(owner)[2] if e[0] == 'item' and e[1] not in before]
        snapshot(owner, lambda _: dropped())
        item = dropped()[0]
        snapshot(late, lambda _: any(e[:5] == item[:5] for e in frame(late)[2]))
        # Teleport just above the pickup then supply movement to trigger native touch.
        coords = tuple(map(float, item[5:8]))
        send(observer, f'setviewpos {round(coords[0])} {round(coords[1])} {round(coords[2])+4} 0')
        for _ in range(36):
            view = snapshot(observer)
            if frame(observer)[1] & (1 << slot):
                break
            step(observer, view, 'move 0 0 0 25')
        assert frame(observer)[1] & (1 << slot), (slot, coords, frame(observer))
        position(observer, (-600, 500, 30))
    # Fire at one actor with a second actor off-axis, inside the chain radius.
    position(owner, (-1600, -1400, 25))
    position(observer, (-1160, -1400, 25))
    position(late, (-1160, -1280, 25))
    menu_command(owner, f'equip {ids[3]}')
    view = selected(owner, 24)
    first = snapshot(observer)
    second = snapshot(late)
    before = [int(first[4]), int(second[4])]
    x, y, z = player_origin(first)
    observed_beams = set()
    for attempt in range(25):
        view = step(owner, view, f'gunshot 24 {int(attempt % 2 == 0)} {x} {y} {z + 10}')
        cutoff = int(view[1]) - 30
        first = snapshot(observer, lambda f: int(f[1]) >= cutoff)
        second = snapshot(late, lambda f: int(f[1]) >= cutoff)
        observed_beams.update(tuple(e) for e in frame(observer)[2] if e[0] == "beam")
        if before[0] - int(first[4]) >= 5 and before[1] - int(second[4]) >= 5:
            break
    after = [int(first[4]), int(second[4])]
    assert all(start - h >= 5 for h, start in zip(after, before)), ('relay', before, after, player_origin(first), player_origin(second), observed_beams)

    # A floor hit pushes the shooter upward; the same surface draws them down
    # when using alternate fire from the air.
    menu_command(owner, f'equip {ids[4]}')
    selected(owner, 25)
    impulses = []
    for trigger, height in ((1, 45), (2, 380)):
        view = position(owner, (1200, 1200, height))
        # Changing modes via the menu finishes any held firing animation.
        menu_command(owner, f'equip {ids[4]}')
        view = selected(owner, 25)
        for attempt in range(15):
            x, y, _ = player_origin(view)
            view = step(owner, view, f'gunshot 25 {trigger if attempt % 2 == 0 else 0} {x} {y} -32')
            vz = float(view[26])
            if trigger == 1 and vz > 150 or trigger == 2 and vz < -250:
                break
        impulses.append(vz)
    assert impulses[0] > 150 and impulses[1] < -250, ('vector surface reaction', impulses)
    return dict(shots=evidence, owner_mask=frame(owner)[1], pickup_mask=frame(observer)[1],
                relay_health_before=before, relay_health_after=after, surface_impulses=impulses, late_join=True)
