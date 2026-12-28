"""Combine matching native evidence with the stock set and project all 24 clients."""
from __future__ import annotations

import argparse
import json
from pathlib import Path
import re
import subprocess
import sys

from evidence import checked, digest, records, read_json

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from build_backend import ROOT, targets
from extract_host_definitions import COMPONENTS, verified_components, verified_definitions


def observed_samples(run: Path, label: str, host: int) -> dict[str, Path]:
    if read_json(run / "launch.json")["host"] != host:
        raise ValueError("samples do not belong to the native protocol")
    wanted = {"play": {65, 174}, "world": {38, 67, 74, 107, 108, 112, 138, 161, 308},
              "return": {30, 50}}
    observed = {}
    for mode, ids in wanted.items():
        case = run / f"{label}-p{host}-{mode}"
        proof, events, packets = records(case, host, mode)
        if proof["code"] or not proof.get("start_game") or "spawn " not in events:
            raise ValueError(f"native {mode} did not join")
        early = []
        for row in packets:
            if row["direction"] != "down":
                continue
            pid, index = int(row["id"]), int(row["index"])
            if mode == "return" and pid == 11:
                break
            if pid not in ids or (pid in {65, 161, 174} and index != 1) or index > 16:
                continue
            name = f"{pid:03}-{index:02}.bin"
            path = case / "wire" / f"down-{name}"
            checked(path, row["sha256"])
            if mode == "return":
                early.append(pid)
                name = "reconnect/" + name
            observed[name] = path
        if mode == "return" and early and early != [50] * (len(early) - 1) + [30]:
            raise ValueError(f"unrecognised pre-world order {early}")
    return observed


def project(host: int, native: Path, inputs: Path, definitions: Path, run: Path, label: str,
            samples: Path, output: Path, executable: Path):
    if samples.exists() or output.exists():
        raise FileExistsError("use new native samples and projection directories")
    verified_definitions(definitions)
    verified_components(definitions.parent / COMPONENTS)
    selected = {p.name: p for p in native.glob("*.bin") if re.fullmatch(r"\d{3}-\d{2}\.bin", p.name)
                and int(p.name[:3]) not in {1, 3, 4}}
    if not {"011-01.bin", "162-01.bin", "148-01.bin"}.issubset(selected):
        raise ValueError("incomplete stock samples")
    observed = observed_samples(run, label, host)
    selected.update(observed)
    samples.mkdir(parents=True)
    receipt = {}
    for name, source in sorted(selected.items()):
        path = samples / name
        path.parent.mkdir(exist_ok=True)
        with path.open("xb") as stream:
            stream.write(source.read_bytes())
        receipt[name] = {"sha256": checked(path, digest(source)),
                         "origin": source.parent.parent.name if name in observed else "native-baseline"}
    with (samples / "sources.json").open("x", encoding="utf-8") as stream:
        json.dump(receipt, stream, sort_keys=True, indent=2)
    completed = subprocess.run([str(executable), str(host), str(samples), str(inputs), str(definitions), str(output)],
                               text=True, capture_output=True, timeout=120)
    if output.is_dir():
        with (output / "out.csv").open("x", newline="") as stream:
            stream.write(completed.stdout)
    if completed.returncode:
        print(completed.stderr[:400], file=sys.stderr)
        print([row for row in completed.stdout.splitlines() if "incomplete" in row], file=sys.stderr)
        raise ValueError("review failed projections before reporting")
    print(host, "native additions", sorted(observed), "rows", len(completed.stdout.splitlines()))


if __name__ == "__main__":
    profiles = targets()
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("target", choices=profiles)
    for arg in ("native", "inputs", "definitions", "run", "samples", "output"):
        parser.add_argument(arg, type=Path)
    parser.add_argument("--label", default="trial")
    parser.add_argument("--executable", type=Path, default=ROOT / "build/windows/x64/release/magicstar_backend_replay.exe")
    args = parser.parse_args()
    project(profiles[args.target].protocol, args.native, args.inputs, args.definitions, args.run, args.label,
            args.samples, args.output, args.executable)
