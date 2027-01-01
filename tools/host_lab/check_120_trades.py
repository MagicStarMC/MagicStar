"""Check complete villager windows on live 1.20 connections and replay native offers."""

import argparse
import csv
from hashlib import sha256
import json
from pathlib import Path

from build_probe import CLIENTS_120
from decode_replay import verify_bodies
from paired_120_report import read_packets
from development_report import build_targets, downstream, session_errors, verify_host
from evidence import checked, digest, gameplay, read_json, records
from limited_probe import limit_process
from run_world import PROFESSIONS
from stock_compare import WireReader, embedded_registry
from generate_120_variants import PINS, state_id, variant_ranges


def window(body: bytes, profession: str) -> tuple[bytes, dict]:
    if not 2 <= len(body) <= 8 * 1024 * 1024 or body[1] != 15:
        raise ValueError("invalid merchant window")
    reader = WireReader(body)
    reader.take(2)
    reader.unsigned()
    reader.unsigned()
    reader.unsigned(64)
    reader.unsigned(64)
    suffix = {"armorer": "armor", "leatherworker": "leather", "toolsmith": "tool", "weaponsmith": "weapon"}
    if reader.text() != "entity.villager." + suffix.get(profession, profession):
        raise ValueError("merchant type differs from the probe label")
    if max(reader.take(2)) > 1:
        raise ValueError("invalid trade flags")
    prefix = body[:reader.stream.tell()]
    root = reader.root()
    tag, (kind, recipes) = root["Recipes"]
    if (tag, kind) != (9, 10) or not 1 <= len(recipes) <= 1024:
        raise ValueError("invalid offer list")
    ids = set()
    for recipe in recipes:
        tag, number = recipe["netId"]
        if tag != 3 or number < 1 or number in ids:
            raise ValueError("invalid or duplicate trade network ID")
        ids.add(number)
    return prefix, root


def stacks(root: dict):
    for recipe in root["Recipes"][1][1]:
        for slot in ("buyA", "buyB", "sell"):
            if slot == "buyB" and slot not in recipe:
                continue
            tag, item = recipe[slot]
            if tag != 10 or item["Name"][0] != 8 or item["Count"][0] != 1 or item["Damage"][0] != 2:
                raise ValueError("incomplete offer stack")
            yield item


def check_names(root: dict, protocol: int, names: dict) -> None:
    for stack in stacks(root):
        name = stack["Name"][1]
        if name not in names:
            raise ValueError(f"unannounced merchant item {protocol} {name}")
        if "Block" in stack:
            block = stack["Block"][1]
            if block["version"] != (3, PINS[protocol][3]):
                raise ValueError("unexpected block palette version")


def expected_offer(root: dict, job: str, protocol: int) -> None:
    if job == "leatherworker":
        scute = "minecraft:scute" if protocol <= 630 else "minecraft:turtle_scute"
        if not any(item["Name"][1] == scute for item in stacks(root)):
            raise ValueError("missing turtle scute offer")
    if job == "mason":
        for item in stacks(root):
            if item["Name"][1] != "minecraft:stonebrick":
                continue
            block = item["Block"][1]
            if block["name"] == item["Name"] and block["states"] == (10, {"stone_brick_type": (8, "chiseled")}):
                return
        raise ValueError("missing chiseled stone brick offer")


def compare(source: bytes, output: bytes, profession: str, protocol: int, names: dict, variants: dict) -> int:
    prefix, root = window(source, profession)
    received, converted = window(output, profession)
    check_names(converted, protocol, names)
    # Reconstruct the expected semantic change independently of the C++ packet writer.
    # Dict equality includes every typed field, price, stack tag, ID and recipe position.
    for stack in stacks(root):
        name = stack["Name"][1]
        if name == "minecraft:turtle_scute" and protocol <= 630:
            stack["Name"] = (8, "minecraft:scute")
        if "Block" not in stack:
            continue
        block = stack["Block"][1]
        block["version"] = (3, PINS[protocol][3])
        if row := variants.get((protocol, name)):
            original, target, legacy, states = row
            if block["name"] != (8, name) or state_id(name, block["states"][1]) != original:
                raise ValueError("unexpected native block stack")
            stack["Name"] = block["name"] = (8, legacy)
            block["states"] = (10, WireReader(states).value(10))
            if state_id(legacy, block["states"][1]) != target:
                raise ValueError("legacy state disagrees with inventory")
    if received != prefix or root != converted:
        raise ValueError(f"unexpected offer changes for {profession} on {protocol}")
    return len(root["Recipes"][1][1])


def merchant(run: Path, protocol: int, job: str, probes: Path) -> tuple[dict, list[bytes]]:
    folder = run / f"{job}-p{protocol}-move"
    case = read_json(folder / "case.json")
    launch = read_json(run / "launch.json")
    if case["server_pid"] != launch["pid"] or case["transport"] != "raknet" or case["port"] != launch["port"]:
        raise ValueError("wrong merchant server or transport")
    proof, events, packets = records(folder, protocol, "move")
    errors = session_errors(folder, protocol, proof, events, packets)
    observed = gameplay(events, "", packets)
    errors.extend(k for k in ("entity_trade_window", "leather_move", "close_reopen") if not observed[k])
    paths = downstream(folder / "wire", packets, "move")
    reader = probes / f"{protocol}.exe"
    if read_json(reader.with_suffix(".sha256.json"))[reader.name] != proof["probe"]:
        raise ValueError("reader differs from the trusted probe manifest")
    checked(reader, proof["probe"])
    errors.extend(read_packets(reader.resolve(strict=True), folder / "wire", paths))
    offers = [p for p in paths if p.startswith("down-080-")]
    if errors or offers != ["down-080-01.bin", "down-080-02.bin"]:
        raise ValueError(f"missing or invalid {job} windows on {protocol}: {errors}")
    windows = [(folder / "wire" / p).read_bytes() for p in offers]
    opened, reopened = [window(body, job) for body in windows]
    if opened[0][0] == reopened[0][0] or opened[1] != reopened[1]:
        raise ValueError("merchant did not reopen unchanged in a new window")
    if protocol in PINS:
        names = embedded_registry((folder / "wire/down-011-01.bin").read_bytes())
        check_names(opened[1], protocol, names)
        expected_offer(opened[1], job, protocol)
    return dict(trace=proof["trace"], packets=len(packets), decoded=len(paths), probe=proof["probe"],
                windows=[sha256(body).hexdigest() for body in windows],
                recipes=len(opened[1]["Recipes"][1][1])), windows


def host_run(run: Path) -> dict:
    launch = read_json(run / "launch.json")
    stop = read_json(run / "exit.json")
    target = build_targets()[launch["target"]]
    checked(run / "server.log", stop["log_sha256"])
    verify_host(target, launch, stop, (run / "server.log").read_text(encoding="utf-8", errors="replace"),
                read_json(run / "listeners.json"))
    return dict(host=target.protocol, launch=digest(run / "launch.json"), server_log=stop["log_sha256"],
                magicstar=launch["files"][target.install + "/MagicStar/MagicStar.dll"])


def native_windows(run: Path, probes: Path) -> tuple[dict, dict]:
    host = host_run(run)
    if host["host"] != 898:
        raise ValueError("expected native 898 offers")
    captures = {}
    host["cases"] = {}
    for job in PROFESSIONS:
        proof, bodies = merchant(run, 898, job, probes)
        host["cases"][job] = proof
        for body in bodies:
            captures[f"080-{len(captures) + 2:02}.bin"] = (job, body)
    return host, captures


def live_windows(run: Path, probes: Path) -> dict:
    host = host_run(run)
    host["clients"] = {
        version: {job: merchant(run, version, job, probes)[0] for job in ("leatherworker", "mason")}
        for version in CLIENTS_120
    }
    return host


def projected_windows(replay: Path, probes: Path, captures: dict, ranges: dict) -> dict:
    variants = {}
    for (_, _, _, original, _, target, name, old, states), versions in ranges.items():
        for version in versions:
            if (version, name) in variants:
                raise ValueError("ambiguous target block item")
            variants[version, name] = (original, target, old, states)
    clients = {}
    for version in CLIENTS_120:
        directory = replay / "898" / str(version)
        reader = verify_bodies((probes / f"{version}.exe").resolve(strict=True), directory)
        if reader["errors"]:
            raise ValueError(f"undecodable projection on {version}")
        with (directory / "packets.csv").open(newline="") as stream:
            rows = [r for r in csv.DictReader(stream) if r["source"] in captures]
        if [r["source"] for r in rows] != list(captures):
            raise ValueError("missing or reordered windows")
        names = embedded_registry((directory / "011-01.bin").read_bytes())
        total = 0
        for row in rows:
            job, source = captures[row["source"]]
            if (row["direction"] != "down" or row["action"] != "project" or row["source"] != row["output"]
                    or sha256(source).hexdigest() != row["source_sha256"]):
                raise ValueError("wrong native source or unconverted merchant")
            path = directory / row["output"]
            checked(path, row["output_sha256"])
            total += compare(source, path.read_bytes(), job, version, names, variants)
        clients[version] = dict(windows=len(rows), recipes=total, ledger=reader["ledger"], reader=reader["probe"])
    return clients


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest="mode", required=True)
    for mode in ("stage", "check", "live"):
        command = commands.add_parser(mode)
        command.add_argument("run", type=Path)
        command.add_argument("probes", type=Path)
        command.add_argument("output", type=Path)
        if mode == "check":
            for name in ("replay", "readers", "data", "block_schema", "item_schema"):
                command.add_argument(name, type=Path)
    args = parser.parse_args()
    job = limit_process()
    if args.mode == "live":
        result = live_windows(args.run, args.probes)
    else:
        host, captures = native_windows(args.run, args.probes)
        if args.mode == "stage":
            folder = args.output / "offers"
            folder.mkdir()
            for key, (_, raw) in captures.items():
                with (folder / key).open("xb") as stream:
                    stream.write(raw)
            return
        ranges = variant_ranges(args.data, args.block_schema, args.item_schema)
        clients = projected_windows(args.replay, args.readers, captures, ranges)
        result = dict(native=host, replay=clients)
    with args.output.open("x", encoding="utf-8", newline="\n") as stream:
        json.dump(result, stream, indent=2, sort_keys=True)
        stream.write("\n")


if __name__ == "__main__":
    main()
