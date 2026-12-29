"""Publication must keep the original host pins, DLLs and archived lab version."""
from copy import deepcopy
from hashlib import sha256
import json
from pathlib import Path
import sys
import tomllib
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path[:0] = [str(ROOT / "tools/host_lab"), str(ROOT / "tools")]
from build_backend import release_targets, targets
from check_release_zip import checkout_version
from package_backend import server_manifest
from stage_prerelease import EVIDENCE, check_libraries, reviewed_target
from verify_report import verify_profile


class Release(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.targets = release_targets()
        cls.history = {key: json.loads((EVIDENCE / f"{key}.json").read_bytes()) for key in cls.targets}

    def test_current_packages_and_default_package_share_the_download_names(self):
        version = checkout_version()
        readme = (ROOT / "README.md").read_text(encoding="utf-8")
        for target in targets().values():
            self.assertEqual(target.version, version)
            suffix = f"/releases/download/v{version}/MagicStar-LL-{target.loader}-windows-x64.zip"
            self.assertEqual(readme.count(suffix), 1)
        lip = tomllib.loads((ROOT / "lip.toml").read_text(encoding="utf-8"))
        tooth = json.loads((ROOT / "tooth.json").read_bytes())
        endpoint = f"/releases/download/v{version}/MagicStar-LL-{self.targets['2660'].loader}-windows-x64.zip"
        for url in (lip["variants"][""][0]["assets"][0]["urls"][0], tooth["variants"][0]["assets"][0]["urls"][0]):
            self.assertTrue(url.replace("{{version}}", version).endswith(endpoint))

    def test_recorded_version_matches_original_windows_manifest(self):
        for key, target in self.targets.items():
            record = self.history[key]
            candidate = reviewed_target(target, record)
            verify_profile(record, target)
            manifest = server_manifest(candidate.version)
            self.assertEqual(json.loads(manifest)["version"], candidate.version)
            self.assertEqual(sha256(manifest).hexdigest(), record["preflight"]["files"]["MagicStar/manifest.json"])
            altered = deepcopy(record)
            altered["target"]["version"] = "0.4.0-dev.unmeasured"
            with self.assertRaisesRegex(ValueError, "manifest"):
                verify_profile(altered, target)
            with self.assertRaisesRegex(ValueError, "differ"):
                reviewed_target(self.targets["2620" if key != "2620" else "2632"], record)

    def test_source_archive_and_installed_libraries_cannot_be_substituted(self):
        for key, target in self.targets.items():
            record = deepcopy(self.history[key])
            files = dict(record["preflight"]["files"])
            check_libraries(target, files, record)
            for member in ("MagicStar/MagicStar.dll", "MagicStar/LegacyLogin.dll", "MagicStar/msrak.dll"):
                with self.assertRaisesRegex(ValueError, "differs from the measured"):
                    check_libraries(target, {**files, member: "f" * 64}, record)
            record["server"]["archive_sha256"] = "0" * 64
            with self.assertRaisesRegex(ValueError, "target differ"):
                reviewed_target(target, record)


if __name__ == "__main__":
    unittest.main()
