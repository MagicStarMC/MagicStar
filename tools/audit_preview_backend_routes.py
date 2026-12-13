#!/usr/bin/env python3
"""Verify the compiled 2225/2259 route policy against pinned public metadata."""

import argparse
import hashlib
import json
from pathlib import Path
import subprocess
from zipfile import BadZipFile

from audit_protocol_coverage import CLOUDBURST_COMMIT, CLOUDBURST_TSV_SHA256, cloudburst_inventory
from compare_mojang_protocol import compare


ARCHIVE_PINS = {
    2225: {
        "a030a45d825b9ec8ea6bb744283648d5db1c0111592a8fd5eb0096ff05a0464b",  # 26.60
        "b5b3d8efa56c672f98055d069099b84e6bbb1a8efc7fd39bd76b12abcb511164",  # 26.65
    },
    2259: {
        "5ceeef0fc8a414cfd3657d32fb0912fca6658a8f01013392da45484620d7c821",  # 26.70-preview.26
        "ac0d80c26a5f610381503c50de500deb66ff00b8135b1c4ddf006d58883a6321",  # 26.70
    },
}
PREVIEW_ADDED_DIRECTIONS = {
    361: ("C2S", "S2C"),
    362: ("C2S",),
    363: ("S2C",),
    364: ("C2S",),
    365: ("S2C",),
    366: ("S2C",),
    367: ("C2S", "S2C"),
}
NATIVE_NEGOTIATION = {143, 193}
DIRECTIONS = ("C2S", "S2C")


def read_pinned_delta(fixed: Path, preview: Path) -> dict:
    for protocol, path in ((2225, fixed), (2259, preview)):
        with path.open("rb") as stream:
            digest = hashlib.file_digest(stream, "sha256").hexdigest()
        if digest not in ARCHIVE_PINS[protocol]:
            raise ValueError(f"{path}: SHA-256 differs from the pinned {protocol} Mojang archive")
    delta = compare(fixed, preview)
    if (delta["base"]["protocol"], delta["candidate"]["protocol"]) != (2225, 2259):
        raise ValueError("expected Mojang protocol order 2225 then 2259")
    return delta


def expected_routes(delta: dict, cloudburst: dict) -> dict:
    changed = delta["affected_shared_packets"]
    added = delta["added_packets"]
    removed = delta["removed_packets"]
    if added.keys() != PREVIEW_ADDED_DIRECTIONS.keys() or not NATIVE_NEGOTIATION <= changed.keys():
        raise ValueError("Mojang delta and reviewed preview direction declarations disagree")
    directions = {packet: cloudburst[packet]["directions"] for packet in changed.keys() | removed.keys()}
    directions.update(PREVIEW_ADDED_DIRECTIONS)
    # Mojang's SetPassengerOfBlockPacket description specifies server-only
    # publication. The pinned Cloudburst codec marks the packet BOTH.
    directions[357] = ("S2C",)

    rows = {}
    for source, target in ((2225, 2259), (2259, 2225)):
        for packet in sorted(directions):
            if packet in added:
                route = "target_only_packet" if source == 2225 else "source_only_packet"
            elif packet in removed:
                route = "source_only_packet" if source == 2225 else "target_only_packet"
            elif packet in NATIVE_NEGOTIATION:
                route = "native_negotiation"
            else:
                route = "modeled_body"
            rows[source, target, packet] = tuple(
                route if direction in directions[packet] else "unsupported_direction" for direction in DIRECTIONS
            )
    return rows


def verify_route_rows(rows: list, expected: dict) -> None:
    if not isinstance(rows, list):
        raise ValueError("expected a JSON array from list-routes")
    actual = {}
    row_fields = {"source_protocol", "target_protocol", "packet_id", *DIRECTIONS}
    for row in rows:
        if not isinstance(row, dict) or row.keys() != row_fields:
            raise ValueError("invalid list-routes row")
        key = row["source_protocol"], row["target_protocol"], row["packet_id"]
        if any(type(value) is not int for value in key) or key in actual:
            raise ValueError(f"invalid or duplicate list-routes key {key}")
        actual[key] = tuple(row[direction] for direction in DIRECTIONS)
    for key in sorted(expected.keys() | actual.keys()):
        if expected.get(key) != actual.get(key):
            source, target, packet = key
            raise ValueError(f"{source} -> {target} packet {packet}: expected {expected.get(key)}, got {actual.get(key)}")


def audit(fixed: Path, preview: Path, tsv: Path, projection_cli: Path) -> dict:
    delta = read_pinned_delta(fixed, preview)
    expected = expected_routes(delta, cloudburst_inventory(tsv)[2225])
    completed = subprocess.run(
        [projection_cli.resolve(strict=True), "list-routes"],
        capture_output=True, check=True, encoding="utf-8", timeout=15,
    )
    if completed.stderr:
        raise ValueError(f"list-routes wrote to stderr: {completed.stderr.strip()}")
    rows = json.loads(completed.stdout)
    verify_route_rows(rows, expected)
    return {
        "outcome": "routes_match",
        "mojang": {"fixed": delta["base"], "preview": delta["candidate"]},
        "cloudburst": {"commit": CLOUDBURST_COMMIT, "lf_tsv_sha256": CLOUDBURST_TSV_SHA256},
        "changed_packet_ids": sorted(delta["affected_shared_packets"]),
        "added_packet_ids": sorted(delta["added_packets"]),
        "removed_packet_ids": sorted(delta["removed_packets"]),
        "directional_decisions": len(rows) * len(DIRECTIONS),
        "routes": rows,
    }


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("fixed", type=Path, help="Mojang 1.26.60 or 1.26.65 metadata ZIP")
    parser.add_argument("preview", type=Path, help="Mojang 1.26.70 or 1.26.70-preview.26 metadata ZIP")
    parser.add_argument("--cloudburst-tsv", required=True, type=Path, help="pinned Cloudburst direction inventory")
    parser.add_argument("--projection-cli", required=True, type=Path, help="built replay_backend_projection executable")
    args = parser.parse_args()
    try:
        report = audit(args.fixed, args.preview, args.cloudburst_tsv, args.projection_cli)
    except (OSError, ValueError, KeyError, BadZipFile, subprocess.SubprocessError) as error:
        parser.exit(1, f"preview route audit failed: {error}\n")
    print(json.dumps(report, indent=2))


if __name__ == "__main__":
    main()
