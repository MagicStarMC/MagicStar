#!/usr/bin/env python3
"""Generate item identity facts from the fixed native 2225/2168 captures."""

import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import struct
import sys
import tempfile


SOURCE_SHA256 = "fe1db2e3fda96a46db4c29c5fb08b91f7744cdd2058b4a09545da9a16bc01fff"
TARGET_SHA256 = "8dfa8ec8c6e27d2dd54d25bd95ac91cd5eb5a636b07c761e2a9a1464fd31c7b7"
MAX_BYTES = 1024 * 1024
MAX_METADATA_BYTES = 8 * MAX_BYTES
ROLES = {"source2225": (2080, SOURCE_SHA256), "target2168": (1976, TARGET_SHA256)}
# Pin decoded rows as well: typed NBT hashes are SDK evidence, not re-parsed here.
ROW_SHA256 = {
    "source2225": "e15db0bf26a84653b7f41946bd4a6c8135b958a086914465c5f371fad1deb34a",
    "target2168": "a21ae4589f6828e1452c9d4e70fed925236da85c3d50dafb2a7540eaf8bab2a1",
}
GUARD = "MAGICSTAR_PACKETADAPTERS_P2168ITEMREGISTRYDATA_H_"


class RegistryError(ValueError):
    pass


def require(condition, message):
    if not condition:
        raise RegistryError(message)


def digest(payload):
    return hashlib.sha256(payload).hexdigest()


def bounded_read(path, limit):
    with path.open("rb") as stream:
        payload = stream.read(limit + 1)
    require(len(payload) <= limit, f"input exceeds byte budget: {path}")
    return payload


def unique_object(pairs):
    result = {}
    for key, value in pairs:
        require(key not in result, f"duplicate JSON key: {key}")
        result[key] = value
    return result


def read_metadata(path):
    try:
        metadata = json.loads(bounded_read(path, MAX_METADATA_BYTES),
                              object_pairs_hook=unique_object)
    except (UnicodeDecodeError, json.JSONDecodeError) as error:
        raise RegistryError(f"invalid SDK metadata: {path}") from error
    require(isinstance(metadata, dict), "SDK metadata must be an object")
    return metadata


def varuint32(payload, position):
    start = position
    value = 0
    for shift in range(0, 35, 7):
        require(position < len(payload), "truncated varuint32")
        byte = payload[position]
        position += 1
        require(shift < 28 or byte <= 15, "varuint32 overflow")
        value |= (byte & 127) << shift
        if byte < 128:
            require(position - start == max(1, (value.bit_length() + 6) // 7),
                    "noncanonical varuint32")
            return value, position
    raise RegistryError("unterminated varuint32")


def validate_registry(body, metadata, count, body_hash):
    require(digest(body) == body_hash, "pinned body SHA256 mismatch")
    require(isinstance(metadata, dict), "role metadata must be an object")
    require(type(metadata.get("count")) is int and metadata["count"] == count,
            "SDK count mismatch")
    require(metadata.get("bodySha256") == body_hash, "SDK body SHA256 mismatch")
    rows = metadata.get("rows")
    require(isinstance(rows, list) and len(rows) == count, "SDK row count mismatch")
    wire_count, position = varuint32(body, 0)
    require(wire_count == count, "wire count mismatch")
    by_name = {}
    ids = set()
    integer_fields = ("runtimeId", "version", "start", "end", "idOffset", "nbtOffset")
    for index, row in enumerate(rows):
        require(isinstance(row, dict), "SDK row must be an object")
        require(all(type(row.get(key)) is int for key in integer_fields),
                "invalid row integer field")
        require(type(row.get("componentBased")) is bool, "invalid component flag")
        if "index" in row:
            require(type(row["index"]) is int and row["index"] == index,
                    "row index mismatch")
        name = row.get("name")
        require(isinstance(name, str) and re.fullmatch(r"minecraft:[a-z0-9_.]+", name),
                "invalid item name")
        require(name not in by_name, "duplicate item name")
        runtime_id = row["runtimeId"]
        require(-32768 <= runtime_id <= 32767 and runtime_id != 0,
                "invalid or reserved runtime ID")
        require(runtime_id not in ids, "duplicate runtime ID")
        require(row["start"] == position and position < row["end"] <= len(body),
                "noncontiguous or invalid entry span")
        length, position = varuint32(body, position)
        encoded_name = name.encode("utf-8")
        require(length == len(encoded_name) and body[position:position + length] == encoded_name,
                "wire name mismatch")
        position += length
        require(position == row["idOffset"] and position + 3 <= row["end"],
                "ID offset mismatch")
        require(struct.unpack_from("<h", body, position)[0] == runtime_id,
                "little-endian int16 ID mismatch")
        position += 2
        require(body[position] in (0, 1) and body[position] == int(row["componentBased"]),
                "wire component flag mismatch")
        position += 1
        encoded_version, position = varuint32(body, position)
        version = (encoded_version >> 1) ^ -(encoded_version & 1)
        require(-2147483648 <= row["version"] <= 2147483647 and version == row["version"],
                "wire version mismatch")
        require(position == row["nbtOffset"] and position < row["end"],
                "NBT offset mismatch")
        require(row.get("rawEntrySha256") == digest(body[row["start"]:row["end"]]),
                "raw entry SHA256 mismatch")
        require(isinstance(row.get("typedDataSha256"), str)
                and re.fullmatch(r"[0-9a-f]{64}", row["typedDataSha256"]),
                "invalid typed NBT SHA256")
        nbt = body[position:row["end"]]
        # The body pins and two independent SDK decodes establish NBT boundaries.
        # Do not duplicate the SDK's network NBT parser or embed component assets.
        if "dataEmpty" in row:
            require(type(row["dataEmpty"]) is bool and row["dataEmpty"] == (nbt == b"\x0a\x00\x00"),
                    "empty NBT metadata mismatch")
        by_name[name] = {**row, "nbt": nbt}
        ids.add(runtime_id)
        position = row["end"]
    require(position == len(body), "trailing registry bytes")
    return by_name


def load_facts(input_root):
    reports = [read_metadata(input_root / sdk / "decoded.json")
               for sdk in ("sdk2168", "sdk2225")]
    registries = {}
    for role, (count, body_hash) in ROLES.items():
        require(all(role in report for report in reports), f"missing SDK role: {role}")
        require(all(isinstance(report[role], dict) for report in reports),
                "role metadata must be an object")
        for key in ("count", "bodySha256", "rows"):
            require(reports[0][role].get(key) == reports[1][role].get(key),
                    f"cross-SDK {role} {key} mismatch")
        body = bounded_read(input_root / (role + ".bin"), MAX_BYTES)
        # Validate each SDK separately so Python's bool/int equality cannot mask types.
        for report in reports:
            registries[role] = validate_registry(body, report[role], count, body_hash)
            canonical_rows = json.dumps(report[role]["rows"], sort_keys=True,
                                        separators=(",", ":"), ensure_ascii=False).encode("utf-8")
            require(digest(canonical_rows) == ROW_SHA256[role], "pinned SDK rows SHA256 mismatch")
    source = registries["source2225"]
    target = registries["target2168"]
    require(target.keys() <= source.keys(), "target names absent from source")
    require(len(source.keys() - target.keys()) == 104, "source-only count changed")
    require(sum(source[name]["runtimeId"] != row["runtimeId"]
                for name, row in target.items()) == 259, "common ID change count changed")
    for name, row in target.items():
        require(all(source[name][key] == row[key]
                    for key in ("version", "componentBased", "typedDataSha256", "nbt")),
                f"common definition changed: {name}")
    require(source["minecraft:air"]["runtimeId"] == target["minecraft:air"]["runtimeId"] == -158,
            "air identity changed")
    return [(name, row["runtimeId"], target[name]["runtimeId"] if name in target else 0,
             row["componentBased"], row["version"], len(row["nbt"]), digest(row["nbt"]))
            for name, row in sorted(source.items())]


def render_header(facts):
    lines = [
        "// Generated by tools/generate_p2168_item_registry.py; do not edit.",
        "// Fixed native captures; contains identity facts and NBT hashes.",
        "// Both SDKs agree on typed NBT; SDK rewrite bytes can differ.",
        f"#ifndef {GUARD}", f"#define {GUARD}", "",
        "#include <array>", "#include <cstddef>", "#include <cstdint>",
        "#include <string_view>", "", "namespace magicstar::packet_adapters::detail {", "",
        "struct P2168ItemRegistryFact {", "  std::string_view name;",
        "  std::int16_t source_id;", "  std::int16_t target_id;",
        "  bool component_based;", "  std::int32_t version;",
        "  std::size_t nbt_size;", "  std::string_view nbt_sha256;", "};", "",
        "inline constexpr std::string_view kP2168ItemRegistrySourceSha256 =",
        f'    "{SOURCE_SHA256}";',
        "inline constexpr std::string_view kP2168ItemRegistryTargetSha256 =",
        f'    "{TARGET_SHA256}";',
        "inline constexpr std::size_t kP2168ItemRegistryAdvertisableCount = 1976;",
        "inline constexpr std::size_t kP2168ItemRegistrySourceOnlyCount = 104;",
        "inline constexpr std::size_t kP2168ItemRegistryChangedIdCount = 259;", "",
        "// target_id == 0 marks 104 known source-only items that cannot be advertised.",
        "// Neither captured registry uses ID 0; minecraft:air is -158 in both.",
        "// All 2080 source entries are retained, sorted by name.",
        "inline constexpr std::array<P2168ItemRegistryFact, 2080>",
        "    kP2168ItemRegistryFacts{{",
    ]
    for name, source_id, target_id, component, version, nbt_size, nbt_hash in facts:
        fields = [f'"{name}"', str(source_id), str(target_id),
                  str(component).lower(), str(version), str(nbt_size), f'"{nbt_hash}"']
        line = "        {"
        for index, field in enumerate(fields):
            suffix = "}," if index == len(fields) - 1 else ","
            separator = "" if line.endswith("{") or line == "         " else " "
            if len(line + separator + field + suffix) > 80:
                lines.append(line)
                line = "         "
                separator = ""
            line += separator + field + suffix
        lines.append(line)
    lines += ["    }};", "", "}  // namespace magicstar::packet_adapters::detail", "",
              f"#endif  // {GUARD}", ""]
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
    parser.add_argument("--input-root", required=True, type=Path)
    parser.add_argument("--output", required=True, type=Path)
    parser.add_argument("--check", action="store_true", help="compare without writing")
    args = parser.parse_args()
    try:
        inputs = [args.input_root / (role + ".bin") for role in ROLES]
        inputs += [args.input_root / sdk / "decoded.json" for sdk in ("sdk2168", "sdk2225")]
        require(args.output.resolve() not in {path.resolve() for path in inputs},
                "output must not overwrite an input")
        facts = load_facts(args.input_root)
        header = render_header(facts)
        if args.check:
            require(args.output.read_bytes() == header, "generated header is stale")
        else:
            atomic_write(args.output, header)
    except (OSError, RegistryError) as error:
        print(f"error: {error}", file=sys.stderr)
        return 1
    print(json.dumps({"source": len(facts), "advertisable": 1976, "sourceOnly": 104,
                      "changedIds": 259, "outputSha256": digest(header)}, sort_keys=True))
    return 0


if __name__ == "__main__":
    sys.exit(main())
