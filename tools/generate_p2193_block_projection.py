#!/usr/bin/env python3
"""Build the assigned-ID differences between the pinned 2225 and 2193 palettes."""

import argparse
from collections import Counter
import gzip
import hashlib
import io
import json
from pathlib import Path
import re
import struct
import sys

from generate_block_projection import canonical_hash
from generate_p2168_block_projection import (
    BlockState, FixedNbtReader, MAX_BYTES, NATIVE_SHA256, ProjectionError,
    atomic_write, bounded_read, pinned_registry, terrain_alias_rows,
)


ROOT = Path(__file__).resolve().parents[1]
ADAPTERS = ROOT / "src/MagicStar/PacketAdapters"
SOURCE_HEADER = ADAPTERS / "P2225/Data/P2225BlockProjectionData.h"
CATALOG_PINS = {
    "2225-block_states.json": "b221be347b1e22176e8f4727723ff71996d6f08ad9614cb51aee683a55d27dfd",
    "2193-block_states.json": "a38f67ed01a7d3f1f69b7daafb76774774fbef0e6eaba22f1be0208a6b0792e7",
    "2225-cloudburst-block_palette.nbt": "9d0feee0cd2edc1499bd7f7922615caee4dd268b598fca45dc396f4d0bdcdaa3",
    "2193-cloudburst-block_palette.nbt": "54c9bed0bef30aadc316b21c6e82b5ac407c5c6e351b9d9690aa4e9a49fec912",
}
HORIZONTAL = ("north", "east", "south", "west")
NEW_PROPERTIES = {
    "minecraft:redstone_wire": {f"redstone_{side}" for side in HORIZONTAL},
    "minecraft:fire": {f"minecraft:connection_{side}" for side in (*HORIZONTAL, "up")},
    "minecraft:chorus_plant": {f"minecraft:connection_{side}" for side in (*HORIZONTAL, "up", "down")},
}
EXPECTED_PROJECTED = {"minecraft:redstone_wire": 1296, "minecraft:fire": 512, "minecraft:chorus_plant": 64}
EXPECTED_MISSING = {"minecraft:icicle": 20, "minecraft:ice_crystal": 6, "minecraft:disc_press": 4}


class PaletteReader(FixedNbtReader):
    """Cloudburst stores a single gzip-compressed big-endian list of compounds."""

    def __init__(self, payload):
        if not 0 < len(payload) <= MAX_BYTES:
            raise ProjectionError("invalid decompressed palette size")
        self.payload = payload
        self.position = 0

    def text(self):
        length = struct.unpack(">H", self.take(2))[0]
        return self.take(length).decode("utf-8")

    def value(self, tag, depth):
        if tag == 3:
            return struct.unpack(">i", self.take(4))[0]
        if tag == 4:
            return struct.unpack(">q", self.take(8))[0]
        return super().value(tag, depth)

    def blocks(self, state_count):
        if self.take(12) != b"\x0a\x00\x00\x09\x00\x06blocks" or self.byte() != 10:
            raise ProjectionError("expected unnamed root containing the blocks compound list")
        if struct.unpack(">i", self.take(4))[0] != state_count:
            raise ProjectionError("incorrect block count in Cloudburst palette")
        expected_types = {"block_id": 3, "name_hash": 4, "name": 8, "states": 10, "version": 3, "network_id": 3}
        for _ in range(state_count):
            row = self.value(10, 1)
            if {key: tag for key, (tag, _) in row.items()} != expected_types:
                raise ProjectionError("unexpected Cloudburst block schema")
            name = row["name"][1]
            assigned_id = row["network_id"][1] & 0xffffffff
            properties = tuple(sorted((key, tag, value) for key, (tag, value) in row["states"][1].items()))
            if any(tag not in (1, 3, 8) for _, tag, _ in properties):
                raise ProjectionError("unexpected block state tag")
            yield BlockState(name, properties, row["version"][1], assigned_id, canonical_hash(name, properties))
        if self.byte() != 0 or self.position != len(self.payload):
            raise ProjectionError("trailing Cloudburst palette data")


def pinned_catalog(directory, name):
    payload = bounded_read(directory / name)
    if hashlib.sha256(payload).hexdigest() != CATALOG_PINS[name]:
        raise ProjectionError(f"SHA256 pin mismatch: {name}")
    return payload


def read_catalogs(directory, protocol, state_count, type_count):
    allay = json.loads(pinned_catalog(directory, f"{protocol}-block_states.json"))
    compressed = pinned_catalog(directory, f"{protocol}-cloudburst-block_palette.nbt")
    with gzip.GzipFile(fileobj=io.BytesIO(compressed)) as stream:
        states = list(PaletteReader(stream.read(MAX_BYTES + 1)).blocks(state_count))
    # Join by published assigned ID and name. The order of either catalog has no significance.
    allay_ids = {(entry["blockStateHash"], entry["name"]) for entry in allay}
    palette_ids = {(s.assigned_id, s.name) for s in states}
    if (len(allay) != state_count or allay_ids != palette_ids
            or len({s.assigned_id for s in states}) != state_count
            or len({(s.name, s.properties) for s in states}) != state_count
            or len({s.name for s in states}) != type_count):
        raise ProjectionError(f"{protocol} Allay assigned IDs or Cloudburst typed domain mismatch")
    exceptional_ids = [(s.name, s.assigned_id) for s in states if s.assigned_id != s.raw_hash]
    if exceptional_ids != [("minecraft:unknown", 0xfffffffe)]:
        raise ProjectionError(f"{protocol} canonical hash / assigned ID exceptions changed")
    return states


def verify_runtime_source_domain(native):
    # Only the source and sourceHash columns of the existing table are shared across targets.
    header = SOURCE_HEADER.read_text(encoding="utf-8")
    _, marker, tail = header.partition(" kP2225BlockProjectionRows{{\n")
    rows, end, _ = tail.partition("\n}};")
    if not marker or not end:
        raise ProjectionError("cannot locate the existing P2225 source domain")
    pattern = re.compile(r"\s*\{0x([0-9a-f]{8})U, 0x([0-9a-f]{8})U, 0x[0-9a-f]{9}ULL\},")
    actual = []
    for line in rows.splitlines():
        match = pattern.fullmatch(line)
        if not match:
            raise ProjectionError("unexpected P2225 source table row")
        actual.append(tuple(int(value, 16) for value in match.groups()))
    if actual != sorted((s.assigned_id, s.raw_hash) for s in native):
        raise ProjectionError("runtime source table differs from the pinned native registry")


def project(source, target):
    target_by_state = {(s.name, s.properties): s.assigned_id for s in target}
    target_names = {s.name for s in target}
    changes = []
    projected = Counter()
    missing = Counter()
    exact = 0
    for state in source:
        key = (state.name, state.properties)
        if key in target_by_state:
            if target_by_state[key] != state.assigned_id:
                raise ProjectionError(f"exact state changed assigned ID: {key}")
            exact += 1
        elif state.name not in target_names:
            missing[state.name] += 1
        else:
            discarded = NEW_PROPERTIES.get(state.name)
            if not discarded or not discarded <= {key for key, _, _ in state.properties}:
                raise ProjectionError(f"unexpected 2225-only properties: {key}")
            retained = tuple(prop for prop in state.properties if prop[0] not in discarded)
            destination = target_by_state.get((state.name, retained))
            if destination is None:
                raise ProjectionError(f"no unique same-name target for {key}")
            changes.append((state.assigned_id, destination))
            projected[state.name] += 1
    if exact != 22058 or projected != EXPECTED_PROJECTED or missing != EXPECTED_MISSING:
        raise ProjectionError(f"unexpected projection domain: {exact}, {projected}, {missing}")
    aliases, holes = terrain_alias_rows(source, target)
    if holes or len(aliases) != sum(missing.values()):
        raise ProjectionError(f"terrain alias coverage changed: {holes}")
    return sorted(changes), aliases


def render_header(changes, aliases):
    lines = [
        "// Generated by tools/generate_p2193_block_projection.py.",
        "// 2225 MSBR and Cloudburst typed states agree on all 23960 source assignments.",
        "// 2193 Cloudburst and AllayMC 1.26.50.5 agree on all 22091 target assignments.",
        "// 22058 exact identities are implicit within the verified native source domain.",
        "#pragma once", "", "#include <array>", "#include <cstdint>", "",
        "namespace magicstar::packet_adapters::detail {", "",
        "struct P2193BlockReplacement { std::uint32_t source; std::uint32_t target; };", "",
    ]
    for name, rows in (("SameName", changes), ("TerrainAliases", aliases)):
        lines.append(f"inline constexpr std::array<P2193BlockReplacement, {len(rows)}> kP2193{name}{{{{")
        lines.extend(f"    {{0x{source:08x}U, 0x{target:08x}U}}," for source, target in rows)
        lines += ["}};", ""]
    lines += ["}  // namespace magicstar::packet_adapters::detail", ""]
    return "\n".join(lines).encode("utf-8")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--native", required=True, type=Path, help="pinned 2225 MSBR capture")
    parser.add_argument("--catalog-dir", type=Path, default=ROOT / "protocol-inputs/2193-catalogs")
    parser.add_argument("--output", type=Path, default=ADAPTERS / "P2193/Data/P2193BlockProjectionData.h")
    parser.add_argument("--check", action="store_true", help="verify the existing output byte-for-byte")
    args = parser.parse_args()
    try:
        inputs = [args.native, SOURCE_HEADER, *(args.catalog_dir / name for name in CATALOG_PINS)]
        if args.output.resolve() in {path.resolve() for path in inputs}:
            raise ProjectionError("output would overwrite an input")
        native = pinned_registry(args.native, NATIVE_SHA256, (23960, 1480))
        verify_runtime_source_domain(native)
        source = read_catalogs(args.catalog_dir, 2225, 23960, 1480)
        target = read_catalogs(args.catalog_dir, 2193, 22091, 1477)
        if set(source) != set(native):
            raise ProjectionError("source palette disagrees with native typed state / assigned ID")
        changes, aliases = project(source, target)
        header = render_header(changes, aliases)
        if args.check:
            if bounded_read(args.output) != header:
                raise ProjectionError("generated output is stale")
        else:
            atomic_write(args.output, header)
    except (OSError, ValueError, EOFError, struct.error) as error:
        print(f"error: {error}", file=sys.stderr)
        return 1
    print(json.dumps({"source": len(source), "target": len(target), "exact": 22058,
                      "same_name": len(changes), "strict_unavailable": len(aliases),
                      "terrain_aliases": len(aliases), "sha256": hashlib.sha256(header).hexdigest()}))
    return 0


if __name__ == "__main__":
    sys.exit(main())
