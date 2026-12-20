"""Verify ZIP contents before replacing the previous staged release."""
from hashlib import file_digest
import json
from pathlib import Path
import sys
from zipfile import ZipFile
from tempfile import TemporaryFile
from shutil import copyfileobj
from jar_compact_release import SP, MP, RECIPE, EXPAND, README, logical_hash
from jar_release_maps import CONVERTED_PACK, check_map_pack


def verify(path, version, build_id):
    prefix = 'JediAcademy/'
    manifest_name = prefix+'JAR-SHA256SUMS.txt'
    with ZipFile(path) as archive:
        entries = {}
        transport = {}
        for entry in archive.infolist():
            name = entry.filename.replace('\\', '/')
            if name.endswith('/'):
                continue
            if name in (RECIPE, EXPAND, README):
                if name in transport: raise ValueError('Duplicate transport member')
                transport[name] = entry
                continue
            if not name.startswith(prefix) or name in entries:
                raise ValueError(f'Invalid archive entry {name}')
            entries[name] = entry
        if transport:
            if set(transport) != {RECIPE, EXPAND, README} or prefix+MP in entries or transport[RECIPE].file_size > 16*1024*1024:
                raise ValueError('Invalid compact release layout')
            if archive.read(transport[EXPAND]).decode('utf-8-sig').splitlines() != Path(__file__).with_name(EXPAND).read_text(encoding='utf-8-sig').splitlines():
                raise ValueError('Incorrect materializer')
            with TemporaryFile() as source, archive.open(entries[prefix+SP]) as compressed:
                copyfileobj(compressed, source)
                mp_digest = logical_hash(source,json.loads(archive.read(transport[RECIPE])))
            entries[prefix+MP] = None
        if tuple(map(int, version.split('.'))) >= (1, 375, 0):
            if prefix + 'JediAcademyRemixedMP/jar-play-maps.pk3' not in entries:
                raise ValueError('Multiplayer map pack is missing')
        required_maps = {}
        if tuple(map(int, version.split('.'))) >= (1, 376, 0):
            required_maps = {
                prefix + 'JediAcademyRemixedMP/jar-play-maps.pk3': False,
                prefix + 'JediAcademyRemixedMP/' + CONVERTED_PACK: True,
                prefix + 'JediAcademyRemixed/' + CONVERTED_PACK: True,
            }
            missing = required_maps.keys() - entries.keys()
            if missing:
                raise ValueError('Missing required map packs: ' + ', '.join(sorted(missing)))
        info = json.loads(archive.read(entries[prefix+'JediAcademyRemixed/build-info.json']).decode('utf-8-sig'))
        if (info['Version'], info['BuildId']) != (version, build_id):
            raise ValueError('Build identity mismatch')
        player = 'jar_mp.x86_64.exe'
        roots = {key[len(prefix):] for key in entries
                 if '/' not in key[len(prefix):] and key.casefold().endswith('.exe')}
        if 'PlayerLauncher' in info:
            if info['PlayerLauncher'] != player or roots != {player}:
                raise ValueError('Invalid JA:R player launcher layout')
            for private in ('JediAcademyRemixedMP/' + player, 'JediAcademyRemixed/jar_sp.x86_64.exe',
                            'OpenJK/jar_gamex86_64.dll'):
                if prefix + private not in entries:
                    raise ValueError('Missing private runtime ' + private)
        elif player in roots and 'jar_sp.x86_64.exe' not in roots:
            raise ValueError('Missing player launcher declaration or legacy root launcher')
        checksums = archive.read(entries[manifest_name]).decode('ascii').splitlines()
        if len(checksums) != len(entries)-1:
            raise ValueError('Incorrect number of package checksums')
        expected = {}
        for row in checksums:
            digest, name = row.split('  ', 1)
            expected[prefix+name] = digest
        if expected.keys() != entries.keys()-{manifest_name}:
            raise ValueError('Missing or duplicate package checksum')
        checked_packs = set()
        for name, digest in expected.items():
            if entries[name] is None:
                if digest != mp_digest: raise ValueError('Interface manifest mismatch')
                continue
            with archive.open(entries[name]) as file:
                if name in required_maps and (required_maps[name], digest) not in checked_packs:
                    with TemporaryFile() as pack:
                        copyfileobj(file, pack)
                        check_map_pack(pack, required_maps[name])
                        pack.seek(0)
                        actual = file_digest(pack, 'sha256').hexdigest()
                    checked_packs.add((required_maps[name], digest))
                else:
                    actual = file_digest(file, 'sha256').hexdigest()
                if actual != digest:
                    raise ValueError(f'Checksum mismatch for {name}')
    print(f'Verified {len(entries)} files in the staged JA:R {version} archive.')


if __name__ == '__main__':
    verify(Path(sys.argv[1]), sys.argv[2], sys.argv[3])
