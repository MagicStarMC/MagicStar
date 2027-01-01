"""Read every projected body with the destination protocol's separate Go reader."""
from __future__ import annotations

import argparse
import csv
import json
import os
from pathlib import Path
import subprocess

from build_probe import CLIENTS, CLIENTS_120
from evidence import checked, digest, read_json, replay_case
from limited_probe import limit_process


def diagnostics(names: list[str], output: str) -> list[str]:
    """Reject missing, extra, reordered and partially consumed packets."""
    lines = output.splitlines()
    errors = []
    for n, name in enumerate(names):
        if n >= len(lines):
            errors.append("missing " + name)
        elif lines[n] != "decoded " + name:
            errors.append(lines[n][:100])
    if len(lines) > len(names):
        errors.append("extra-output")
    return errors


def verify_bodies(probe: Path, folder: Path) -> dict:
    meta = read_json(probe.with_suffix(".sha256.json"))
    checksum = checked(probe, meta[probe.name])
    with (folder / "packets.csv").open(newline="") as stream:
        names = [row["output"] for row in csv.DictReader(stream) if row["direction"] == "down" and row["output"]]
    if not names or sorted(names) != sorted(f.name for f in folder.glob("*.bin")):
        raise ValueError(f"unexpected bodies in {folder}")
    errors = decode_files(probe, folder, names)
    return {"status": "failed" if errors else "passed", "errors": errors, "probe": checksum,
            "bodies": len(names), "ledger": digest(folder / "packets.csv")}


def decode_files(probe: Path, folder: Path, names: list[str]) -> list[str]:
    try:
        completed = subprocess.run([str(probe), "decode", *names], cwd=folder,
                                   stdin=subprocess.DEVNULL, capture_output=True, timeout=25,
                                   env=dict(os.environ, GOMEMLIMIT="64MiB", GOMAXPROCS="1", GOTRACEBACK="none"),
                                   creationflags=subprocess.CREATE_NO_WINDOW)
        errors = diagnostics(names, completed.stdout.decode("utf-8", "replace"))
        if completed.returncode or completed.stderr:
            errors.append(f"decoder-exit-{completed.returncode}" if completed.returncode else "decoder-stderr")
    except subprocess.TimeoutExpired:
        errors = ["decoder-timeout"]
    return errors


def verify_batch(root: Path, probes: Path, hosts: list[int], clients=CLIENTS) -> list[dict]:
    rows = []
    for host in hosts:
        for client in clients:
            directory = root / str(host) / str(client)
            replay = replay_case(root, host, client)
            decoded = verify_bodies(probes / f"{client}.exe", directory)
            if replay["ledger"] != decoded["ledger"]:
                raise ValueError("ledger changed during decoding")
            rows.append({"host": host, "client": client, "replay": replay, "reader": decoded})
            if replay["errors"] or decoded["errors"]:
                print(host, client, replay["errors"], decoded["errors"][:8], flush=True)
        print("checked", host, len(clients), flush=True)
    return rows


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("root", type=Path)
    parser.add_argument("probes", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--hosts", type=int, nargs="+", default=[975, 1001, 2168, 2193, 2225])
    parser.add_argument("--1.20", dest="early", action="store_true", help="verify the eight 1.20 client groups")
    args = parser.parse_args()
    if args.output.exists() or len(set(args.hosts)) != len(args.hosts):
        parser.error("use a new evidence file and unique host protocols")
    job = limit_process()  # Kept alive for the lifetime of the parent and all probe children.
    rows = verify_batch(args.root.resolve(strict=True), args.probes.resolve(strict=True), args.hosts,
                        CLIENTS_120 if args.early else CLIENTS)
    with args.output.open("x", encoding="utf-8", newline="\n") as stream:
        json.dump(rows, stream, indent=2, sort_keys=True)
        stream.write("\n")
    print("rows", len(rows), "bodies", sum(row["reader"]["bodies"] for row in rows))
    return int(any(row[key]["errors"] for row in rows for key in ("replay", "reader")))


if __name__ == "__main__":
    raise SystemExit(main())
