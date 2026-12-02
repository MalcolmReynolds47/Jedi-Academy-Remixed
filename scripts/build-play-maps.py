#!/usr/bin/env python3
"""Build the original JA:R multiplayer maps PK3 from its reviewed assets."""

import argparse
from pathlib import Path
from zipfile import ZIP_DEFLATED, ZipFile, ZipInfo


CONTENT = Path(__file__).resolve().parents[1] / "assets" / "mp" / "play-maps"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()

    maps = sorted((CONTENT / "maps").glob("*.bsp"))
    if not maps:
        parser.error("No multiplayer maps found")
    files = []
    for bsp in maps:
        files.extend((
            bsp,
            CONTENT / "levelshots" / (bsp.stem + ".jpg"),
            CONTENT / "scripts" / (bsp.stem + ".arena"),
            CONTENT / "shaders" / (bsp.stem + ".shader"),
        ))
    args.output.parent.mkdir(parents=True, exist_ok=True)
    temporary = args.output.with_suffix(".pk3.tmp")
    try:
        with ZipFile(temporary, "w") as archive:
            for path in files:
                entry = ZipInfo(path.relative_to(CONTENT).as_posix(), (1980, 1, 1, 0, 0, 0))
                entry.compress_type = ZIP_DEFLATED
                if path.suffix in (".shader", ".arena"):
                    data = path.read_text(encoding="utf-8").encode("utf-8")
                else:
                    data = path.read_bytes()
                archive.writestr(entry, data, compresslevel=9)
        temporary.replace(args.output)
    finally:
        temporary.unlink(missing_ok=True)


if __name__ == "__main__":
    main()
