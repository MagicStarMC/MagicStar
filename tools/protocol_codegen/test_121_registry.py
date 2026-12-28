import json
import unittest

from generate_121_registry import (HEADER, OUTPUT, WAVE_ONE, WAVE_TWO, WAVE_THREE, actors,
                                  historical_sound_maps, item_id_ranges, keyed_items, sha256, sound_ids)


from legacy_components import payload, varuint


class RegistryDeltaTests(unittest.TestCase):
    def test_component_writer_preserves_nbt_types_and_float_bits(self):
        fields = {"n": (3, -2), "f": (5, bytes.fromhex("3f800000")), "s": (9, (8, ["x"]))}
        self.assertEqual(payload(10, fields).hex(), "03016e030501660000803f0901730802017800")
        self.assertEqual(varuint(128), b"\x80\x01")
        for bad in (-1, 1 << 64):
            with self.assertRaises(ValueError):
                varuint(bad)
        with self.assertRaises(ValueError):
            payload(7, b"unreviewed")

    def test_ranges_never_include_a_missing_base_id_or_changed_offset(self):
        changes = [(9, 8), (-32767, -32766), (3, 4), (1, 2), (-32768, -32767), (4, 6)]
        ranges = item_id_ranges(changes)
        self.assertEqual(ranges, [(-32768, -32767, -32767), (1, 1, 2), (3, 3, 4), (4, 4, 6), (9, 9, 8)])
        expanded = [(base_id, first_target + base_id - first_base)
                    for first_base, last_base, first_target in ranges
                    for base_id in range(first_base, last_base + 1)]
        self.assertEqual(expanded, sorted(changes))

    def test_item_ids_cannot_alias(self):
        with self.assertRaisesRegex(ValueError, "duplicate item"):
            keyed_items([("minecraft:apple", 2, 2, False), ("minecraft:carrot", 2, 2, False)])

    def test_sound_cutoff_retains_explicit_remap_above_the_limit(self):
        base = {"step": 2, "armor.equip_copper": 561, "record.lava_chicken": 562, "place_item": 563}
        target = {"step": 2, "record.lava_chicken": 561}
        self.assertEqual(sound_ids(base, target), (562, [(562, 561)], []))
        self.assertEqual(sound_ids(base, {"record.lava_chicken": 561}), (562, [(562, 561)], [2]))
        with self.assertRaisesRegex(ValueError, "cutoff and remaps"):
            sound_ids(base, {"step": 2, "record.lava_chicken": 2})

    def test_old_sound_names_preserve_inherited_ids_and_leave_actual_holes(self):
        base = {"imitate.endermite": 151, "ambient.basalt_deltas.mood": 306,
                "imitate.bogged": 510, "record.precipice": 529}
        target = {"imitate.illusion_illager": 155, "respawn_anchor.basalt_deltas.mood": 306,
                  "record.precipice": 529}
        base, target = historical_sound_maps(base, target)
        self.assertEqual((target["imitate.endermite"], target["imitate.illusion_illager"],
                          target["ambient.basalt_deltas.mood"]), (151, 155, 306))
        self.assertEqual(sound_ids(base, target), (530, [], [510]))

    def test_actor_directory_rejects_duplicates_and_trailing_bytes(self):
        root = b"\x0a\x00\x09\x06idlist\x0a"
        zombie = b"\x08\x02id\x10minecraft:zombie\x00"
        body = root + b"\x02" + zombie + b"\x00"
        self.assertEqual(set(actors(body)), {"minecraft:zombie"})
        with self.assertRaisesRegex(ValueError, "entry"):
            actors(root + b"\x04" + zombie * 2 + b"\x00")
        with self.assertRaisesRegex(ValueError, "trailing"):
            actors(body + b"\x00")

    def test_shipped_artifacts_keep_public_conflicts_and_shared_membership_visible(self):
        report = json.loads(OUTPUT.read_bytes())
        header = HEADER.read_bytes()
        self.assertEqual(sha256(header), report["generated_header"]["sha256"])
        self.assertEqual(report["status"], "public_reference_candidate")
        protocols = report["protocols"]
        base = protocols["924"]
        expected_conflicts = [220, 214, 221, 221, 233]
        for protocol, conflicts in zip(WAVE_ONE, expected_conflicts):
            row = protocols[str(protocol)]
            self.assertEqual(len(row["item_source_conflicts"]["runtime_id_cloudburst_then_pmmp"]), conflicts)
            if protocol != 827:
                self.assertEqual(row["cloudburst_data"]["sha256"]["block_palette.nbt"],
                                 base["cloudburst_data"]["sha256"]["block_palette.nbt"])
                self.assertEqual((row["blocks"]["added_states"], row["blocks"]["removed_states"]), (0, 0))
        self.assertEqual(protocols["860"], protocols["859"])
        self.assertEqual(protocols["898"]["pmmp_bedrock_data"]["metadata"]["protocol_version"], 897)

    def test_wave_two_reference_cutoffs_and_shared_palettes(self):
        protocols = json.loads(OUTPUT.read_bytes())["protocols"]
        expected = [(15168, 1788, 129), (15237, 1797, 129), (15253, 1815, 129),
                    (15253, 1816, 130), (15253, 1817, 130)]
        palettes = set()
        for protocol, counts in zip(WAVE_TWO, expected):
            row = protocols[str(protocol)]
            self.assertEqual(tuple(row[kind]["count"] for kind in ("blocks", "items", "actors")), counts)
            upstream_digests = row["cloudburst_data"]["sha256"]
            self.assertIn(f"biome_definitions.{'dat' if protocol <= 786 else 'json'}", upstream_digests)
            if protocol >= 800:
                palettes.add(row["blocks"]["network_id_set_sha256"])
        self.assertEqual(len(palettes), 1)
        self.assertEqual(protocols["786"]["pmmp_bedrock_data"]["metadata"]["protocol_version"], 776)
        self.assertEqual(protocols["819"]["sounds"]["id_changes"], {"record.lava_chicken": [562, 561]})

    def test_wave_three_uses_shared_but_distinct_685_and_686_rows(self):
        protocols = json.loads(OUTPUT.read_bytes())["protocols"]
        header = HEADER.read_text(encoding="ascii")
        self.assertEqual(protocols["685"], protocols["686"])
        self.assertIn("    {685,\n", header)
        self.assertIn("    {686,\n", header)
        self.assertNotIn("kP121_686_", header)
        expected = [(14160, 1599, 128), (14160, 1599, 128), (14151, 1698, 128),
                    (14150, 1724, 128), (14196, 1748, 128), (15162, 1788, 129)]
        for protocol, counts in zip(WAVE_THREE, expected):
            row = protocols[str(protocol)]
            self.assertEqual(tuple(row[kind]["count"] for kind in ("blocks", "items", "actors")), counts)
            self.assertIn("biome_definitions.dat", row["cloudburst_data"]["sha256"])
            self.assertGreater(row["items"]["id_changes"], 0)
        mace = protocols["729"]["items"]["vanilla_component_flag_overrides"]["minecraft:mace"]
        self.assertEqual((mace["id"], mace["component_based"]), (327, False))
        self.assertEqual(len(set(mace["start_game_sha256"])), 2)
        self.assertIsNone(protocols["685"]["pmmp_bedrock_data"]["metadata"])
        self.assertEqual(protocols["766"]["pmmp_bedrock_data"]["metadata"]["protocol_version"], 766)
        self.assertEqual(protocols["685"]["sounds"]["wire_exclusions"], [510])
        self.assertEqual(protocols["748"]["sounds"]["wire_exclusions"], [532])


if __name__ == "__main__":
    unittest.main()
