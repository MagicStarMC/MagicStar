"""The test candidate is an exact list of files, never a copy of a working server."""
from dataclasses import replace
from hashlib import sha256
import json
from pathlib import Path
import struct
import sys
import tempfile
import unittest
from unittest.mock import patch
from zipfile import ZipFile

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import package_backend as pack
import extract_host_definitions as definitions


def fake_image(pins):
    body = bytearray(512)
    body[:2] = b"MZ"
    struct.pack_into("<I", body, 60, 64)
    struct.pack_into("<4sHHIIIHHH", body, 64, b"PE\0\0", 0x8664, 1, 0, 0, 0, 240, 0x2000, 0x20b)
    return bytes(body) + b"\0".join(s.encode("ascii") for s in pins) + b"\0"


class Candidate(unittest.TestCase):
    def setUp(self):
        self.project = Path(self.enterContext(tempfile.TemporaryDirectory()))
        self.target = replace(pack.targets()["2651"], version="1.0.0-test")
        self.archive = self.project / "candidate.zip"
        self.mod = self.project / "bin/MagicStar"
        self.mod.mkdir(parents=True)
        self.login = self.mod / "LegacyLogin.dll"
        self.login.write_bytes(fake_image(["VerifyLegacyLoginV1"]))
        (self.mod / "MagicStar.dll").write_bytes(fake_image([self.target.image, self.target.loader, self.target.sha256]))
        (self.mod / "manifest.json").write_text(json.dumps(dict(name="MagicStar", type="native", platform="server",
                                                                 version=self.target.version, entry="MagicStar.dll")))
        (self.mod / "extra-private-file").write_text("should never be published")
        self.exports = self.enterContext(patch.object(pack, "check_exports"))
        self.data = self.project / "runtime-data"
        self.data.mkdir()
        self.enterContext(patch.object(pack, "DATA_ROOT", self.data))
        pins = {}
        for name, (size, _) in pack.TABLES.items():
            sample = bytes(size)
            (self.data / Path(name).name).write_bytes(sample)
            pins[name] = (size, sha256(sample).hexdigest())
        self.enterContext(patch.object(pack, "TABLES", pins))

    def test_whitelist_digests_and_abi(self):
        receipt = pack.package(self.target, self.project, self.archive, self.login)
        self.assertEqual(receipt["profile"]["protocol"], 2193)
        self.assertEqual(receipt["required_local_input"], {})
        self.assertEqual(receipt["format"], 2)
        self.assertTrue(pack.TABLES.keys() <= receipt["files"].keys())
        self.assertEqual(self.exports.call_count, 2)
        with ZipFile(self.archive) as archive:
            self.assertEqual(set(archive.namelist()), set(pack.MEMBERS))
        self.assertEqual(pack.verify(self.target, self.archive), receipt)
        with self.assertRaisesRegex(ValueError, "profile"):
            pack.verify(replace(pack.targets()["2640"], version=self.target.version), self.archive)
        with self.assertRaises(FileExistsError):
            pack.package(self.target, self.project, self.archive, self.login)
        with ZipFile(self.archive, "a") as archive:
            archive.writestr("MagicStar/config/start-game.definitions", b"private")
        with self.assertRaisesRegex(ValueError, "Unexpected ZIP path"):
            pack.verify(self.target, self.archive)

    def test_same_inputs_pack_identically_without_private_runtime_files(self):
        (self.mod / "MagicStar.pdb").write_bytes(b"symbols")
        (self.mod / "config").mkdir()
        (self.mod / "config/private.json").write_bytes(b"{}")
        (self.mod / "config/start-game.definitions").write_bytes(b"user-owned")
        second = self.project / "second.zip"
        pack.package(self.target, self.project, self.archive, self.login)
        pack.package(self.target, self.project, second, self.login)
        self.assertEqual(self.archive.read_bytes(), second.read_bytes())
        with ZipFile(second) as z:
            self.assertEqual(z.read(pack.DLL), (self.mod / "MagicStar.dll").read_bytes())
            self.assertEqual(set(z.namelist()), set(pack.MEMBERS))

    def test_stale_manifest_or_wrong_loader_cannot_replace_a_verified_candidate(self):
        pack.package(self.target, self.project, self.archive, self.login)
        prior = self.archive.read_bytes()
        for stale in (replace(self.target, loader="26.51.1"), replace(self.target, version="0.3.0")):
            with self.subTest(target=stale), self.assertRaises(ValueError):
                pack.package(stale, self.project, self.archive, self.login)
            self.assertEqual(self.archive.read_bytes(), prior)
        (self.mod / "manifest.json").write_text('{"name":"MagicStar","version":"0.3.0"}')
        with self.assertRaisesRegex(ValueError, "manifest"):
            pack.package(self.target, self.project, self.archive, self.login)
        self.assertEqual(self.archive.read_bytes(), prior)

    def test_broken_pe_header_with_matching_pins_is_rejected(self):
        plugin = self.mod / "MagicStar.dll"
        plugin.write_bytes(b"XX" + plugin.read_bytes()[2:])
        with self.assertRaisesRegex(ValueError, "DOS image header"):
            pack.package(self.target, self.project, self.archive, self.login)
        self.assertFalse(self.archive.exists())

    def test_substitution_and_missing_export(self):
        self.exports.side_effect = ValueError("missing exports")
        with self.assertRaisesRegex(ValueError, "missing exports"):
            pack.package(self.target, self.project, self.archive, self.login)
        self.assertFalse(self.archive.exists())
        self.exports.side_effect = None
        pack.package(self.target, self.project, self.archive, self.login)
        different = self.project / "substituted.zip"
        with ZipFile(self.archive) as source, ZipFile(different, "x") as destination:
            for name in source.namelist():
                contents = source.read(name)
                destination.writestr(name, contents + b"\0" if name == pack.LOGIN else contents)
        with self.assertRaisesRegex(ValueError, "digest"):
            pack.verify(self.target, different)

    def test_2660_offline_login_requires_complete_exports(self):
        target = replace(self.target, name="2660")
        with (self.mod / "MagicStar.dll").open("ab") as library:
            library.write(b"VerifyOfflineLoginV1\0")
        self.exports.return_value = pack.LOGIN_2259_EXPORTS - {"VerifyOfflineLoginV1"}
        with self.assertRaisesRegex(ValueError, "VerifyOfflineLoginV1"):
            pack.package(target, self.project, self.archive, self.login)
        self.assertFalse(self.archive.exists())
        self.exports.return_value = pack.LOGIN_2259_EXPORTS
        pack.package(target, self.project, self.archive, self.login)
        self.exports.return_value = {"VerifyLegacyLoginV1"}
        with self.assertRaisesRegex(ValueError, "VerifyOfflineLoginV1"):
            pack.verify(target, self.archive)

    def test_legacy_self_signed_requires_matching_companion(self):
        target = replace(self.target, name="2660")
        with (self.mod / "MagicStar.dll").open("ab") as library:
            library.write(b"VerifyLegacySelfSignedV1\0")
        self.exports.return_value = pack.LOGIN_2259_EXPORTS
        with self.assertRaisesRegex(ValueError, "VerifyLegacySelfSignedV1"):
            pack.package(target, self.project, self.archive, self.login)
        self.exports.return_value = pack.LOGIN_2259_EXPORTS | {"VerifyLegacySelfSignedV1"}
        pack.package(target, self.project, self.archive, self.login)
        pack.verify(target, self.archive)

    def test_discovery_binding_cannot_ship_with_the_login_only_dll(self):
        with (self.mod / "MagicStar.dll").open("ab") as library:
            library.write(b"MSStartDiscoveryV1\0")
        self.exports.return_value = {"VerifyLegacyLoginV1", "MSStartDiscoveryV1"}
        with self.assertRaisesRegex(ValueError, "discovery companion"):
            pack.package(self.target, self.project, self.archive, self.login)
        self.assertFalse(self.archive.exists())
        self.exports.return_value |= pack.DISCOVERY_EXPORTS
        pack.package(self.target, self.project, self.archive, self.login)
        self.assertTrue(self.archive.exists())

    def test_table_pins_are_independent_of_the_generated_receipt(self):
        (self.data / definitions.COMPONENTS).write_bytes(b"x" * definitions.COMPONENT_SIZE)
        with self.assertRaisesRegex(ValueError, "runtime table mismatch"):
            pack.package(self.target, self.project, self.archive, self.login)
        self.assertFalse(self.archive.exists())

    def test_probe_only_binary_cannot_be_packaged(self):
        with (self.mod / "MagicStar.dll").open("ab") as library:
            library.write(b"MAGICSTAR_ISOLATED_FIXTURE")
        with self.assertRaisesRegex(ValueError, "test-only"):
            pack.package(self.target, self.project, self.archive, self.login)

    def test_stable_dual_host_requires_both_halves_even_for_a_single_lane_build(self):
        target = pack.targets()["2651"]
        manifest = self.mod / "manifest.json"
        manifest.write_bytes(pack.server_manifest(target.version))
        with self.assertRaisesRegex(ValueError, "missing the managed transport"):
            pack.package(target, self.project, self.archive, self.login)
        self.assertFalse(self.archive.exists())

    def test_missing_transport_pair(self):
        self.assertEqual({p.name for p in pack.targets().values() if p.managed_raknet},
                         {"2632", "2640", "2651", "2660"})
        with self.assertRaisesRegex(ValueError, "NetherNet-capable"):
            pack.package(replace(self.target, name="2620"), self.project, self.archive, self.login, self.project)
        with (self.mod / "MagicStar.dll").open("ab") as library:
            library.write(b"msrak-pair-sha256:" + b"a" * 64)
        with self.assertRaisesRegex(ValueError, "transport companion"):
            pack.package(self.target, self.project, self.archive, self.login)
        self.assertFalse(self.archive.exists())

    def test_server_abi_requires_loader_and_all_originals(self):
        loader = self.project / "plugins/LeviLamina"
        loader.mkdir(parents=True)
        (loader / "LeviLamina.dll").write_bytes(b"example")
        (loader / "manifest.json").write_text(json.dumps({"name": "LeviLamina", "version": self.target.loader}))
        with self.assertRaisesRegex(ValueError, "missing original"):
            pack.check_installation(self.target, self.project)
        target = replace(self.target, sha256=sha256(b"stock").hexdigest().upper())
        (self.project / "bedrock_server.exe.bak").write_bytes(b"stock")
        pack.check_installation(target, self.project)
        with self.assertRaisesRegex(ValueError, "LeviLamina"):
            pack.check_installation(replace(target, loader="26.32.0"), self.project)
        (self.project / "bedrock_server.exe").write_bytes(b"different")
        with self.assertRaisesRegex(ValueError, "BDS image mismatch"):
            pack.check_installation(target, self.project)

    def test_local_components_have_a_separate_pin_and_exact_length(self):
        path = self.project / definitions.COMPONENTS
        expected = bytes(definitions.COMPONENT_SIZE)
        with patch.object(definitions, "COMPONENT_DIGEST", sha256(expected).hexdigest()):
            path.write_bytes(expected)
            self.assertEqual(definitions.verified_components(path), expected)
            for bad in (expected[:-1], b"x" + expected[1:], expected + b"x"):
                path.write_bytes(bad)
                with self.assertRaisesRegex(ValueError, "component set mismatch"):
                    definitions.verified_components(path)

    def test_only_exact_definitions_are_extracted(self):
        capture = self.project / "start-game"
        payload = definitions.PREFIX.ljust(definitions.SIZE, b"\0")
        capture.write_bytes(b"not definitions" + payload + b"not definitions")
        with self.assertRaisesRegex(ValueError, "mismatch"):
            definitions.verified_definitions(capture)
        with patch.object(definitions, "DIGEST", sha256(payload).hexdigest()):
            self.assertEqual(definitions.verified_definitions(capture), payload)
            capture.write_bytes(payload + payload)
            with self.assertRaisesRegex(ValueError, "single"):
                definitions.verified_definitions(capture)


if __name__ == "__main__":
    unittest.main()
