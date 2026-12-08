#!/usr/bin/env python3
"""Read an existing redacted stock-online coordinator result.json.

This tool never runs Minecraft, requests credentials, or reads packet logs.
A stock probe is not a retail client. A passing receipt documents observable
world entry for the given binaries, not general compatibility or rendering.
"""

import argparse
from collections import Counter
import json
from pathlib import Path
import re
import sys

STABLE_121 = (685, 686, 712, 729, 748, 766, 776, 786, 800, 818, 819, 827, 844, 859, 860, 898)
PROTOCOLS = (*STABLE_121, 924)
SHA256 = re.compile(r"[a-fA-F0-9]{64}")
MAX_RECEIPT = 2 * 1024 * 1024
STAGES = ("request_forward", "prepared", "native_forward")
CHAIN = "stock_online_x509_chain"
CERTIFICATE = "stock_online_wrapped_x509_chain"
OIDC = "stock_online_oidc"
CLEAN = (
    "authorization_ready", "credential_host_ended", "normal_stop", "restored",
    "original_world_unchanged", "world_directory_entries_unchanged",
    "snapshot_unchanged", "temporary_profile_removed",
)


class InvalidReceipt(ValueError):
    pass


def require(condition, code):
    if not condition:
        raise InvalidReceipt(code)


def number(value, low, high):
    return type(value) is int and low <= value <= high


def object_pairs(pairs):
    out = {}
    for key, value in pairs:
        require(key not in out, "duplicate_json_key")
        out[key] = value
    return out


def read_receipt(path):
    with path.open("rb") as file:
        data = file.read(MAX_RECEIPT + 1)
    require(0 < len(data) <= MAX_RECEIPT, "invalid_receipt_size")
    return json.loads(data.decode("utf-8-sig"), object_pairs_hook=object_pairs)


def binaries_and_runs(data, expected_dll, expected_server):
    require(isinstance(data, dict), "invalid_receipt")
    hashes = {}
    for name, expected in (("dll_sha256", expected_dll), ("server_sha256", expected_server)):
        value = data.get(name)
        require(isinstance(value, str) and SHA256.fullmatch(value), "missing_binary_hash")
        hashes[name] = value.lower()
        require(expected is None or hashes[name] == expected.lower(), "binary_hash_mismatch")
    require(
        all(data.get(key) is True for key in CLEAN)
        and number(data.get("exit_code"), 0, 0)
        and "failure" not in data
        and data.get("cleanup_errors") == []
        and isinstance(data.get("after"), dict)
        and data["after"].get("pids") == []
        and data["after"].get("endpoints") == [],
        "isolated_run_or_cleanup_unverified",
    )
    runs = data.get("server_runs")
    require(isinstance(runs, list) and 1 <= len(runs) <= 64, "missing_server_runs")
    verified = {}
    for server in runs:
        require(isinstance(server, dict), "invalid_server_run")
        pid = server.get("pid")
        listening = server.get("listening")
        require(number(pid, 1, 2**31 - 1) and pid not in verified, "invalid_server_pid")
        require(
            isinstance(listening, list) and len(listening) == 2
            and all(isinstance(item, list) and len(item) == 2
                    and number(item[0], 1, 65535) and number(item[1], pid, pid) for item in listening)
            and listening[0][0] != listening[1][0]
            and server.get("normal_stop") is True
            and server.get("idle_after_stop") is True
            and number(server.get("exit_code"), 0, 0)
            and isinstance(server.get("ready"), list),
            "server_lifecycle_unverified",
        )
        verified[pid] = server
    return hashes, verified


def classify(probe, server):
    protocol = probe["protocol"]
    row = {"protocol": protocol, "outcome": "unverified"}

    def unverified(reason):
        return dict(row, reason=reason)

    if probe.get("mode") != "stock":
        return unverified("not_stock_probe")
    if server is None or f"p{protocol}_bootstrap" not in server["ready"]:
        return unverified("target_bootstrap_unverified")

    raw = probe.get("server_login_stages")
    if not isinstance(raw, dict) or not all(number(raw.get(stage, 0), 0, 1) for stage in STAGES):
        return unverified("ambiguous_login_stages")
    stages = [stage for stage in STAGES if raw.get(stage) == 1]
    if stages != list(STAGES[:len(stages)]) or (stages[-1:] == ["native_forward"] and raw.get("native_rejected", 0) != 0):
        return unverified("inconsistent_login_stages")
    row["last_stage"] = stages[-1] if stages else None

    allowed = (CHAIN,) if protocol <= 800 else (CERTIFICATE,) if protocol < 898 else (CERTIFICATE, OIDC)
    envelope = probe.get("login_envelope")
    if envelope not in allowed:
        return unverified("stock_envelope_unverified")
    row["envelope"] = envelope

    statuses = probe.get("play_status")
    if not isinstance(statuses, list) or not all(number(status, 0, 2**31 - 1) for status in statuses):
        return unverified("invalid_play_status")
    exit_code = probe.get("exit_code")
    counts = probe.get("last_player_count")
    reason = probe.get("disconnect_reason")
    isolated = ((probe.get("session_isolation") == "server_empty"
                 and probe.get("logout_verified") is True and number(counts, 0, 0))
                or (probe.get("session_isolation") == "normal_bds_stop" and number(counts, 1, 1)))
    if len(stages) != len(STAGES):
        return unverified("native_login_handoff_not_observed")
    if not isolated:
        return unverified("isolated_attempt_unverified")
    if (number(reason, 0, 2**31 - 1)
            and number(exit_code, 1, 2**31 - 1)
            and probe.get("login_accepted") is False
            and probe.get("native_login_success_observed") is False
            and probe.get("player_spawn_status_observed") is False
            and 0 not in statuses and 3 not in statuses
            and number(counts, 0, 0)):
        row.update(outcome="native_rejection_reported", disconnect_reason=reason)
        if reason == 53:
            row["disconnect_name"] = "LoginPacketNoCert"
        return row
    if (reason is None and number(exit_code, 0, 0)
            and all(probe.get(field) is True for field in (
                "native_login_success_observed", "player_spawn_status_observed", "login_accepted",
            ))
            and statuses.count(0) == statuses.count(3) == 1
            and statuses.index(0) < statuses.index(3)
            and (envelope != OIDC or probe.get("official_multiplayer_token_issued") is True)):
        row["outcome"] = "world_entry_observed"
        return row
    return unverified("login_or_spawn_unconfirmed")


def report(data, selected, expected_dll, expected_server):
    hashes, runs = binaries_and_runs(data, expected_dll, expected_server)
    probes = data.get("probes")
    require(isinstance(probes, list) and 1 <= len(probes) <= 128
            and number(data.get("requested_probes"), len(probes), len(probes)), "incomplete_probe_matrix")
    rows = []
    for probe in probes:
        require(isinstance(probe, dict) and type(probe.get("protocol")) is int, "invalid_probe")
        protocol = probe["protocol"]
        if protocol not in PROTOCOLS or (selected and protocol not in selected):
            continue
        pid = probe.get("server_pid")
        rows.append(classify(probe, runs.get(pid) if type(pid) is int else None))
    present = {row["protocol"] for row in rows}
    for protocol in sorted(set(selected) - present):
        rows.append({"protocol": protocol, "outcome": "unverified", "reason": "missing_probe"})
    require(rows, "no_supported_protocol_results")
    return {"scope": "isolated_stock_online_probe_receipt", "retail_verified": False,
            "binary_hashes_pinned": expected_dll is not None and expected_server is not None,
            **hashes, "counts": dict(Counter(row["outcome"] for row in rows)),
            "results": sorted(rows, key=lambda row: row["protocol"])}


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("receipt", type=Path, help="redacted stock online coordinator result.json")
    parser.add_argument("--protocol", type=int, choices=PROTOCOLS, action="append", default=[],
                        help="select a protocol; repeat to select more than one")
    parser.add_argument("--expected-dll-sha256")
    parser.add_argument("--expected-server-sha256")
    parser.add_argument("--require-world-entry", action="store_true",
                        help="exit 1 unless all selected protocols entered; without --protocol require all 16 1.21 protocols")
    args = parser.parse_args(argv)
    expected_dll, expected_server = args.expected_dll_sha256, args.expected_server_sha256
    for expected in (expected_dll, expected_server):
        if expected is not None and not SHA256.fullmatch(expected):
            parser.error("expected SHA-256 must be 64 hexadecimal characters")
    if args.require_world_entry and (expected_dll is None or expected_server is None):
        parser.error("--require-world-entry requires both candidate binary hashes")
    selected = args.protocol or (STABLE_121 if args.require_world_entry else ())
    try:
        summary = report(read_receipt(args.receipt), selected, expected_dll, expected_server)
    except InvalidReceipt as exc:
        print(json.dumps({"outcome": "unverified", "reason": exc.args[0]}))
        return 2
    except (OSError, UnicodeError, ValueError, RecursionError):
        print(json.dumps({"outcome": "unverified", "reason": "unreadable_or_invalid_json"}))
        return 2
    print(json.dumps(summary, indent=2))
    return int(args.require_world_entry and any(row["outcome"] != "world_entry_observed" for row in summary["results"]))


if __name__ == "__main__":
    sys.exit(main())
