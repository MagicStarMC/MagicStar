import hashlib
import json
from pathlib import Path
import subprocess
import sys
from tempfile import TemporaryDirectory
import unittest


TOOL = Path(__file__).resolve().parents[1] / "tools" / "check_mixed_session.py"
TICK_ARCHIVE = "level-tick.mcstats"
BLOCK_ENV = "MAGICSTAR_MIXED_BLOCK_OBSERVATION"
BLOCK_POSITION = (-4, 64, 6)


def rehearsal(first=2168, second=2193):
    # Identical display names and timestamps make accidental matching visible.
    server = "11:00:00.000 IFO [Server] "
    plugin = "11:00:00.000 IFO [MagicStar] MagicStar "
    settings = {"allow-list": "true", "online-mode": "true", "transport": "raknet",
                "max-players": "2", "server-port": "50648", "server-portv6": "50649",
                "level-name": "live-two-clients"}

    def join(seq, protocol, xuid, pfid):
        return [
            plugin + f"ingress status=bind sequence={seq} protocol={protocol} transport=0",
            plugin + f"latest_login stage=native_forward sequence={seq} protocol={protocol} native_protocol=2225",
            server + f"Player connected: Fixture, xuid: {xuid}",
            server + f"Player Spawned: Fixture xuid: {xuid}, pfid: {pfid}",
        ]

    def exchange(seq, protocol):
        inventory = plugin + "inventory_observation stage="
        return [inventory + f"request_forwarded protocol={protocol} sequence={seq} packet_id=147 request_id=-1 index=0 count=1",
                inventory + f"response_submitted protocol={protocol} sequence={seq} request_id=-1 status=0 index=0 count=1"]

    lines = [
        server + "Session ID: 12345678-1234-1234-1234-123456789012",
        server + "Contents of server.properties: " + json.dumps(settings),
        server + "Server started in (4.1s)! For help, type \"help\" or \"?\"",
        *join(1, first, 11111, "ABC1"), *exchange(1, first),
        *join(2, second, 22222, "DEF2"), server + "There are 2/2 players online:",
        server + "Player disconnected: Fixture, xuid: 11111, pfid: ABC1",
        *exchange(2, second), server + "Player disconnected: Fixture, xuid: 22222, pfid: DEF2",
        server + "Stopping server...", "Quit correctly",
    ]
    receipt = dict(success=True, onlineMode=True, ready=True, normalStopLogged=True, baseFilesRestored=True,
                   portsReleased=True, otherEndpointsEqual=True, exitCode=0, maxPlayers=2,
                   ports=[50648, 50649], allowlistEntries=2, nativeConnections=2, nativeSpawns=2,
                   nativeDisconnects=2, nativeLoginHandoffs=[{"sequence": 1, "protocol": first},
                                                            {"sequence": 2, "protocol": second}])
    return lines, receipt


def tick_archive(samples=(1000, 3000)):
    header = {"encoding": "utf8"}
    frame = {"tick": 1, "stats": [{"name": "server_tick_timings", "children": [
        {"name": "level_tick", "values": samples},
    ]}]}
    return (json.dumps(header) + "\n" + json.dumps(frame) + "\n").encode("utf-8")


def tick_rehearsal(run, archive, *, order=("list", "start", "stop", "leave"), max_players=2):
    lines, receipt = rehearsal()
    lines[1] = lines[1].replace('"max-players": "2"', f'"max-players": "{max_players}"')
    source = (Path.home() / 'AppData/Roaming/Minecraft Bedrock Server/logs/diagnostics'
              / 'diagnostics_2026-11-25_11-00-01.mcstats')
    markers = {
        "list": lines[13].replace("2/2", f"2/{max_players}"),
        "start": "11:00:01.123 IFO [Server] Diagnostics capture started  ",
        "stop": f"11:00:13.123 IFO [Server] Diagnostics capture stopped - saved to '{source}'  ",
        "close": "11:00:12.000 IFO [MagicStar] MagicStar ingress status=close sequence=1",
        "leave": lines[14],
    }
    lines[13:15] = [markers[event] for event in order]
    # This prefix distinguishes UTF-8 byte offsets from decoded character positions.
    log = ("\u6d4b\u8bd5\r\n" + "\r\n".join(lines) + "\r\n").encode("utf-8")
    offsets = {event: log.index((markers[event] + "\r\n").encode("utf-8")) for event in order}
    receipt.update(maxPlayers=max_players, listLogByteOffset=offsets.get("list", offsets["start"]))
    receipt["tickCapture"] = dict(startLogByteOffset=offsets["start"], stopLogByteOffset=offsets["stop"],
                                  sourceFile=source.name, sha256=hashlib.sha256(archive).hexdigest())
    return log, receipt


def write_rehearsal(run, log, receipt):
    run.mkdir(exist_ok=True)
    receipt.setdefault("run", str(run))
    (run / "server-receipt.json").write_text(json.dumps(receipt), encoding="utf-8")
    (run / "live.log").write_bytes(log)


def block_submission(position=BLOCK_POSITION, *, broadcast=1, sequences=(1, 2), runtimes=(0, 117),
                     flags=3, layer=0):
    x, y, z = position
    seq2168, seq2193 = sequences
    rt2168, rt2193 = runtimes
    return ("11:00:00.000 IFO [MagicStar] MagicStar mixed_block stage=submitted "
            f"broadcast_id={broadcast} packet_id=21 x={x} y={y} z={z} flags={flags} layer={layer} "
            f"sequence2168={seq2168} runtime2168={rt2168} sequence2193={seq2193} runtime2193={rt2193}")


def dual_rehearsal(rak=898, nether=2259, nether_first=False):
    first, second = (nether, rak) if nether_first else (rak, nether)
    lines, receipt = rehearsal(first, second)
    rak_seq, nether_seq = (2, 1) if nether_first else (1, 2)
    nether_bind = 3 if nether_first else 9
    lines[nether_bind] = lines[nether_bind].replace("transport=0", "transport=3")
    if nether_first:
        lines[1] = lines[1].replace('"transport": "raknet"', '"transport": "nethernet"')
    lines.insert(14, "11:00:00.000 IFO [MagicStar] MagicStar mixed_players tick=120 "
                 f"raknet_sequence={rak_seq} raknet_protocol={rak} "
                 f"nethernet_sequence={nether_seq} nethernet_protocol={nether}")
    lines = [line for line in lines if "inventory_observation" not in line and
             not ("stage=native_forward" in line and " protocol=2225 " in line)]
    receipt["nativeLoginHandoffs"] = [h for h in receipt["nativeLoginHandoffs"] if h["protocol"] != 2225]
    return lines, receipt


class MixedSessionTest(unittest.TestCase):
    def check(self, lines, receipt, verified=False):
        with TemporaryDirectory() as directory:
            run = Path(directory) / "two-clients"
            write_rehearsal(run, "\r\n".join(lines).encode("utf-8"), receipt)
            self.check_run(run, verified)

    def check_run(self, run, verified, *options):
        process = subprocess.run([sys.executable, "-B", str(TOOL), str(run), *options], capture_output=True, text=True)
        self.assertEqual(process.stderr, "")
        self.assertEqual(process.returncode, 0 if verified else 1, process.stdout)
        report = json.loads(process.stdout)
        self.assertEqual(report["status"], "verified" if verified else "unverified")
        for sensitive in ("Fixture", "11111", "22222", "ABC1", "DEF2"):
            self.assertNotIn(sensitive, process.stdout)
        return report

    def check_block(self, lines, receipt, verified=False, position=BLOCK_POSITION):
        with TemporaryDirectory() as directory:
            run = Path(directory) / "two-clients"
            write_rehearsal(run, "\r\n".join(lines).encode("utf-8"), receipt)
            return self.check_run(run, verified, "--block", *map(str, position))

    def test_either_join_order(self):
        for first, second in ((2168, 2193), (2193, 2168)):
            with self.subTest(first=first):
                self.check(*rehearsal(first, second), verified=True)

    def test_dual_transport_join_orders(self):
        protocols = (685, 686, 712, 729, 748, 766, 776, 786, 800, 818, 819, 827, 844,
                     859, 860, 898, 924, 944, 975, 1001, 2168, 2193, 2225)
        for rak, nether in ((r, n) for r in protocols for n in (2225, 2259)):
            for reverse in (False, True):
                with self.subTest(rak=rak, nether=nether, reverse=reverse), TemporaryDirectory() as directory:
                    lines, receipt = dual_rehearsal(rak, nether, reverse)
                    run = Path(directory) / "two-clients"
                    write_rehearsal(run, "\n".join(lines).encode(), receipt)
                    report = self.check_run(run, True, "--dual-transport")
                    self.assertEqual((report["raknet"], report["nethernet"]), (rak, nether))
                    self.assertEqual(report["scope"], "same_level_initialized_transport_pair")

    def test_bedrock_encryption_is_scoped_to_one_join(self):
        for scenario in ("valid", "wrong_lane", "duplicate", "late"):
            with self.subTest(scenario=scenario), TemporaryDirectory() as directory:
                lines, receipt = dual_rehearsal(898, 2259)
                sample = ("11:00:00.000 IFO [MagicStar] MagicStar world_encryption "
                          "sequence=1 protocol=898 transport=0 bedrock=active")
                spawn = next(i for i, line in enumerate(lines) if "Player Spawned" in line)
                if scenario == "wrong_lane":
                    sample = sample.replace("transport=0", "transport=3")
                lines.insert(spawn + int(scenario == "late"), sample)
                if scenario == "duplicate":
                    lines.insert(spawn, sample)
                run = Path(directory) / "two-clients"
                write_rehearsal(run, "\n".join(lines).encode(), receipt)
                report = self.check_run(run, scenario == "valid", "--dual-transport")
                if scenario == "valid":
                    self.assertEqual(report["bedrock_encryption_in_join_order"], ["active", "unobserved"])

    def test_both_connections_require_active_encryption(self):
        for state in ("active", "absent", "inactive", "missing", "early"):
            with self.subTest(state=state), TemporaryDirectory() as directory:
                lines, receipt = dual_rehearsal()
                first, second = [i for i, line in enumerate(lines) if "Player Spawned" in line]
                prefix = "11:00:00.000 IFO [MagicStar] MagicStar world_encryption "
                if state != "missing":
                    observed = "active" if state == "early" else state
                    lines.insert(second - int(state == "early"), prefix +
                                 f"sequence=2 protocol=2259 transport=3 bedrock={observed}")
                lines.insert(first, prefix + "sequence=1 protocol=898 transport=0 bedrock=active")
                run = Path(directory) / "two-clients"
                write_rehearsal(run, "\n".join(lines).encode(), receipt)
                self.check_run(run, state == "active", "--dual-transport", "--require-bedrock-encryption")
                if state == "active":
                    self.check_run(run, False, "--require-bedrock-encryption")

    def test_second_player_leaves_first(self):
        for scenario in ("valid", "duplicate", "late_sample"):
            with self.subTest(scenario=scenario), TemporaryDirectory() as directory:
                lines, receipt = dual_rehearsal(898, 2259)
                a, b = [i for i, line in enumerate(lines) if "Player disconnected" in line]
                lines[a], lines[b] = lines[b], lines[a]
                if scenario == "duplicate":
                    lines[b] = lines[a]
                if scenario == "late_sample":
                    sample = next(i for i, line in enumerate(lines) if "mixed_players" in line)
                    lines.insert(a, lines.pop(sample))
                run = Path(directory) / "two-clients"
                write_rehearsal(run, "\n".join(lines).encode(), receipt)
                self.check_run(run, scenario == "valid", "--dual-transport")

    def test_same_transport_witnesses(self):
        for a, b, lane, valid in ((685, 2193, 0, True), (2168, 2168, 0, True), (2225, 2259, 3, True),
                                  (2259, 2193, 0, False), (685, 2259, 3, False)):
            with self.subTest(a=a, b=b), TemporaryDirectory() as directory:
                lines, receipt = dual_rehearsal(a, b)
                lines = [line.replace("transport=3", f"transport={lane}").replace("transport=0", f"transport={lane}")
                         for line in lines]
                i = next(i for i, line in enumerate(lines) if "mixed_players" in line)
                lines[i] = (f"11:00:00.000 IFO [MagicStar] MagicStar same_transport_players tick=120 transport={lane} "
                            f"first_sequence=1 first_protocol={a} second_sequence=2 second_protocol={b}")
                run = Path(directory) / "two-clients"
                write_rehearsal(run, "\n".join(lines).encode(), receipt)
                self.check_run(run, valid, "--same-transport")
                self.check_run(run, False, "--dual-transport")

    def test_dual_transport_requires_same_live_generations(self):
        for case in ("missing", "sequential", "wrong_peer", "wrong_protocol", "one_lane", "stale",
                     "repeat_tick", "no_list", "unconfirmed", "offline", "same_account", "two_runs",
                     "unqualified", "swapped_transports", "old_rehearsal"):
            with self.subTest(case=case), TemporaryDirectory() as directory:
                lines, receipt = dual_rehearsal()
                i = next(i for i, line in enumerate(lines) if "mixed_players" in line)
                if case == "missing":
                    lines.pop(i)
                elif case == "sequential":
                    lines.insert(i + 1, lines.pop(i))
                elif case == "wrong_peer":
                    lines[i] = lines[i].replace("nethernet_sequence=2", "nethernet_sequence=1")
                elif case == "wrong_protocol":
                    lines[i] = lines[i].replace("raknet_protocol=898", "raknet_protocol=819")
                elif case == "one_lane":
                    lines = [line.replace("transport=3", "transport=0") for line in lines]
                elif case == "stale":
                    lines.insert(i, "11:00:00.000 IFO [MagicStar] MagicStar ingress status=close sequence=1")
                elif case == "repeat_tick":
                    lines.insert(i, lines[i])
                elif case == "no_list":
                    lines.pop(i - 1)
                elif case == "unconfirmed":
                    receipt["nativeLoginHandoffs"] = []
                elif case == "offline":
                    lines[1] = lines[1].replace('"online-mode": "true"', '"online-mode": "false"')
                elif case == "same_account":
                    lines = [line.replace("22222", "11111") for line in lines]
                elif case == "two_runs":
                    lines *= 2
                elif case == "unqualified":
                    lines, receipt = dual_rehearsal(2167, 2259)
                elif case == "swapped_transports":
                    lines, receipt = dual_rehearsal(2259, 2193)
                elif case == "old_rehearsal":
                    lines, receipt = rehearsal()
                run = Path(directory) / "two-clients"
                write_rehearsal(run, "\n".join(lines).encode(), receipt)
                self.check_run(run, False, "--dual-transport")

    def test_failed_launcher_receipt(self):
        for fields in ({"success": False}, {"error": "unexpected exit"},
                       {"finalVerificationError": "endpoint check failed"}):
            with self.subTest(fields=fields):
                lines, receipt = rehearsal()
                receipt.update(fields)
                self.check(lines, receipt)

    def test_incomplete_or_ambiguous_records(self):
        for scenario in ("sequential", "reconnect", "duplicate_run", "same_xuid", "same_pfid",
                         "reused_seq", "missing_exchange", "wrong_response", "wrong_handoff",
                         "stale_close", "stale_request", "missing_list", "early_list", "no_stop",
                         "offline", "wrong_receipt_path", "wrong_world", "single_account"):
            lines, receipt = rehearsal()
            with self.subTest(scenario=scenario):
                if scenario == "sequential":
                    lines.insert(9, lines.pop(14))
                elif scenario == "reconnect":
                    lines[15:15] = lines[3:7]
                elif scenario == "duplicate_run":
                    lines *= 2
                elif scenario in ("same_xuid", "same_pfid", "reused_seq"):
                    old, new = {"same_xuid": ("22222", "11111"), "same_pfid": ("DEF2", "abc1"),
                                "reused_seq": ("sequence=2", "sequence=1")}[scenario]
                    lines = [line.replace(old, new) for line in lines]
                elif scenario == "missing_exchange":
                    del lines[7:9]
                elif scenario == "wrong_response":
                    lines[16] = lines[16].replace("request_id=-1", "request_id=-3")
                elif scenario == "wrong_handoff":
                    lines[10] = lines[10].replace("protocol=2193", "protocol=2168")
                elif scenario == "stale_close":
                    lines.insert(13, "11:00:00.000 IFO [MagicStar] MagicStar ingress status=close sequence=1")
                elif scenario == "stale_request":
                    lines.insert(15, lines[7])
                elif scenario == "missing_list":
                    del lines[13]
                elif scenario == "early_list":
                    lines.insert(6, lines.pop(13))
                elif scenario == "no_stop":
                    lines.pop()
                elif scenario == "offline":
                    lines[1] = lines[1].replace('"online-mode": "true"', '"online-mode": "false"')
                elif scenario == "wrong_receipt_path":
                    receipt["run"] = "another-run"
                elif scenario == "wrong_world":
                    lines[1] = lines[1].replace("live-two-clients", "live-another-run")
                elif scenario == "single_account":
                    receipt["allowlistEntries"] = 1
                self.check(lines, receipt)

    def test_tick_capture_inside_two_online_window(self):
        with TemporaryDirectory() as directory:
            run = Path(directory) / "two-clients"
            archive = tick_archive()
            log, receipt = tick_rehearsal(run, archive)
            write_rehearsal(run, log, receipt)
            (run / TICK_ARCHIVE).write_bytes(archive)

            report = self.check_run(run, True, "--tick")
            self.assertEqual(report["scope"], "simultaneous_authenticated_native_level_tick")
            self.assertEqual(report["captureWallSeconds"], 12.0)
            self.assertEqual(report["captureSha256"], hashlib.sha256(archive).hexdigest())
            self.assertEqual(report["levelTick"], {
                "samples": 2, "medianMs": 2.0, "meanMs": 2.0, "p95Ms": 3.0, "maxMs": 3.0,
            })

    def test_tick_capture_must_stay_inside_list_and_first_departure(self):
        for order in (("start", "stop", "leave"), ("start", "list", "stop", "leave"),
                      ("list", "start", "leave", "stop"), ("list", "start", "close", "stop", "leave")):
            with self.subTest(order=order), TemporaryDirectory() as directory:
                run = Path(directory) / "two-clients"
                archive = tick_archive()
                log, receipt = tick_rehearsal(run, archive, order=order)
                write_rehearsal(run, log, receipt)
                (run / TICK_ARCHIVE).write_bytes(archive)
                self.check_run(run, False, "--tick")

    def test_tick_capture_offsets_bind_exact_log_lines(self):
        for scenario in ("missing_list_offset", "wrong_list_offset", "mid_utf8", "after_stop_line"):
            with self.subTest(scenario=scenario), TemporaryDirectory() as directory:
                run = Path(directory) / "two-clients"
                archive = tick_archive()
                log, receipt = tick_rehearsal(run, archive)
                capture = receipt["tickCapture"]
                if scenario == "missing_list_offset":
                    del receipt["listLogByteOffset"]
                elif scenario == "wrong_list_offset":
                    receipt["listLogByteOffset"] = log.index(b"11:00:00.000 IFO [Server] Player Spawned:")
                elif scenario == "mid_utf8":
                    capture["startLogByteOffset"] = 1
                elif scenario == "after_stop_line":
                    capture["stopLogByteOffset"] = log.index(b"\r\n", capture["stopLogByteOffset"]) + 2
                write_rehearsal(run, log, receipt)
                (run / TICK_ARCHIVE).write_bytes(archive)
                self.check_run(run, False, "--tick")

    def test_tick_capture_rejects_invalid_archive_evidence(self):
        for scenario in ("empty_archive", "wrong_digest", "wrong_source", "source_path",
                         "empty_samples", "negative_sample", "boolean_sample"):
            with self.subTest(scenario=scenario), TemporaryDirectory() as directory:
                run = Path(directory) / "two-clients"
                samples = {"empty_samples": (), "negative_sample": (1000, -1),
                           "boolean_sample": (1000, True)}.get(scenario, (1000, 3000))
                archive = b"" if scenario == "empty_archive" else tick_archive(samples)
                log, receipt = tick_rehearsal(run, archive)
                capture = receipt["tickCapture"]
                if scenario == "wrong_digest":
                    capture["sha256"] = "0" * 64
                elif scenario == "wrong_source":
                    capture["sourceFile"] = "unrelated.mcstats"
                elif scenario == "source_path":
                    capture["sourceFile"] = "diagnostics/capture.mcstats"
                write_rehearsal(run, log, receipt)
                (run / TICK_ARCHIVE).write_bytes(archive)
                self.check_run(run, False, "--tick")

    def test_legacy_two_of_three_is_still_verified(self):
        with TemporaryDirectory() as directory:
            run = Path(directory) / "two-clients"
            archive = tick_archive()
            log, receipt = tick_rehearsal(run, archive, max_players=3)
            write_rehearsal(run, log, receipt)
            (run / TICK_ARCHIVE).write_bytes(archive)

            report = self.check_run(run, True)
            self.assertEqual(report["scope"], "simultaneous_authenticated_native_spawns")
            self.check_run(run, False, "--tick")

    def test_block_selects_first_matching_submission_in_either_join_order(self):
        for first, second, sequences in ((2168, 2193, (1, 2)), (2193, 2168, (2, 1))):
            with self.subTest(first=first):
                lines, receipt = rehearsal(first, second)
                receipt["environment"] = {BLOCK_ENV: "isolated"}
                lines.insert(13, block_submission(sequences=sequences))
                lines[15:15] = [
                    block_submission((0, 0, 0), broadcast=2, sequences=sequences),
                    block_submission(broadcast=3, sequences=sequences),
                    block_submission(broadcast=4, sequences=sequences, runtimes=(9, 121)),
                ]
                self.assertEqual(self.check_block(lines, receipt, verified=True), {
                    "status": "verified", "scope": "simultaneous_authenticated_update_block_submissions",
                    "position": list(BLOCK_POSITION), "runtime_ids": {"2168": 0, "2193": 117},
                    "broadcast_id": 3, "log_line": 17,
                })

    def test_block_requires_its_own_evidence_and_complete_two_slot_receipt(self):
        for scenario in ("wrong_position", "wrong_logger", "pre_list", "after_close", "after_leave", "missing_env",
                         "wrong_env", "invalid_env", "stale_sequence", "swapped_sequences", "forged_handoff",
                         "no_singleton_exchange", "no_stop", "three_slots", "three_allowlist_entries"):
            with self.subTest(scenario=scenario):
                lines, receipt = rehearsal()
                receipt["environment"] = {BLOCK_ENV: "isolated"}
                submission = block_submission()
                position = BLOCK_POSITION
                if scenario == "wrong_position":
                    position = (0, 0, 0)
                elif scenario == "wrong_logger":
                    submission = submission.replace("[MagicStar]", "[Server]")
                elif scenario == "missing_env":
                    del receipt["environment"]
                elif scenario == "wrong_env":
                    receipt["environment"][BLOCK_ENV] = "true"
                elif scenario == "invalid_env":
                    receipt["environment"] = [BLOCK_ENV, "isolated"]
                elif scenario == "stale_sequence":
                    submission = block_submission(sequences=(1, 3))
                elif scenario == "swapped_sequences":
                    submission = block_submission(sequences=(2, 1))
                elif scenario == "forged_handoff":
                    receipt["nativeLoginHandoffs"][0]["sequence"] = 3
                elif scenario == "three_slots":
                    receipt["maxPlayers"] = 3
                    lines[1] = lines[1].replace('"max-players": "2"', '"max-players": "3"')
                    lines[13] = lines[13].replace("2/2", "2/3")
                elif scenario == "three_allowlist_entries":
                    receipt["allowlistEntries"] = 3
                if scenario == "after_close":
                    lines.insert(14, "11:00:00.000 IFO [MagicStar] MagicStar ingress status=close sequence=1")
                insertion = {"pre_list": 13, "after_leave": 15, "after_close": 15}.get(scenario, 14)
                lines.insert(insertion, submission)
                if scenario == "no_singleton_exchange":
                    del lines[7:9]
                if scenario == "no_stop":
                    lines.pop()
                self.check_block(lines, receipt, position=position)

    def test_block_rejects_reused_ids_and_malformed_records_even_after_a_match(self):
        for invalid in (
            block_submission(runtimes=(1, 117)),
            block_submission(broadcast=0),
            block_submission(broadcast=257),
            block_submission((2**31, 64, 6), broadcast=2),
            block_submission((-(2**31) - 1, 64, 6), broadcast=2),
            block_submission(broadcast=2, flags=-1),
            block_submission(broadcast=2, layer=2**32),
            block_submission(broadcast=2, sequences=(0, 2)),
            block_submission(broadcast=2, sequences=(2, 2)),
            block_submission(broadcast=2, sequences=(1, 2**64)),
            block_submission(broadcast=2, runtimes=(2**32, 117)),
            block_submission(broadcast=2).replace("packet_id=21", "packet_id=22"),
            block_submission(broadcast=2).partition(" sequence2193")[0],
            block_submission(broadcast=2).replace("stage=submitted", "stage=failed"),
        ):
            with self.subTest(invalid=invalid):
                lines, receipt = rehearsal()
                receipt["environment"] = {BLOCK_ENV: "isolated"}
                lines[14:14] = [block_submission(), invalid]
                self.check_block(lines, receipt)

    def test_block_accepts_numeric_boundaries(self):
        lines, receipt = rehearsal()
        receipt["environment"] = {BLOCK_ENV: "isolated"}
        position = (-(2**31), 2**31 - 1, 0)
        highest_sequence = 2**64 - 1
        highest_uint32 = 2**32 - 1
        lines = [line.replace("sequence=2 ", f"sequence={highest_sequence} ") for line in lines]
        receipt["nativeLoginHandoffs"][1]["sequence"] = highest_sequence
        lines.insert(14, block_submission(position, broadcast=256, sequences=(1, highest_sequence),
                                          runtimes=(highest_uint32, 0), flags=highest_uint32, layer=highest_uint32))
        self.check_block(lines, receipt, verified=True, position=position)
        self.check_block(lines, receipt, position=(2**31, 0, 0))

    def test_legacy_and_tick_ignore_block_records(self):
        with TemporaryDirectory() as directory:
            run = Path(directory) / "two-clients"
            archive = tick_archive()
            log, receipt = tick_rehearsal(run, archive)
            malformed = block_submission().partition(" sequence2193")[0]
            write_rehearsal(run, log + malformed.encode("utf-8") + b"\r\n", receipt)
            (run / TICK_ARCHIVE).write_bytes(archive)
            self.check_run(run, True)
            self.check_run(run, True, "--tick")


if __name__ == "__main__":
    unittest.main()
