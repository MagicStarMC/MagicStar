import unittest
from unittest.mock import patch

from generate_120_blocks import placed_state
from generate_120_variants import metadata_rules, profile


class LegacyBlockItems(unittest.TestCase):
    def test_horizontal_placement_ignores_inventory_only_facings(self):
        name = "minecraft:chest"
        row = name, (("minecraft:cardinal_direction", 8, "north"),)
        old = {i + 10: (name, (("facing_direction", 3, i),)) for i in range(6)}
        self.assertEqual(placed_state(row, [10, 11, 12], old), 12)
        self.assertEqual(placed_state(row, [10, 11], old), 0)
        self.assertEqual(placed_state(("other", row[1]), [10, 11, 12], old), 0)
        self.assertEqual(placed_state((name, ()), [10, 11], old), 0)

    def test_rotations_do_not_create_an_arbitrary_recipe_ingredient(self):
        values = {"0": "intact", "1": "chipped", "2": "chipped"}
        rules = {1: {"remappedMetas": {"anvil": values}}}
        with patch("generate_120_variants.rules_from", return_value=rules):
            self.assertEqual(metadata_rules(None)["anvil"], {"intact": 0, "chipped": -1})

    def test_creative_state_must_match_the_full_upgrade(self):
        original = {"oak": 5, "acacia": -742}, {"oak": [({}, 0)], "acacia": [({}, 0)]}
        legacy = {"planks": 5}, {"planks": [({"wood": (8, "oak")}, 0), ({"wood": (8, "acacia")}, 0)]}
        rules = {1: {"flattenedProperties": {"planks": {
            "flattenedProperty": "wood", "prefix": "", "suffix": ""}}}}
        meta = {"planks": {"oak": 0, "acacia": 4}}
        with patch("generate_120_variants.creative", return_value=legacy):
            rows = profile(None, ("rev", 1), original, rules, {}, meta)
            self.assertEqual([r[:3] for r in rows], [(5, 5, 0), (-742, 5, 4)])
            self.assertEqual(rows[1][-2:], ("planks", b"\x08\x04wood\x06acacia\x00"))
            original[1]["oak"] = [({"extra": (1, 0)}, 0)]
            with self.assertRaisesRegex(ValueError, "creative defaults"):
                profile(None, ("rev", 1), original, rules, {}, meta)


if __name__ == "__main__":
    unittest.main()
