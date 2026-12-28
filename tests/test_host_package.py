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
    return bytes(body) + b"\0".join(s.encode("ascii") for s in pins)


class Candidate(unittest.TestCase):
    def setUp(self):
        self.project = Path(self.enterContext(tempfile.TemporaryDirectory()))
        self.target = pack.targets()["2651"]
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

    def test_whitelist_digests_and_abi(self):
        receipt = pack.package(self.target, self.project, self.archive, self.login)
        self.assertEqual(receipt["profile"]["protocol"], 2193)
        self.assertEqual(self.exports.call_count, 2)
        with ZipFile(self.archive) as archive:
            self.assertEqual(set(archive.namelist()), set(pack.MEMBERS))
        self.assertEqual(pack.verify(self.target, self.archive), receipt)
        with self.assertRaisesRegex(ValueError, "profile"):
            pack.verify(pack.targets()["2640"], self.archive)
        with self.assertRaises(FileExistsError):
            pack.package(self.target, self.project, self.archive, self.login)
        with ZipFile(self.archive, "a") as archive:
            archive.writestr("MagicStar/config/start-game.definitions", b"private")
        with self.assertRaisesRegex(ValueError, "Unexpected ZIP path"):
            pack.verify(self.target, self.archive)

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

    def test_missing_transport_pair(self):
        with self.assertRaisesRegex(ValueError, "2660"):
            pack.package(self.target, self.project, self.archive, self.login, self.project)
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
