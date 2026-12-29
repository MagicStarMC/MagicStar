"""Check the published summaries without needing a local BDS installation."""
from pathlib import Path
import sys
from tempfile import TemporaryDirectory
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import verify_release as release


class ReleaseEvidence(unittest.TestCase):
    def setUp(self):
        self.packages = release.read_json(release.EVIDENCE / "packages.json")

    def test_seven_backends_and_complete_replay_matrix(self):
        report = release.validate()
        self.assertEqual((report["packages"], report["replays"], report["packets"]), (7, 168, 11388))
        self.assertEqual(report["retail"], {"121132": "passed", "2610": "passed"})
        self.assertEqual(report["prelogin_failures"], {"121132/1.21.131.1": 1})
        release.require_retail(report)

    def test_original_blocked_report_and_missing_hosts_fail_the_retail_gate(self):
        runs = release.read_json(release.EVIDENCE / "dual.json")["121132"]
        runs.pop("raknet_retail")
        runs["retail"] = {"status": "blocked", "client": "1.26.70.3", "reason": "desktop_security_prompt"}
        self.assertEqual(release.check_dual("121132", self.packages["121132"], **runs), "blocked")
        for incomplete in ({"121132": "blocked", "2610": "passed"}, {"2610": "passed"}):
            with self.subTest(incomplete=incomplete), self.assertRaisesRegex(ValueError, "retail regression incomplete"):
                release.require_retail({"retail": incomplete})
        runs["retail"]["trade_confirmed"] = True
        with self.assertRaisesRegex(ValueError, "cannot claim results"):
            release.check_dual("121132", self.packages["121132"], **runs)

    def test_repeated_or_missing_route_cannot_pass_by_matching_the_total(self):
        hosts = {t.protocol for t in release.targets().values()}
        rows = (release.EVIDENCE / "replay.csv").read_text(encoding="utf-8").splitlines()
        with TemporaryDirectory() as folder:
            path = Path(folder) / "replay.csv"
            for invalid in (rows[:-1], [*rows[:-1], rows[1]]):
                with self.subTest(rows=len(invalid)), self.assertRaises(ValueError):
                    path.write_text("\n".join(invalid), encoding="utf-8")
                    release.check_replays(path, hosts)

    def test_reject_mismatched_companions_and_incomplete_sessions(self):
        for key, field, value in (
            ("online_listener", "companion", release.PROBE_LOGIN),
            ("online_listener", "tcp", 50820),
            ("online_listener", "online", False),
            ("online_listener", "allowlist", False),
            ("retail", "status", "unverified"),
            ("retail", "companion", release.PROBE_LOGIN),
            ("retail", "dll", self.packages["2610"]["runtime"][release.DLL]),
            ("retail", "nethernet_spawns", 1),
            ("retail", "balance_retained", False),
            ("retail", "screens", {}),
            ("retail", "after", {"leather": 12, "emerald": 8}),
            ("retail", "allowlist", False),
            ("retail", "checks_per_session", [3, 0]),
            ("retail", "clean_exit", False),
            ("raknet_retail", "client", "1.26.70.3"),
            ("raknet_retail", "protocol", 2259),
            ("raknet_retail", "attached", 1),
            ("raknet_retail", "nethernet_spawns", 2),
            ("raknet_retail", "spawns", 1),
            ("raknet_retail", "attempts", 2),
            ("raknet_retail", "prelogin_failure_screens", []),
            ("raknet_retail", "prelogin_failure_screens", ["invalid"]),
            ("probes", "companion", "0" * 64),
            ("probes", "retired", 0),
            ("probes", "prediction_reports", 0),
            ("probes", "overlap_seconds", 299.9),
        ):
            with self.subTest(key=key, field=field):
                runs = release.read_json(release.EVIDENCE / "dual.json")["121132"]
                runs[key][field] = value
                with self.assertRaises(ValueError):
                    release.check_dual("121132", self.packages["121132"], **runs)

    def test_separate_retail_runs_and_reopen_observation_are_required(self):
        runs = release.read_json(release.EVIDENCE / "dual.json")["2610"]
        raknet = runs.pop("raknet_retail")
        with self.assertRaisesRegex(ValueError, "missing retail evidence"):
            release.check_dual("2610", self.packages["2610"], **runs)
        runs["raknet_retail"] = dict(raknet, launch=runs["retail"]["launch"])
        with self.assertRaisesRegex(ValueError, "separate retail runs"):
            release.check_dual("2610", self.packages["2610"], **runs)
        runs["raknet_retail"] = raknet
        raknet["screens"]["reopen"] = raknet["screens"]["rejoin"]
        with self.assertRaisesRegex(ValueError, "incomplete retail inventory"):
            release.check_dual("2610", self.packages["2610"], **runs)

    def test_listener_cannot_substitute_for_a_retail_session(self):
        runs = release.read_json(release.EVIDENCE / "dual.json")["2610"]
        runs["retail"] = dict(runs["online_listener"], status="passed", client="1.26.70.3",
                              attached=0, retired=0, bound=0, nethernet_spawns=0)
        with self.assertRaisesRegex(ValueError, "missing authenticated rejoin"):
            release.check_dual("2610", self.packages["2610"], **runs)

    def test_unavailable_nethernet_needs_live_raknet_and_newer_hosts_need_both(self):
        for host, field, value in (("2610", "ping", False), ("121132", "stage", -1), ("2660", "tcp", None)):
            with self.subTest(host=host):
                run = release.read_json(release.EVIDENCE / "listeners.json")[host]
                run[field] = value
                with self.assertRaises(ValueError):
                    release.check_listener(host, self.packages[host], run)


if __name__ == "__main__":
    unittest.main()
