"""Match the exact stock block items before and after the 1.20 block flattening."""

import argparse
import base64
from collections import defaultdict
import json
from pathlib import Path
import struct
import subprocess

from generate_120_blocks import (DATA_PINS, EARLY_FLATTENING_REVISION, PINS, ROOT, PaletteReader,
                                 atomic_write, canonical_hash, git_blob, require, upgrade, upgrade_steps)
from legacy_components import payload


ITEM_SCHEMA = "146507e04e03c75751ffb14eaa8b8ac832b9a754"
OUTPUT = ROOT / "src/MagicStar/Registries/BlockItems120Data.h"


class CreativeBlockReader(PaletteReader):
    # The creative list stores little-endian, uncompressed block NBT.
    def scalar(self, fmt):
        return struct.unpack("<" + fmt, self.take(struct.calcsize(fmt)))[0]


def creative(repo, revision):
    items = json.loads(git_blob(repo, revision + ":runtime_item_states.json"))
    identifiers = {r["name"]: r["id"] for r in items}
    require(len(items) == len(identifiers), "duplicate item names")
    groups = defaultdict(list)
    for entry in json.loads(git_blob(repo, revision + ":creative_items.json"))["items"]:
        if not entry.get("block_state_b64"):
            continue
        raw = base64.b64decode(entry["block_state_b64"], validate=True)
        block = CreativeBlockReader(raw).root()
        name = entry["id"]
        if block["name"] != (8, name):
            continue
        require(block["states"][0] == 10, "unexpected block state tag")
        groups[name].append((block["states"][1], entry.get("damage", 0)))
    return identifiers, groups


def rules_from(repo, revision, folder, numbers):
    paths = subprocess.check_output(["git", "-C", repo, "ls-tree", "-r", "--name-only", revision, folder],
                                    text=True).splitlines()
    selected = {n: [] for n in numbers}
    for path in paths:
        prefix = Path(path).name[:4]
        if prefix.isdigit() and int(prefix) in selected:
            selected[int(prefix)].append(path)
    require(all(len(v) == 1 for v in selected.values()), "missing or duplicate schema")
    return {k: json.loads(git_blob(repo, revision + ":" + v[0])) for k, v in selected.items()}


def metadata_rules(repo):
    result = defaultdict(dict)
    rules = rules_from(repo, ITEM_SCHEMA, "id_meta_upgrade_schema", range(121, 222, 10))
    for document in rules.values():
        for legacy, values in document.get("remappedMetas", {}).items():
            for meta, name in values.items():
                # Anvil rotations and two fern variants share an item name.
                # Their exact creative state is usable, an aux-only guess is not.
                result[legacy][name] = -1 if name in result[legacy] else int(meta)
    return result


def state_id(name, properties):
    fields = [(k, t, v) for k, (t, v) in properties.items()]
    return canonical_hash(name, fields)


def identify(legacy, properties, rules):
    name = legacy
    state = properties.copy()
    for rule in rules:
        name, state = upgrade(name, state, rule)
    return name, state


def profile(repo, pin, original, steps, connections, metadata):
    ids, groups = creative(repo, pin[0])
    host_ids, modern = original
    upgrades = [rule for n, rule in sorted(steps.items()) if n >= pin[-1]]
    rows = []
    for old, variants in groups.items():
        split = len(variants) > 1 and old in metadata
        for state, damage in variants:
            # 1.20 stores the non-placeable facing 0 on chest/furnace items.
            # Keep that exact pair separate from cardinal terrain projection.
            if not split and state != {"facing_direction": (3, 0)}:
                continue
            name, projected = identify(old, state, upgrades)
            if not split and "minecraft:cardinal_direction" not in projected:
                continue
            require(not damage and len(modern[name]) == 1 and not modern[name][0][1],
                    f"unexpected block item identity {old} / {name}")
            require(old in ids and name in host_ids and (old == name or name not in ids),
                    "conflicting modern and legacy item definitions")
            aux = metadata[old].get(name, 0 if name == old else None) if split else -1
            require(aux is not None and -1 <= aux < 32767, "missing ingredient metadata")
            current = modern[name][0][0]
            require(projected == current, "creative defaults disagree after the typed block upgrade")
            block = state_id(name, current)
            new_name, connected = upgrade(name, current.copy(), connections)
            require(new_name == name, "unexpected block item rename")
            updated = state_id(name, connected)
            # A merchant sends the actual typed compound, not the network hash.
            # Generate it from the same reversible item state used in inventory.
            encoded = payload(10, dict(sorted(state.items())))
            rows.append((host_ids[name], ids[old], aux, block, updated, state_id(old, state), name, old, encoded))
    for keys in ((0,), (1, 5)):
        require(len({tuple(r[i] for i in keys) for r in rows}) == len(rows), "ambiguous block item conversion")
    ingredients = [(row[1], row[2]) for row in rows if row[2] >= 0]
    require(len(set(ingredients)) == len(ingredients), "ambiguous legacy ingredient")
    return rows


def variant_ranges(data, block_schema, item_schema):
    steps = upgrade_steps(block_schema)
    extra = rules_from(block_schema, EARLY_FLATTENING_REVISION, "nbt_upgrade_schema", (291, 301, 351))
    connections = extra.pop(351)
    steps.update(extra)
    metadata = metadata_rules(item_schema)
    original = creative(data, DATA_PINS[898][0])
    ranges = defaultdict(list)
    for protocol, pin in PINS.items():
        rows = profile(data, pin, original, steps, connections, metadata)
        require(len(rows) == {589: 263, 594: 231, 618: 164, 622: 160, 630: 147,
                              649: 147, 662: 123, 671: 96}[protocol], "unexpected item coverage")
        for row in rows:
            ranges[row].append(protocol)
    return ranges


def header(ranges):
    lines = ["// Generated by tools/protocol_codegen/generate_120_variants.py from pinned vanilla data.",
             "#pragma once", "", '#include "MagicStar/Registries/Items120.h"', "",
             "namespace magicstar::translation {", "inline constexpr BlockItem120 blockItems120[] = {"]
    for (host, client, meta, block, updated, target, name, old, states), versions in sorted(ranges.items()):
        require(versions == [p for p in PINS if versions[0] <= p <= versions[-1]], "non-contiguous item range")
        literal = "".join(chr(c) if 32 <= c < 127 and c not in (34, 92) else f"\\{c:03o}" for c in states)
        lines.append(f'    {{{host}, {client}, {meta}, {versions[0]}, {versions[-1]}, '
                     f'0x{block:08x}U, 0x{updated:08x}U, 0x{target:08x}U, "{name}", '
                     f'"{old}", {{"{literal}", {len(states)}}}}},')
    print("block items", len(ranges), "profiles", len(PINS))
    return "\n".join(lines + ["};", "} // namespace magicstar::translation", ""])


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("data", type=Path)
    parser.add_argument("block_schema", type=Path)
    parser.add_argument("item_schema", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    content = header(variant_ranges(args.data, args.block_schema, args.item_schema))
    if args.check:
        require(OUTPUT.read_text(encoding="utf-8") == content, "stale 1.20 block item mapping")
    else:
        atomic_write(OUTPUT, content.encode("utf-8"))
