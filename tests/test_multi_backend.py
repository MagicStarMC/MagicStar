"""Host selection must not share generated pins or an xmake working directory."""
from dataclasses import replace
import json
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import build_backend as hosts


class BackendBuild(unittest.TestCase):
    def setUp(self):
        self.targets = hosts.targets()
        self.temp = self.enterContext(tempfile.TemporaryDirectory())
        self.root = Path(self.temp)

    def test_a_b_a_is_read_only_outside_target(self):
        self.assertEqual({host.protocol for host in self.targets.values()}, {898, 944, 975, 1001, 2168, 2193, 2225})
        a = hosts.prepare(self.targets["2660"], self.root)
        header = a / "generated/MagicStar/BackendProfile.h"
        first = header.read_bytes()
        mtime = header.stat().st_mtime_ns
        b = hosts.prepare(self.targets["2651"], self.root)
        self.assertNotEqual(a, b)
        self.assertEqual(header.read_bytes(), first)
        self.assertIn(b"2193", (b / "generated/MagicStar/BackendProfile.h").read_bytes())
        self.assertIn(b"2225", first)
        hosts.prepare(self.targets["2660"], self.root)
        self.assertEqual(header.stat().st_mtime_ns, mtime)
        self.assertEqual(header.read_bytes(), first)

    def test_older_hosts_use_native_raknet_and_opt_in_nethernet(self):
        from package_backend import receipt
        self.assertEqual(set(self.targets) - set(hosts.release_targets()), {"121132", "2610"})
        for key, expected in {"121132": ("1.9.9", "1.21.132.3", 898),
                              "2610": ("26.10.14", "1.26.10.4", 944)}.items():
            target = self.targets[key]
            self.assertEqual((target.loader, target.image, target.protocol), expected)
            self.assertFalse(target.managed_raknet)
            self.assertTrue(target.managed_nethernet)
            self.assertFalse(replace(target, protocol=975).managed_nethernet)
            self.assertFalse(replace(target, loader="26.20.7").managed_nethernet)
            self.assertEqual(receipt(replace(target, version="1.0.0"), {}, None)["status"], "candidate")

    def test_nethernet_companion_is_profile_specific(self):
        from package_backend import check_nethernet_pair, NETHERNET_EXPORTS
        for name, target in self.targets.items():
            project = hosts.prepare(target, self.root)
            managed = name in {"121132", "2610", "2620"}
            self.assertEqual("magicstar_managed_nethernet = true" in (project / "xmake.lua").read_text(), managed)
            check_nethernet_pair(replace(target, version="1.0.0"), b"old", b"old", set())
            with self.assertRaises(ValueError):
                check_nethernet_pair(target, b"old", b"", NETHERNET_EXPORTS)
            with self.assertRaises(ValueError):
                check_nethernet_pair(target, b"MSNNStartV1", b"", NETHERNET_EXPORTS - {"MSNNLogin"})
            with self.assertRaises(ValueError):
                check_nethernet_pair(target, b"MSNNStartV1", b"MAGICSTAR_ISOLATED_FIXTURE", NETHERNET_EXPORTS)
            if managed:
                with self.assertRaises(ValueError):
                    check_nethernet_pair(replace(target, version="1.1.0"), b"old", b"old", set())
                check_nethernet_pair(target, b"MSNNStartV1", b"", NETHERNET_EXPORTS)
            else:
                with self.assertRaises(ValueError):
                    check_nethernet_pair(target, b"MSNNStartV1", b"", NETHERNET_EXPORTS)

    def test_limits_and_project_are_explicit(self):
        target = self.targets["2651"]
        project = hosts.prepare(target, self.root)
        with patch.object(hosts.subprocess, "run") as run, patch.object(hosts, "verify_output"):
            for n in (0, 5):
                with self.assertRaises(ValueError):
                    hosts.build(target, project, jobs=n)
            with self.assertRaises(ValueError):
                hosts.build(self.targets["2620"], project, transport=self.root)
            run.assert_not_called()
            hosts.build(target, project, transport=self.root, jobs=2)
            self.assertIn("--managed_raknet_lab=" + self.root.resolve().as_posix(), run.call_args_list[0].args[0])
            self.assertEqual(len(run.call_args_list), 2)
            for call in run.call_args_list:
                self.assertEqual(call.args[0][2:4], ["-P", "."])
                self.assertEqual(call.kwargs["cwd"], project)
                self.assertEqual(call.kwargs["env"]["XMAKE_CONFIGDIR"], str(project))
            self.assertEqual(run.call_args.args[0][-3:], ["-j", "2", "MagicStar"])

    def test_external_nethernet_needs_both_exports_and_an_enabled_loader(self):
        from package_backend import check_nethernet_pair, NETHERNET_EXPORTS
        extended = NETHERNET_EXPORTS | {"MSNNStartV2"}
        for key in ("121132", "2610", "2620"):
            target = hosts.build_targets()[key]
            check_nethernet_pair(target, b"MSNNStartV2", b"", extended)
            with self.assertRaises(ValueError):
                check_nethernet_pair(target, b"MSNNStartV2", b"", NETHERNET_EXPORTS)
            with self.assertRaises(ValueError):
                check_nethernet_pair(target, b"MSNNStartV1", b"", extended)
            with self.assertRaises(ValueError):
                check_nethernet_pair(target, b"MSNNStartV1\0MSNNStartV2", b"", extended)
            check_nethernet_pair(self.targets[key], b"MSNNStartV1", b"", NETHERNET_EXPORTS)
        check_nethernet_pair(self.targets["2620"], b"MSNNStartV1", b"", extended)
        for version in ("1.2.0-dev.1", "1.2.0-dev.2", "1.2.0-rc.1"):
            old = replace(self.targets["2620"], version=version)
            check_nethernet_pair(old, b"MSNNStartV1", b"", extended)
            with self.assertRaises(ValueError):
                check_nethernet_pair(old, b"MSNNStartV2", b"", extended)
        with self.assertRaises(ValueError):
            check_nethernet_pair(self.targets["2620"], b"MSNNStartV2", b"", extended)

    def test_mixed_outputs_rejected(self):
        host = self.targets["2651"]
        mod = self.root / "bin/MagicStar"
        mod.mkdir(parents=True)
        manifest = dict(name="MagicStar", version=host.version, platform="server",
                        entry="MagicStar.dll", type="native")
        (mod / "manifest.json").write_text(json.dumps(manifest))
        for other in self.targets.values():
            (mod / "MagicStar.dll").write_bytes(f"\0{other.sha256}\0{other.loader}\0{other.image}\0".encode())
            if host != other:
                with self.assertRaises(ValueError):
                    hosts.verify_output(host, self.root)
            else:
                hosts.verify_output(host, self.root)

    def test_invalid_release_version_is_rejected_before_preparation(self):
        fixture = self.root / "targets.json"
        data = json.loads(hosts.CONFIG.read_bytes())
        for version in (None, 3, "", "1.2", "../1.2.3"):
            with self.subTest(version=version), patch.object(hosts, "CONFIG", fixture):
                fixture.write_text(json.dumps(dict(data, version=version)))
                with self.assertRaisesRegex(ValueError, "package version"):
                    hosts.targets()

    def test_bad_profile_pins_rejected(self):
        fixture = self.root / "targets.json"
        data = json.loads(hosts.CONFIG.read_bytes())
        data["targets"]["2632"]["runtime"] = data["targets"]["2651"]["runtime"]
        fixture.write_text(json.dumps(data))
        with patch.object(hosts, "CONFIG", fixture), self.assertRaises(ValueError):
            hosts.targets()


if __name__ == "__main__":
    unittest.main()
