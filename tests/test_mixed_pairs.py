import unittest
from unittest.mock import patch

from tools.check_mixed_pairs import verify_pairs


SERVER = """dual_transport status=peer_attached slot=0
dual_transport status=first_native_read generation=101
ingress status=bind sequence=1 protocol=685 transport=0
dual_transport status=first_raknet_write generation=101
dual_transport status=peer_attached slot=1
dual_transport status=first_native_read generation=102
ingress status=bind sequence=2 protocol=685 transport=0
dual_transport status=first_raknet_write generation=102
ingress status=close sequence=1
dual_transport status=peer_retired slot=0
ingress status=close sequence=2
dual_transport status=peer_retired slot=1
ingress status=stop count=0
Quit correctly"""
PROBE = """=== RUN   TestLabPairs
=== RUN   TestLabPairs/685_685
    settings_test.go:73: 685 NetworkSettings received; no Login sent
    settings_test.go:74: 685 NetworkSettings received; no Login sent
--- PASS: TestLabPairs (1.00s)
    --- PASS: TestLabPairs/685_685 (1.00s)
PASS"""


@patch("tools.check_mixed_pairs.PROTOCOLS", (685,))
class PairEvidenceTests(unittest.TestCase):
    def test_complete(self):
        self.assertEqual(verify_pairs(SERVER, PROBE), 1)
        self.assertEqual(verify_pairs(SERVER, PROBE + "\nok  \tmagicstar/managedraknet\t520.123s\n"), 1)

    def test_reject_unrelated_or_cached_go_results(self):
        for suffix in ("\nok  \tanother/module\t0.1s", "\nok  \tmagicstar/managedraknet\t(cached)",
                       "\nFAIL\nPASS", "\nPASS"):
            with self.subTest(suffix=suffix), self.assertRaises(ValueError):
                verify_pairs(SERVER, PROBE + suffix)

    def test_each_binding_needs_an_attached_slot(self):
        lines = SERVER.splitlines()
        lines[4], lines[6] = lines[6], lines[4]
        with self.assertRaises(ValueError):
            verify_pairs("\n".join(lines), PROBE)

    def test_incomplete(self):
        for transcript in (SERVER, PROBE):
            lines = transcript.splitlines()
            for index, line in enumerate(lines):
                partial = "\n".join(lines[:index] + lines[index+1:])
                with self.subTest(missing=line), self.assertRaises(ValueError):
                    verify_pairs(partial, PROBE) if transcript is SERVER else verify_pairs(SERVER, partial)

    def test_no_overlap(self):
        lines = SERVER.splitlines()
        lines[4:10] = lines[8:10] + lines[4:8]
        with self.assertRaisesRegex(ValueError, "overlap"):
            verify_pairs("\n".join(lines), PROBE)

    def test_wrong_lane_or_generation(self):
        for old, new in (("transport=0", "transport=1"), ("sequence=2", "sequence=1"),
                         ("slot=1", "slot=0"), ("slot=1", "slot=2"), ("protocol=685", "protocol=686"),
                         ("generation=102", "generation=101"), ("generation=101", "generation=0"),
                         ("generation=101", f"generation={2**64}"), ("sequence=2", f"sequence={2**64}"),
                         ("sequence=1", "sequence=0"), ("write generation=102", "write generation=101"),
                         ("close sequence=2", "close sequence=1"), ("count=0", "count=1")):
            with self.subTest(field=old), self.assertRaises(ValueError):
                verify_pairs(SERVER.replace(old, new), PROBE)

    def test_duplicate_event(self):
        for transcript in (SERVER, PROBE):
            lines = transcript.splitlines()
            for index, line in enumerate(lines):
                changed = "\n".join(lines[:index] + [line] + lines[index:])
                with self.subTest(extra=line), self.assertRaises(ValueError):
                    if transcript is SERVER:
                        verify_pairs(changed, PROBE)
                    else:
                        verify_pairs(SERVER, changed)

    def test_probe_order_and_outcome(self):
        lines = PROBE.splitlines()
        lines[1], lines[2] = lines[2], lines[1]
        for probe in ("\n".join(lines), PROBE.replace("685_685", "685_686", 1),
                      PROBE.replace("685 NetworkSettings", "686 NetworkSettings", 1),
                      "FAIL\n" + PROBE, "exit status 1\n" + PROBE, "panic: stopped\n" + PROBE,
                      PROBE + "\n" + PROBE):
            with self.assertRaises(ValueError):
                verify_pairs(SERVER, probe)

    def test_no_login_or_unclean_shutdown(self):
        for suffix in ("dual_transport status=cleanup_pending", "latest_login stage=prepared sequence=3",
                       "latest_login stage=native_forward sequence=3", "Player connected", "Player Spawned",
                       "world_encryption sequence=1", SERVER):
            with self.subTest(suffix=suffix), self.assertRaises(ValueError):
                verify_pairs(SERVER + "\n" + suffix, PROBE)

    def test_teardown_requires_both_replies(self):
        lines = SERVER.splitlines()
        for index in (8, 9, 10, 11):
            moved = lines.copy()
            moved.insert(7, moved.pop(index))
            with self.subTest(early=lines[index]), self.assertRaises(ValueError):
                verify_pairs("\n".join(moved), PROBE)
        drain = "dual_transport status=peer_draining slot=0"
        for index in (8, 9):
            self.assertEqual(verify_pairs("\n".join(lines[:index] + [drain] + lines[index:]), PROBE), 1)
        for index, extra in ((0, [drain]), (7, [drain]), (8, [drain] * 2), (10, [drain])):
            with self.subTest(index=index), self.assertRaises(ValueError):
                verify_pairs("\n".join(lines[:index] + extra + lines[index:]), PROBE)


class PairBoundaryTests(unittest.TestCase):
    @patch("tools.check_mixed_pairs.PROTOCOLS", (685, 686))
    def test_previous_slot_can_retire_during_next_exchange(self):
        server, probe, passed = [], ["=== RUN   TestLabPairs"], ["--- PASS: TestLabPairs (4.00s)"]
        for index, (a, b) in enumerate(((685, 685), (685, 686), (686, 685), (686, 686))):
            name = f"TestLabPairs/{a}_{b}"
            probe.append(f"=== RUN   {name}")
            passed.append(f"    --- PASS: {name} (1.00s)")
            for slot, protocol in enumerate((a, b)):
                sequence = 2 * index + slot + 1
                probe.append(f"    settings_test.go:73: {protocol} NetworkSettings received; no Login sent")
                server.extend([f"dual_transport status=peer_attached slot={slot}",
                               f"dual_transport status=first_native_read generation={sequence + 1}",
                               f"ingress status=bind sequence={sequence} protocol={protocol} transport=0",
                               f"dual_transport status=first_raknet_write generation={sequence + 1}"])
            server.extend([f"ingress status=close sequence={sequence}", f"ingress status=close sequence={sequence-1}",
                           "dual_transport status=peer_retired slot=0", "dual_transport status=peer_retired slot=1"])
        server.extend(["ingress status=stop count=0", "Quit correctly"])
        probe = "\n".join(probe + passed + ["PASS"])
        server.insert(13, server.pop(11))
        server.insert(12, "dual_transport status=peer_draining slot=1")
        self.assertEqual(verify_pairs("\n".join(server), probe), 4)
        for old, new in (("sequence=3", "sequence=1"), ("generation=4", "generation=2")):
            with self.assertRaises(ValueError):
                verify_pairs("\n".join(server).replace(old, new), probe)
        for index, destination in ((14, 18), (8, 12)):
            moved = server.copy()
            moved.insert(destination, moved.pop(index))
            with self.assertRaises(ValueError):
                verify_pairs("\n".join(moved), probe)
