"""Legacy release artifacts must be installable on exactly their selected server."""
import importlib.util
import json
from pathlib import Path
import struct
import tempfile
import unittest
from unittest.mock import patch
from zipfile import ZipFile

SPEC = importlib.util.spec_from_file_location(
    "backend_package", Path(__file__).resolve().parents[1] / "backends" / "package.py")
pkg = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(pkg)


class LegacyPackageTests(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)
        self.release = "0.3.0-rc.1"
        self.loader = "26.40.6"
        self.project = self.root / "2640"
        self.output = self.root / "out"
        self.mod = self.project / "bin/MagicStar"
        self.assets = self.project / "runtime/config"
        self.mod.mkdir(parents=True)
        self.assets.mkdir(parents=True)
        (self.project / "config").mkdir()
        self.asset = self.assets / "p2168-start-game.definitions"
        self.asset.write_bytes(b"fixture")
        self.image = {"bds_image_version": "1.26.40.8", "bds_image_sha256": "a" * 64}
        (self.project / "config/backend-image.json").write_text(json.dumps(self.image))
        tooth = {"version": self.release, "variants": [{"dependencies": {
            "github.com/LiteLDev/LeviLamina": self.loader}}]}
        (self.project / "tooth.json").write_text(json.dumps(tooth))
        (self.project / "xmake.lua").write_text(f'    modVersion = "{self.release}",\n')
        (self.project / "manifest.json").write_text('{"version":"${modVersion}"}')
        manifest = {"name": "MagicStar", "entry": "MagicStar.dll", "version": self.release,
                    "type": "native", "platform": "server"}
        self.manifest = self.mod / "manifest.json"
        self.manifest.write_text(json.dumps(manifest))
        self.dll = self.mod / "MagicStar.dll"
        # Minimal PE header fixture for the existing archive validator; not executable.
        data = bytearray(512)
        data[:2] = b"MZ"
        struct.pack_into("<I", data, 60, 128)
        struct.pack_into("<4sHHIIIHHH", data, 128, b"PE\0\0", 0x8664, 1, 0, 0, 0, 240, 0x2000, 0x20B)
        self.dll.write_bytes(data + b"26.40.6\0" + b"1.26.40.8\0" + b"A" * 64)
        self.enterContext(patch.object(pkg, "ROOT", self.root))
        self.enterContext(patch.dict(pkg.RUNTIME, {self.loader: {
            "config/p2168-start-game.definitions": (7, pkg.digest(b"fixture"))}}))

    def build(self):
        return pkg.package(self.loader, self.output, False)

    def test_exact_members_and_identical_repeat(self):
        (self.assets / "config.json").write_text('{"private":true}')
        (self.mod / "MagicStar.pdb").write_bytes(b"debug")
        report = self.build()
        self.assertNotEqual(pkg.checkout_version(), self.release)
        self.assertEqual(report["version"], self.release)
        self.assertEqual(report["file"], f"MagicStar-{self.release}-LL-{self.loader}-windows-x64.zip")
        self.assertEqual(self.build(), report)
        self.assertEqual(sorted(report["members"]), sorted([
            pkg.DLL, pkg.MANIFEST, "MagicStar/config/p2168-start-game.definitions"]))
        with ZipFile(self.output / report["file"]) as bundle:
            self.assertEqual(bundle.read(pkg.DLL), self.dll.read_bytes())

    def test_stale_manifest_and_wrong_backend_fail_closed(self):
        self.dll.write_bytes(self.dll.read_bytes().replace(b"26.40.6", b"26.51.9"))
        with self.assertRaisesRegex(ValueError, "pinned backend"):
            self.build()
        self.manifest.write_text('{"version":"0.2.5"}')
        with self.assertRaisesRegex(ValueError, "manifest"):
            self.build()

    def test_child_version_must_match_xmake(self):
        for text in ('modVersion = "9.9.9",', '-- modVersion = "0.3.0-rc.1",',
                     'modVersion = "0.3.0-rc.1",\nmodVersion = "0.3.0-rc.1",'):
            with self.subTest(text=text):
                (self.project / "xmake.lua").write_text(text)
                with self.assertRaisesRegex(ValueError, "modVersion"):
                    self.build()
        self.assertFalse(self.output.exists())

    def test_wrong_loader_dependency(self):
        tooth = self.project / "tooth.json"
        tooth.write_text(tooth.read_text().replace(self.loader, "26.60.9"))
        with self.assertRaisesRegex(ValueError, "package pins"):
            self.build()

    def test_parent_version_in_child_binary_rejected(self):
        manifest = json.loads(self.manifest.read_text())
        manifest["version"] = pkg.checkout_version()
        self.manifest.write_text(json.dumps(manifest))
        with self.assertRaisesRegex(ValueError, "built manifest"):
            self.build()

    def test_invalid_profile_version(self):
        tooth = self.project / "tooth.json"
        for version in (None, "", "1.2", "../1.2.3", 3):
            with self.subTest(version=version):
                tooth.write_text(json.dumps({"version": version}))
                with self.assertRaisesRegex(ValueError, "version"):
                    self.build()

    def test_missing_and_modified_runtime_never_replace_good_package(self):
        report = self.build()
        self.asset.write_bytes(b"badfile")
        with self.assertRaisesRegex(ValueError, "runtime asset"):
            self.build()
        self.asset.unlink()
        with self.assertRaises(FileNotFoundError):
            self.build()
        self.assertEqual(pkg.digest((self.output / report["file"]).read_bytes()), report["sha256"])

    def test_modified_dll_header_fails_even_with_matching_pins(self):
        self.dll.write_bytes(b"XX" + self.dll.read_bytes()[2:])
        with self.assertRaisesRegex(ValueError, "DOS image header"):
            self.build()
        self.assertEqual(list(self.output.glob("*.zip")), [])

    def test_unexpected_member_rejected(self):
        report = self.build()
        archive = self.output / report["file"]
        with ZipFile(archive, "a") as bundle:
            bundle.writestr("MagicStar/debug.pdb", b"debug")
        with self.assertRaisesRegex(ValueError, "Unexpected"):
            pkg.verify(archive, pkg.collect(self.project, self.loader, self.release), self.release)


if __name__ == "__main__":
    unittest.main()
