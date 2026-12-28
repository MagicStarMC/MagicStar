#!/usr/bin/env python3
"""Generate 1.21 registry deltas from the public 924 reference."""

import argparse
from collections import Counter
from functools import lru_cache
import gzip
import hashlib
import io
import json
from pathlib import Path
import re
import subprocess
import sys

from compare_924_944 import ComponentReader, P924_PINS, git_blob
from generate_block_projection import NbtReader, canonical_hash
from generate_p944_registry import PaletteReader
from generate_p2168_item_registry import atomic_write, unique_object

ROOT = Path(__file__).resolve().parents[2]
OUTPUT = Path(__file__).with_name("generated") / "wave1-registry.json"
HEADER = ROOT / "src/MagicStar/PacketAdapters/P121/Data/P121RegistryDelta.h"
BASE_PROTOCOL = 924
EARLY_FLATTENING_SCHEMA = "0291_1.21.0.25_beta_to_1.21.20.24_beta.json"
EARLY_FLATTENING_REVISION = "0686edd229b93e9318579ce819d031eb8319a33b"
EARLY_FLATTENING_SHA256 = "9445a3610f457d93a513ec5fae7e71b8c1a260b937189e9b7f9cb6b68cdeb174"
WAVE_ONE = (827, 844, 859, 860, 898)
WAVE_TWO = (776, 786, 800, 818, 819)
WAVE_THREE = (685, 686, 712, 729, 748, 766)
DATA_PINS = {
    685: ("623e8190ef88c04e0648e595b53e84d1b220efb6", 14160, 1100, 18153475),
    712: ("cac626256d74a2ae9a1018408cb966208b1616de", 14151, 1189, 18158598),
    729: ("fec9d6d7499e2a8ddf2e181d67bd9fd223aaf1cc", 14150, 1212, 18161159),
    748: ("73bda57f9afa3dfebc584b691e3fd7763531eaf3", 14196, 1219, 18163713),
    766: ("3cf7ef4e5a0f2c9d8954a7a387190161053ec969", 15162, 1253, 18163713),
    776: ("205e8996730919a18f0f214b580167c3b4744406", 15168, 1253),
    786: ("44bd421f6792e713cb03b8653d5c26c046ce935d", 15237, 1260),
    800: ("aea95eaf4ca372fb8bc6e0d80e5de43fe0b218a9", 15253, 1261),
    818: ("a8996250ec2b7512072a6b68470a75e9235be955", 15253, 1261),
    819: ("61d0fcb053c9fc5ffed1b930d4474b5f5927e95f", 15253, 1261),
    827: ("6b0c5029bd3592ac7a368482d29d205af9a71dbe", 15285, 1269),
    844: ("10d55f78f5390713a5c3859591bf4d4035f7c9de", 15845, 1321),
    859: ("32ea82fb1754d8bce9913dda50ebb776cec3d388", 15845, 1321),
    898: ("cbcbb9a816f160db7c2142149542a7f06bcf2651", 15845, 1321),
    924: ("ad9bc6df5942fa61d0dacd88d24cca471fac8a79", 15845, 1321),
}
DATA_ALIASES = {686: 685, 860: 859}
OTHER_DATA = ("creative_items.json", "recipes.json")
PMMP_PINS = {
    685: ("cae40bde98081b388c4d3ab59d45b8d1cf5d8761",
          "fd5ae235c894f88ae588a2893750092304daa1fc10fb62f35ffd2ff4a8d5cceb",
          "ea5c2271f625dc20b09c5f0c2be7f5110f3e36893ab3cfaf199600fcb0dc433b"),
    712: ("d4ee3d08964fa16fbbdd04af1fb52bbde540b665",
          "6a15642ad08f71c7a3d127660b2a8000b1a3f6cebd7540241d4775894d974486",
          "256587bc14f4cd27f867d7df567e4bb2f5b0b36fd603baa3ba090caa5104167d"),
    729: ("23d9356b866654cbd2a62b31373118bedb4a2562",
          "def81d76a7ab7f3216e3027648195bdad583b102408afd60aebc15abb17c30ce",
          "a2f46c20170f1680114ffc10c9ae27d4c1a880f7a74b31bb386c719344acc23d"),
    748: ("606d32ae426164b0615898b95d10e23293bed6ac",
          "5a27f7d0e728789b4fef69b9bd71af332fee7fa043de278e604a09e42311457e",
          "a2f46c20170f1680114ffc10c9ae27d4c1a880f7a74b31bb386c719344acc23d"),
    766: ("6e819f36d781866ce63d2406be2ce7f2d1afd9ad",
          "ff2dd738fe6017eb93d52cea0b18653a4c54b453d3d5cafc516cbbb2c37eab89",
          "0202d29b3db0e6cdc64a359696e787b0bf6367c5c2b164b333a9276619641c60",
          "bc189ea2944010ce4f4a7a10708f19922b180986b07b77366a9c5504f58cf82a"),
    776: ("c451dfceaf4ee8c4c258e4067a02f8fc8262ad23",
          "d090f61c00df3f35ac667de9419e9a8c5d337a15bca8e9c04be7b05f775d8922",
          "0202d29b3db0e6cdc64a359696e787b0bf6367c5c2b164b333a9276619641c60",
          "3bc4a45622eccc17f8f8cee5c588194b4a02f31ef3fd982f0be006884fcc17e8"),
    786: ("d53fe98cb3b596ac016e275df5bd5e89b04a4817",
          "9076598e2982ec5a59ca15b122df5c9997902f3313cce98f1abd661902e7bca2",
          "0202d29b3db0e6cdc64a359696e787b0bf6367c5c2b164b333a9276619641c60",
          "3bc4a45622eccc17f8f8cee5c588194b4a02f31ef3fd982f0be006884fcc17e8"),
    800: ("e38d5ea19f794ec5216e5f96742237e8c4e7f080",
          "0465e1e89869ed456e03f0311928d90d18081863422838ae7ea1242777c0bea3",
          "fafcf094e8079b426348e9e32ba468043d4970f3db24069d85e0d2dbf48ef550",
          "c45983a920ce36f5bd1b2b7c3d74a973c49926e0bf98c68fcde5ce7a06c3759b"),
    818: ("89ed34957aeccc63e517aa849af593adae958e98",
          "309d3f7ff8f0da49923c62200d55a98d181196e270958d22f4b6d2e7a4ace66b",
          "682e3adf78b1e0161a79bbe045035ad3b6ef5409fed78ac9fcb794c1673e506b",
          "9660c0eca49a9319a50a1f6dcb36fb29a992eb1ef97e16a5eb8bbcc3dcf14b0b"),
    819: ("740e18e490c6a102b774518ff2224a06762bcaf8",
          "0e9a45833d9e7c05637b9053cf4484094f6c102c3167319fa16340621cc7d804",
          "5e4afd202cadfe3d82dc75e1c548c92eaf4eb1bab538d72e708d78e0c605ec64",
          "03e835c4d78beef7d26f24b1d12224afb9ef8c43f55f42c59284932d94b97611"),
    827: ("edc0d829175e5e1e57c87001acfd03526c63fd34",
          "5a54ac2d445f886ea14bc16e4c7ea6200dd9ad28f6d48fc000c2b56bf396bc3e",
          "12700700adaa85adbef1c20367db48ead179cc98d3a389dcfa5316bd0b542c58",
          "d4774527d6acba410d937411f2762fb310b35d9cf5840ab803acdccf65d9a69a"),
    844: ("7484fe3c3d7949fd48cc520add4f7eeebc4ba4af",
          "cc0393ccc4e047f483c00dc6e05fb0236d78195fa6e9ef51b6c2106ca5cdbb76",
          "972811c53ef7e58c52075767c276648a0212e0c671b60ec5cbc9a112a4f87ce5",
          "9a7d46aa4f32bee258d0c1734bba5c7f3cc697e7f8687175f6dfc83fc2d12dfe"),
    859: ("f186e363ac8abbc3242481cad59ae620549dc709",
          "59304f12fde14ce0b722c12c65a7385cf7c5b460c19abd388dd1799301a28a63",
          "972811c53ef7e58c52075767c276648a0212e0c671b60ec5cbc9a112a4f87ce5",
          "8c6ccccb91473a715840f01c93e194d1adb21f0629c96818c0b8d4720ec6b21c"),
    898: ("e9097a1f87cea40354ad59fad43e28fc097d800f",
          "c8bb6ce8d0db3146de0962882fa9b8b85a05fb33760d1eb39eb1f7a91759d14f",
          "7b1d924d24d3ae4a2c611f65437e2260a0f962500afcb794f57050ed54480ade",
          "49aae842c6af972401b24224ec58adc459e95f3330e1ebe4a934352e7d27018e"),
    924: ("7d74ffbdd620dc1e31af0a645d3eea738c820c0b",
          "5602135427f6bf5bb227092a0f8df5bbdbd46798649a8f06c1d7984bf623b532",
          "05b123543f5ccbc5163e24181ae68ab5e73e4ae2e05d95401eedb60048ed73fd",
          "fbe440057a3ec08e9b4265c5f5c28e75d48b268d82bd8eaa852c3a1ed1b1951f"),
}
PMMP_NAMES = ("required_item_list.json", "level_sound_id_map.json", "protocol_info.json")
MAX_INPUT_BYTES = 32 * 1024 * 1024
IDENTIFIER = re.compile(r"minecraft:[a-z0-9_.-]+")
SOUND_NAME = re.compile(r"[a-zA-Z0-9_.-]+")


def sha256(payload):
    return hashlib.sha256(payload).hexdigest()


def require(condition, message):
    if not condition:
        raise ValueError(message)


def read_json(payload):
    return json.loads(payload, object_pairs_hook=unique_object)


def expand_gzip(payload):
    with gzip.GzipFile(fileobj=io.BytesIO(payload)) as stream:
        expanded = stream.read(MAX_INPUT_BYTES + 1)
    require(len(expanded) <= MAX_INPUT_BYTES, "expanded input exceeds byte budget")
    return expanded


@lru_cache(maxsize=2)
def palette(payload, state_count, name_count, version=18168865):
    root = PaletteReader(expand_gzip(payload)).root()
    require(set(root) == {"blocks"} and root["blocks"][0] == 9, "invalid block palette root")
    child, states = root["blocks"][1]
    require(child == 10 and len(states) == state_count, "invalid block palette row count")
    rows = {}
    for state in states:
        require(state["name"][0] == 8 and state["states"][0] == 10 and
                state["version"] == (3, version) and state["network_id"][0] == 3, "invalid block field types")
        name = state["name"][1]
        properties = tuple(sorted((key, kind, value) for key, (kind, value) in state["states"][1].items()))
        assigned = state["network_id"][1] & 0xffffffff
        canonical = 0xfffffffe if name == "minecraft:unknown" else canonical_hash(name, properties)
        require(assigned == canonical and assigned not in rows, "invalid or duplicate canonical block hash")
        # The snapshot's NBT version does not contribute to the wire hash.
        rows[assigned] = name, properties
    require(len({name for name, _ in rows.values()}) == name_count, "invalid unique block name count")
    return rows


def keyed_items(entries):
    rows = {}
    ids = set()
    for name, runtime_id, version, component_based in entries:
        require(IDENTIFIER.fullmatch(name) and name not in rows and
                type(runtime_id) is int and -32768 <= runtime_id < 32768 and runtime_id not in ids and
                (version is None or type(version) is int) and
                (component_based is None or type(component_based) is bool), "invalid or duplicate item identity")
        rows[name] = runtime_id, version, component_based
        ids.add(runtime_id)
    return rows


def actors(payload):
    reader = NbtReader(payload, "network")
    require(reader.byte() == 10 and reader.text() == "" and reader.byte() == 9 and
            reader.text() == "idlist" and reader.byte() == 10, "actor directory root layout")
    raw_count = reader.varuint()
    require(0 < raw_count <= 8192 and raw_count % 2 == 0, "actor directory list length")
    rows = {}
    for _ in range(raw_count // 2):
        row = reader.value(10, 1)
        tag, name = row.get("id", (0, ""))
        require(tag == 8 and IDENTIFIER.fullmatch(name) and name not in rows and
                all(kind in (1, 3, 8) for kind, _ in row.values()), "invalid actor directory entry")
        rows[name] = row
    require(reader.byte() == 0, "unterminated actor directory")
    reader.require_end()
    return rows


def public_data(repo, protocol):
    revision, *identity_counts = DATA_PINS[protocol]
    source = {"revision": revision, "sha256": {}}

    def blob(name):
        payload = git_blob(repo, revision + ":" + name)
        require(0 < len(payload) <= MAX_INPUT_BYTES, "public input exceeds byte budget")
        digest = sha256(payload)
        if protocol == BASE_PROTOCOL and name in P924_PINS:
            require(digest == P924_PINS[name], f"public 924 input SHA-256 mismatch: {name}")
        source["sha256"][name] = digest
        return payload

    blocks = palette(blob("block_palette.nbt"), *identity_counts)
    entries = read_json(blob("runtime_item_states.json"))
    items = keyed_items((row["name"], row["id"], None, None) for row in entries) if protocol <= 766 else \
        keyed_items((row["name"], row["id"], row["version"], row["componentBased"]) for row in entries)
    components = ComponentReader(expand_gzip(blob("item_components.nbt"))).root()
    entities = actors(blob("entity_identifiers.dat"))
    biome_file = "biome_definitions.dat" if protocol <= 786 else "biome_definitions.json"
    for name in (biome_file, *OTHER_DATA):
        blob(name)
    return source, blocks, items, components, entities


def pmmp_data(root, protocol):
    revision, *digests = PMMP_PINS[protocol]
    names = PMMP_NAMES[:len(digests)]
    inputs = {}
    for name, digest in zip(names, digests):
        with (root / f"{protocol}-{name}").open("rb") as stream:
            payload = stream.read(MAX_INPUT_BYTES + 1)
        require(0 < len(payload) <= MAX_INPUT_BYTES, "PMMP input exceeds byte budget")
        require(sha256(payload) == digest, f"PMMP {protocol} input SHA-256 mismatch: {name}")
        inputs[name] = read_json(payload)
    items = keyed_items((name, row["runtime_id"], None if protocol <= 766 else row["version"],
                         row["component_based"]) for name, row in inputs[PMMP_NAMES[0]].items())
    sounds = inputs[PMMP_NAMES[1]]
    require(all(SOUND_NAME.fullmatch(name) and type(index) is int and 0 <= index <= 0xffffffff
                for name, index in sounds.items()), "invalid sound identifier or value")
    metadata = inputs.get(PMMP_NAMES[2], {}).get("version")
    return {"revision": revision, "sha256": dict(zip(names, digests)), "metadata": metadata}, items, sounds


def differences(base, target):
    return (sorted(target.keys() - base.keys()), sorted(base.keys() - target.keys()),
            sorted(key for key in base.keys() & target.keys() if base[key] != target[key]))


def item_id_ranges(changed_ids):
    ranges = []
    for base_id, target_id in sorted(changed_ids):
        if ranges:
            first_base_id, last_base_id, first_target_id = ranges[-1]
            if base_id == last_base_id + 1 and target_id - base_id == first_target_id - first_base_id:
                ranges[-1] = first_base_id, base_id, first_target_id
                continue
        ranges.append((base_id, base_id, target_id))
    return ranges


def sound_ids(base, target):
    require(target and target.keys() <= base.keys() and
            len(set(base.values())) == len(base) and len(set(target.values())) == len(target),
            "sound table cannot be represented by a cutoff and remaps")
    limit = 1 + max(target.values())
    changed = sorted((base[name], target[name]) for name in target if base[name] != target[name])
    moved_to = {target_id for _, target_id in changed}
    require(limit <= 65535 and max(base.values()) <= 65535, "invalid sound table limit")
    removed = sorted(base[name] for name in base.keys() - target.keys()
                     if base[name] < limit and base[name] not in moved_to)
    return limit, changed, removed


def historical_sound_maps(base, target):
    # Cloudburst Protocol v291's unchanged registrations supply 151 and 155
    # even when the equivalent snapshots omit their friendly names.
    inherited = {"imitate.endermite": 151, "imitate.illusion_illager": 155}
    require(all(mapping.get(name, index) == index for mapping in (base, target)
                for name, index in inherited.items()), "inherited sound ID conflict")
    historical = dict(target)
    if (old_name := "respawn_anchor.basalt_deltas.mood") in historical:
        # The gophertunnel codec names ID 306 AmbientMoodBasaltDeltas both before
        # and after PMMP changed this label.
        name = "ambient.basalt_deltas.mood"
        require(name not in historical and historical[old_name] == base[name] == 306,
                "conflicting historical sound alias")
        historical[name] = historical.pop(old_name)
    return inherited | base, inherited | historical


def delta(protocol, base, target, alternate_items, base_sounds, target_sounds):
    base_source, base_blocks, base_items, base_components, base_actors = base
    source, blocks, items, components, entities = target
    block_add, block_remove, block_change = differences(base_blocks, blocks)
    require(not block_change, "stable block hash indexes different typed states")
    item_add, item_remove, item_change = differences(base_items, items)
    component_add, component_remove, component_change = differences(base_components, components)
    actor_add, actor_remove, actor_change = differences(base_actors, entities)
    sound_add, sound_remove, sound_change = differences(base_sounds, target_sounds)
    comparisons = items.keys() & alternate_items.keys()
    cross_source_id_changes = {
        name: [items[name][0], alternate_items[name][0]] for name in sorted(comparisons)
        if items[name][0] != alternate_items[name][0]
    }
    historical = protocol in WAVE_THREE
    item_flags = [] if historical else [name for name in item_change if base_items[name][1:] != items[name][1:]]
    report = {
        "blocks": {"count": len(blocks), "added_states": len(block_add), "removed_states": len(block_remove),
                   "network_id_set_sha256": sha256("".join(f"{index:08x}\n" for index in sorted(blocks)).encode("ascii")),
                   "added_by_name": dict(Counter(blocks[index][0] for index in block_add)),
                   "removed_by_name": dict(Counter(base_blocks[index][0] for index in block_remove))},
        "items": {"count": len(items), "added": item_add, "removed": item_remove,
                  "id_changes": sum(base_items[name][0] != items[name][0] for name in item_change),
                  "flags_changed": item_flags},
        "components": {"count": len(components), "added": component_add, "removed": component_remove,
                       "changed": component_change},
        "actors": {"count": len(entities), "added": actor_add, "removed": actor_remove,
                   "changed_fields": actor_change},
        "sounds": {"count": len(target_sounds), "added": {name: target_sounds[name] for name in sound_add},
                   "removed": {name: base_sounds[name] for name in sound_remove},
                   "id_changes": {name: [base_sounds[name], target_sounds[name]] for name in sound_change}},
        "item_source_conflicts": {
            "common_names": len(comparisons),
            "cloudburst_only": sorted(items.keys() - alternate_items.keys()),
            "pmmp_only": sorted(alternate_items.keys() - items.keys()),
            "runtime_id_cloudburst_then_pmmp": cross_source_id_changes,
            "flags_disagree": [] if historical else sorted(
                name for name in comparisons if items[name][1:] != alternate_items[name][1:]),
        },
        "other_changed_public_inputs": [
            name for name in source["sha256"] if (name in OTHER_DATA or name.startswith("biome_definitions.")) and
            source["sha256"][name] != base_source["sha256"].get(name)
        ],
    }
    if historical:
        base_sounds, target_sounds = historical_sound_maps(base_sounds, target_sounds)
    sound_limit, changed_sound_ids, removed_sound_ids = sound_ids(base_sounds, target_sounds)
    component_based_ids = sorted(items[name][0] for name in comparisons if alternate_items[name][2]) if historical else []
    tables = {
        "soundIdLimit": sound_limit,
        "addedBlocks": block_add,
        "removedBlocks": block_remove,
        "addedItems": [(name, items[name][0]) for name in item_add],
        "removedItems": [(name, base_items[name][0]) for name in item_remove],
        "changedItemIds": item_id_ranges((base_items[name][0], items[name][0]) for name in item_change
                                        if base_items[name][0] != items[name][0]),
        "addedActors": actor_add,
        "removedActors": actor_remove,
        "changedSoundIds": changed_sound_ids,
        "removedSoundIds": removed_sound_ids,
        "componentBasedItems": component_based_ids,
    }
    if historical:
        report["sounds"]["wire_cutoff"] = sound_limit
        report["sounds"]["wire_exclusions"] = removed_sound_ids
        report["items"]["component_based_by_pmmp_name"] = len(component_based_ids)
    if protocol == 729:
        # Both vanilla 1.21.30.03 captures clear the mace flag in StartGame.
        # Keep the upstream count above so the discrepancy remains visible.
        mace = items["minecraft:mace"][0]
        require(mace == 327 and mace in component_based_ids, "unexpected 729 mace identity or flag")
        component_based_ids.remove(mace)
        report["items"]["vanilla_component_flag_overrides"] = {
            "minecraft:mace": {"id": mace, "component_based": False, "build": "1.21.30.03",
                               "start_game_sha256": [
                                   "db622da07a1cbd023a8e60aa8a7f7e95544cf0279249c573ca3a3b2b9c973728",
                                   "d237ad1dcf437ddfa0548c952f80f65f9eb300c199b1faa29a350ee3e9856737",
                               ]}
        }
    return report, tables


def exact_early_block_states(base, early, adjacent, rules):
    adjacent_ids = {state: block_id for block_id, state in adjacent.items()}
    candidates = {}
    for early_id, (name, properties) in early.items():
        if name not in rules:
            continue
        rule = rules[name]
        key = rule["flattenedProperty"]
        expected_type = {"byte": 1, "int": 3, "string": 8}[rule.get("flattenedPropertyType", "string")]
        for prop, kind, value in properties:
            if prop == key and kind == expected_type:
                spelling = str(value)
                remap = rule.get("flattenedValueRemaps", {}).get(spelling, spelling)
                state = (rule["prefix"] + remap + rule["suffix"],
                         tuple(row for row in properties if row[0] != key))
                newer_id = adjacent_ids.get(state)
                if newer_id not in early and base.get(newer_id) == state:
                    candidates.setdefault(newer_id, []).append(early_id)
                break
    # A reverse projection is exact only when one old state maps to this new state.
    return sorted((block_id, rows[0]) for block_id, rows in candidates.items() if len(rows) == 1)


def emit_header(tables_by_protocol):
    fields = {
        "addedBlocks": ("std::uint32_t", lambda row: f"0x{row:08x}U"),
        "removedBlocks": ("std::uint32_t", lambda row: f"0x{row:08x}U"),
        "addedItems": ("P121NamedItem", lambda row: f'{{"{row[0]}", {row[1]}}}'),
        "removedItems": ("P121NamedItem", lambda row: f'{{"{row[0]}", {row[1]}}}'),
        "changedItemIds": ("P121ItemIdRange", lambda row: f"{{{row[0]}, {row[1]}, {row[2]}}}"),
        "addedActors": ("std::string_view", lambda row: f'"{row}"'),
        "removedActors": ("std::string_view", lambda row: f'"{row}"'),
        "changedSoundIds": ("P121SoundIdChange", lambda row: f"{{{row[0]}, {row[1]}}}"),
        "removedSoundIds": ("std::uint16_t", str),
        "componentBasedItems": ("std::int16_t", str),
        "renamedBlockStates": ("P121BlockStateChange", lambda row: f"{{0x{row[0]:08x}U, 0x{row[1]:08x}U}}"),
    }
    lines = [
        "// Generated by tools/protocol_codegen/generate_121_registry.py; do not edit.",
        "// Public registry differences relative to protocol 924.",
        "#pragma once", "", "#include <array>", "#include <cstdint>", "#include <span>", "#include <string_view>", "",
        "namespace magicstar::packet_adapters::detail {", "",
        "struct P121NamedItem { std::string_view name; std::int16_t id; };",
        "// Endpoints are inclusive. Target IDs increase with base IDs throughout a range.",
        "struct P121ItemIdRange { std::int16_t firstBaseId, lastBaseId, firstTargetId; };",
        "struct P121SoundIdChange { std::uint16_t baseId, targetId; };",
        "struct P121BlockStateChange { std::uint32_t baseHash, targetHash; };", "",
        "struct P121RegistryDelta {", "  std::uint32_t protocol;", "  std::uint16_t soundIdLimit;",
        *(f"  std::span<const {kind}> {field};" for field, (kind, _) in fields.items()),
        "};", "",
    ]
    names = {}
    references = {}
    for protocol, tables in tables_by_protocol.items():
        references[protocol] = [str(tables["soundIdLimit"])]
        for field, (kind, render) in fields.items():
            entries = tuple(tables[field])
            if not entries:
                references[protocol].append("{}")
                continue
            key = kind, entries
            if key not in names:
                name = f"kP121_{protocol}_{field}"
                lines.append(f"inline constexpr std::array<{kind}, {len(entries)}> {name}{{{{")
                rows = [render(row) for row in entries]
                per_line = 6 if kind in ("std::uint32_t", "std::uint16_t", "std::int16_t") else 1
                for i in range(0, len(rows), per_line):
                    lines.append("    " + ", ".join(rows[i:i + per_line]) + ",")
                lines += ["}};", ""]
                names[key] = name
            references[protocol].append(names[key])
    lines += [f"inline constexpr std::array<P121RegistryDelta, {len(references)}> kP121RegistryDeltas{{{{"]
    for protocol, members in references.items():
        lines += [f"    {{{protocol},", *(f"     {item}," for item in members), "    },"]
    lines += ["}};", "",
              "[[nodiscard]] constexpr const P121RegistryDelta* FindP121RegistryDelta(std::uint32_t protocol) {",
              "  for (const auto& delta : kP121RegistryDeltas) {",
              "    if (delta.protocol == protocol) return &delta;",
              "  }", "  return nullptr;", "}", "",
              "}  // namespace magicstar::packet_adapters::detail", ""]
    return "\n".join(lines)


def build_reports(repo, pmmp_root):
    cloudburst = {protocol: public_data(repo, protocol) for protocol in DATA_PINS}
    pmmp = {protocol: pmmp_data(pmmp_root, protocol) for protocol in PMMP_PINS}
    base = cloudburst[BASE_PROTOCOL]
    schema_path = Path(__file__).with_name("reference") / EARLY_FLATTENING_SCHEMA
    schema_bytes = schema_path.read_bytes()
    require(sha256(schema_bytes) == EARLY_FLATTENING_SHA256, "unexpected block upgrade schema")
    early_states = exact_early_block_states(base[1], cloudburst[685][1], cloudburst[712][1],
                                            read_json(schema_bytes)["flattenedProperties"])
    base_pmmp = pmmp[BASE_PROTOCOL]
    protocols = {}
    tables_by_protocol = {}
    for protocol in (*WAVE_TWO, *WAVE_ONE, *WAVE_THREE, BASE_PROTOCOL):
        data_protocol = DATA_ALIASES.get(protocol, protocol)
        target = cloudburst[data_protocol]
        alternate_source, alternate_items, sounds = pmmp[data_protocol]
        details, tables = delta(protocol, base, target, alternate_items, base_pmmp[2], sounds)
        tables["renamedBlockStates"] = early_states if data_protocol == 685 else []
        if data_protocol == 685:
            details["blocks"]["renamed_state_pairs"] = len(early_states)
        protocols[protocol] = {
            "public_data_protocol": data_protocol,
            "cloudburst_data": target[0],
            "pmmp_bedrock_data": alternate_source,
            **details,
        }
        if protocol != BASE_PROTOCOL:
            tables_by_protocol[protocol] = tables
    header = emit_header(tables_by_protocol).encode("ascii")
    report = {
        "base_protocol": BASE_PROTOCOL,
        "status": "public_reference_candidate",
        "evidence": {
            "cloudburst_data": "Immutable CloudburstMC/Data Git revisions. These trees precede its Apache-2.0 license addition.",
            "pmmp": "pmmp/BedrockData CC0-1.0 data. A reference snapshot's protocol metadata can differ from the target.",
            "alias_860": "PocketMine-MP 5.37.2 and 5.37.3 pin the same BedrockData as 5.37.1. Native 860 still needs verification.",
            "alias_686": "The available 1.21.0 CloudburstMC/Data and pmmp/BedrockData snapshots are shared by separate protocol rows 685 and 686.",
            "early_flattening_schema": {"revision": EARLY_FLATTENING_REVISION, "file": EARLY_FLATTENING_SCHEMA,
                                         "sha256": EARLY_FLATTENING_SHA256},
            "wave_three_items": "Cloudburst old item rows contain only name and ID. The legacy component flag is joined from PMMP by name. No item version is inferred from absent bytes.",
            "wave_three_sounds": "The report preserves PMMP labels. Wire exclusions account for inherited Cloudburst Protocol IDs 151 and 155 and the historical PMMP label for ID 306, corroborated by gophertunnel.",
            "protocol_786": "Cloudburst's 1.21.70 snapshot uses protocol 785. The PMMP commit updates data to 1.21.70 but retains its prior 776 protocol metadata.",
            "limitations": "No packet bodies, raw NBT assets, BDS assignments, checksums, or runtime admission claim.",
        },
        "generated_header": {"size": len(header), "sha256": sha256(header)},
        "protocols": protocols,
    }
    return {OUTPUT: (json.dumps(report, sort_keys=True, indent=2) + "\n").encode("ascii"), HEADER: header}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cloudburst-data", required=True, type=Path, help="local Git checkout with the pinned revisions")
    parser.add_argument("--pmmp-data", required=True, type=Path,
                        help="local pinned pmmp/BedrockData files named <protocol>-<original name>")
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    try:
        for path, content in build_reports(args.cloudburst_data, args.pmmp_data).items():
            require(all(not path.resolve().is_relative_to(root.resolve())
                        for root in (args.cloudburst_data, args.pmmp_data)), "output overlaps input directory")
            if args.check:
                require(path.read_bytes() == content, f"stale artifact: {path.name}")
            else:
                path.parent.mkdir(parents=True, exist_ok=True)
                atomic_write(path, content)
            print(path.relative_to(ROOT).as_posix())
    except (OSError, ValueError, KeyError, subprocess.CalledProcessError) as error:
        print(f"error: {error}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
