#!/usr/bin/env python3
"""Verify the compact 924 registry delta and report pinned reference changes."""

import argparse
from collections import Counter
import gzip
import hashlib
import json
from pathlib import Path
import re
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))
from generate_p944_registry import PINS as P944_PINS, PaletteReader, decode_palette

DATA_REVISIONS = {924: "ad9bc6df5942fa61d0dacd88d24cca471fac8a79",
                  944: "96e312da22655aa7081dac943d450cafbf199d63"}
P924_PINS = {
    "block_palette.nbt": "51ff590dc5d38e6ebb352e71ee717f28724a3a6c962a313cce2fc186d083354c",
    "runtime_item_states.json": "cad0f19e726b4b5c895a69e1d90d5886479c911de216463282abf4129658d738",
    "item_components.nbt": "0ba9caa8dc64c2a75dde45e0e50d3a19dc6d6dd186c9230fe0adbf1e838cdfd7",
    "entity_identifiers.dat": P944_PINS["entity_identifiers.dat"],
}
PROTOCOL = "7163a6aedaefbc1d188431ef90ebc703b1138340"
CODEC = "bedrock-codec/src/main/java/org/cloudburstmc/protocol/bedrock/codec"
OUTPUT = Path(__file__).with_name("generated") / "924-to-944.json"
HEADER = ROOT / "src/MagicStar/PacketAdapters/P924/Data/P924RegistryData.h"


def git_blob(repo, obj):
    return subprocess.check_output(["git", "-C", str(repo), "show", obj])


class ComponentReader(PaletteReader):
    def value(self, tag, depth=0):
        if depth >= 32:
            raise ValueError("item component depth budget")
        # Preserve float bit patterns and NBT tag types in comparisons.
        if tag in (2, 5, 6):
            return self.take({2: 2, 5: 4, 6: 8}[tag])
        if tag in (7, 11, 12):
            return self.take(self.scalar("i") * {7: 1, 11: 4, 12: 8}[tag])
        if tag == 10:
            compound = {}
            while (child := self.scalar("B")) != 0:
                name = self.text()
                if name in compound or len(compound) >= 8192:
                    raise ValueError("invalid item compound")
                compound[name] = child, self.value(child, depth + 1)
            return compound
        return super().value(tag, depth)


def load_data(repo, protocol, pins):
    blobs = {}
    for name, digest in pins.items():
        blob = git_blob(repo, f"{DATA_REVISIONS[protocol]}:{name}")
        if hashlib.sha256(blob).hexdigest() != digest:
            raise ValueError(f"{protocol} source pin differs: {name}")
        blobs[name] = blob
    states = decode_palette(blobs["block_palette.nbt"], *(15845, 1321) if protocol == 924 else (15846, 1322))
    items = json.loads(blobs["runtime_item_states.json"])
    by_name = {row["name"]: row for row in items}
    if len(by_name) != len(items) or len({row["id"] for row in items}) != len(items):
        raise ValueError("duplicate item identity")
    components = ComponentReader(gzip.decompress(blobs["item_components.nbt"])).root()
    return {state.assigned_id: state for state in states}, by_name, components


def go_changes(p924, p944):
    def inputs(root):
        return {p.relative_to(root).as_posix(): p.read_bytes().replace(b"\r\n", b"\n")
                for p in root.rglob("*.go")}
    def fingerprint(files):
        manifest = "".join(f"{hashlib.sha256(files[name]).hexdigest()}  {name}\n" for name in sorted(files))
        return hashlib.sha256(manifest.encode("utf-8")).hexdigest()
    old, new = inputs(p924), inputs(p944)
    if not all(re.search(rb'CurrentProtocol\s*=\s*' + str(version).encode() + rb'\b', files["info.go"])
               for version, files in ((924, old), (944, new))):
        raise ValueError("expected gophertunnel 924 and 944 inputs")
    return {"protocol_tree_sha256": {924: fingerprint(old), 944: fingerprint(new)},
            "changed": sorted(name for name in old.keys() & new.keys() if old[name] != new[name]),
            "added": sorted(new.keys() - old.keys()), "removed": sorted(old.keys() - new.keys())}


def compare(args):
    blocks924, items924, components924 = load_data(args.cloudburst_data, 924, P924_PINS)
    blocks944, items944, components944 = load_data(args.cloudburst_data, 944, P944_PINS)
    removed_blocks = blocks944.keys() - blocks924.keys()
    removed_items = items944.keys() - items924.keys()
    if (len(removed_blocks) != 1 or any(blocks944.get(k) != v for k, v in blocks924.items()) or
            removed_items != {"minecraft:golden_dandelion"} or
            any(items944.get(k) != v for k, v in items924.items())):
        raise ValueError("924 identities can no longer be represented as a 944 exclusion")
    block_id, = removed_blocks
    item_name, = removed_items
    if blocks944[block_id].name != item_name:
        raise ValueError("expected the same exclusion in both registries")
    component_changes = sorted(name for name in components924.keys() & components944.keys()
                               if components924[name] != components944[name])
    codec = git_blob(args.cloudburst_protocol, f"{PROTOCOL}:{CODEC}/v944/Bedrock_v944.java").decode()
    report = {
        "direction": "924 -> 944",
        "cloudburst_data": DATA_REVISIONS,
        "cloudburst_protocol": PROTOCOL,
        "new_packets": {int(i): name for name, i in re.findall(r"\.registerPacket\((\w+)::new,[^,]+, (\d+),", codec)},
        "serializer_overrides": re.findall(r"\.updateSerializer\((\w+)\.class,", codec),
        "gophertunnel": go_changes(args.go_924, args.go_944),
        "blocks": {"counts": [len(blocks924), len(blocks944)], "common_identical": len(blocks924),
                   "added": {item_name: f"0x{block_id:08x}"}},
        "items": {"counts": [len(items924), len(items944)], "common_identical": len(items924),
                  "added": {item_name: items944[item_name]["id"]}},
        "typed_components": {"counts": [len(components924), len(components944)],
                             "common_changed": component_changes,
                             "added": sorted(components944.keys() - components924.keys()),
                             "removed": sorted(components924.keys() - components944.keys())},
        "shared_entity_directory_sha256": P924_PINS["entity_identifiers.dat"],
    }
    if component_changes or components924.keys() - components944.keys():
        raise ValueError(f"shared component definitions changed: {report['typed_components']}")
    header = f'''// Generated by tools/protocol_codegen/compare_924_944.py; do not edit.
#pragma once
#include <cstdint>
#include <string_view>

namespace magicstar::packet_adapters::detail {{
inline constexpr std::uint32_t kBlockIntroducedIn944 = 0x{block_id:08x}U;
inline constexpr std::string_view kItemIntroducedIn944 = "{item_name}";
}}
'''
    return {OUTPUT: json.dumps(report, indent=2, sort_keys=True) + "\n", HEADER: header}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("cloudburst-data", "cloudburst-protocol", "go-924", "go-944"):
        parser.add_argument("--" + name, type=Path, required=True)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    for path, content in compare(args).items():
        if args.check:
            if path.read_text(encoding="utf-8") != content:
                raise ValueError(f"stale artifact: {path.name}")
        else:
            path.write_bytes(content.encode("utf-8"))
        print(path.relative_to(ROOT).as_posix())


if __name__ == "__main__":
    main()
