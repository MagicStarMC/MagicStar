"""Generate typed 2225 -> 685/686 block conversions and display-only aliases."""
import argparse
from pathlib import Path
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))
from generate_block_projection import NATIVE_SHA256, parse_native, pinned_input
from generate_121_registry import DATA_PINS, palette

OUTPUT = ROOT / "src/MagicStar/PacketAdapters/P121/Data/P685Terrain.h"
WALLS = set("andesite brick cobblestone diorite end_brick granite mossy_cobblestone "
            "mossy_stone_brick nether_brick prismarine red_nether_brick red_sandstone "
            "sandstone stone_brick".split())
PURPUR = {"purpur_block": "default", "purpur_pillar": "lines",
          "deprecated_purpur_block_1": "chiseled", "deprecated_purpur_block_2": "smooth"}


def exact(n, p):
    # Reverse the 0301 flattening and 0321 direction schemas. Retain all other bits.
    if n.endswith(("_door", "fence_gate")) and not n.startswith(("pale_oak_", "poplar_")):
        p["direction"] = ("south", "west", "north", "east").index(p.pop("minecraft:cardinal_direction"))
        return n
    if n.endswith("_wall"):
        material = n[:-5].replace("end_stone_brick", "end_brick")
        if material in WALLS:
            p["wall_block_type"] = material
            return "cobblestone_wall"
    if n in PURPUR:
        p["chisel_type"] = PURPUR[n]
        return "purpur_block"
    if n in ("mangrove_wood", "cherry_wood"):
        p["stripped_bit"] = 0
        return n
    if n in ("sponge", "wet_sponge"):
        p["sponge_type"] = "wet" if n == "wet_sponge" else "dry"
        return "sponge"
    if n in ("tnt", "underwater_tnt"):
        p["allow_underwater_bit"] = int(n == "underwater_tnt")
        return "tnt"
    if n in ("compound_creator", "element_constructor", "lab_table", "material_reducer"):
        p["chemistry_table_type"] = n
        return "chemistry_table"
    if n.startswith("colored_torch_"):
        color = n[14:]
        p["color_bit"] = int(color in ("green", "purple"))
        return "colored_torch_rg" if color in ("red", "green") else "colored_torch_bp"
    if n == "structure_void":
        p["structure_void_type"] = "void"
        return n
    return {"iron_chain": "chain", "dandelion": "yellow_flower"}.get(n)


def display(n, p):
    # Lossy aliases must never be used for inventory identities.
    if n == "stone_bricks":
        # Both default and smooth upgrade to stone_bricks.
        p["stone_brick_type"] = "default"
        return "stonebrick"
    if n.endswith("_coral_wall_fan"):
        index = ("tube", "brain", "bubble", "fire", "horn").index(n.removeprefix("dead_").split("_")[0])
        p.update(dead_bit=int(n.startswith("dead_")), coral_hang_type_bit=index % 2)
        return ("coral_fan_hang", "coral_fan_hang2", "coral_fan_hang3")[index // 2]
    if n.endswith(("_head", "_skull")):
        return "skull"
    if n.endswith("lightning_rod"):
        return "lightning_rod"
    if n.startswith(("pale_oak_", "stripped_pale_oak_", "poplar_")) and not n.endswith("_shelf"):
        target = n.replace("pale_oak", "birch").replace("poplar", "birch")
        return exact(target, p) or target
    if n.endswith("_shelf"):
        p["direction"] = ("south", "west", "north", "east").index(p["minecraft:cardinal_direction"])
        p["books_stored"] = 0
        return "chiseled_bookshelf"
    if n.endswith("_wall") and any(k in n for k in ("sulfur", "cinnabar", "resin")):
        p["wall_block_type"] = "sandstone" if "sulfur" in n else "brick"
        return "cobblestone_wall"
    if n.startswith(("sulfur", "polished_sulfur", "cinnabar", "polished_cinnabar", "resin_brick")):
        if n.endswith("_stairs"):
            return "sandstone_stairs" if "sulfur" in n else "brick_stairs"
    if n.endswith("_slab") and any(k in n for k in ("wool_", "concrete_", "sulfur", "cinnabar", "resin")):
        if n.endswith(("_wool_double_slab", "_concrete_double_slab")):
            return n.removesuffix("_double_slab")
        p["stone_slab_type"] = ("sandstone" if "sulfur" in n else "brick"
                                if "resin" in n or "cinnabar" in n else "smooth_stone")
        if "double" in n:
            return "double_stone_block_slab"
        p["stone_slab_type_3"] = ("end_stone_brick" if "sulfur" in n else "granite"
                                  if "resin" in n or "cinnabar" in n else "polished_andesite")
        return "stone_block_slab3"
    if n in ("polished_sulfur", "sulfur_bricks", "chiseled_sulfur",
             "chiseled_resin_bricks", "chiseled_cinnabar"):
        p["sand_stone_type"] = {"polished_sulfur": "smooth", "sulfur_bricks": "default"}.get(n, "heiroglyphs")
        return "sandstone" if "sulfur" in n else "red_sandstone"
    for suffix, target in (("bars", "iron_bars"), ("chain", "chain"), ("chest", "chest"),
                           ("lantern", "lantern"), ("golem_statue", "carved_pumpkin")):
        if n.endswith("copper_" + suffix):
            return target
    if n == "pale_moss_carpet":
        return "air" if p["upper_block_bit"] else "moss_carpet"
    if n == "mushroom_stem":
        p["huge_mushroom_bits"] = 15 if p["huge_mushroom_bits"] == 15 else 10
        return "brown_mushroom_block"
    if n == "dried_ghast":
        p["facing_direction"] = 1
        return "skull"
    if n == "chalkboard":
        p["ground_sign_direction"] = p["direction"]
        return "standing_sign"
    return {
        "leaf_litter": "air", "wildflowers": "pink_petals", "resin_clump": "air",
        "pale_hanging_moss": "hanging_roots", "pale_moss_block": "moss_block",
        "creaking_heart": "dark_oak_log",
        "copper_torch": "torch", "sulfur_spike": "pointed_dripstone",
        "sulfur": "yellow_terracotta", "potent_sulfur": "yellow_terracotta",
        "cinnabar": "granite",
        "polished_cinnabar": "polished_granite", "cinnabar_bricks": "brick_block",
        "resin_block": "orange_terracotta",
        "resin_bricks": "brick_block",
        "cactus_flower": "pink_tulip", "firefly_bush": "fern", "bush": "fern",
        "tall_dry_grass": "deadbush", "short_dry_grass": "deadbush",
        "open_eyeblossom": "orange_tulip", "closed_eyeblossom": "oxeye_daisy",
    }.get(n)


def generate(native, repo):
    rev, *counts = DATA_PINS[685]
    blocks = palette(subprocess.check_output(
        ["git", "-C", repo, "show", rev + ":block_palette.nbt"]), *counts)
    targets = {}
    for block_id, (name, props) in blocks.items():
        targets.setdefault(name[10:], {})[tuple((k, v) for k, _, v in props)] = block_id
    strict, aliases = {}, {}
    errors = set()
    for state in parse_native(pinned_input(native, NATIVE_SHA256)):
        n = state.name[10:]
        p = {k: v for k, _, v in state.properties}
        target = exact(n, p)
        table = strict if target else aliases
        target = target or display(n, p)
        if not target:
            continue
        options = targets.get(target, {})
        keys = [k for k, _ in next(iter(options), ())]
        key = tuple((k, p.get(k)) for k in keys)
        if key not in options or (table is strict and len(keys) != len(p)):
            errors.add((n, target, str(keys)))
            continue
        table[state.network_id] = options[key]
    if errors:
        raise ValueError(sorted(errors))
    if len(set(strict.values())) != len(strict) or strict.keys() & aliases.keys():
        raise ValueError("Non-unique projection")
    lines = ["// Generated by tools/protocol_codegen/generate_685_terrain.py.",
             "#pragma once", '#include "P121RegistryDelta.h"', "",
             "namespace magicstar::packet_adapters::detail {"]
    for name, rows in (("Exact", strict), ("Display", aliases)):
        print(name, len(rows))
        lines.append(f"inline constexpr std::array<P121BlockStateChange, {len(rows)}> kP685{name}{{{{")
        lines.extend(f"    {{0x{i:08x}U, 0x{o:08x}U}}," for i, o in sorted(rows.items()))
        lines.append("}};")
    return "\n".join(lines + ["}  // namespace magicstar::packet_adapters::detail", ""])


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("native", type=Path)
    parser.add_argument("repo", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    content = generate(args.native, args.repo)
    if args.check:
        if content != OUTPUT.read_text(encoding="utf-8"):
            raise SystemExit("Stale terrain table")
    else:
        OUTPUT.write_text(content, encoding="utf-8", newline="\n")
