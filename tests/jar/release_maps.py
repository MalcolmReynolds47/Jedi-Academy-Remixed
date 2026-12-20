"""Exercise the finished release verifier with complete and deliberately incomplete map packs."""
from hashlib import sha256
import importlib.util
from io import BytesIO
import json
from pathlib import Path
from struct import pack_into
import sys
from tempfile import TemporaryDirectory
from zipfile import ZipFile

scripts = Path(__file__).resolve().parents[2] / 'scripts'
sys.path.insert(0, str(scripts))
from jar_release_maps import CONVERTED_MAPS, ORIGINAL_MAPS, read_converted_pack

spec = importlib.util.spec_from_file_location('release_verifier', scripts / 'verify-jar-release.py')
verifier = importlib.util.module_from_spec(spec)
spec.loader.exec_module(verifier)

sp = 'JediAcademyRemixed/'
mp = 'JediAcademyRemixedMP/'
ports = 'jar-gmod-maps.pk3'
originals = 'jar-play-maps.pk3'


def pack(converted, omit=None, extra=None, empty_geometry=False):
    # Only the package verifier consumes this small lump directory.
    header = bytearray(b'RBSP\x01\x00\x00\x00' + bytes(144))
    body = bytearray()
    for index in (0, 7, 8, 10, 13):
        if empty_geometry and index == 13:
            continue
        pack_into('<ii', header, 8 + 8 * index, 152 + len(body), 4)
        body.extend(bytes(4))
    data = BytesIO()
    with ZipFile(data, 'w') as archive:
        for name in CONVERTED_MAPS if converted else ORIGINAL_MAPS:
            if name == omit:
                continue
            prefix = 'jg_' if converted else ''
            archive.writestr(f'maps/{name}.bsp', bytes(header + body))
            archive.writestr(f'scripts/{prefix}{name}.arena', f'{{\nmap "{name}"\ntype "ffa"\n}}\n')
            archive.writestr(f'shaders/{prefix}{name}.shader', 'test')
            if converted:
                archive.writestr(f'levelshots/{name}.png', b'\x89PNG\r\n\x1a\n')
            else:
                archive.writestr(f'levelshots/{name}.jpg', b'\xff\xd8\xff')
        if extra:
            archive.writestr(extra, 'unexpected')
    return data.getvalue()


def release(path, files):
    with ZipFile(path, 'w') as archive:
        for name, content in files.items():
            archive.writestr('JediAcademy/' + name, content)
        archive.writestr('JediAcademy/JAR-SHA256SUMS.txt', ''.join(
            f'{sha256(content).hexdigest()}  {name}\n' for name, content in files.items()))


def rejects(path, files):
    release(path, files)
    try:
        verifier.verify(path, '1.376.0', 'maptest')
    except ValueError:
        return
    raise AssertionError('Incomplete maps were accepted by the full release verifier')


with TemporaryDirectory() as directory:
    test = Path(directory) / 'release.zip'
    converted = pack(True)
    files = {sp + 'build-info.json': json.dumps(dict(Version='1.376.0', BuildId='maptest')).encode(),
             sp + ports: converted, mp + ports: converted, mp + originals: pack(False)}
    release(test, files)
    verifier.verify(test, '1.376.0', 'maptest')
    player = 'jar_mp.x86_64.exe'
    legacy = 'jar_sp.x86_64.exe'
    info = sp + 'build-info.json'
    runtime = {**files, player: b'launcher', mp + player: b'mp', sp + legacy: b'sp',
               'OpenJK/jar_gamex86_64.dll': b'game'}
    release(test, {**runtime, legacy: b'old launcher'})
    verifier.verify(test, '1.376.0', 'maptest')
    rejects(test, runtime)
    runtime[info] = json.dumps(dict(Version='1.376.0', BuildId='maptest', PlayerLauncher=player)).encode()
    release(test, runtime)
    verifier.verify(test, '1.376.0', 'maptest')
    rejects(test, {**runtime, legacy: b'unexpected launcher'})
    for missing in (player, mp + player, sp + legacy, 'OpenJK/jar_gamex86_64.dll'):
        rejects(test, {name: data for name, data in runtime.items() if name != missing})
    release(test, files)
    output = BytesIO()
    read_converted_pack(test, output)
    assert output.getvalue() == converted
    for path, is_port in ((sp + ports, True), (mp + ports, True), (mp + originals, False)):
        rejects(test, {key: val for key, val in files.items() if key != path})
        for omitted in CONVERTED_MAPS if is_port else ORIGINAL_MAPS:
            rejects(test, {**files, path: pack(is_port, omitted)})
    rejects(test, {**files, mp + originals: pack(False, empty_geometry=True)})
    rejects(test, {**files, mp + ports: pack(True, extra='autoexec.cfg')})
    rejects(test, {**files, mp + ports: pack(True, extra='textures/jg/../autoexec.cfg')})
    print('Release maps: all four maps present; missing packs, individual omissions and unrelated files rejected.')
