import csv
from pathlib import Path
import sys
import unittest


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
