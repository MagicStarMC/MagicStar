"""Check a published, redacted ledger without raw samples, DLLs, BDS or Minecraft."""
import argparse
from collections import Counter, defaultdict
import csv
from dataclasses import asdict
import gzip
import hashlib
import io
from pathlib import Path
import re

from benchmark import verify_benchmark
from evidence import checked, paired_summary, read_json, soak_summary
from stock_images import PRIVATE
from report import (CLIENTS, COMPARISON_COLUMNS, PACKET_COLUMNS, VERSIONS, check_nethernet, check_retail_path,
                    check_preflight, markdown, registry_publication, route_summary, same_candidate, targets, tick_summary)
from run_world import Access, Transport, network_settings, verify_signaling
from check_release_zip import VERSION
from package_backend import server_manifest


def csv_rows(path: Path, header):
    with gzip.open(path, "rt", encoding="utf-8", newline="") as stream:
        reader = csv.DictReader(stream)
        if reader.fieldnames != list(header):
            raise ValueError("unexpected packet columns")
        for record in reader:
            if None in record or None in record.values():
                raise ValueError("incomplete packet row")
            yield record


def ledger_hash(rows: list[dict]) -> str:
    # The Windows replay writes CRLF to a text stream. The archive uses
    # portable LF plus host/client/step; reconstruct each original ledger.
    encoded = io.StringIO(newline="")
    writer = csv.writer(encoded, lineterminator="\r\n")
    writer.writerow(PACKET_COLUMNS)
    for index, row in enumerate(rows, 1):
        if int(row["step"]) != index:
            raise ValueError("missing, duplicate or reordered step")
        writer.writerow([row[key] for key in PACKET_COLUMNS])
    return hashlib.sha256(encoded.getvalue().encode()).hexdigest()


def verify_announcement(run: dict, protocol: int):
    sample = run.get("announcement")
    if not run.get("raknet_status_added") and sample is None:
        return
    if (not sample or not run["raknet_status_added"] or protocol != 1001
            or run["network"]["transport"] != "raknet" or sample["protocol"] != protocol
            or sample["port"] != run["port"] or not 0 < sample["text_bytes"] <= 398
            or sample["bytes"] != 35 + sample["text_bytes"]
            or not re.fullmatch(r"[a-f0-9]{64}", sample["sha256"])):
        raise ValueError("invalid supplemental RakNet announcement")


def verify_sessions(host: dict, clients: dict):
    def require_probe(protocol: int, case: dict):
        if clients[str(protocol)]["files"][f"{protocol}.exe"] != case["probe"]:
            raise ValueError("unexpected session probe")

    pair = host["paired_trades"]
    if pair["status"] != "not-run":
        if pair != paired_summary(pair["clients"], pair["protocols"]):
            raise ValueError("unverified concurrent trade or reverse reconnect")
        for version, trade in zip(pair["protocols"], pair["clients"]):
            if trade["status"] == "passed":
                require_probe(version, trade["play"])
                require_probe(version, trade["return"])
    soak = host["endurance"]
    if soak["status"] != "not-run":
        if soak != soak_summary(soak["clients"], soak["clock"]):
            raise ValueError("unverified two-player interval")
        for player in soak["clients"]:
            require_probe(player["protocol"], player["proof"])
    for trial in [host["ticks"], *host.get("tick_history", [])]:
        if trial["status"] == "passed":
            if trial != tick_summary(trial["samples"], host["target"]["protocol"], 712):
                raise ValueError("inconsistent tick medians or p95 ratio")
            for sample in trial["samples"]:
                require_probe(sample["protocol"], sample["case"])


def verify_profile(host: dict, target):
    recorded = host["target"]
    if recorded == asdict(target):
        return
    # A new release must not relabel historical tests. Only the mod version
    # may differ, and the deployed and preflight hashes must both attest it.
    version = recorded.get("version")
    if (not isinstance(version, str) or not VERSION.fullmatch(version)
            or recorded != dict(asdict(target), version=version)
            or not host.get("server") or not host.get("preflight")):
        raise ValueError("target profile changed")
    digest = hashlib.sha256(server_manifest(version)).hexdigest()
    if (host["preflight"]["files"]["MagicStar/manifest.json"] != digest
            or host["server"]["files"][target.install + "/MagicStar/manifest.json"] != digest):
        raise ValueError("archived manifest does not attest the recorded version")


def verify_report(root: Path):
    profiles = targets()
    checks = read_json(root / "checksums.json")
    required = {"README.md", "clients.json", "packets.csv.gz", "standalone.csv.gz", *(f"{k}.json" for k in profiles)}
    if checks.keys() != required:
        raise ValueError("incomplete or unexpected report inventory")
    for key, checksum in checks.items():
        checked(root / key, checksum)
    clients = read_json(root / "clients.json")
    if clients.keys() != set(map(str, CLIENTS)):
        raise ValueError("incomplete reader provenance")
    ledgers = defaultdict(list)
    for row in csv_rows(root / "packets.csv.gz", ("host", "client", "step", *PACKET_COLUMNS)):
        ledgers[int(row["host"]), int(row["client"])].append(row)
    expected = {(t.protocol, p) for t in profiles.values() for p in CLIENTS}
    if len(expected) != 120 or ledgers.keys() != expected:
        raise ValueError("missing or unexpected packet pairs")
    comparisons = defaultdict(Counter)
    delta_flags = defaultdict(list)
    paired = set()
    for row in csv_rows(root / "standalone.csv.gz", COMPARISON_COLUMNS):
        pair = (int(row["host"]), int(row["client"]))
        sample = pair, row["sample"]
        packet = sample, row["packet"]
        if (packet in paired or pair not in expected or not re.fullmatch(r"\d{3}-\d{2}\.bin", row["packet"])
                or int(row["packet"][:3]) in PRIVATE):
            raise ValueError("duplicate or unexpected standalone pair")
        paired.add(packet)
        a, b = row["stock_sha256"], row["output_sha256"]
        for checksum, size in ((a, row["stock_size"]), (b, row["output_size"])):
            if (checksum or size) and (not re.fullmatch(r"[0-9a-f]{64}", checksum) or not size.isdecimal()):
                raise ValueError("missing packet size or digest")
        if a == b and row["stock_size"] != row["output_size"]:
            raise ValueError("identical packet hashes with different lengths")
        observation = ("stock-only" if not b else "output-only" if not a else "equal" if a == b else "different")
        if not (a or b) or row["observation"] != observation:
            raise ValueError("inconsistent standalone classification")
        if observation == "different":
            if not 0 <= int(row["first_byte_difference"]) <= min(int(row["stock_size"]), int(row["output_size"])):
                raise ValueError("invalid difference offset")
        elif row["first_byte_difference"]:
            raise ValueError("unexpected difference offset")
        for side in ("stock", "output"):
            mask = row[side + "_delta_flags"]
            if pair[1] < 975 and row["packet"].startswith("111-") and row[side + "_sha256"]:
                if not re.fullmatch("[0-9a-f]{4}", mask):
                    raise ValueError("missing packed actor delta flags")
                delta_flags[sample, side].append(int(mask, 16))
            elif mask:
                raise ValueError("unexpected packed actor delta flags")
        comparisons[sample][observation] += 1
    hosts = []
    for key, target in profiles.items():
        host = read_json(root / f"{key}.json")
        routes = host["routes"]
        verify_profile(host, target)
        if set(routes) != set(map(str, CLIENTS)):
            raise ValueError("client matrix changed")
        host["routes"] = {str(client): routes[str(client)] for client in CLIENTS}
        hosts.append(host)
        if host["server"]:
            verify_announcement(host["server"], target.protocol)
            if "preflight" in host:
                check_preflight(profiles, key, host["preflight"], host["server"])
        for attempt in host["retail_attempts"]:
            run = attempt["run"]
            check_retail_path(attempt)
            if attempt["same_binary"]:
                verify_announcement(run, target.protocol)
            start, end = attempt["server_bytes"]
            if attempt["protocol"] == 2259:
                if run["network"] != network_settings(Access.ONLINE, Transport.NETHERNET, run["port"]):
                    raise ValueError("2259 retail evidence requires authenticated NetherNet")
                verify_signaling(run["signaling"], run["port"], run.get("join_port", 0))
            if (attempt["same_binary"] != same_candidate(host, attempt)
                    or not 0 <= start <= end <= run["server_bytes"] or not attempt["screenshots"]
                    or (run["access"] == "online" and run["network"]["online-mode"] != "true")):
                raise ValueError("unverified retail build or session")
        verify_sessions(host, clients)
        if bench := host.get("performance"):
            verify_benchmark(bench, target.protocol)
        if change := host.get("actor_padding"):
            if (target.protocol != 2225 or not bench or bench["comparison"]["actor-delta-111"]["same_output"]
                    or not 0 <= change["reference_flags"] <= 0x1ff
                    or change["shared_flags"] != (change["reference_flags"] | 0xfe00)):
                raise ValueError("invalid actor delta padding comparison")
        for client in CLIENTS:
            pair = target.protocol, client
            case = routes[str(client)]
            ledger = ledgers[pair]
            replay = case["replay"]
            core, reader = replay["core"], replay["reader"]
            if (case["client"] != client or case["native"] != (client == target.protocol)
                    or clients[str(client)]["files"][f"{client}.exe"] != reader["probe"]
                    or len(ledger) != core["packets"] or core["actions"] != Counter(r["action"] for r in ledger)
                    or replay["deferred"] != registry_publication(ledger, client)
                    or ledger_hash(ledger) != core["ledger"] or core["ledger"] != reader["ledger"]
                    or sum(bool(r["output"]) for r in ledger) != reader["bodies"]
                    or (replay["status"] == "passed") != (not core["errors"] and not reader["errors"])):
                raise ValueError(f"invalid replay ledger {pair}")
            if case["nethernet"]:
                check_nethernet(host, case["nethernet"], clients[str(client)])
            summary = route_summary(client, reader["probe"], case["trade_attempts"], case["world_attempts"],
                                    [r for r in host["retail_attempts"] if r["same_binary"]],
                                    host["server"], case["nethernet"])
            if case["patch"] != VERSIONS[client] or any(case[k] != v for k, v in summary.items()):
                raise ValueError(f"invalid route summary {pair}")
            stock = case["standalone"]
            if stock["status"] in {"compared", "partial"}:
                if stock["status"] == "partial" and (
                        stock.get("item_match") is not None or stock["layout"] != "recipe-only"
                        or sum(stock["packets"].values()) != 1):
                    raise ValueError("partial stock capture cannot prove an item table")
                if comparisons.pop((pair, "replay"), None) != stock["packets"]:
                    raise ValueError(f"invalid standalone summary {pair}")
                live = stock.get("live", [])
                if [s["case"] for s in live] != [t["play"]["case"] for t in case["trade_attempts"]]:
                    raise ValueError("live samples are not in trial order")
                for record in live:
                    if record["status"] in {"compared", "partial"} and (
                            comparisons.pop((pair, record["case"]), None) != record["packets"]):
                        raise ValueError(f"invalid live comparison {pair}")
                for record in [stock, *live]:
                    if client >= 975 or record["status"] != "compared":
                        continue
                    sample = pair, record.get("case", "replay")
                    for side in ("stock", "output"):
                        flags = delta_flags.pop((sample, side), [])
                        if (client == 712 and sample[1] == "replay" and side == "output" and host.get("actor_padding")
                                and (not flags or flags[0] != host["actor_padding"]["shared_flags"])):
                            raise ValueError("benchmark and replay use different actor flags")
                        if record["actor_delta"][side] != {
                                "packets": len(flags), "reserved_set": sum(m >> 9 == 127 for m in flags)}:
                            raise ValueError(f"invalid actor delta evidence {pair}")
    if comparisons or delta_flags:
        raise ValueError("unattributed stock comparisons")
    total = sum(map(len, ledgers.values()))
    if (root / "README.md").read_bytes() != markdown(hosts, total).encode():
        raise ValueError("rendered report differs from route evidence")
    print("verified", len(hosts), "hosts", len(expected), "routes", total, "steps", len(paired), "comparisons")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("report", type=Path)
    verify_report(parser.parse_args().report)
