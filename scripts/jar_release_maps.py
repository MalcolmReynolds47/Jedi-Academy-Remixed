"""Read and verify the maps used by the full release and offline Windows setup."""
from pathlib import Path, PurePosixPath
import re
from shutil import copyfileobj
from struct import iter_unpack
from zipfile import ZipFile

ORIGINAL_MAPS = ('jar_switchyard', 'jar_skyrelay')
CONVERTED_MAPS = ('gm_construct', 'gm_flatgrass')
CONVERTED_PACK = 'jar-gmod-maps.pk3'


def check_map_pack(fileobj, converted=True):
    fileobj.seek(0)
    with ZipFile(fileobj) as archive:
        names = archive.namelist()
        if len({name.casefold() for name in names}) != len(names):
            raise ValueError('Duplicate entry in map pack')
        if converted:
            allowed = ('textures/jg/', 'sound/jg/', 'models/jg/', 'maps/gm_', 'levelshots/gm_',
                       'scripts/jg_', 'shaders/jg_')
            for name in names:
                if '\\' in name or '..' in PurePosixPath(name).parts or not name.startswith(allowed):
                    raise ValueError(f'Unexpected converted map asset: {name}')
        corrupt = archive.testzip()
        if corrupt:
            raise ValueError(f'Damaged map pack entry: {corrupt}')
        for name in CONVERTED_MAPS if converted else ORIGINAL_MAPS:
            prefix = 'jg_' if converted else ''
            preview = 'png' if converted else 'jpg'
            expected = (f'maps/{name}.bsp', f'levelshots/{name}.{preview}',
                        f'scripts/{prefix}{name}.arena', f'shaders/{prefix}{name}.shader')
            for entry in expected:
                if entry not in names or not archive.getinfo(entry).file_size:
                    raise ValueError(f'Missing or empty map content: {entry}')
            with archive.open(expected[0]) as bsp:
                size = archive.getinfo(expected[0]).file_size
                header, directory = bsp.read(8), bsp.read(18 * 8)
                if header != b'RBSP\x01\x00\x00\x00' or len(directory) != 144:
                    raise ValueError(f'Invalid Jedi Academy BSP: {name}')
                lumps = list(iter_unpack('<ii', directory))
                if any(length < 0 or start < 0 or start + length > size or (length and start < 152)
                       for start, length in lumps):
                    raise ValueError(f'Invalid BSP lump in {name}')
                # Native entities, world model, collision brushes, vertices and draw surfaces.
                if any(lumps[index][1] == 0 for index in (0, 7, 8, 10, 13)):
                    raise ValueError(f'Missing world geometry in {name}')
            with archive.open(expected[1]) as image:
                signature = b'\x89PNG\r\n\x1a\n' if converted else b'\xff\xd8\xff'
                if image.read(len(signature)) != signature:
                    raise ValueError(f'Invalid map preview: {name}')
            arena = archive.read(expected[2]).decode('ascii')
            if not re.search(rf'(?im)^\s*map\s+"{re.escape(name)}"\s*$', arena):
                raise ValueError(f'Incorrect map picker entry: {name}')
            if not re.search(r'(?im)^\s*type\s+"[^"]*\bffa\b[^"]*"\s*$', arena):
                raise ValueError(f'Missing Free For All map mode: {name}')


def read_converted_pack(source_path, output_stream):
    """Stream a PK3 or the converted pack inside a maps ZIP/full release ZIP."""
    source_path = Path(source_path)
    if source_path.suffix.lower() == '.pk3':
        with source_path.open('rb') as data:
            copyfileobj(data, output_stream)
        return
    with ZipFile(source_path) as archive:
        paths = (CONVERTED_PACK, 'JediAcademyRemixedMP/' + CONVERTED_PACK,
                 'JediAcademy/JediAcademyRemixedMP/' + CONVERTED_PACK)
        matches = [entry for entry in archive.infolist() if entry.filename in paths]
        if len(matches) != 1:
            raise ValueError(f'Expected exactly one multiplayer {CONVERTED_PACK} in {source_path.name}')
        with archive.open(matches[0]) as data:
            copyfileobj(data, output_stream)
