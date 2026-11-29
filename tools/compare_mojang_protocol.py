#!/usr/bin/env python3
"""Compare two Mojang protocol metadata.zip releases offline.

The report tracks documented structure and local references. Use it to select
wire fixtures and native checks for a backend upgrade.
"""

from __future__ import annotations

import argparse
import hashlib
import io
import json
from pathlib import Path
from zipfile import BadZipFile, ZipFile


def load_metadata(path: Path) -> tuple[dict, dict, dict]:
    archive_bytes = path.read_bytes()
    protocols = set()
    schemas = {}
    packets = {}
    with ZipFile(io.BytesIO(archive_bytes)) as archive:
        for name in archive.namelist():
            if not name.endswith(".json"):
                continue
            if "/" in name or "\\" in name or name in schemas:
                raise ValueError(f"unexpected schema path or duplicate entry: {name}")
            schema = json.loads(archive.read(name))
            if not isinstance(schema, dict):
                raise ValueError(f"expected a schema object: {name}")
            protocol = schema.pop("x-protocol-version", None)
            if type(protocol) is not int or protocol <= 0:
                raise ValueError(f"missing or invalid protocol version: {name}")
            protocols.add(protocol)
            schema.pop("x-minecraft-version", None)
            schemas[name] = schema

            metadata = schema.get("$metaProperties", {})
            if not isinstance(metadata, dict):
                raise ValueError(f"expected a schema metadata object: {name}")
            packet_id = metadata.get("[cereal:packet]")
            if packet_id is not None:
                if type(packet_id) is not int or packet_id < 0 or packet_id in packets:
                    raise ValueError(f"invalid or duplicate packet ID {packet_id}: {name}")
                packets[packet_id] = name

    if len(protocols) != 1 or not packets:
        raise ValueError(f"expected exactly one protocol and at least one packet: {path}")
    archive_summary = {
        "file": path.name,
        "sha256": hashlib.sha256(archive_bytes).hexdigest(),
        "protocol": protocols.pop(),
        "schema_count": len(schemas),
        "packet_count": len(packets),
    }
    return schemas, packets, archive_summary


def local_references(schema):
    if isinstance(schema, dict):
        for key, value in schema.items():
            if key == "$ref" and isinstance(value, str) and not value.startswith("#"):
                yield value.removeprefix("./").partition("#")[0]
            yield from local_references(value)
    elif isinstance(schema, list):
        for value in schema:
            yield from local_references(value)


def reachable_schemas(references: dict, packet: str) -> set[str]:
    remaining = [packet]
    visited = set()
    while remaining:
        schema = remaining.pop()
        if schema not in visited:
            visited.add(schema)
            remaining.extend(references.get(schema, ()))
    return visited


def compare(base: Path, candidate: Path) -> dict:
    base_schemas, base_packets, base_summary = load_metadata(base)
    candidate_schemas, candidate_packets, candidate_summary = load_metadata(candidate)
    added = candidate_schemas.keys() - base_schemas.keys()
    removed = base_schemas.keys() - candidate_schemas.keys()
    changed = {
        name for name in base_schemas.keys() & candidate_schemas.keys()
        if json.dumps(base_schemas[name], sort_keys=True)
        != json.dumps(candidate_schemas[name], sort_keys=True)
    }
    differences = added | removed | changed
    base_refs = {name: set(local_references(schema)) for name, schema in base_schemas.items()}
    candidate_refs = {name: set(local_references(schema)) for name, schema in candidate_schemas.items()}
    affected_packets = {}
    for packet_id in sorted(base_packets.keys() & candidate_packets.keys()):
        base_packet = base_packets[packet_id]
        candidate_packet = candidate_packets[packet_id]
        all_refs = reachable_schemas(base_refs, base_packet) | reachable_schemas(
            candidate_refs, candidate_packet
        )
        affected_schemas = all_refs & differences
        if affected_schemas or base_packet != candidate_packet:
            affected_packets[packet_id] = {
                "base": base_packet,
                "candidate": candidate_packet,
                "schema_differences": sorted(affected_schemas),
            }

    return {
        "base": base_summary,
        "candidate": candidate_summary,
        "added_schemas": sorted(added),
        "removed_schemas": sorted(removed),
        "changed_schemas": sorted(changed),
        "added_packets": {
            packet_id: candidate_packets[packet_id]
            for packet_id in candidate_packets.keys() - base_packets.keys()
        },
        "removed_packets": {
            packet_id: base_packets[packet_id]
            for packet_id in base_packets.keys() - candidate_packets.keys()
        },
        "affected_shared_packets": affected_packets,
        "unresolved_base_references": sorted(set().union(*base_refs.values()) - base_schemas.keys()),
        "unresolved_candidate_references": sorted(set().union(*candidate_refs.values()) - candidate_schemas.keys()),
    }


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("base", type=Path, help="base release metadata.zip")
    parser.add_argument("candidate", type=Path, help="candidate release metadata.zip")
    args = parser.parse_args()
    try:
        print(json.dumps(compare(args.base, args.candidate), indent=2, sort_keys=True))
    except (OSError, BadZipFile, ValueError) as error:
        parser.exit(1, f"metadata comparison failed: {error}\n")


if __name__ == "__main__":
    main()
