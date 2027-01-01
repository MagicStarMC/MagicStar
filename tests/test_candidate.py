"""The candidate check must not count historical or duplicate routes as coverage."""
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from verify_candidate import CLIENTS, CLIENTS_120, build_targets, check_pair, audit_matrix, merchant_failures, read_json


class CandidateMatrix(unittest.TestCase):
    def setUp(self):
        self.profiles = build_targets()
        self.rows = [
            dict(target=host, client=client, bds="passed", replay="passed",
                 retail="untested", multiplayer="blocked", network="untested", performance="untested",
                 evidence={"bds": "a" * 64, "replay": "b" * 64})
            for host in self.profiles
            for client in CLIENTS_120 + CLIENTS
        ]

    def test_all_routes_once(self):
        self.assertEqual(len(self.rows), 256)
        self.assertEqual(audit_matrix(self.rows, self.profiles), [])
        for rows in (self.rows[1:], self.rows + self.rows[:1], self.rows[1:] + self.rows[1:2]):
            with self.assertRaises(ValueError):
                audit_matrix(rows, self.profiles)

    def test_rc2_basic_gameplay_does_not_hide_rejected_merchants(self):
        path = Path(__file__).resolve().parents[1] / "docs/evidence/1.2.0-rc.2/gameplay.json"
        proof = read_json(path.read_bytes())
        archive = proof["runs"]["rc2jobs"]["archive"]
        self.assertEqual(set(merchant_failures(proof, archive)),
                         {"121132/622 cartographer", "121132/622 wandering_trader"})
        with self.assertRaises(ValueError):
            merchant_failures(proof, "0" * 64)
        del proof["merchants"]["cartographer"]
        with self.assertRaises(ValueError):
            merchant_failures(proof, archive)

    def test_pair_requires_five_minutes_and_identifies_the_fixture(self):
        target = self.profiles["2640"]
        pair = dict(protocols=[671, 2259], seconds=300, report="a" * 64, substituted="MagicStar.dll",
                    loaded={"MagicStar.dll": "b" * 64, "msrak.dll": "c" * 64})
        record = dict(pair=pair, capacity=dict(levels=[3, 8, 16, 32], report="d" * 64),
                      files={"MagicStar/MagicStar.dll": "e" * 64, "MagicStar/msrak.dll": "c" * 64})
        check_pair(target, record)
        for changes in (dict(seconds=299.9), dict(protocols=[818, 819]), dict(substituted=None),
                        dict(loaded={}), dict(loaded={**pair["loaded"], "msrak.dll": "f" * 64})):
            with self.subTest(changes=changes), self.assertRaises(ValueError):
                check_pair(target, {**record, "pair": {**pair, **changes}})
        record["capacity"]["levels"] = [3, 8]
        with self.assertRaises(ValueError):
            check_pair(target, record)

    def test_controls_require_real_server_evidence(self):
        for key in (("2620", 2225), ("2651", 712), ("2660", 819), ("2610", 944), ("12193", 818)):
            row = next(r for r in self.rows if (r["target"], r["client"]) == key)
            row["bds"] = "untested"
            with self.subTest(key=key), self.assertRaises(ValueError):
                audit_matrix(self.rows, self.profiles)
            row["bds"] = "passed"

    def test_documented_failures_hold_the_candidate(self):
        self.rows[0].update(network="failed", performance="failed")
        self.rows[0]["evidence"].update(network="a" * 64, performance="b" * 64)
        self.assertEqual(len(audit_matrix(self.rows, self.profiles)), 2)

    def test_unproven_or_failed_is_not_passed(self):
        self.assertRaises(ValueError, audit_matrix,
                          [{**self.rows[0], "client": float(self.rows[0]["client"])}, *self.rows[1:]], self.profiles)
        modern = next(row for row in self.rows if row["client"] == 685)
        modern["replay"] = "blocked"
        with self.assertRaises(ValueError):
            audit_matrix(self.rows, self.profiles)
        modern["replay"] = "passed"
        for patch in ({"bds": "untested"}, {"network": "failed"}, {"retail": "passed"},
                      {"client": 9999}, {"evidence": {"bds": "not a digest"}}):
            with self.subTest(patch=patch), self.assertRaises(ValueError):
                audit_matrix([{**self.rows[0], **patch}, *self.rows[1:]], self.profiles)
