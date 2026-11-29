#!/usr/bin/env python3
"""Generate the pinned offline native-2225 to native-2168 block projection."""

import argparse
from collections import Counter, defaultdict
from dataclasses import dataclass
import hashlib
import json
import os
from pathlib import Path
import struct
import sys
import tempfile

from generate_block_projection import (
    TERRAIN_ALIASES, TERRAIN_DISCARDED_PROPERTIES, canonical_hash,
)

NATIVE_SHA256 = "6e4b9e116054552ff2fe4849072ad817e3dd36dc7f8b04ac278f5a2677c9f6ad"
TARGET_SHA256 = "71ccc96b6a9c2db100233167c8c255c98b3c64f7d2b46bbd929f4b11e56862dc"
TARGET_NORMALIZED_SHA256 = "a6e9b8009828a63bf90337f7ad5c9a63855b74bf1dfcdf357bb9e65f41974476"
SDK_COMMIT = "7a120c2feb11025736c3ae0b3e70ad2d584ccbd6"
PROBE_SHA256 = "18989d12265d12d358530cdef8c29a06f347840deca32463b100be113ef48dea"
MAX_BYTES = 32 * 1024 * 1024
MAX_STATES = 131072
MAX_TYPES = 8192
MAX_NBT_BYTES = 1024 * 1024
MAX_KEYS = 1024
MAX_DEPTH = 32
UNAVAILABLE = 0x100000000


class ProjectionError(ValueError):
    pass


class FixedNbtReader:
    """Read only the typed fixed little-endian NBT accepted by this registry."""

    def __init__(self, payload):
        if not 0 < len(payload) <= MAX_NBT_BYTES:
            raise ProjectionError("NBT root exceeds byte budget")
        self.payload = payload
        self.position = 0

    def take(self, count):
        end = self.position + count
        if count < 0 or end > len(self.payload):
            raise ProjectionError("truncated NBT")
        value = self.payload[self.position:end]
        self.position = end
        return value

    def byte(self):
        return self.take(1)[0]

    def text(self):
        length = struct.unpack("<H", self.take(2))[0]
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
            return struct.unpack("<i", self.take(4))[0]
        if tag == 8:
            return self.text()
        if tag != 10:
            raise ProjectionError(f"unsupported NBT tag {tag}")
        entries = {}
        while True:
            child_tag = self.byte()
            if child_tag == 0:
                return entries
            if len(entries) >= MAX_KEYS:
                raise ProjectionError("compound exceeds key budget")
            key = self.text()
            if key in entries:
                raise ProjectionError(f"duplicate NBT key {key!r}")
            entries[key] = (child_tag, self.value(child_tag, depth + 1))

    def root(self):
        if self.byte() != 10 or self.text() != "":
            raise ProjectionError("expected unnamed compound root")
        root = self.value(10, 1)
        if self.position != len(self.payload):
            raise ProjectionError("trailing NBT bytes")
        return root


@dataclass(frozen=True)
class BlockState:
    name: str
    properties: tuple
    version: int
    assigned_id: int
    raw_hash: int


def parse_registry(payload):
    if len(payload) > MAX_BYTES or len(payload) < 17 or payload[:5] != b"MSBR\x01":
        raise ProjectionError("invalid MSBR v1 header/size")
    palette, type_count, state_count = struct.unpack_from("<III", payload, 5)
    if palette != 1:
        raise ProjectionError("expected hashed palette 1")
    if not 0 < type_count <= MAX_TYPES or not 0 < state_count <= MAX_STATES:
        raise ProjectionError("registry count exceeds budget")
    position = 17
    states = []
    for _ in range(state_count):
        if len(payload) - position < 12:
            raise ProjectionError("truncated MSBR row")
        assigned_id, raw_hash, length = struct.unpack_from("<III", payload, position)
        position += 12
        if not 0 < length <= MAX_NBT_BYTES or length > len(payload) - position:
            raise ProjectionError("invalid NBT row length")
        root = FixedNbtReader(payload[position:position + length]).root()
        position += length
        if set(root) != {"name", "states", "version"}:
            raise ProjectionError("expected name/states/version root")
        if root["name"][0] != 8 or not root["name"][1].startswith("minecraft:"):
            raise ProjectionError("invalid block name")
        if root["states"][0] != 10 or root["version"][0] != 3:
            raise ProjectionError("invalid states/version types")
        properties = tuple(sorted((key, tag, value)
                                  for key, (tag, value) in root["states"][1].items()))
        if any(tag not in (1, 3, 8) for _, tag, _ in properties):
            raise ProjectionError("unsupported property tag")
        name = root["name"][1]
        if canonical_hash(name, properties) != raw_hash:
            raise ProjectionError("raw canonical FNV mismatch")
        states.append(BlockState(name, properties, root["version"][1], assigned_id, raw_hash))
    if position != len(payload):
        raise ProjectionError("trailing MSBR bytes")
    if len({state.name for state in states}) != type_count:
        raise ProjectionError("type count mismatch")
    if len({state.assigned_id for state in states}) != state_count:
        raise ProjectionError("duplicate assigned ID")
    if len({(state.name, state.properties) for state in states}) != state_count:
        raise ProjectionError("duplicate typed state")
    return states


def bounded_read(path):
    with path.open("rb") as stream:
        payload = stream.read(MAX_BYTES + 1)
    if len(payload) > MAX_BYTES:
        raise ProjectionError(f"input exceeds byte budget: {path}")
    return payload


def pinned_registry(path, digest, counts):
    payload = bounded_read(path)
    if hashlib.sha256(payload).hexdigest() != digest:
        raise ProjectionError(f"SHA256 pin mismatch: {path}")
    states = parse_registry(payload)
    if (len(states), len({state.name for state in states})) != counts:
        raise ProjectionError("pinned registry counts changed")
    if {state.version for state in states} != {18168865}:
        raise ProjectionError("pinned root version changed")
    return states


def collisions(states):
    groups = defaultdict(list)
    for state in states:
        groups[state.raw_hash].append(state.assigned_id)
    return [{"hash": raw_hash, "assignedIDs": sorted(ids)}
            for raw_hash, ids in sorted(groups.items()) if len(ids) > 1]


def normalized_digest(states):
    rows = []
    for state in states:
        root = {"name": (8, state.name), "version": (3, state.version),
                "states": (10, {key: (tag, value if tag != 1 or value < 128 else value - 256)
                                for key, tag, value in state.properties})}
        typed = json.dumps(["", root], sort_keys=True, ensure_ascii=False,
                           allow_nan=False, separators=(",", ":")).encode("utf-8")
        rows.append(struct.pack("<III", state.assigned_id, state.raw_hash, len(typed)) + typed)
    return hashlib.sha256(b"".join(sorted(rows))).hexdigest()


def validate_sidecar(path, states):
    try:
        sidecar = json.loads(bounded_read(path.with_suffix(".probe.json")))
    except (UnicodeDecodeError, json.JSONDecodeError) as error:
        raise ProjectionError("invalid probe JSON") from error
    if not isinstance(sidecar, dict):
        raise ProjectionError("probe metadata must be an object")
    expected = {
        "format": "MSBR-v1", "sdkVersion": "26.40.6", "sdkCommit": SDK_COMMIT,
        "protocol": 2168, "paletteType": 1, "blockTypes": 1379, "states": 17499,
        "permutationSlots": 31611, "permutationNonNull": 17499,
        "permutationCallbacks": 17499, "paletteEntries": 17499,
        "paletteMapEntries": 17499, "hashChecks": 17499, "paletteLookupChecks": 34998,
        "checks": {key: True for key in (
            "canonicalEngineCachedHash", "assignedIdLookup", "permutationCoverage",
            "palettePointerCoverage", "paletteMapCoverage", "uniqueAssignedIds")},
        "rawHashCollisionGroups": collisions(states),
    }
    for key, value in expected.items():
        if sidecar.get(key) != value or type(sidecar.get(key)) is not type(value):
            raise ProjectionError(f"probe metadata mismatch: {key}")
    if any(value is not True for value in sidecar["checks"].values()):
        raise ProjectionError("probe checks must be boolean true")
    actual_types = Counter(state.name for state in states)
    types = sidecar.get("types")
    if not isinstance(types, list) or len(types) != len(actual_types):
        raise ProjectionError("invalid probe types")
    seen = set()
    for entry in types:
        if not isinstance(entry, dict) or set(entry) != {"name", "slots", "nonNull", "callbacks"}:
            raise ProjectionError("invalid probe type schema")
        name = entry["name"]
        if not isinstance(name, str):
            raise ProjectionError("invalid probe type name")
        if name in seen or name not in actual_types:
            raise ProjectionError("duplicate/unknown probe type")
        seen.add(name)
        if (any(type(entry[key]) is not int for key in ("slots", "nonNull", "callbacks"))
                or entry["nonNull"] != actual_types[name] or entry["callbacks"] != actual_types[name]
                or type(entry["slots"]) is not int or entry["slots"] < actual_types[name]):
            raise ProjectionError(f"probe permutation mismatch: {name}")
    if sum(entry["slots"] for entry in types) != expected["permutationSlots"]:
        raise ProjectionError("probe slot total mismatch")
    return sidecar


def project(native, target):
    by_name = defaultdict(list)
    for state in target:
        by_name[state.name].append(state)
    rows = []
    counts = {"exact": 0, "same_name_projected": 0, "unavailable": 0}
    for source in sorted(native, key=lambda state: state.assigned_id):
        candidates = by_name.get(source.name)
        if candidates is None:
            destination = UNAVAILABLE
            counts["unavailable"] += 1
        else:
            properties = set(source.properties)
            matches = [state for state in candidates if set(state.properties) <= properties]
            if len(matches) != 1:
                raise ProjectionError(f"same-name projection has {len(matches)} matches: {source}")
            match = matches[0]
            destination = match.assigned_id
            counts["exact" if match.properties == source.properties else "same_name_projected"] += 1
        rows.append((source.assigned_id, source.raw_hash, destination))
    return rows, counts


def terrain_alias_rows(native, target):
    by_name = defaultdict(list)
    for state in target:
        by_name[state.name].append(state)
    rows = []
    holes = Counter()
    for source in native:
        if source.name in by_name:
            continue
        target_name = TERRAIN_ALIASES.get(source.name)
        if target_name is None:
            holes[source.name] += 1
            continue
        discarded = TERRAIN_DISCARDED_PROPERTIES.get(source.name, set())
        if not discarded <= {key for key, _, _ in source.properties}:
            raise ProjectionError(f"terrain discard schema changed: {source.name}")
        properties = {prop for prop in source.properties if prop[0] not in discarded}
        if source.name == "minecraft:straw_bed":
            directions = {"south": 0, "west": 1, "north": 2, "east": 3}
            cardinal = next((value for key, tag, value in properties
                             if key == "minecraft:cardinal_direction" and tag == 8), None)
            if cardinal not in directions:
                raise ProjectionError("invalid straw bed direction")
            properties.remove(("minecraft:cardinal_direction", 8, cardinal))
            properties.add(("direction", 3, directions[cardinal]))
        matches = [state for state in by_name.get(target_name, []) if set(state.properties) == properties]
        if len(matches) > 1:
            raise ProjectionError(f"ambiguous terrain alias: {source}")
        if not matches:
            holes[source.name] += 1
            continue
        rows.append((source.assigned_id, matches[0].assigned_id))
    return sorted(rows), dict(sorted(holes.items()))


def render_header(rows, aliases, counts, holes):
    lines = [
        "// Generated by tools/generate_p2168_block_projection.py; do not edit.",
        "// Offline projection only; this table does not enable runtime admission or hooks.",
        f"// Source native 2225 MSBR v1 SHA256: {NATIVE_SHA256}",
        f"// Target native 2168 repeat-verified MSBR v1 SHA256: {TARGET_SHA256}",
        f"// Target full typed-root/assigned-ID normalized SHA256: {TARGET_NORMALIZED_SHA256}",
        "// Target: LL 26.40.6 / BDS 1.26.40.8 / runtime 26.40.8-server.9.",
        f"// LL commit: {SDK_COMMIT}; probe DLL SHA256: {PROBE_SHA256}",
        "// Source: 23960 states / 1480 types; target: 17499 states / 1379 types.",
        f"// Strict counts: {json.dumps(counts, sort_keys=True)}",
        f"// Terrain aliases: {len(aliases)}; unresolved terrain states: {sum(holes.values())}.",
        "// Assigned IDs are captured independently of canonical raw hashes.",
        "// Source/target assigned-ID vs raw-hash differences: 1/1; raw-hash collisions: 0/0.",
        "// Unavailable target sentinel: 0x100000000ULL; terrain aliases are display only.",
        "#pragma once", "", "#include <array>", "#include <cstdint>", "",
        "namespace magicstar::packet_adapters::detail {", "",
        "struct P2168BlockProjectionRow {",
        "    std::uint32_t source;", "    std::uint32_t sourceHash;", "    std::uint64_t target;", "};", "",
        f"inline constexpr std::array<P2168BlockProjectionRow, {len(rows)}> kP2168BlockProjectionRows{{{{",
    ]
    lines.extend(f"    {{0x{source:08x}U, 0x{raw_hash:08x}U, 0x{target:09x}ULL}},"
                 for source, raw_hash, target in rows)
    lines += ["}};", "", "struct P2168TerrainAliasRow { std::uint32_t source; std::uint32_t target; };",
              f"inline constexpr std::array<P2168TerrainAliasRow, {len(aliases)}> kP2168TerrainAliasRows{{{{"]
    lines.extend(f"    {{0x{source:08x}U, 0x{target:08x}U}}," for source, target in aliases)
    lines += ["}};", "", "} // namespace magicstar::packet_adapters::detail", ""]
    return "\n".join(lines).encode("utf-8")


def atomic_write(path, payload):
    temporary = None
    try:
        with tempfile.NamedTemporaryFile(dir=path.parent, prefix=path.name + ".", delete=False) as stream:
            temporary = Path(stream.name)
            stream.write(payload)
            stream.flush()
            os.fsync(stream.fileno())
        os.replace(temporary, path)
    finally:
        if temporary is not None:
            temporary.unlink(missing_ok=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("native", "target", "target-repeat", "output"):
        parser.add_argument("--" + name, required=True, type=Path)
    args = parser.parse_args()
    try:
        inputs = (args.native, args.target, args.target_repeat,
                  args.target.with_suffix(".probe.json"), args.target_repeat.with_suffix(".probe.json"))
        if args.output.resolve() in {path.resolve() for path in inputs}:
            raise ProjectionError("output must not overwrite an input or sidecar")
        if args.target.resolve() == args.target_repeat.resolve():
            raise ProjectionError("repeat must be a separate capture file")
        native = pinned_registry(args.native, NATIVE_SHA256, (23960, 1480))
        target = pinned_registry(args.target, TARGET_SHA256, (17499, 1379))
        repeat = pinned_registry(args.target_repeat, TARGET_SHA256, (17499, 1379))
        if set(target) != set(repeat):
            raise ProjectionError("repeat full typed-root/assigned-ID set mismatch")
        if any(normalized_digest(states) != TARGET_NORMALIZED_SHA256 for states in (target, repeat)):
            raise ProjectionError("target full typed-root/assigned-ID normalized SHA256 mismatch")
        first_sidecar = validate_sidecar(args.target, target)
        second_sidecar = validate_sidecar(args.target_repeat, repeat)
        if first_sidecar != second_sidecar:
            raise ProjectionError("repeat probe sidecar mismatch")
        rows, counts = project(native, target)
        if counts != {"exact": 16873, "same_name_projected": 5640, "unavailable": 1447}:
            raise ProjectionError("pinned projection counts changed")
        aliases, holes = terrain_alias_rows(native, target)
        if holes or len(aliases) != counts["unavailable"]:
            raise ProjectionError("pinned terrain alias coverage changed")
        header = render_header(rows, aliases, counts, holes)
        report = {
            "native_sha256": NATIVE_SHA256, "target_sha256": TARGET_SHA256,
            "target_normalized_sha256": TARGET_NORMALIZED_SHA256,
            "source_states": len(native), "source_types": len({s.name for s in native}),
            "target_states": len(target), "target_types": len({s.name for s in target}),
            "source_raw_hash_collisions": collisions(native), "target_raw_hash_collisions": collisions(target),
            "source_id_raw_hash_differences": sum(s.assigned_id != s.raw_hash for s in native),
            "target_id_raw_hash_differences": sum(s.assigned_id != s.raw_hash for s in target),
            **counts, "terrain_aliases": len(aliases), "terrain_holes": holes,
            "output_sha256": hashlib.sha256(header).hexdigest(), "output_bytes": len(header),
        }
        atomic_write(args.output, header)
    except (OSError, ProjectionError) as error:
        print(f"error: {error}", file=sys.stderr)
        return 1
    print(json.dumps(report, sort_keys=True))
    return 0


if __name__ == "__main__":
    sys.exit(main())
