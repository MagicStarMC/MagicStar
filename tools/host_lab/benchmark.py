"""Interleave five rounds of packet conversion using one captured native packet set."""
from __future__ import annotations

import argparse
from collections import defaultdict
import csv
import hashlib
import io
import json
import math
from pathlib import Path
import re
import statistics
import subprocess
import sys

from evidence import digest

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from build_backend import ROOT, targets

# The archived run predates the public history rewrite. Both revisions use
# the same src/MagicStar tree. Keep the measured revision in the receipt.
BASELINE = "a6af5eb14ab9d5c49aceb5d2262b816ff1122cc4"
ARCHIVED_BASELINE = "e50b2af8f96e9668f6c20d6d1976eefcf2df8538"
METRICS = ("p50_ns", "p95_ns", "allocations", "allocated_bytes", "frame_bytes")
COMMON = {"movement-144", "inventory-148", "actor-delta-111", "subchunk-174"}
CACHE = {"subchunk-hit", "subchunk-miss"}


def verify_reference():
    # Verify exactly the headers used for this comparison, without switching branches.
    prefix = ROOT / "build/bench-e50b2af"
    paths = subprocess.check_output(["git", "ls-tree", "-rz", BASELINE, "src/MagicStar"], cwd=ROOT)
    for record in paths.split(b"\0"):
        if not record:
            continue
        meta, name = record.split(b"\t", 1)
        if not name.endswith((b".h", b".hpp", b".inl")):
            continue
        path = prefix / name.decode("utf-8")
        if not path.is_file():
            raise ValueError(f"missing comparison input: {path.name}")
        blob = path.read_bytes()
        if hashlib.sha1(b"blob %d\0" % len(blob) + blob, usedforsecurity=False).hexdigest() != meta.split()[2].decode():
            raise ValueError(f"comparison input changed: {path.name}")


def sample(binary: Path, host: int, client: int, native: Path, movement: Path, terrain: Path, index: int) -> dict:
    call = subprocess.run([str(binary), str(host), str(client), str(native), str(movement), str(terrain), str(index)],
                          text=True, capture_output=True, timeout=60)
    if call.returncode or call.stderr:
        raise ValueError(f"{binary.name} failed on {host}/{client}: {call.stderr[:240]}")
    measurements = {}
    for row in csv.DictReader(io.StringIO(call.stdout)):
        name = row.pop("operation")
        if name in measurements:
            raise ValueError("duplicate measurement")
        for key in METRICS:
            row[key] = float(row[key])
            if not math.isfinite(row[key]) or row[key] < 0:
                raise ValueError("invalid measurement")
        measurements[name] = row
    return measurements


def summarize(samples: list[dict], version: str) -> dict:
    names = COMMON | CACHE if version == "shared" else COMMON
    if len(samples) != 5 or any(row.keys() != names for row in samples):
        raise ValueError("incomplete benchmark")
    table = {}
    for name in sorted(names):
        values = [s[name] for s in samples]
        metrics = {k: statistics.median(v[k] for v in values) for k in METRICS}
        for k in ("input_sha256", "output_sha256"):
            hashes = {v[k] for v in values}
            if len(hashes) != 1:
                raise ValueError("benchmark inputs or outputs varied")
            metrics[k] = hashes.pop()
        metrics["p50_rounds_ns"] = [v["p50_ns"] for v in values]
        metrics["p95_rounds_ns"] = [v["p95_ns"] for v in values]
        table[name] = metrics
    return table


def compare(host: int, native: Path, inputs: Path, terrain: Path, binaries: Path) -> dict:
    clients = [712, 2225] if host != 2225 else [712]
    variants = [("shared", client) for client in clients]
    if host == 2225:
        verify_reference()
        variants.append(("reference", 712))
    programs = {v: binaries / f"magicstar_bench_{v}.exe" for v, _ in variants}
    measurements = defaultdict(list)
    for n in range(5):
        for variant, client in (variants if n % 2 == 0 else reversed(variants)):
            column = sample(programs[variant], host, client, native, inputs / str(client) / "144-01.bin", terrain, n)
            measurements[variant, client].append(column)
    tables = {f"{v}-{c}": summarize(runs, v) for (v, c), runs in measurements.items()}
    return {"host": host, "binaries": {name: digest(exe) for name, exe in programs.items()},
            "rounds": 5, "batches_per_round": 512, "operations_per_batch": 16,
            "reference": BASELINE if host == 2225 else None, "tables": tables, "comparison": compare_tables(tables)}


def compare_tables(tables: dict) -> dict:
    if "reference-712" not in tables:
        return {}
    comparison = {}
    for name in sorted(COMMON):
        new, old = tables["shared-712"][name], tables["reference-712"][name]
        if new["input_sha256"] != old["input_sha256"] or old["p95_ns"] <= 0:
            raise ValueError("incomparable benchmark measurements")
        comparison[name] = {"same_output": new["output_sha256"] == old["output_sha256"],
                            "p95_ratio": round(new["p95_ns"] / old["p95_ns"], 3)}
    return comparison


def verify_benchmark(bench: dict, host: int):
    tables = bench["tables"]
    secondary = "reference-712" if host == 2225 else "shared-2225"
    if (bench["host"] != host or tables.keys() != {"shared-712", secondary}
            or bench["reference"] not in ({BASELINE, ARCHIVED_BASELINE} if host == 2225 else {None})
            or (bench["rounds"], bench["batches_per_round"], bench["operations_per_batch"]) != (5, 512, 16)):
        raise ValueError("wrong benchmark target, baseline or workload")
    for path, table in tables.items():
        shared = path.startswith("shared-")
        if table.keys() != (COMMON | CACHE if shared else COMMON):
            raise ValueError("incomplete benchmark operations")
        for row in table.values():
            lo, hi = row["p50_rounds_ns"], row["p95_rounds_ns"]
            if (len(lo) != 5 or len(hi) != 5 or not all(0 <= a <= b and math.isfinite(b) for a, b in zip(lo, hi))
                    or (statistics.median(lo), statistics.median(hi)) != (row["p50_ns"], row["p95_ns"])
                    or not all(math.isfinite(row[k]) and row[k] >= 0 for k in METRICS)
                    or not all(re.fullmatch("[0-9a-f]{64}", row[k]) for k in ("input_sha256", "output_sha256"))):
                raise ValueError("invalid benchmark rounds or medians")
        if shared and any(table[name][k] != table["subchunk-174"][k]
                          for name in CACHE for k in ("input_sha256", "output_sha256", "frame_bytes")):
            raise ValueError("cache comparison changed the measured frame")
    if bench["comparison"] != compare_tables(tables):
        raise ValueError("incorrect benchmark comparison")


def main():
    known = targets()
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("target", choices=known)
    parser.add_argument("native", type=Path)
    parser.add_argument("inputs", type=Path)
    parser.add_argument("subchunk", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--bin", type=Path, default=ROOT / "build/windows/x64/release")
    args = parser.parse_args()
    if args.output.exists():
        parser.error("use a new output file")
    result = compare(known[args.target].protocol, args.native, args.inputs, args.subchunk, args.bin)
    with args.output.open("x", encoding="utf-8", newline="\n") as stream:
        json.dump(result, stream, sort_keys=True, indent=2)
        stream.write("\n")
    print(result["host"], list(result["tables"]), result["comparison"])


if __name__ == "__main__":
    main()
