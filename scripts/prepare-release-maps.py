"""Keep one validated Construct/Flatgrass build input outside the disposable package tree."""
import argparse
from pathlib import Path
import subprocess
import sys
from tempfile import TemporaryDirectory
from zipfile import BadZipFile

from jar_release_maps import CONVERTED_PACK, check_map_pack, read_converted_pack


def prepare(game_data, output, source=None, gmod=None):
    root = Path(__file__).resolve().parents[1]
    output.parent.mkdir(parents=True, exist_ok=True)
    build = output.parent.parent
    previous = build / 'jar-package/JediAcademy/JediAcademyRemixedMP' / CONVERTED_PACK
    candidates = [
        game_data / 'JediAcademyRemixedMP' / CONVERTED_PACK,
        game_data / 'JediAcademyRemixed' / CONVERTED_PACK,
        output, previous, *sorted(build.glob('JA-R-*-GMod-Maps.zip'), reverse=True)]
    if source or gmod:
        candidates = [source] if source else []
    with TemporaryDirectory(dir=output.parent) as scratch:
        prepared = Path(scratch) / CONVERTED_PACK

        def accept(path):
            with path.open('rb') as media:
                check_map_pack(media)
            subprocess.run([sys.executable, str(root / 'tests/jar/gmod_map_pack.py'), str(path)], check=True)
            if path != output:
                path.replace(output)

        for path in candidates:
            if not path.is_file():
                if source:
                    raise FileNotFoundError(path)
                continue
            try:
                if path.resolve() == output.resolve():
                    accept(output)
                else:
                    with prepared.open('wb') as data:
                        read_converted_pack(path, data)
                    accept(prepared)
            except (OSError, ValueError, BadZipFile, subprocess.CalledProcessError) as error:
                if source:
                    raise
                print(f'Could not use {path}: {error}', file=sys.stderr)
                continue
            print(f'Construct and Flatgrass verified from {path}.')
            return
        gmod = gmod or game_data.parent.parent / 'GarrysMod'
        if not (gmod / 'garrysmod/maps/gm_construct.bsp').is_file():
            raise SystemExit('Construct and Flatgrass are required. Supply -LocalMapPack with the converted PK3 '
                             'or maps ZIP, or -GModPath with your GarrysMod folder.')
        subprocess.run([sys.executable, str(root / 'scripts/port-gmod-maps.py'), '--gmod', str(gmod),
                        '--output', str(prepared)], check=True)
        accept(prepared)
        print(f'Construct and Flatgrass converted from {gmod}.')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--game-data', required=True, type=Path)
    parser.add_argument('--output', required=True, type=Path)
    parser.add_argument('--source', type=Path)
    parser.add_argument('--gmod', type=Path)
    args = parser.parse_args()
    prepare(args.game_data, args.output, args.source, args.gmod)
