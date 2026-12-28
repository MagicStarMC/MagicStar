"""The public 1.0 claim is limited to the evidence captured for the exact shipped binaries."""
from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from verify_stable_release import EVIDENCE, targets, validate
from dual_report import check_report, release_changes
from evidence import read_json
from package_backend import DLL, LOGIN, RECEIPT, TRANSPORT, TABLES


class StableEvidence(unittest.TestCase):
    def setUp(self):
        self.target = targets()["2651"]
        self.report = read_json(EVIDENCE / "2651.json")

    def reject(self):
        with self.assertRaises(ValueError):
            check_report(self.report, self.target)

    def test_five_distinct_profiles(self):
        self.assertEqual(validate(), {"packets": 8892, "replays": 120,
                                      "authenticated_spawns": 18, "mixed_hosts": 4})

    def test_post_measurement_changes_are_limited_to_notices(self):
        notice = "MagicStar/THIRD_PARTY_NOTICES.md"
        before = dict.fromkeys([DLL, LOGIN, TRANSPORT, notice, *TABLES], "before")
        self.assertEqual(release_changes(before, before), [])
        self.assertEqual(release_changes(before, {**before, notice: "after"}), sorted([notice, RECEIPT]))
        for file in before.keys() - {notice}:
            with self.subTest(file=file), self.assertRaises(ValueError):
                release_changes(before, {**before, file: "after"})
        with self.assertRaises(ValueError):
            release_changes(before, {**before, "other.dll": "extra"})

    def test_cannot_claim_two_simultaneous_retail_clients(self):
        self.report["retail"]["simultaneous"] = True
        self.reject()

    def test_no_missing_retail_reconnect(self):
        self.report["retail"]["spawns"].pop()
        self.reject()

    def test_startup_must_reuse_measured_plugin(self):
        self.report["release_start"]["runtime"][DLL] = "a" * 64
        self.reject()

    def test_unavailable_nethernet_status_is_not_ready(self):
        self.report["release_start"]["discovery"]["get_join"]["code"] = 503
        self.reject()

    def test_empty_legacy_status_is_not_ready(self):
        self.report["release_start"]["discovery"]["udp"]["bytes"] = 35
        self.reject()

    def test_fixture_is_not_the_public_plugin(self):
        self.report["mixed"]["runtime"][DLL] = self.report["retail"]["runtime"][DLL]
        self.reject()

    def test_failed_first_trade_is_retained_and_insufficient(self):
        trials = self.report["mixed"]["paired"]
        self.assertEqual([t["status"] for t in trials], ["failed", "passed"])
        trials.pop()
        self.reject()

    def test_two_distinct_transports_required(self):
        self.report["mixed"]["endurance"]["clients"][1]["protocol"] = 712
        self.reject()

    def test_raknet_only_pair_cannot_count_as_dual(self):
        self.report["mixed"]["transports"]["2259"] = "raknet"
        self.reject()

    def test_clock_must_reach_five_minutes(self):
        self.report["mixed"]["endurance"]["clock"]["elapsed_ns"] = 299_999_999_999
        self.reject()

    def test_survivors_must_be_observed_in_both_directions(self):
        self.report["mixed"]["survivor"].pop()
        self.reject()

    def test_survivor_must_span_both_visits(self):
        sessions = self.report["mixed"]["survivor"][0]["sessions"]
        sessions[0]["end"] = sessions[1]["end"]
        self.reject()

    def test_no_spliced_world_run(self):
        self.report["mixed"]["worlds"]["2259"]["world"]["probe"] = "b" * 64
        self.reject()

    def test_archived_ledger_cannot_be_replaced(self):
        self.report["replay"]["712"]["ledger"] = "c" * 64
        self.reject()


if __name__ == "__main__":
    unittest.main()
