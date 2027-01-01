"""Development evidence must distinguish the actual BDS and each wire client."""
from pathlib import Path
from dataclasses import replace
import json
import sys
import tempfile
import unittest
from unittest.mock import Mock, patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools/host_lab"))
from build_probe import CLIENTS_120, Transport, correction_649_reader, legacy_batch_reader
from build_120_raknet import adapt as adapt_transport
from check_120_creative import catalog
from check_120_registry import DIRECTORIES, RELEASES, check_actors, check_biomes, reference, typed
from development_report import (ITEMS, acacia_errors, batch_changes, build_targets, check_world_updates,
                                digest, downstream, registry, summarize, verify_host)
from paired_120_report import (check_close, check_connection, checked_pair_trace, components, decode_pairs,
                               ports, read_packets, rejected_671)
from prepare_120_replay import normalize
from run_world import Access, PROFESSIONS, World, network_settings
from stock_compare import WireReader


EVIDENCE = Path(__file__).resolve().parents[1] / "docs/evidence/1.2.0-dev.1"


class RecordedRuns(unittest.TestCase):
    directory = EVIDENCE

    @classmethod
    def setUpClass(cls):
        cls.matrix = json.loads((cls.directory / "matrix.json").read_bytes())

    def test_synthetic_matrix_has_the_requested_profiles(self):
        rows = self.matrix
        self.assertEqual(rows["mode"], "synthetic-raknet")
        self.assertIs(rows["retail"], False)
        profiles = build_targets()
        self.assertEqual(rows["hosts"].keys(), profiles.keys())
        clients = []
        for key, target in profiles.items():
            host = rows["hosts"][key]
            self.assertEqual(host["version"], self.directory.name)
            self.assertEqual((host["loader"], host["protocol"], host["bds"], host["bds_sha256"]),
                             (target.loader, target.protocol, target.image, target.sha256))
            versions = [818, 819] if target.protocol == 819 else list(CLIENTS_120)
            self.assertEqual(sorted(map(int, host["clients"])), versions)
            for name in ("sha256", "magicstar", "server_log", "launch", "report"):
                self.assertRegex(host[name], "^[0-9a-f]{64}$")
            for version in versions:
                client = host["clients"][str(version)]
                clients.append(client)
                self.assertEqual(set(client["samples"]), {"play", "return", "world"})
                for sample in client["samples"].values():
                    self.assertTrue(0 < sample["decoded"] <= sample["packets"])
                    self.assertRegex(sample["trace"], "^[0-9a-f]{64}$")
                if version in ITEMS:
                    items = client["items"]
                    self.assertEqual((items["embedded"], items["components"]), ITEMS[version])
                    self.assertEqual(items["bodies"].keys(), {"011-01.bin", "162-01.bin"})
                    self.assertRegex(client["replay"]["ledger"], "^[0-9a-f]{64}$")
        samples = [s for c in clients for s in c["samples"].values()]
        replay = [c["replay"] for c in clients if "replay" in c]
        self.assertEqual((len(clients), len(samples), len(replay)), (58, 174, 56))
        self.assertEqual(rows["counts"], {
            "combinations": len(clients), "scenarios": len(samples), "replay_combinations": len(replay),
            "sampled_packets": sum(s["packets"] for s in samples), "decoded": sum(s["decoded"] for s in samples),
            "replay_records": sum(s["packets"] for s in replay), "replay_decoded": sum(s["decoded"] for s in replay),
        })

    def test_818_comparison_matches_the_live_trace(self):
        comparison = json.loads((self.directory / "client-818.json").read_bytes())
        host = self.matrix["hosts"]["12193"]
        client = host["clients"]["818"]
        if self.directory != EVIDENCE:
            self.assertEqual(comparison["candidate"], host["sha256"])
        self.assertEqual(comparison["trace"], client["samples"]["play"]["trace"])
        self.assertEqual(comparison["registry"]["stock"], client["items"]["registry"])
        self.assertEqual(sum(comparison["counts"].values()), len(comparison["packets"]))
        self.assertEqual(comparison["recipes"]["total"], comparison["recipes"]["after_uuid_and_name_normalization"])
        self.assertEqual(comparison["creative"]["different_after_name_match"], 0)
        self.assertEqual(comparison["commands"]["missing_names"], 0)

    def test_818_and_native_client_share_the_unmodified_819_backend(self):
        hosts = self.matrix["hosts"]
        row = json.loads((self.directory / "adjacent.json").read_bytes())
        readers = self.matrix.get("batch_audit", {}).get("readers", {})
        self.assertEqual((row["host"], row["mode"]), (819, "synthetic-raknet"))
        self.assertFalse(row["retail"])
        self.assertIsNone(row["substituted"])
        self.assertEqual(row["candidate"], hosts["12193"]["sha256"])
        self.assertEqual(row["loaded"]["MagicStar.dll"], hosts["12193"]["magicstar"])
        refused = row["rejection"]
        self.assertEqual((refused["protocol"], refused["before_settings"], refused["play_status"]), (671, True, 1))
        self.assertEqual(refused["probe"], readers.get("671", hosts["2610"]["clients"]["671"]["probe"]))
        pair = row["pairs"]["818"]
        self.assertTrue(pair["reverse_reconnect"] and pair["concurrent_requests"])
        self.assertEqual([c["protocol"] for c in pair["clients"]], [818, 819])
        self.assertEqual(len({c["port"] for c in pair["clients"]}), 1)
        self.assertEqual(len(row["wire"]), 4)
        soak = row["soak"]
        self.assertEqual((soak["protocols"], soak["players"]), ([818, 819], [2]))
        self.assertGreaterEqual(min(soak["overlap_seconds"], soak["server_seconds"]), 300)
        for client in pair["clients"]:
            version = str(client["protocol"])
            self.assertEqual(client["transport"], "raknet")
            self.assertEqual(client["probe"], readers.get(version, hosts["12193"]["clients"][version]["probe"]))
            for case, trace in (("pair", "play"), ("return", "reconnect")):
                record = row["wire"][f"pair818-p{version}-{case}"]
                self.assertEqual(record["trace"], client[trace])
                self.assertTrue(0 < record["decoded"] <= record["packets"])
            self.assertTrue({"heartbeat", "drops", "own_drop_ack", "movement", "equipment",
                             "complete_player_list", "completed"}.issubset(soak["checks"][version]))

    def test_live_world_and_creative_records_match_every_120_profile(self):
        matrix = self.matrix
        old = matrix["older_replay"]
        self.assertEqual(old["baseline"], digest(EVIDENCE.parent / "1.1.0/replay.csv"))
        self.assertEqual((old["combinations"], old["unchanged_ledgers"]), (168, 168))
        self.assertEqual(matrix["directory_pins"], {str(k): list(v) for k, v in DIRECTORIES.items()})
        movement = json.loads((EVIDENCE / "movement.json").read_bytes())["clients"]
        counts = {589: 263, 594: 231, 618: 164, 622: 160, 630: 147, 649: 147, 662: 123, 671: 96}
        total = 0
        for key, host in matrix["hosts"].items():
            if key == "12193":
                continue
            self.assertRegex(host["creative_reference"]["creative"], "^[0-9a-f]{64}$")
            for version, n in counts.items():
                row = host["clients"][str(version)]
                if key == "2660" and "batch_audit" in matrix:
                    self.assertEqual(row["probe"], matrix["batch_audit"]["readers"][str(version)])
                elif str(version) in movement:
                    self.assertEqual(row["probe"], movement[str(version)]["reader"])
                self.assertEqual(row["creative"]["checked_variants"], n)
                self.assertGreater(row["creative"]["items"], n)
                self.assertRegex(row["creative"]["body"], "^[0-9a-f]{64}$")
                self.assertEqual(row["directories"]["biomes"], 86)
                self.assertEqual(row["directories"]["actors"], {649: 124, 671: 123}.get(version, 122))
                self.assertEqual(row["directories"]["tag_order"], ["plains"] if version == 649 else [])
                self.assertEqual(set(row["directories"]["bodies"]), {"119-01.bin", "122-01.bin"})
                wood = row["acacia"]
                self.assertGreater(wood["recipe_network_id"], 0)
                self.assertEqual((wood["count"], wood["item"], wood["state"]),
                                 (4, 5, 0x764C339D) if version <= 622 else (4, -742, 0xC48C5ED4))
                self.assertEqual(wood["state"], wood["placed"])
                total += n
        self.assertEqual(matrix["creative_checks"], total)
        self.assertEqual(total, 9317)

    def test_network_evidence_distinguishes_the_fixture_from_retail(self):
        matrix = self.matrix["hosts"]
        report = json.loads((self.directory / "network.json").read_bytes())
        self.assertEqual(report["mode"], "synthetic-dual")
        for check in ("retail", "remote_device", "public_internet"):
            self.assertIs(report[check], False)
        self.assertEqual(set(report["hosts"]), set(matrix) - {"12193"})
        self.assertEqual(report["pairs"], 56)
        policy = report["listener_policy"]
        self.assertIs(policy["player_login"], False)
        self.assertEqual(len(policy["cases"]), 20)
        for key in ("121132", "2610", "2620"):
            self.assertEqual(policy["legacy"], matrix[key]["legacy"])
        started = {(row["abi"], row["adapter"], row["allow_list"]) for row in policy["cases"]
                   if row["listener"] == "started"}
        self.assertEqual(started, {("V1", "loopback", "true")} |
                         {("V2", addr, setting) for addr in ("private", "loopback")
                          for setting in ("true", "false", "omitted")})
        for row in policy["cases"]:
            self.assertTrue(row["released"])
            if row["listener"] == "started":
                self.assertTrue(row["online"])
                self.assertEqual(row["discovery_http"], 200)
            else:
                self.assertEqual(row["listener"], "refused")
                self.assertNotIn("discovery_http", row)
        transport = report["host_network_tests"]
        self.assertEqual(transport["passed_with_subtests"], 17)
        self.assertIn("TestNetherNetInterface/shared-port/forwarded", transport["verified"])
        forwarding = transport["static_mapping"]
        self.assertEqual(forwarding["mode"], "same-host-simulated")
        self.assertIs(forwarding["public_network"], False)
        self.assertEqual((forwarding["lan_clients"], forwarding["forwarded_only_clients"], forwarding["rounds"]),
                         (2, 1, 6))
        wires = [s for h in report["hosts"].values() for s in h["wire"].values()]
        self.assertEqual(len(wires), 224)
        self.assertEqual(report["counts"], dict(sessions=len(wires), sampled_packets=sum(s["packets"] for s in wires),
                                                decoded=sum(s["decoded"] for s in wires)))
        self.assertEqual({(r["target"], r["stage"]) for r in report["previous_attempts"]},
                         {("2660", "signal-offer"), ("2632", "early-probe-reconnect")})
        for key, host in report["hosts"].items():
            reference = matrix[key]
            self.assertEqual(host["candidate"], reference["sha256"])
            self.assertEqual(host["host"], reference["protocol"])
            self.assertEqual(host["substituted"], "MagicStar.dll" if reference["raknet"] else "LegacyLogin.dll")
            for file, attr in (("MagicStar.dll", "magicstar"), ("LegacyLogin.dll", "legacy"), ("msrak.dll", "raknet")):
                if file == host["substituted"]:
                    self.assertNotEqual(host["loaded"][file], reference[attr])
                else:
                    self.assertEqual(host["loaded"].get(file), reference[attr])
            self.assertEqual(set(map(int, host["pairs"])), set(CLIENTS_120))
            self.assertEqual(len(host["wire"]), 32)
            for version, pair in host["pairs"].items():
                self.assertTrue(pair["reverse_reconnect"] and pair["concurrent_requests"])
                self.assertEqual([(row["protocol"], row["transport"], row["initial_emeralds"])
                                  for row in pair["clients"]], [(int(version), "raknet", 4), (2259, "nethernet", 9)])
                for client in pair["clients"]:
                    self.assertRegex(client["play"], "^[0-9a-f]{64}$")
                    self.assertRegex(client["reconnect"], "^[0-9a-f]{64}$")
                    for scenario, trace in (("pair", "play"), ("return", "reconnect")):
                        sample = host["wire"][f"pair{version}-p{client['protocol']}-{scenario}"]
                        self.assertEqual(sample["trace"], client[trace])
                        self.assertRegex(sample["events"], "^[0-9a-f]{64}$")
                        self.assertTrue(0 < sample["decoded"] <= sample["packets"])
            if key in ("121132", "2610"):
                nic = host["private_ipv4"]
                self.assertEqual((nic["mode"], nic["players"], nic["discovery_http"]), ("private-ipv4-self", 0, 200))
                self.assertTrue(nic["online_mode"] and nic["allow_list"])
                self.assertNotEqual(nic["nethernet_udp"], nic["primary_udp"])
                self.assertEqual(host["soak"]["players"], [2])
                self.assertGreaterEqual(min(host["soak"]["server_seconds"], host["soak"]["overlap_seconds"]), 300)
            else:
                self.assertNotIn("private_ipv4", host)
            if key in ("2651", "2660"):
                self.assertEqual(host["isolated_stun_servers"], 0)
                self.assertTrue(host["loader_config_restored"])


class CandidateRuns(RecordedRuns):
    directory = EVIDENCE.parent / "1.2.0-dev.2"

    def test_incomplete_batch_observation_is_separate_from_the_live_retest(self):
        audit = self.matrix["batch_audit"]
        self.assertEqual(audit["mode"], "decode-only")
        self.assertEqual(audit["source"], "first-run-including-incomplete-618")
        self.assertEqual((audit["scenarios"], audit["decoded"], audit["batches"], audit["changes"]),
                         (174, 21448, 179, 516))
        self.assertEqual(set(map(int, audit["readers"])), {*CLIENTS_120, 818, 819})
        events = [r for r in self.matrix["incident_history"] if r["stage"] == "world-observer"]
        self.assertEqual(len(events), 1)
        first = events[0]
        host = self.matrix["hosts"][first["target"]]
        client = host["clients"][str(first["protocol"])]
        self.assertEqual((first["target"], first["protocol"], first["previous_status"]),
                         ("2660", 618, "incomplete"))
        self.assertEqual((first["packet"], first["position"], first["primary_changes"]), (172, [2, -59, 0], 2))
        self.assertEqual(first["first_archive"], host["sha256"])
        self.assertNotEqual(first["probe"], client["probe"])
        self.assertNotEqual(first["trace"], first["retest_trace"])
        self.assertEqual(first["observed_state"], client["acacia"]["placed"])
        self.assertEqual(first["retest_trace"], client["samples"]["world"]["trace"])
        self.assertEqual(first["retest_updates"], [21, 21])

    def test_merchant_windows_use_matching_bds_and_client_records(self):
        trades = json.loads((self.directory / "trades.json").read_bytes())
        self.assertEqual(trades["mode"], "synthetic-raknet")
        self.assertFalse(trades["transactions"])
        self.assertFalse(trades["retail"])
        baseline = json.loads((EVIDENCE / "matrix.json").read_bytes())["hosts"]["121132"]
        native = trades["native"]
        self.assertEqual((native["host"], native["candidate"]), (898, baseline["sha256"]))
        self.assertEqual(set(native["cases"]), set(PROFESSIONS))
        self.assertEqual(set(map(int, trades["replay"])), set(CLIENTS_120))
        before = trades["regression"]["before"]
        for v, record in trades["replay"].items():
            expected = {"mason": 2}
            if int(v) <= 630:
                expected["leatherworker"] = 2
            self.assertEqual(before[v]["rejected"], expected)
            self.assertEqual((record["windows"], record["recipes"]), (26, 236))
            self.assertNotEqual(record["ledger"], before[v]["ledger"])
        self.assertEqual(trades["regression"]["rejected_before"], 26)
        self.assertEqual(trades["regression"]["rejected_after"], 0)
        self.assertEqual(trades["replay_counts"], {"windows": 208, "offers_including_reopen": 1888})
        hosts = self.matrix["hosts"]
        self.assertEqual(set(trades["live"]), set(hosts) - {"12193"})
        cases = []
        for key, live in trades["live"].items():
            host = hosts[key]
            self.assertEqual(live["candidate"], host["sha256"])
            self.assertEqual(live["server_log"], host["server_log"])
            self.assertEqual(live["clients"].keys(), host["clients"].keys())
            for v, jobs in live["clients"].items():
                self.assertEqual(set(jobs), {"leatherworker", "mason"})
                for job in jobs.values():
                    cases.append(job)
                    self.assertEqual(job["probe"], host["clients"][v]["probe"])
                    self.assertEqual(len(job["windows"]), 2)
                    self.assertTrue(0 < job["decoded"] <= job["packets"])
        self.assertEqual(trades["live_counts"], {
            "sessions": len(cases), "windows": sum(len(c["windows"]) for c in cases),
            "packets": sum(c["packets"] for c in cases), "decoded": sum(c["decoded"] for c in cases),
            "offers_including_reopen": sum(c["recipes"] * len(c["windows"]) for c in cases),
        })


    def test_retail_records_bind_the_original_failure_and_candidate_gameplay(self):
        report = json.loads((self.directory / "retail.json").read_bytes())
        self.assertEqual(report["mode"], "retail-single-account")
        self.assertTrue(report["authenticated"])
        self.assertFalse(report["second_device"] or report["public_internet"])
        hosts = {h["protocol"]: h for h in self.matrix["hosts"].values()}
        previous = json.loads((EVIDENCE / "matrix.json").read_bytes())["hosts"]
        baseline = {h["protocol"]: h for h in previous.values()}
        versions = {818: "1.21.9003.0", 622: "1.20.4001.0", 2259: "1.26.7003.0"}
        runs = report["runs"]
        self.assertEqual(len(runs), 6)
        current = {}
        for row in runs:
            key = row["host"], row["protocol"]
            old = row["version"] == EVIDENCE.name
            host = (baseline if old else hosts)[row["host"]]
            self.assertEqual((row["candidate"], row["version"]), (host["sha256"], host["version"]))
            self.assertEqual(row["client"]["appx"], versions[row["protocol"]])
            self.assertTrue(row["online"] and row["allow_list"] and row["clean_exit"])
            self.assertEqual(row["spawns"], row["disconnects"])
            self.assertGreater(row["movement_blocks"], 1)
            if old and key == (898, 622):
                self.assertEqual(row["rejected_packet"], 80)
                self.assertFalse(row["purchase_confirmed"])
                continue
            self.assertEqual(row["before"], {"leather": 12, "emerald": 8})
            self.assertEqual(row["after"], {"leather": 6, "emerald": 9})
            self.assertEqual(row["quantity_checks"], [1, 2])
            self.assertTrue({"before", "trade", "rejoin", "reopen"}.issubset(row["screens"]))
            if not old:
                current[key] = row
        self.assertEqual({(r["host"], r["protocol"]) for r in runs if r["version"] == EVIDENCE.name},
                         {(819, 818), (898, 622)})
        self.assertEqual(set(current), {(819, 818), (898, 622), (898, 2259), (944, 2259)})
        for key in ((819, 818), (898, 622)):
            row = current[key]
            self.assertEqual(row["transport"], "raknet")
            self.assertIn(1, row["dimensions"])
            self.assertEqual((row["dimensions"][0], row["dimensions"][-1]), (0, 0))
        self.assertEqual(current[819, 818]["block_checks"], ["air", "acacia_planks", "air"])
        self.assertEqual(current[819, 818]["nether_air_checks"], ["chunk_not_ready", "confirmed"])
        early = current[898, 622]
        self.assertTrue(early["inventory_after_dimension_and_second_reconnect"])
        self.assertEqual(early["spawns"], 3)
        self.assertEqual(early["mason"]["block_checks"], ["air", "chiseled_stone_bricks", "air"])
        self.assertEqual((early["mason"]["received"], early["mason"]["remaining"]), (4, 3))
        self.assertEqual(early["survival_crafting"], {
            "ingredient": "minecraft:turtle_scute", "before": 5, "after": 0,
            "output": "minecraft:turtle_helmet", "count": 1,
        })
        for protocol in (898, 944):
            row = current[protocol, 2259]
            self.assertEqual((row["network"], row["transport"]), ("same-device-private-ipv4", "nethernet"))
            self.assertEqual((row["login_bound"], row["retired"], row["spawns"]), (2, 2, 2))
            self.assertEqual(row["discovery_player_counts"], [0, 1, 0, 1, 0])
            self.assertEqual(row["prelogin_negotiation_errors"], 1 if protocol == 898 else 0)

    def test_retail_empty_allow_list_follows_the_bds_property(self):
        report = json.loads((self.directory / "retail.json").read_bytes())
        checks = report["empty_allow_list_checks"]
        all_runs = report["runs"] + checks
        for field in ("launch", "server_log"):
            self.assertEqual(len({r[field] for r in all_runs}), len(all_runs))
        expected = {(host, value) for host in (898, 944) for value in ("true", "false", "absent")}
        for row in checks:
            expected.remove((row["host"], row["policy"]))
            reference = next(r for r in report["runs"] if r["host"] == row["host"] and r["protocol"] == 2259)
            for field in ("candidate", "version", "client", "transport", "protocol"):
                self.assertEqual(row[field], reference[field])
            self.assertTrue(row["empty_list"] and row["online"] and row["clean_exit"])
            self.assertEqual((row["network"], row["login_bound"], row["retired"]), ("loopback", 1, 1))
            blocked = row["policy"] == "true"
            self.assertEqual(row["observed"], "not_invited" if blocked else "spawn")
            self.assertEqual(row["spawns"], 0 if blocked else 1)
            self.assertEqual(row["discovery_player_counts"], [0] if blocked else [1, 0])
            self.assertRegex(row["screen"], "^[0-9a-f]{64}$")
        self.assertFalse(expected)

    def test_retail_proof_has_hashes_without_player_or_endpoint_identifiers(self):
        raw = (self.directory / "retail.json").read_text(encoding="utf-8")
        self.assertNotRegex(raw, r'(?i)"(?:xuid|uuid|name|player|server-ip|address|token|identity)"\s*:')
        self.assertNotRegex(raw, r'(?<!\d)(?:\d{1,3}\.){3}\d{1,3}:\d+')
        report = json.loads(raw)
        for row in report["runs"] + report["empty_allow_list_checks"]:
            self.assertEqual(set(row["client"]), {"appx", "sha256"})
            hashes = [row["launch"], row["server_log"], row["candidate"], row["client"]["sha256"]]
            if "screens" in row:
                hashes.extend(row["screens"].values())
            else:
                hashes.append(row["screen"])
            for value in hashes:
                self.assertRegex(value, "^[0-9a-f]{64}$")


class StockMovement(unittest.TestCase):
    def test_stock_movement_keeps_type_position_and_reader_evidence(self):
        captures = json.loads((EVIDENCE / "movement.json").read_bytes())
        self.assertEqual(captures["mode"], "stock-captures")
        profiles = captures["clients"]
        self.assertEqual({k: v["prediction_type"] for k, v in profiles.items()}, {
            "622": "absent", "630": "absent", "649": "trailing", "662": "trailing", "671": "leading",
        })
        for profile in profiles.values():
            self.assertEqual(profile["decoded"], profile["observed"])
            self.assertEqual(sum(profile["by_packet"].values()), profile["observed"])
            self.assertEqual(len(profile["correction_bodies"]), profile["by_packet"]["161"])
            for checksum in profile["correction_bodies"] + [profile["reader"], profile["ledger"]]:
                self.assertRegex(checksum, "^[0-9a-f]{64}$")
        self.assertEqual(sum(p["observed"] for p in profiles.values()), captures["packets"])
        self.assertEqual(sum(len(p["correction_bodies"]) for p in profiles.values()), captures["corrections"])
        self.assertEqual((captures["packets"], captures["corrections"]), (4392, 104))
        self.assertEqual(profiles["649"]["previous_reader"]["trailing_one_byte"], 9)
        self.assertNotEqual(profiles["649"]["previous_reader"]["sha256"], profiles["649"]["reader"])
        self.assertEqual(set(captures["replay_649"]), {"975", "1001", "2168", "2193", "2225"})
        for side in captures["replay_649"].values():
            self.assertNotEqual(side["before"], side["after"])


class DevelopmentEvidence(unittest.TestCase):
    def setUp(self):
        self.hosts = build_targets()
        self.target = self.hosts["12193"]
        self.launch = dict(host=819, access="probes", topology="raknet", port=50820, pid=24,
                           started="2026-01-01T00:00:00+00:00",
                           network=network_settings(Access.PROBES, Transport.RAKNET, 50820))
        self.stop = dict(clean=True, code=0, ended="2026-01-01T01:00:00+00:00")
        self.listeners = {"udp": [{"LocalAddress": "0.0.0.0", "LocalPort": 50820}]}
        self.log = (f"MagicStar ABI target: canonical_protocol=819, ll_reported_protocol=819, "
                    f"bds_sha256={self.target.sha256}, bds_version=1.21.93.1, ll_version=1.4.4, "
                    "ll_reported_version=1.4.4\nMagicStar verified the pinned BDS SHA-256 image\n"
                    "MagicStar local lab admission enabled\nMagicStar host ready protocol=819 mode=shared\n"
                    "Quit correctly")
        scratch = tempfile.TemporaryDirectory()
        self.addCleanup(scratch.cleanup)
        self.root = Path(scratch.name)

    def test_server_identity_and_isolation(self):
        verify_host(self.target, self.launch, self.stop, self.log, self.listeners)
        for before, after in [(self.target.sha256, "0" * 64), ("ll_reported_version=1.4.4", "ll_reported_version=1.4.3"),
                              ("mode=shared", "mode=native"), ("Quit correctly", "MagicStar rejected outbound")]:
            with self.assertRaises(ValueError):
                verify_host(self.target, self.launch, self.stop, self.log.replace(before, after), self.listeners)
        for changes in (dict(access="online"), dict(port=50821), dict(host=818),
                        dict(network={**self.launch["network"], "online-mode": "true"})):
            with self.assertRaises(ValueError):
                verify_host(self.target, {**self.launch, **changes}, self.stop, self.log, self.listeners)
        with self.assertRaises(ValueError):
            verify_host(self.target, self.launch, self.stop, self.log + "\nMagicStar rejected inbound", self.listeners)

    def test_rejected_client_requires_a_native_version_reply(self):
        directory = self.root / "boundary-p671-return"
        (directory / "wire").mkdir(parents=True)
        request = directory / "wire/up-193-01.bin"
        request.write_bytes((671).to_bytes(4, "big"))
        (directory / "case.json").write_text(json.dumps(dict(server_pid=24, transport="raknet", port=50820)))
        proof = dict(case=directory.name, start=self.launch["started"], end=self.stop["ended"], code=0, spawn=False,
                     settings_request_only=True, status_before_settings=1, probe="1" * 64, trace="2" * 64)
        for changes in ({}, {"code": 1}, {"spawn": True}, {"settings_request_only": False},
                        {"status_before_settings": None}, {"status_before_settings": 2}):
            response = ({**proof, **changes}, "", [{"sha256": digest(request)}])
            with patch("paired_120_report.records", return_value=response):
                if changes:
                    with self.assertRaisesRegex(ValueError, "native 671 rejection"):
                        rejected_671(self.root, self.launch, self.stop)
                else:
                    self.assertEqual(rejected_671(self.root, self.launch, self.stop)["play_status"], 1)

    def test_legacy_negative_y_and_primary_block_updates(self):
        origin = bytes.fromhex("00c0ffffff0f00")
        point = bytes.fromhex("04c5ffffff0f00")
        flags = b"\x03" + b"\xff" * 9 + b"\x01\x00"
        stack = point + bytes.fromhex("9de7b0b207") + flags
        primary = origin + b"\x01" + stack + b"\x00"
        self.assertEqual(batch_changes(primary), [((2, -59, 0), 0x764C339D)])
        name = "down-172-01.bin"
        (self.root / name).write_bytes(primary)
        events = "world_update 172 1984705437\n"
        check_world_updates(self.root, [name], events)
        with self.assertRaisesRegex(ValueError, "missing"):
            check_world_updates(self.root, [name], events * 2)
        (self.root / name).write_bytes(origin + b"\x00\x01" + stack)
        with self.assertRaisesRegex(ValueError, "primary"):
            check_world_updates(self.root, [name], events)
        for broken in (primary + b"\0", primary[:-1], primary.replace(point, b"\x04\x75\x00"),
                       primary.replace(origin, b"\0\x7f\0")):
            with self.assertRaises(ValueError):
                batch_changes(broken)

    def test_block_receipts_cannot_reuse_air_from_setup(self):
        point = bytes.fromhex("04c5ffffff0f00")
        placed, air = "down-021-01.bin", "down-021-02.bin"
        (self.root / placed).write_bytes(point + b"\x2a\x03\0")
        (self.root / air).write_bytes(point + b"\x0b\x03\0")
        for events in ("block_change 42\nbreak_change 11\n", "world_update 21 42\nworld_update 21 11\n"):
            check_world_updates(self.root, [placed, air], events)
            with self.assertRaisesRegex(ValueError, "order"):
                check_world_updates(self.root, [air, placed], events)
        (self.root / air).write_bytes(point + b"\x0b\x03\x01")
        with self.assertRaisesRegex(ValueError, "primary"):
            check_world_updates(self.root, [placed, air], events)
        (self.root / air).write_bytes(point + b"\x0b\x03\0\0")
        with self.assertRaisesRegex(ValueError, "trailing"):
            check_world_updates(self.root, [placed, air], events)

    def test_no_cases_is_not_success(self):
        row = summarize(self.root, 818, self.launch, self.stop, self.root)
        self.assertEqual(row["status"], "incomplete")
        self.assertEqual(row["missing"], ["play", "return", "world"])

    def test_acacia_must_survive_craft_return_and_placement(self):
        craft = "response -17 0\nresponse -19 0\nack -19 12 0 4 9\nacacia_crafted 77\n"
        returned = f"block_item 5 {0x764C339D} 0 4\ninventory 4 minecraft:acacia_log 1 17\n"
        placed = f"block_item -742 {0xC48C5ED4} 0 4\nwood_ready\nblock_change {0xC48C5ED4}\n"
        self.assertFalse(acacia_errors(589, "play", craft))
        self.assertFalse(acacia_errors(622, "return", returned))
        self.assertFalse(acacia_errors(630, "world", placed))
        self.assertTrue(acacia_errors(589, "play", craft.replace("-19 0", "-19 1")))
        self.assertTrue(acacia_errors(622, "return", returned.replace(str(0x764C339D), str(0x37ABCD4F))))
        self.assertTrue(acacia_errors(630, "return", returned))
        self.assertTrue(acacia_errors(622, "world", placed))

    def test_transport_close_requires_the_final_client_marker(self):
        closed = "error reading from dialer connection: read raknet: use of closed network connection"
        for scenario, marker in (("pair", "finished"), ("return", "return_done")):
            check_close(marker, scenario)
            check_close(f"{marker}\nshape 10 2\n{closed}\n", scenario)
            for events in ("spawn", f"{closed}\n{marker}", f"{marker}\nerror reading from dialer connection: timeout"):
                with self.assertRaises(ValueError):
                    check_close(events, scenario)

    def test_pair_proof_rejects_disconnects_without_external_readers(self):
        directory = self.root / "pair589-p589-return"
        with (patch("paired_120_report.records") as records,
              patch("paired_120_report.session_errors", return_value=[]) as failures):
            proof = dict(disconnect_packet=False)
            records.return_value = (proof, "return_done", [])
            self.assertEqual(checked_pair_trace(directory, 589, "return"), (proof, []))
            records.return_value = (dict(disconnect_packet=True), "return_done", [])
            with self.assertRaisesRegex(ValueError, "disconnected"):
                checked_pair_trace(directory, 589, "return")
            records.return_value = (proof, "error timeout\nreturn_done", [])
            with self.assertRaisesRegex(ValueError, "transport error"):
                checked_pair_trace(directory, 589, "return")
            records.return_value = (proof, "return_done", [])
            failures.return_value = ["server-spawn"]
            with self.assertRaisesRegex(ValueError, "invalid"):
                checked_pair_trace(directory, 589, "return")

    def test_archived_readers_see_numeric_packet_names_without_changing_captures(self):
        body = self.root / "down-143-01.bin"
        body.write_bytes(b"settings")

        def verify_names(reader, directory, names):
            self.assertEqual(reader.name, executable)
            self.assertEqual(names, ["143-01.bin"])
            self.assertEqual((directory / names[0]).read_bytes(), body.read_bytes())
            self.assertNotEqual(directory.resolve(), self.root.resolve())
            return []

        with patch("paired_120_report.decode_files", side_effect=verify_names):
            for executable in ("898.exe", "2259.exe"):
                self.assertFalse(read_packets(self.root / executable, self.root, [body.name]))
        self.assertEqual(list(self.root.iterdir()), [body])

    def test_dual_decode_refuses_an_unmatched_reader_before_execution(self):
        reader = self.root / "589.exe"
        reader.write_bytes(b"original")
        client = dict(transport="raknet", protocol=589, probe=digest(reader))
        reader.with_suffix(".sha256.json").write_text(json.dumps({reader.name: "0" * 64}))
        with patch("paired_120_report.decode_files", side_effect=AssertionError("untrusted executable")):
            with self.assertRaisesRegex(ValueError, "manifest"):
                decode_pairs(self.root, {"589": {"clients": [client]}}, self.root, self.root)
            reader.write_bytes(b"changed")
            with self.assertRaisesRegex(ValueError, "digest mismatch"):
                decode_pairs(self.root, {"589": {"clients": [client]}}, self.root, self.root)

    def test_dual_sessions_must_share_one_process_and_match_their_transport(self):
        directory = self.root / "pair589-p2259-return"
        directory.mkdir()
        scenario = dict(server_pid=self.launch["pid"], transport="nethernet", port=50822)
        proof = dict(case=directory.name, start=self.launch["started"], end=self.stop["ended"])
        for change in ({}, {"server_pid": 25}, {"transport": "raknet"}, {"port": 50820}):
            (directory / "case.json").write_text(json.dumps({**scenario, **change}))
            if change:
                with self.assertRaises(ValueError):
                    check_connection(self.root, proof, self.launch, self.stop, "nethernet", 50822)
            else:
                check_connection(self.root, proof, self.launch, self.stop, "nethernet", 50822)
                with self.assertRaises(ValueError):
                    check_connection(self.root, {**proof, "end": "2026-01-01T02:00:00+00:00"},
                                     self.launch, self.stop, "nethernet", 50822)

    def test_reverse_dual_requires_independent_loopback_signaling(self):
        launch = dict(self.launch, topology="dual", join_port=0)
        log = "MagicStar local lab admission enabled\nMagicStar NN2610 loopback TCP=50822"
        signal = dict(port=50822, tcp=[dict(LocalAddress="127.0.0.1", LocalPort=50822)])
        (self.root / "listeners.json").write_text(json.dumps(self.listeners))
        (self.root / "signaling.json").write_text(json.dumps(signal))
        self.assertEqual(ports(self.root, self.hosts["2610"], launch, log), (50820, 50822))
        with self.assertRaises(ValueError):
            ports(self.root, self.hosts["12193"], launch, log)
        signal["tcp"][0]["LocalAddress"] = "0.0.0.0"
        (self.root / "signaling.json").write_text(json.dumps(signal))
        with self.assertRaises(ValueError):
            ports(self.root, self.hosts["2610"], launch, log)

    def test_adjacent_pair_requires_the_unmodified_819_package(self):
        historical = replace(self.target, version="1.2.0-rc.2")
        self.assertFalse(historical.managed_nethernet)
        self.assertTrue(self.target.managed_nethernet)
        archive, plugin = self.root / "candidate.zip", self.root / "MagicStar.dll"
        archive.write_bytes(b"archive")
        plugin.write_bytes(b"candidate")
        files = {"MagicStar/MagicStar.dll": digest(plugin)}
        launch = {"files": {"plugins/MagicStar/MagicStar.dll": digest(plugin)}}
        with patch("paired_120_report.verify", return_value={"files": files}):
            self.assertIsNone(components(archive, self.root, historical, launch)["substituted"])
            plugin.write_bytes(b"MAGICSTAR_ISOLATED_FIXTURE")
            launch["files"]["plugins/MagicStar/MagicStar.dll"] = digest(plugin)
            with self.assertRaisesRegex(ValueError, "differs"):
                components(archive, self.root, historical, launch)

    def test_only_the_isolated_login_dll_can_change_on_reverse_dual(self):
        archive, login, plugin = (self.root / x for x in ("release.zip", "LegacyLogin.dll", "MagicStar.dll"))
        archive.write_bytes(b"archive")
        login.write_bytes(b"MAGICSTAR_ISOLATED_FIXTURE")
        plugin.write_bytes(b"release")
        files = {"MagicStar/LegacyLogin.dll": "0" * 64, "MagicStar/MagicStar.dll": digest(plugin)}
        def inspect():
            launch = dict(files={"plugins/MagicStar/" + p.name: digest(p) for p in (plugin, login)})
            return components(archive, self.root, self.hosts["2610"], launch)
        with patch("paired_120_report.verify", return_value={"files": files}):
            self.assertEqual(inspect()["substituted"], login.name)
            login.write_bytes(b"another DLL")
            with self.assertRaisesRegex(ValueError, "isolated"):
                inspect()
            login.write_bytes(b"MAGICSTAR_ISOLATED_FIXTURE")
            plugin.write_bytes(b"different build")
            with self.assertRaisesRegex(ValueError, "differs"):
                inspect()

    def test_preloader_failure_stops_before_any_probe(self):
        world = Mock(root=self.root, mod=self.root / "plugins/MagicStar", target=self.target,
                     transport=Transport.RAKNET, primary=Transport.RAKNET, access=Access.PROBES,
                     port=50820, join_port=0, reverse=False, runtime_files=[], output=self.root / "run")
        world.log = world.output / "server.log"
        world.running.return_value = True
        world.server_log.return_value = "[PreLoader] Can't load ./plugins/LeviLamina\\LeviLamina.dll"
        settings = network_settings(Access.PROBES, Transport.RAKNET, world.port)
        with (patch("run_world.properties", return_value=settings), patch("run_world.digest", return_value="a" * 64),
              patch("run_world.checked_port", return_value=world.port), patch("run_world.require_idle"), patch("builtins.print"),
              patch("run_world.sp.Popen", return_value=Mock(pid=24, returncode=0)),
              patch("run_world.time.sleep", side_effect=AssertionError("waited for vanilla BDS"))):
            with self.assertRaisesRegex(RuntimeError, "loader or plugin unavailable"):
                with World.serve(world):
                    self.fail("an unguarded BDS became available to probes")
        world.command.assert_called_once_with("stop")
        world.check_listeners.assert_not_called()

    def test_refuse_case_from_another_process(self):
        case = self.root / "first-p818-play"
        case.mkdir()
        (case / "case.json").write_text(json.dumps(dict(started=self.launch["started"], server_pid=25)))
        with self.assertRaisesRegex(ValueError, "another server"):
            summarize(self.root, 818, self.launch, self.stop, self.root)

    def test_retained_packets_must_be_complete_and_attributed(self):
        sample = self.root / "down-076-01.bin"
        sample.write_bytes(b"commands")
        row = dict(direction="down", id="76", index="1", bytes="8", sha256=digest(sample))
        trace = [dict(row, id="63"), dict(row, direction="up", id="193"), row, dict(row, index="2")]
        self.assertEqual(downstream(self.root, trace, "play"), [sample.name])
        with self.assertRaisesRegex(ValueError, "unexpected downstream"):
            downstream(self.root, trace, "return")
        sample.write_bytes(b"tampered")
        with self.assertRaisesRegex(ValueError, "digest mismatch"):
            downstream(self.root, trace, "play")
        sample.write_bytes(b"")
        with self.assertRaisesRegex(ValueError, "truncated"):
            downstream(self.root, trace, "world")

    def test_registry_samples_are_bound_to_wire(self):
        self.assertEqual(tuple(ITEMS), CLIENTS_120)
        self.assertEqual(tuple(RELEASES), CLIENTS_120)
        wire = self.root / "wire"
        wire.mkdir()
        packets = []
        for pid in (11, 162, 145):
            path = wire / f"down-{pid:03d}-01.bin"
            path.write_bytes(bytes([pid]))
            packets.append(dict(direction="down", id=str(pid), index="1", sha256=digest(path)))
        tables = dict(embedded=range(1296), components=range(59))
        with patch("development_report.registry_samples", return_value=tables):
            self.assertEqual(registry(self.root, 589, packets)["components"], 59)
            with self.assertRaisesRegex(ValueError, "cardinality"):
                registry(self.root, 594, packets)
            (wire / "down-162-01.bin").write_bytes(b"changed")
            with self.assertRaisesRegex(ValueError, "digest mismatch"):
                registry(self.root, 589, packets)

    def test_replay_changes_only_the_assigned_ids(self):
        for pid, prefix, suffix in [(30, "000300", "0000000000003f"), (147, "01050100010c05", "3b000000ffffffff")]:
            control = bytes.fromhex(prefix + "02" + suffix)
            sample = bytes.fromhex(prefix + "8002" + suffix)
            self.assertEqual(normalize(pid, sample, control), control)
            for bad in (sample[:-1], sample + b"x", b"\x01" + sample, bytes.fromhex(prefix + "00" + suffix)):
                with self.assertRaises(ValueError):
                    normalize(pid, bad, control)
        self.assertEqual(normalize(47, b"\x02\0", b"\x02\x0f\0"), b"\x02\0")
        self.assertEqual(normalize(144, b"input", b"other"), b"input")

    def test_legacy_batch_y_is_limited_to_the_two_update_fields(self):
        cases = [
            ("origin", "pk *UpdateSubChunkBlocks", "io.SubChunkPos(&pk.Position)",
             "io.UBlockPos((*protocol.BlockPos)(&pk.Position))"),
            ("entry", "x *BlockChangeEntry", "r.BlockPos(&x.BlockPos)", "r.UBlockPos(&x.BlockPos)"),
        ]
        for field, receiver, old, correct in cases:
            method = f"func ({receiver}) Marshal(r IO) {{\n{old}\n}}\n"
            source = old + "\n" + method + old
            expected = old + "\n" + method.replace(old, correct) + old
            self.assertEqual(legacy_batch_reader(source, field), expected)
            self.assertEqual(legacy_batch_reader(expected, field), expected)
            for invalid in (method.replace(old, ""), method.replace(old, old + "\n" + correct), old):
                with self.assertRaises(ValueError):
                    legacy_batch_reader(invalid, field)

    def test_649_reader_consumes_type_after_tick(self):
        source = ("type CorrectPlayerMovePrediction struct {\n\tTick uint64\n}\n"
                  "func (pk *CorrectPlayerMovePrediction) Marshal(io protocol.IO) {\n\tio.Varuint64(&pk.Tick)\n}\n")
        updated = correction_649_reader(source)
        self.assertIn("PredictionType byte", updated)
        self.assertIn("io.Varuint64(&pk.Tick)\n\tio.Uint8(&pk.PredictionType)", updated)
        for other in (updated, source + source, source.replace("Varuint64", "Uint64")):
            with self.assertRaises(ValueError):
                correction_649_reader(other)

    def test_managed_probe_waits_for_actual_transport_close(self):
        text = ('"github.com/sandertv/go-raknet"\n"net"\n"time"\n'
                'if !raknet.ErrConnectionClosed(err) {}\n_ = conn.conn.Close()')
        patched = adapt_transport("conn.go", text)
        self.assertIn("errors.Is(err, net.ErrClosed)", patched)
        self.assertIn("peer.Context().Done()", patched)
        self.assertIn("time.After(6 * time.Second)", patched)
        for changed in (text.replace("conn.conn.Close()", "other.Close()"), text + text, patched):
            with self.assertRaises(ValueError):
                adapt_transport("conn.go", changed)

    def test_typed_bds_reference(self):
        self.assertEqual(tuple(DIRECTORIES), CLIENTS_120)
        self.assertNotEqual(typed("byte", 1), typed("int", 1))
        self.assertEqual(typed("byte", -1), (1, 255))
        self.assertEqual(typed("float", 1), (5, bytes.fromhex("0000803f")))
        self.assertEqual(typed("list", {"type": "int", "value": [9, 1, 0]}), (9, (3, [9, 1, 0])))
        self.assertEqual(typed("compound", {"id": {"type": "int", "value": -158}}), (10, {"id": (3, -158)}))
        (self.root / "1.20.0.01-items.json.gz").write_bytes(b"different source")
        with self.assertRaisesRegex(ValueError, "digest mismatch"):
            reference(self.root, 589)

    def test_world_directories_verify_types_membership_and_tag_order(self):
        actor = {"id": (8, "minecraft:cat"), "rid": (3, 75), "hasspawnegg": (1, 1), "summonable": (1, 1)}
        expected = {"minecraft:cat": ((3, 75), (1, 1), (1, 1))}
        check_actors({"idlist": (9, (10, [actor]))}, expected)
        for change in ({"id": (8, "minecraft:wolf")}, {"rid": (1, 75)}, {"summonable": (1, 0)}):
            with self.assertRaisesRegex(ValueError, "identity"):
                check_actors({"idlist": (9, (10, [{**actor, **change}]))}, expected)

        sample = dict(temperature=0.75, depth=0.1, downfall=0.6, rain=True,
                      mapWaterColor=0xff0080, tags=["plains", "animal"])
        fields = {k: typed("float", sample[k]) for k in ("temperature", "downfall", "depth")}
        fields.update(name_hash=(8, "plains"), rain=(1, 1), waterColorR=typed("float", 1),
                      waterColorG=typed("float", 0), waterColorB=typed("float", 128 / 255),
                      tags=(9, (8, ["animal", "plains"])))
        self.assertEqual(check_biomes({"plains": (10, fields)}, {"plains": sample}), ["plains"])
        for change in ({"tags": (9, (8, ["animal", "animal"]))}, {"rain": (3, 1)},
                       {"waterColorB": typed("float", 0.4)}, {"temperature": typed("float", 0)}):
            with self.assertRaises(ValueError):
                check_biomes({"plains": (10, {**fields, **change})}, {"plains": sample})
        with self.assertRaisesRegex(ValueError, "trailing NBT"):
            WireReader(bytes([10, 0, 0, 0])).root()

    def test_creative_stacks_are_distinct_from_creative_network_ids(self):
        # Item 5 in two different block states. The item metadata remains zero.
        first, second = bytes.fromhex("010a0100000200"), bytes.fromhex("070a0100000400")
        self.assertEqual(catalog(b"\x02" + first + second, 589), {1: (5, 1, 0), 7: (5, 2, 0)})
        for body in (b"\x02" + first * 2, b"\x01" + first + b"x", b"\x01\0" + first[1:]):
            with self.assertRaises(ValueError):
                catalog(body, 622)
        classic = b"\x01" + bytes(6) + b"\x01" + first
        grouped = b"\x01" + bytes(8) + b"\x01" + first
        for body, protocol in ((classic, 898), (grouped, 2225)):
            self.assertEqual(catalog(body + b"\0", protocol), {1: (5, 1, 0)})
            with self.assertRaises(ValueError):
                catalog(body + b"\x01", protocol)

    def test_development_matrix_and_cleanup(self):
        world = Mock(access=Access.PROBES, transport=Transport.RAKNET, target=self.target, runtime_files=[])
        world.process.pid = 24
        world.running.return_value = True
        World.development(world, "candidate")
        self.assertEqual([args.args[1:] for args in world.run_case.call_args_list],
                         [(v, s) for s in ("play", "return", "world") for v in (818, 819)])
        world.run_case.reset_mock()
        world.runtime_files.append(world.blocks)
        World.development(world, "full")
        versions = [call.args[1] for call in world.run_case.call_args_list if call.args[2] == "play"]
        self.assertEqual(len(set(versions)), 31)
        self.assertTrue({589, 712, 818, 819, 898, 2225}.issubset(versions))
        self.assertNotIn(2259, versions)
        world.run_case.side_effect = ValueError("missing probe")
        with self.assertRaisesRegex(ValueError, "missing probe"):
            World.development(world, "retry")
        world.command.assert_called_with("execute in nether run tickingarea remove msdev24")
        world.reset_mock(side_effect=True)
        world.target = self.hosts["2610"]
        World.development(world, "early")
        self.assertEqual([args.args[1:] for args in world.run_case.call_args_list],
                         [(v, s) for s in ("play", "return", "world") for v in CLIENTS_120])
        world.command.assert_not_called()
        world.access = Access.ONLINE
        with self.assertRaisesRegex(ValueError, "isolated"):
            World.development(world, "denied")
