# SPDX-License-Identifier: GPL-2.0-only
"""Verify the MP campaign enemy selector against the player's retail files, offline."""
import argparse
from contextlib import ExitStack
from pathlib import Path
import subprocess
import zipfile


def check_catalog(exe, assets, definitions):
    def scan(media, sources):
        paths = "\n".join(sorted(media)).encode("ascii")
        stream = paths + b"\n\n" + b"\n".join(sources)
        output = subprocess.check_output([str(exe), "--catalog"], input=stream)
        return dict(line.split() for line in output.decode("ascii").splitlines())

    stock = scan(assets, definitions)
    rejected = {name for name, state in stock.items() if state != "1"}
    assert len(stock) >= 45 and not rejected, (len(stock), rejected)
    assert scan(assets, reversed(definitions)) == stock, "retail file order changed eligibility"

    # The native loader stops at the first case-insensitive name. A friendly
    # override ahead of the shipped block must disqualify this source.
    friendly = b"StormTrooper { playerTeam TEAM_PLAYER }"
    assert scan(assets, [friendly, *definitions]) == {**stock, "stormtrooper": "0"}
    assert scan(assets, [*definitions, friendly]) == stock
    for path, family in (("models/players/weequay/model_sp.skin", "weequay"),
                         ("models/players/human_merc/model.glm", "human_merc")):
        expected = {name: "0" if name.startswith(family) else state for name, state in stock.items()}
        assert expected != stock and scan(assets - {path}, definitions) == expected, path
    print(f"Verified {len(stock)} campaign enemies in {len(definitions)} retail NPC files, "
          "including reversed order, friendly overrides, missing models and missing skins.")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--game-data", required=True, type=Path)
    parser.add_argument("--build", required=True, type=Path)
    args = parser.parse_args()
    exe = args.build.resolve() / "jar_mp_campaign_enemies_tests"
    if exe.with_suffix(".exe").is_file():
        exe = exe.with_suffix(".exe")
    with ExitStack() as handles:
        files = {}
        for pack in sorted((args.game_data / "base").glob("assets[0-9].pk3")):
            archive = handles.enter_context(zipfile.ZipFile(pack))
            files.update((item.filename.lower(), (archive, item)) for item in archive.infolist())
        media = {key for key, (_, item) in files.items() if item.file_size and len(key) < 64
                 and key.startswith("models/players/") and key.endswith((".glm", ".skin"))}
        definitions = [archive.read(item).split(b"\0", 1)[0]
                       for key, (archive, item) in files.items()
                       if key.startswith("ext_data/npcs/") and key.endswith(".npc")]
    check_catalog(exe, media, definitions)


if __name__ == "__main__":
    main()
