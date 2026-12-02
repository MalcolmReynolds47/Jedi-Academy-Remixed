#!/usr/bin/env python3
"""Exercise the original sandbox maps with a graphical host and late joiner."""

import argparse
from contextlib import ExitStack
import json
from pathlib import Path
import runpy
import time
from zipfile import ZipFile

from mp_listen_platforms import place, where


MAPS = ("jar_switchyard", "jar_skyrelay")


def check_shuttle(host):
    riding = []
    for _ in range(55):
        if riding:
            time.sleep(.45)
        else:
            # Board from above the southern stop. The teleport's impulse is east,
            # perpendicular to the north/south track being measured.
            host.do("setviewpos -120 -1220 164 0")
            time.sleep(.78)
        position = where(host)
        if 76 <= position[2] <= 89:
            riding.append(position)
        elif riding:
            riding.clear()
        if riding and max(p[1] for p in riding) - min(p[1] for p in riding) > 320:
            return {"shuttle_ride": riding}
    raise AssertionError(f"Stationary rider did not travel with the freight shuttle: {riding}")


def check_relay(host):
    place(host, 312, 0, 45, 0)
    arc = []
    for _ in range(8):
        time.sleep(.14)
        arc.append(where(host))
    if max(p[2] for p in arc) <= 95 or arc[-1][0] <= 730:
        raise AssertionError(f"Launch pad missed the east platform: {arc}")
    place(host, 520, 350, -470, 0)
    time.sleep(1.55)
    x, y, z = where(host)
    if not (abs(x) < 60 and -200 < y < 75 and 20 <= z <= 30):
        raise AssertionError(f"Fall recovery missed the central deck: {(x, y, z)}")
    return {"jump_pad": arc, "recovery": (x, y, z)}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--game-data", required=True, type=Path)
    parser.add_argument("--package", required=True, type=Path, help="Staged multiplayer runtime directory")
    parser.add_argument("--results", required=True, type=Path, help="New test evidence directory")
    args = parser.parse_args()
    package = args.package.resolve()
    with ZipFile(package / "jar-play-maps.pk3") as archive:
        for name in MAPS:
            for path in (f"maps/{name}.bsp", f"scripts/{name}.arena",
                         f"shaders/{name}.shader", f"levelshots/{name}.jpg"):
                if path not in archive.namelist():
                    raise AssertionError(f"Missing {path} from multiplayer package")
    harness = runpy.run_path(str(Path(__file__).with_name("test-mp-listen-crowd.py")))
    run = args.results.resolve()
    run.mkdir(parents=True, exist_ok=False)
    data = run / "game"
    mod = data / package.name
    base = data / "base"
    mod.mkdir(parents=True)
    base.mkdir()
    (data / ".jar-test-runtime").touch()
    results = {}
    with ExitStack() as cleanup:
        cleanup.callback(harness["remove_runtime"], data)
        for i in range(4):
            asset = f"assets{i}.pk3"
            harness["link_asset"](args.game_data / "base" / asset, base / asset)
        for path in package.iterdir():
            if path.suffix.lower() in (".pk3", ".dll", ".exe"):
                harness["link_asset"](path, mod / path.name)
        for name in MAPS:
            evidence = run / name
            evidence.mkdir()
            with ExitStack() as clients:
                port = harness["free_port"]()
                host = harness["Player"]("Host", mod, data / (name + "-host"), evidence,
                                         port, "devmap " + name)
                clients.callback(host.close)
                host.ready()
                guest = harness["Player"]("Guest", mod, data / (name + "-guest"), evidence,
                                          harness["free_port"](), f"connect 127.0.0.1:{port}")
                clients.callback(guest.close)
                guest.ready()
                offset = len(guest.text())
                guest.do("viewpos")
                if f"maps/{name}.bsp" not in guest.text()[offset:]:
                    raise AssertionError(f"Late joiner did not render {name}")
                observation = check_shuttle(host) if name == "jar_switchyard" else check_relay(host)
                results[name] = {"late_join": where(guest), **observation}
    (run / "results.json").write_text(json.dumps(results, indent=2) + "\n", encoding="utf-8")
    print(run / "results.json")


if __name__ == "__main__":
    main()
