"""Dedicated server import and local address checks without a BDS process."""
import importlib.util
from pathlib import Path
import unittest
from unittest.mock import patch

TOOL = Path(__file__).resolve().parents[1] / "tools/check_native_transport.py"
SPEC = importlib.util.spec_from_file_location("check_native_transport", TOOL)
probe = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(probe)


class ExactImportTests(unittest.TestCase):
    def test_matches_native_member_of_the_exact_nested_class(self):
        symbol = "__imp_?$sendPacket@RakNetNetworkPeer@RakNetConnector@@UEAAXXZ"
        self.assertEqual(
            probe.exact_imports({
                symbol,
                "__imp_?$sendPacket@RakNetNetworkPeer@UnrelatedConnector@@UEAAXXZ",
                "__imp_?$sendPacket@RakNetNetworkPeer@RakNetConnectorExtra@@UEAAXXZ",
                "__imp_?_Getcoll@_Locinfo@std@@QEBAXXZ",
            }, {"RakNetConnector::RakNetNetworkPeer::$sendPacket"}),
            {"RakNetConnector::RakNetNetworkPeer::$sendPacket": symbol},
        )

    def test_rejects_missing_or_ambiguous_native_import(self):
        name = "RakNet::RakPeer::$Startup"
        for entries in (
            {"__imp_?$Startup@RakPeer@Unrelated@@QEAAXXZ"},
            {"__imp_?$Startup@RakPeer@RakNet@@QEAAXXZ",
             "__imp_?$Startup@RakPeer@RakNet@@QEAAXH@Z"},
        ):
            with self.subTest(entries=entries), self.assertRaisesRegex(ValueError, "one exact"):
                probe.exact_imports(entries, {name})

    def test_rejects_ambiguous_baseline_even_before_count(self):
        with self.assertRaisesRegex(ValueError, "Ambiguous SDK import"):
            probe.baseline_imports({
                "__imp_?runEvents@NetworkSystem@@QEAAXXZ",
                "__imp_?runEvents@NetworkSystem@@QEAAXH@Z",
            })

    def test_owner_distinguishes_ordinary_and_forwarding_constructor_symbols(self):
        ordinary = "__imp_??0RakPeer@RakNet@@QEAA@XZ"
        forwarding = "__imp_?$ctor@RakPeer@RakNet@@QEAAPEAXXZ"
        helper = "??0RakPeerHelper@@QEAA@XZ"
        names = {"RakNet::RakPeer::RakPeer", "RakPeerHelper::RakPeerHelper"}
        self.assertEqual(probe.exact_imports({ordinary, forwarding, helper}, names, probe.OWNER_PREFIXES),
                         {"RakNet::RakPeer::RakPeer": ordinary, "RakPeerHelper::RakPeerHelper": helper})
        with self.assertRaisesRegex(ValueError, "RakNet::RakPeer::RakPeer"):
            probe.exact_imports({forwarding, helper}, names, probe.OWNER_PREFIXES)

    def test_owner_diagnostic_has_positive_controls_and_direct_imports(self):
        self.assertEqual(len(probe.OWNER_IMPORTS), 18)
        self.assertTrue(probe.OWNER_CONTROLS.issubset(probe.OWNER_IMPORTS))
        self.assertTrue(probe.OWNER_PREFIXES.keys() <= probe.OWNER_IMPORTS)
        self.assertTrue({"RakNet::RakPeer::RakPeer", "RakPeerHelper::peerStartup"} <= probe.OWNER_CONTROLS)
        self.assertNotIn("RemoteConnector::RemoteConnector", probe.OWNER_CONTROLS)

    def test_typed_controls_and_header_absences_are_distinct(self):
        self.assertEqual(len(probe.FACTORY_IMPORTS), 18)
        self.assertTrue(probe.FACTORY_CONTROLS.issubset(probe.FACTORY_IMPORTS))
        self.assertFalse(probe.FACTORY_IMPORTS.intersection(probe.FACTORY_SERVER_HEADER_ABSENT))


class LoopbackTopologyTests(unittest.TestCase):
    def test_uses_only_loopback_and_always_distinguishes_the_udp_data_port(self):
        self.assertEqual(probe.loopback_endpoints(None, None), (None, None))
        self.assertEqual(probe.loopback_endpoints(19132, None), (("127.0.0.1", 19132), None))
        self.assertEqual(probe.loopback_endpoints(19132, 19134),
                         (("127.0.0.1", 19132), ("127.0.0.1", 19134)))
        for join, data in ((None, 19134), (19132, 19132), (0, None), (65536, None),
                           (19132, -1), (19132, 65536)):
            with self.subTest(join=join, data=data), self.assertRaises(ValueError):
                probe.loopback_endpoints(join, data)

    def test_duplicate_check_does_not_hide_non_conflict_failure(self):
        for winerror in (10048, 10013, 10054):
            error = OSError("Winsock")
            error.winerror = winerror
            with self.subTest(winerror=winerror), patch.object(probe, "local_socket", side_effect=error):
                if winerror == 10054:
                    with self.assertRaises(OSError) as observed:
                        probe.require_exclusive(0, ("127.0.0.1", 19132))
                    self.assertIs(observed.exception, error)
                else:
                    probe.require_exclusive(0, ("127.0.0.1", 19132))


if __name__ == "__main__":
    unittest.main()
