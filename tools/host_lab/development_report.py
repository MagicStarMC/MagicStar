"""Validate one isolated development ZIP against a single live BDS run."""

from __future__ import annotations

import argparse
from dataclasses import replace
from datetime import datetime
import json
from pathlib import Path
import re
import sys

from build_probe import CLIENTS_120, RAKNET_CLIENTS
from decode_replay import decode_files
from evidence import checked, decode_error, digest, live_case, read_json, records, world_case
from limited_probe import limit_process
from stock_compare import WireReader, registry_samples

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from build_backend import Target, build_targets
from package_backend import TABLES, verify

# Independent vanilla item and named component counts, checked against stock BDS.
ITEMS = {589: (1296, 59), 594: (1328, 76), 618: (1392, 77), 622: (1392, 77),
         630: (1461, 78), 649: (1499, 78), 662: (1531, 78), 671: (1568, 79)}
SCENARIOS = ("play", "return", "world")


def verify_host(target: Target, launch: dict, stop: dict, log: str, listeners: dict) -> None:
    verify_runtime(target, launch, stop, log)
    if (launch["topology"] != "raknet" or "MagicStar local lab admission enabled" not in log
            or launch["network"] != {"server-ip": "127.0.0.1", "online-mode": "false",
                                     "transport": "raknet", "enable-lan-visibility": "false"}
            or not any(row["LocalPort"] == launch["port"] and row["LocalAddress"] in ("127.0.0.1", "0.0.0.0")
                       for row in listeners["udp"])):
        raise ValueError("requires a cleanly stopped loopback-only probe run")


def verify_runtime(target: Target, launch: dict, stop: dict, log: str) -> None:
    if (stop["clean"] is not True or stop["code"] != 0 or launch["host"] != target.protocol
            or launch["access"] != "probes"):
        raise ValueError("unclean exit, wrong host or wrong access mode")
    abi = (f"MagicStar ABI target: canonical_protocol={target.protocol}, ll_reported_protocol={target.protocol}, "
           f"bds_sha256={target.sha256}, bds_version={target.image}, ll_version={target.loader}, "
           f"ll_reported_version={target.loader}")
    ready = ("MagicStar enabled: canonical p2225" if target.protocol == 2225
             else f"MagicStar host ready protocol={target.protocol} mode=shared")
    if (any(marker not in log for marker in (abi, ready, "MagicStar verified the pinned BDS SHA-256 image",
                                            "Quit correctly"))
            or re.search(r"MagicStar (?:rejected (?:inbound|outbound)|disabled:)", log)):
        raise ValueError("missing host evidence or failed packet conversion")


def registry(directory: Path, version: int, packets: list[dict]) -> dict:
    paths = {}
    for pid in (11, 162, 145):
        entries = [p for p in packets if p["direction"] == "down" and int(p["id"]) == pid]
        if not entries or entries[0]["index"] != "1":
            raise ValueError(f"missing first packet {pid}")
        name = f"{pid:03d}-01.bin"
        paths[name] = directory / "wire" / ("down-" + name)
        checked(paths[name], entries[0]["sha256"])
    tables = registry_samples(paths, version)
    if version in ITEMS:
        if (len(tables["embedded"]), len(tables["components"])) != ITEMS[version]:
            raise ValueError("wrong 1.20 registry cardinality")
    elif version in (818, 819) and (len(tables["registry"]) != (1816 if version == 818 else 1817) or
          ("minecraft:music_disc_lava_chicken" in tables["registry"]) != (version == 819)):
        raise ValueError("wrong 1.21.9x disc registry")
    elif version not in (818, 819):
        reference = read_json(Path(__file__).resolve().parents[2] / "docs/evidence/1.3.0-dev.1/bootstrap-819.json")
        row = reference["sharedCore"][str(version)]
        if any(len(entries) != row[key]["projected"] for key, entries in tables.items()):
            raise ValueError("819 live item counts differ from the reviewed projection")
    return {key: len(value) for key, value in tables.items()}


def downstream(wire: Path, packets: list[dict], scenario: str) -> list[str]:
    """Match probe.go.in's retention policy, including digest-only private packets."""
    names = []
    for row in packets:
        pid, index = int(row["id"]), int(row["index"])
        if row["direction"] != "down" or index > 16 or pid in (9, 10, 12, 63, 93):
            continue
        if pid in (58, 174) and index > 2:
            continue
        if pid in (11, 52, 76, 122, 145, 162, 198) and (index > 1 or scenario == "return"):
            continue
        name = f"down-{pid:03d}-{index:02d}.bin"
        path = wire / name
        if not path.is_file() or path.stat().st_size != int(row["bytes"]):
            raise ValueError("missing or truncated downstream packet: " + name)
        checked(path, row["sha256"])
        names.append(name)
    if set(names) != {f.name for f in wire.glob("down-*.bin")}:
        raise ValueError("unexpected downstream packet")
    return names


def legacy_position(reader: WireReader) -> tuple[int, int, int]:
    # Only Y is a raw 32-bit varuint here. Negative heights retain their sign bit.
    x = reader.scalar("i")
    y = reader.unsigned()
    return x, y if y < 1 << 31 else y - (1 << 32), reader.scalar("i")


def signed_position(reader: WireReader) -> tuple[int, int, int]:
    return reader.scalar("i"), reader.scalar("i"), reader.scalar("i")


def batch_changes(body: bytes, position=legacy_position) -> list[tuple[tuple[int, int, int], int]]:
    reader = WireReader(body)
    origin = position(reader)
    if any(n % 16 for n in origin):
        raise ValueError("unaligned #172 subchunk origin")
    changes = []
    for layer in (0, 1):
        count = reader.unsigned()
        if count > 65536:
            raise ValueError("oversized block change batch")
        for _ in range(count):
            point = position(reader)
            if not all(0 <= n - base < 16 for n, base in zip(point, origin, strict=True)):
                raise ValueError("#172 update outside subchunk")
            state = reader.unsigned()
            reader.unsigned()  # Flags.
            reader.unsigned(64)
            reader.unsigned()
            if layer == 0:
                changes.append((point, state))
    if reader.stream.read(1):
        raise ValueError("trailing #172 bytes")
    return changes


def check_world_updates(wire: Path, names: list[str], events: str, version: int = 819) -> None:
    position = signed_position if version > 924 else legacy_position
    target = (2, -59, 0)
    received = []
    for name in names:
        if name.startswith("down-172-"):
            for point, state in batch_changes((wire / name).read_bytes(), position):
                if point == target:
                    received.append((172, state))
        elif name.startswith("down-021-"):
            reader = WireReader((wire / name).read_bytes())
            pos, state = position(reader), reader.unsigned()
            reader.unsigned()
            if reader.unsigned() == 0 and pos == target:
                received.append((21, state))
            if reader.stream.read(1):
                raise ValueError("trailing #21 bytes")
    if re.search(r"^world_update\b", events, re.M):
        reported = [(int(pid), int(state)) for pid, state in re.findall(
            r"^world_update (\d+) (\d+)$", events, re.M)]
    else:
        # Archived probes only reacted to #21. Check their state changes too.
        reported = [(21, int(state)) for state in re.findall(r"^(?:block|break)_change (\d+)$", events, re.M)]
    # The controller may already have cleared this position during setup. A
    # matching air update before placement cannot establish that the block broke.
    remaining = iter(received)
    if not all(change in remaining for change in reported):
        raise ValueError("reported block change missing or out of order on the primary layer at the test position")


def acacia_errors(version: int, scenario: str, events: str) -> list[str]:
    item, block = (5, 0x764C339D) if version <= 622 else (-742, 0xC48C5ED4)
    if scenario == "play":
        required = (r"response -17 0", r"response -19 0", r"ack -19 12 0 4 [1-9]\d*",
                    r"acacia_crafted [1-9]\d*")
    else:
        stack = rf"block_item {item} {block} 0 4"
        required = (stack, r"inventory 4 minecraft:acacia_log 1 [1-9]\d*") if scenario == "return" else (
            stack, "wood_ready", rf"block_change {block}")
    if not all(re.search("^" + event + "$", events, re.M) for event in required):
        return ["acacia-" + scenario]
    return []


def session_errors(directory: Path, version: int, proof: dict, events: str, packets: list[dict]) -> list[str]:
    first = packets[0] if packets else None
    if first and (first["direction"], first["id"], first["bytes"]) != ("up", "193", "4"):
        raise ValueError("unexpected first packet")
    if first:
        request = directory / "wire/up-193-01.bin"
        checked(request, first["sha256"])
        if request.read_bytes() != version.to_bytes(4, "big"):
            raise ValueError("wire version differs from the case label")
    errors = [key for key in ("network_settings", "pack_exchange", "start_game", "spawn")
              if not proof.get(key)]
    begin, end = proof["server_bytes"]
    with (directory.parent / "server.log").open("rb") as stream:
        stream.seek(begin)
        section = stream.read(end - begin)
    if len(section) != end - begin:
        raise ValueError("case refers to missing server output")
    if not re.search(rb"Player Spawned: MSV040A" + str(version).encode() + rb"\b", section):
        errors.append("server-spawn")
    if proof["code"] or decode_error(events) or re.search(r"^packet \d+:", events, re.M):
        errors.append("probe-or-decoder")
    if not proof.get("player_list", {}).get("complete"):
        errors.append("roster")
    if not any(p["direction"] == "up" and p["id"] == "113" for p in packets):
        errors.append("initialization")
    return errors


def summarize(root: Path, version: int, launch: dict, stop: dict, probes: Path) -> dict:
    labels = {}
    times = {}
    probe = None
    attempts = []
    for scenario in SCENARIOS:
        suffix = f"-p{version}-{scenario}"
        folders = sorted(root.glob("*" + suffix), key=lambda d: read_json(d / "case.json")["started"])
        for directory in folders:
            case = read_json(directory / "case.json")
            label = directory.name.removesuffix(suffix)
            if (not re.fullmatch(r"[a-z0-9-]{1,32}", label) or case["server_pid"] != launch["pid"]
                    or case["transport"] != "raknet" or case["port"] != launch["port"]):
                raise ValueError("scenario belongs to another server or transport")
            proof, events, packets = records(directory, version, scenario)
            if not (datetime.fromisoformat(launch["started"]) <= datetime.fromisoformat(proof["start"])
                    <= datetime.fromisoformat(proof["end"]) <= datetime.fromisoformat(stop["ended"])):
                raise ValueError("scenario not within server lifetime")
            if not re.fullmatch("[0-9a-f]{64}", proof["probe"]) or (probe and probe != proof["probe"]):
                raise ValueError("invalid or changed client")
            reader = probes / f"{version}.exe"
            if probe is None:
                probe = checked(reader, proof["probe"])
            errors = session_errors(directory, version, proof, events, packets)
            if scenario == "world":
                errors.extend(world_case(root, label, version)["missing_or_failed"])
            if version in CLIENTS_120:
                errors.extend(acacia_errors(version, scenario, events))
            wire = directory / "wire"
            names = downstream(wire, packets, scenario)
            check_world_updates(wire, names, events, version)
            diagnostics = decode_files(reader, wire, names) if names else ["no retained packets"]
            if diagnostics:
                errors.append("packet-reader")
            attempt = dict(case=directory.name, events=proof["events"], trace=proof.get("trace"),
                           bodies=len(names), reader_errors=diagnostics,
                           packets=proof.get("sampled_packets", 0), checks_failed=sorted(set(errors)))
            if "disconnect_reason" in proof and version >= 622:
                attempt["disconnect_reason"] = proof["disconnect_reason"]
            if not errors:
                labels[scenario] = label
                times[scenario] = (datetime.fromisoformat(proof["start"]), datetime.fromisoformat(proof["end"]))
                if scenario == "play":
                    attempt["items"] = registry(directory, version, packets)
            attempts.append(attempt)
    missing = [s for s in SCENARIOS if s not in labels]
    if "play" in labels and "return" in labels:
        if times["return"][0] < times["play"][1]:
            raise ValueError("reconnect precedes the transaction")
        played = live_case(root, labels["play"], version, return_label=labels["return"])
        missing.extend(played["missing_or_failed"])
    status = "incomplete" if missing else "passed"
    if not missing and len(attempts) > len(SCENARIOS):
        status = "passed-after-retry"
    return dict(protocol=version, status=status, missing=missing, probe=probe, attempts=attempts)


def report(archive: Path, root: Path, probes: Path, *, version=None) -> dict:
    launch, stop = read_json(root / "launch.json"), read_json(root / "exit.json")
    target = build_targets()[launch["target"]]
    if version is not None:
        if version != "1.3.0-dev.1" or target.protocol != 819:
            raise ValueError("unexpected expansion profile")
        target = replace(target, version=version)
    receipt = verify(target, archive)
    server = checked(root / "server.log", stop["log_sha256"])
    log = (root / "server.log").read_text(encoding="utf-8", errors="replace")
    verify_host(target, launch, stop, log, read_json(root / "listeners.json"))
    for name, checksum in receipt["files"].items():
        if name.endswith((".dll", ".bin", ".definitions", "manifest.json")):
            if launch["files"].get(target.install + "/" + name) != checksum:
                raise ValueError("loaded plugin differs from ZIP: " + name)
    versions = CLIENTS_120
    if target.protocol == 819:
        versions = RAKNET_CLIENTS if TABLES.keys() <= receipt["files"].keys() else (818, 819)
    return dict(host=target.protocol, bds=target.image, loader=target.loader, mode="synthetic-raknet",
                archive=digest(archive), bds_sha256=target.sha256, server_log=server,
                listeners=digest(root / "listeners.json"), exit=digest(root / "exit.json"),
                launch=digest(root / "launch.json"),
                clients=[summarize(root, v, launch, stop, probes.resolve(strict=True)) for v in versions])


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("archive", type=Path)
    parser.add_argument("run", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--probes", type=Path, required=True, help="trusted local executables used in the run")
    parser.add_argument("--version", choices=["1.3.0-dev.1"], help="verify the expanded 1.4.4 build")
    args = parser.parse_args()
    job = limit_process()
    result = report(args.archive, args.run, args.probes, version=args.version)
    with args.output.open("x", encoding="utf-8", newline="\n") as stream:
        json.dump(result, stream, sort_keys=True, indent=2)
        stream.write("\n")
    for row in result["clients"]:
        print(row["protocol"], row["status"], *row["missing"])
    sys.exit(int(any(row["missing"] for row in result["clients"])))
