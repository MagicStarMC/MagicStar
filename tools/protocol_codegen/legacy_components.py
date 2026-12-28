"""Prepare the optional, local early 1.21 component definitions without shipping game data."""
from __future__ import annotations

import argparse
import hashlib
import json
from pathlib import Path
import sys

from compare_924_944 import ComponentReader, git_blob
from generate_121_registry import OUTPUT, expand_gzip

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from extract_host_definitions import COMPONENTS, COMPONENT_DIGEST, COMPONENT_SIZE

FAMILIES = (685, 712, 729, 748, 766)  # Protocol 686 shares the 685 definitions.


def varuint(value: int) -> bytes:
    if not 0 <= value < 1 << 64:
        raise ValueError("integer is outside network NBT range")
    out = bytearray()
    while value > 127:
        out.append((value & 127) | 128)
        value >>= 7
    out.append(value)
    return bytes(out)


def string(value: str) -> bytes:
    raw = value.encode("utf-8")
    return varuint(len(raw)) + raw


def payload(tag: int, value) -> bytes:
    # ComponentReader preserves the big-endian bit pattern of fixed-width values.
    if tag == 1:
        return bytes([value])
    if tag in (2, 5, 6):
        return value[::-1]
    if tag in (3, 4):
        return varuint(2 * value if value >= 0 else -2 * value - 1)
    if tag == 8:
        return string(value)
    if tag == 9:
        child, items = value
        return bytes([child]) + varuint(len(items) * 2) + b"".join(payload(child, item) for item in items)
    if tag == 10:
        return b"".join(bytes([kind]) + string(key) + payload(kind, field)
                        for key, (kind, field) in value.items()) + b"\0"
    raise ValueError(f"unrecognised item component tag {tag}")


def compile_catalog(repo: Path) -> bytes:
    pins = json.loads(OUTPUT.read_bytes())["protocols"]
    out = bytearray()
    for protocol in FAMILIES:
        source = pins[str(protocol)]["cloudburst_data"]
        raw = git_blob(repo, source["revision"] + ":item_components.nbt")
        if hashlib.sha256(raw).hexdigest() != source["sha256"]["item_components.nbt"]:
            raise ValueError(f"unrecognised component input for {protocol}")
        entries = ComponentReader(expand_gzip(raw)).root()
        out.extend(varuint(protocol) + varuint(len(entries)))
        for name, (tag, components) in entries.items():
            if tag != 10 or not name.startswith("minecraft:"):
                raise ValueError("invalid component entry")
            # Numeric IDs are supplied by the exact registry announced in this client's StartGame.
            out.extend(string(name) + b"\x0a\x00" + payload(tag, components))
    return bytes(out)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("repo", type=Path, help="local CloudburstMC/Data Git repository with the pinned revisions")
    parser.add_argument("output", type=Path, help=f"local config/{COMPONENTS}")
    args = parser.parse_args()
    raw = compile_catalog(args.repo.resolve(strict=True))
    checksum = hashlib.sha256(raw).hexdigest()
    if checksum != COMPONENT_DIGEST or len(raw) != COMPONENT_SIZE:
        raise ValueError("generated component data differs from the runtime pin")
    args.output.parent.mkdir(parents=True, exist_ok=True)
    with args.output.open("xb") as stream:
        stream.write(raw)
    print(checksum, len(raw), args.output)


if __name__ == "__main__":
    main()
