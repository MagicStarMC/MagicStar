#!/usr/bin/env python3
"""Generate or validate body-only ResourcePackStack fixtures from Mojang metadata."""

import argparse
import json
from pathlib import Path
from zipfile import BadZipFile

from compare_mojang_protocol import load_metadata


MAX_BODY_BYTES = 1024 * 1024
MAX_PACKS = 65535
EDITOR_FLAGS = {1: "Core", 2: "Annotation"}
BOOLEAN = {"type": "boolean", "x-underlying-type": "boolean"}
STRING = {"type": "string"}
STACK_PREFIX_FIELDS = {
    "Texture Pack Required": BOOLEAN,
    "Texture Pack List": {
        "type": "array",
        "items": {"$ref": "./PackInstanceId.json"},
        "maxItems": MAX_PACKS,
    },
    "Base Game Version": STRING,
    "Experiments": {"$ref": "./Experiments.json"},
}
EDITOR_FIELD = {
    "$ref": "./EditorPackType.json",
    "x-underlying-type": "uint8",
    "x-serialization-options": ["Enum-as-Value", "Allow unknown enum values"],
}


def verify_fields(schemas, filename, fields):
    schema = schemas.get(filename, {})
    properties = schema.get("properties")
    required = schema.get("required")
    if (schema.get("type") != "object" or not isinstance(properties, dict)
            or set(properties) != set(fields) or not isinstance(required, list)
            or len(required) != len(fields) or set(required) != set(fields)):
        raise ValueError(f"{filename} has an unexpected property set")
    for ordinal, (name, expected) in enumerate(fields.items()):
        field = properties[name]
        if not isinstance(field, dict) or type(field.get("x-ordinal-index")) is not int:
            raise ValueError(f"{filename} has an invalid wire field {name}")
        layout = {key: value for key, value in field.items() if key != "description"}
        if layout != (expected | {"x-ordinal-index": ordinal}):
            raise ValueError(f"{filename} has an unexpected wire layout for {name}")


def verify_contract(schemas, packets, protocol):
    if protocol not in (2225, 2259):
        raise ValueError(f"unsupported metadata protocol {protocol}")
    packet = "ResourcePackStackPacket.json"
    payload = "ResourcePackStackPacketPayload.json"
    if packets.get(7) != packet or schemas[packet].get("$ref") != f"./{payload}":
        raise ValueError("packet 7 has an unexpected ResourcePackStack wrapper")

    fields = ({"Include Editor Packs": BOOLEAN} if protocol == 2225
              else {"Editor Pack Types": EDITOR_FIELD})
    verify_fields(schemas, payload, STACK_PREFIX_FIELDS | fields)
    verify_fields(schemas, "PackInstanceId.json",
                  {"Pack ID": STRING, "Version": STRING, "Sub Pack Name": STRING})
    verify_fields(schemas, "Experiments.json", {
        "Toggles": {
            "type": "array",
            "items": {"$ref": "./ExperimentToggle.json"},
            "x-serialization-options": ["No size compression"],
        },
        "ExperimentsEverToggled": BOOLEAN,
    })
    verify_fields(schemas, "ExperimentToggle.json", {"Name": STRING, "Enabled": BOOLEAN})
    if protocol == 2259:
        editor = schemas.get("EditorPackType.json", {})
        values = editor.get("x-enum-binary-value")
        if (editor.get("type") != "string" or editor.get("x-underlying-type") != "uint8"
                or editor.get("enum") != ["None", *EDITOR_FLAGS.values()]
                or values != [0, *EDITOR_FLAGS] or any(type(value) is not int for value in values)):
            raise ValueError("EditorPackType.json has unexpected wire enum values")


class StackCursor:
    def __init__(self, body):
        self.body = body
        self.offset = 0

    def remaining(self):
        return len(self.body) - self.offset

    def take(self, size):
        if size > self.remaining():
            raise ValueError("truncated packet 7 body")
        start = self.offset
        self.offset += size
        return self.body[start:self.offset]

    def octet(self):
        return self.take(1)[0]

    def boolean(self):
        value = self.octet()
        if value > 1:
            raise ValueError(f"invalid packet 7 boolean at byte {self.offset - 1}")
        return bool(value)

    def varuint32(self):
        value = 0
        for shift in range(0, 32, 7):
            octet = self.octet()
            payload = octet & 0x7f
            if shift == 28 and payload > 15:
                break
            value |= payload << shift
            if octet < 128:
                if shift and payload == 0:
                    break
                return value
        raise ValueError("invalid packet 7 VarUInt32")

    def string_hex(self):
        return self.take(self.varuint32()).hex()


def stack_record(protocol, body):
    if len(body) > MAX_BODY_BYTES:
        raise ValueError(f"packet 7 exceeds the {MAX_BODY_BYTES}-byte replay budget")
    cursor = StackCursor(body)
    required = cursor.boolean()
    pack_count = cursor.varuint32()
    if pack_count > MAX_PACKS or pack_count > cursor.remaining() // 3:
        raise ValueError("invalid packet 7 resource pack count")
    packs = [{
        "id_hex": cursor.string_hex(),
        "version_hex": cursor.string_hex(),
        "sub_pack_name_hex": cursor.string_hex(),
    } for _ in range(pack_count)]
    base_version = cursor.string_hex()
    # Experiment counts use fixed little-endian uint32 on the 2225 wire.
    toggle_count = int.from_bytes(cursor.take(4), "little")
    if toggle_count > cursor.remaining() // 2:
        raise ValueError("invalid packet 7 experiment count")
    toggles = [{"name_hex": cursor.string_hex(), "enabled": cursor.boolean()}
               for _ in range(toggle_count)]
    ever_toggled = cursor.boolean()
    editor_offset = cursor.offset
    if protocol == 2225:
        editor = {"include_editor_packs": cursor.boolean()}
    else:
        mask = cursor.octet()
        if mask & ~sum(EDITOR_FLAGS):
            raise ValueError(f"packet 7 has unknown Editor pack bits 0x{mask:02x}")
        editor = {
            "editor_pack_mask": mask,
            "editor_pack_types": [name for bit, name in EDITOR_FLAGS.items() if mask & bit],
        }
    if cursor.remaining():
        raise ValueError("trailing bytes after packet 7 Editor field")
    return {
        "packet_id": 7,
        "body_hex": body.hex(),
        "texture_pack_required": required,
        "texture_packs": packs,
        "base_game_version_hex": base_version,
        "experiment_toggles": toggles,
        "experiments_ever_toggled": ever_toggled,
        "editor_field_offset": editor_offset,
        **editor,
    }


def fixtures(protocol):
    prefixes = (
        bytes(8),
        b"\x01\x01\x03one\x031.0\x00\x061.26.0\x02\x00\x00\x00\x02on\x01\x03off\x00\x01",
    )
    return [stack_record(protocol, prefix + bytes([editor]))
            for prefix in prefixes for editor in range(2 if protocol == 2225 else 4)]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("archive", type=Path, help="Mojang 2225 or 2259 metadata.zip")
    inputs = parser.add_mutually_exclusive_group()
    inputs.add_argument("--body-hex", help="packet 7 body without its packet header")
    inputs.add_argument("--body-file", type=Path, help="binary packet 7 body without its packet header")
    args = parser.parse_args()
    try:
        schemas, packets, metadata = load_metadata(args.archive)
        protocol = metadata["protocol"]
        verify_contract(schemas, packets, protocol)
        report = {"metadata": metadata}
        if args.body_hex is not None:
            report["supplied_body"] = stack_record(protocol, bytes.fromhex(args.body_hex))
        elif args.body_file is not None:
            with args.body_file.open("rb") as source:
                report["supplied_body"] = stack_record(protocol, source.read(MAX_BODY_BYTES + 1))
        else:
            report["generated_fixtures"] = fixtures(protocol)
        print(json.dumps(report, indent=2, sort_keys=True))
    except (OSError, BadZipFile, ValueError, TypeError) as error:
        parser.exit(1, f"resource pack stack replay failed: {error}\n")


if __name__ == "__main__":
    main()
