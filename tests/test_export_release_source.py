"""Public source selection and command-length checks (no SDK required)."""
import importlib.util
from pathlib import Path
import unittest

TOOL = Path(__file__).resolve().parents[1] / "tools/export_release_source.py"
SPEC = importlib.util.spec_from_file_location("export_release_source", TOOL)
export = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(export)


class SourceManifestTests(unittest.TestCase):
    def test_candidate_only_exports_reviewed_matrix(self):
        folder = "docs/evidence/1.2.0-rc.1"
        self.assertTrue(export.public_file(f"{folder}/matrix.json"))
        for name in ("launch.json", "raw/matrix.json", "permissions.json", "identity.txt"):
            self.assertFalse(export.public_file(f"{folder}/{name}"))

    def test_documentation_links_include_only_the_reviewed_icons_and_lab_guide(self):
        for name in ("assets/icons/magicstar-pixel-network.svg", "assets/icons/magicstar-pixel-star.svg",
                     "assets/icons/magicstar-pixel-terrain.svg", "backends/121132/README.md"):
            with self.subTest(name=name):
                self.assertIn(name, export.REQUIRED_CONTENTS)
                self.assertTrue(export.public_file(name))
                self.assertTrue((export.ROOT / name).is_file())
        for name in ("assets/icons/local.svg", "backends/121132/Plugin.cpp", "backends/121132/codec/session.go",
                     "archive/121132/build.py", "archive/121132/codec/session.go", "archive/121132/README.md",
                     "backends/121132/server.properties", "backends/121132/allowlist.json"):
            self.assertFalse(export.public_file(name))

    def test_development_archive_includes_summaries_but_not_private_sidecars(self):
        folder = "docs/evidence/1.2.0-dev.2"
        for report in ("retail", "trades", "matrix", "network", "client-818", "adjacent"):
            path = f"{folder}/{report}.json"
            self.assertIn(path, export.REQUIRED_CONTENTS)
            self.assertTrue(export.public_file(path))
        for record in ("server.log", "allowlist.json", "retail-client.json", "join/launch.json",
                       "raw/retail.json", "screen.png", "discovery.txt", "wire/down-080-01.bin"):
            self.assertFalse(export.public_file(f"{folder}/{record}"))

    def test_mixed_transport_reference_inputs_are_required_and_scoped(self):
        for name in ("tools/managed_raknet/native/msrak.def", "tools/protocol_codegen/CheckLegacyUi.java",
                     "tools/managed_raknet/testdata/managed_receive.go",
                     "tools/managed_raknet/testdata/queue_test.go",
                     "tools/managed_raknet/testdata/retry_test.go",
                     "tools/protocol_codegen/testdata/lab_registry_test.go.in",
                     "tools/protocol_codegen/testdata/movement.go.in"):
            with self.subTest(name=name):
                self.assertIn(name, export.REQUIRED_CONTENTS)
                self.assertTrue(export.public_file(name))
                self.assertTrue((export.ROOT / name).is_file())
        for name in ("tools/other.def", "tools/Local.java", "tools/local.go.in",
                     "tools/managed_raknet/msrak.dll", "tools/managed_raknet/server.log"):
            self.assertFalse(export.public_file(name))

    def test_selects_active_builds_and_excludes_legacy_dispatch_and_private_captures(self):
        for name in ("backends/host/Host.cpp", "backends/host/Login.cpp", "backends/host/Connection.h",
                     "backends/host/xmake.lua", "backends/host/Companion.h", "backends/host/Discovery.h",
                     "backends/host/NetherNet.cpp", "backends/host/NetherNet.h",
                     "docs/evidence/1.1.0/replay.csv", "docs/evidence/older-hosts.csv",
                     "config/backends/121132-image.json", "config/backends/2610-image.json",
                     "tools/legacy_login/nethernet2620_windows.go", "tools/legacy_login/discovery/nethernet2620_windows.go",
                     "backends/host/Discovery.cpp", "tools/legacy_login/discovery_windows.go",
                     "tools/legacy_login/discovery/join.go", "tools/legacy_login/discovery/status.go",
                     "tools/host_lab/probe.go.in", "config/backends/targets.json",
                     "config/backends/2620-image.json", "config/backends/2632-image.json",
                     "config/backends/2640-image.json", "config/backends/2651-image.json",
                     "config/backends/2632-legacy-tooth.json", "tools/build_backend.py", "tools/package_backend.py"):
            with self.subTest(name=name):
                self.assertTrue(export.public_file(name))
                self.assertIn(name, export.REQUIRED_CONTENTS)
                self.assertTrue((export.ROOT / name).is_file())
        for name in ("packets", "standalone"):
            self.assertTrue(export.public_file(f"docs/evidence/multi-backend/{name}.csv.gz"))
        for name in (
            "backends/package.py",
            "backends/2632/config/backend-image.json",
            "backends/2632/tooth.json",
            "backends/common/src/MagicStar/Native/NetworkIdentity.cpp",
            "backends/tests/legacy_session.cpp",
            "backends/2632/src/MagicStar/main.cpp",
            "backends/2640/config/backend-profile.lua",
            "backends/2651/tooth.json",
            "backends/host/local.cpp",
            "docs/evidence/multi-backend/raw.csv.gz",
            "tools/host_lab/login.go.in",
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
        names = [f"src/MagicStar/Example {i:04d} 🧪.h" for i in range(1200)]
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
