"""Cross-check a dedicated TestLabPairs verbose transcript and its stopped BDS log."""

import argparse
from itertools import chain, product
from pathlib import Path
import re

if __package__:
    from .raknet_settings_log import PROTOCOLS, exchanges, expect, server_events, verify_probe, verify_shutdown
else:
    from raknet_settings_log import PROTOCOLS, exchanges, expect, server_events, verify_probe, verify_shutdown


def _pair_events(events, closing):
    # A closed peer can keep its slot into the next pair. Only peers that
    # already completed both exchanges are eligible for teardown.
    draining = set()
    for event in events:
        if match := re.fullmatch(r"dual_transport status=peer_(draining|retired) slot=([01])", event):
            action, slot = match[1], int(match[2])
            if slot not in closing:
                raise ValueError("inactive slot or lost overlap before both replies")
            if action == "draining":
                if slot in draining:
                    raise ValueError("duplicate peer drain")
                draining.add(slot)
            else:
                if closing[slot] is not None:
                    raise ValueError("peer retired before ingress close")
                draining.discard(slot)
                del closing[slot]
            continue
        if match := re.fullmatch(r"dual_transport status=peer_attached slot=([01])", event):
            if int(match[1]) in closing:
                raise ValueError("reused an occupied slot")
        if event.startswith("ingress status=stop") and closing:
            raise ValueError("incomplete peer retirement")
        yield event


def verify_pairs(server: str, probe: str) -> int:
    expected = list(product(PROTOCOLS, repeat=2))
    tests = [("TestLabPairs", ())]
    tests.extend((f"TestLabPairs/{a}_{b}", (a, b)) for a, b in expected)
    verify_probe(probe, tests)

    closing = {}
    events = _pair_events(server_events(server), closing)
    peers = exchanges(events, chain.from_iterable(expected))
    for _ in expected:
        left = next(peers)
        try:
            right = next(peers)
        except ValueError as error:
            raise ValueError(f"missing pair overlap: {error}") from error
        if left[0] == right[0]:
            raise ValueError("reused the first peer's occupied slot")
        closing.update((left, right))
        pending = {sequence: slot for slot, sequence in (left, right)}
        while pending:
            sequence = int(expect(events, r"ingress status=close sequence=(\d+)")[1])
            if sequence not in pending:
                raise ValueError("unmatched ingress close")
            closing[pending.pop(sequence)] = None
    verify_shutdown(events)
    return len(expected)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("server", type=Path)
    parser.add_argument("probe", type=Path)
    args = parser.parse_args()
    try:
        count = verify_pairs(args.server.read_text(encoding="utf-8", errors="replace"),
                             args.probe.read_text(encoding="utf-8"))
    except (OSError, ValueError) as error:
        parser.error(str(error))
    print(f"{count} ordered RakNet settings pairs verified (no login or gameplay)")
