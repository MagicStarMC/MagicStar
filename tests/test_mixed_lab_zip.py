"""Exercise the lab ZIP boundary without loading any binary or requiring an SDK."""

from contextlib import redirect_stdout
import hashlib
from io import BytesIO, StringIO
import json
from pathlib import Path
import struct
import sys
import tempfile
import unittest
from unittest.mock import patch
from zipfile import ZipFile

ROOT = Path(__file__).resolve().parents[1]
with patch.object(sys, "path", [str(ROOT / "tools"), *sys.path]):
    import check_release_zip as release
    from check_managed_raknet import require_test_passes
    import stage_mixed_lab as lab


def pe_image(payload, machine=0x8664):
    dos = b"MZ" + bytes(58) + struct.pack("<I", 64)
    coff = struct.pack("<4sHHIIIHH", b"PE\0\0", machine, 1, 0, 0, 0, 112, 0x2002)
    return dos + coff + b"\x0b\x02" + bytes(110 + 40) + payload


class MixedLabZipTests(unittest.TestCase):
    def setUp(self):
        self.plugin = Path(self.enterContext(tempfile.TemporaryDirectory(dir=ROOT)))
        self.archive = self.plugin / "candidate.zip"
        self.transport = self.plugin / "msrak.dll"
        self.transport.write_bytes(pe_image(b"transport"))
        header, stamp = lab.checked_header(b"example header\n", self.transport.read_bytes())
        self.header = self.plugin / "msrak.h"
        self.header.write_bytes(header)
        self.dll = self.plugin / "MagicStar.dll"
        self.dll.write_bytes(pe_image(b"MSClaimAvailable\0MSSetServerStatus\0MagicStar dual_transport status=requested protocol=2225\0"
                                      b"MagicStar mixed_players tick=\0" + stamp))
        self.metadata = dict(name="MagicStar", entry="MagicStar.dll", type="native",
                             platform="server", version=release.checkout_version())
        self.manifest = self.plugin / "manifest.json"
        self.manifest.write_text(json.dumps(self.metadata), encoding="utf-8")
        definition = ROOT / "tools/managed_raknet/native/msrak.def"
        self.exports = [s for s in definition.read_text(encoding="ascii").split() if s.startswith("MS")]
        self.modules = (b"path\tmagicstar/managedraknet\nbuild\t-trimpath=true\n"
                        b"build\t-buildmode=c-shared\n=>\t../raknet\t(devel)\n")
        self.enterContext(patch.object(lab.subprocess, "check_output", self.inspect_transport))
        self.version, self.paths = lab.build_inputs(self.plugin, self.transport)

    def inspect_transport(self, command):
        if command == ["llvm-readobj", "--coff-exports", self.transport]:
            return "".join(f"  Name: {symbol}\n" for symbol in self.exports).encode()
        self.assertEqual(command, ["go", "version", "-m", self.transport])
        return self.modules

    def reject_changes(self, changes, reason):
        members = {name: path.read_bytes() for name, path in self.paths.items()}
        members.update(changes)
        archive = BytesIO()
        with ZipFile(archive, "w") as bundle:
            for name, content in members.items():
                if content is not None:
                    bundle.writestr(name, content)
        with self.assertRaisesRegex(ValueError, reason):
            lab.verify(archive, self.version, self.paths)

    def test_dual_release_differs_from_legacy_format(self):
        expected = {name: hashlib.sha256(self.paths[name].read_bytes()).hexdigest()
                    for name in (lab.DLL, lab.TRANSPORT)}
        self.assertEqual(lab.stage(self.archive, self.version, self.paths), expected)
        self.assertEqual(lab.verify(self.archive, self.version, self.paths), expected)
        with ZipFile(self.archive) as bundle:
            self.assertCountEqual(bundle.namelist(), release.DUAL_LIMITS)
            with self.assertRaisesRegex(ValueError, "Unexpected ZIP path"):
                release.checked_members(bundle)

    def test_existing_candidate_is_preserved(self):
        self.archive.write_bytes(b"prior candidate")
        with self.assertRaises(FileExistsError):
            lab.stage(self.archive, self.version, self.paths)
        self.assertEqual(self.archive.read_bytes(), b"prior candidate")

    def test_release_cli_requires_transport_and_reports_its_digest(self):
        expected = lab.stage(self.archive, self.version, self.paths)
        args = ["check_release_zip.py", str(self.archive), "--json", "--dll", str(self.dll)]
        with patch.object(sys, "argv", args), redirect_stdout(StringIO()) as output:
            release.main()
        receipt = json.loads(output.getvalue())
        self.assertEqual(receipt["transport"]["sha256"], expected[release.TRANSPORT])
        self.assertEqual(receipt["dll"]["sha256"], expected[release.DLL])
        with ZipFile(self.archive, "w") as bundle:
            for member, path in self.paths.items():
                if member != release.TRANSPORT:
                    bundle.write(path, member)
        with patch.object(sys, "argv", args), patch.object(sys, "stderr", StringIO()) as errors:
            with self.assertRaises(SystemExit) as failure:
                release.main()
            self.assertEqual(failure.exception.code, 1)
            self.assertIn("Missing ZIP paths: MagicStar/msrak.dll", errors.getvalue())

    def test_both_dlls_must_be_present_x64_and_match_this_build(self):
        for member in (lab.DLL, lab.TRANSPORT):
            with self.subTest(member=member):
                self.reject_changes({member: None}, "Missing ZIP paths")
                self.reject_changes({member: pe_image(b"x86", 0x14C)}, "expected a Windows x64")
                self.reject_changes({member: pe_image(b"other build")}, "differs from this build")

    def test_no_runtime_files_or_replaced_notices(self):
        for extra in ("server.log", "config.json"):
            with self.subTest(extra=extra):
                self.reject_changes({lab.DIRECTORY + extra: b"extra"}, "Unexpected ZIP path")
        self.reject_changes({"MagicStar/licenses/go-raknet-MIT.txt": b"edited"}, "differs from its source")

    def test_manifest_must_match_schema_and_source(self):
        forged = dict(self.metadata, entry="msrak.dll")
        self.reject_changes({lab.MANIFEST: json.dumps(forged)}, "entry must be")
        altered = dict(self.metadata, description="other build")
        self.reject_changes({lab.MANIFEST: json.dumps(altered)}, "differs from its source")

    def test_non_release_inputs_rejected_before_staging(self):
        self.manifest.write_text('{"version":"0.2.1"}', encoding="utf-8")
        with self.assertRaisesRegex(ValueError, "release manifest"):
            lab.build_inputs(self.plugin, self.transport)
        self.manifest.write_text(json.dumps(self.metadata), encoding="utf-8")
        for payload in (b"standard", b"MSClaimExcept\0MAGICSTAR_MANAGED_RAKNET"):
            with self.subTest(payload=payload):
                self.dll.write_bytes(pe_image(payload))
                with self.assertRaisesRegex(ValueError, "mixed_native_lanes"):
                    lab.build_inputs(self.plugin, self.transport)

    def test_transport_requires_claim_except(self):
        self.exports.remove("MSClaimExcept")
        with self.assertRaisesRegex(ValueError, "Missing managed RakNet exports: MSClaimExcept"):
            lab.build_inputs(self.plugin, self.transport)

    def test_require_server_status_on_both_sides(self):
        self.dll.write_bytes(self.dll.read_bytes().replace(b"MSSetServerStatus", b"MSSetOnline"))
        with self.assertRaisesRegex(ValueError, "mixed_native_lanes"):
            lab.build_inputs(self.plugin, self.transport)
        self.exports.remove("MSSetServerStatus")
        with self.assertRaisesRegex(ValueError, "Missing managed RakNet exports: MSSetServerStatus"):
            lab.check_transport(self.transport)

    def test_skipped_or_cached_loopback_cannot_stamp_the_header(self):
        success = b"--- PASS: TestLoopbackDLL (1.23s)\r\n"
        require_test_passes(success + b"PASS\n", ["TestLoopbackDLL"])
        for transcript in (b"PASS\n", success.replace(b"PASS", b"SKIP"), success * 2,
                           success + b"ok magicstar/managedraknet (cached)\n"):
            with self.subTest(transcript=transcript), self.assertRaisesRegex(ValueError, "TestLoopbackDLL"):
                require_test_passes(transcript, ["TestLoopbackDLL"])

    def test_listener_checks_require_every_named_test(self):
        names = ["TestManagedQueueIsolation", "TestManagedHandshakeRetry"]
        first = b"--- PASS: TestManagedQueueIsolation (0.00s)\n"
        second = b"--- PASS: TestManagedHandshakeRetry (0.50s)\n"
        require_test_passes(first + second, names)
        for last in (b"", second * 2, second.replace(b"PASS", b"SKIP"), second.replace(b"Retry", b"Retry2")):
            with self.subTest(last=last), self.assertRaisesRegex(ValueError, names[1]):
                require_test_passes(first + last, names)

    def test_pair_rejects_offline_header_old_plugin_or_changed_build(self):
        for path, altered in ((self.header, b"example header\n"),
                              (self.header, self.header.read_bytes().replace(b"example", b"changed")),
                              (self.dll, self.dll.read_bytes()[:-1]),
                              (self.transport, pe_image(b"another transport"))):
            original = path.read_bytes()
            with self.subTest(path=path.name), self.assertRaisesRegex(ValueError, "same build"):
                path.write_bytes(altered)
                lab.build_inputs(self.plugin, self.transport)
            path.write_bytes(original)
        self.manifest.write_text(json.dumps(dict(self.metadata, version="0.0.0-exp.raknet-lab.0")), encoding="utf-8")
        with self.assertRaisesRegex(ValueError, "release manifest"):
            lab.build_inputs(self.plugin, self.transport)

    def test_matching_binaries_from_old_transport_sources_are_rejected(self):
        with patch("check_managed_raknet.transport_sources", return_value=bytes(32)):
            with self.assertRaisesRegex(ValueError, "same build"):
                lab.build_inputs(self.plugin, self.transport)

    def test_transport_requires_local_raknet(self):
        self.modules = self.modules.replace(b"../raknet", b"other")
        with self.assertRaisesRegex(ValueError, "Rebuild the transport"):
            lab.build_inputs(self.plugin, self.transport)
