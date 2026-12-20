"""Build the offline Windows installer from a clean CMake install tree."""
from argparse import ArgumentParser
from hashlib import sha256
import json
import os
from pathlib import Path
from shutil import copyfileobj
import re
import subprocess
import sys
from tempfile import TemporaryDirectory
import urllib.request
from zipfile import ZIP_DEFLATED, ZipFile, ZipInfo

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path.insert(0, str(ROOT / "scripts"))
from jar_release_maps import CONVERTED_PACK, check_map_pack

DOWNLOADS = {
    "python.zip": ("https://www.python.org/ftp/python/3.13.17/python-3.13.17-embed-amd64.zip",
                   "9e35319bffedab8b36ad44d8f377cb4f1733bcec257a0b6d04d94f01486ddb38"),
    "pillow.whl": ("https://files.pythonhosted.org/packages/d7/ed/1b16fb66a37e1b9e41370b93b2c614c7da761a5b2a41dc333f7af4639962/pillow-13.0.0-cp313-cp313-win_amd64.whl",
                   "9dda0788a9932776a75d8bcc020076edc308ce2508b51f6739a45e3158b3fc42"),
    "numpy.whl": ("https://files.pythonhosted.org/packages/0c/88/e2eaa6cffb115b85ed7c7c87775cb8bcf0816816bc98ca8dbfa2ee33fe6e/numpy-2.3.5-cp313-cp313-win_amd64.whl",
                  "00dc4e846108a382c5869e77c6ed514394bdeb3403461d25a829711041217d5b"),
    "srctools.whl": ("https://files.pythonhosted.org/packages/91/be/8d8606227cf06c7e4d7a8060e7a881673eb6c4a531eb80e6c54eee2609d3/srctools-2.7.0-cp313-cp313-win_amd64.whl",
                     "51598434f90fe33f9a7879df37a2bcd73186b95106878ae385f1a07fefcde67a"),
    "attrs.whl": ("https://files.pythonhosted.org/packages/64/b4/17d4b0b2a2dc85a6df63d1157e028ed19f90d4cd97c36717afef2bc2f395/attrs-26.1.0-py3-none-any.whl",
                 "c647aa4a12dfbad9333ca4e71fe62ddc36f4e63b2d260a37a8b83d2f043ac309"),
    "typing_extensions.whl": ("https://files.pythonhosted.org/packages/49/d3/b8441a820a491ddfc024b0b0cf0393375b75ea13866d9c66727e54c2fc80/typing_extensions-4.16.0-py3-none-any.whl",
                              "481caa481374e813c1b176ada14e97f1f67a4539ce9cfeb3f350d78d6370c2e8"),
    "useful_types.whl": ("https://files.pythonhosted.org/packages/13/23/c194fd6c6258727f694e22b106c262c7d2678049dbc2d2045743e235f43a/useful_types-0.2.1-py3-none-any.whl",
                         "0dca32763d7271b5c8c7c395c44c10d09dba47a41aec97dcb085041ad096e0e9"),
}
SP, MP = "JediAcademyRemixed", "JediAcademyRemixedMP"
CRT = ("concrt140.dll", "msvcp140.dll", "msvcp140_1.dll", "msvcp140_2.dll",
       "msvcp140_atomic_wait.dll", "msvcp140_codecvt_ids.dll", "vcruntime140.dll", "vcruntime140_1.dll")
BUILDERS = ("build-appearance", "build-mp-interface", "build-mp-effects", "build-mp-legacy-droids",
            "build-yt1300", "build-mp-player-models", "build-legacy-npcs", "build-sandbox-icons", "jar_catalog_assets",
            "jar_zip_members", "jar_galak_shield", "jar_release_maps", "port-gmod-maps", "gmod_model_mesh", "gmod_model_collision")


def dependency(directory, name):
    url, expected = DOWNLOADS[name]
    path = directory / name
    if not path.is_file():
        with urllib.request.urlopen(url, timeout=90) as response:
            path.write_bytes(response.read())
    if sha256(path.read_bytes()).hexdigest() != expected:
        raise ValueError(f"Unexpected SHA-256 for {name}")
    return path


def native_files(stage):
    files = {name: stage / name for name in ("jar_mp.x86_64.exe", "OpenJK/jar_gamex86_64.dll")}
    for folder, names in (
        (SP, ("jar_sp.x86_64.exe", "rdjar-rend2_x86_64.dll", "rdjar-vanilla_x86_64.dll", "SDL2.dll")),
        (MP, ("jar_mp.x86_64.exe", "jar_server.x86_64.exe", "rdjar-mp-rend2_x86_64.dll",
              "rdjar-mp-vanilla_x86_64.dll", "cgamex86_64.dll", "jampgamex86_64.dll", "uix86_64.dll")),
    ):
        for name in (*names, *CRT):
            files[f"{folder}/{name}"] = stage / folder / name
        for target, source in (("LICENSE.txt", "LICENSE.txt"), ("Box3D-LICENSE.txt", "lib/box3d/LICENSE"),
                               ("SDL2-license.txt", "lib/SDL2/include/SDL_copying.h"),
                               ("Renderer-notices.txt", "docs/JAR-renderer-notices.txt")):
            files[f"{folder}/{target}"] = ROOT / source
    files[f"{MP}/SDL2.dll"] = files[f"{SP}/SDL2.dll"]
    for name in ("Host-JA-R-Server.cmd", "Play-JA-R-Multiplayer.cmd", "Play-JA-R-Multiplayer-Rend2.cmd"):
        files[name] = ROOT / "assets/mp" / name
    for name in ("jar-mp-controls.cfg", "jar-server-example.cfg"):
        files[f"{MP}/{name}"] = ROOT / "assets/mp" / name
    files[f"{MP}/JAR-multiplayer.md"] = ROOT / "docs/JAR-multiplayer.md"
    files[f"{MP}/JAR-campaign.md"] = ROOT / "docs/JAR-campaign.md"
    return files


def release_version():
    header = (ROOT / "shared/qcommon/jar_release.h").read_text()
    return ".".join(re.search(r"#define JAR_VERSION_" + part + r" (\d+)", header)[1]
                    for part in ("MAJOR", "MINOR", "PATCH"))


def make_payload(stage, downloads, payload):
    manifest = {}
    with ZipFile(payload, "w", ZIP_DEFLATED, compresslevel=9) as archive:
        for name, path in sorted(native_files(stage).items()):
            data = path.read_bytes()
            for marker in ("c:\\users\\", "c:/users/", "onedrive"):
                if any(marker.encode(enc) in data.lower() for enc in ("ascii", "utf-16-le")):
                    raise ValueError(f"Private build path in {name}. Use a neutral native build directory.")
            archive.writestr("GameData/" + name, data)
            manifest[name] = sha256(data).hexdigest()
        with TemporaryDirectory() as work:
            original_pack = Path(work) / "jar-play-maps.pk3"
            subprocess.run([sys.executable, "-B", str(ROOT / "scripts/build-play-maps.py"),
                            "--output", str(original_pack)], check=True)
            with original_pack.open("rb") as stream:
                check_map_pack(stream, converted=False)
                stream.seek(0)
                data = stream.read()
            name = f"{MP}/{original_pack.name}"
            archive.writestr("GameData/" + name, data)
            manifest[name] = sha256(data).hexdigest()
        version = release_version()
        info = json.dumps({"Schema": 1, "Version": version, "BuildId": "release-" + version,
                           "PlayerLauncher": "jar_mp.x86_64.exe",
                           "Configuration": "Release", "SourceTag": "v" + version}, indent=2).encode()
        archive.writestr("GameData/" + SP + "/build-info.json", info)
        manifest[SP + "/build-info.json"] = sha256(info).hexdigest()
        archive.writestr("native.json", json.dumps(manifest, sort_keys=True))
        archive.write(HERE / "install.py", "install.py")
        source_files = [ROOT / "scripts" / (name + ".py") for name in BUILDERS]
        source_files += [ROOT / name for name in ("code/game/anims.h", "codemp/game/anims.h",
                         "shared/qcommon/jar_galak_anims.h", "codemp/cgame/cg_weaponinit.c",
                         "assets/mp/ext_data/npcs/jar_phase_warden.npc")]
        for folder in ("font-sources", "projectile-fallbacks", "melee-definitions", "jar"):
            source_files.extend(p for p in (ROOT / "assets" / folder).rglob("*") if p.is_file())
        for path in sorted(source_files):
            archive.write(path, "source/" + path.relative_to(ROOT).as_posix())
        for name in DOWNLOADS:
            prefix = "python/" if name == "python.zip" else "python/Lib/"
            with ZipFile(dependency(downloads, name)) as library:
                for member in library.namelist():
                    if member.endswith("/") or member.endswith("._pth"):
                        continue
                    archive.writestr(prefix + member, library.read(member))
        archive.writestr("python/python313._pth", "python313.zip\n.\nLib\n")


def main():
    parser = ArgumentParser(description=__doc__)
    parser.add_argument("native", type=Path, help="CMake installation's JediAcademy folder")
    parser.add_argument("output", type=Path)
    parser.add_argument("--with-staged-maps", action="store_true",
                        help="Include the verified local Construct and Flatgrass pack in the setup ZIP")
    args = parser.parse_args()
    bundle_maps = args.with_staged_maps or args.output.name.casefold().endswith("-with-maps.zip")
    if bundle_maps and args.output.suffix.lower() != ".zip":
        parser.error("--with-staged-maps requires a ZIP output")
    scratch = ROOT / "build/installer"
    scratch.mkdir(parents=True, exist_ok=True)
    downloads = ROOT / "build/downloads"
    downloads.mkdir(exist_ok=True)
    if args.output.suffix.lower() == ".zip":
        args.output.parent.mkdir(parents=True, exist_ok=True)
        with TemporaryDirectory(dir=args.output.parent) as temp:
            candidate = Path(temp) / args.output.name
            make_payload(args.native, downloads, candidate)
            with ZipFile(candidate, "a", ZIP_DEFLATED) as archive:
                if bundle_maps:
                    with (args.native / MP / CONVERTED_PACK).open("rb") as stream:
                        check_map_pack(stream)
                        stream.seek(0)
                        with archive.open(ZipInfo(CONVERTED_PACK), "w") as output:
                            copyfileobj(stream, output)
                for name in ("Install JA-R.cmd", "START-HERE.txt"):
                    archive.writestr(name, (HERE / name).read_text(encoding="utf-8").replace("\n", "\r\n").encode())
            candidate.replace(args.output)
        print(sha256(args.output.read_bytes()).hexdigest(), args.output.name)
        return
    payload = scratch / "payload.zip"
    make_payload(args.native, downloads, payload)
    version = release_version()
    metadata = scratch / "Release.cs"
    checksum = sha256(payload.read_bytes()).hexdigest()
    metadata.write_text(f'[assembly: System.Reflection.AssemblyVersion("{version}.0")]\n'
                        f'internal static class Release {{ public const string Version = "{version}"; '
                        f'public const string Hash = "{checksum}"; }}', encoding="ascii")
    csc = Path(os.environ["WINDIR"]) / "Microsoft.NET/Framework64/v4.0.30319/csc.exe"
    args.output.parent.mkdir(parents=True, exist_ok=True)
    subprocess.run([str(csc), "/nologo", "/codepage:65001", "/target:winexe", "/platform:x64", "/optimize+",
                    "/win32manifest:" + str(HERE / "setup.manifest"),
                    "/resource:" + str(payload) + ",bundle", "/out:" + str(args.output),
                    "/reference:System.IO.Compression.dll", "/reference:System.IO.Compression.FileSystem.dll",
                    "/reference:System.Windows.Forms.dll", "/reference:System.Drawing.dll",
                    str(metadata), str(HERE / "Setup.cs")], check=True)
    print(sha256(args.output.read_bytes()).hexdigest(), args.output.name)


if __name__ == "__main__":
    main()
