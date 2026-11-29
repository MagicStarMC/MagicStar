#!/usr/bin/env python3
"""Generate or validate body-only NetworkSettings fixtures from Mojang metadata."""

import argparse
import json
from pathlib import Path
from struct import Struct
from zipfile import BadZipFile

from compare_mojang_protocol import load_metadata


REQUEST = Struct(">i")
SETTINGS_PREFIX = Struct("<HHBBI")
COMPRESSION = {0: "ZLib", 1: "Snappy", 65535: "None"}
RECOVERY = {0: "Default", 1: "Fast", 2: "Balanced"}
SETTINGS_FIELDS = (
    ("Compression Threshold", "uint16", (), None),
    ("CompressionAlgorithm", "uint16", ("Enum-as-Value",), "PacketCompressionAlgorithm"),
    ("Client Throttle Enabled", "boolean", (), None),
    ("Client Throttle Threshold", "uint8", (), None),
    ("Client Throttle Scalar", "float", (), None),
)
RECOVERY_FIELD = ("SCTP Recovery Profile", "uint8", ("Enum-as-Value",), "SctpRecoveryProfile")
REQUEST_FIELDS = (("ClientNetworkVersion", "int32", ("Big Endian",), None),)


def verify_payload(schemas, packets, packet_id, packet_name, fields):
    packet_file = f"{packet_name}.json"
    payload_file = f"{packet_name}Payload.json"
    if packets.get(packet_id) != packet_file or schemas[packet_file].get("$ref") != f"./{payload_file}":
        raise ValueError(f"packet {packet_id} has an unexpected {packet_name} wrapper")

    payload = schemas.get(payload_file, {})
    properties = payload.get("properties", {})
    required = payload.get("required", [])
    field_names = {field[0] for field in fields}
    if (payload.get("type") != "object" or not isinstance(properties, dict)
            or not isinstance(required, list) or len(required) != len(fields)
            or set(properties) != field_names or set(required) != field_names):
        raise ValueError(f"{payload_file} has an unexpected property set")

    for index, (name, underlying, options, reference) in enumerate(fields):
        field = properties[name]
        expected_ref = f"./{reference}.json" if reference else None
        if (not isinstance(field, dict) or type(field.get("x-ordinal-index")) is not int
                or field["x-ordinal-index"] != index or field.get("x-underlying-type") != underlying
                or field.get("x-serialization-options", []) != list(options)
                or field.get("$ref") != expected_ref):
            raise ValueError(f"{payload_file} has an unexpected wire layout for {name}")
    return properties


def verify_enum(schema, name, underlying, expected):
    names = schema.get("enum", [])
    values = schema.get("x-enum-binary-value", [])
    if (schema.get("type") != "string" or schema.get("x-underlying-type") != underlying
            or not isinstance(names, list) or not isinstance(values, list)
            or len(names) != len(expected) or len(values) != len(expected)
            or any(type(value) is not int for value in values)
            or dict(zip(values, names)) != expected):
        raise ValueError(f"{name} has unexpected wire enum values")


def verify_contract(schemas, packets, protocol):
    if protocol not in (2225, 2259):
        raise ValueError(f"unsupported metadata protocol {protocol}")

    request = verify_payload(schemas, packets, 193, "RequestNetworkSettingsPacket", REQUEST_FIELDS)
    version = request["ClientNetworkVersion"]
    if version.get("minimum") != protocol or version.get("maximum") != protocol:
        raise ValueError("packet 193 version bounds disagree with the metadata protocol")

    fields = SETTINGS_FIELDS + (RECOVERY_FIELD,) if protocol == 2259 else SETTINGS_FIELDS
    verify_payload(schemas, packets, 143, "NetworkSettingsPacket", fields)
    verify_enum(schemas.get("PacketCompressionAlgorithm.json", {}),
                "PacketCompressionAlgorithm", "uint16", COMPRESSION)
    if protocol == 2259:
        verify_enum(schemas.get("SctpRecoveryProfile.json", {}),
                    "SctpRecoveryProfile", "uint8", RECOVERY)


def request_record(protocol, body):
    if len(body) != REQUEST.size:
        raise ValueError(f"packet 193 must contain exactly {REQUEST.size} bytes")
    version, = REQUEST.unpack(body)
    if version != protocol:
        raise ValueError(f"packet 193 version {version} disagrees with metadata protocol {protocol}")
    return {"packet_id": 193, "body_hex": body.hex(), "protocol": version}


def settings_record(protocol, body):
    body_size = SETTINGS_PREFIX.size + (1 if protocol == 2259 else 0)
    if len(body) != body_size:
        raise ValueError(f"packet 143 for protocol {protocol} must contain exactly {body_size} bytes")

    threshold, algorithm, throttle, throttle_threshold, scalar_bits = SETTINGS_PREFIX.unpack_from(body)
    if algorithm not in COMPRESSION:
        raise ValueError(f"packet 143 has unknown compression algorithm {algorithm}")
    if throttle not in (0, 1):
        raise ValueError(f"packet 143 has invalid throttle boolean {throttle}")
    record = {
        "packet_id": 143,
        "body_hex": body.hex(),
        "compression_threshold": threshold,
        "compression_algorithm": COMPRESSION[algorithm],
        "client_throttle_enabled": bool(throttle),
        "client_throttle_threshold": throttle_threshold,
        "client_throttle_scalar_bits": f"0x{scalar_bits:08x}",
    }
    if protocol == 2259:
        recovery = body[SETTINGS_PREFIX.size]
        if recovery not in RECOVERY:
            raise ValueError(f"packet 143 has unknown SCTP recovery profile {recovery}")
        record["sctp_recovery_profile"] = RECOVERY[recovery]
    return record


def fixtures(protocol):
    prefixes = (
        SETTINGS_PREFIX.pack(0, 0, 0, 0, 0),
        SETTINGS_PREFIX.pack(0x1234, 1, 1, 200, 0x80000000),
        SETTINGS_PREFIX.pack(1, 65535, 1, 255, 0x3FA00000),
    )
    suffixes = [bytes([value]) for value in RECOVERY] if protocol == 2259 else [b""]
    return {
        "request": request_record(protocol, REQUEST.pack(protocol)),
        "responses": [settings_record(protocol, prefix + suffix)
                      for prefix in prefixes for suffix in suffixes],
    }


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("archive", type=Path, help="Mojang 2225 or 2259 metadata.zip")
    parser.add_argument("--request-hex", help="observed packet 193 body without its header")
    parser.add_argument("--response-hex", help="observed packet 143 body without its header")
    args = parser.parse_args()
    try:
        schemas, packets, metadata = load_metadata(args.archive)
        protocol = metadata["protocol"]
        verify_contract(schemas, packets, protocol)
        report = {"metadata": metadata}
        if args.request_hex is None and args.response_hex is None:
            report["generated_fixtures"] = fixtures(protocol)
        else:
            observed = {}
            if args.request_hex is not None:
                observed["request"] = request_record(protocol, bytes.fromhex(args.request_hex))
            if args.response_hex is not None:
                observed["response"] = settings_record(protocol, bytes.fromhex(args.response_hex))
            report["supplied_bodies"] = observed
        print(json.dumps(report, indent=2, sort_keys=True))
    except (OSError, BadZipFile, ValueError, TypeError) as error:
        parser.exit(1, f"network settings replay failed: {error}\n")


if __name__ == "__main__":
    main()
