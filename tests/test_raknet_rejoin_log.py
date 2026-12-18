import unittest
from unittest.mock import patch

from tools.check_raknet_rejoin_log import verify_rejoin, verify_retries


def transcripts():
    server, probe, passed = [], [], []
    cases = [("", 2225), ("/0/685", 685), ("/0/2225", 2225), ("/1/685", 685), ("/1/2225", 2225)]
    for index, (suffix, protocol) in enumerate(cases):
        name = f"TestLabRejoin{suffix}"
        probe.extend([f"=== RUN   {name}",
                      f"    rejoin_lab_test.go:24: {protocol} NetworkSettings received; no Login sent"])
        passed.append(f"    --- PASS: {name} (0.50s)")
        server.extend([f"dual_transport status=peer_attached slot={1 if index == 0 else 0}",
                       f"dual_transport status=first_native_read generation={100 + index}",
                       f"ingress status=bind sequence={10 + index} protocol={protocol} transport=0",
                       f"dual_transport status=first_raknet_write generation={100 + index}"])
        if index:
            server.extend([f"ingress status=close sequence={10 + index}",
                           "dual_transport status=peer_retired slot=0"])
    server.extend(["ingress status=close sequence=10", "dual_transport status=peer_retired slot=1",
                   "ingress status=stop count=0", "Quit correctly"])
    return "\n".join(server), "\n".join(probe + passed + ["PASS"])


SERVER, PROBE = transcripts()


@patch("tools.check_raknet_rejoin_log.PROTOCOLS", (685, 2225))
class RejoinEvidenceTests(unittest.TestCase):
    def test_complete(self):
        self.assertEqual(verify_rejoin(SERVER, PROBE), 4)
        self.assertEqual(verify_rejoin(SERVER, PROBE + "\nok  \tmagicstar/managedraknet\t2.123s\n"), 4)

    def test_same_endpoint_retries(self):
        lines = PROBE.splitlines()
        for protocol in (685, 2225):
            index = lines.index(f"=== RUN   TestLabRejoin/1/{protocol}") + 2
            lines.insert(index, f"    rejoin_lab_test.go:50: {protocol} repeated Reply2 on the same endpoint")
        logged = "\n".join(lines)
        self.assertEqual(verify_rejoin(SERVER, logged), 4)
        verify_retries(logged)
        for changed in (PROBE, logged.replace("685 repeated", "2225 repeated"),
                        logged.replace("same endpoint", "different endpoint"),
                        logged + "\n" + lines[index]):
            with self.subTest(probe=changed), self.assertRaises(ValueError):
                verify_retries(changed)

    def test_missing_or_duplicate_event(self):
        for transcript in (SERVER, PROBE):
            lines = transcript.splitlines()
            for index, line in enumerate(lines):
                for copies in (0, 2):
                    changed = "\n".join(lines[:index] + [line] * copies + lines[index+1:])
                    with self.subTest(event=line, copies=copies), self.assertRaises(ValueError):
                        if transcript is SERVER:
                            verify_rejoin(changed, PROBE)
                        else:
                            verify_rejoin(SERVER, changed)

    def test_probe_order_and_outcome(self):
        for changed in (PROBE.replace("/1/685", "/0/685"),
                        PROBE.replace("685 NetworkSettings", "2225 NetworkSettings", 1),
                        PROBE + "\nok  \tmagicstar/managedraknet\t(cached)",
                        PROBE + "\nok  \tother/package\t2.0s",
                        "FAIL\n" + PROBE, PROBE + "\n" + PROBE):
            with self.assertRaises(ValueError):
                verify_rejoin(SERVER, changed)

    def test_wrong_protocol_slot_or_id(self):
        for old, new in (("protocol=2225", "protocol=685"), ("protocol=685", "protocol=2225"),
                         ("transport=0", "transport=1"), ("slot=0", "slot=1"), ("slot=0", "slot=2"),
                         ("sequence=12", "sequence=11"), ("sequence=11", "sequence=0"),
                         ("generation=102", "generation=101"), ("generation=101", "generation=0"),
                         ("write generation=101", "write generation=102"),
                         ("count=0", "count=1")):
            with self.subTest(field=old), self.assertRaises(ValueError):
                verify_rejoin(SERVER.replace(old, new), PROBE)

    def test_early_anchor_close_or_retirement(self):
        # The anchor and the final return use the same protocol.
        for left, right in ((-6, -4), (-5, -3)):
            lines = SERVER.splitlines()
            lines[left], lines[right] = lines[right], lines[left]
            with self.assertRaises(ValueError):
                verify_rejoin("\n".join(lines), PROBE)

    def test_only_the_retiring_slot_may_drain(self):
        draining = SERVER.replace("dual_transport status=peer_retired", "dual_transport status=peer_draining slot=0\n"
                                  "dual_transport status=peer_retired", 1)
        self.assertEqual(verify_rejoin(draining, PROBE), 4)
        before = SERVER.replace("ingress status=close sequence=11",
                                "dual_transport status=peer_draining slot=0\ningress status=close sequence=11")
        self.assertEqual(verify_rejoin(before, PROBE), 4)
        with self.assertRaises(ValueError):
            verify_rejoin(before.replace("peer_draining slot=0", "peer_draining slot=0\n"
                                         "dual_transport status=peer_draining slot=0"), PROBE)
        with self.assertRaises(ValueError):
            verify_rejoin(draining.replace("peer_draining slot=0", "peer_draining slot=1"), PROBE)

    def test_unclean_or_repeated_run(self):
        for suffix in ("dual_transport status=cleanup_pending", "latest_login stage=prepared sequence=3",
                       "Player connected", "Player Spawned", "world_encryption sequence=1", SERVER):
            with self.assertRaises(ValueError):
                verify_rejoin(SERVER + "\n" + suffix, PROBE)
