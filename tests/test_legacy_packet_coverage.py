import csv
from pathlib import Path
import sys
import unittest
from unittest.mock import patch


ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
from audit_protocol_coverage import declared_route, product_routes


class LegacyPacketCoverageTests(unittest.TestCase):
    def test_p2168_audit_recognizes_explicit_policies(self):
        routes = product_routes(ROOT)
        for identifier in (27, 177, 190, 194):
            self.assertEqual(declared_route([], identifier, "C2S", routes)["status"], "handled")
        for identifier in (354, 356, 357, 358, 360):
            self.assertEqual(declared_route([], identifier, "C2S", routes)["status"], "explicit_rejection")
        self.assertEqual(declared_route(["EditorNetwork"], 190, "S2C", routes)["status"], "handled")
        for identifier, name in ((353, "ClientboundMatchmakingState"), (355, "ClientboundStonecutterSetRecipe"),
                                 (357, "SetPassengerOfBlock"), (359, "ClientboundPlayAudioContent")):
            self.assertEqual(declared_route([name], identifier, "S2C", routes)["status"], "optional_omission")

    def test_p2168_audit_rejects_broken_direct_dispatch(self):
        egress = ROOT / "src/MagicStar/Native/PacketEgress.cpp"
        read = Path.read_text
        source = read(egress, encoding="utf-8")
        for old, new in (("DispatchSelectedSend(plugin, snapshot", "Unwired(plugin, snapshot"),
                         ("snapshot ? *snapshot : source", "snapshot ? *snapshot : other"),
                         ("snapshot = snapshotOutboundIdentifier(source)", "snapshot = snapshotOutboundIdentifier(other)")):
            with self.subTest(change=new):
                self.assertEqual(source.count(old), 1)
                def mutated(path, *args, **kwargs):
                    return source.replace(old, new) if path == egress else read(path, *args, **kwargs)
                with patch.object(Path, "read_text", mutated), self.assertRaisesRegex(ValueError, "common packet dispatch"):
                    product_routes(ROOT)

    def test_p2193_matrix_keeps_variants_and_absent_packets_distinct(self):
        with (ROOT / "docs/p2193-packet-coverage.tsv").open(encoding="utf-8", newline="") as matrix:
            rows = {int(row["id"]): row for row in csv.DictReader(matrix, delimiter="\t")}
        for row in rows.values():
            for direction in ("client_to_server", "server_to_client"):
                self.assertFalse(any(word in row[direction] for word in ("pending", "unhandled")), row)
        self.assertEqual(rows[27]["client_to_server"], "routed_with_refusals")
        for identifier in (177, 190, 194):
            self.assertEqual(rows[identifier]["client_to_server"], "routed")
        self.assertEqual(rows[190]["server_to_client"], "routed")
        for identifier in (137, 338, 345):
            self.assertEqual(rows[identifier]["server_to_client"], "routed_with_omissions")
        for identifier in (353, 355, 357, 359):
            self.assertEqual(rows[identifier]["server_to_client"], "source_only_omission")


if __name__ == "__main__":
    unittest.main()
