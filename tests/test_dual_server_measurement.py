"""Guard against starting a destructive fill workload on an existing world."""
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch

with patch.object(sys, "path", [str(Path(__file__).resolve().parents[1] / "tools"), *sys.path]):
    import measure_dual_server as bench


PROFILE = """level-name=MagicStarPerf-test
level-type=FLAT
level-seed=321984
online-mode=true
allow-list=true
server-ip=127.0.0.1
server-port=19132
server-udp-ports=127.0.0.1:19264:19264
transport=nethernet
max-players=2
enable-lan-visibility=false
allow-cheats=true
pause-when-empty-seconds=0
"""


class PerformanceProfileTests(unittest.TestCase):
    def setUp(self):
        self.lab = Path(self.enterContext(tempfile.TemporaryDirectory())).resolve()
        self.props = self.lab / "server.properties"
        self.props.write_text(PROFILE, encoding="utf-8")
        self.enterContext(patch.object(bench, "PROBE", self.props))

    def test_fresh_world_only(self):
        bench.check_lab(self.lab)
        (self.lab / "worlds" / "MagicStarPerf-test").mkdir(parents=True)
        with self.assertRaisesRegex(ValueError, "fresh"):
            bench.check_lab(self.lab)

    def test_unsafe_profiles_never_launch(self):
        for original, altered in (("MagicStarPerf-test", "../other"), ("FLAT", "DEFAULT"),
                                  ("online-mode=true", "online-mode=false"),
                                  ("allow-list=true", "allow-list=false"),
                                  ("server-ip=127.0.0.1", "server-ip=0.0.0.0"),
                                  ("server-port=19132", "server-port=19132\nserver-port=19133")):
            with self.subTest(altered=altered), patch.object(bench.subprocess, "Popen") as launch:
                self.props.write_text(PROFILE.replace(original, altered), encoding="utf-8")
                with self.assertRaises(ValueError):
                    bench.measure(self.lab)
                launch.assert_not_called()

    def test_summary_keeps_the_latency_tail(self):
        summary = bench.summarize([100] + list(range(1, 20)))
        self.assertEqual(summary, {"n": 20, "median": 10.5, "p95": 19, "max": 100})
