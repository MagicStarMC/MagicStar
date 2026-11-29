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
import check_backend_candidate as preflight


class ImageProtocolTests(unittest.TestCase):
    def setUp(self):
        work = tempfile.TemporaryDirectory()
        self.addCleanup(work.cleanup)
        self.root = Path(work.name)
        self.archive = self.root / "metadata.zip"
        self.profile = self.root / "project.json"
        self.project = {
            "bds_image_version": "1.2.3.4",
            "bds_image_sha256": "a" * 64,
            "protocol": 100,
            "metadata_sha256": self.write_archive(100),
        }
        self.profile.write_text(json.dumps(self.project))

    def write_archive(self, protocol, title="Packet"):
        with ZipFile(self.archive, "w") as archive:
            archive.writestr("packet.json", json.dumps({
                "x-protocol-version": protocol, "$metaProperties": {"[cereal:packet]": 1}, "title": title,
            }))
        return hashlib.sha256(self.archive.read_bytes()).hexdigest()

    def mismatches(self, protocol, digest, candidate=None):
        image = {"file_version": "1.2.3.4", "product_version": "1.2.3.4", "machine": "0x8664",
                 "sha256": digest, "authenticode": "Valid", "publisher": "Microsoft Corporation"}
        args = Namespace(image=None, metadata=self.archive, protocol=protocol, candidate_profile=candidate,
                         bds_package=None, loader_manifest=None, sdk_recipe=None, runtime_data_manifest=None,
                         image_sha256=None, metadata_sha256=None)
        with patch.object(preflight, "PROJECT_PROFILE", self.profile), patch.object(
            preflight, "read_signed_image", return_value=image
        ):
            report = preflight.check_candidate(args)
        mismatches = {row["check"] for row in report["checks"] if row["status"] == "mismatch"}
        self.assertEqual(report["outcome"], "mismatch" if mismatches else "incomplete")
        return mismatches

    def test_swapping_both_protocol_and_archive(self):
        self.write_archive(200)
        self.assertEqual(self.mismatches(200, "a" * 64),
                         {"project_declared_protocol", "project_archive_protocol", "project_metadata_sha256"})

    def test_same_protocol_different_archive_bytes(self):
        self.write_archive(100, "Different packet")
        self.assertEqual(self.mismatches(100, "a" * 64), {"project_metadata_sha256"})

    def test_reviewed_candidate_only_applies_to_its_image(self):
        reviewed = self.project | {"bds_image_sha256": "b" * 64, "protocol": 200,
                                   "metadata_sha256": self.write_archive(200)}
        candidate = self.root / "candidate.json"
        candidate.write_text(json.dumps(reviewed))
        self.assertIn("project_image_sha256", self.mismatches(200, "b" * 64))
        self.assertEqual(self.mismatches(200, "b" * 64, candidate), set())
        self.assertEqual(self.mismatches(200, "c" * 64, candidate), {"candidate_image_sha256"})
        candidate.write_text(json.dumps(reviewed | {"bds_image_sha256": "a" * 64}))
        self.assertIn("project_declared_protocol", self.mismatches(200, "a" * 64, candidate))


if __name__ == "__main__":
    unittest.main()
