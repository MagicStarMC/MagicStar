"""Extract only the pinned vanilla definitions from a local 2193/2225 StartGame body."""
from __future__ import annotations

import argparse
import hashlib
from pathlib import Path

COMPONENTS = "legacy-item-components.bin"
COMPONENT_SIZE = 180529
COMPONENT_DIGEST = "8b7ab33ffb739b705b0590a83bb9e8f892c13066ac1497f4b95f944300ac0539"
SIZE = 72860
DIGEST = "1e7e585257e8f57e4bf29f8c84f8b43683b007772ace91355302f0a22897d247"
# varuint(98), length of the first resource name, then the name. Never copy
# the world, player or telemetry fields on either side of the definitions.
PREFIX = b"\x62\x24minecraft:light_gray_concrete_stairs"


def verified_components(source: Path) -> bytes:
    with source.open("rb") as stream:
        components = stream.read(COMPONENT_SIZE + 1)
    if len(components) != COMPONENT_SIZE or hashlib.sha256(components).hexdigest() != COMPONENT_DIGEST:
        raise ValueError("legacy item component set mismatch")
    return components


def verified_definitions(source: Path) -> bytes:
    with source.open("rb") as stream:
        capture = stream.read((4 << 20) + 1)
    if len(capture) > 4 << 20:
        raise ValueError("expected one StartGame body, not a packet trace")
    offset = capture.find(PREFIX)
    if offset < 0 or capture.find(PREFIX, offset + 1) >= 0:
        raise ValueError("expected a single matching vanilla definition set")
    payload = capture[offset:offset + SIZE]
    if len(payload) != SIZE or hashlib.sha256(payload).hexdigest() != DIGEST:
        raise ValueError("vanilla definitions mismatch")
    return payload


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path, help="uncompressed #11 body or extracted definitions")
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    payload = verified_definitions(args.source)
    if args.output.exists():
        if args.output.stat().st_size != SIZE or args.output.read_bytes() != payload:
            parser.error("refusing to overwrite an existing different file")
    else:
        args.output.parent.mkdir(parents=True, exist_ok=True)
        with args.output.open("xb") as stream:
            stream.write(payload)
    print(f"{DIGEST}  {args.output}")


if __name__ == "__main__":
    main()
