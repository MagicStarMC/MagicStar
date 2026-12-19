import contextlib
import io
import json
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch

with patch.object(sys, "path", [str(Path(__file__).resolve().parents[1] / "tools"), *sys.path]):
    import check_server_setup as setup


class ServerSetupTests(unittest.TestCase):
    def setUp(self):
        self.root = Path(self.enterContext(tempfile.TemporaryDirectory())).resolve()
        # Only the official BDS image is replaced. Exercise the actual CLI and disk layout.
        self.enterContext(patch.object(setup, "pinned_image_present", return_value=True))
        self.enterContext(patch.object(sys, "argv", ["check_server_setup.py", str(self.root)]))
        for filename in ("bedrock_server_mod.exe", "PreLoader.dll", "bedrock_runtime_data"):
            (self.root / filename).write_bytes(b"fixture")
        self.props = self.root / "server.properties"
        self.props.write_text("transport=nethernet\nserver-port=19132\nonline-mode=true\nallow-list=true\n")
        self.install("mods")

    def install(self, path):
        for name, version in (("LeviLamina", "26.60.9"), ("MagicStar", "0.3.1")):
            mod = self.root / path / name
            mod.mkdir(parents=True)
            (mod / (name + ".dll")).write_bytes(b"not executable")
            (mod / "manifest.json").write_text(json.dumps(dict(
                name=name, entry=name + ".dll", version=version, platform="server", type="native")))
        self.config = self.root / path / "MagicStar/config/config.json"
        self.config.parent.mkdir()
        self.dll = self.root / path / "MagicStar/msrak.dll"

    def check_cli(self, code=0):
        def snapshot():
            return {p: p.read_bytes() for p in self.root.rglob("*") if p.is_file()}
        before = snapshot()
        with contextlib.redirect_stdout(io.StringIO()) as output:
            actual = setup.main()
        self.assertEqual(snapshot(), before)
        self.assertEqual(actual, code, output.getvalue())
        return output.getvalue()

    def test_single_entry_routes_and_default(self):
        before = self.check_cli()
        self.assertIn("NetherNet only", before)
        self.assertIn("898", before)
        self.assertIn("2193", before)
        self.assertFalse(self.config.exists())
        self.props.write_text("transport=raknet\n")
        raknet = self.check_cli()
        self.assertIn("RakNet only", raknet)
        self.assertIn("2259", raknet)
        self.assertIn("2225", raknet)
        self.assertNotIn("use NetherNet for the supported", raknet)
        self.props.write_text("transport=raknet\ntransport=nethernet\n")
        self.assertIn("Unknown or repeated", self.check_cli())

    def test_requested_transport_missing_empty_or_directory(self):
        self.config.write_text('{"dualTransport":{"enabled":true}}')
        self.assertIn("msrak.dll missing", self.check_cli(1))
        self.dll.write_bytes(b"")
        self.assertIn("msrak.dll empty", self.check_cli(1))
        self.install("custom")
        (self.root / "PreLoaderConfig.json").write_text('{"modsPath":"custom"}')
        self.config.write_text('{"dualTransport":{"enabled":true}}')
        self.dll.mkdir()
        self.assertIn("regular file", self.check_cli(1))

    def test_custom_mods_path_and_primary_status(self):
        self.dll.write_bytes(b"wrong directory")
        self.install("plugins/nested")
        (self.root / "PreLoaderConfig.json").write_text('{"modsPath":"plugins/nested"}')
        self.config.write_text('{"dualTransport":{"enabled":true},"compatibility":{"disabledProtocols":[898]}}')
        output = self.check_cli(1)
        self.assertIn("[OK] MagicStar DLL and server manifest present", output)
        self.assertIn("unavailable", output)
        self.assertIn("NetherNet", output)
        self.dll.write_bytes(b"do not load")
        output = self.check_cli()
        self.assertIn("msrak.dll present", output)
        self.assertIn("logs", output)
        self.assertNotIn("successfully loaded", output)
        self.props.write_text("transport=raknet\n")
        self.assertIn("requires transport=nethernet", self.check_cli())

    def test_disabled_and_legacy_config(self):
        for config in ({"dualTransport": {"enabled": False}}, {"translationCacheMiB": 24}, {}):
            with self.subTest(config=config):
                self.config.write_text(json.dumps(config))
                self.assertNotIn("msrak.dll", self.check_cli())

    def test_invalid_config_does_not_request_a_listener(self):
        for raw in ('{', '[]', ' ' * 65537, '{"dualTransport":{"enabled":"true"}}',
                    '{"dualTransport":true}', '{"dualTransport":{"enabled":1}}',
                    '{"dualTransport":{"enabled":true,"extra":1}}',
                    '{"dualTransport":{"enabled":true},"compatibility":{"1.26":0}}',
                    '{"dualTransport":{"enabled":true},"compatibility":{"disabledProtocols":[2225]}}'):
            with self.subTest(raw=raw[:70]):
                self.config.write_text(raw)
                output = self.check_cli()
                self.assertIn("[WARN]", output)
                self.assertIn("config.json", output)
                self.assertNotIn("msrak.dll", output)
