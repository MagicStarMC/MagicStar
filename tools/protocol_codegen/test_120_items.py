"""Exercise the generator without downloaded snapshots or a server."""

from hashlib import sha256
import re
import struct
import unittest
from unittest.mock import patch

from generate_120_items import OUTPUT, PMMP, RELEASES, generate, identities, project


class ItemTables(unittest.TestCase):
    def setUp(self):
        components = {"type": "compound", "name": "", "value": {
            "f": {"type": "list", "value": {"type": "float", "value": [0.5, -1.0]}},
            "i": {"type": "int", "value": -3}, "b": {"type": "byte", "value": -1},
        }}
        self.items = [
            dict(name="minecraft:b", id=-9, componentBased=True),
            dict(name="minecraft:a", id=11, componentBased=False, components=components),
        ]
        self.cloud = [dict(name=r["name"], id=r["id"]) for r in self.items]
        self.other = {r["name"]: dict(runtime_id=r["id"], component_based=r["componentBased"]) for r in self.items}

    def test_signed_ids_and_network_nbt(self):
        table = project(589, self.items, self.cloud, self.other)
        self.assertEqual(table.embedded_size, 31)
        self.assertEqual(table.facts, (("minecraft:a", 11, False, True), ("minecraft:b", -9, True, True)))
        self.assertIn("kP589BdsItemById{{\n    1, 0,", identities(589, table))
        self.assertEqual(table.count, 1)
        self.assertEqual(table.components, b"\x01\x0bminecraft:a\x0a\x00\x09\x01f\x05\x04"
                         + struct.pack("<ff", 0.5, -1) + b"\x03\x01i\x05\x01\x01b\xff\x00")

    def test_alternate_numbers_never_replace_the_server_facts(self):
        self.other["minecraft:a"]["runtime_id"] = 44
        with self.assertRaisesRegex(ValueError, "early PocketMine"):
            project(622, self.items, self.cloud, self.other)
        self.assertEqual(project(649, self.items, self.cloud, self.other).facts[0], ("minecraft:a", 11, False, False))
        self.cloud[1]["id"] = 44
        with self.assertRaisesRegex(ValueError, "Cloudburst"):
            project(649, self.items, self.cloud, self.other)

    def test_reject_alias_if_a_component_changes(self):
        first = project(618, self.items, self.cloud, self.other)
        self.items[1]["components"]["value"]["i"]["value"] = -4
        second = project(622, self.items, self.cloud, self.other)
        with (patch("generate_120_items.export_rows"), patch("generate_120_items.git_blob", return_value="[]"),
              patch("generate_120_items.pinned_bytes", return_value="{}"),
              patch("generate_120_items.project", side_effect=[first if p == 618 else second for p in RELEASES])):
            with self.assertRaisesRegex(ValueError, "618 can no longer share"):
                generate(OUTPUT, OUTPUT, OUTPUT)

    def test_checked_in_tables_keep_their_declared_hashes(self):
        self.assertEqual(set(PMMP), set(RELEASES) - {618})
        for protocol in PMMP:
            header = (OUTPUT / f"P{protocol}ItemComponentsData.h").read_text(encoding="utf-8")
            binary = bytes.fromhex("".join(re.findall(r"\\x([a-f0-9]{2})", header)))
            self.assertIn(f"Body SHA-256: {sha256(binary).hexdigest()}", header)
