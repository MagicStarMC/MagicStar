"""Checks that the trade report cannot certify missing or altered client windows."""

import io
import sys
import unittest
from pathlib import Path
from types import SimpleNamespace
from unittest.mock import Mock, patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools/host_lab"))
from check_120_trades import PINS, compare, expected_offer, window
from generate_120_variants import state_id
from legacy_components import payload, string
from run_world import Access, CLIENTS_120, PROFESSIONS, World


def pack(job, recipes):
    return (b"\x02\x0f\0\0\x01\x01" + string("entity.villager." + job) + b"\x01\x01\x0a\0"
            + payload(10, {"Recipes": (9, (10, recipes))}))


def recipe(item, price=6, custom="minecraft:turtle_scute"):
    def stack(name):
        return {"Name": (8, name), "Count": (1, 1), "Damage": (2, b"\0\0")}

    sale = stack("minecraft:emerald")
    sale["tag"] = (10, {"Name": (8, custom)})
    return {"netId": (3, 89), "buyCountA": (3, price), "buyA": (10, stack(item)), "sell": (10, sale)}


class MerchantWindows(unittest.TestCase):
    def test_only_the_item_name_changes(self):
        src = pack("leather", [recipe("minecraft:turtle_scute")])
        projected = pack("leather", [recipe("minecraft:scute")])
        names = {"minecraft:scute", "minecraft:emerald"}
        self.assertEqual(compare(src, projected, "leatherworker", 622, names, {}), 1)
        expected_offer(window(projected, "leatherworker")[1], "leatherworker", 622)
        with self.assertRaisesRegex(ValueError, "missing turtle"):
            expected_offer(window(projected, "leatherworker")[1], "leatherworker", 649)
        for bad in (recipe("minecraft:scute", price=1), recipe("minecraft:scute", custom="minecraft:scute")):
            with self.assertRaisesRegex(ValueError, "unexpected offer changes"):
                compare(src, pack("leather", [bad]), "leatherworker", 622, names, {})
        with self.assertRaisesRegex(ValueError, "unannounced"):
            compare(src, projected, "leatherworker", 622, {"minecraft:emerald"}, {})

    def test_stone_requires_the_correct_variant(self):
        def brick(name, version, props):
            row = recipe(name)
            row["buyA"][1]["Block"] = (10, {"name": (8, name), "states": (10, props), "version": (3, version)})
            return pack("mason", [row])

        new = "minecraft:chiseled_stone_bricks"
        old = "minecraft:stonebrick"
        props = {"stone_brick_type": (8, "chiseled")}
        native = brick(new, 18168865, {})
        client = brick(old, PINS[622][3], props)
        variants = {(622, new): (state_id(new, {}), state_id(old, props), old, payload(10, props))}
        self.assertEqual(compare(native, client, "mason", 622, {old, "minecraft:emerald"}, variants), 1)
        expected_offer(window(client, "mason")[1], "mason", 622)
        with self.assertRaisesRegex(ValueError, "missing chiseled"):
            expected_offer(window(brick(old, PINS[622][3], {}), "mason")[1], "mason", 622)
        with self.assertRaisesRegex(ValueError, "palette"):
            compare(native, brick(old, 18168865, props), "mason", 622, {old, "minecraft:emerald"}, variants)

    def test_wrong_profession_duplicate_ids_and_trailing_bytes_fail(self):
        row = recipe("minecraft:scute")
        body = pack("leather", [row])
        for raw, job in ((body, "farmer"), (pack("leather", [row, row]), "leatherworker"),
                         (body + b"\0", "leatherworker"), (body[:-1], "leatherworker")):
            with self.assertRaises(ValueError):
                window(raw, job)

    def test_one_world_per_batch(self):
        server = Mock(access=Access.PROBES, target=SimpleNamespace(protocol=898))
        server.running.return_value = True
        commands = "all villager 898\nleatherworker villager 1.20\nmason villager 1.20\nstop\n"
        with patch("sys.stdin", io.StringIO(commands)), patch("run_world.time.sleep") as delay, patch("builtins.print"):
            World.interact(server)
        calls = [(c.args, c.kwargs["profession"]) for c in server.run_case.call_args_list]
        self.assertEqual(calls, [((job, 898, "move"), job) for job in PROFESSIONS]
                        + [((job, version, "move"), job) for job in ("leatherworker", "mason")
                           for version in CLIENTS_120])
        self.assertEqual(delay.call_count, len(PROFESSIONS) - 1)
        self.assertEqual(len(PROFESSIONS), 13)
        self.assertEqual(len(set(PROFESSIONS)), 13)

    def test_reject_untrusted_profession_before_starting_a_probe(self):
        server = Mock()
        for mode, job in (("move", "farmer @a"), ("play", "leatherworker")):
            with self.assertRaises(ValueError):
                World.run_case(server, "case", 622, mode, profession=job)
        server.client.assert_not_called()


if __name__ == "__main__":
    unittest.main()
