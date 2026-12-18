"""Shared evidence checks for settings-only RakNet lab runs."""

import re

PROTOCOLS = (685, 686, 712, 729, 748, 766, 776, 786, 800, 818, 819, 827,
             844, 859, 860, 898, 924, 944, 975, 1001, 2168, 2193, 2225)


def expect(events, pattern):
    match = re.fullmatch(pattern, next(events, ""))
    if not match:
        raise ValueError(f"missing or out-of-order event, expected {pattern}")
    return match


def verify_probe(probe, tests):
    lines = probe.rstrip().splitlines()
    if lines and re.fullmatch(r"ok\s+magicstar/managedraknet\s+\d+(?:\.\d+)?s", lines[-1]):
        lines.pop()
    if (not lines or lines[-1] != "PASS" or "FAIL" in probe or "(cached)" in probe or
            re.search(r"^\s*(?:panic:|fatal error:|exit status |signal:)", probe, re.MULTILINE)):
        raise ValueError("expected one successful, uncached Go test")
    go = (line.strip() for line in lines
          if re.search(r"===|---|NetworkSettings|^\s*(?:PASS|ok\s)", line))
    for name, protocols in tests:
        expect(go, rf"=== RUN\s+{name}")
        for protocol in protocols:
            expect(go, rf"\w+\.go:\d+: {protocol} NetworkSettings received; no Login sent")
    for name, _ in tests:
        expect(go, rf"--- PASS: {name} \(\d+(?:\.\d+)?s\)")
    expect(go, "PASS")
    if next(go, None) is not None:
        raise ValueError("unexpected additional Go test events")


def server_events(server):
    if "cleanup_pending" in server:
        raise ValueError("incomplete peer cleanup")
    if re.search(r"latest_login stage=(?:prepared|native_forward|native_enter|native_rejected)\b"
                 r"|Player (?:connected|Spawned)\b|world_encryption sequence=", server):
        raise ValueError("login or world traffic in a settings-only run")
    return (match[0] for match in re.finditer(
        r"dual_transport status=(?:peer_attached|peer_draining|peer_retired|first_native_read|first_raknet_write)\b[^\r\n]*"
        r"|ingress status=(?:bind|close|stop)\b[^\r\n]*|\bQuit correctly\b", server))


def exchanges(events, protocols):
    # The probes serialize exchanges. The two ID spaces have no shared identity field.
    sequences = set()
    generations = set()
    for protocol in protocols:
        slot = int(expect(events, r"dual_transport status=peer_attached slot=([01])")[1])
        generation = int(expect(events, r"dual_transport status=first_native_read generation=(\d+)")[1])
        sequence = int(expect(events, rf"ingress status=bind sequence=(\d+) protocol={protocol} transport=0")[1])
        if not 0 < generation < 2**64 or generation in generations:
            raise ValueError("invalid or repeated RakNet generation")
        if not 0 < sequence < 2**64 or sequence in sequences:
            raise ValueError("invalid or repeated ingress sequence")
        generations.add(generation)
        sequences.add(sequence)
        expect(events, f"dual_transport status=first_raknet_write generation={generation}")
        yield slot, sequence


def verify_shutdown(events):
    expect(events, "ingress status=stop count=0")
    expect(events, "Quit correctly")
    if next(events, None) is not None:
        raise ValueError("unexpected additional server events")
