"""Check the compiled campaign's map, briefing and planet references against retail data."""
import argparse
from contextlib import ExitStack
import csv
from pathlib import Path
import re
import subprocess
import zipfile


def campaign_manifest(build):
    exe = build / "jar_mp_campaign_progression_tests"
    if exe.with_suffix(".exe").is_file():
        exe = exe.with_suffix(".exe")
    output = subprocess.check_output([str(exe.resolve()), "--manifest"], text=True)
    rows, tiers = {}, {}
    for line in output.splitlines():
        fields = line.split("\t")
        if fields[0] == "tier":
            assert len(fields) == 8 and fields[1] not in tiers, fields
            tiers[fields[1]] = fields[2:]
        else:
            assert len(fields) == 18 and int(fields[0]) == len(rows) and fields[1] not in rows, fields
            rows[fields[1]] = fields
    assert len(rows) == 34 and set(tiers) == {"1", "2", "3"}
    audit = Path(__file__).resolve().parents[2] / "docs" / "JAR-campaign-audit.csv"
    with audit.open(encoding="utf-8-sig", newline="") as stream:
        names = [row["map"] for row in csv.DictReader(stream)]
    assert len(names) == len(rows) and set(names) == rows.keys(), "Campaign audit and runtime maps differ"
    jobs = set()
    for tier, maps in tiers.items():
        assert maps[-1] == "academy" + str(2 * int(tier)) and maps[-1] in rows
        for name in maps[:-1]:
            assert name not in jobs and rows[name][13] == tier and all(rows[name][4:12]), name
            jobs.add(name)
    assert len(jobs) == 15
    return rows, jobs


def check_media(rows, jobs, files):
    def content(name):
        archive, entry = files[name]
        return archive.read(entry).decode("latin-1")

    def exists(name):
        return name in files and files[name][1].file_size > 0

    def image(key):
        assert any(exists(key.lower() + ext) for ext in (".jpg", ".png", ".tga")), key

    required = set()
    for name, row in rows.items():
        assert exists("maps/" + name + ".bsp"), name
        image(row[3])
        required.update(row[i].upper() for i in (4, 5, 7, 8, 9) if row[i])
        if name in jobs:
            for voice in row[10:12]:
                assert exists(voice.lower()), voice

    # Resolve the string table name too. Some table names contain underscores.
    translations = {}
    for path in files:
        match = re.fullmatch(r"strings/([^/]+)/([^/]+)\.str", path)
        if not match:
            continue
        language, table = match.groups()
        keys = translations.setdefault(language, set())
        for key in re.findall(r"(?im)^\s*REFERENCE\s+(\S+)", content(path)):
            keys.add((table + "_" + key).upper())
    assert "english" in translations
    for language, keys in translations.items():
        assert required <= keys, (language, sorted(required - keys))

    # The UI shaders reference animation frames without file extensions.
    shader = content("shaders/ui.shader")
    total = 0
    for job in sorted(jobs):
        name = rows[job][6]
        match = re.search(r"(?ims)^" + re.escape(name) + r"\s*\{(.*?)^\}", shader)
        assert match, name
        frames = re.findall(r"(?i)\bgfx/menus/planets/\w+\d\d\b", match[1])
        assert len(set(frames)) == len(frames) == 32, (job, len(frames))
        for frame in frames:
            image(frame)
        total += len(frames)
    print(f"Campaign data verified on {len(rows)} maps, {len(jobs)} missions, {total} planet frames, "
          f"{2 * len(jobs)} voice files and {len(required)} keys in {len(translations)} languages")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--game-data", required=True, type=Path)
    parser.add_argument("--build", required=True, type=Path)
    args = parser.parse_args()
    rows, jobs = campaign_manifest(args.build)
    with ExitStack() as handles:
        files = {}
        for file in sorted((args.game_data / "base").glob("assets[0-9].pk3")):
            archive = handles.enter_context(zipfile.ZipFile(file))
            files.update((item.filename.lower(), (archive, item)) for item in archive.infolist())
        check_media(rows, jobs, files)


if __name__ == "__main__":
    main()
