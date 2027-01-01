"""Compare vanilla host #145/#162 and translated 1.20 creative stacks, including block states."""

import argparse
import json
from pathlib import Path
import sys

from evidence import checked, digest, read_json, records
from stock_compare import WireReader, table

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "protocol_codegen"))
from generate_120_variants import OUTPUT, PINS, header, variant_ranges


def catalog(body: bytes, protocol: int) -> dict:
    reader = WireReader(body)
    grouped = protocol >= 2168

    def stack():
        identifier = reader.scalar("i")
        if not identifier and not grouped:
            return None
        count = reader.scalar("H")
        metadata = reader.unsigned()
        state = reader.scalar("i") & 0xffffffff
        reader.take(reader.unsigned())
        if not identifier or not count:
            return None
        return identifier, state, metadata

    groups = reader.unsigned() if protocol >= 776 else 0
    for _ in range(groups):
        reader.scalar("B" if grouped else "I")
        reader.text()
        stack()
    items = {}
    for _ in range(reader.unsigned()):
        key = reader.unsigned()
        value = stack()
        if not value or not key or key in items or (protocol >= 776 and reader.unsigned() >= groups):
            raise ValueError("invalid creative item or directory index")
        items[key] = value
    if not items or reader.stream.read(1):
        raise ValueError("empty or trailing creative catalog")
    return items


def check(run: Path, proof: Path, native: Path, ranges: dict) -> dict:
    record = read_json(proof)
    host = record["host"]
    checked(run / "launch.json", record["launch"])
    if (record["mode"] != "synthetic-raknet" or read_json(run / "launch.json")["host"] != host
            or sorted(c["protocol"] for c in record["clients"]) != list(PINS)):
        raise ValueError("expected all eight 1.20 clients on one host")
    source = native / "145-01.bin"
    registry = native / "162-01.bin"
    facts = table(WireReader(registry.read_bytes()), "registry")
    original = catalog(source.read_bytes(), host)
    native_stacks = set(original.values())
    expected = {version: set() for version in PINS}
    for (item, target, _, block, connected, state, name, _, _), versions in ranges.items():
        key = (item, connected if host >= 2193 else block, 0)
        if key not in native_stacks or facts[name][0] != item:
            raise ValueError(f"{host}: incorrect vanilla source for {name}")
        for version in versions:
            expected[version].add((target, state, 0))

    clients = {}
    for client in record["clients"]:
        version = client["protocol"]
        if client["status"] != "passed":
            raise ValueError(f"incomplete development run for {version}")
        sample, = [a for a in client["attempts"] if a["case"].endswith("-play")]
        case = run / sample["case"]
        if case.resolve().parent != run.resolve() or not case.name.endswith(f"-p{version}-play"):
            raise ValueError("invalid live sample")
        receipt, _, trace = records(case, version, "play")
        if receipt["trace"] != sample["trace"]:
            raise ValueError("changed play trace")
        row, = [p for p in trace if p["direction"] == "down" and p["id"] == "145" and p["index"] == "1"]
        path = case / "wire/down-145-01.bin"
        checked(path, row["sha256"])
        live = catalog(path.read_bytes(), version)
        # Creative network IDs can be assigned differently on each boot.
        # Join on item + state instead of comparing IDs across BDS runs.
        stacks = set(live.values())
        missing = expected[version] - stacks
        if missing:
            raise ValueError(f"{host}/{version}: {len(missing)} missing block item states")
        clients[version] = dict(items=len(live), checked_variants=len(expected[version]), body=row["sha256"],
                                trace=receipt["trace"])
    return dict(host=host, archive=record["archive"], native_creative=digest(source),
                native_registry=digest(registry), clients=clients)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("data", type=Path)
    parser.add_argument("block_schema", type=Path)
    parser.add_argument("item_schema", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--run", action="append", nargs=3, type=Path, required=True, metavar=("RUN", "REPORT", "NATIVE"))
    args = parser.parse_args()
    ranges = variant_ranges(args.data, args.block_schema, args.item_schema)
    if OUTPUT.read_text(encoding="utf-8") != header(ranges):
        parser.error("block item table differs from the pinned sources")
    hosts = [check(run, proof, native, ranges) for run, proof, native in args.run]
    if len({h["host"] for h in hosts}) != len(hosts):
        parser.error("duplicate host")
    with args.output.open("x", encoding="utf-8", newline="\n") as stream:
        json.dump(dict(profiles=len(ranges), table=digest(OUTPUT), hosts=hosts), stream, sort_keys=True, indent=2)
        stream.write("\n")
    print("hosts", len(hosts), "verified stacks", sum(r["checked_variants"] for h in hosts for r in h["clients"].values()))
