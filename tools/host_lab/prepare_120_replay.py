"""Prepare a replay without transplanting live entity or stack IDs into another world."""
from __future__ import annotations

import argparse
from hashlib import sha256
import json
from pathlib import Path
import sys

from build_probe import CLIENTS_120
from evidence import checked, records
from stock_compare import WireReader

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from build_backend import targets


REQUESTS = (30, 47, 144, 147)


def normalize(pid: int, body: bytes, control: bytes) -> bytes:
    # Only the first interaction with the farmer and first Take from hotbar
    # slot 5 have this shape. Reject other requests instead of editing offsets.
    if pid == 30:
        prefix = bytes.fromhex("000300")
    elif pid == 147:
        prefix = bytes.fromhex("01050100010c05")
    elif pid == 47:
        if body != b"\x02\x00" or control != b"\x02\x0f\x00":
            raise ValueError("unexpected trade window")
        return body
    elif pid == 144:
        return body
    else:
        raise ValueError("unknown input")
    if not body.startswith(prefix) or not control.startswith(prefix):
        raise ValueError("unexpected interaction or inventory request")

    def boundary(value):
        stream = WireReader(value[len(prefix):])
        if not stream.unsigned(64 if pid == 30 else 32):
            raise ValueError("expected an assigned runtime ID")
        return len(prefix) + stream.stream.tell()

    source = boundary(body)
    target = boundary(control)
    if not body[source:] or body[source:] != control[target:]:
        raise ValueError("non-ID fields differ from the pinned scene")
    return control[:target] + body[source:]


def prepare(run: Path, label: str, inputs: Path, output: Path) -> None:
    if not label or not label.isascii() or not label.replace("-", "").isalnum():
        raise ValueError("expected one lab label")
    files = {}
    receipt = {}
    for host in targets().values():
        for pid in REQUESTS:
            name = f"{host.protocol}/{pid:03d}-01.bin"
            files[name] = (inputs / name).read_bytes()
    for version in CLIENTS_120:
        case = run / f"{label}-p{version}-play"
        proof, _, trace = records(case, version, "play")
        if proof["code"] or not proof["spawn"]:
            raise ValueError(f"incomplete play case for {version}")
        for pid in REQUESTS:
            file = f"{pid:03d}-01.bin"
            path = case / "wire" / ("up-" + file)
            row = next(r for r in trace if r["direction"] == "up" and int(r["id"]) == pid and r["index"] == "1")
            captured = checked(path, row["sha256"])
            name = f"{version}/{file}"
            files[name] = normalize(pid, path.read_bytes(), (inputs / "685" / file).read_bytes())
            receipt[name] = {"captured": captured, "replayed": sha256(files[name]).hexdigest()}
    output.mkdir(parents=True)
    for name, body in files.items():
        path = output / name
        path.parent.mkdir(exist_ok=True)
        with path.open("xb") as stream:
            stream.write(body)
    with (output / "inputs.json").open("x", encoding="utf-8", newline="\n") as stream:
        json.dump(receipt, stream, indent=2, sort_keys=True)
        stream.write("\n")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("run", type=Path)
    parser.add_argument("label")
    parser.add_argument("inputs", type=Path, help="original inputs including 685 and all seven host controls")
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    prepare(args.run, args.label, args.inputs, args.output)
