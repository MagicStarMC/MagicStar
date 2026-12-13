"""Public source selection and command-length checks (no SDK required)."""
import importlib.util
from pathlib import Path
import unittest

TOOL = Path(__file__).resolve().parents[1] / "tools/export_release_source.py"
SPEC = importlib.util.spec_from_file_location("export_release_source", TOOL)
export = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(export)


class SourceManifestTests(unittest.TestCase):
    def test_selects_code_but_not_raw_runtime_captures_or_builds(self):
        for name in (
            "backends/package.py",
            "backends/common/src/MagicStar/Native/NetworkIdentity.cpp",
            "backends/tests/legacy_session.cpp",
            "backends/2632/src/MagicStar/main.cpp",
            "backends/2640/config/backend-profile.lua",
            "backends/2651/tooth.json",
        ):
            with self.subTest(name=name):
                self.assertTrue(export.public_file(name))
        for name in (
            "backends/2632/runtime/config/p1001-client-items.bin",
            "backends/2640/runtime/config/p2168-start-game.definitions",
            "backends/2640/runtime/config/metadata.json",
            "backends/2651/bin/MagicStar/manifest.json",
            "backends/2651/build/local.cpp",
            "backends/common/src/.private/local.h",
            "backends/other/xmake.lua",
            "backends/tests/credentials.json",
            "context.md",
        ):
            with self.subTest(name=name):
                self.assertFalse(export.public_file(name))

    def test_windows_path_batches_round_trip_without_empty_archive(self):
        names = [f"backends/2632/src/Example {i:04d} 🧪.h" for i in range(1200)]
        groups = list(export.path_groups(names, 180))
        self.assertGreater(len(groups), 1)
        self.assertEqual([item for group in groups for item in group], names)
        for group in groups:
            self.assertTrue(group)
            self.assertLessEqual(sum(len(s.encode("utf-16-le")) // 2 + 3 for s in group), 180)
        self.assertEqual(list(export.path_groups([])), [])
        with self.assertRaises(ValueError):
            list(export.path_groups(["a" * 50], 20))


if __name__ == "__main__":
    unittest.main()
