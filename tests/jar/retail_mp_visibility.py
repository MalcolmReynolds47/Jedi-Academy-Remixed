"""Check native MP collision links and snapshot visibility on two retail BSPs."""
import argparse
import hashlib
import json
from pathlib import Path
import re
import struct
import subprocess
import tempfile
import zipfile


CASES = {
    "duel8": (6, "c2f45d181dc27d7fd15e5673d4e22483a79a2bc0d1da751ea05cfd11a513d1f6"),
    "siege_hoth": (29, "77c245169a6cfc34827817191f1d9356ec40f41e8c655a576127316c6c02ffbc"),
}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--game-data", type=Path, required=True)
    parser.add_argument("--build", type=Path, required=True)
    args = parser.parse_args()
    binary = args.build / "jar_mp_snapshot_tests"
    if binary.with_suffix(".exe").is_file():
        binary = binary.with_suffix(".exe")
    packages = sorted((args.game_data / "base").glob("assets[0-9].pk3"), reverse=True)
    evidence = []
    with tempfile.TemporaryDirectory(prefix="jar-retail-pvs-") as directory:
        for name, (model, expected_hash) in CASES.items():
            member = f"maps/mp/{name}.bsp"
            for package in packages:
                with zipfile.ZipFile(package) as archive:
                    if member in archive.namelist():
                        data = archive.read(member)
                        break
            else:
                raise FileNotFoundError(f"Missing {member} in the stock asset packs")
            digest = hashlib.sha256(data).hexdigest()
            assert digest == expected_hash, (member, digest)
            offset, size = struct.unpack_from("<ii", data, 8)
            entities = [dict(re.findall(rb'"([^"]+)"\s*"([^"]*)"', entry))
                        for entry in re.findall(rb"\{[^{}]*\}", data[offset:offset + size])]
            model_entities = [entity for entity in entities if entity.get(b"model") == f"*{model}".encode()]
            assert len(model_entities) == 1 and model_entities[0][b"classname"] == b"func_breakable"
            assert tuple(map(float, model_entities[0].get(b"origin", b"0 0 0").split())) == (0, 0, 0)
            path = Path(directory) / (name + ".bsp")
            path.write_bytes(data)
            result = subprocess.run([str(binary), "--retail-visibility", str(path), name],
                                    capture_output=True, text=True, timeout=20)
            if result.returncode:
                raise RuntimeError(f"{member} visibility test failed ({result.returncode})\n{result.stdout}{result.stderr}")
            report = json.loads(result.stdout)
            assert report["map"] == name and report["inline_model"] == model
            assert report["included"] == (name == "siege_hoth")
            evidence.append(dict(sha256=digest, **report))
    output = args.build / "retail-mp-visibility.json"
    output.write_text(json.dumps(evidence, indent=2) + "\n", encoding="utf-8")
    for result in evidence:
        print(f"{result['map']} viewer {result['view_cluster']}, {result['unique_clusters']} linked clusters, "
              f"{result['visible_cluster_count']} visible; included={result['included']}")


if __name__ == "__main__":
    main()
