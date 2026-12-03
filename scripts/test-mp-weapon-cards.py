#!/usr/bin/env python3
"""Drive the held-Q Weapons tab in two graphical clients and inspect their native snapshots."""
import argparse
from contextlib import ExitStack
from functools import lru_cache
import hashlib
import json
from pathlib import Path
import re
import runpy
import time

from PIL import Image

from jar_test_desktop import ensure_test_desktop

from mp_listen_context_players import ContextWindow, replace_watch, VK_F8
from mp_listen_platforms import place

# Stable catalog ID -> normalized pickup class and expected player weapon slot.
# Slots 17 and 18 belong exclusively to map-mounted weapons.
CARDS = {
    67831507: ("stun_baton", 1), 75217458: ("melee", 2),
    73993475: ("saber", 3), 72675879: ("blaster_pistol", 4),
    69736479: ("blaster", 5), 67539150: ("disruptor", 6),
    76667694: ("bowcaster", 7), 72902310: ("repeater", 8),
    69520934: ("demp2", 9), 77402762: ("flechette", 10),
    70342423: ("rocket_launcher", 11), 73476153: ("thermal", 12),
    77696121: ("trip_mine", 13), 72927837: ("det_pack", 14),
    71198567: ("concussion_rifle", 15), 82168496: ("bryar_pistol", 16),
    70695701: ("emplaced", 27), 77104763: ("turretwp", 28),
    73557060: ("physgun", 19), 74417838: ("toolgun", 20),
    79400838: ("prism_carbine", 21), 70880082: ("bankshot_pistol", 22),
    74473034: ("bloom_launcher", 23), 68680024: ("arc_relay", 24),
    68847860: ("vector_driver", 25), 72961300: ("gravity_mortar", 26),
}
PORTABLE_CARDS = {"weapon_portable_emplaced": "emplaced", "weapon_portable_turret": "turretwp"}


@lru_cache(maxsize=4)
def pointer_pixels(size):
    icon = Path(__file__).resolve().parents[1] / "assets/jar/icons/cursor.tga"
    with Image.open(icon) as source:
        samples = source.resize((size, size), Image.Resampling.BILINEAR)
    return [(x, y) for y in range(size) for x in range(size)
            for r, g, b, a in [samples.getpixel((x, y))] if a > 245 and g-r > 50 and b-r > 75]


class WeaponWindow(ContextWindow):
    def click(self, x, y, *, right=False):
        # SDL relative movement may be coalesced while a renderer is busy. Check the
        # actual rendered pointer before pressing either button, never retry an action.
        path = self.client.profile / "screenshots" / "weapon-pointer.png"
        for _ in range(3):
            self.point(x, y)
            path.unlink(missing_ok=True)
            self.client.screenshot("weapon-pointer")
            with Image.open(path) as shot:
                sx, sy = shot.width / 640, shot.height / 480
                size = round(max(28, min(64, 28 * sy)))
                samples = pointer_pixels(size)
                left, top = round(x*sx - size*12/256), round(y*sy - size*12/256)
                pixel = shot.load()
                for dy in range(-4, 5):
                    for dx in range(-4, 5):
                        colors = (pixel[left+dx+i, top+dy+j] for i, j in samples)
                        score = sum(g-r > 48 and b-r > 65 for r, g, b in colors) / len(samples)
                        if score >= .78:
                            self.press_mouse(x, y, right=right)
                            return
        raise AssertionError((self.client.name, "pointer missed target", x, y, path.name))


def key(window, code):
    window.key(code, True)
    time.sleep(.06)
    window.key(code, False)


def bound_key(window, letter, held=False):
    # Key bindings append to the command buffer behind the test polling loop.
    client = window.client
    watch = client.profile / "watch.cfg"
    original = watch.read_text()
    marker = f"WEAPON_MENU_READY_{time.monotonic_ns()}"
    replace_watch(watch, f"echo {marker}\n")
    client.wait(marker)
    replace_watch(watch, original)
    window.focus()
    if held:
        window.key(ord(letter), True)
    else:
        key(window, ord(letter))
    key(window, VK_F8)


def pickups(host):
    start = len(host.text())
    host.do("entitylist")
    return {int(n): classname for n, classname in
            re.findall(r"\b(\d+):\s*ET_ITEM\s+(\w+)", host.text()[start:])}


def delta_weapons(client, start):
    return [int(value) for value in re.findall(r"playerstate [^\n]*?\bweapon:(\d+)", client.text()[start:])]


def capture_portable(actor, peer, record, index):
    # Do the firing photos after the card sweep. Recoil can move the spawn crosshair.
    window = WeaponWindow(actor, sync_mouse=True)
    bound_key(window, "Q", held=True)
    window.cvar("jar_mpMenuOpen", 1)
    for _ in range(2):
        window.click(65, 374)  # Previous page, clamped at page one
    for _ in range(index // 12):
        window.click(243, 374)
    slot = index % 12
    start = len(actor.text())
    window.click(62 + 80 * (slot % 3), 159 + 57 * (slot // 3))
    window.wait_text(start, f" : jarequip {record['slot']}")
    name = record["card"]
    window.key(ord("Q"), False)
    window.cvar("jar_mpMenuOpen", 0)
    peer.record("observe-" + name)
    # Capture the first-person model at rest and the other client's view while firing.
    actor.screenshot("equipped-" + name)
    actor.do("+attack")
    try:
        time.sleep(.3)
        peer.screenshot("observe-" + name)
    finally:
        actor.do("-attack")
        peer.do("stoprecord")


def check_cards(host, actor, peer, results, name):
    window = WeaponWindow(actor, sync_mouse=True)
    actor.do("cl_shownet -2")
    peer.do("cl_shownet -1")
    bound_key(window, "Q", held=True)
    window.cvar("jar_mpMenuOpen", 1)
    window.click(109, 87)  # Weapons tab
    seen = set()
    records = []
    for i in range(len(CARDS)):
        if i and not i % 12:
            window.click(243, 374)
        if not i % 12:
            actor.screenshot(f"weapon-page-{1+i//12}")
        slot = i % 12
        x, y = 62 + 80*(slot % 3), 159 + 57*(slot // 3)
        before = pickups(host)
        own_start, peer_start, server_start = len(actor.text()), len(peer.text()), len(host.text())
        window.click(x, y, right=True)
        after = pickups(host)
        added = {n: c for n, c in after.items() if before.get(n) != c}
        if len(added) != 1:
            raise AssertionError((name, "right click", i, added, actor.text()[own_start:][-1600:]))
        number, classname = next(iter(added.items()))
        short = PORTABLE_CARDS.get(classname, classname.removeprefix("weapon_"))
        requests = re.findall(fr"clientCommand: {name} : \d+ : jar_spawn (\d+)", host.text()[server_start:])
        assert len(requests) == 1, (name, i, "spawn requests", requests)
        card_id = int(requests[0])
        expected_name, expected = CARDS[card_id]
        assert short == expected_name and card_id not in seen, (name, i, classname, card_id)
        seen.add(card_id)
        assert "jarequip " not in actor.text()[own_start:], (name, short, "right click equipped")
        update = re.search(fr"#\s*{number}\s+[^\n]*\beType:2\b[^\n]*", peer.text()[peer_start:])
        assert update, (name, short, "observer missed dropped item", number)
        model = re.search(r"\bmodelindex:([1-9]\d*)", update[0])
        height = re.search(r"pos\.trBase\[2\]:(-?[\d.]+)", update[0])
        # The relay platform has a raised six-unit rim and a small ground trace offset.
        assert model and height and any(abs(float(height[1]) - z) < 0.2 for z in (0.125, 6.125)), (name, short, "pickup off platform", update[0])
        left_start, server_start, peer_equip = len(actor.text()), len(host.text()), len(peer.text())
        window.click(x, y)
        time.sleep(.18)
        left = actor.text()[left_start:]
        ack = re.findall(r"serverCommand: \d+ : jarequip (\d+)", left)
        weapons = delta_weapons(actor, left_start)
        requests = re.findall(fr"clientCommand: {name} : \d+ : jar_equip (\d+)", host.text()[server_start:])
        assert requests == [str(card_id)], (name, short, "equip requests", requests)
        equipped = bool(ack and int(ack[-1]) == expected and weapons and weapons[-1] == expected)
        assert pickups(host) == after, (name, short, "left click changed pickups")
        undo_start, peer_remove = len(actor.text()), len(peer.text())
        if i == len(CARDS)-1:
            window.key(ord("Q"), False)
            window.cvar("jar_mpMenuOpen", 0)
            bound_key(window, "Z")
        else:
            window.click(320, 390)  # Undo in the Q menu
        window.wait_text(undo_start, " : jarundo")
        assert pickups(host) == before, (name, short, "undo")
        assert re.search(fr"#\s*{number}\s+remove", peer.text()[peer_remove:]), (name, short, "peer undo")
        after_undo = delta_weapons(actor, undo_start)
        # The isolated server has exactly two client slots in use: host 0 and guest 1.
        owner_num = 0 if actor is host else 1
        remote_weapons = re.findall(fr"#\s*{owner_num}\s+[^\n]*\bweapon:(\d+)\b", peer.text()[peer_equip:])
        equipped = bool(equipped and all(value == expected for value in after_undo)
                        and remote_weapons and int(remote_weapons[-1]) == expected)
        record = dict(card=short, card_id=card_id, slot=expected, pickup=classname,
                      dropped_entity=number, peer_model=int(model[1]), ground_z=float(height[1]), acknowledged=ack,
                      active_weapon_deltas=weapons, peer_weapon_deltas=list(map(int, remote_weapons)),
                      undo_weapon_deltas=after_undo, equipped=equipped)
        records.append(record)
        print(name, record, flush=True)
        (results / f"{name}-cards.json").write_text(json.dumps(records, indent=2)+"\n")
    empty = len(actor.text())
    bound_key(window, "Z")
    window.wait_text(empty, "Undo: no spawned objects or Toolgun creations to remove.")
    actor.do("cl_shownet 0")
    assert seen == CARDS.keys(), (name, CARDS.keys() - seen)
    return records


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for option in ("game-data", "package", "results"):
        parser.add_argument("--"+option, required=True, type=Path)
    args = parser.parse_args()
    ensure_test_desktop()
    catalog = Path(__file__).resolve().parents[1] / "codemp/game/jar_mp_catalog.h"
    weapon_ids = {int(n) for n in re.findall(r'\{(\d+),4,2,"', catalog.read_text())}
    assert weapon_ids == CARDS.keys(), ("Update the graphical weapon cases", weapon_ids ^ CARDS.keys())
    run, package = args.results.resolve(), args.package.resolve()
    run.mkdir(parents=True, exist_ok=False)
    harness = runpy.run_path(str(Path(__file__).with_name("test-mp-listen-crowd.py")))
    data, mod = run / "game", run / "game" / package.name
    mod.mkdir(parents=True)
    (data / ".jar-test-runtime").touch()
    (data / "base").mkdir()
    port = harness["free_port"]()
    with ExitStack() as stack:
        stack.callback(harness["remove_runtime"], data)
        for n in range(4):
            asset = f"assets{n}.pk3"
            harness["link_asset"](args.game_data / "base" / asset, data / "base" / asset)
        for path in package.iterdir():
            if path.suffix.lower() in (".pk3", ".dll", ".exe", ".cfg"):
                harness["link_asset"](path, mod / path.name)
        hashes = {}
        for filename in ("jar_mp.x86_64.exe", "cgamex86_64.dll", "jampgamex86_64.dll", "uix86_64.dll",
                         "rdjar-mp-vanilla_x86_64.dll", "rdjar-mp-rend2_x86_64.dll",
                         "jar-effects.pk3", "jar-play-maps.pk3"):
            with (mod / filename).open("rb") as f:
                hashes[filename] = hashlib.file_digest(f, "sha256").hexdigest()
        players = []
        for name, entry, renderer in (("Host", "devmap jar_skyrelay", "rdjar-mp-vanilla"),
                                      ("Guest", f"connect 127.0.0.1:{port}", "rdjar-mp-rend2")):
            player = harness["Player"](name, mod, data / name, run,
                port if not players else harness["free_port"](), entry, renderer=renderer, startup={"in_nograb": 1})
            stack.callback(player.close)
            player.ready()
            player.do("ui_openmenu jarMPPause", "ui_openmenu jar_probe_empty", "togglemenu",
                      "exec jar-mp-controls.cfg", "developer 1", "cg_draw2D 1", "cg_drawGun 1", "con_notifytime 0",
                      'bind F8 "execq watch.cfg"')
            players.append(player)
        host, guest = players
        place(host, -175, -35, 32, 0)
        place(guest, 175, 35, 32, 180)
        results = {p.name: check_cards(host, p, players[1-i], run, p.name) for i, p in enumerate(players)}
        for i, actor in enumerate(players):
            for index, record in enumerate(results[actor.name]):
                if record["pickup"] in PORTABLE_CARDS and record["equipped"]:
                    capture_portable(actor, players[1-i], record, index)
    (run / "results.json").write_text(json.dumps(dict(cards=results, sha256=hashes), indent=2)+"\n")
    failures = [(name, card["card"]) for name, rows in results.items() for card in rows if not card["equipped"]]
    if failures:
        raise AssertionError(("Unusable weapon cards", failures))


if __name__ == "__main__":
    main()
