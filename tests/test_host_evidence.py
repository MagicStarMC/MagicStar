"""A wire-level acknowledgement is insufficient proof of paid or persisted trades."""
import csv
import hashlib
import io
import json
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools/host_lab"))
from benchmark import BASELINE, CACHE, COMMON, compare_tables, verify_benchmark
from decode_replay import diagnostics
from evidence import (gameplay, leather_response_712, live_case, pack_exchange, paired_summary, player_list, server_clock,
                      soak_case, world_observations, merchant_observations)
from report import (COMPONENTS, COMPONENT_DIGEST, DIGEST, VERSIONS, actor_padding_change, check_nethernet, check_retail_path,
                    check_preflight, outcome, overview, reader_index, registry_publication, retail_observation,
                    route_summary, same_candidate, targets, tick_summary, trade_lines)
from check_backend_candidate import PROJECT_PROFILE, compare_declarations
from run_world import (Access, OFFLINE_MAGIC, checked_port, managed_announcement, network_settings,
                       pong_receipt, require_probe_admission, reverse_join_port, verify_signaling, World)
from tick_trial import CAPTURE_ROOTS, capture_path, memory_peaks, parse_capture, verify_retention
from stock_compare import (WireReader, compare_frames, compare_table, first_difference, leather_slots,
                           legacy_delta_flags, legacy_deltas, merchant_event, table)
from stock_images import inventory, reference_build, reference_files
from verify_report import ledger_hash, verify_announcement, verify_sessions
from build_probe import CLIENTS, Transport, render


PLAY = """spawn 712 224
section [0 0 0] 1
window 2 15 9
offer 2 4770 1 6 0
response -3 0
ack -3 12 5 5 1
ack -3 59 0 1 2
response -5 0
ack -5 12 5 6 1
leather_returned
response -7 35
refused_without_payment
response -9 0
response -11 0
trade_applied
close_ack 2
offer 3 4770 1 6 1
close_ack 3
reopen_confirmed true true
response -13 0
response -15 0
craft_applied
"""
RETURN = """spawn 712 132
inventory 2 minecraft:gold_ingot 1 2
inventory 3 minecraft:gold_nugget 9 3
inventory 5 minecraft:leather 6 4
inventory 6 minecraft:emerald 3 5
inventory 7 minecraft:bread 6 6
return_done
"""
TRACE = [{"direction": direction, "id": packet}
         for direction, packets in [("down", [11, 13, 47, 58, 80, 148, 174]), ("up", [30, 47, 144, 147, 175])]
         for packet in packets]


class Proof(unittest.TestCase):
    def test_merchant_requires_ordered_payment_use_and_rejoin(self):
        events = """merchant_offer minecraft:leather 6 minecraft:emerald 1 0
response -7 1
refused_without_payment
request_payment minecraft:leather 6
inventory 6 minecraft:leather 6 1
response -9 0
ack -9 12 6 0 0
response -11 0
ack -11 47 4 0 0
ack -11 12 7 1 2
trade_applied
close_ack 2
uses_verified 1
close_ack 3
reopen_confirmed true true"""
        inventory = "inventory 6 air 0 0\ninventory 7 minecraft:emerald 1 4\nreturn_done"
        self.assertEqual(merchant_observations(events, inventory)["cost"], 6)
        for old, new in (("response -7 1", "response -7 0"), ("uses_verified 1", "uses_verified 2"),
                         ("ack -9 12 6 0", "ack -9 12 6 1"), ("inventory 6", "inventory 5")):
            with self.subTest(old=old), self.assertRaises(ValueError):
                merchant_observations(events.replace(old, new), inventory)
        with self.assertRaises(ValueError):
            merchant_observations(events, inventory.replace("emerald 1", "emerald 2"))

    def test_offline_native_only_world_cannot_start_without_admission(self):
        require_probe_admission({})
        require_probe_admission({"compatibility": {"1.21": False}})
        for config in ({"compatibility": {"1.21": False, "1.26": False}},
                       {"configVersion": 3}, {"configVersion": True}, {"compatibility": None},
                       {"compatibility": {"1.20": 0}}, {"compatibility": {"disabledProtocols": [712]}}):
            with self.assertRaises(ValueError):
                require_probe_admission(config)

    def setUp(self):
        self.root = Path(self.enterContext(tempfile.TemporaryDirectory()))

    def test_positive_requires_inventory_and_uses(self):
        metrics = gameplay(PLAY, RETURN, TRACE)
        self.assertTrue(all(value for value in metrics.values() if isinstance(value, bool)))
        for old, new, key in [
            ("emerald 3", "emerald 4", "trade_persisted"), ("bread 6", "bread 5", "trade_persisted"),
            ("leather 6", "leather 5", "leather_persisted"), ("gold_nugget 9", "gold_nugget 0", "craft_persisted")
        ]:
            with self.subTest(key=key, old=old):
                self.assertFalse(gameplay(PLAY, RETURN.replace(old, new), TRACE)[key])
        self.assertFalse(gameplay(PLAY.replace("offer 3", "offer 2"), RETURN, TRACE)["trade_uses"])
        self.assertFalse(gameplay(PLAY.replace("-7 35", "-7 0"), RETURN, TRACE)["trade_refused"])

    def test_pack_exchange_requires_distinct_ordered_replies(self):
        def response(raw):
            return {"id": "8", "direction": "up", "bytes": str(len(raw)), "sha256": hashlib.sha256(raw).hexdigest()}

        info, stack, world = [{"id": str(i), "direction": "down"} for i in (6, 7, 11)]
        for version, first, second in ((1001, b"\3\0\0", b"\4\0\0"),
                                       (2168, b"\2\23downloadingfinished", b"\3\31resourcepackstackfinished")):
            a, b = response(first), response(second)
            self.assertTrue(pack_exchange(version, [info, a, stack, b, world]))
            for wrong in ([info, b, stack, a, world], [info, a, stack, a, world], [info, a, world],
                          [a, info, stack, b, world], [info, a, stack, b, b, world], [info, a, stack, b]):
                self.assertFalse(pack_exchange(version, wrong))

    def test_player_list_matches_every_sampled_frame(self):
        frames = [{"direction": "down", "id": "63", "index": str(i), "bytes": str(size)}
                  for i, size in enumerate((13060, 306358), 1)]
        valid = "shape 13060 1 0\nshape 306358 2 0\n"
        self.assertTrue(player_list(valid, frames)["complete"])
        for broken in ("", valid.splitlines()[0], valid.replace("2 0", "2 8"),
                       valid.replace("306358", "306356"), valid + "roster_decode_failed 57\n"):
            self.assertFalse(player_list(broken, frames)["complete"])
        self.assertFalse(player_list(valid, [])["complete"])

    def test_partial_results_do_not_become_success(self):
        self.assertEqual(live_case(self.root, "run", 712)["status"], "not-run")
        metrics = gameplay(PLAY, "", TRACE)
        self.assertTrue(metrics["trade_ack"])
        self.assertFalse(metrics["trade_persisted"])
        self.assertFalse(metrics["reconnect"])
        self.assertFalse(gameplay(PLAY, RETURN, [])["section"])
        self.assertFalse(gameplay(PLAY.replace("5 5 1", "5 6 1"), RETURN, TRACE)["leather_move"])

    def test_dynamic_ids_are_fixed_but_stack_ids_are_varints(self):
        stock = "ack -3 12 5 5 1\nack -3 59 0 1 4\n"
        late = "ack -3 12 5 5 776\nack -3 59 0 1 783\n"
        self.assertEqual(leather_response_712(stock).hex(),
                         "010005020c00000000010505050200003b0000000001000001080000")
        self.assertEqual(leather_response_712(late).hex(),
                         "010005020c0000000001050505900c00003b00000000010000019e0c0000")
        self.assertFalse(leather_response_712(late.splitlines()[0]))
        baseline, other = leather_response_712(stock), leather_response_712(late)
        self.assertEqual(leather_slots(baseline), leather_slots(other))
        self.assertNotEqual(leather_slots(baseline), leather_slots(other[:12] + b"\x03" + other[13:]))
        for bad in (baseline[:-1], baseline + b"\0", baseline[:5] + b"\x01" + baseline[6:]):
            with self.assertRaises(ValueError):
                leather_slots(bad)
        event = bytes.fromhex("fdffffff1f0201f3ffffff1f0ee6010200")
        self.assertEqual(merchant_event(event), merchant_event(event.replace(b"\xf3", b"\xfb")))
        self.assertNotEqual(merchant_event(event), merchant_event(event[:-1] + b"\x01"))

    def test_independent_reader_checks_every_file_in_order(self):
        names = ["011-01.bin", "148-01.bin"]
        valid = "decoded 011-01.bin\ndecoded 148-01.bin\n"
        self.assertEqual(diagnostics(names, valid), [])
        for malformed in ("", valid.splitlines()[0], valid.replace("decoded 148", "trailing 148"),
                          valid + "log\n", valid.replace("148", "011")):
            self.assertTrue(diagnostics(names, malformed))

    def test_reconnect_publishes_world_then_registry_then_saved_inventory(self):
        def step(source, action, output=""):
            return {"direction": "down", "source": source + "-01.bin", "action": action,
                    "output": output + "-01.bin" if output else ""}

        early = [step("050", "omit"), step("030", "omit")]
        world = [step("011", "omit"), step("165", "omit")]
        release = [step("162", "prefix", p) for p in ("011", "165", "162", "050")] + [step("162", "project", "030")]
        legacy = early + world + release
        current = early + [step("011", "project", "011"), step("165", "pass", "165")] + release[2:]
        self.assertEqual(registry_publication(legacy, 766), {"world": 2, "inventory": 2})
        self.assertEqual(registry_publication(current, 776), {"world": 0, "inventory": 2})
        for invalid in (legacy[:-1], legacy + [release[-1]], current,
                        early + world + release[1:3] + release[:1] + release[3:],
                        [step("050", "pass", "050")] + legacy[1:]):
            with self.assertRaises(ValueError):
                registry_publication(invalid, 712)

    def test_world_requires_both_authoritative_states_and_terrain(self):
        events = """spawn 712 916
place_request 123
block_change 42
placed_observed
break_change 11
broken_observed
dimension 1
dimension_ack 1
nether_column 4137
terrain 1
dimension 0
dimension_ack 0
terrain 0
world_done
"""
        server = "Successfully found the block at 2,-59,0.\n"
        packets = [{"direction": way, "id": str(i), "bytes": "27"}
                   for way, ids in [("up", [30, 144, 36, 36] + [175] * 3 + [312] * 4),
                                    ("down", [11, 21, 21, 61, 61, 161] + [174] * 3)] for i in ids]
        proof = world_observations(events, server * 2, packets, 712)
        self.assertTrue(all(v for v in proof.values() if isinstance(v, bool)))
        self.assertEqual(proof["correction_bytes"], [27])
        grouped = [dict(row, id="172") if row["id"] == "21" else row for row in packets]
        observed = events.replace("block_change", "world_update 172 42\nblock_change").replace(
            "break_change", "world_update 172 11\nbreak_change")
        self.assertTrue(world_observations(observed, server * 2, grouped, 712)["break"])
        for invalid in (events, observed.replace("172 42", "172 9"), observed.replace("172 11", "21 11"),
                        observed + "world_update 999 0\n", observed.replace("break_change", "block_change")):
            self.assertFalse(world_observations(invalid, server * 2, grouped, 712)["break"])
        self.assertFalse(world_observations(events + "block_change 42\n", server * 2, packets, 712)["break"])
        self.assertFalse(world_observations(observed, server, grouped, 712)["break"])
        self.assertFalse(world_observations(events, server, packets, 712)["break"])
        self.assertFalse(world_observations(events.replace("terrain 1", ""), server * 2, packets, 712)["dimensions"])
        self.assertFalse(world_observations(events + "9 unread bytes", server * 2, packets, 712)["clean_decode"])
        self.assertFalse(world_observations(events, server * 2, packets[:-1], 712)["terrain"])

    def test_nonoverlapping_balances(self):
        self.assertFalse(gameplay(PLAY, RETURN, TRACE, 9)["trade_persisted"])
        changed = RETURN.replace("emerald 3", "emerald 8")
        self.assertTrue(gameplay(PLAY, changed, TRACE, 9)["trade_persisted"])
        self.assertFalse(gameplay(PLAY, changed, TRACE, 4)["trade_persisted"])

    def test_paired_report_requires_distinct_balances_and_ordered_reconnects(self):
        def session(probe, start, end):
            return {"probe": probe, "code": 0, "spawn": True, "start": f"1970-01-01T00:00:0{start}+00:00",
                    "end": f"1970-01-01T00:00:0{end}+00:00"}

        readers = {str(p): {"files": {f"{p}.exe": p}} for p in (712, 2225)}
        trades = [{"status": "passed", "play": session(p, 0, 3), "return": session(p, t, t + 1),
                   "missing_or_failed": [], "observations": {"peer": True, "complete_player_list": True,
                       "initial_emeralds": amount, "trade_uses": True, "trade_persisted": True, "craft_persisted": True,
                       "leather_persisted": True, "request_interval_ns": [1_000_000_000, 2_000_000_000]}}
                  for p, t, amount in [(712, 7, 4), (2225, 4, 9)]]
        pair = paired_summary(trades, [712, 2225])
        self.assertEqual(pair["status"], "passed")
        host = {"paired_trades": pair, "endurance": {"status": "not-run"}, "ticks": {"status": "not-run"}}
        verify_sessions(host, readers)
        with patch.dict(trades[1]["return"], session(2225, 8, 9)), self.assertRaises(ValueError):
            verify_sessions(host, readers)
        for change in ({"initial_emeralds": 4}, {"trade_persisted": False},
                       {"request_interval_ns": [2_000_000_000, 2_500_000_000]},
                       {"request_interval_ns": [1_000_000_000, 4_000_000_000]}):
            with patch.dict(trades[1]["observations"], change), self.assertRaises(ValueError):
                verify_sessions(host, readers)
        with patch.dict(readers["712"]["files"], {"712.exe": 2}), self.assertRaises(ValueError):
            verify_sessions(host, readers)

    def test_tick_report_requires_interleaved_samples_and_recomputed_medians(self):
        order = [975, 712, 712, 975] * 2 + [975, 712]
        samples = []
        for i, p in enumerate(order):
            case = {"probe": p, "code": 0, "spawn": True, "start": f"2026-01-01T00:{i:02}:00+00:00",
                    "end": f"2026-01-01T00:{i:02}:20+00:00"}
            samples.append({"trial": i // 2 + 1, "case": case, "protocol": p, "host": 975,
                            "stats": {"medianMs": 2, "meanMs": 2, "p95Ms": i + 3, "samples": 240},
                            "memory_samples": [[100, 50]] * 48, "sampled_peak_bytes": {"working_set": 100, "private": 50}})
        trial = tick_summary(samples, 975, 712)
        self.assertEqual(trial["p95_ratio"], round(8 / 7, 3))
        readers = {str(p): {"files": {f"{p}.exe": p}} for p in (712, 975)}
        host = {"target": {"protocol": 975}, "ticks": trial, "endurance": {"status": "not-run"},
                "paired_trades": {"status": "not-run"}}
        verify_sessions(host, readers)
        for change in ({"p95_ratio": 1}, {"samples": samples[:-1]}, {"samples": samples[::-1]}):
            with patch.dict(trial, change), self.assertRaises(ValueError):
                verify_sessions(host, readers)
        with patch.dict(samples[2]["sampled_peak_bytes"], {"private": 45}), self.assertRaises(ValueError):
            verify_sessions(host, readers)
        with patch.dict(samples[3]["case"], {"start": samples[2]["case"]["start"]}), self.assertRaises(ValueError):
            verify_sessions(host, readers)

    def test_sampled_peaks_require_all_memory_observations(self):
        pairs = [(100, 50), (75, 60)] * 24
        self.assertEqual(memory_peaks(pairs), {"working_set": 100, "private": 60})
        for invalid in (pairs[:-1], pairs + pairs, pairs[1:] + [(2, -1)], pairs[1:] + [(1,)]):
            with self.assertRaises(ValueError):
                memory_peaks(invalid)

    def test_soak_needs_five_real_minutes_on_both_clocks(self):
        first = {"proof": {"start": "2026-01-01T00:00:00+00:00"}, "spawn_ms": 0, "end_ms": 301000,
                 "protocol": 712, "checks": {"completed": True}}
        limit = 300_000_000_000
        for delay, ns, valid in ((1000, limit, True), (1001, limit, False), (1000, limit - 1, False)):
            second = dict(first, protocol=2225, spawn_ms=delay)
            with patch("evidence.soak_client", side_effect=[first, second]), patch(
                    "evidence.server_clock", return_value={"elapsed_ns": ns, "elapsed": 300, "two_players": True}):
                trial = soak_case(self.root, "stable", (712, 2225))
                self.assertEqual(trial["minimum_overlap_seconds"], 300)
                self.assertEqual(trial["status"] == "passed", valid)

    def test_tick_estimate_requires_two_active_clients(self):
        first = b"Gametime is 200\nThere are 2/6 players online:\n" + b" " * 20
        (self.root / "server.log").write_bytes(first + b"Gametime is 800\n")
        clock = self.root / "mixed-clock.jsonl"
        clock.write_text("\n".join(json.dumps({"time_ns": ns, "offset": offset})
                                   for ns, offset in [(0, 0), (30_000_000_000, len(first))]))
        estimate = server_clock(self.root, "mixed")
        self.assertEqual(estimate["tps_mean"], 20)
        self.assertEqual(estimate["elapsed_ns"], 30_000_000_000)
        self.assertTrue(estimate["two_players"])
        (self.root / "server.log").write_bytes(first[:-20] + b"Player connected: x\nGametime is 800\n")
        polluted = server_clock(self.root, "mixed")
        self.assertEqual(polluted["extra_logins"], 1)
        self.assertEqual(polluted["tps_mean"], 20)
        self.assertFalse(polluted["two_players"])
        (self.root / "server.log").write_bytes(first.replace(b"2/6", b"1/6") + b"Gametime is 800\n")
        self.assertFalse(server_clock(self.root, "mixed")["two_players"])
        (self.root / "server.log").write_bytes(first + b"unrelated\n")
        self.assertEqual(server_clock(self.root, "mixed")["status"], "unavailable")
        clock.write_text(clock.read_text().replace("30000000000", "0"))
        with self.assertRaisesRegex(ValueError, "unordered"):
            server_clock(self.root, "mixed")

    def test_standalone_and_live_samples_have_separate_packet_rows(self):
        source = self.root / "a"
        output = self.root / "b"
        source.write_bytes(b"packet")
        output.write_bytes(b"pack")
        reference = ({"058-01.bin": source}, {"files": {"058-01.bin": hashlib.sha256(b"packet").hexdigest()}}, {})
        ledger = io.StringIO()
        for label in ("replay", "trial-p712-play"):
            counts = compare_frames(reference, {"058-01.bin": output}, 2193, 712, label, csv.writer(ledger))
            self.assertEqual(counts, {"different": 1})
        rows = list(csv.reader(io.StringIO(ledger.getvalue())))
        self.assertEqual([r[2] for r in rows], ["replay", "trial-p712-play"])
        self.assertTrue(all(r[-1] == "4" for r in rows))

    def test_standalone_audit_excludes_identity_and_requires_a_vanilla_boot(self):
        raw = b"Version: 1.21.20.03\nServer started.\nQuit correctly\n"
        self.assertEqual(reference_build(raw), "1.21.20.03")
        for wrong in (raw + raw, raw[:-12], raw + b"[LeviLamina]", b"[MagicStar]" + raw):
            with self.assertRaises(ValueError):
                reference_build(wrong)
        for file in ("down-011-01.bin", "down-162-01.bin", "down-003-01.bin", "up-147-01.bin", "001-01.bin"):
            (self.root / file).touch()
        self.assertEqual(set(inventory(self.root)), {"011-01.bin", "162-01.bin"})
        (self.root / "011-01.bin").touch()
        with self.assertRaises(ValueError):
            inventory(self.root)

    def test_historical_captures_require_matching_executable_and_complete_indices(self):
        (self.root / "counts.json").write_text(json.dumps({"11": 1, "162": 1, "49": 2, "63": 1}))
        for key in ("11-0", "162-0", "49-0", "49-1", "63-0"):
            (self.root / (key + ".bin")).write_bytes(b"example")
        image = {"sha256": "a" * 64}
        entry = {"samples": ".", "layout": "zero-based", "receipt": "receipt.json"}
        receipt = {"probe_code": 0, "stop_code": 0, "exe_sha256": "a" * 64}
        path = self.root / entry["receipt"]
        for invalid in (dict(receipt, exe_sha256="0" * 64), dict(receipt, probe_code=2), dict(receipt, stop_code=1)):
            path.write_text(json.dumps(invalid))
            with self.assertRaises(ValueError):
                reference_files(self.root, entry, image)
        path.write_text(json.dumps(receipt))
        files = reference_files(self.root, entry, image)
        self.assertEqual(files.keys(), {"011-01.bin", "162-01.bin", "049-01.bin", "049-02.bin"})
        self.assertEqual(files["049-02.bin"].name, "49-1.bin")
        (self.root / "49-1.bin").write_bytes(b"")
        with self.assertRaises(ValueError):
            reference_files(self.root, entry, image)

    def test_partial_recipe_capture_does_not_claim_an_item_table(self):
        path = self.root / "52.bin"
        path.write_bytes(b"recipe")
        packets = reference_files(self.root, {"layout": "recipe-only", "samples": "."}, {})
        self.assertEqual(packets, {"052-01.bin": path})
        ref = packets, {"files": {"052-01.bin": hashlib.sha256(path.read_bytes()).hexdigest()}}, None
        stream = io.StringIO()
        counts = compare_frames(ref, packets | {"162-01.bin": path}, 975, 2225, "replay", csv.writer(stream))
        self.assertEqual(counts, {"equal": 1})
        self.assertNotIn("162-01", stream.getvalue())

    def test_legacy_actor_delta_bit_nine_is_reserved(self):
        sample = self.root / "delta"
        sample.write_bytes(bytes.fromhex("0560fed9"))
        other = self.root / "short-mask"
        other.write_bytes(bytes.fromhex("810160fc33"))
        self.assertEqual(legacy_deltas({"111-01.bin": sample, "111-02.bin": other, "012-01.bin": sample}),
                         {"packets": 2, "reserved_set": 1})
        ref = ({"111-01.bin": sample}, {"files": {"111-01.bin": hashlib.sha256(sample.read_bytes()).hexdigest()}}, {})
        ledger = io.StringIO()
        compare_frames(ref, {"111-01.bin": other}, 975, 712, "trial", csv.writer(ledger))
        self.assertEqual(next(csv.reader(ledger.getvalue().splitlines()))[-3:-1], ["fe60", "fc60"])
        self.assertEqual(legacy_delta_flags(bytes.fromhex("810141ff0000803f")), 0xff41)
        for malformed in ("0160fe", "0160fed900", "0101fe000000"):
            with self.assertRaisesRegex(ValueError, "MoveActorDelta"):
                legacy_delta_flags(bytes.fromhex(malformed))

    def test_actor_padding_note_requires_both_frame_hashes(self):
        def measurement(frame):
            return {"actor-delta-111": {"output_sha256": hashlib.sha256(bytes.fromhex(frame)).hexdigest()}}

        tables = {"shared-712": measurement("6f810160ff33"), "reference-712": measurement("6f8101600133")}
        body = bytes.fromhex("810160ff33")
        self.assertEqual(actor_padding_change({"tables": tables}, body),
                         {"reference_flags": 0x160, "shared_flags": 0xff60})
        self.assertIsNone(actor_padding_change({"tables": tables}, body[:-1] + b"2"))
        tables["reference-712"] = measurement("6f8101600033")
        self.assertIsNone(actor_padding_change({"tables": tables}, body))

    def test_benchmark_checks_cache_output_and_recomputes_all_ratios(self):
        row = {"p50_ns": 2, "p95_ns": 4, "p50_rounds_ns": [2] * 5, "p95_rounds_ns": [4] * 5,
               "frame_bytes": 12, "allocations": 1, "allocated_bytes": 16,
               "input_sha256": "1" * 64, "output_sha256": "2" * 64}
        tables = {"shared-712": {op: dict(row) for op in COMMON | CACHE},
                  "reference-712": {op: dict(row) for op in COMMON}}
        bench = {"host": 2225, "reference": BASELINE, "rounds": 5, "operations_per_batch": 16,
                 "batches_per_round": 512, "tables": tables, "comparison": compare_tables(tables)}
        verify_benchmark(bench, 2225)
        for change in ({"p95_rounds_ns": [4] * 4}, {"p50_ns": 3}, {"output_sha256": "3" * 64}):
            with patch.dict(tables["shared-712"]["subchunk-hit"], change), self.assertRaises(ValueError):
                verify_benchmark(bench, 2225)
        with patch.dict(bench["comparison"]["inventory-148"], {"p95_ratio": 2}), self.assertRaises(ValueError):
            verify_benchmark(bench, 2225)

    def test_registry_semantics_ignore_order_but_catch_aliases_and_flags(self):
        a = b"\x0fminecraft:stone\x01\x00\x00\x04\x0a\x00\x00"
        b = b"\x0eminecraft:dirt\x02\x00\x01\x04\x0a\x00\x00"
        ref = table(WireReader(b"\x02" + a + b), "registry")
        self.assertEqual(compare_table(ref, table(WireReader(b"\x02" + b + a), "registry"))["matched"], 2)
        changed = table(WireReader(b"\x02" + a + b[:-5] + b"\x00" + b[-4:]), "registry")
        self.assertEqual(compare_table(ref, changed)["different"], ["minecraft:dirt"])
        self.assertEqual(compare_table(ref, changed)["id_only"], 0)
        self.assertEqual(compare_table(ref, changed)["flag_or_version"], 1)
        reassigned = {k: (v[0] + 2, *v[1:]) for k, v in ref.items()}
        self.assertEqual(compare_table(ref, reassigned)["id_only"], 2)
        for invalid in (a + a, a + b.replace(b"\x02", b"\x01"), a + b[:-1], a + b + b"\0"):
            with self.assertRaises(ValueError):
                table(WireReader(b"\x02" + invalid), "registry")
        self.assertEqual(first_difference(b"prefix", b"prefer"), 4)
        self.assertEqual(first_difference(b"prefix", b"pre"), 3)
        self.assertEqual(first_difference(b"prefix", b"prefix"), "")

    def test_diagnostics_paths_are_limited_to_both_known_bds_locations(self):
        filename = "diagnostics_2026-12-28_12-08-54.mcstats"
        for folder in CAPTURE_ROOTS:
            self.assertEqual(capture_path(str(folder / filename)), folder / filename)
            for bad in (folder / ".." / filename, folder / "other.mcstats", self.root / filename):
                with self.assertRaisesRegex(ValueError, "diagnostic path"):
                    capture_path(str(bad))

    def test_tick_capture_is_scoped_and_cannot_rotate_existing_history(self):
        start = "12:00:00.000 INFO [Server] Diagnostics capture started\n"
        stop = "12:00:12.000 INFO [Server] Diagnostics capture stopped - saved to 'trial.mcstats'\n"
        self.assertEqual(parse_capture(start + stop), (12, "trial.mcstats"))
        with self.assertRaises(ValueError):
            parse_capture(start + start + stop)
        with self.assertRaises(ValueError):
            verify_retention({"diagnostics-capture-max-files": "5"})
        with self.assertRaises(ValueError):
            verify_retention({"diagnostics-capture-auto-start": "true", "diagnostics-capture-max-files": "1000"})

    def test_export_ledger_reconstructs_windows_source_and_rejects_gaps(self):
        digest = "a" * 64
        line = f"down,011-01.bin,{digest},pass,011-01.bin,{digest}\r\n"
        header = "direction,source,source_sha256,action,output,output_sha256\r\n"
        row = dict(step="1", direction="down", source="011-01.bin", source_sha256=digest,
                   action="pass", output="011-01.bin", output_sha256=digest)
        self.assertEqual(ledger_hash([row]), hashlib.sha256((header + line).encode()).hexdigest())
        for bad in ([row, row], [dict(row, step="2")]):
            with self.assertRaisesRegex(ValueError, "step"):
                ledger_hash(bad)

    def test_route_verdict_is_bound_to_the_probe_and_retail_binary(self):
        evidence = {"probe": "same", "network_settings": True, "start_game": True, "spawn": True}
        run = {"world": evidence, "observations": {"place": True}, "status": "passed", "missing_or_failed": []}
        device = {"protocol": 712, "status": "passed", "run": {"access": "probes"}}
        summary = route_summary(712, "same", [], [run], [device])
        self.assertEqual(summary["retail"], "passed")
        self.assertEqual(summary["online"], "blocked")
        self.assertEqual(summary["transaction"], "not-run")
        self.assertEqual(summary["interaction"], "passed")
        self.assertEqual(route_summary(2259, "same", [], [], [device])["retail"], "blocked")
        with self.assertRaisesRegex(ValueError, "different probe"):
            route_summary(712, "other", [], [run], [])
        denied = dict(evidence, spawn=False, start_game=False, disconnect_reason=53, case="trial-p924-world")
        control = dict(run, status="failed", missing_or_failed=["spawn"], world=denied)
        summary = route_summary(924, "other", [], [control], [])
        self.assertEqual(summary["raknet_probe"], "failed")
        self.assertEqual(summary["interaction"], "blocked")
        self.assertEqual(summary["scoreboard_hud"], "blocked")
        self.assertEqual(summary["rejected_controls"][0]["reason"], 53)
        blocked = dict(evidence, network_settings=False, start_game=False, spawn=False, status_before_settings=1,
                       settings_request_only=True)
        failure = {"status": "failed", "missing_or_failed": ["spawn"], "play": blocked, "return": None}
        summary = route_summary(2259, "same", [failure], [], [])
        self.assertEqual(summary["transaction"], "blocked")
        self.assertEqual(summary["resource_packs"], "blocked")
        self.assertEqual(summary["raknet_probe"], "failed")
        managed = {"files": {"mods/MagicStar/msrak.dll": "a" * 64}}
        summary = route_summary(2259, "same", [failure], [], [], managed)
        self.assertEqual(summary["raknet_probe"], "expected-rejection")
        self.assertEqual(summary["online"], "blocked")
        net_join = dict(evidence, probe="net", pack_exchange=True)
        alternate = {"reader": {"files": {"2259.exe": "net"}},
                     "trade_attempts": [{"status": "passed", "missing_or_failed": [], "observations": {"trade": True},
                                         "play": net_join, "return": net_join}], "world_attempts": []}
        summary = route_summary(2259, "same", [failure], [], [], managed, alternate)
        self.assertEqual(summary["raknet_probe"], "expected-rejection")
        self.assertEqual(summary["nethernet_probe"], "passed")
        self.assertEqual(summary["transaction"], "passed")
        self.assertEqual(summary["interaction"], "not-run")
        self.assertEqual(summary["online"], "blocked")
        with self.assertRaisesRegex(ValueError, "witnessed"):
            route_summary(2259, "same", [failure], [], [], None, alternate)
        with self.assertRaisesRegex(ValueError, "witnessed"):
            route_summary(2259, "same", [], [run], [], managed, alternate)
        old = {"files": {"plugins/MagicStar/MagicStar.dll": "a" * 64}}
        summary = route_summary(2259, "same", [], [run], [], old, alternate)
        self.assertEqual(summary["gameplay_transport"], "nethernet")
        self.assertEqual(summary["interaction"], "not-run")
        unavailable = {"reason": "no-signaling-listener"}
        summary = route_summary(2259, "same", [], [run], [], old, unavailable)
        self.assertEqual(summary["nethernet_probe"], "blocked")
        self.assertEqual(summary["gameplay_transport"], "raknet")
        self.assertEqual(summary["device_reason"], "no-signaling-listener")
        self.assertEqual(summary["online"], "blocked")
        with self.assertRaisesRegex(ValueError, "incompatible blocked"):
            route_summary(712, "same", [], [run], [], old, unavailable)
        denied_net = dict(alternate, trade_attempts=[dict(failure, play=dict(blocked, probe="net"))])
        summary = route_summary(2259, "same", [], [run], [], old, denied_net)
        self.assertEqual(summary["nethernet_probe"], "failed")
        self.assertEqual(summary["gameplay_transport"], "raknet")
        self.assertEqual(summary["interaction"], "passed")
        self.assertEqual(summary["transaction"], "not-run")
        for extra in ({"status_before_settings": 2}, {"settings_request_only": False}):
            other = dict(failure, play={**blocked, **extra})
            self.assertEqual(route_summary(2259, "same", [other], [], [], managed)["raknet_probe"], "failed")
        self.assertEqual(route_summary(2225, "same", [failure], [], [], managed)["raknet_probe"], "failed")
        with self.assertRaisesRegex(ValueError, "verdict"):
            route_summary(712, "same", [], [dict(run, missing_or_failed=["place"])], [])
        with self.assertRaisesRegex(ValueError, "missing gameplay"):
            route_summary(712, "same", [], [dict(run, observations={"place": False})], [])

    def test_retail_route_requires_client_protocol_and_matching_transport(self):
        run = self.root / "online"
        run.mkdir()
        (self.root / "retail-ui").mkdir()
        (self.root / "retail-ui/verified.png").write_bytes(b"private capture")
        log = b"protocol=2259 native_protocol=2225\nPlayer connected:\nPlayer Spawned:\nPlayer disconnected:\n"
        (run / "server.log").write_bytes(log)
        item = {"run": "online", "candidate": "trial", "access": "online", "build": "1.26.70.3",
                "revision": "test", "protocol": 2259, "screenshots": ["verified"], "observed": ["spawn"],
                "server_bytes": [0, len(log)]}
        receipt = {"access": "online", "server_bytes": len(log), "network": {"transport": "raknet"}}
        target = targets()["2660"]
        with patch("report.server_receipt", return_value=receipt):
            with self.assertRaisesRegex(ValueError, "authenticated NetherNet"):
                retail_observation(self.root, target, item)
            receipt["network"]["transport"] = "nethernet"
            self.assertEqual(retail_observation(self.root, target, item)["status"], "passed")
            with self.assertRaisesRegex(ValueError, "missing retail routing log"):
                retail_observation(self.root, target, dict(item, protocol=2225))
            with self.assertRaisesRegex(ValueError, "unexpected player traffic"):
                retail_observation(self.root, target, dict(item, failure="before-routing"))
            receipt["access"] = "probes"
            with self.assertRaisesRegex(ValueError, "authenticated NetherNet"):
                retail_observation(self.root, target, item)

    def test_server_list_control_cannot_turn_a_direct_failure_into_a_pass(self):
        failed = {"protocol": 712, "status": "failed", "run": {"access": "online", "port": 50832},
                  "server_bytes": [13, 13], "failure": "before-routing", "via": "direct", "control": None}
        control = dict(failed, status="passed", via="status-control", failure=None, server_bytes=[13, 42],
                       control={"log": "0" * 64, "port": 50840, "supplemented": 1})
        check_retail_path(failed)
        check_retail_path(control)
        summary = route_summary(712, "probe", [], [], [failed, control])
        self.assertEqual((summary["retail"], summary["online"], summary["device_reason"]),
                         ("failed", "failed", "before-routing"))
        self.assertEqual(route_summary(712, "probe", [], [], [control])["retail"], "blocked")
        for invalid in (dict(failed, status="passed"), dict(failed, failure=None), dict(control, via="direct"),
                        dict(control, control=None), dict(control, protocol=2259), dict(control, via="unknown")):
            with self.assertRaises(ValueError):
                check_retail_path(invalid)

    def test_nethernet_control_and_client_provenance_are_separate_from_online_admission(self):
        attempt = {"protocol": 2259, "status": "passed", "run": {"access": "online", "port": 50840},
                   "server_bytes": [1, 121], "failure": None, "via": "join-control",
                   "client_executable": {"distribution": "levilauncher", "signature": "HashMismatch",
                                         "sha256": "a" * 64},
                   "control": {"log": "b" * 64, "port": 50940}}
        check_retail_path(attempt)
        self.assertEqual(route_summary(2259, "probe", [], [], [attempt])["online"], "blocked")
        direct = dict(attempt, via="direct", control=None)
        check_retail_path(direct)
        self.assertEqual(route_summary(2259, "probe", [], [], [attempt, direct])["online"], "passed")
        for extra in ({"protocol": 712}, {"control": None}, {"via": "direct"},
                      {"control": {"log": "b" * 64, "port": 50840}}):
            with self.assertRaises(ValueError):
                check_retail_path({**attempt, **extra})
        for extra in ({"sha256": "short"}, {"signature": "unchecked"}, {"distribution": "unknown"}):
            with self.assertRaisesRegex(ValueError, "client provenance"):
                check_retail_path(dict(direct, client_executable={**direct["client_executable"], **extra}))

    def test_retail_candidate_needs_deployed_files_and_archive(self):
        files = {"mods/MagicStar/" + key: "a" * 64
                 for key in ("MagicStar.dll", "LegacyLogin.dll", "manifest.json", "msrak.dll")}
        files["mods/MagicStar/config/start-game.definitions"] = DIGEST
        files["mods/MagicStar/config/" + COMPONENTS] = COMPONENT_DIGEST
        server = {"archive_sha256": "b" * 64, "files": files}
        host = {"target": {"install": "mods"}, "source": "revision", "server": server}
        attempt = {"source": "revision", "run": server}
        self.assertTrue(same_candidate(host, attempt))
        for path in files:
            other = {**server, "files": {**files, path: "c" * 64}}
            self.assertFalse(same_candidate(host, dict(attempt, run=other)))
        self.assertFalse(same_candidate(host, dict(attempt, source="older")))
        self.assertFalse(same_candidate(host, dict(attempt, run=dict(server, archive_sha256="d" * 64))))
        reader = {"files": {"go.mod": "m", "go.sum": "s", "version.go": "v", "2259.exe": "raknet"}}
        alternate = {"files": dict(reader["files"], **{"2259.exe": "nethernet"})}
        run = dict(server, clean_exit=True, access="probes", port=50860,
                   network=network_settings(Access.PROBES, Transport.NETHERNET, 50860),
                   signaling=[{"LocalAddress": "127.0.0.1", "LocalPort": 50860}])
        proof = dict(attempt, run=run, reader=alternate)
        check_nethernet(host, proof, reader)
        online = dict(server, clean_exit=True, access="online", port=50860,
                      network=network_settings(Access.ONLINE, Transport.NETHERNET, 50860))
        missing = dict(attempt, reason="no-signaling-listener", run=online, query_log="d" * 64)
        check_nethernet(host, missing, reader)
        for extra in ({"query_log": "short"}, {"reader": reader}, {"run": run}, {"trade_attempts": []},
                      {"run": dict(online, clean_exit=False)}, {"source": "wrong"}):
            with self.assertRaises(ValueError):
                check_nethernet(host, {**missing, **extra}, reader)
        for wrong in ({"reader": reader}, {"run": dict(run, access="online")}, {"run": dict(run, signaling=[])},
                      {"reader": {"files": {**alternate["files"], "go.mod": "different"}}}):
            with self.assertRaises(ValueError):
                check_nethernet(host, {**proof, **wrong}, reader)

    def test_online_reconcile_requires_same_world_build_and_nonoverlapping_log(self):
        trade = {"protocol": 712, "build": "1.21.20.3", "status": "passed", "same_binary": True,
                 "run": {"run": "online", "access": "online"}, "server_bytes": [10, 20],
                 "observed": ["leatherworker-offers", "leather-12-to-6", "emerald-8-to-9", "trade-progress"]}
        rejoin = dict(trade, server_bytes=[20, 30],
                      observed=["reconnect", "leather-6", "emerald-9", "trade-progress-persisted"])
        host = {"target": {"loader": "26.51.9", "name": "2651"}, "routes": {"712": {"standalone": {}}},
                "retail_attempts": [trade, rejoin]}
        self.assertTrue(trade_lines([host])[-2].endswith("已核对 | 已核对 | 未确认 | 未确认 |"))
        for extra in ({"run": {"run": "other", "access": "online"}}, {"server_bytes": [19, 30]},
                      {"same_binary": False}, {"build": "other"}, {"via": "status-control"},
                      {"status": "failed"}, {"observed": ["reconnect"]}):
            host["retail_attempts"] = [trade, {**rejoin, **extra}]
            self.assertTrue(trade_lines([host])[-2].endswith("已核对 | 未确认 | 未确认 | 未确认 |"))
        client = {"sha256": "a" * 64}
        paid70, rejoin70 = [dict(s, protocol=2259, build="1.26.70.3", client_executable=client)
                            for s in (trade, rejoin)]
        host["retail_attempts"] = [trade, rejoin70]
        self.assertTrue(trade_lines([host])[-2].endswith("已核对 | 未确认 | 未确认 | 未确认 |"))
        host["retail_attempts"] = [paid70, rejoin70]
        self.assertTrue(trade_lines([host])[-2].endswith("未确认 | 未确认 | 已核对 | 已核对 |"))
        for extra in ({"client_executable": {"sha256": "b" * 64}}, {"via": "join-control"}):
            host["retail_attempts"] = [paid70, dict(rejoin70, **extra)]
            self.assertTrue(trade_lines([host])[-2].endswith("未确认 | 未确认 | 已核对 | 未确认 |"))

    def test_summary_separates_playable_probe_from_retail_entry(self):
        routes = {str(p): dict(client=p, online="blocked", nethernet_probe="not-run", transaction="passed",
                               interaction="passed", scoreboard_hud="passed", resource_packs="passed")
                  for p in CLIENTS}
        routes["2259"]["nethernet_probe"] = "blocked"
        routes["712"].update(online="retested", transaction="retested")
        host = {"target": {"loader": "26.20.7", "name": "2620", "image": "1.26.20.5"}, "routes": routes,
                "endurance": {"status": "not-run"}, "preflight": {"strict": "blocked"}}
        self.assertIn("24/24 | 受阻 | 712 | 未测 | 受阻", overview([host])[-2])
        routes["2259"].update(online="passed", nethernet_probe="passed", interaction="failed")
        host["endurance"] = {"status": "failed", "estimated_overlap_seconds": 330}
        self.assertIn("23/24 | 通过 | 712、2259 | 失败 | 受阻", overview([host])[-2])

    def test_archived_preflight_requires_actual_comparisons_and_matching_companions(self):
        profiles = targets()
        host = profiles["2660"]
        metadata = {"sha256": json.loads(PROJECT_PROFILE.read_bytes())["metadata_sha256"], "protocol": host.protocol}
        image = {"sha256": host.sha256.lower(), "machine": "0x8664", "authenticode": "Valid",
                 "publisher": "Microsoft Corporation", "product_version": host.image, "file_version": host.image}
        files = {"MagicStar/" + key: "a" * 64
                 for key in ("MagicStar.dll", "LegacyLogin.dll", "manifest.json", "msrak.dll")}
        server = {"archive_sha256": "b" * 64, "files": {"mods/" + k: v for k, v in files.items()}}
        server["files"].update({"mods/LeviLamina/LeviLamina.dll": "c" * 64, "bedrock_runtime_data": "d" * 64})
        rejected = [{"other": name, "error": "mismatch"} for name in profiles if name != host.name]
        audit = dict(strict="blocked", checks=[], loader=host.loader, protocol=host.protocol, image=image,
                     archive=server["archive_sha256"], files=files, loader_dll="c" * 64, runtime_data="d" * 64,
                     wrong_targets=rejected)
        check_preflight(profiles, host.name, audit, server)
        with self.assertRaisesRegex(ValueError, "verdict"):
            check_preflight(profiles, host.name, dict(audit, strict="manifests_match"), server)
        package = host.image.rsplit(".", 1)[0]
        manifests = {"bds": {"image_version": host.image, "version": package},
                     "loader": {"version": host.loader, "runtime_data": host.runtime, "bds_package": package},
                     "sdk_recipe": {"version": host.loader, "runtime_data": host.runtime},
                     "runtime_data": {"version": host.runtime}}
        strict = compare_declarations(image, metadata, manifests, host.protocol, None)
        self.assertEqual(strict["outcome"], "manifests_match")
        audit.update(strict=strict["outcome"], metadata=metadata, manifests=manifests, checks=strict["checks"])
        check_preflight(profiles, host.name, audit, server)
        for change in ({"checks": strict["checks"][:-1]}, {"wrong_targets": rejected[:-1]},
                       {"metadata": dict(metadata, sha256="0" * 64)}, {"strict": "blocked"},
                       {"files": {**files, "MagicStar/LegacyLogin.dll": "0" * 64}},
                       {"image": dict(image, file_version=None)}):
            with self.assertRaises(ValueError):
                check_preflight(profiles, host.name, {**audit, **change}, server)

    def test_report_fails_closed_on_a_missing_or_repeated_pair(self):
        hosts = {975, 1001, 2168, 2193, 2225}
        rows = [{"host": h, "client": c} for h in hosts for c in CLIENTS]
        self.assertEqual(tuple(VERSIONS), CLIENTS)
        self.assertEqual(len(reader_index(rows, hosts)), 120)
        for bad in [rows[1:], rows + rows[:1], rows[:-1] + rows[:1]]:
            with self.assertRaisesRegex(ValueError, "duplicate"):
                reader_index(bad, hosts)
        bad, ok = {"status": "failed"}, {"status": "passed"}
        self.assertEqual(outcome([]), "not-run")
        self.assertEqual(outcome([bad, ok]), "retested")
        self.assertEqual(outcome([ok, bad]), "failed")

    def test_rejects_live_world_and_ambiguous_settings(self):
        path = self.root / "server.properties"
        props = """server-ip=127.0.0.1
server-port=50851
server-udp-ports=127.0.0.1:50851:50851
enable-lan-visibility=false
online-mode=false
allow-list=false
allow-cheats=true
level-type=FLAT
transport=raknet
level-name=mslab-pinned
"""
        (self.root / "allowlist.json").write_text(json.dumps([{"name": "MSV040A712"}]))
        path.write_text(props)
        self.assertEqual(checked_port(self.root), 50851)
        with self.assertRaises(ValueError):
            checked_port(self.root, Access.ONLINE)
        path.write_text(props.replace("online-mode=false", "online-mode=true"))
        self.assertEqual(checked_port(self.root, Access.ONLINE), 50851)
        with self.assertRaises(ValueError):
            checked_port(self.root)
        online = World.__new__(World)
        online.access = Access.ONLINE
        with self.assertRaisesRegex(ValueError, "disabled"):
            online.client(self.root, 712, "soak", 40)
        for settings in (props + "online-mode=false\n", props.replace("127.0.0.1", "0.0.0.0"),
                         props.replace("mslab-pinned", "normal"), props.replace("allow-list=false", "allow-list=true")):
            path.write_text(settings)
            with self.assertRaises(ValueError):
                checked_port(self.root)

    def test_dual_world_requires_two_slots_and_separate_local_webrtc_port(self):
        props = network_settings(Access.PROBES, Transport.DUAL, 50832)
        self.assertEqual(props["transport"], "nethernet")
        self.assertEqual(props["server-udp-ports"], "127.0.0.1:50842:50842")
        self.assertEqual(props["max-players"], "2")
        self.assertEqual(props["allow-list"], "false")
        self.assertEqual(network_settings(Access.ONLINE, Transport.DUAL, 50832)["allow-list"], "true")
        with self.assertRaises(ValueError):
            network_settings(Access.PROBES, Transport.DUAL, 65530)
        with self.assertRaisesRegex(ValueError, "one transport"):
            render(712, self.root, Transport.DUAL)

    def test_dual_world_needs_a_named_pong_on_the_client_port(self):
        header = b"\x1c" + bytes(8) + (1234).to_bytes(8, "big") + OFFLINE_MAGIC
        body = b"MCPE;MS;1001;1.26.32;0;2;1234;flat;Survival;1;50834;50834;"
        packet = lambda b: header + len(b).to_bytes(2, "big") + b
        self.assertEqual(managed_announcement(packet(body), 1001, 50834)["port"], 50834)
        full = packet(body.replace(b";0;2;", b";0;32;"))
        self.assertEqual(managed_announcement(full, 1001, 50834, 32)["port"], 50834)
        with self.assertRaises(ValueError):
            managed_announcement(full, 1001, 50834, 8)
        for bad in (b"", body.replace(b"MS", b""), body.replace(b"50834", b"50832"),
                    body.replace(b"1234", b"2345"), body.replace(b"1001", b"2225")):
            with self.assertRaises(ValueError):
                managed_announcement(packet(bad), 1001, 50834)

    def test_supplemental_raknet_text_needs_network_byte_count_and_matching_server(self):
        header = b"\x1c" + bytes(8) + (1234).to_bytes(8, "big") + OFFLINE_MAGIC
        text = "MCPE;测试;1001;1.26.32;0;6;1234;flat;Survival;1;50832;50833;".encode()
        packet = header + len(text).to_bytes(2, "big") + text
        self.assertEqual(pong_receipt(packet, 1001, 50832)["text_bytes"], len(text))
        branded = text + b"LeviLamina;"
        branded_packet = header + len(branded).to_bytes(2, "big") + branded
        sample = pong_receipt(branded_packet, 1001, 50832)
        self.assertEqual(sample["text_bytes"], len(branded))
        run = dict(announcement=sample, raknet_status_added=True, port=50832, network={"transport": "raknet"})
        verify_announcement(run, 1001)
        for change in ({"port": 19132}, {"announcement": None}, {"raknet_status_added": False},
                       {"announcement": dict(sample, text_bytes=1)}, {"network": {"transport": "nethernet"}}):
            with self.assertRaisesRegex(ValueError, "announcement"):
                verify_announcement({**run, **change}, 1001)
        for invalid in (header, header + text, header + len(text).to_bytes(2, "little") + text,
                        branded_packet.replace(b"LeviLamina", b"extra-data"), packet.replace(b"50833", b"50834"),
                        packet.replace(b"1234", b"1235"), packet.replace(b"50832", b"50840"),
                        packet.replace(b"1001", b"2168"), packet[:-1], packet + b"x"):
            with self.assertRaises(ValueError):
                pong_receipt(invalid, 1001, 50832)

    def test_reverse_listener_matches_actual_port_and_config(self):
        from build_backend import targets as build_targets
        profiles = build_targets()
        target = profiles["2620"]
        for configured, actual in [(0, 50820), (0, 50822), (50920, 50920)]:
            log = f"MagicStar NN2620 loopback TCP={actual}"
            socket = {"LocalPort": actual, "LocalAddress": "127.0.0.1"}
            for name in ("121132", "2610", "2620"):
                label = log.replace("2620", name)
                self.assertEqual(reverse_join_port(profiles[name], 50820, configured, label, [socket]), actual)
                with self.assertRaises(ValueError):
                    reverse_join_port(profiles[name], 50820, configured, label + "\n" + log, [socket])
                if name != "2620":
                    with self.assertRaises(ValueError):
                        reverse_join_port(profiles[name], 50820, configured, log, [socket])
            for bad in ([], [socket, socket], [dict(socket, LocalAddress="0.0.0.0")],
                        [dict(socket, LocalPort=actual + 1)]):
                with self.assertRaises(ValueError):
                    reverse_join_port(target, 50820, configured, log, bad)
            with self.assertRaises(ValueError):
                reverse_join_port(target, 50820, actual + 2, log, [socket])

    def test_explicit_nethernet_requires_private_signaling_and_a_single_player(self):
        path = self.root / "server.properties"
        props = """server-ip=127.0.0.1
server-port=50860
server-udp-ports=127.0.0.1:50860:50860
enable-lan-visibility=false
online-mode=false
allow-list=false
max-players=1
allow-cheats=true
level-type=FLAT
transport=nethernet
level-name=mslab-nether
"""
        allowed = self.root / "allowlist.json"
        allowed.write_text(json.dumps([{"name": "MSV040A2259"}]))
        path.write_text(props)
        with self.assertRaises(ValueError):
            checked_port(self.root)
        self.assertEqual(checked_port(self.root, Access.PROBES, Transport.NETHERNET), 50860)
        for settings in (props.replace("players=1", "players=2"), props.replace("127.0.0.1", "0.0.0.0"),
                         props.replace("visibility=false", "visibility=true")):
            path.write_text(settings)
            with self.assertRaises(ValueError):
                checked_port(self.root, Access.PROBES, Transport.NETHERNET)
        path.write_text(props.replace("online-mode=false", "online-mode=true").replace("allow-list=false", "allow-list=true"))
        with self.assertRaises(ValueError):
            checked_port(self.root, Access.ONLINE, Transport.NETHERNET)
        allowed.write_text(json.dumps([{"name": "TestPlayer", "ignoresPlayerLimit": False}]))
        self.assertEqual(checked_port(self.root, Access.ONLINE, Transport.NETHERNET), 50860)
        endpoint = {"LocalPort": 50860, "LocalAddress": "127.0.0.1"}
        verify_signaling([endpoint], 50860)
        front = dict(endpoint, LocalPort=50960)
        verify_signaling([endpoint, front], 50860, 50960)
        for sockets, port in (([endpoint], 50960), ([front], 50960), ([endpoint], 50860),
                              ([endpoint, dict(front, LocalAddress="0.0.0.0")], 50960),
                              ([endpoint, front], 0), ([endpoint, front], 80), ([endpoint], False),
                              ([endpoint], 0.0), ([endpoint], None), ([endpoint], "")):
            with self.assertRaises(ValueError):
                verify_signaling(sockets, 50860, port)
        for endpoints in ([], [dict(endpoint, LocalPort=19132)], [endpoint, dict(endpoint, LocalAddress="::")],
                          [dict(endpoint, LocalAddress="0.0.0.0")]):
            with self.assertRaises(ValueError):
                verify_signaling(endpoints, 50860)

    def test_generated_clients_keep_wire_boundaries(self):
        (self.root / "main.go").write_text("")
        self.assertEqual(len(set(CLIENTS)), 24)
        for version in CLIENTS:
            code = render(version, self.root)
            self.assertNotIn("PROBE_", code)
            self.assertEqual("DeviceOS:protocol.DeviceWin10," in code, version == 712)
            self.assertEqual("s.Container.ContainerID" in code, version > 686)
            self.assertEqual("ci.Container.ContainerID" in code, version > 712)
            self.assertEqual("NumberOfCrafts:" in code, version > 686)
            self.assertEqual("range v.ShapedRecipes" in code, version >= 2168)
            self.assertEqual("ClientMovementPredictionSync" in code, version == 2259)
            self.assertIn('d.DialContext(ctx,"raknet",addr)', code)
        alternate = render(2259, self.root, Transport.NETHERNET)
        self.assertNotIn("PROBE_", alternate)
        self.assertIn('d.DialContext(ctx,"nethernet-loop","http://"+addr)', alternate)
        self.assertIn("se.SetRemoteIPFilter(local)", alternate)
        self.assertIn("se.SetIPFilter(local)", alternate)
        self.assertIn("ClientMovementPredictionSync", alternate)
        self.assertIn('host != "127.0.0.1"', alternate)
        with self.assertRaises(ValueError):
            render(712, self.root, Transport.NETHERNET)


if __name__ == "__main__":
    unittest.main()
