"""Verify the seven 1.1 Windows packages and the redacted replay and dual-transport evidence."""
from __future__ import annotations

import argparse
import csv
from pathlib import Path
import re
import sys

from build_backend import ROOT, targets
from check_release_zip import checkout_version
from package_backend import DLL, LOGIN, MANIFEST, TABLES, TRANSPORT, verify

sys.path.insert(0, str(ROOT / "tools/host_lab"))
from build_probe import CLIENTS
from evidence import MIN_OVERLAP_SECONDS, checked, read_json

EVIDENCE = ROOT / "docs/evidence/1.1.0"
PROBE_LOGIN = "ca94e01852002ecc800173a46cef07bbb7a1e12d55a7961384dfa824a3725f4d"


def require(value, message):
    if not value:
        raise ValueError(message)


def is_digest(value):
    return isinstance(value, str) and re.fullmatch("[0-9a-f]{64}", value) is not None


def check_replays(path: Path, hosts: set[int]) -> int:
    remaining = {(host, client) for host in hosts for client in CLIENTS}
    count = 0
    with path.open(encoding="utf-8", newline="") as stream:
        for row in csv.DictReader(stream):
            route = int(row["host"]), int(row["client"])
            require(route in remaining, f"unexpected or repeated replay {route}")
            remaining.remove(route)
            actions = [int(row[key]) for key in ("pass", "project", "omit", "prefix", "match")]
            require(min(actions) >= 0 and actions[-1] >= 3 and sum(actions) == int(row["packets"])
                    and is_digest(row["packets_csv_sha256"]),
                    f"invalid replay totals or ledger digest for {route}")
            count += sum(actions)
    require(not remaining, "missing packet replays")
    return count


def check_payload(host, package, run):
    require(run["host"] == host and run["archive"] == package["sha256"]
            and run["dll"] == package["runtime"][DLL] and is_digest(run["server_log"])
            and is_digest(run["launch"]), f"{host} missing run identity or different package")


def check_retail(host, package, run, client, protocol, nethernet_spawns):
    require(isinstance(run, dict) and run.get("status") == "passed" and run.get("client") == client,
            f"{host} missing retail evidence for {client}")
    check_payload(host, package, run)
    require(run["online"] is True and run["companion"] == package["runtime"][LOGIN],
            f"{host} wrong retail companion")
    require(run.get("spawns") == run.get("disconnects") == 2 and run.get("clean_exit") is True
            and run["trade_confirmed"] is True and run["balance_retained"] is True
            and run["allowlist"] is True, f"{host} missing authenticated rejoin or trade")
    require(run["protocol"] == protocol and run["tcp"] == run["udp"] == 50820
            and run["attached"] == run["retired"] == run["bound"] == run["nethernet_spawns"] == nethernet_spawns,
            f"{host} inconsistent authenticated sessions for {client}")
    screens = run["screens"]
    require(run["quantity_checks"] == 3 and run["checks_per_session"] == [1, 2]
            and run["before"] == {"leather": 12, "emerald": 8}
            and run["after"] == {"leather": 6, "emerald": 9}
            and screens.keys() == {"before", "trade", "rejoin", "reopen"}
            and all(is_digest(h) for h in screens.values()) and len(set(screens.values())) == 4,
            f"{host} incomplete retail inventory evidence")
    failures = run["prelogin_failure_screens"]
    require(isinstance(failures, list) and all(is_digest(h) for h in failures)
            and run["attempts"] == run["spawns"] + len(failures)
            and not set(failures).intersection(screens.values()), f"{host} unaccounted connection attempts")


def check_dual(host, package, probes, online_listener, retail, raknet_retail=None):
    files = package["runtime"]
    for run in (probes, online_listener):
        check_payload(host, package, run)
        require(run["udp"] == 50820, f"{host} wrong test port")
    require(online_listener["tcp"] == (50822 if host == "121132" else 50820)
            and online_listener["companion"] == files[LOGIN] and online_listener["clean_exit"] is True
            and online_listener["online"] is True and online_listener["allowlist"] is True
            and is_digest(online_listener["signaling"]), f"{host} missing production listener")
    require(probes["attached"] == probes["retired"] == probes["bound"] == 7
            and probes["tcp"] == probes["udp"], f"{host} inconsistent mixed sessions")
    require(probes["online"] is False and probes["companion"] == PROBE_LOGIN != files[LOGIN],
            "expected isolated probes")
    require(len(probes["event_logs"]) == 14 and all(is_digest(h) for h in probes["event_logs"].values()),
            f"{host} missing probe sessions")
    require(probes["prediction_reports"] >= 30 and probes["prediction_samples"] == 16
            and is_digest(probes["prediction_trace"])
            and is_digest(probes["prediction_probe"]), f"{host} missing client movement predictions")
    require(probes["pair"] == "passed" and probes["overlap_seconds"] >= MIN_OVERLAP_SECONDS
            and probes["clock"]["two_players"] is True and probes["clock"]["extra_logins"] == 0
            and probes["clock"]["observed_populations"] == [2] and is_digest(probes["clock"]["clock"])
            and probes["clock"]["elapsed_ns"] >= MIN_OVERLAP_SECONDS * 1_000_000_000,
            f"{host} mixed world checks failed")
    for client in ("712", "2259"):
        result = probes["probes"][client]
        checks = result["checks"]
        require(result["world"] == "passed" and result["returning"] == [2, 1, 2, 1]
                and result["peer_movements_at_least"] > 0
                and {"spawn", "equipment", "movement", "drops", "completed", "complete_player_list",
                     "heartbeat", "own_drop_ack", "changed_held"} <= checks.keys()
                and all(v is True for v in checks.values()), f"{host}/{client} incomplete gameplay proof")
    if retail.get("status") == "blocked":
        require(raknet_retail is None and
                retail == {"status": "blocked", "client": "1.26.70.3", "reason": "desktop_security_prompt"},
                f"{host} cannot claim results for a blocked client")
        return "blocked"
    check_retail(host, package, retail, "1.26.70.3", 2259, 2)
    check_retail(host, package, raknet_retail, "1.21.131.1", 898, 0)
    require(retail["server_log"] != raknet_retail["server_log"] and retail["launch"] != raknet_retail["launch"],
            f"{host} expected separate retail runs")
    return "passed"


def check_listener(host, package, run):
    check_payload(host, package, run)
    require(run["companion"] == package["runtime"][LOGIN], f"{host} wrong listener companion")
    require(run["ping"] is True and run["clean_exit"] is True and run["online"] is True
            and run["allowlist"] is True and 1024 <= run["udp"] <= 65535, f"{host} incomplete listener test")
    if host in ("121132", "2610"):
        require(run["mode"] == "occupied" and run["tcp"] is None and run["stage"] == -2,
                f"{host} missing occupied-port fallback")
    else:
        require(run["mode"] in ("smoke", "online") and run["tcp"] == run["udp"],
                f"{host} missing shared listener")


def validate(directory: Path | None = None, evidence: Path = EVIDENCE):
    version = checkout_version()
    profiles = targets()
    require(version == "1.1.0" and len(profiles) == 7 and all(t.version == version for t in profiles.values()),
            "1.1.0 requires seven matching profiles")
    release = read_json(evidence / "packages.json")
    require(release.keys() == profiles.keys(), "package set does not match backend profiles")
    live = read_json(evidence / "dual.json")
    require(live.keys() == {"121132", "2610"}, "missing new backend evidence")
    listeners = read_json(evidence / "listeners.json")
    require(listeners.keys() == profiles.keys(), "missing listener checks")
    lines = []
    retail = {}
    prelogin_failures = {}
    for key, target in profiles.items():
        archive = release[key]
        name = f"MagicStar-LL-{target.loader}-windows-x64.zip"
        require(archive["name"] == name and is_digest(archive["sha256"]),
                f"{key} incorrect package identity")
        files = archive["runtime"]
        require({DLL, LOGIN, MANIFEST, *TABLES} <= files.keys() and all(is_digest(h) for h in files.values())
                and all(files[p] == sha for p, (_, sha) in TABLES.items()), f"{key} invalid runtime digests")
        require((TRANSPORT in files) == target.managed_raknet, f"{key} unexpected transport library")
        check_listener(key, archive, listeners[key])
        lines.append(f"{archive['sha256']}  {name}\n")
        if key in live:
            retail[key] = check_dual(key, archive, **live[key])
            if retail[key] == "passed":
                for run in (live[key]["retail"], live[key]["raknet_retail"]):
                    if run["prelogin_failure_screens"]:
                        prelogin_failures[f"{key}/{run['client']}"] = len(run["prelogin_failure_screens"])
        if directory is not None:
            checked(directory / name, archive["sha256"])
            receipt = verify(target, directory / name)
            require(receipt["status"] == "release" and receipt["format"] == 2
                    and not receipt["required_local_input"] and files == receipt["files"],
                    f"{key} archive differs from the tested payload")
    if directory is not None:
        require((directory / "SHA256SUMS.txt").read_bytes() == "".join(lines).encode("ascii"),
                "release checksums differ")
    packets = check_replays(evidence / "replay.csv", {t.protocol for t in profiles.values()})
    return {"packages": len(profiles), "replays": len(profiles) * len(CLIENTS), "packets": packets,
            "retail": retail, "prelogin_failures": prelogin_failures}


def require_retail(report):
    missing = [key for key in ("121132", "2610") if report["retail"].get(key) != "passed"]
    require(not missing, "retail regression incomplete for " + ", ".join(missing))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("directory", type=Path, nargs="?", help="all downloaded ZIPs and SHA256SUMS.txt")
    parser.add_argument("--require-retail", action="store_true", help="require both retail clients on both new hosts")
    args = parser.parse_args()
    report = validate(args.directory)
    print(report)
    if args.require_retail:
        try:
            require_retail(report)
        except ValueError as exc:
            parser.exit(1, f"{exc}\n")
