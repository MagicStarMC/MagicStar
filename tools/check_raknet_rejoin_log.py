"""Cross-check a dedicated TestLabRejoin verbose transcript and its stopped BDS log."""

import argparse
from pathlib import Path
import re

if __package__:
    from .raknet_settings_log import PROTOCOLS, exchanges, server_events, verify_probe, verify_shutdown
else:
    from raknet_settings_log import PROTOCOLS, exchanges, server_events, verify_probe, verify_shutdown


def verify_retries(probe: str) -> None:
    expected = [("TestLabRejoin", None)]
    expected.extend((f"TestLabRejoin/0/{p}", None) for p in PROTOCOLS)
    for p in PROTOCOLS:
        expected.extend([(f"TestLabRejoin/1/{p}", None), (None, str(p))])
    observed = []
    for line in probe.splitlines():
        if "=== RUN" in line:
            observed.append((line.split()[-1], None))
        elif "Reply2" in line:
            match = re.fullmatch(r"\s*\w+\.go:\d+: (\d+) repeated Reply2 on the same endpoint", line)
            if not match:
                raise ValueError("malformed retry evidence")
            observed.append((None, match[1]))
    if observed != expected:
        raise ValueError("expected one same-endpoint Reply2 retry per second-round protocol")


def verify_rejoin(server: str, probe: str) -> int:
    cases = [(f"TestLabRejoin/{round_index}/{p}", (p,))
             for round_index in range(2) for p in PROTOCOLS]
    tests = [("TestLabRejoin", (2225,)), *cases]
    verify_probe(probe, tests)
    events = server_events(server)
    peers = exchanges(events, (protocol for _, (protocol,) in tests))

    def retire(slot, sequence):
        # Native teardown may close synchronously, or retain this slot for
        # another network tick. The anchor must not start draining early.
        draining = f"dual_transport status=peer_draining slot={slot}"
        first = next(events, "")
        closed = next(events, "") if first == draining else first
        if closed != f"ingress status=close sequence={sequence}":
            raise ValueError("unexpected close or drain during rejoin")
        retired = next(events, "")
        if first != draining and retired == draining:
            retired = next(events, "")
        if retired != f"dual_transport status=peer_retired slot={slot}":
            raise ValueError("wrong slot retired during rejoin")

    anchor_slot, anchor_sequence = next(peers)
    for slot, sequence in peers:
        if slot == anchor_slot:
            raise ValueError("reused the occupied anchor slot")
        retire(slot, sequence)
    retire(anchor_slot, anchor_sequence)
    verify_shutdown(events)
    return len(cases)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("server", type=Path)
    parser.add_argument("probe", type=Path)
    parser.add_argument("--require-retries", action="store_true", help="verify second-round same-endpoint loss recovery")
    args = parser.parse_args()
    try:
        probe = args.probe.read_text(encoding="utf-8")
        count = verify_rejoin(args.server.read_text(encoding="utf-8", errors="replace"), probe)
        if args.require_retries:
            verify_retries(probe)
    except (OSError, ValueError) as error:
        parser.error(str(error))
    print(f"{count} RakNet settings rejoins verified (no login or gameplay)")
    if args.require_retries:
        print(f"{len(PROTOCOLS)} same-endpoint Reply2 retries verified")
