import unittest

from generate import project_fields
from schema import compare, complete, expanded, normalize


def field(name, kind="uint32", ordinal=0, **annotations):
    return {"x-underlying-type": kind, "x-ordinal-index": ordinal, **annotations}


def packet(fields, required):
    return normalize({"type": "object", "properties": fields, "required": required}, "Test.json", {})


def protocol(version, layout, pinned=True):
    return {"protocol": version, "source": {"pinned": pinned},
            "packets": {5: {"name": "TestPacket", "root": "Test.json"}}, "types": {"Test.json": layout}}


class CodegenSafetyTests(unittest.TestCase):
    def test_equal_opaque_shapes_and_unknown_options_do_not_pass(self):
        for ty in ({"type": "array", "items": field("element")},
                   field("a", **{"x-serialization-options": ["Unrecognized"]}),
                   {"$ref": "./missing.json"},
                   {"$ref": "./Test.json"}):
            layout = packet({"value": dict(ty, **{"x-ordinal-index": 0})}, ["value"])
            source, target = protocol(1, layout), protocol(2, layout)
            row = compare(source, target, {"1": ["TestPacket"], "2": ["TestPacket"]})["packets"][0]
            self.assertEqual(row["category"], "semantic_or_registry_delta")
            self.assertFalse(row["reviewed_for_generation"])

    def test_order_and_checked_integer_conversion(self):
        before = packet({"x": field("x", "uint16", 0), "y": field("y", ordinal=1)}, ["x", "y"])
        after = packet({"y": field("y", ordinal=0), "x": field("x", "uint8", 1)}, ["x", "y"])
        self.assertEqual(compare(protocol(1, before), protocol(2, after), {})["packets"][0]["category"],
                         "structural_delta")
        emitted = project_fields(before, after, "source", "target")
        self.assertEqual(emitted[0], "target.field_y = source.field_y;")
        self.assertTrue(any("std::in_range<std::uint8_t>" in line for line in emitted))
        with self.assertRaisesRegex(ValueError, "removal policy"):
            project_fields(before, packet({"x": field("x")}, ["x"]), "source", "target")

    def test_optional_presence_requires_evidence(self):
        properties = {"optional": field("optional")}
        layout = packet(properties, [])
        self.assertFalse(complete(layout))
        reviewed = normalize({"type": "object", "properties": properties, "required": []}, "Test.json",
                             {"presence": {"Test.json/optional": "bool8"}})
        self.assertTrue(complete(reviewed))
        self.assertEqual(project_fields(reviewed, packet({}, []), "source", "target"),
                         ["if (source.field_optional) return false;"])

    def test_unpinned_corpus_cannot_enable_generation(self):
        layout = packet({"value": field("value")}, ["value"])
        row = compare(protocol(1, layout), protocol(2, layout, False),
                      {"1": ["TestPacket"], "2": ["TestPacket"]})["packets"][0]
        self.assertEqual(row["category"], "byte_identical")
        self.assertFalse(row["reviewed_for_generation"])

    def test_refs_preserve_field_encoding_and_enum_aliases(self):
        node = normalize({"$ref": "./Mode.json", **field("mode", "uint8")}, "packet/mode", {})
        enum = normalize({"enum": ["A", "Alias"], "x-enum-binary-value": [2, 2]}, "Mode.json", {})
        result = expanded({"types": {"Mode.json": enum}}, node)
        self.assertTrue(complete(result))
        self.assertEqual(result["wire"], "u8le")
        self.assertEqual(result["values"], [2, 2])


if __name__ == "__main__":
    unittest.main()
