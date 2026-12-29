"""Build the 120-route ledger from pinned packets, candidate ZIPs and closed lab runs."""
from __future__ import annotations

import argparse
import csv
from dataclasses import asdict
from datetime import datetime
import gzip
import hashlib
import io
import json
from pathlib import Path
import re
import statistics
import subprocess
import sys

from benchmark import verify_benchmark
from build_probe import CLIENTS, Transport
from evidence import (MIN_OVERLAP_SECONDS, checked, decode_error, digest, live_case, paired_case, read_json,
                      records, replay_case, soak_case, world_case)

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from check_backend_candidate import PROJECT_PROFILE, compare_declarations
from build_backend import release_targets as targets
from package_backend import DIGEST, ROOT, verify
from native_tick_capture import ARCHIVE, capture_summary
from extract_host_definitions import COMPONENTS, COMPONENT_DIGEST
from stock_compare import COMPARISON_COLUMNS, WireReader, compare_capture, compare_login, legacy_delta_flags, load_stock
from public_registry import compare_public, public_tables
from port_cost import footprint
from run_world import Access, network_settings, pong_receipt, ready_marker, verify_signaling
from tick_trial import memory_peaks, parse_capture

VERSIONS = {
    685: "1.21.0", 686: "1.21.2", 712: "1.21.20", 729: "1.21.30", 748: "1.21.40",
    766: "1.21.50", 776: "1.21.60", 786: "1.21.70", 800: "1.21.80", 818: "1.21.90",
    819: "1.21.93", 827: "1.21.100", 844: "1.21.111", 859: "1.21.120", 860: "1.21.124",
    898: "1.21.130", 924: "1.26.0", 944: "1.26.10", 975: "1.26.20", 1001: "1.26.30",
    2168: "1.26.40", 2193: "1.26.50", 2225: "1.26.60", 2259: "1.26.70",
}
RESULT = {"passed": "通过", "failed": "失败", "blocked": "受阻", "not-run": "未测",
          "retested": "复测通过", "expected-rejection": "按预期拒绝"}
PACKET_COLUMNS = ("direction", "source", "source_sha256", "action", "output", "output_sha256")


def name(value: str) -> str:
    if not re.fullmatch(r"[a-z0-9][a-z0-9-]{0,64}", value):
        raise ValueError("unexpected run or case name")
    return value


def write_json(path: Path, value):
    with path.open("x", encoding="utf-8", newline="\n") as stream:
        json.dump(value, stream, sort_keys=True, indent=2, ensure_ascii=False, allow_nan=False)
        stream.write("\n")


def reader_build(probe: Path) -> dict:
    sources = read_json(probe.with_suffix(".sha256.json"))
    mapping = read_json(probe.with_suffix(".json"))["Replace"]
    modules = [Path(k).parent for k in mapping if Path(k).name == "main.go"]
    if len(modules) != 1:
        raise ValueError("missing or ambiguous probe module")
    files = [modules[0] / k for k in ("go.mod", "go.sum", "version.go")]
    files.extend(Path(p) for p in mapping.values())
    files.append(probe)
    if len(files) != len(sources) or {p.name for p in files} != sources.keys():
        raise ValueError("unattributed probe source")
    for path in files:
        checked(path, sources[path.name])
    build = subprocess.check_output(["go", "version", "-m", str(probe)], encoding="utf-8")
    toolchain = re.search(r": (go1\.\d+\.\d+)\s*$", build.splitlines()[0])
    dependency = re.search(r"(?m)^\s*dep\s+github.com/sandertv/gophertunnel\s+(v[\d.a-z-]+).*$", build)
    if not toolchain or not dependency:
        raise ValueError("unrecognized Go probe")
    return {"go": toolchain[1], "gophertunnel": dependency[1],
            "local_replacement": build[dependency.end():].lstrip().startswith("=>"), "files": sources}


def reader_index(rows: list[dict], protocols: set[int]) -> dict:
    keys = {(r["host"], r["client"]): r for r in rows}
    expected = {(h, c) for h in protocols for c in CLIENTS}
    if len(keys) != len(rows) or keys.keys() != expected:
        raise ValueError("missing, duplicate or unrecognised replay route")
    return keys


def registry_publication(rows: list[dict], client: int) -> dict:
    # A saved inventory can arrive before StartGame. The replay attributes
    # every deferred output to the input that finally made it publishable.
    world, inventory, release = [], [], []
    for row in rows:
        if row["direction"] != "down":
            continue
        kind = row["source"][:3]
        if kind == "162":
            release.append(row)
        elif not release and kind in {"011", "165", "030", "049", "050"}:
            if kind in {"011", "165"}:
                world.append(row["source"])
                if client >= 776:
                    if row["output"] != row["source"] or row["action"] not in {"project", "pass"}:
                        raise ValueError("missing world before item registry")
                    continue
            else:
                inventory.append(row["source"])
            if row["action"] != "omit" or row["output"]:
                raise ValueError("early publication before item registry")
    deferred = world if client < 776 else []
    expected = [*deferred, "162-01.bin", *inventory]
    if (not world or world[0] != "011-01.bin" or [r["output"] for r in release] != expected
            or any(r["action"] != "prefix" for r in release[:-1])
            or release[-1]["action"] not in {"project", "pass"}):
        raise ValueError("missing, duplicate or reordered registry publication")
    return {"inventory": len(inventory), "world": len(deferred)}


def replay_proof(lab: Path, config: dict, reader: dict, dest) -> dict:
    host, client = reader["host"], reader["client"]
    root = lab / name(config["replay"])
    directory = root / str(host) / str(client)
    replay = replay_case(root, host, client)
    independent = reader["reader"]
    if replay != reader["replay"] or replay["ledger"] != independent["ledger"]:
        raise ValueError("reader and replay describe different packets")
    probe = lab / name(config["probes"]) / f"{client}.exe"
    checked(probe, independent["probe"])
    native = lab / config["samples"][str(host)]
    rows = []
    with (directory / "packets.csv").open(newline="") as stream:
        for i, row in enumerate(csv.DictReader(stream), 1):
            source = row["source"]
            if row["direction"] == "up":
                path = lab / config["input"] / str(client) / source
                if row["action"] == "match":
                    checked(lab / config["input"] / str(host) / source, row["output_sha256"])
            else:
                prefix = native / "reconnect"
                path = prefix / source if prefix.is_dir() and source.startswith(("030-", "050-")) else native / source
            checked(path, row["source_sha256"])
            dest.writerow([host, client, i, *(row[k] for k in PACKET_COLUMNS)])
            rows.append(row)
    if independent["bodies"] != sum(bool(r["output"]) for r in rows):
        raise ValueError("missing reader observations")
    if independent["status"] != ("failed" if independent["errors"] else "passed"):
        raise ValueError("inconsistent independent reader verdict")
    return {"status": "passed" if not replay["errors"] and not independent["errors"] else "failed",
            "core": replay, "reader": independent, "deferred": registry_publication(rows, client)}


def source_inventory(lab: Path, config: dict, spec: dict, target, run: Path) -> dict:
    native = lab / name(spec["baseline"])
    log = native / "run.log"
    raw = log.read_bytes()
    expected = f"Version: {target.image}(ProtocolVersion {target.protocol}) with LeviLamina-{target.loader}"
    plugin = (native / "dll.sha").read_text().strip()
    if (expected.encode() not in raw or b"Server started" not in raw or b"Quit correctly" not in raw
            or not re.fullmatch("[a-f0-9]{64}", plugin)):
        raise ValueError("native sample run is not attributable to this backend")
    directory = lab / config["samples"][str(target.protocol)]
    files = read_json(directory / "sources.json")
    for key, row in files.items():
        if not re.fullmatch(r"(?:reconnect/)?\d{3}-\d{2}\.bin", key):
            raise ValueError("invalid native input")
        origin = name(row["origin"])
        if origin == "native-baseline":
            source = native / f"p{target.protocol}" / key
        else:
            if not origin.endswith(tuple(f"-p{target.protocol}-{mode}" for mode in ("play", "world", "return"))):
                raise ValueError("non-native reference case")
            source = run / origin / "wire" / f"down-{Path(key).name}"
        checked(directory / key, checked(source, row["sha256"]))
    return {"run": native.name, "log": digest(log), "plugin": plugin, "sources": files}


def verified_launch(run: Path, target, archive: Path, access: str) -> tuple[dict, dict, bytes, Transport]:
    package = verify(target, archive)
    started, stopped = read_json(run / "launch.json"), read_json(run / "exit.json")
    if (started["target"] != target.name or started["host"] != target.protocol
            or started.get("access", "probes") != access or datetime.fromisoformat(started["started"]) >=
            datetime.fromisoformat(stopped["ended"])):
        raise ValueError(f"mismatched run {run.name}")
    network = started.get("network")
    transport = Transport(network["transport"]) if network else Transport.RAKNET
    if ((access == "online" or network is not None)
            and network != network_settings(Access(access), transport, started["port"])):
        raise ValueError("inconsistent authentication or transport settings")
    installed = started["files"]
    for key in ("MagicStar.dll", "LegacyLogin.dll", "manifest.json", "msrak.dll"):
        item = f"MagicStar/{key}"
        if package["files"].get(item) != installed.get(f"{target.install}/{item}"):
            raise ValueError(f"installed {key} differs from the reported archive")
    if installed.get(target.install + "/MagicStar/config/start-game.definitions") != DIGEST:
        raise ValueError("unverified definition set")
    log = run / "server.log"
    checked(log, stopped["log_sha256"])
    raw = log.read_bytes()
    if not all(token in raw for token in (b"Server started", ready_marker(target.protocol, transport).encode())):
        raise ValueError("missing boot or loopback guard")
    receipt = {"run": name(run.name), "files": installed, "archive": archive.name, "archive_sha256": digest(archive),
               "started": started["started"], "stopped": stopped["ended"], "access": access,
               "clean_exit": stopped["clean"] and stopped["code"] == 0 and b"Quit correctly" in raw,
               "status_code": stopped["code"], "server_log": stopped["log_sha256"], "server_bytes": len(raw),
               "port": started["port"], "network": network}
    return receipt, started, raw, transport


def server_receipt(run: Path, target, archive: Path, access: str) -> dict:
    receipt, started, raw, transport = verified_launch(run, target, archive, access)
    listeners = read_json(run / "listeners.json")
    join_port = started.get("join_port", 0)
    if join_port and (transport != Transport.NETHERNET or target.protocol not in (1001, 2168, 2193)
                      or f"MagicStar NetherNet join discovery port={join_port}".encode() not in raw):
        raise ValueError("missing discovery boot evidence")
    if transport == Transport.NETHERNET:
        verify_signaling(listeners["tcp"], started["port"], join_port)
    elif not any(e["LocalPort"] == started["port"] and e["LocalAddress"] in ("0.0.0.0", "127.0.0.1")
                 for e in listeners["udp"]):
        raise ValueError("test port was not observed")
    announcement = None
    if (run / "announcement.bin").is_file():
        if transport != Transport.RAKNET or b"MagicStar supplying missing native RakNet status" not in raw:
            raise ValueError("unexpected supplemental announcement")
        announcement = pong_receipt((run / "announcement.bin").read_bytes(), target.protocol, started["port"])
    return {**receipt, "listeners_sha256": digest(run / "listeners.json"),
            "signaling": listeners.get("tcp", []), "join_port": join_port,
            "raknet_status_added": b"MagicStar supplying missing native RakNet status" in raw,
            "announcement": announcement}


def retail_observation(lab: Path, target, entry: dict) -> dict:
    # The operator supplies only pre-reviewed screenshot labels and byte ranges.
    # A matching login is never inferred from a probe's requested protocol.
    run = lab / name(entry["run"])
    package = ROOT / "build/host-candidates" / name(entry["candidate"]) / f"MagicStar-LL-{target.loader}-windows-x64.zip"
    receipt = server_receipt(run, target, package, entry["access"])
    start, end = entry["server_bytes"]
    if not 0 <= start <= end <= receipt["server_bytes"]:
        raise ValueError("invalid retail interval")
    section = (run / "server.log").read_bytes()[start:end]
    protocol = entry["protocol"]
    if protocol == 2259 and (receipt["access"] != "online" or
                             (receipt["network"] or {}).get("transport") != Transport.NETHERNET.value):
        raise ValueError("retail 2259 requires authenticated NetherNet")
    markers = re.findall(rb"Player (?:connected|Spawned|disconnected):", section)
    if b"Player Spawned: MSV040A" in section or b"Player connected: MSV040A" in section:
        raise ValueError("ambiguous synthetic login in the retail window")
    failure = entry.get("failure")
    if failure == "before-routing":
        if markers or re.search(rb"\b(?:client|protocol)=\d+\b", section):
            raise ValueError("unexpected player traffic before routing")
    elif failure is not None or not re.search(rf"\b(?:client|protocol)={protocol}\b".encode(), section):
        raise ValueError("missing retail routing log")
    via = entry.get("via", "direct")
    control = None
    if via == "status-control":
        log = run / "status-trial.log"
        lines = log.read_text(encoding="utf-8").splitlines()
        match = re.fullmatch(r"ready loopback (\d+) to (\d+)", lines[0]) if lines else None
        if (not match or int(match[2]) != receipt["port"] or not re.fullmatch(r"closed [1-9]\d*", lines[-1])
                or "empty pong supplemented 1" not in lines):
            raise ValueError("unverified server list control")
        control = {"log": digest(log), "port": int(match[1]), "supplemented": int(lines[-1].split()[1])}
    elif via == "join-control":
        log = run / "join-control.log"
        lines = log.read_text(encoding="utf-8").splitlines()
        match = re.fullmatch(r"listen (\d+) native (\d+)", lines[0]) if lines else None
        if (not match or int(match[2]) != receipt["port"] or lines[-1] != "closed"
                or not any(re.fullmatch(r"GET 200 [1-9]\d* query", line) for line in lines)
                or not any(re.fullmatch(r"POST 200 [1-9]\d* bare", line) for line in lines)):
            raise ValueError("unverified NetherNet control")
        control = {"log": digest(log), "port": int(match[1])}
    joined = markers == [b"Player connected:", b"Player Spawned:", b"Player disconnected:"]
    shots = {name(k): digest(lab / "retail-ui" / f"{name(k)}.png") for k in entry["screenshots"]}
    if not shots:
        raise ValueError("supply a reviewed screenshot for each retail attempt")
    attempt = {"status": "passed" if joined else "failed", "protocol": protocol, "build": entry["build"],
               "source": entry["revision"], "via": via, "control": control, "failure": failure,
               "client_executable": entry.get("client_executable"),
               "observed": [name(k) for k in entry["observed"]], "server_bytes": [start, end],
               "section_sha256": hashlib.sha256(section).hexdigest(), "screenshots": shots, "run": receipt}
    check_retail_path(attempt)
    return attempt


def check_retail_path(attempt: dict):
    start, end = attempt["server_bytes"]
    via, control = attempt["via"], attempt["control"]
    failure = attempt["failure"]
    if failure == "before-routing":
        if attempt["status"] != "failed" or via != "direct":
            raise ValueError("a pre-routing failure cannot prove admission")
    elif failure is not None or start == end:
        raise ValueError("missing retail log interval")
    executable = attempt.get("client_executable")
    if executable is not None and (executable.get("distribution") not in ("levilauncher", "windows")
            or executable.get("signature") not in ("Valid", "HashMismatch")
            or not re.fullmatch(r"[0-9a-f]{64}", executable.get("sha256", ""))):
        raise ValueError("invalid client provenance")
    if via in ("status-control", "join-control"):
        if (not control or (attempt["protocol"] == 2259) != (via == "join-control")
                or not re.fullmatch(r"[0-9a-f]{64}", control["log"])
                or not 0 < control["port"] <= 65535 or control["port"] == attempt["run"]["port"]
                or (via == "status-control" and control["supplemented"] < 1)):
            raise ValueError("invalid server list control")
    elif via != "direct" or control is not None:
        raise ValueError("unrecognized retail path")


def same_candidate(host: dict, attempt: dict) -> bool:
    server, run = host["server"], attempt["run"]
    if (not server or host["source"] != attempt["source"]
            or server["archive_sha256"] != run["archive_sha256"]):
        return False
    root = host["target"]["install"] + "/MagicStar/"
    required = ("MagicStar.dll", "LegacyLogin.dll", "manifest.json", "config/start-game.definitions",
                "config/" + COMPONENTS)
    files = run["files"]
    return (files.get(root + "config/" + COMPONENTS) == COMPONENT_DIGEST
            and files.get(root + "config/start-game.definitions") == DIGEST
            and all(files.get(root + k) and files[root + k] == server["files"].get(root + k) for k in required)
            and files.get(root + "msrak.dll") == server["files"].get(root + "msrak.dll"))


def roster_observation(lab: Path, target, spec: dict, attempts: list[dict]) -> dict:
    # Keep the native observer out of the solo retail count. The earlier
    # diagnostic reader prints shapes before the regular packet trace hook.
    run = name(spec["run"])
    receipt = next(r["run"] for r in attempts if r["run"]["run"] == run and r["protocol"] == 712)
    start, end = spec["server_bytes"]
    if not 0 <= start < end <= receipt["server_bytes"]:
        raise ValueError("invalid roster interval")
    span = (lab / run / "server.log").read_bytes()[start:end]
    if not re.search(rb"\bclient=712\b", span):
        raise ValueError("missing Windows client")
    actor = f"MSV040A{target.protocol}".encode()
    steps = [(event, player == actor) for event, player in re.findall(
        rb"Player (connected|Spawned|disconnected): ([^,\s]+)", span)]
    peer = [(b"connected", True), (b"Spawned", True), (b"disconnected", True)]
    before_spawn = [(b"connected", False), *peer]
    after_spawn = [(b"connected", False), (b"Spawned", False), *peer, (b"disconnected", False)]
    if steps not in (before_spawn, after_spawn):
        raise ValueError("unexpected interleaving of the retail client and observer")
    folder = lab / name(spec["diagnostic"])
    capture = name(spec["capture"])
    log = folder / f"{capture}.log"
    events = log.read_text(encoding="utf-8", errors="replace")
    trace = folder / capture / "packets.csv"
    with trace.open(newline="") as stream:
        remote = [int(row["bytes"]) for row in csv.DictReader(stream)
                  if row["direction"] == "down" and row["id"] == "12"]
    shapes = [tuple(map(int, row)) for row in re.findall(r"^shape (\d+) (\d+) (\d+)$", events, re.M)]
    rejected = list(map(int, re.findall(r"^roster_decode_failed (\d+)$", events, re.M)))
    if not re.search(rf"^spawn {target.protocol} \d+$", events, re.M) or not (shapes or rejected):
        raise ValueError("incomplete native observer log")
    passed = (steps == after_spawn and not decode_error(events) and remote and
              any(entries == 2 for _, entries, _ in shapes) and all(left == 0 for _, _, left in shapes)
              and re.search(r"^peer \d+$", events, re.M) and re.search(r"^soak_done \d+$", events, re.M))
    return {"status": "passed" if passed else "failed", "run": run, "archive": receipt["archive_sha256"],
            "server_bytes": [start, end], "section_sha256": hashlib.sha256(span).hexdigest(),
            "observer": target.protocol, "client": 712, "spawned": steps == after_spawn,
            "reader": digest(folder / f"{target.protocol}.exe"), "source": digest(folder / f"{target.protocol}.go"),
            "trace": digest(trace), "events": digest(log), "add_player_bytes": remote,
            "roster": [{"bytes": size, "entries": entries, "remaining": left} for size, entries, left in shapes],
            "rejected_bytes": rejected, "screenshots": {
                name(k): digest(lab / "retail-ui" / f"{name(k)}.png") for k in spec["screenshots"]}}


def tick_rounds(host: int, client: int):
    for index in range(1, 6):
        yield index, (host, client) if index % 2 else (client, host)


def ticks(run: Path, label: str, host: int, client: int) -> dict:
    samples = []
    for index, versions in tick_rounds(host, client):
        for version in versions:
            folder = run / f"{label}-{index}-p{version}-ticks"
            if not (folder / "exit.json").is_file():
                return {"status": "blocked" if samples else "not-run", "samples": samples}
            if not (folder / "ticks.json").is_file():
                interrupted, _, _ = records(folder, version, "soak")
                return {"status": "failed", "samples": samples, "interrupted": interrupted}
            proof, events, trace = records(folder, version, "soak")
            details = read_json(folder / "ticks.json")
            archive = folder / ARCHIVE
            checked(archive, details["capture"])
            first, last = proof["server_bytes"]
            section = (run / "server.log").read_bytes()[first:last].decode("utf-8", "replace")
            duration, _ = parse_capture(section)
            # Only a peer joining before stopcapture affects the measured
            # interval. The probe remains connected for several more seconds.
            population = section.partition("Diagnostics capture stopped")[0]
            if (duration != details["duration"] or details["stats"]["samples"] < 180
                    or not re.search(r"There are 1/\d+ players online", population)
                    or population.count("Player connected:") != 1 or "Player disconnected:" in population
                    or f"MSV040A{version}" not in population
                    or details["protocol"] != version or details["host"] != host or proof["code"] or decode_error(events)
                    or "soak_done" not in events or "spawn " not in events
                    or not any(row["direction"] == "up" and row["id"] == "144" for row in trace)
                    or details["stats"] != capture_summary(archive.read_bytes())):
                raise ValueError("invalid tick evidence")
            samples.append({"trial": index, "case": proof, **details})
    return tick_summary(samples, host, client)


def tick_summary(samples: list[dict], host: int, client: int) -> dict:
    expected = [(i, p) for i, order in tick_rounds(host, client) for p in order]
    if [(s["trial"], s["protocol"]) for s in samples] != expected:
        raise ValueError("incomplete or reordered tick trials")
    last_end = None
    for sample in samples:
        case = sample["case"]
        start, end = (datetime.fromisoformat(case[k]) for k in ("start", "end"))
        if (sample["host"] != host or sample["stats"]["samples"] < 180 or case["code"] or not case["spawn"]
                or start >= end or (last_end is not None and last_end > start)):
            raise ValueError("invalid tick sample or overlapping sessions")
        last_end = end
        if ("memory_samples" in sample or "sampled_peak_bytes" in sample) and (
                memory_peaks(sample.get("memory_samples", [])) != sample.get("sampled_peak_bytes")):
            raise ValueError("inconsistent memory peak")
    summaries = {}
    for protocol in (host, client):
        runs = [sample["stats"] for sample in samples if sample["protocol"] == protocol]
        summaries[str(protocol)] = {metric: statistics.median(row[metric] for row in runs)
                                    for metric in ("medianMs", "p95Ms", "meanMs")}
        if all("sampled_peak_bytes" in s for s in samples):
            peaks = [s["sampled_peak_bytes"] for s in samples if s["protocol"] == protocol]
            summaries[str(protocol)]["sampled_peak_bytes"] = {
                metric: statistics.median(p[metric] for p in peaks) for metric in ("private", "working_set")}
    native = summaries[str(host)]["p95Ms"]
    translated = summaries[str(client)]["p95Ms"]
    return {"status": "passed", "samples": samples, "medians": summaries,
            "p95_ratio": round(translated / native, 3) if native else None}


def outcome(attempts: list[dict]) -> str:
    if not attempts:
        return "not-run"
    last = attempts[-1]["status"]
    if last == "passed" and any(t["status"] == "failed" for t in attempts[:-1]):
        return "retested"
    return last


def attempts(run: Path, client: int, labels: list[str], check) -> list[dict]:
    candidates = [check(run, name(label), client) for label in labels]
    complete = [record for record in candidates if record["status"] != "not-run"]
    complete.sort(key=lambda x: (x.get("world") or x["play"])["start"])
    return complete


def route_record(run: Path | None, version: int, profile, labels: list[str], replay: dict, retail: list[dict],
                 server: dict | None = None, nethernet: dict | None = None) -> dict:
    trade = attempts(run, version, labels, live_case) if run else []
    world = attempts(run, version, labels, world_case) if run else []
    return {"client": version, "patch": VERSIONS[version],
            "native": version == profile.protocol, "replay": replay,
            "trade_attempts": trade, "world_attempts": world, "nethernet": nethernet,
            **route_summary(version, replay["reader"]["probe"], trade, world, retail, server, nethernet)}


def probe_summary(version: int, probe: str, trade: list[dict], world: list[dict], server: dict | None) -> dict:
    for trials in (trade, world):
        for trial in trials:
            if trial["status"] != ("failed" if trial["missing_or_failed"] else "passed"):
                raise ValueError("inconsistent gameplay verdict")
            if trial["status"] == "passed" and any(
                    not value for value in trial["observations"].values() if isinstance(value, bool)):
                raise ValueError("missing gameplay observation")
    metrics = world[-1]["observations"] if world else {}
    score, hud = metrics.get("score_messages", 0), metrics.get("hud_messages", 0)
    controls = (("passed" if min(score, hud) >= 2 and metrics.get("clean_decode") else "failed")
                if score or hud else "not-run")
    traces = [p for t in trade for p in (t["play"], t["return"]) if p] + [w["world"] for w in world]
    # A control using another module can demonstrate an explicit BDS
    # rejection. Never credit it with admission or successful gameplay.
    controls_rejected = []
    for case in traces:
        if case["probe"] != probe:
            if case["spawn"] or case.get("start_game") or case.get("disconnect_reason") is None:
                raise ValueError("different probe in the replay and live test")
            controls_rejected.append({"case": case["case"], "probe": case["probe"],
                                      "reason": case["disconnect_reason"]})
    if not traces:
        connection = "not-run"
    elif any(p.get("network_settings") and p.get("start_game") and p["spawn"] for p in traces):
        connection = "passed"
    elif (version == 2259 and server and "mods/MagicStar/msrak.dll" in server["files"]
          and all(p.get("settings_request_only") and p.get("status_before_settings") == 1 and
                  not p["spawn"] and not p["start_game"] for p in traces)):
        # The managed 2660 build reserves 2259 for NetherNet. Count only the
        # exact RakNet refusal, never a timeout or a failed login.
        connection = "expected-rejection"
    else:
        connection = "failed"
    initialized = [p for p in traces if p.get("start_game")]
    packs = ("passed" if all(p.get("pack_exchange") for p in initialized) else "failed") if initialized else "blocked"
    # A denied transport is a connection failure. It cannot tell us whether
    # a gameplay operation on another transport would work.
    transaction = outcome(trade) if not trade or any(t["play"]["spawn"] for t in trade) else "blocked"
    interaction = outcome(world) if not world or any(t["world"]["spawn"] for t in world) else "blocked"
    return {"admission": connection, "resource_packs": packs, "transaction": transaction,
            "interaction": interaction, "scoreboard_hud": "blocked" if interaction == "blocked" else controls,
            "rejected_controls": controls_rejected}


def route_summary(version: int, probe: str, trade: list[dict], world: list[dict], retail: list[dict],
                  server: dict | None = None, nethernet: dict | None = None) -> dict:
    retail_runs = [s for s in retail if s["protocol"] == version and s.get("via", "direct") == "direct"]
    online = [s for s in retail_runs if s["run"]["access"] == "online"]
    gameplay = probe_summary(version, probe, trade, world, server)
    raknet_status = gameplay.pop("admission")
    nethernet_status = "not-run"
    transport = "raknet"
    if nethernet and nethernet.get("reason") == "no-signaling-listener":
        if version != 2259 or retail_runs:
            raise ValueError("incompatible blocked NetherNet route")
        nethernet_status = "blocked"
    elif nethernet:
        if (version != 2259 or not server or
                raknet_status != ("expected-rejection" if "mods/MagicStar/msrak.dll" in server["files"] else "passed")):
            raise ValueError("NetherNet supplement requires a witnessed primary route")
        # Prefer the retail transport when it admitted the probe. If signaling
        # failed, the other socket can prove only its own gameplay.
        alternate = probe_summary(version, nethernet["reader"]["files"]["2259.exe"],
                                  nethernet["trade_attempts"], nethernet["world_attempts"], None)
        nethernet_status = alternate.pop("admission")
        if nethernet_status == "passed" or raknet_status != "passed":
            transport, gameplay = "nethernet", alternate
    return {"raknet_probe": raknet_status, "nethernet_probe": nethernet_status,
            "gameplay_transport": transport, **gameplay,
            "retail_entry": "NetherNet" if version == 2259 else "RakNet",
            "retail": outcome(retail_runs) if retail_runs else "blocked",
            "online": outcome(online) if online else "blocked",
            "device_reason": retail_runs[-1].get("failure") if retail_runs else (
                "no-signaling-listener" if nethernet_status == "blocked" else
                "nethernet-client-unverified" if version == 2259 else "no-matching-retail-observation")}


def check_nethernet(host: dict, sample: dict, reader: dict):
    run = sample["run"]
    if sample.get("reason") == "no-signaling-listener":
        if (not same_candidate(host, sample) or not run["clean_exit"] or run["access"] != "online"
                or run["network"] != network_settings(Access.ONLINE, Transport.NETHERNET, run["port"])
                or not re.fullmatch(r"[a-f0-9]{64}", sample["query_log"])
                or set(sample) != {"source", "run", "reason", "query_log"}):
            raise ValueError("unverified signaling limitation")
        return
    if (not same_candidate(host, sample) or not run["clean_exit"] or run["access"] != "probes"
            or run["network"] != network_settings(Access.PROBES, Transport.NETHERNET, run["port"])):
        raise ValueError("NetherNet deployment mismatch")
    verify_signaling(run["signaling"], run["port"], run.get("join_port", 0))
    files = sample["reader"]["files"]
    if (any(files[key] != reader["files"][key] for key in ("go.mod", "go.sum", "version.go"))
            or files["2259.exe"] == reader["files"]["2259.exe"]):
        raise ValueError("NetherNet probe provenance mismatch")


def nethernet_trial(lab: Path, target, archive: Path, host: dict, spec: dict, reader: dict) -> dict:
    run = lab / name(spec["run"])
    if spec.get("reason") == "no-signaling-listener":
        receipt, started, raw, transport = verified_launch(run, target, archive, "online")
        log = lab / f"{run.name}-session.log"
        trace = log.read_bytes()
        query = f"Get-NetTCPConnection -State Listen -OwningProcess {started['pid']} |".encode()
        if (transport != Transport.NETHERNET or started.get("join_port") or (run / "listeners.json").exists()
                or b"Player connected:" in raw or query not in trace
                or b"CmdletizationQuery_NotFound,Get-NetTCPConnection" not in trace):
            raise ValueError("missing negative listener check")
        sample = {"run": receipt, "source": host["source"], "reason": spec["reason"], "query_log": digest(log)}
        check_nethernet(host, sample, reader)
        return sample
    probe = lab / name(spec["probes"]) / "2259.exe"
    sample = {"run": server_receipt(run, target, archive, "probes"), "source": host["source"],
              "reader": reader_build(probe),
              "trade_attempts": attempts(run, 2259, spec["labels"], live_case),
              "world_attempts": attempts(run, 2259, spec["labels"], world_case)}
    check_nethernet(host, sample, reader)
    if 'd.DialContext(ctx, "nethernet", ' not in probe.with_suffix(".go").read_text(encoding="utf-8"):
        raise ValueError("missing NetherNet dialer")
    return sample


def previous_trial(lab: Path, target, spec: dict) -> dict:
    run = lab / name(spec["run"])
    archive = ROOT / "build/host-candidates" / name(spec["candidate"]) / f"MagicStar-LL-{target.loader}-windows-x64.zip"
    receipt = server_receipt(run, target, archive, "probes")
    history = {"server": receipt, "source": spec["revision"], "trade_exceptions": {}, "world_exceptions": {}}
    for client in CLIENTS:
        for field, check in (("trade_exceptions", live_case), ("world_exceptions", world_case)):
            trials = attempts(run, client, spec["labels"], check)
            if any(t["status"] == "failed" for t in trials):
                history[field][str(client)] = trials
    if spec.get("soak"):
        history["endurance"] = soak_case(run, name(spec["soak"]), tuple(spec["clients"]))
    if spec.get("ticks"):
        history["ticks"] = [ticks(run, name(label), target.protocol, 712) for label in spec["ticks"]]
    return history


def check_preflight(profiles: dict, key: str, checks: dict, server: dict):
    target = profiles[key]
    installed, image = server["files"], checks["image"]
    if (checks["archive"] != server["archive_sha256"] or image["sha256"].upper() != target.sha256
            or image["machine"] != "0x8664" or checks["protocol"] != target.protocol
            or checks["loader"] != target.loader or image["authenticode"] != "Valid"
            or image["publisher"] != "Microsoft Corporation"
            or checks["loader_dll"] != installed[target.install + "/LeviLamina/LeviLamina.dll"]
            or checks["runtime_data"] != installed["bedrock_runtime_data"]):
        raise ValueError("preflight and deployed candidate mismatch")
    for member in ("MagicStar.dll", "LegacyLogin.dll", "manifest.json", "msrak.dll"):
        path = "MagicStar/" + member
        if ((member != "msrak.dll" and not checks["files"].get(path))
                or checks["files"].get(path) != installed.get(target.install + "/" + path)):
            raise ValueError("preflight and installed companions differ")
    rejected = checks["wrong_targets"]
    if (len(rejected) != len(profiles) - 1 or not all(row["error"] for row in rejected)
            or {row["other"] for row in rejected} != profiles.keys() - {key}):
        raise ValueError("missing archive rejection")
    if checks["strict"] == "blocked":
        if checks["checks"] or "manifests" in checks or "metadata" in checks:
            raise ValueError("mixed strict and supporting evidence")
        return
    if checks["strict"] != "manifests_match" or not checks["checks"]:
        raise ValueError("unsupported preflight verdict")
    # A hand-edited aggregate must not elevate a signed historical image to
    # a release match. Repeat the original comparisons without opening BDS.
    pin = ROOT / read_json(ROOT / "config/backends/targets.json")["targets"][key]["image"]
    manifests = checks["manifests"]
    confirmed = compare_declarations(image, checks["metadata"], manifests, target.protocol,
                                     None if pin == PROJECT_PROFILE else pin)
    if (confirmed["outcome"] != "manifests_match" or confirmed["checks"] != checks["checks"]
            or manifests["loader"]["version"] != target.loader
            or manifests["runtime_data"]["version"] != target.runtime):
        raise ValueError("strict preflight cannot be reproduced")


def actor_padding_change(bench: dict, body: bytes) -> dict | None:
    # Only attribute a difference to padding if the two complete measured
    # frame digests can be reproduced by changing just the seven unused bits.
    flags = legacy_delta_flags(body)
    reader = WireReader(body)
    reader.unsigned(64)
    pos = reader.stream.tell()
    frame = bytes([111]) + body
    old = frame[:1 + pos] + (flags & 0x1ff).to_bytes(2, "little") + frame[3 + pos:]
    tables = bench["tables"]
    if flags >> 9 != 0x7f or any(
            hashlib.sha256(value).hexdigest() != tables[path]["actor-delta-111"]["output_sha256"]
            for path, value in (("shared-712", frame), ("reference-712", old))):
        return None
    return {"reference_flags": flags & 0x1ff, "shared_flags": flags}


def collect(lab: Path, config: dict, dest, differences) -> list[dict]:
    profiles = targets()
    if (set(config["hosts"]) != set(profiles) or tuple(VERSIONS) != CLIENTS or len(profiles) != 5
            or len(CLIENTS) != 24):
        raise ValueError("expected five selected hosts and 24 unique client protocols")
    readers = reader_index(read_json(lab / config["readers"]), {t.protocol for t in profiles.values()})
    audit = read_json(lab / config["preflight"]) if config.get("preflight") else {}
    stock = load_stock(lab, config["stock"]) if config.get("stock") else {}
    public = public_tables(lab / config["public_data"]) if config.get("public_data") else {}
    if not stock.keys() <= set(CLIENTS):
        raise ValueError("unexpected standalone protocol")
    costs = {rev: footprint(rev) for rev in {s["revision"] for s in config["hosts"].values()}}
    bundles = []
    for key, target in profiles.items():
        spec = config["hosts"][key]
        run = lab / name(spec["run"]) if spec.get("run") else None
        host = {"target": asdict(target), "source": spec["revision"], "limitations": spec["limitations"],
                "server": None, "retail_attempts": [], "performance": None, "ticks": {"status": "not-run"},
                "paired_trades": {"status": "not-run"}, "endurance": {"status": "not-run"}, "routes": {}}
        cost = costs[host["source"]]
        binding = "shared_world" if target.protocol == 2225 else "common"
        host["porting"] = {"baseline": cost["baseline"], "diff": cost["diff"],
                           "generated_paths": cost["generated_paths"],
                           "binding": binding, "client_checks": cost["native_client_checks"][binding],
                           **cost["core_sites"][str(target.protocol)]}
        if run:
            candidate = ROOT / "build/host-candidates" / name(spec["candidate"])
            archive = candidate / f"MagicStar-LL-{target.loader}-windows-x64.zip"
            host["server"] = server_receipt(run, target, archive, "probes")
            if (host["server"]["network"] or {}).get("transport", "raknet") != "raknet":
                raise ValueError("the primary probe matrix must use RakNet")
            if host["server"]["files"].get(f"{target.install}/MagicStar/config/{COMPONENTS}") != COMPONENT_DIGEST:
                raise ValueError("missing or changed early item definitions")
            host["native_samples"] = source_inventory(lab, config, spec, target, run)
            if audit:
                check_preflight(profiles, key, audit[key], host["server"])
                host["preflight"] = audit[key]
            pair = tuple(spec["clients"])
            if len(pair) != 2 or not set(pair).issubset(CLIENTS):
                raise ValueError("invalid stability pair")
            if spec.get("pair"):
                host["paired_trades"] = paired_case(run, name(spec["pair"]), pair)
            if spec.get("soak"):
                host["endurance"] = soak_case(run, name(spec["soak"]), pair)
            if spec.get("ticks"):
                host["tick_history"] = [ticks(run, name(label), target.protocol, 712)
                                        for label in spec.get("tick_history", [])]
                host["ticks"] = ticks(run, name(spec["ticks"]), target.protocol, 712)
            if spec.get("performance"):
                bench = read_json(lab / spec["performance"])
                verify_benchmark(bench, target.protocol)
                host["performance"] = bench
                if bench["reference"]:
                    sample = lab / config["replay"] / str(target.protocol) / "712/111-01.bin"
                    if sample.is_file() and (change := actor_padding_change(bench, sample.read_bytes())):
                        host["actor_padding"] = change
        host["prior"] = [previous_trial(lab, target, trial) for trial in spec.get("prior", [])]
        for record in spec.get("retail", []):
            observed = retail_observation(lab, target, record)
            observed["same_binary"] = same_candidate(host, observed)
            host["retail_attempts"].append(observed)
        host["roster_observations"] = [roster_observation(lab, target, s, host["retail_attempts"])
                                       for s in spec.get("roster_observations", [])]
        alternate = None
        if run and spec.get("nethernet"):
            alternate = nethernet_trial(lab, target, archive, host, spec["nethernet"],
                                        reader_build(lab / name(config["probes"]) / "2259.exe"))
        for version in CLIENTS:
            replay = replay_proof(lab, config, readers[target.protocol, version], dest)
            route = route_record(run, version, target, spec["labels"], replay,
                                 [r for r in host["retail_attempts"] if r["same_binary"]], host["server"],
                                 alternate if version == 2259 else None)
            directory = lab / config["replay"] / str(target.protocol) / str(version)
            route["standalone"] = compare_capture(stock.get(version), directory, target.protocol, version, differences)
            if run and version in stock:
                route["standalone"]["live"] = [
                    compare_login(stock[version], run, version, trial["play"], comparison=(target.protocol, differences))
                    for trial in route["trade_attempts"]]
            if version in public:
                route["public_projection"] = compare_public(public[version], directory / "162-01.bin")
            if version == 686 and 685 in stock:
                # These client builds share a public schema. A 685 capture
                # is useful as a control, but never counts as a 686 run.
                route["schema_control"] = {"protocol": 685, **compare_login(stock[685], run, version,
                                           route["trade_attempts"][-1]["play"])} if run and route["trade_attempts"] else None
            host["routes"][str(version)] = route
        bundles.append(host)
    return bundles


def performance_lines(hosts: list[dict]) -> list[str]:
    measured = [h for h in hosts if h.get("performance")]
    if not measured:
        return []
    lines = ["## 性能对照", "",
             "下表取每轮 512 批、每批 16 次调用的批均耗时，再取五轮分位数的中位数。"
             "每格为 p50 / p95，单位为纳秒。#111 为实体增量广播的单份包体。"
             "命中和未命中都要与无缓存输出逐字节相同。普通 C++ 分配次数、分配字节、最终帧长度和"
             "每轮结果在各目标 JSON 的 performance 中。帧长不能代表底层所有内存复制。", "",
             "| 服务端 | 路径 | 移动 #144 | 背包 #148 | 实体 #111 | 区块 #174 | 缓存命中 | 缓存未命中 |",
             "| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: |"]
    operations = ("movement-144", "inventory-148", "actor-delta-111", "subchunk-174", "subchunk-hit", "subchunk-miss")
    for host in measured:
        profile = host["performance"]
        for path, table in sorted(profile["tables"].items()):
            timing = [f"{table[k]['p50_ns']:.1f} / {table[k]['p95_ns']:.1f}" if k in table else "—"
                      for k in operations]
            label = ("基线" if path.startswith("reference-") else "共享") + " → " + path.split("-")[-1]
            lines.append("| " + " | ".join([str(profile["host"]), label, *timing]) + " |")
    lines.append("")
    for host in measured:
        profile = host["performance"]
        comparison = profile.get("comparison", {})
        if not comparison:
            continue
        lines.extend([f"协议 {profile['host']} → 712 与重构前 {profile['reference'][:12]} 比较。"
                      "倍率为共享路径 p95 除以基线 p95，超过 1.10 的项目需复核。", "",
                      "| 操作 | 输出相同 | p95 倍率 | 共享 / 基线分配次数 | 共享 / 基线分配字节 |",
                      "| --- | --- | ---: | ---: | ---: |"])
        for op, row in sorted(comparison.items()):
            new = profile["tables"]["shared-712"][op]
            old = profile["tables"]["reference-712"][op]
            lines.append(f"| {op} | {'是' if row['same_output'] else '否'} | {row['p95_ratio']:.3f} | "
                         f"{new['allocations']:g} / {old['allocations']:g} | "
                         f"{new['allocated_bytes']:g} / {old['allocated_bytes']:g} |")
        lines.append("")
        if change := host.get("actor_padding"):
            lines.extend([f"#111 的输出差异已定位到 712 的七个保留位。回放首包的标志从基线 "
                          f"`0x{change['reference_flags']:04X}` 变为共享路径的 `0x{change['shared_flags']:04X}`。"
                          "只清零这七位就能复现基线整帧的 SHA-256，其余字段不变。原版保留位对照见上文。", ""])
    warnings = [h["target"]["loader"] for h in hosts if (h["ticks"].get("p95_ratio") or 0) > 1.10]
    if warnings:
        lines.extend([f"整服诊断中 {', '.join(warnings)} 的 712 路径 p95 比原生高出 10% 以上，"
                      "应保留候选状态并复测。单轮数据和先前尝试均保留在目标 JSON。", ""])
    lines.extend(["其余四个旧后端没有对应的重构前共享实现，只记录当前包体开销和同进程原生对照。"
                  "实服诊断采用一名探针客户端。移动输入、区块和广播的服级负载不能由单包微基准推断。", ""])
    return lines


def online_trade(attempts: list[dict], protocol: int) -> tuple[bool, bool]:
    paid = {}
    restored = False
    for attempt in attempts:
        run = attempt["run"]
        if (attempt["protocol"] != protocol or not attempt["same_binary"] or run["access"] != "online"
                or attempt["status"] != "passed" or attempt.get("via", "direct") != "direct"):
            continue
        events = set(attempt["observed"])
        key = run["run"], attempt["build"], (attempt.get("client_executable") or {}).get("sha256")
        start, end = attempt["server_bytes"]
        if {"leatherworker-offers", "leather-12-to-6", "emerald-8-to-9", "trade-progress"} <= events:
            paid[key] = end
        if (key in paid and paid[key] <= start and
                {"reconnect", "leather-6", "emerald-9", "trade-progress-persisted"} <= events):
            restored = True
    return bool(paid), restored


def trade_lines(hosts: list[dict]) -> list[str]:
    lines = ["## 1.21.20 和 26.70 实机交易与重连", "",
             "前两列包长来自 712 探针最后一次进服，按原版 / 插件服字节数列出。"
             "移动皮革的 #148 只剔除临时栈 ID，#65 只剔除实体 ID。其他字段逐项比较。"
             "实机列单独核对开启在线验证后的截图与进出服日志。成交需从 12 张皮革、8 颗绿宝石"
             "变为 6 张皮革、9 颗绿宝石。重连需在同一进程、同一测试世界、同一客户端版本中保留余额和皮匠交易进度。"
             "712 使用 RakNet，2259 使用 NetherNet。两组实机列只记录游戏内所见，启动器签名状态另列。", "",
             "| LeviLamina | #148 背包响应 | #65 交易事件 | 712 成交 | 712 重连 | 2259 成交 | 2259 重连 |",
             "| --- | --- | --- | --- | --- | --- | --- |"]
    for host in hosts:
        samples = host["routes"]["712"]["standalone"].get("live", [])
        packets = samples[-1].get("merchant", {}) if samples else {}
        columns = []
        for key in ("148-01.bin", "065-01.bin"):
            if entry := packets.get(key):
                match = "一致" if entry["same_after_id_normalization"] else "有差异"
                columns.append(f"{entry['stock_bytes']} / {entry['output_bytes']}，{match}")
            else:
                columns.append("无配对样本")
        for protocol in (712, 2259):
            columns.extend("已核对" if done else "未确认" for done in online_trade(host["retail_attempts"], protocol))
        target = host["target"]
        lines.append(f"| [{target['loader']}]({target['name']}.json) | " + " | ".join(columns) + " |")
    return [*lines, ""]


def overview(hosts: list[dict]) -> list[str]:
    lines = ["## 各目标实测范围", "",
             "每个后端测试 24 组协议。探针玩法要求同一组的资源包、交易重连、方块维度和附加显示均已通过或复测通过。"
             "实机栏只列同包直连、启用在线认证并完成出生的客户端协议号。"
             "双人时长只统计通过验证的两名探针重叠时间。清单匹配仅代表输入通过严格预检。", "",
             "| LeviLamina | BDS | 探针玩法 | 2259 NetherNet 探针 | 在线实机 | 双人时长 | 严格预检 |",
             "| --- | --- | ---: | --- | --- | ---: | --- |"]
    success = {"passed", "retested"}
    for host in hosts:
        target, routes = host["target"], host["routes"]
        verified = sum(all(r[field] in success for field in
                           ("resource_packs", "transaction", "interaction", "scoreboard_hud"))
                       for r in routes.values())
        clients = "、".join(str(r["client"]) for r in routes.values() if r["online"] in success) or "无"
        soak = host["endurance"]
        duration = (f"{soak['estimated_overlap_seconds']:.1f} 秒" if soak["status"] == "passed"
                    else RESULT[soak["status"]])
        preflight = host.get("preflight", {}).get("strict")
        gate = {None: "未测", "blocked": "受阻", "manifests_match": "清单匹配"}[preflight]
        transport = RESULT[routes["2259"]["nethernet_probe"]]
        lines.append(f"| [{target['loader']}]({target['name']}.json) | {target['image']} | {verified}/24 | "
                     f"{transport} | {clients} | {duration} | {gate} |")
    return [*lines, ""]


def markdown(hosts: list[dict], total: int) -> str:
    rows = [r for h in hosts for r in h["routes"].values()]
    passed = lambda key: sum(row[key] in {"passed", "retested"} for row in rows)
    passed_hosts = lambda key: sum(h[key]["status"] == "passed" for h in hosts)
    bodies = sum(r["replay"]["reader"]["bodies"] for r in rows)
    inventory = sum(r["replay"]["deferred"]["inventory"] for r in rows)
    world = sum(r["replay"]["deferred"]["world"] for r in rows)
    compared = [r["standalone"] for r in rows if r["standalone"]["status"] == "compared"]
    partial = [r for r in rows if r["standalone"]["status"] == "partial"]
    matches = sum(r["item_match"] for r in compared)
    ids = sum(all(c["matched"] + c["id_only"] == c["output"] == c["stock"] for c in r["items"].values())
              for r in compared if not r["item_match"])
    live = [s for r in compared for s in r.get("live", []) if s["status"] == "compared"]
    deltas = [s["actor_delta"] for s in compared + live if s.get("actor_delta", {}).get("stock", {}).get("packets")]
    paired_deltas = [d for d in deltas if d["output"]["packets"]]
    padded = sum(all(side["reserved_set"] == side["packets"] for side in d.values()) for d in paired_deltas)
    lines = [
        "# MagicStar 五个后端的 120 组合核验",
        "",
        f"共记录 {total:,} 个包级转换步骤。离线回放和独立解码通过 {sum(r['replay']['status'] == 'passed' for r in rows)}/120，"
        f"探针资源包应答通过 {passed('resource_packs')}/120，交易与重连通过 {passed('transaction')}/120，"
        f"方块和维度通过 {passed('interaction')}/120。"
        f"同一候选包的游戏客户端实测进服通过 {passed('retail')}/120，开启在线验证后进服通过 {passed('online')}/120。",
        "",
        f"双人并发交易和反序重连通过 {passed_hosts('paired_trades')}/5，至少 {MIN_OVERLAP_SECONDS // 60} 分钟双协议同服通过 "
        f"{passed_hosts('endurance')}/5。均为隔离世界的合成探针。实机栏仅记录 Windows 游戏客户端进世界。"
        "同一协议不同补丁没有逐个验证。缺少对应设备或正式传输入口时记为受阻。未测表示没有执行该检查。",
        "",
        *overview(hosts),
        "## 证据范围",
        "",
        "- [逐包记录](packets.csv.gz) 按服务端协议、客户端协议和序号索引。每步含方向、输入摘要、决策和输出摘要。"
        f"独立读包器核对了 {bodies:,} 个下行包体。登录凭据不参与回放。"
        "`pass` 表示原样下发，`project` 表示转换，`match` 表示上行输出与原生输入样本逐字节一致。"
        "旧版移动输入缺少部分字段，只核对转换，未计为逐字节相同。",
        "- `omit` 表示当步不下发，可能正在等待物品表。`prefix` 表示在本次主包前先发送的包。"
        f"本轮暂存了 {inventory} 个背包和交易包、{world} 个世界初始化包。"
        "检查器按组合逐一核对 #162 触发的发送次序，先发暂存的 #11 和 #165，再发 #162，最后按原顺序恢复背包与交易。",
        f"- [原版逐包对照](standalone.csv.gz) 的完整物品表覆盖 {len(compared)}/120 个组合，"
        f"其中 {matches} 组名称、编号、标志和组件都一致，另有 {ids} 组只有物品编号差异。"
        f"{len(partial)} 组只有原版合成配方 #52 对照，不计入物品表覆盖。"
        f"sample 为 replay 时核对转换器输出，其余行比较插件服实发包。具有原版物品表的实服样本共 {len(live)} 次，"
        f"其中 {sum(s['item_match'] for s in live)} 次实测的物品表语义一致。"
        "按包号和同类包序号对齐，记录双方长度、摘要和首个不同字节的偏移。时间、栈 ID、实体和世界不同会产生字节差异。"
        "单侧出现表示该轮没有配对样本。物品表按名称核对标识、标志和带类型的组件，忽略枚举次序。",
        f"- 975 之前的实体增量包 #111，双方均有样本的 {len(paired_deltas)} 次对照中，"
        f"{padded} 次所有包的七个保留位都与原版一致。按每个包的标志独立检查坐标和旋转长度，"
        "不同实体的坐标与角度不要求相同。缺少任一侧的样本不计为通过。"
        "975 起原第十位承载插值完成标志，单测另验其往返语义。",
        "- [读包器清单](clients.json)记录 Go 工具链、协议库版本、是否使用本地模块及构建输入摘要。"
        "客户端版本表示协议组。使用本地模块时，上游版本号只代表基础依赖，不能单独复现测试二进制。",
        "- 原版表只采用有独立 BDS 启停日志和微软签名镜像的样本。JSON 中的 native_samples 来自匹配的 "
        "LeviLamina 原生路径，另行记录启动日志和采样插件摘要。上传、下发和原版对照均不包含登录原文。",
        "- 898 和 26.x 另与固定修订的 CloudburstMC/Data 比较。public_projection 记录共同物品、仅一端具有的物品、"
        "编号差异及组件差异。944 和 2259 沿用连接已公布的编号。客户端新增且服务端没有的物品不会被授权。"
        "686 使用 685 的共用数据作对照。以上均不计入独立原版栏。",
        "- 资源包栏检查空资源包的 #6、#8、#7、#8、#11 顺序及两次不同的确认包体，未测试自定义资源下载。"
        "交易栏要求皮革移出并放回、未付费交易被拒、成交扣款、窗口重开、次数增加、金粒合成及重连核账。"
        "方块栏要求控制台两次验证、下界和主世界的非空地形。附加显示栏同时要求计分板和 HUD 的更新与复原。",
        "- 每份 JSON 的 routes 以客户端协议为键，保留重试、未满足条件、包序列摘要、探针及对应日志字节区间。"
        "实机栏和交易核账只统计同版候选的直连。before-routing 表示客户端未到达协议协商，日志区间可能为空。"
        "status-control 和 join-control 是临时补齐旧公告或 NetherNet 信息的诊断对照，均不计为候选包通过。"
        "join_port 非零时客户端直连同一 BDS 进程内的兼容端口。游戏连接和认证均由原生 BDS 处理。",
        "- 2259 正式客户端需要 NetherNet。回环 RakNet 探针成功不能证明正式入口可达。"
        "带托管入口的 2660 收到 2259 的 RakNet #193 后只回复 #2 状态 1，记为按预期拒绝，不计入进服或玩法通过。"
        "NetherNet 探针成功进服时，优先使用该次的玩法数据。信令失败时，保留其他入口的独立证据。"
        "每格的 gameplay_transport 标示实际采样路径。"
        "在线栏只承认可核对的在线验证实机记录。候选包尚未达到公开发布门槛。",
        "- 26.70 的 LeviLauncher 实例为 1.26.70.3。Windows 对该实例 EXE 的签名核验返回 HashMismatch。"
        "client_executable 保留文件摘要和核验状态。进服记录可证明本机在线认证，不能证明该 EXE 与微软原包一致。",
        "",
    ]
    lines.extend(trade_lines(hosts))
    lines.extend(["## 手写分支与生成数据", "",
                  "下表只统计共享转换和注册表目录中的协议 case 标签、host 的显式等值或不等值判断、"
                  "以该协议为边界的范围判断。每个位置计一次。范围是多版本共用的，不应乘以客户端数。"
                  "最后一列是原生接入文件中的客户端协议字面量判断。2660 的一处负责保留 2259 独立入口。"
                  "JSON 的 porting 列出具体文件和行号。", "",
                  "| 目标 | 原生接入 | 协议标签 | 等值判断 | 范围边界 | 客户端特例 |",
                  "| --- | --- | ---: | ---: | ---: | ---: |"])
    for host in hosts:
        cost = host["porting"]
        module = "SharedWorld" if cost["binding"] == "shared_world" else "backends/host"
        lines.append(f"| {host['target']['name']} | {module} | {len(cost['cases'])} | {len(cost['host_equality'])} | "
                     f"{len(cost['host_threshold'])} | {len(cost['client_checks'])} |")
    lines.extend(["", "下表按各候选的源码提交分别与重构前基线比较。每行是仓库在该修订的完整差异，"
                  "多个后端共用的改动不可相加。各栏依次为涉及的文件数、增加行数、删除行数。"
                  "已退役实验目录包含旧源码、旧表和专项测试，单列以免把整套旧表的移除算成业务代码精简。"
                  "生成数据指当前两份映射头文件及注册表报告，路径见 generated_paths。", "",
                  "| 源码 | 基线 | 目标 | 运行代码 | 生成数据 | 测试与回放 | 已退役实验目录 | 构建、工具和文档 |",
                  "| --- | --- | --- | ---: | ---: | ---: | ---: | ---: |"])
    revisions = {h["source"]: h["porting"] for h in hosts}
    for revision, cost in revisions.items():
        targets_used = "、".join(h["target"]["name"] for h in hosts if h["source"] == revision)
        columns = [revision[:12], cost["baseline"][:12], targets_used]
        for key in ("runtime", "generated", "tests", "retired", "other"):
            changes = cost["diff"].get(key, {"files": 0, "additions": 0, "deletions": 0})
            columns.append(f"{changes['files']} / +{changes['additions']} / -{changes['deletions']}")
        lines.append("| " + " | ".join(columns) + " |")
    lines.append("")
    lines.extend(performance_lines(hosts))
    for h in hosts:
        t = h["target"]
        lines += [f"## LeviLamina {t['loader']} · BDS {t['image']} · 协议 {t['protocol']}", "",
                  f"[目标证据]({t['name']}.json) · 运行数据 {t['runtime']} · 本地源码 {h['source'][:12]}", ""]
        if h["server"]:
            lines.extend([f"候选包 \u0060{h['server']['archive']}\u0060 的 SHA-256 为 \u0060{h['server']['archive_sha256']}\u0060。"
                          f"服务端正常退出{'已确认' if h['server']['clean_exit'] else '未确认'}。", ""])
        if announcement := (h["server"] or {}).get("announcement"):
            lines.extend([f"RakNet 原端口返回 {announcement['bytes']} 字节公告包，"
                          f"两个长度字节与后续 {announcement['text_bytes']} 字节 UTF-8 公告相符。"
                          "另已核对服名非空、协议、GUID 和端口。", ""])
        if verification := h.get("preflight"):
            gate = "清单匹配" if verification["strict"] == "manifests_match" else "受阻"
            lines.extend([f"严格预检{gate}。官方镜像签名和摘要已核实。另四个目标均拒绝此包。", ""])
            supporting = verification.get("supporting", {})
            if source := supporting.get("mojang_source"):
                lines.extend([f"另核对 [Mojang 原始协议目录](https://github.com/Mojang/bedrock-protocol-docs/tree/"
                              f"{source['revision']}/json) 及 {source['packet_count']} 个 {source['minecraft_version']} "
                              "包定义。源码目录和发布版 metadata.zip 分开记录。", ""])
            if supporting.get("outcome") == "legacy_inputs_verified_only":
                lines.extend(["已核对 26.32 的 BDS、加载器和运行数据三个原始 ZIP，安装文件与对应归档成员一致。", ""])
            if metadata := supporting.get("metadata"):
                lines.extend([f"另核对 Mojang 发布的协议 {metadata['protocol']} 元数据，"
                              f"包含 {metadata['packet_count']} 个包定义。", ""])
        if h["limitations"]:
            lines.extend([" ".join(h["limitations"]), ""])
        if h["endurance"].get("clock"):
            soak = h["endurance"]
            lines.extend([f"双人交易与重连{RESULT[h['paired_trades']['status']]}，稳定性{RESULT[soak['status']]}。"
                          f"两个探针同时在线约 {soak['estimated_overlap_seconds']:.1f} 秒，"
                          f"游戏时间估算平均每秒 {soak['clock'].get('tps_mean', '未知')} tick。", ""])
        if h["ticks"]["status"] == "passed":
            stats = h["ticks"]["medians"]
            lines.extend([f"十次实服诊断的 level_tick p95 中位数，原生 {stats[str(t['protocol'])]['p95Ms']} ms，"
                          f"712 为 {stats['712']['p95Ms']} ms。采集完成仅表示样本有效，性能结论另列。", ""])
            if "sampled_peak_bytes" in stats["712"]:
                native = stats[str(t["protocol"])]["sampled_peak_bytes"]
                translated = stats["712"]["sampled_peak_bytes"]
                lines.extend([f"同进程每 250 毫秒采样一次。五轮工作集峰值中位数为原生 "
                              f"{native['working_set'] / 2**20:.1f} MiB、712 {translated['working_set'] / 2**20:.1f} MiB。"
                              f"私有提交量分别为 {native['private'] / 2**20:.1f} 与 {translated['private'] / 2**20:.1f} MiB。"
                              "短于采样间隔的瞬时峰值可能没有记录。", ""])
        if h["prior"]:
            lines.extend(["前序测试的重连异常、复测、额外玩家进入时的计时和实机记录保留在 JSON 的 prior 与 "
                          "retail_attempts 中，与当前候选分开统计。", ""])
        for observation in h.get("roster_observations", []):
            sizes = [s["bytes"] for s in observation["roster"] if s["entries"] == 2]
            detail = (f"完整读取双人列表 {sizes[0]} 字节，另收到 #12 玩家实体"
                      if observation["status"] == "passed" else
                      f"解码未通过，读取器拒绝的列表长度为 {observation['rejected_bytes']}")
            lines.extend([f"1.21.20 Windows 客户端与原生协议探针同服，{observation['run']} 的 #63 {detail}。", ""])
        lines += ["| 客户端 | 协议 | 路径 | 回放 | 原版物品表 | RakNet 探针 | NetherNet 探针 | 资源包 | 交易重连 | 方块维度 | 附加显示 | 实机 | 在线 |",
                  "| --- | ---: | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |"]
        for row in h["routes"].values():
            ref = row["standalone"]
            comparison = {True: "一致", False: "有差异", None: "受阻"}[ref.get("item_match")]
            if comparison == "有差异" and all(
                    c["matched"] + c["id_only"] == c["output"] == c["stock"] for c in ref["items"].values()):
                comparison = "仅编号不同"
            values = [row["patch"], str(row["client"]), "原生" if row["native"] else "跨版",
                      RESULT[row["replay"]["status"]], comparison]
            values.extend(RESULT[row[key]] for key in
                          ("raknet_probe", "nethernet_probe", "resource_packs", "transaction",
                           "interaction", "scoreboard_hud", "retail", "online"))
            lines.append("| " + " | ".join(values) + " |")
        lines.append("")
    return "\n".join(lines)


def generate(manifest: Path, output: Path):
    if output.exists():
        raise FileExistsError(output)
    config = read_json(manifest)
    source = manifest.resolve().parent
    buffer = io.StringIO(newline="")
    writer = csv.writer(buffer, lineterminator="\n")
    writer.writerow(["host", "client", "step", *PACKET_COLUMNS])
    comparisons = io.StringIO(newline="")
    differences = csv.writer(comparisons, lineterminator="\n")
    differences.writerow(COMPARISON_COLUMNS)
    readers = {str(v): reader_build(source / name(config["probes"]) / f"{v}.exe") for v in CLIENTS}
    hosts = collect(source, config, writer, differences)
    text = buffer.getvalue()
    total = text.count("\n") - 1
    if sum(len(h["routes"]) for h in hosts) != 120:
        raise ValueError("incomplete matrix")
    output.mkdir(parents=True)
    write_json(output / "clients.json", readers)
    for h in hosts:
        write_json(output / f"{h['target']['name']}.json", h)
    (output / "packets.csv.gz").write_bytes(gzip.compress(text.encode(), mtime=0))
    (output / "standalone.csv.gz").write_bytes(gzip.compress(comparisons.getvalue().encode(), mtime=0))
    (output / "README.md").write_text(markdown(hosts, total), encoding="utf-8", newline="\n")
    write_json(output / "checksums.json", {p.name: digest(p) for p in output.iterdir() if p.is_file()})
    print("hosts", len(hosts), "routes", len(hosts) * len(CLIENTS), "packets", total)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("manifest", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    generate(args.manifest, args.output)
