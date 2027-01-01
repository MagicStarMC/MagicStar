"""Build sparse projections from 685 to each stable 1.20 block palette."""

import argparse
from collections import defaultdict
import json
from pathlib import Path
import subprocess

from generate_121_registry import (
    DATA_PINS, EARLY_FLATTENING_REVISION, PaletteReader, ROOT, atomic_write, canonical_hash,
    expand_gzip, git_blob, palette, require,
)

OUTPUT = ROOT / "src/MagicStar/Registries/Blocks120.h"
# CloudburstMC/Data revision, rows, unique names, palette version, first upgrade step.
PINS = {
    589: ("987afc05e779349ab4a0021bb4c36a46beaf83f9", 13141, 839, 18087969, 201),
    594: ("de93cde703c9df349255758e6aad3f5a36cb784a", 13141, 869, 18090528, 211),
    618: ("2ae741c6905f70dc108cab2c28b494d62019e859", 13129, 929, 18095666, 231),
    622: ("0b9b4920eee0d8fcde389b37c57a0f7a38eaa469", 13121, 929, 18098179, 241),
    630: ("13b1cfd35af739e4a6143278b9959495c3ea536d", 14127, 997, 18100737, 251),
    649: ("99f145ee24758c0a3c203f26788d21686dfe513b", 14133, 1028, 18103297, 261),
    662: ("9cc8404af2406af2ca912d827c379cdd9f252253", 14149, 1054, 18105860, 271),
    671: ("838db1510c3a1c635adf30daa41b6497a8d93c44", 14140, 1078, 18108419, 281),
}


def read_palette(repo, protocol):
    revision, count, names, version, _ = PINS[protocol]
    payload = git_blob(repo, revision + ":block_palette.nbt")
    if protocol not in (594, 649):
        return palette(payload, count, names, version)
    # In these two dumps network_id is an ordinal. The client negotiates
    # hashed network IDs, so recompute the same typed hash as the other six.
    kind, records = PaletteReader(expand_gzip(payload)).root()["blocks"][1]
    require(kind == 10 and len(records) == count, "unexpected palette shape")
    rows = {}
    for ordinal, block in enumerate(records):
        require(block["network_id"] == (3, ordinal) and block["version"] == (3, version)
                and block["name"][0] == 8 and block["states"][0] == 10, "unexpected ordinal data")
        name = block["name"][1]
        states = tuple(sorted((key, t, v) for key, (t, v) in block["states"][1].items()))
        index = 0xfffffffe if name == "minecraft:unknown" else canonical_hash(name, states)
        require(index and index not in rows, "duplicate or reserved block ID")
        rows[index] = (name, states)
    require(len({name for name, _ in rows.values()}) == names, "palette name count")
    return rows


def upgrade_steps(repo):
    revision = EARLY_FLATTENING_REVISION
    paths = subprocess.check_output(["git", "-C", repo, "ls-tree", "-r", "--name-only", revision,
                                     "nbt_upgrade_schema"], text=True).splitlines()
    steps = {}
    for path in paths:
        prefix = Path(path).name[:4]
        if prefix.isdigit() and 201 <= int(prefix) <= 281:
            require(int(prefix) not in steps, "duplicate upgrade step")
            steps[int(prefix)] = json.loads(git_blob(repo, revision + ":" + path))
    require(sorted(steps) == list(range(201, 282, 10)), "missing upgrade step")
    return steps


def typed(value):
    (tag, scalar), = value.items()
    return {"byte": 1, "int": 3, "string": 8}[tag], scalar


def flatten(rule, state):
    tag, value = state.pop(rule["flattenedProperty"])
    require(tag == {"byte": 1, "int": 3, "string": 8}[rule.get("flattenedPropertyType", "string")],
            "unexpected flattened property")
    suffix = rule.get("flattenedValueRemaps", {}).get(str(value), str(value))
    return rule["prefix"] + suffix + rule["suffix"]


def upgrade(name, state, rules):
    for match in rules.get("remappedStates", {}).get(name, ()):
        if all(state.get(key) == typed(value) for key, value in (match["oldState"] or {}).items()):
            name = flatten(match["newFlattenedName"], state)
            require(not match.get("newState"), "unexpected replacement state")
            return name, {key: state[key] for key in match.get("copiedState", ())}
    for prop, ref in rules.get("remappedPropertyValues", {}).get(name, {}).items():
        if prop in state:
            lookup = rules["remappedPropertyValuesIndex"][ref]
            state[prop] = next((typed(r["new"]) for r in lookup if typed(r["old"]) == state[prop]), state[prop])
    for old, new in rules.get("renamedProperties", {}).get(name, {}).items():
        if old in state:
            state[new] = state.pop(old)
    for key in rules.get("removedProperties", {}).get(name, ()):
        state.pop(key, None)
    for key, value in rules.get("addedProperties", {}).get(name, {}).items():
        state.setdefault(key, typed(value))
    if name in rules.get("flattenedProperties", {}):
        name = flatten(rules["flattenedProperties"][name], state)
    return rules.get("renamedIds", {}).get(name, name), state


def placed_state(row, candidates, old):
    if len(candidates) == 1:
        return candidates[0]
    # Chest and furnace items use facing 0. Only the horizontal facings
    # 2..5 can occur on a placed block, even when the upgrade table also
    # maps an unused vertical facing to the same compass direction.
    name, state = row
    if len(state) == 1 and state[0][:2] == ("minecraft:cardinal_direction", 8):
        direction = {"north": 2, "south": 3, "west": 4, "east": 5}.get(state[0][2])
        horizontal = [key for key in candidates if old[key] == (name, (("facing_direction", 3, direction),))]
        if len(horizontal) == 1:
            return horizontal[0]
    return 0


def projection(base, old, steps, first):
    reverse = defaultdict(list)
    rules = [steps[index] for index in sorted(steps) if index >= first]
    for block, (name, properties) in old.items():
        if block in base:
            require(base[block] == old[block], "cross-version hash collision")
            continue
        state = {k: (tag, value) for k, tag, value in properties}
        for rule in rules:
            name, state = upgrade(name, state, rule)
        reverse[name, tuple(sorted((k, t, v) for k, (t, v) in state.items()))].append(block)
    return {key: placed_state(row, reverse[row], old) for key, row in base.items() if key not in old}


def generate(repo, schema):
    revision, *counts = DATA_PINS[685]
    base = palette(git_blob(repo, revision + ":block_palette.nbt"), *counts)
    steps = upgrade_steps(schema)
    changes = defaultdict(list)
    for protocol, pin in PINS.items():
        old = read_palette(repo, protocol)
        mapping = projection(base, old, steps, pin[-1])
        for src, dst in mapping.items():
            changes[src, dst].append(protocol)
        for name in ("air", "grass_block", "dirt", "stone", "oak_planks", "oak_leaves", "grass_path"):
            for key, (block, _) in base.items():
                if block == "minecraft:" + name:
                    require(mapping.get(key, key) in old, f"{protocol} lacks {name}")
        print(protocol, len(old), len(mapping), "unavailable", sum(v == 0 for v in mapping.values()), flush=True)
    lines = ["// Generated by tools/protocol_codegen/generate_120_blocks.py from pinned palettes and upgrade rules.",
             "#pragma once", "", "#include <cstdint>", "", "namespace magicstar::translation {",
             "struct BlockChange120 { std::uint32_t from, to; std::uint16_t first, last; };",
             "inline constexpr BlockChange120 blockChanges120[] = {"]
    for (source, target), versions in sorted(changes.items()):
        require([p for p in PINS if versions[0] <= p <= versions[-1]] == versions, "non-contiguous palette change")
        lines.append(f"    {{0x{source:08x}U, 0x{target:08x}U, {versions[0]}, {versions[-1]}}},")
    return "\n".join(lines + ["};", "} // namespace magicstar::translation", ""])


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("data", type=Path)
    parser.add_argument("schema", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    content = generate(args.data, args.schema)
    if args.check:
        require(OUTPUT.read_text(encoding="utf-8") == content, "stale 1.20 block projection")
    else:
        atomic_write(OUTPUT, content.encode("utf-8"))
