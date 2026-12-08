"""Inspect released Bedrock 1.21 compatibility without starting a server."""

from __future__ import annotations

import argparse
import json
import re
from dataclasses import asdict, dataclass
from pathlib import Path


RELEASE = "v0.2.0"
RELEASE_COMMIT = "857fee4236b187dbe6cfd1ae207407fbe87eea8d"
RELEASE_EVIDENCE = (
    f"https://github.com/MagicStarMC/MagicStar/blob/{RELEASE_COMMIT}"
    "/docs/bedrock-1.21-protocol-plan.md"
)
ENDSTONE_RANGES = (
    "https://github.com/EndstoneMC/bedrock-protocol/blob/"
    "683bc96dc618bef382e1534172558289e68a0156/README.md#supported-versions"
)
CLOUDBURST_CODECS = (
    "https://github.com/CloudburstMC/Protocol/tree/"
    "7163a6aedaefbc1d188431ef90ebc703b1138340/bedrock-codec"
)
HEADER = Path("src/MagicStar/PacketAdapters/P121/P121Protocol.h")
# Endstone's explicitly listed inclusive ranges, verified against the MagicStar
# release. These are protocol aliases, not claims that each patch was probed.
RANGES = (
    (685, 0, 1),
    (686, 2, 3),
    (712, 20, 23),
    (729, 30, 31),
    (748, 40, 44),
    (766, 50, 51),
    (776, 60, 62),
    (786, 70, 73),
    (800, 80, 84),
    (818, 90, 92),
    (819, 93, 95),
    (827, 100, 102),
    (844, 111, 114),
    (859, 120, 123),
    (860, 124, 124),
    (898, 130, 132),
)
ONLINE_NOT_COMPLETED = frozenset((685, 686, 712, 729, 748, 766))
ONLINE_PASSED = frozenset((898,))


@dataclass(frozen=True)
class Row:
    protocol: int
    client_versions: tuple[str, ...]
    bootstrap: str
    released_offline_world_entry: str
    released_stock_online_spawn: str


def catalog(repo: Path) -> tuple[Row, ...]:
    source = (repo / HEADER).read_text(encoding="utf-8-sig")
    descriptors = {
        int(proto): (version, layout)
        for proto, version, layout in re.findall(
            r'P121Release\s*\{\s*(\d+)\s*,\s*"([^"]+)"\s*,\s*'
            r"P121BootstrapLayout::(\w+)\s*\}",
            source,
        )
    }
    match = re.search(r"\bkP121SupportedProtocols\s*\{([\d\s,]+)\}", source)
    expected = {protocol: f"1.21.{first}" for protocol, first, _ in RANGES}
    if (
        match is None
        or tuple(map(int, re.findall(r"\d+", match[1]))) != tuple(expected)
        or {proto: data[0] for proto, data in descriptors.items()} != expected
        or any(data[1] == "Unreviewed" for data in descriptors.values())
    ):
        raise ValueError(
            "P121 descriptors or readiness IDs differ from the 16-row v0.2.0 baseline; "
            "pass --repo for the release checkout or refresh the evidence before reporting"
        )
    return tuple(
        Row(
            protocol,
            tuple(f"1.21.{patch}" for patch in range(first, last + 1)),
            descriptors[protocol][1],
            "passed_version_matched_probe",
            "passed_stock_probe"
            if protocol in ONLINE_PASSED
            else "probe_did_not_log_in"
            if protocol in ONLINE_NOT_COMPLETED
            else "not_verified",
        )
        for protocol, first, last in RANGES
    )


def main() -> int:
    parser = argparse.ArgumentParser(
        description="Report MagicStar's recorded v0.2.0 1.21 compatibility, not current runtime admission."
    )
    parser.add_argument("selector", nargs="*", help="exact protocol ID or client version (e.g. 819 or 1.21.93)")
    parser.add_argument("--repo", type=Path, default=Path(__file__).resolve().parents[1])
    parser.add_argument("--before-100", action="store_true", help="report pre-1.21.100 protocols only")
    parser.add_argument("--json", action="store_true", help="emit the evidence matrix as JSON")
    parser.add_argument(
        "--require-online",
        action="store_true",
        help="exit 1 if any selected protocol lacks a positive stock online spawn in the release record",
    )
    args = parser.parse_args()
    try:
        rows = catalog(args.repo)
    except (OSError, ValueError) as error:
        parser.error(str(error))
    if args.before_100:
        rows = tuple(row for row in rows if row.protocol < 827)
    by_selector = {
        key: row
        for row in rows
        for key in (str(row.protocol), *row.client_versions)
    }
    selected = {selector: by_selector.get(selector) for selector in args.selector}
    unknown = [selector for selector, row in selected.items() if row is None]
    if unknown:
        parser.error("not in the selected stable 1.21 evidence: " + ", ".join(unknown))
    if selected:
        rows = tuple(dict.fromkeys(row for row in selected.values() if row is not None))
    if args.json:
        print(json.dumps({
            "evidence_release": RELEASE,
            "evidence_commit": RELEASE_COMMIT,
            "evidence_backend": "BDS 1.26.60.6 / LeviLamina 26.60.9",
            "activation": "startup_gated",
            "sources": {
                "release_validation": RELEASE_EVIDENCE,
                "alias_ranges": ENDSTONE_RANGES,
                "codec_implementations": CLOUDBURST_CODECS,
            },
            "rows": [asdict(row) for row in rows],
        }, indent=2))
    else:
        print(f"Recorded {RELEASE} evidence on BDS 1.26.60.6 / LeviLamina 26.60.9.")
        print("Activation is startup-gated; this is not a live server status check.")
        for row in rows:
            versions = row.client_versions
            label = versions[0] if len(versions) == 1 else f"{versions[0]}–{versions[-1]}"
            print(f"{row.protocol:>3}  {label:<21}  offline world entry: passed  "
                  f"stock online spawn: {row.released_stock_online_spawn}")
        print(RELEASE_EVIDENCE)
    return int(args.require_online and any(
        row.released_stock_online_spawn != "passed_stock_probe" for row in rows
    ))


if __name__ == "__main__":
    raise SystemExit(main())
