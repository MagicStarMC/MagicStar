"""Verify file digests and summarize protocol evidence without publishing player identities."""
from __future__ import annotations

from collections import Counter
import csv
from datetime import datetime, timedelta
import hashlib
import json
from pathlib import Path
import re


def digest(path: Path) -> str:
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def checked(path: Path, checksum: str) -> str:
    if not re.fullmatch(r"[a-f0-9]{64}", checksum) or digest(path) != checksum:
        raise ValueError(f"content digest mismatch: {path}")
    return checksum


def read_json(path: Path) -> dict:
    return json.loads(path.read_bytes())


def replay_case(path: Path, host: int, client: int) -> dict:
    ledger = path / str(host) / str(client) / "packets.csv"
    with ledger.open(newline="") as stream:
        packets = list(csv.DictReader(stream))
    inputs = set()
    outputs = set()
    moves = {}
    errors = []
    for packet in packets:
        direction = packet["direction"]
        if direction not in {"up", "down"}:
            raise ValueError("unexpected packet direction")
        source = packet["source"]
        if not re.fullmatch(r"\d{3}-\d{2}\.bin", source):
            raise ValueError("invalid source name")
        if not re.fullmatch(r"[0-9a-f]{64}", packet["source_sha256"]):
            raise ValueError("missing packet source digest")
        action = packet["action"]
        if action not in {"match", "project", "prefix", "omit", "pass"}:
            errors.append(source + "-" + action)
        output = packet["output"]
        if direction == "up":
            inputs.add(int(source[:3]))
            if not re.fullmatch(r"[0-9a-f]{64}", packet["output_sha256"]):
                errors.append(source + "-no-output")
            moves[int(source[:3])] = action
        elif output:
            if not re.fullmatch(r"\d{3}-\d{2}\.bin", output):
                raise ValueError("invalid output name")
            checked(ledger.parent / output, packet["output_sha256"])
            outputs.add(int(output[:3]))
        elif action != "omit":
            errors.append(source + "-no-output")
    if not {30, 47, 144, 147}.issubset(inputs) or not {11, 49, 52, 58, 80, 145, 148}.issubset(outputs):
        errors.append("incomplete-core")
    if sum(row["output"].startswith("162-") for row in packets) != 1:
        errors.append("missing-or-duplicate-registry")
    if client == 712 and (ledger.parent / "148-01.bin").stat().st_size != 28:
        errors.append("712-stack-response-size")
    for packet_id in (30, 47, 147):
        if moves.get(packet_id) != "match":
            errors.append(f"{packet_id}-different")
    return {"status": "failed" if errors else "passed", "errors": errors, "ledger": digest(ledger),
            "actions": dict(Counter(packet["action"] for packet in packets)), "packets": len(packets)}


def pack_exchange(protocol: int, trace: list[dict]) -> bool:
    # The lab uses an empty vanilla offer. Only credit a single download
    # acknowledgement followed by a stack acknowledgement before StartGame.
    messages = [p for p in trace if int(p["id"]) in (6, 7, 8, 11)]
    if [(p["direction"], int(p["id"])) for p in messages] != [
            ("down", 6), ("up", 8), ("down", 7), ("up", 8), ("down", 11)]:
        return False
    expected = ((b"\x03\x00\x00", b"\x04\x00\x00") if protocol <= 1001
                else (b"\x02\x13downloadingfinished", b"\x03\x19resourcepackstackfinished"))
    return all(int(p["bytes"]) == len(raw) and p["sha256"] == hashlib.sha256(raw).hexdigest()
               for p, raw in zip(messages[1::2], expected))


def records(directory: Path, protocol: int, scenario: str) -> tuple[dict, str, list[dict]]:
    case = read_json(directory / "case.json")
    exit_record = read_json(directory / "exit.json")
    if (case["protocol"] != protocol or case["mode"] != scenario or case["server_offset"] < 0
            or exit_record["server_offset"] < case["server_offset"]
            or datetime.fromisoformat(case["started"]) > datetime.fromisoformat(exit_record["ended"])):
        raise ValueError(f"invalid case labels in {directory}")
    log = directory / "events.log"
    proof = {"case": directory.name, "probe": case["client"][f"{protocol}.exe"],
             "events": checked(log, exit_record["log_sha256"]), "code": exit_record["code"],
             "server_bytes": [case["server_offset"], exit_record["server_offset"]],
             "start": case["started"], "end": exit_record["ended"]}
    packets = []
    if checksum := exit_record["trace_sha256"]:
        path = directory / "wire/packets.csv"
        proof["trace"] = checked(path, checksum)
        with path.open(newline="") as stream:
            packets = list(csv.DictReader(stream))
        last = {}
        for packet in packets:
            direction, pid, index = packet["direction"], int(packet["id"]), int(packet["index"])
            if (direction not in {"up", "down"} or not 1 <= pid <= 1023 or pid in {1, 3, 4}
                    or index <= last.get((direction, pid), 0) or int(packet["bytes"]) < 0
                    or not re.fullmatch(r"[a-f0-9]{64}", packet["sha256"])):
                raise ValueError(f"invalid packet index in {directory}")
            last[direction, pid] = index
        proof["sampled_packets"] = len(packets)
        proof["network_settings"] = ("down", 143) in last and ("up", 193) in last
        proof["start_game"] = ("down", 11) in last
        proof["pack_exchange"] = pack_exchange(protocol, packets)
        if not proof["network_settings"] and ("down", 2) in last:
            row = next(p for p in packets if p["direction"] == "down" and p["id"] == "2")
            status = directory / "wire/down-002-01.bin"
            checked(status, row["sha256"])
            body = status.read_bytes()
            if len(body) != 4:
                raise ValueError("invalid PlayStatus length")
            proof["status_before_settings"] = int.from_bytes(body, "big", signed=True)
            proof["settings_request_only"] = (
                [(p["direction"], int(p["id"]), int(p["bytes"])) for p in packets]
                == [("up", 193, 4), ("down", 2, 4)]
                and packets[0]["sha256"] == hashlib.sha256(protocol.to_bytes(4, "big")).hexdigest())
        proof["disconnect_packet"] = ("down", 5) in last
        disconnect = directory / "wire/down-005-01.bin"
        if proof["disconnect_packet"] and disconnect.exists():
            row = next(p for p in packets if p["direction"] == "down" and p["id"] == "5")
            checked(disconnect, row["sha256"])
            reason = 0
            for i, octet in enumerate(disconnect.read_bytes()[:5]):
                reason |= (octet & 127) << (7 * i)
                if not octet & 128:
                    proof["disconnect_reason"] = (reason >> 1) ^ -(reason & 1)
                    break
        elif proof["disconnect_packet"]:
            # Long trials retain just the digest of #5. Only identify the
            # exact four-byte reply already captured in full on fast rejoin.
            row = next(p for p in packets if p["direction"] == "down" and p["id"] == "5")
            if row["bytes"] == "4" and row["sha256"] == hashlib.sha256(b"\x58\0\0\0").hexdigest():
                proof["disconnect_reason"] = 44
    events = log.read_text(encoding="utf-8", errors="replace")
    proof["spawn"] = bool(re.search(rf"^spawn {protocol} \d+$", events, re.M))
    if platform := re.search(r"^client_platform (\d+)$", events, re.M):
        proof["client_platform"] = int(platform[1])
    if re.search(r"^(?:shape |roster_decode_failed )", events, re.M):
        proof["player_list"] = player_list(events, packets)
    if failures := re.findall(r"decode packet \*packet\.(\w+)", events):
        proof["decode_failures"] = dict(Counter(failures))
    return proof, events, packets


def merchant_observations(events: str, inventory: str) -> dict:
    offers = re.findall(r"^merchant_offer (minecraft:\w+) (\d+) (minecraft:\w+) (\d+) (\d+)$", events, re.M)
    if len(offers) != 1:
        raise ValueError("need one selected merchant offer")
    payment, cost, product, quantity, uses = offers[0]
    if not (1 <= int(cost) <= 64 and 1 <= int(quantity) <= 64):
        raise ValueError("invalid single-stack offer")
    steps = [r"response -7 [1-9]\d*", "refused_without_payment", f"request_payment {payment} {cost}",
             rf"(?:slot|inventory) 6 {payment} {cost} [1-9]\d*", "response -9 0", "response -11 0",
             "trade_applied", rf"close_ack \d+", f"uses_verified {int(uses)+1}",
             r"close_ack \d+", "reopen_confirmed true true"]
    offset = 0
    for step in steps:
        match = re.compile("^" + step + "$", re.M).search(events, offset)
        if not match:
            raise ValueError(f"missing or out-of-order merchant event: {step}")
        offset = match.end()
    lines = events.splitlines()
    for ack in ("ack -9 12 6 0 0", "ack -11 47 4 0 0"):
        if lines.count(ack) != 1:
            raise ValueError("missing payment debit")
    if (len(re.findall(rf"^ack -11 12 7 {quantity} [1-9]\d*$", events, re.M)) != 1
            or "return_done" not in inventory.splitlines() or "inventory 6 air 0 0" not in inventory.splitlines()
            or not re.search(rf"^inventory 7 {product} {quantity} [1-9]\d*$", inventory, re.M)):
        raise ValueError("merchant output did not persist")
    return dict(payment=payment, cost=int(cost), product=product, count=int(quantity), uses=int(uses)+1)


def gameplay(events: str, inventory: str, packets: list[dict], emeralds: int = 4) -> dict:
    """Require independent observations for move, transaction, close, and persisted counts."""
    def present(name):
        return bool(re.search(rf"^{name}(?: |$)", events, re.M))

    ids = {(p["direction"], int(p["id"])) for p in packets}
    replies = {int(req): int(code) for req, code in re.findall(r"^response (-?\d+) (\d+)$", events, re.M)}
    counts = {(int(req), int(container), int(slot)): int(amount)
              for req, container, slot, amount in re.findall(r"^ack (-?\d+) (\d+) (\d+) (\d+) ", events, re.M)}
    items = {int(slot): (name, int(count)) for slot, name, count in
             re.findall(r"^inventory (\d+) (\S+) (\d+) -?\d+$", inventory, re.M)}
    spawns = bool(present("spawn") and ("down", 11) in ids)
    offers = [tuple(map(int, row)) for row in re.findall(r"^offer (\d+) (\d+) (\d+) (\d+) (\d+)$", events, re.M)]
    uses = any(other[0] != initial[0] and other[2:4] == initial[2:4] and other[4] == initial[4] + 1
               for initial in offers[:1] for other in offers[1:])
    reopened = (present("reopen_confirmed") and len(set(re.findall(r"^close_ack (\d+)$", events, re.M))) >= 2
                and ("up", 47) in ids and ("down", 47) in ids)
    moved = (replies.get(-3) == replies.get(-5) == 0 and present("leather_returned")
             and counts.get((-3, 12, 5)) == 5 and counts.get((-3, 59, 0)) == 1
             and counts.get((-5, 12, 5)) == 6 and ("up", 147) in ids and ("down", 148) in ids)
    reconnect = bool(re.search(r"^spawn ", inventory, re.M) and re.search(r"^return_done$", inventory, re.M))
    leather = reconnect and items.get(5) == ("minecraft:leather", 6)
    traded = present("trade_applied") and replies.get(-9) == replies.get(-11) == 0
    paid = bool(offers and reconnect and items.get(6) == ("minecraft:emerald", emeralds - offers[0][2])
                and items.get(7) == ("minecraft:bread", offers[0][3]))
    rejected = present("refused_without_payment") and replies.get(-7, 0) != 0
    crafted = (present("craft_applied") and replies.get(-13) == replies.get(-15) == 0 and reconnect
               and items.get(2) == ("minecraft:gold_ingot", 1) and items.get(3) == ("minecraft:gold_nugget", 9))
    return {
        "spawn": spawns, "input": ("up", 144) in ids, "level_chunk": ("down", 58) in ids,
        "section": (("up", 175) in ids and ("down", 174) in ids
                    and bool(re.search(r"^section \[[^]]+\] 1$", events, re.M))),
        "entity_trade_window": ("down", 13) in ids and ("up", 30) in ids and ("down", 80) in ids,
        "leather_move": moved, "close_reopen": reopened, "reconnect": reconnect,
        "leather_persisted": leather, "trade_refused": rejected, "trade_ack": traded,
        "trade_uses": uses, "trade_persisted": paid, "craft_persisted": crafted,
        "responses": {str(k): v for k, v in sorted(replies.items())},
        "offer": offers[0][2:] if offers else None
    }


def player_list(events: str, packets: list[dict]) -> dict:
    shapes = [tuple(map(int, row)) for row in re.findall(r"^shape (\d+) (\d+) (\d+)$", events, re.M)]
    sizes = [int(p["bytes"]) for p in packets
             if p["direction"] == "down" and int(p["id"]) == 63 and int(p["index"]) <= 16]
    failed = list(map(int, re.findall(r"^roster_decode_failed (\d+)$", events, re.M)))
    valid = (bool(sizes) and not failed and sizes == [size for size, _, _ in shapes]
             and all(left == 0 for _, _, left in shapes) and any(count for _, count, _ in shapes))
    return {"complete": valid, "sizes": sizes, "entries": [count for _, count, _ in shapes],
            "remaining": [left for _, _, left in shapes], "decode_failures": failed}


def decode_error(events: str) -> bool:
    return bool(re.search(r"remaining bytes|unread bytes|decode packet|decode error|error decoding|invalid packet|"
                          r"unknown packet id|panic:|unexpected EOF|error reading packet|roster_decode_failed", events, flags=re.I))


def leather_response_712(events: str) -> bytes:
    # Only the stock fixture is exactly 28 bytes. BDS can assign larger stack
    # IDs later in a world, so check both four-byte fields and the full layout.
    observed = re.findall(r"^ack -3 (\d+) (\d+) (\d+) (-?\d+)$", events, re.M)
    entries = [tuple(map(int, row)) for row in observed]
    if sorted(row[:3] for row in entries) != [(12, 5, 5), (59, 0, 1)]:
        return b""
    body = bytearray((1, 0, 5, 2))
    for container, slot, count, stack in entries:
        body.extend((container, 0, 0, 0, 0, 1, slot, slot, count))
        if not 0 < stack <= 2**31 - 1:
            return b""
        value = stack << 1
        while value >= 128:
            body.append((value & 127) | 128)
            value >>= 7
        body.extend((value, 0, 0))
    return bytes(body)


def live_case(root: Path, label: str, protocol: int, scenario: str = "play", emeralds: int = 4, *,
              return_label: str | None = None) -> dict:
    play = root / f"{label}-p{protocol}-{scenario}"
    again = root / f"{return_label or label}-p{protocol}-return"
    if not (play / "exit.json").is_file():
        return {"status": "not-run"}
    first, events, packets = records(play, protocol, scenario)
    second, inventory = None, ""
    if (again / "exit.json").is_file():
        second, inventory, _ = records(again, protocol, "return")
        if first["probe"] != second["probe"]:
            raise ValueError("client changed between gameplay and reconnect")
    metrics = gameplay(events, inventory, packets, emeralds)
    if scenario == "pair":
        times = [int(t) for t in re.findall(r"^response_ns -?\d+ (\d+)$", events, re.M)]
        metrics["peer"] = bool(re.search(r"^peer \d+$", events, re.M))
        metrics["complete_player_list"] = first.get("player_list", {}).get("complete", False)
        if protocol == 712:
            metrics["legacy_windows"] = first.get("client_platform") == 7
        metrics["request_interval_ns"] = [min(times), max(times)] if times else []
        metrics["initial_emeralds"] = emeralds
    checks = [name for name, value in metrics.items() if isinstance(value, bool) and not value]
    if second and datetime.fromisoformat(first["end"]) > datetime.fromisoformat(second["start"]):
        checks.append("overlapping-reconnect")
    if not all(p and p.get("network_settings") and p.get("start_game") for p in (first, second)):
        checks.append("protocol-admission")
    replies = [int(p["bytes"]) for p in packets if p["id"] == "148" and p["direction"] == "down"]
    metrics["first_response_bytes"] = replies[0] if replies else None
    if protocol == 712:
        path = play / "wire/down-148-01.bin"
        expected = leather_response_712(events)
        first_response = next((p for p in packets if p["direction"] == "down" and p["id"] == "148"), None)
        if not expected or not first_response or not path.exists() or expected != path.read_bytes():
            checks.append("712-response-layout")
        else:
            metrics["first_response_sha256"] = checked(path, first_response["sha256"])
    if first["code"] or (second and second["code"]):
        checks.append("probe-exit")
    if decode_error(events + "\n" + inventory):
        checks.append("decoder-diagnostics")
    if any(p and "player_list" in p and not p["player_list"]["complete"] for p in (first, second)):
        checks.append("player-list-decode")
    return {"status": "passed" if not checks else "failed", "missing_or_failed": checks, "observations": metrics,
            "play": first, "return": second}


def ordered(events: str, expected: list[str]) -> bool:
    lines = iter(events.splitlines())
    return all(event in lines for event in expected)


def world_observations(events: str, server: str, packets: list[dict], client: int) -> dict:
    count = Counter((p["direction"], int(p["id"])) for p in packets)
    changes = [int(n) for n in re.findall(r"^(?:block|break)_change (\d+)$", events, re.M)]
    # Archived probes watched only #21. For new probes require each reported
    # state change to agree with the primary updates found in the packet trace.
    updates = count["down", 21]
    if re.search(r"^world_update\b", events, re.M):
        observed = re.findall(r"^world_update (21|172) (\d+)$", events, re.M)
        kinds = Counter(int(pid) for pid, _ in observed)
        valid = (len(observed) == len(re.findall(r"^world_update\b", events, re.M)) and
                 [int(state) for _, state in observed] == changes and
                 all(count["down", pid] >= n for pid, n in kinds.items()))
        updates = len(observed) if valid else 0
    tested = server.count("Successfully found the block at 2,-59,0.")
    lengths = sorted({int(p["bytes"]) for p in packets if p["direction"] == "down" and p["id"] == "161"})
    dimensions = ["dimension 1", "dimension_ack 1", "terrain 1", "dimension 0", "dimension_ack 0",
                  "terrain 0", "world_done"]
    return {
        "spawn": bool(count["down", 11] and re.search(rf"^spawn {client} ", events, re.M)),
        "place": bool(count["up", 30] and updates and tested >= 1 and "placed_observed" in events),
        "break": bool(count["up", 144] and updates >= 2 and tested == 2
                      and len(changes) == 2 and changes[0] != changes[1] and ordered(events, [
                          f"block_change {changes[0]}", "placed_observed", f"break_change {changes[1]}", "broken_observed"])),
        "dimensions": bool(count["down", 61] >= 2 and count["up", 36] >= 2 and ordered(events, dimensions)),
        "loading": count["up", 312] >= 4 if client >= 712 else count["up", 312] == 0,
        "terrain": bool(count["down", 174] >= 3 and count["up", 175] >= 3
                        and re.search(r"^nether_column [1-9]\d*$", events, re.M)
                        and ordered(events, ["terrain 1", "terrain 0"])),
        "clean_decode": not decode_error(events), "correction_bytes": lengths, "block_checks": tested,
        "score_messages": count["down", 108], "hud_messages": count["down", 308],
    }


def world_case(root: Path, label: str, protocol: int) -> dict:
    path = root / f"{label}-p{protocol}-world"
    if not (path / "exit.json").is_file():
        return {"status": "not-run"}
    proof, events, packets = records(path, protocol, "world")
    begin, end = proof["server_bytes"]
    with (root / "server.log").open("rb") as stream:
        stream.seek(begin)
        section = stream.read(end - begin)
    if len(section) != end - begin:
        raise ValueError("truncated server log")
    metrics = world_observations(events, section.decode("utf-8", "replace"), packets, protocol)
    if "player_list" in proof:
        metrics["complete_player_list"] = proof["player_list"]["complete"]
    checks = [k for k, v in metrics.items() if isinstance(v, bool) and not v]
    if proof["code"]:
        checks.append("probe-exit")
    return {"status": "failed" if checks else "passed", "missing_or_failed": checks, "observations": metrics,
            "world": proof}


PAIR_BALANCES = (4, 9)


def paired_case(root: Path, label: str, clients: tuple[int, int]) -> dict:
    trades = [live_case(root, label, c, "pair", amount) for c, amount in zip(clients, PAIR_BALANCES, strict=True)]
    return paired_summary(trades, list(clients))


def paired_summary(trades: list[dict], clients: list[int]) -> dict:
    if len(trades) != 2 or len(clients) != 2 or clients[0] == clients[1]:
        raise ValueError("require two different clients")
    if any(t["status"] != "passed" for t in trades):
        return {"status": "failed", "clients": trades, "protocols": clients}
    intervals = []
    for index, trade in enumerate(trades):
        metrics = trade["observations"]
        first, second = trade["play"], trade["return"]
        if (trade["missing_or_failed"] or not second or first["probe"] != second["probe"]
                or first["code"] or second["code"] or not first["spawn"] or not second["spawn"]
                or datetime.fromisoformat(first["end"]) > datetime.fromisoformat(second["start"])
                or metrics["initial_emeralds"] != PAIR_BALANCES[index]
                or not all(metrics[k] for k in ("peer", "complete_player_list", "trade_uses",
                                                "trade_persisted", "craft_persisted", "leather_persisted"))
                or any(v is False for v in metrics.values())):
            raise ValueError("invalid paired transaction evidence")
        interval = metrics["request_interval_ns"]
        if interval and not (len(interval) == 2 and datetime.fromisoformat(first["start"]).timestamp()
                             <= interval[0] / 1e9 <= interval[1] / 1e9 <= datetime.fromisoformat(first["end"]).timestamp()):
            raise ValueError("paired requests outside the recorded session")
        intervals.append(interval)
    concurrent = all(intervals) and max(i[0] for i in intervals) < min(i[1] for i in intervals)
    reverse = (datetime.fromisoformat(trades[1]["return"]["end"]) <
               datetime.fromisoformat(trades[0]["return"]["start"]))
    return {"status": "passed" if concurrent and reverse else "failed", "clients": trades, "protocols": clients,
            "concurrent_requests": concurrent, "reverse_reconnect": reverse}


def soak_client(path: Path, protocol: int, held: str, peer_item: str) -> dict:
    proof, log, trace = records(path, protocol, "soak")
    packets = Counter((row["direction"], int(row["id"])) for row in trace)
    spawn = re.search(rf"^spawn {protocol} (\d+)$", log, re.M)
    end = re.search(r"^soak_done (\d+)$", log, re.M)
    heartbeats = [int(t) for t in re.findall(r"^heartbeat (\d+) \d+$", log, re.M)]
    peer = re.search(r"^peer (\d+)$", log, re.M)
    actor = peer[1] if peer else "-"
    equipment = re.findall(rf"^equipment {actor} (\S+) \d+$", log, re.M)
    steps = [int(n) for n in re.findall(rf"^peer_move {actor} (\d+) \d+$", log, re.M)]
    drops = set(re.findall(r"^drop \d+ (\S+) 1$", log, re.M))
    targets = re.findall(r"^held (\S+) \d+$", log, re.M)
    duration = (int(end[1]) - int(spawn[1])) / 1000 if end and spawn else 0
    checks = {
        "spawn": bool(spawn and packets["down", 11]),
        "movement": bool(peer and steps and packets["down", 12] and packets["up", 144] and
                         any(packets["down", p] for p in (18, 19, 111))),
        "drops": {held, peer_item}.issubset(drops) and packets["down", 15] >= 2,
        "own_drop_ack": bool(packets["up", 147] and packets["down", 148] and
                             re.search(r"^response -101 0$", log, re.M)),
        "equipment": bool(peer_item in equipment and packets["down", 31]),
        "changed_held": targets.count(held) >= 2,
        "heartbeat": bool(heartbeats and heartbeats == list(range(600, heartbeats[-1] + 1, 600))
                          and len(heartbeats) >= int(duration / 32)),
        "completed": bool(end and not proof["code"] and not decode_error(log)),
    }
    if "player_list" in proof:
        checks["complete_player_list"] = proof["player_list"]["complete"]
    return {"proof": proof, "checks": checks, "protocol": protocol, "seconds": round(duration, 3),
            "spawn_ms": int(spawn[1]) if spawn else None, "end_ms": int(end[1]) if end else None,
            "heartbeats": len(heartbeats), "peer_movements_at_least": max(steps, default=0),
            "equipment_updates": len(equipment), "own_held_updates": targets.count(held)}


def server_clock(root: Path, label: str) -> dict:
    path = root / f"{label}-clock.jsonl"
    clock = [json.loads(line) for line in path.read_bytes().splitlines()]
    if len(clock) < 2:
        raise ValueError("need at least two clock samples")
    log = (root / "server.log").read_bytes()
    points, populations = [], []
    for index, item in enumerate(clock):
        start = item["offset"]
        end = clock[index + 1]["offset"] if index + 1 < len(clock) else len(log)
        if not 0 <= start < end <= len(log) or (index and clock[index - 1]["time_ns"] >= item["time_ns"]):
            raise ValueError("unordered BDS clock samples")
        segment = log[start:end]
        tick = re.search(rb"Gametime is (\d+)", segment)
        population = re.search(rb"There are (\d+)/\d+ players online", segment)
        if tick:
            points.append((item["time_ns"], int(tick[1])))
        if population and index != len(clock) - 1:
            populations.append(int(population[1]))
    if len(points) != len(clock):
        return {"status": "unavailable", "clock": digest(path), "samples": len(points)}
    elapsed_ns = points[-1][0] - points[0][0]
    seconds = elapsed_ns / 1_000_000_000
    ticks = points[-1][1] - points[0][1]
    windows = [(t2-t1) / ((b-a) * 1e-9) for (a, t1), (b, t2) in zip(points, points[1:]) if b-a >= 25e9]
    # A short third login can fall entirely between two list commands.
    joins = log[clock[0]["offset"]:clock[-1]["offset"]].count(b"Player connected:")
    return {"status": "observed", "clock": digest(path), "samples": len(points), "ticks": ticks,
            "extra_logins": joins, "observed_populations": sorted(set(populations)),
            "two_players": not joins and len(populations) == len(clock) - 1 and set(populations) == {2},
            "elapsed_ns": elapsed_ns, "elapsed": round(seconds, 3), "tps_mean": round(ticks / seconds, 3),
            "min_tps_window": round(min(windows), 3) if windows else None}


MIN_OVERLAP_SECONDS = 5 * 60


def soak_case(root: Path, label: str, clients: tuple[int, int]) -> dict:
    if len(set(clients)) != 2:
        raise ValueError("require two client protocols")
    items = ("minecraft:leather", "minecraft:emerald")
    observations = [soak_client(root / f"{label}-p{v}-soak", v, items[i], items[1-i]) for i, v in enumerate(clients)]
    return soak_summary(observations, server_clock(root, label))


def soak_summary(observations: list[dict], clock: dict) -> dict:
    if len(observations) != 2 or observations[0]["protocol"] == observations[1]["protocol"]:
        raise ValueError("expected two different client protocols")
    overlap = timedelta()
    if all(o["end_ms"] and o["spawn_ms"] is not None for o in observations):
        starts = [datetime.fromisoformat(o["proof"]["start"]) for o in observations]
        first = max(t + timedelta(milliseconds=o["spawn_ms"]) for t, o in zip(starts, observations))
        last = min(t + timedelta(milliseconds=o["end_ms"]) for t, o in zip(starts, observations))
        overlap = max(timedelta(), last - first)
    # Round for display only. Rounding an interval just short of five minutes
    # must not turn it into a passing run on either clock.
    passed = (overlap >= timedelta(seconds=MIN_OVERLAP_SECONDS) and clock.get("two_players")
              and clock.get("elapsed_ns", 0) >= MIN_OVERLAP_SECONDS * 1_000_000_000
              and all(o["checks"] and all(o["checks"].values()) for o in observations))
    return {"status": "passed" if passed else "failed", "clients": observations, "clock": clock,
            "minimum_overlap_seconds": MIN_OVERLAP_SECONDS,
            "estimated_overlap_seconds": round(overlap.total_seconds(), 3)}
