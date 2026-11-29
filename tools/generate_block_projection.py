#!/usr/bin/env python3
"""Generate the pinned, offline-only p2225 candidate block projection."""

import argparse
import hashlib
import json
from pathlib import Path
import struct
import sys
from dataclasses import dataclass


NATIVE_SHA256 = "6e4b9e116054552ff2fe4849072ad817e3dd36dc7f8b04ac278f5a2677c9f6ad"
TARGET_SHA256 = "d10d06a8af1fa062350c6919bc52d8980003ab745bb94920a6b0d9caad49d040"
MAX_BYTES = 32 * 1024 * 1024
MAX_STATES = 131072
MAX_TYPES = 8192
MAX_NBT_BYTES = 1024 * 1024
MAX_KEYS = 1024
MAX_DEPTH = 16
UNAVAILABLE = 0x100000000
COLORED_SHAPE_MATERIALS = {
    "white": "quartz", "orange": "red_sandstone", "magenta": "purpur",
    "light_blue": "prismarine_brick", "yellow": "sandstone", "lime": "end_stone_brick",
    "pink": "cherry", "gray": "polished_andesite", "light_gray": "stone_brick",
    "cyan": "prismarine", "purple": "purpur", "blue": "warped",
    "brown": "dark_oak", "green": "mossy_stone_brick", "red": "red_nether_brick",
    "black": "blackstone",
}
POPLAR_SHAPES = (
    "button", "door", "double_slab", "fence", "fence_gate", "hanging_sign",
    "log", "planks", "pressure_plate", "sapling", "shelf", "slab", "stairs",
    "standing_sign", "trapdoor", "wall_sign", "wood",
)
TERRAIN_ALIASES = {
    f"minecraft:{color}_{material}_{shape}": "minecraft:" + (
        "prismarine_bricks_stairs" if replacement == "prismarine_brick" and shape == "stairs" else
        "end_brick_stairs" if replacement == "end_stone_brick" and shape == "stairs" else
        f"{replacement}_{shape}")
    for color, replacement in COLORED_SHAPE_MATERIALS.items()
    for material in ("wool", "concrete")
    for shape in ("stairs", "slab", "double_slab")
}
TERRAIN_ALIASES.update({
    f"minecraft:poplar_{shape}": f"minecraft:birch_{shape}" for shape in POPLAR_SHAPES
})
TERRAIN_ALIASES.update({
    "minecraft:stripped_poplar_log": "minecraft:stripped_birch_log",
    "minecraft:stripped_poplar_wood": "minecraft:stripped_birch_wood",
    "minecraft:orange_poplar_leaves": "minecraft:acacia_leaves",
    "minecraft:red_poplar_leaves": "minecraft:cherry_leaves",
    "minecraft:yellow_poplar_leaves": "minecraft:birch_leaves",
    "minecraft:red_shrub": "minecraft:poppy",
    "minecraft:shelf_mushroom": "minecraft:brown_mushroom",
    "minecraft:straw_bed": "minecraft:bed",
    "minecraft:icicle": "minecraft:pointed_dripstone",
    "minecraft:ice_crystal": "minecraft:amethyst_cluster",
    "minecraft:disc_press": "minecraft:jukebox",
})
# These properties cannot be represented by the chosen old display block.
TERRAIN_DISCARDED_PROPERTIES = {
    "minecraft:poplar_stairs": {"minecraft:corner"},
    "minecraft:poplar_fence": {f"minecraft:connection_{side}" for side in ("north", "east", "south", "west")},
    "minecraft:shelf_mushroom": {"growth", "minecraft:cardinal_direction"},
    "minecraft:icicle": {"attached_bit"},
    "minecraft:disc_press": {"minecraft:cardinal_direction"},
}
for name in TERRAIN_ALIASES:
    if name.endswith("_stairs"):
        TERRAIN_DISCARDED_PROPERTIES[name] = {"minecraft:corner"}


class ProjectionError(ValueError):
    pass


class NbtReader:
    """Bounded subset of fixed/network little-endian NBT used by the pins."""

    def __init__(self, payload, encoding):
        if len(payload) > MAX_BYTES:
            raise ProjectionError("NBT input exceeds byte budget")
        if encoding not in ("fixed", "network"):
            raise ProjectionError("unsupported NBT encoding")
        self.payload = payload
        self.encoding = encoding
        self.position = 0
        self.root_start = 0

    def take(self, count):
        end = self.position + count
        if count < 0 or end > len(self.payload):
            raise ProjectionError("truncated input")
        if end - self.root_start > MAX_NBT_BYTES:
            raise ProjectionError("NBT root exceeds byte budget")
        value = self.payload[self.position:end]
        self.position = end
        return value

    def byte(self):
        return self.take(1)[0]

    def varuint(self):
        value = 0
        for index in range(5):
            octet = self.byte()
            if index == 4 and octet > 0x0f:
                raise ProjectionError("varuint exceeds uint32")
            value |= (octet & 0x7f) << (7 * index)
            if not octet & 0x80:
                if index and not octet:
                    raise ProjectionError("noncanonical varuint")
                return value
        raise ProjectionError("unterminated varuint")

    def text(self):
        length = (struct.unpack("<H", self.take(2))[0]
                  if self.encoding == "fixed" else self.varuint())
        if length > 65535:
            raise ProjectionError("NBT string exceeds byte budget")
        try:
            return self.take(length).decode("utf-8", errors="strict")
        except UnicodeDecodeError as error:
            raise ProjectionError("invalid UTF-8") from error

    def value(self, tag, depth):
        if depth > MAX_DEPTH:
            raise ProjectionError("NBT exceeds depth budget")
        if tag == 1:
            return self.byte()
        if tag == 3:
            if self.encoding == "fixed":
                return struct.unpack("<i", self.take(4))[0]
            value = self.varuint()
            return (value >> 1) ^ -(value & 1)
        if tag == 8:
            return self.text()
        if tag != 10:
            raise ProjectionError(f"unsupported NBT tag {tag}")
        entries = {}
        while True:
            child_tag = self.byte()
            if child_tag == 0:
                return entries
            if len(entries) == MAX_KEYS:
                raise ProjectionError("compound exceeds key budget")
            if child_tag not in (1, 3, 8, 10):
                raise ProjectionError(f"unsupported NBT tag {child_tag}")
            key = self.text()
            if key in entries:
                raise ProjectionError(f"duplicate NBT key {key!r}")
            entries[key] = (child_tag, self.value(child_tag, depth + 1))

    def root(self):
        self.root_start = self.position
        if self.byte() != 10 or self.text() != "":
            raise ProjectionError("expected unnamed compound root")
        return self.value(10, 1)

    def require_end(self):
        if self.position != len(self.payload):
            raise ProjectionError("unexpected trailing bytes")


@dataclass(frozen=True)
class BlockState:
    name: str
    properties: tuple
    raw_hash: int
    network_id: int


def canonical_hash(name, properties):
    def text(value):
        encoded = value.encode("utf-8")
        if len(encoded) > 65535:
            raise ProjectionError("canonical string exceeds byte budget")
        return struct.pack("<H", len(encoded)) + encoded

    serialized = bytearray(b"\x0a\x00\x00\x08")
    serialized += text("name") + text(name) + b"\x0a" + text("states")
    for key, tag, value in sorted(properties, key=lambda item: item[0].encode("utf-8")):
        serialized.append(tag)
        serialized += text(key)
        if tag == 1:
            serialized.append(value)
        elif tag == 3:
            serialized += struct.pack("<i", value)
        elif tag == 8:
            serialized += text(value)
        else:
            raise ProjectionError("unsupported state property type")
    serialized += b"\x00\x00"
    if len(serialized) > MAX_NBT_BYTES:
        raise ProjectionError("canonical NBT exceeds byte budget")
    digest = 0x811c9dc5
    for octet in serialized:
        digest = ((digest ^ octet) * 0x01000193) & 0xffffffff
    return digest


def decode_state(root):
    if set(root) != {"name", "states", "version"}:
        raise ProjectionError("state must contain name, states and version only")
    if root["name"][0] != 8 or not root["name"][1]:
        raise ProjectionError("invalid block name")
    if root["states"][0] != 10 or root["version"][0] != 3:
        raise ProjectionError("invalid states/version types")
    name = root["name"][1]
    properties = tuple(sorted((key, tag, value)
                              for key, (tag, value) in root["states"][1].items()))
    if any(tag not in (1, 3, 8) for _, tag, _ in properties):
        raise ProjectionError("unsupported state property type")
    raw_hash = canonical_hash(name, properties)
    network_id = 0xfffffffe if name == "minecraft:unknown" else raw_hash
    return BlockState(name, properties, raw_hash, network_id)


def unique_states(states, expected_types):
    if len({state.name for state in states}) != expected_types:
        raise ProjectionError("block type count mismatch")
    if len({(state.name, state.properties) for state in states}) != len(states):
        raise ProjectionError("duplicate typed block state")
    if len({state.raw_hash for state in states}) != len(states):
        raise ProjectionError("raw state hash collision")
    if len({state.network_id for state in states}) != len(states):
        raise ProjectionError("network ID collision")


def parse_native(payload):
    if len(payload) > MAX_BYTES or len(payload) < 17 or payload[:5] != b"MSBR\x01":
        raise ProjectionError("invalid native MSBR header/size")
    palette, type_count, state_count = struct.unpack_from("<III", payload, 5)
    if palette != 1:
        raise ProjectionError("pinned native snapshot requires hashed palette")
    if not 0 < type_count <= MAX_TYPES or not 0 < state_count <= MAX_STATES:
        raise ProjectionError("native registry count exceeds budget")
    position = 17
    states = []
    for _ in range(state_count):
        if len(payload) - position < 12:
            raise ProjectionError("truncated native record header")
        source, raw_hash, length = struct.unpack_from("<III", payload, position)
        position += 12
        if not 0 < length <= MAX_NBT_BYTES or length > len(payload) - position:
            raise ProjectionError("invalid native NBT record length")
        reader = NbtReader(payload[position:position + length], "fixed")
        state = decode_state(reader.root())
        reader.require_end()
        if state.raw_hash != raw_hash or state.network_id != source:
            raise ProjectionError("native state hash or assigned ID mismatch")
        states.append(state)
        position += length
    if position != len(payload):
        raise ProjectionError("unexpected trailing native bytes")
    unique_states(states, type_count)
    if (state_count, type_count) != (23960, 1480):
        raise ProjectionError("pinned native registry counts changed")
    return states


def parse_target(payload):
    reader = NbtReader(payload, "network")
    states = []
    while reader.position < len(payload):
        if len(states) == MAX_STATES:
            raise ProjectionError("target state count exceeds budget")
        states.append(decode_state(reader.root()))
    reader.require_end()
    unique_states(states, 1356)
    if len(states) != 16913:
        raise ProjectionError("pinned target state count changed")
    return states


def project(native, target):
    by_name = {}
    for state in target:
        by_name.setdefault(state.name, []).append(state)
    rows = []
    counts = {"exact": 0, "projected": 0, "unavailable": 0}
    for source in sorted(native, key=lambda state: state.network_id):
        candidates = by_name.get(source.name)
        if candidates is None:
            destination = UNAVAILABLE
            counts["unavailable"] += 1
        else:
            source_properties = set(source.properties)
            matches = [state for state in candidates if set(state.properties) <= source_properties]
            if len(matches) != 1:
                raise ProjectionError(f"same-name projection has {len(matches)} matches: {source.name}")
            matched = matches[0]
            destination = matched.network_id
            category = "exact" if matched.properties == source.properties else "projected"
            if category == "exact" and destination != source.network_id:
                raise ProjectionError("exact state changes network ID")
            counts[category] += 1
        rows.append((source.network_id, source.raw_hash, destination))
    if counts != {"exact": 16296, "projected": 5584, "unavailable": 2080}:
        raise ProjectionError(f"pinned projection counts changed: {counts}")
    return rows, counts


def pinned_input(path, expected_sha256):
    with path.open("rb") as stream:
        payload = stream.read(MAX_BYTES + 1)
    if len(payload) > MAX_BYTES:
        raise ProjectionError(f"input exceeds byte budget: {path}")
    if hashlib.sha256(payload).hexdigest() != expected_sha256:
        raise ProjectionError(f"SHA256 pin mismatch: {path}")
    return payload


def terrain_alias_rows(native, target):
    by_name = {}
    target_by_name = {}
    for state in native:
        by_name.setdefault(state.name, []).append(state)
    for state in target:
        target_by_name.setdefault(state.name, []).append(state)
    missing_names = set(by_name) - set(target_by_name)
    if set(TERRAIN_ALIASES) != missing_names or len(missing_names) != 124:
        raise ProjectionError("terrain aliases must cover exactly the pinned missing names")
    rows = []
    for source_name, target_name in TERRAIN_ALIASES.items():
        sources = by_name[source_name]
        candidates = target_by_name.get(target_name, [])
        for source in sources:
            discarded = TERRAIN_DISCARDED_PROPERTIES.get(source_name, set())
            if not discarded <= {key for key, _, _ in source.properties}:
                raise ProjectionError(f"terrain alias discard schema changed: {source_name}")
            properties = {prop for prop in source.properties if prop[0] not in discarded}
            if source_name == "minecraft:straw_bed":
                # Bed's legacy direction runs south/west/north/east. Keep both halves and occupancy.
                directions = {"south": 0, "west": 1, "north": 2, "east": 3}
                cardinal = next((value for key, tag, value in properties
                                 if key == "minecraft:cardinal_direction" and tag == 8), None)
                if cardinal not in directions:
                    raise ProjectionError("invalid straw bed direction")
                properties.remove(("minecraft:cardinal_direction", 8, cardinal))
                properties.add(("direction", 3, directions[cardinal]))
            matches = [state for state in candidates if set(state.properties) == properties]
            if len(matches) != 1:
                raise ProjectionError(f"terrain alias has {len(matches)} matches: {source_name}")
            rows.append((source.network_id, matches[0].network_id))
    if len(rows) != 2080 or len({source for source, _ in rows}) != len(rows):
        raise ProjectionError("pinned terrain alias count changed")
    return sorted(rows)


def render_header(rows, aliases):
    lines = [
        "// Generated by tools/generate_block_projection.py; do not edit.",
        "// Native provenance: BDS 1.26.60.6 block registry (MSBR v1 capture).",
        f"// Native raw MSBR SHA256: {NATIVE_SHA256}",
        f"// Target raw NBT SHA256: {TARGET_SHA256}",
        "// Target: pmmp/BedrockData bdb44a48fb6beffb6e9f6864f06d2232eb62b6a3",
        "// https://github.com/pmmp/BedrockData/blob/bdb44a48fb6beffb6e9f6864f06d2232eb62b6a3/canonical_block_states.nbt",
        "// Target reference data: CC0-1.0; candidate build 1.26.30.31.",
        "// Candidate projection only: not exact target-build equivalence or runtime admission.",
        "// This generated table must not enable runtime integration.",
        "// 16296 exact, 5584 unique typed subsets, 2080 missing-name unavailable.",
        "// Unavailable target sentinel: 0x100000000ULL.",
        "#pragma once",
        "",
        "#include <array>",
        "#include <cstdint>",
        "",
        "namespace magicstar::packet_adapters::detail {",
        "",
        "struct P2225BlockProjectionRow {",
        "    std::uint32_t source;",
        "    std::uint32_t sourceHash;",
        "    std::uint64_t target;",
        "};",
        "",
        "inline constexpr std::array<P2225BlockProjectionRow, 23960> kP2225BlockProjectionRows{{",
    ]
    lines.extend(f"    {{0x{source:08x}U, 0x{raw_hash:08x}U, 0x{target:09x}ULL}},"
                 for source, raw_hash, target in rows)
    lines += ["}};", "", "// Display only: all 124 newer names have explicit lossy replacements.",
              "// Policy and limitations: docs/p1001-block-compatibility.md. Strict item lookup is unchanged.",
              "struct P2225TerrainAliasRow { std::uint32_t source; std::uint32_t target; };",
              f"inline constexpr std::array<P2225TerrainAliasRow, {len(aliases)}> kP2225TerrainAliasRows{{{{"]
    lines.extend(f"    {{0x{source:08x}U, 0x{target:08x}U}}," for source, target in aliases)
    lines += ["}};", "", "} // namespace magicstar::packet_adapters::detail", ""]
    return "\n".join(lines).encode("utf-8")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--native", required=True, type=Path)
    parser.add_argument("--target", required=True, type=Path)
    parser.add_argument("--output", required=True, type=Path)
    args = parser.parse_args()
    try:
        if args.output.resolve() in (args.native.resolve(), args.target.resolve()):
            raise ProjectionError("output must not overwrite an input")
        native = parse_native(pinned_input(args.native, NATIVE_SHA256))
        target = parse_target(pinned_input(args.target, TARGET_SHA256))
        rows, counts = project(native, target)
        aliases = terrain_alias_rows(native, target)
        header = render_header(rows, aliases)
        args.output.write_bytes(header)
    except (OSError, ProjectionError) as error:
        print(f"error: {error}", file=sys.stderr)
        return 1
    print(json.dumps({
        "native_sha256": NATIVE_SHA256, "target_sha256": TARGET_SHA256,
        "source_states": len(native), "source_types": len({state.name for state in native}),
        "target_states": len(target), "target_types": len({state.name for state in target}),
        **counts, "terrain_aliases": len(aliases), "output_sha256": hashlib.sha256(header).hexdigest(),
        "output_bytes": len(header),
    }, sort_keys=True))
    return 0


if __name__ == "__main__":
    sys.exit(main())
