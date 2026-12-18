"""Verify launch and isolation without binding any sockets."""

from contextlib import nullcontext, redirect_stdout
import io
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch

with patch.object(sys, "path", [str(Path(__file__).resolve().parents[1] / "tools"), *sys.path]):
    import check_managed_raknet as probe
    import check_raknet_rejoin as rejoin


class RakNetProbePathTests(unittest.TestCase):
    def setUp(self):
        self.root = Path(self.enterContext(tempfile.TemporaryDirectory(prefix="probe path ")))
        self.enterContext(patch.object(probe, "root", self.root))
        self.enterContext(redirect_stdout(io.StringIO()))
        self.exe = self.root / "build/local-probes/raknet/MagicStarRakNetCheck.exe"

    def start(self):
        probe.run_raknet_tests(self.root, tag="managedrak", timeout="30s", expected=["TestSettingsReply"],
                               arguments=["-test.skip=^TestLoopbackDLL$"])

    def test_fresh_builds_run_at_one_locked_path(self):
        images, launches = [], []

        def run(command, **options):
            self.assertEqual(options["cwd"], self.root)
            if command[0] == "go":
                self.assertEqual(command[:4], ["go", "test", "-c", "-mod=readonly"])
                self.assertTrue(options["check"])
                self.assertIn("-tags=managedrak", command)
                image = command[command.index("-o") + 1]
                self.assertNotEqual(image, self.exe)
                images.append(image)
                image.write_text(str(len(images)))
                return
            launches.append(command)
            self.assertEqual(command, [self.exe, "-test.count=1", "-test.timeout=30s", "-test.v",
                                       "-test.skip=^TestLoopbackDLL$"])
            self.assertEqual(self.exe.read_text(), str(len(launches)))
            with self.assertRaises(OSError):
                self.start()
            return subprocess.CompletedProcess(command, 0, b"--- PASS: TestSettingsReply (0.01s)\nPASS\n")

        with patch.object(probe.subprocess, "run", side_effect=run):
            self.start()
            self.start()
        self.assertEqual(len(launches), 2)
        self.assertNotEqual(images[0], images[1])

    def test_missing_or_failed_build_never_starts_old_image(self):
        self.exe.parent.mkdir(parents=True)
        self.exe.write_bytes(b"previous")
        with patch.object(probe.subprocess, "run") as run:
            run.side_effect = subprocess.CalledProcessError(1, "go")
            with self.assertRaises(subprocess.CalledProcessError):
                self.start()
            run.side_effect = None
            with self.assertRaises(FileNotFoundError):
                self.start()
        self.assertEqual(run.call_count, 2)
        self.assertEqual(self.exe.read_bytes(), b"previous")

    def test_failed_or_filtered_run_cannot_pass(self):
        def compile_image(command, **options):
            if command[0] == "go":
                command[command.index("-o") + 1].write_bytes(b"image")
                return
            return subprocess.CompletedProcess(command, status, b"PASS\n")

        with patch.object(probe.subprocess, "run", side_effect=compile_image):
            status = 1
            with self.assertRaises(subprocess.CalledProcessError):
                self.start()
            status = 0
            with self.assertRaisesRegex(ValueError, "TestSettingsReply"):
                self.start()

    def test_offline_listener_excludes_handshake(self):
        with patch.object(probe, "run_raknet_tests") as run:
            probe.check_listener(self.root, offline=True)
        self.assertNotIn("TestManagedHandshakeRetry", run.call_args.kwargs["arguments"][0])
        self.assertIn("TestManagedPendingIdentity", run.call_args.kwargs["expected"])

    def test_rejoin_preserves_opt_in_and_selected_port(self):
        (self.root / "raknet").mkdir()
        with patch.object(sys, "argv", ["probe", "--port", "19280"]), \
                patch.object(rejoin, "TemporaryDirectory", return_value=nullcontext(self.root)), \
                patch.object(rejoin, "patched_module", return_value=self.root), \
                patch.object(rejoin, "run_raknet_tests") as run:
            rejoin.main()
        run.assert_called_once_with(self.root, tag="rejoinlab", timeout="3m", expected=["TestLabRejoin"],
                                    arguments=["-test.run=^TestLabRejoin$", "-probe-lab", "-probe-pairs",
                                               "-probe-port=19280"])
