from argparse import Namespace
import hashlib
import json
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch
from zipfile import ZipFile

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import check_legacy_2632_inputs as legacy


class LegacyInputsTests(unittest.TestCase):
    def setUp(self):
        work = tempfile.TemporaryDirectory()
        self.addCleanup(work.cleanup)
        self.root = Path(work.name)

    def test_archive_digest_covers_more_than_the_named_file(self):
        archive = self.root / "example.zip"
        with ZipFile(archive, "w") as bundle:
            bundle.writestr("a", b"sample")
        pin = hashlib.sha256(archive.read_bytes()).hexdigest()
        self.assertEqual(legacy.check_package(archive, pin, "a")["member_sha256"],
                         hashlib.sha256(b"sample").hexdigest())
        with ZipFile(archive, "a") as bundle:
            bundle.writestr("extra", b"extra")
        with self.assertRaisesRegex(ValueError, "Wrong upstream archive"):
            legacy.check_package(archive, pin, "a")

    @patch.object(legacy, "JSON_TREE", "56332ff27daea1d7c58a97c30df9110594378573")
    def test_original_tree_includes_the_non_packet_type_index(self):
        archive = self.root / "schemas.zip"
        prefix = f"bedrock-protocol-docs-{legacy.REVISION}/json/"
        for index in ("[]", "[ ]"):
            with ZipFile(archive, "w") as bundle:
                bundle.writestr(prefix + "__protocoldoc.json", index)
                for number in range(203):
                    schema = {"x-protocol-version": 1001, "x-minecraft-version": "1.26.30",
                              "$metaProperties": {"[cereal:packet]": number}}
                    bundle.writestr(prefix + f"{number}.json", json.dumps(schema, separators=(",", ":")))
            if index == "[]":
                self.assertEqual(legacy.check_schemas(archive)["packet_count"], 203)
            else:
                with self.assertRaisesRegex(ValueError, "tree does not match"):
                    legacy.check_schemas(archive)

    def test_nested_or_oversized_schema_is_rejected(self):
        archive = self.root / "bad.zip"
        prefix = f"bedrock-protocol-docs-{legacy.REVISION}/json/"
        for path, data in [("sub/file.json", b"{}"), ("file.json", b"x" * ((2 << 20) + 1))]:
            with ZipFile(archive, "w") as bundle:
                bundle.writestr(prefix + path, data)
            with self.assertRaisesRegex(ValueError, "Invalid or duplicate"):
                legacy.check_schemas(archive)

    @patch.object(legacy, "check_schemas", return_value={"protocol": 1001})
    @patch.object(legacy, "check_package", return_value={"member_sha256": legacy.BDS_EXE})
    @patch.object(legacy, "read_signed_image")
    def test_absent_versions_never_replace_image_or_signer_checks(self, read_image, _packages, _schemas):
        args = Namespace(bds=None, image=None, levilamina=None, runtime=None, schemas=None)
        original = {"file_version": None, "product_version": None, "authenticode": "Valid",
                    "publisher": "Microsoft Corporation", "machine": "0x8664", "sha256": legacy.BDS_EXE}
        read_image.return_value = original
        report = legacy.check_inputs(args)
        self.assertEqual(report["outcome"], "legacy_inputs_verified_only")
        self.assertIsNone(report["image"]["file_version"])
        self.assertFalse(report["release_metadata_verified"])
        self.assertFalse(report["runtime_tested"])
        for key in original:
            with self.subTest(field=key), self.assertRaises(ValueError):
                read_image.return_value = original | {key: "wrong"}
                legacy.check_inputs(args)


if __name__ == "__main__":
    unittest.main()
