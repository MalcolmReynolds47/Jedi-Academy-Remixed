"""Exercise replacement, rollback and repair without an installed game."""
from io import BytesIO
from pathlib import Path
from zipfile import ZipFile, BadZipFile
import json
from tempfile import TemporaryDirectory
import unittest
from unittest.mock import patch

import install
import build
import sys


class DeploymentTest(unittest.TestCase):
    def setUp(self):
        temp = TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.game = Path(temp.name) / "GameData"
        self.payload = Path(temp.name) / "payload"
        self.game.mkdir()
        self.payload.mkdir()
        (self.game / "a").write_bytes(b"old launcher")
        (self.game / "other.cfg").write_bytes(b"custom")
        for name in ("a", "b", "c"):
            (self.payload / name).write_bytes(name.encode())
        self.closed = patch.object(install, "check_closed")
        self.closed.start()
        self.addCleanup(self.closed.stop)

    def deploy(self):
        install.deploy(self.payload, self.game, None)

    def test_media_reuse_checks_recipe_file_list_and_installed_bytes(self):
        receipt = self.game / install.RECEIPT
        receipt.parent.mkdir()
        receipt.write_text(json.dumps({"recipe": "current", "files": {"a": install.digest(self.game / "a")}}))
        self.assertTrue(install.reuse_media(self.game, "current", ["a"]))
        self.assertFalse(install.reuse_media(self.game, "changed", ["a"]))
        self.assertFalse(install.reuse_media(self.game, "current", ["a", "b"]))
        (self.game / "a").write_bytes(b"damaged")
        self.assertFalse(install.reuse_media(self.game, "current", ["a"]))

    def test_upgrade_and_reinstall(self):
        self.deploy()
        backups = list((self.game / "JA-R Backups").glob("*/a"))
        self.assertEqual([path.read_bytes() for path in backups], [b"old launcher"])
        timestamp = (self.game / "a").stat().st_mtime_ns
        self.deploy()
        self.assertEqual((self.game / "a").stat().st_mtime_ns, timestamp)
        self.assertEqual(list((self.game / "JA-R Backups").glob("*/a")), backups)
        self.assertEqual((self.game / "other.cfg").read_bytes(), b"custom")

    def test_partial_upgrade_rolls_back_new_and_replaced_files(self):
        replace = install.replace_file

        def fail_last(source, destination):
            if destination == self.game / "c":
                raise PermissionError("locked file")
            replace(source, destination)

        with patch.object(install, "replace_file", side_effect=fail_last):
            with self.assertRaises(PermissionError):
                self.deploy()
        self.assertEqual((self.game / "a").read_bytes(), b"old launcher")
        self.assertFalse((self.game / "b").exists())
        self.assertFalse((self.game / "c").exists())
        self.assertEqual((self.game / "other.cfg").read_bytes(), b"custom")


class PackageTest(unittest.TestCase):
    def test_one_launcher_and_private_engines(self):
        files = build.native_files(Path("stage"))
        self.assertEqual({name for name in files if "/" not in name and name.endswith(".exe")},
                         {"jar_mp.x86_64.exe"})
        self.assertIn("JediAcademyRemixed/jar_sp.x86_64.exe", files)
        self.assertIn("JediAcademyRemixedMP/jar_mp.x86_64.exe", files)
        self.assertIn("OpenJK/jar_gamex86_64.dll", files)
        for alias in ("Play-JA-R-Multiplayer.cmd", "Play-JA-R-Multiplayer-Rend2.cmd"):
            self.assertIn("jar_mp.x86_64.exe", files[alias].read_text())

    def test_incomplete_map_package_preserves_previous_zip(self):
        with TemporaryDirectory() as temp:
            root = Path(temp)
            output = root / "release.zip"
            output.write_bytes(b"previous release")
            def fail(stage, downloads, candidate):
                candidate.write_bytes(b"partial payload")
                raise ValueError("Missing original map")
            with patch.object(build, "ROOT", root), patch.object(build, "make_payload", side_effect=fail), \
                 patch.object(sys, "argv", ["build.py", str(root/"stage"), str(output)]):
                with self.assertRaisesRegex(ValueError,"Missing original map"):
                    build.main()
            self.assertEqual(output.read_bytes(), b"previous release")


class MapInstallationTest(unittest.TestCase):
    def setUp(self):
        temp = TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)
        self.game = self.root / "steamapps/common/Jedi Academy/GameData"
        self.game.mkdir(parents=True)
        self.work = self.root / "work"
        self.work.mkdir()
        self.setup_dir = self.root / "installer"
        self.setup_dir.mkdir()
        self.enterContext(patch.object(install, "SOURCE", install.ROOT.parents[1]))
        self.enterContext(patch.object(install, "ROOT", self.setup_dir))
        self.enterContext(patch.object(install, "steam_libraries", return_value=[]))
        self.enterContext(patch.object(install, "check_closed"))

    def converted(self):
        raw = BytesIO()
        with ZipFile(raw, "w") as pack:
            for name in ("gm_construct", "gm_flatgrass"):
                pack.write(install.SOURCE / "assets/mp/play-maps/maps/jar_switchyard.bsp", f"maps/{name}.bsp")
                pack.writestr(f"levelshots/{name}.png", bytes.fromhex("89504e470d0a1a0a"))
                pack.writestr(f"scripts/jg_{name}.arena", f'map "{name}"\ntype "ffa"\n')
                pack.writestr(f"shaders/jg_{name}.shader", "fixture")
        return raw.getvalue()

    def test_with_maps_setup_bundles_and_imports_the_staged_pack(self):
        data = self.converted()
        stage = self.root / "stage"
        converted = stage / build.MP / build.CONVERTED_PACK
        converted.parent.mkdir(parents=True)
        converted.write_bytes(data)
        output = self.root / "setup.zip"
        with patch.object(build, "ROOT", self.root), patch.object(build, "make_payload"):
            with patch.object(sys, "argv", ["build.py", str(stage), str(output)]):
                build.main()
            with ZipFile(output) as archive:
                self.assertNotIn(build.CONVERTED_PACK, archive.namelist())
            with patch.object(sys, "argv", ["build.py", str(stage), str(output), "--with-staged-maps"]):
                build.main()
                with ZipFile(output) as archive:
                    self.assertEqual(archive.namelist().count(build.CONVERTED_PACK), 1)
                    archive.extract(build.CONVERTED_PACK, self.setup_dir)
                previous = output.read_bytes()
                converted.write_bytes(b"invalid local map pack")
                with self.assertRaises(BadZipFile):
                    build.main()
                self.assertEqual(output.read_bytes(), previous)
        maps = install.prepare_maps(self.game, self.work)
        self.assertEqual(set(maps), {Path(mode) / build.CONVERTED_PACK for mode in (install.MP, install.SP)})
        self.assertTrue(all(path.read_bytes() == data for path in maps.values()))

    def test_with_maps_filename_always_requires_both_converted_maps(self):
        stage = self.root / "stage"
        pack = stage / build.MP / build.CONVERTED_PACK
        pack.parent.mkdir(parents=True)
        output = self.root / "JA-R-Windows-x64-With-Maps.zip"
        with patch.object(build, "ROOT", self.root), patch.object(build, "make_payload"), \
             patch.object(sys, "argv", ["build.py", str(stage), str(output)]):
            with self.assertRaises(FileNotFoundError):
                build.main()
            self.assertFalse(output.exists())
            pack.write_bytes(self.converted())
            build.main()
            with ZipFile(output) as archive:
                self.assertEqual(archive.read(build.CONVERTED_PACK), pack.read_bytes())
            previous = output.read_bytes()
            with ZipFile(pack, "w") as incomplete:
                incomplete.writestr("maps/gm_construct.bsp", b"incomplete")
            with self.assertRaises(ValueError):
                build.main()
            self.assertEqual(output.read_bytes(), previous)

    def test_map_zip_install_repairs_existing_mp_and_preserves_other_files(self):
        data = self.converted()
        share = self.setup_dir / "JA-R-1.257.0-GMod-Maps.zip"
        with ZipFile(share, "w") as pack:
            pack.writestr("JediAcademyRemixedMP/jar-gmod-maps.pk3", data)
            pack.writestr("INSTALL-MAPS.txt", "instructions")
        extras = install.prepare_maps(self.game, self.work)
        mp = self.game / install.MP / "jar-gmod-maps.pk3"
        sp = self.game / install.SP / mp.name
        empty = self.root / "payload"
        empty.mkdir()
        install.deploy(empty, self.game, None, extras)
        self.assertEqual(mp.read_bytes(), data)
        self.assertEqual(sp.read_bytes(), data)
        self.assertFalse((self.game / "INSTALL-MAPS.txt").exists())
        share.unlink()
        mp.write_bytes(b"corrupt")
        extras = install.prepare_maps(self.game, self.work)
        install.deploy(empty, self.game, None, extras)
        self.assertEqual(mp.read_bytes(), sp.read_bytes())
        self.assertEqual(next((self.game/"JA-R Backups").rglob(mp.name)).read_bytes(), b"corrupt")

    def test_invalid_explicit_source_does_not_touch_installed_files(self):
        bad = self.setup_dir / "input.pk3"
        bad.write_bytes(b"not a PK3")
        with self.assertRaises(BadZipFile):
            install.prepare_maps(self.game, self.work, map_pack=bad)
        self.assertFalse((self.game / install.MP).exists())

    def test_steam_discovery_uses_packaged_converter_and_missing_gmod_is_optional(self):
        self.assertEqual(install.prepare_maps(self.game, self.work), {})
        gmod = self.game.parent.parent / "GarrysMod"
        maps = gmod / "garrysmod/maps"
        maps.mkdir(parents=True)
        for name in ("gm_construct", "gm_flatgrass"):
            (maps / (name + ".bsp")).touch()
        (maps.parent / "garrysmod_dir.vpk").touch()
        converted = self.converted()
        def run(source, script, source_arg, gmod_arg, output_arg, output):
            self.assertEqual((source,script,source_arg,gmod_arg,output_arg),
                             (install.SOURCE,"port-gmod-maps.py","--gmod",gmod,"--output"))
            output.write_bytes(converted)
        with patch.object(install, "builder", side_effect=run):
            files = install.prepare_maps(self.game, self.work)
        self.assertEqual(set(files), {Path(install.MP)/"jar-gmod-maps.pk3",Path(install.SP)/"jar-gmod-maps.pk3"})
        self.assertTrue(all(path.read_bytes()==converted for path in files.values()))


if __name__ == "__main__":
    unittest.main()
