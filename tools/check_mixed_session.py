"""Check a staged two-account rehearsal on one isolated, online-mode BDS 2225 run.

Enable inventory observation. Let the first client spawn and move one stack in
its inventory. Join the other protocol, wait for both spawns, and issue "list"
from the console. Disconnect the first client, let the remaining client move
one stack, disconnect it, and stop the server normally. Either protocol may go
first. Supply the run directory containing live.log and server-receipt.json.
Additional joins/reconnects require a fresh rehearsal. The evidence covers
concurrent server-side spawns only, not rendering, mixed delivery or load.
For a native level tick sample, request capture after the 2/2 list and keep
both clients in the world until level-tick.mcstats appears. Verify with --tick.
For --block X Y Z, make a controlled block change after the 2/2 list reply
and before either client leaves. This check reports submissions to both
protocols independently of --tick and provides no client rendering evidence.
Use --dual-transport for the separate two-slot mixed_players rehearsal.
It requires a same-level sample and distinct native transports, not inventory exchanges.
"""

import argparse
from hashlib import sha256
import json
from pathlib import Path
import re
import sys

import native_tick_capture as ticks


class Unverified(ValueError):
    pass


def require(condition, reason):
    if not condition:
        raise Unverified(reason)


PREFIX = re.compile(r"\d{2}:\d{2}:\d{2}\.\d{3} IFO \[(Server|MagicStar)\] (.*)")
SEQ = r"([1-9][0-9]*)"
PROTOCOL = r"([0-9]+)"
LANE_PROTOCOLS = {
    "0": {"685", "686", "712", "729", "748", "766", "776", "786", "800", "818", "819",
          "827", "844", "859", "860", "898", "924", "944", "975", "1001", "2168", "2193", "2225"},
    "3": {"2225", "2259"},
}
XUID = r"([1-9][0-9]{0,19})"
PFID = r"([a-fA-F0-9]{1,16})"
REQUEST_ID = r"(-[1-9][0-9]*)"
SESSION = r"([0-9a-fA-F]{8}(?:-[0-9a-fA-F]{4}){3}-[0-9a-fA-F]{12})"

# A recognized lifecycle prefix with a changed payload must invalidate the
# transcript. Skipping it could silently omit a disconnect or a third player.
NATIVE = (
    ("Session ID: ", SESSION, "session"),
    ("Contents of server.properties: ", r"(.+)", "properties"),
    ("Server started in ", r".*", "ready"),
    ("Player connected:", rf" .+, xuid: {XUID}", "connect"),
    ("Player Spawned:", rf" .+ xuid: {XUID}, pfid: {PFID}", "spawn"),
    ("Player disconnected:", rf" .+, xuid: {XUID}, pfid: {PFID}", "leave"),
    ("There are ", r"([0-9]+)/([1-9][0-9]*) players online:", "list"),
    ("Stopping server", r"\.\.\.", "stop"),
)
PLUGIN = (
    ("MagicStar world_encryption ", rf"sequence={SEQ} protocol={PROTOCOL} transport=([03]) "
     r"bedrock=(active|inactive|absent)", "encryption"),
    ("MagicStar ingress status=bind ", rf"sequence={SEQ} protocol={PROTOCOL} transport=([03])", "bind"),
    ("MagicStar mixed_players ", rf"tick={SEQ} raknet_sequence={SEQ} raknet_protocol={PROTOCOL} "
     rf"nethernet_sequence={SEQ} nethernet_protocol={PROTOCOL}", "pair"),
    ("MagicStar same_transport_players ", rf"tick={SEQ} transport=([03]) first_sequence={SEQ} "
     rf"first_protocol={PROTOCOL} second_sequence={SEQ} second_protocol={PROTOCOL}", "same_pair"),
    ("MagicStar ingress status=close ", rf"sequence={SEQ}", "close"),
    ("MagicStar latest_login stage=native_forward ",
     rf"sequence={SEQ} protocol={PROTOCOL} native_protocol=2225", "handoff"),
)
INVENTORY = "MagicStar inventory_observation stage="
REQUEST = re.compile(rf"request_forwarded protocol={PROTOCOL} sequence={SEQ} packet_id=147 "
                     rf"request_id={REQUEST_ID} index=0 count=1")
RESPONSE = re.compile(rf"response_submitted protocol={PROTOCOL} sequence={SEQ} "
                      rf"request_id={REQUEST_ID} status=0 index=0 count=1")
BLOCK_OBSERVATION_ENV = "MAGICSTAR_MIXED_BLOCK_OBSERVATION"
BLOCK_PREFIX = "MagicStar mixed_block"
BLOCK_COORDINATES = range(-(2**31), 2**31)
BLOCK_COORDINATE_FIELD = r"(-?[0-9]{1,10})"
UINT32_FIELD = r"([0-9]{1,10})"
UINT64_FIELD = r"([0-9]{1,20})"
BLOCK_SUBMISSION = re.compile(
    rf"{BLOCK_PREFIX} stage=submitted broadcast_id=([0-9]{{1,3}}) packet_id=21 "
    rf"x={BLOCK_COORDINATE_FIELD} y={BLOCK_COORDINATE_FIELD} z={BLOCK_COORDINATE_FIELD} "
    rf"flags={UINT32_FIELD} layer={UINT32_FIELD} "
    rf"sequence2168={UINT64_FIELD} runtime2168={UINT32_FIELD} "
    rf"sequence2193={UINT64_FIELD} runtime2193={UINT32_FIELD}"
)


def events(lines):
    for line_number, line in enumerate(lines, 1):
        line = line.rstrip("\r\n")
        if line == "Quit correctly":
            yield line_number, "quit", ()
            continue
        entry = PREFIX.fullmatch(line)
        if not entry:
            continue
        logger, message = entry.groups()
        if logger == "MagicStar" and message.startswith(INVENTORY):
            body = message[len(INVENTORY):]
            for pattern, kind in ((REQUEST, "request"), (RESPONSE, "response")):
                hit = pattern.fullmatch(body)
                if hit:
                    yield line_number, kind, hit.groups()
            continue
        for prefix, pattern, kind in NATIVE if logger == "Server" else PLUGIN:
            if message.startswith(prefix):
                hit = re.fullmatch(pattern, message[len(prefix):])
                require(hit, "unrecognized_" + kind)
                yield line_number, kind, hit.groups()
                break


def two_player_run(records, receipt):
    require(isinstance(receipt, dict), "invalid_receipt")
    require(not ({"error", "finalVerificationError"} & receipt.keys()) and
            all(receipt.get(field) is True for field in (
        "success", "onlineMode", "ready", "normalStopLogged", "baseFilesRestored", "portsReleased",
        "otherEndpointsEqual",
    )) and type(receipt.get("exitCode")) is int and receipt["exitCode"] == 0,
            "isolated_online_run_not_confirmed")
    require(type(receipt.get("maxPlayers")) is int and receipt["maxPlayers"] >= 2 and
            type(receipt.get("allowlistEntries")) is int and receipt["allowlistEntries"] >= 2,
            "fixture_does_not_admit_two_accounts")
    timeline = [(n, kind, values) for n, kind, values in records
                if kind not in {"request", "response", "list", "close", "pair", "same_pair", "encryption"}]
    bindings = [values for _, kind, values in timeline if kind == "bind"]
    require(len(bindings) == 2 and bindings[0][0] != bindings[1][0] and
            all(int(seq) < 2**64 for seq, _, _ in bindings), "wrong_or_reused_binding")
    expected = ["session", "properties", "ready"]
    clients = []
    for _, protocol, _ in bindings:
        start = len(expected)
        expected.append("bind")
        if protocol != "2225":
            expected.append("handoff")
        expected.extend(("connect", "spawn"))
        clients.append(timeline[start:len(expected)])
    expected.extend(("leave", "leave", "stop", "quit"))
    require([kind for _, kind, _ in timeline] == expected, "incomplete_or_ambiguous_lifecycle")
    props = json.loads(timeline[1][2][0])
    ports = receipt.get("ports")
    require(isinstance(props, dict) and isinstance(receipt.get("run"), str) and
            props.get("level-name") == "live-" + Path(receipt["run"]).name and
            isinstance(ports, list) and len(ports) == 2 and
            [props.get("server-port"), props.get("server-portv6")] == [str(p) for p in ports] and
            props.get("online-mode") == "true" and
            props.get("allow-list") == "true" and props.get("transport") in ("raknet", "nethernet") and
            props.get("max-players") == str(receipt["maxPlayers"]), "native_settings_mismatch")
    first, second = clients
    # Match departures by native identity. Either player may leave first in
    # transport rehearsals, while inventory windows require a specific order.
    departures = {values[0]: (n, kind, values) for n, kind, values in timeline[-4:-2]}
    leaves = []
    seq_protocol = [(seq, protocol) for seq, protocol, _ in bindings]
    accounts = []
    for client in clients:
        bind, *handoffs, connect, spawn = client
        if handoffs:
            require(bind[2][:2] == handoffs[0][2], "handoff_mismatch")
        xuid, pfid = spawn[2]
        require(xuid in departures, "native_identity_mismatch")
        leave = departures[xuid]
        leaves.append(leave)
        account = int(xuid), int(pfid, 16)
        require(account[0] < 2**64 and account[1] != 0 and connect[2] == (xuid,) and
                leave[2][0] == xuid and int(leave[2][1], 16) == account[1], "native_identity_mismatch")
        accounts.append(account)
    require(all(a != b for a, b in zip(*accounts)), "same_native_identity")
    handoffs = receipt.get("nativeLoginHandoffs")
    require(all(type(receipt.get(field)) is int and receipt[field] == 2
                for field in ("nativeConnections", "nativeSpawns", "nativeDisconnects")) and
            isinstance(handoffs, list) and
            all(isinstance(h, dict) and type(h.get("sequence")) is int and type(h.get("protocol")) is int
                for h in handoffs) and handoffs ==
            [{"sequence": int(seq), "protocol": int(protocol)} for seq, protocol in seq_protocol
             if protocol != "2225"],
            "receipt_lifecycle_mismatch")
    closes = {}
    for n, kind, values in records:
        if kind == "close":
            seq, = values
            require(seq in {s for s, _ in seq_protocol} and seq not in closes, "unexpected_close")
            closes[seq] = n

    return props, bindings, first, second, leaves, closes


def verify_transport_pair(lines, receipt, sample_kind):
    records = list(events(lines))
    props, bindings, first, second, leaves, closes = two_player_run(records, receipt)
    require(props["max-players"] == "2" and receipt["allowlistEntries"] == 2, "expected_two_slots")
    lanes = {lane: (seq, protocol) for seq, protocol, lane in bindings}
    require(all(p in LANE_PROTOCOLS[lane] for _, p, lane in bindings), "unexpected_transport_protocol")
    if sample_kind == "pair":
        require(lanes.keys() == {"0", "3"}, "expected_distinct_transports")
        rak, nether = lanes["0"], lanes["3"]
        expected = rak + nether
        detail = {"raknet": int(rak[1]), "nethernet": int(nether[1])}
    else:
        require(len(lanes) == 1, "expected_same_transport")
        left, right = sorted(bindings, key=lambda row: int(row[0]))
        expected = (left[2],) + left[:2] + right[:2]
        detail = {"transport": int(left[2]), "protocols": [int(left[1]), int(right[1])]}
    start, end = second[-1][0], min([leaves[0][0], leaves[1][0], *closes.values()])
    last_tick = snapshot = sample = 0
    encryption = {}
    for n, kind, values in records:
        if kind == "encryption":
            identity, state = values[:3], values[3]
            require(identity in bindings and identity not in encryption, "unexpected_encryption_binding")
            client = (first, second)[bindings.index(identity)]
            require(client[-2][0] < n < min(client[-1][0], closes.get(identity[0], n + 1)),
                    "stale_encryption_observation")
            encryption[identity] = state
        if kind in {"pair", "same_pair"}:
            tick = int(values[0])
            require(kind == sample_kind and start < n < end and values[1:] == expected and
                    last_tick < tick < 2**64 and tick % 20 == 0, "stale_or_ambiguous_pair")
            last_tick, sample = tick, n
        if kind == "list" and start < n < end and values == ("2", "2"):
            snapshot = n
    require(snapshot and sample, "missing_concurrent_transport_observation")
    detail["bedrock_encryption_in_join_order"] = [encryption.get(row, "unobserved") for row in bindings]
    return {"status": "verified", "scope": "same_level_initialized_transport_pair",
            **detail,
            "two_online_log_line": snapshot, "pair_log_line": sample}


def authenticated_window(lines, receipt):
    records = list(events(lines))
    props, bindings, first, second, leaves, closes = two_player_run(records, receipt)
    require(leaves[0][0] < leaves[1][0], "unexpected_inventory_departure_order")
    require(props["transport"] == "raknet" and all(lane == "0" for _, _, lane in bindings) and
            not any(kind == "pair" for _, kind, _ in records), "expected_raknet_only")
    seq_protocol = [(seq, protocol) for seq, protocol, _ in bindings]
    require({protocol for _, protocol in seq_protocol} == {"2168", "2193"}, "wrong_or_reused_binding")

    for n, kind, values in records:
        if kind not in {"request", "response"}:
            continue
        protocol, seq, _ = values
        require((seq, protocol) in seq_protocol, "unexpected_inventory_binding")
        index = seq_protocol.index((seq, protocol))
        start = (first, second)[index][1][0]
        end = leaves[index][0]
        require(start < n < min(end, closes.get(seq, end)), "stale_inventory_observation")

    # Each proof is obtained while exactly one native account is present.
    # No cross-logger timestamp or display-name matching is involved.
    for (seq, protocol), (start, end) in zip(seq_protocol, (
        (first[-1][0], second[0][0]), (leaves[0][0], leaves[1][0]),
    )):
        requests = set()
        witnessed = False
        for n, kind, values in records:
            if not start < n < end or kind not in {"request", "response"}:
                continue
            require(values[:2] == (protocol, seq), "ambiguous_singleton_observation")
            request_id = values[2]
            if kind == "request":
                requests.add(request_id)
            elif request_id in requests:
                witnessed = True
        require(witnessed, "missing_authenticated_singleton_exchange")
    window_end = min([leaves[0][0], *closes.values()])
    for n, kind, values in records:
        if kind == "list" and second[-1][0] < n < window_end and values == ("2", props["max-players"]):
            return second[-1][0], n, window_end
    raise Unverified("missing_two_online_snapshot")


def verify(lines, receipt):
    _, snapshot, _ = authenticated_window(lines, receipt)
    return {"status": "verified", "scope": "simultaneous_authenticated_native_spawns",
            "protocols": [2168, 2193], "two_online_log_line": snapshot}


def verify_block(lines, receipt, position):
    require(all(coordinate in BLOCK_COORDINATES for coordinate in position), "invalid_block_position")
    lines = list(lines)
    _, snapshot, leave = authenticated_window(lines, receipt)
    require(receipt["maxPlayers"] == 2 and receipt["allowlistEntries"] == 2, "expected_two_slots")
    environment = receipt.get("environment")
    require(isinstance(environment, dict) and environment.get(BLOCK_OBSERVATION_ENV) == "isolated",
            "missing_isolated_block_observation")
    handoffs = receipt["nativeLoginHandoffs"]
    require(all(type(handoff["protocol"]) is int and type(handoff["sequence"]) is int and
                0 < handoff["sequence"] < 2**64 for handoff in handoffs), "invalid_block_handoffs")
    sequences = {handoff["protocol"]: handoff["sequence"] for handoff in handoffs}

    seen_broadcasts = set()
    report = None
    for number, line in enumerate(lines, 1):
        entry = PREFIX.fullmatch(line.rstrip("\r\n"))
        if not entry or entry[1] != "MagicStar":
            continue
        message = entry[2]
        if message != BLOCK_PREFIX and not message.startswith(BLOCK_PREFIX + " "):
            continue
        submission = BLOCK_SUBMISSION.fullmatch(message)
        require(submission, "unrecognized_block_submission")
        broadcast, x, y, z, flags, layer, seq2168, rt2168, seq2193, rt2193 = map(int, submission.groups())
        require(1 <= broadcast <= 256 and all(value in BLOCK_COORDINATES for value in (x, y, z)) and
                all(value < 2**32 for value in (flags, layer, rt2168, rt2193)) and
                0 < seq2168 < 2**64 and 0 < seq2193 < 2**64 and seq2168 != seq2193,
                "invalid_block_submission")
        require(broadcast not in seen_broadcasts, "reused_block_broadcast_id")
        seen_broadcasts.add(broadcast)
        if (report is None and snapshot < number < leave and (x, y, z) == position and
                seq2168 == sequences[2168] and seq2193 == sequences[2193]):
            report = {"status": "verified", "scope": "simultaneous_authenticated_update_block_submissions",
                      "position": position, "runtime_ids": {"2168": rt2168, "2193": rt2193},
                      "broadcast_id": broadcast, "log_line": number}
    require(report is not None, "missing_authenticated_block_submission")
    return report


def verify_tick(run, receipt):
    with (run / 'live.log').open('rb') as log:
        raw = log.readlines()
    lines = [line.decode('utf-8-sig' if i == 0 else 'utf-8').rstrip('\r\n') for i, line in enumerate(raw)]
    spawn, snapshot, leave = authenticated_window(lines, receipt)
    require(receipt['maxPlayers'] == 2 and receipt['allowlistEntries'] == 2, 'expected_two_slots')
    capture = receipt.get('tickCapture')
    require(isinstance(capture, dict), 'missing_tick_capture')

    # One-based log lines; ends[n] is also the first byte of line n+1.
    ends = [0]
    starts, saves = [], []
    for number, (payload, line) in enumerate(zip(raw, lines), 1):
        ends.append(ends[-1] + len(payload))
        if match := ticks.STARTED.fullmatch(line):
            starts.append((number, match))
        if match := ticks.SAVED.fullmatch(line):
            saves.append((number, match))
    require(len(starts) == len(saves) == 1, 'missing_or_ambiguous_tick_capture')
    (start, started), (save, saved) = starts[0], saves[0]
    require(snapshot < start < save < leave, 'capture_outside_authenticated_overlap')
    boundaries = set(ends)
    for offset, previous, response in ((receipt.get('listLogByteOffset'), spawn, snapshot),
                                       (capture.get('startLogByteOffset'), snapshot, start),
                                       (capture.get('stopLogByteOffset'), start, save)):
        require(type(offset) is int and ends[previous] <= offset <= ends[response - 1] and offset in boundaries,
                'command_offset_outside_window')
    seconds = ticks.capture_seconds(started['stamp'], saved['stamp'])
    source = ticks.saved_path(saved['path'])
    require(capture.get('sourceFile') == source.name, 'tick_capture_source_mismatch')
    archive = run / ticks.ARCHIVE
    require(archive.resolve(strict=True) == archive and archive.is_file(), 'unexpected_capture_archive')
    with archive.open('rb') as stream:
        payload = stream.read(ticks.MAX_CAPTURE_BYTES + 1)
    digest = sha256(payload).hexdigest()
    require(digest == capture.get('sha256'), 'tick_capture_digest_mismatch')
    return {'status': 'verified', 'scope': 'simultaneous_authenticated_native_level_tick',
            'protocols': [2168, 2193], 'two_online_log_line': snapshot,
            'captureStartLine': start, 'captureSavedLine': save, 'captureWallSeconds': seconds,
            'captureSha256': digest, 'levelTick': ticks.capture_summary(payload)}


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("run", type=Path)
    parser.add_argument("--require-bedrock-encryption", action="store_true",
                        help="require active Bedrock encryption on both observed player connections")
    evidence = parser.add_mutually_exclusive_group()
    evidence.add_argument('--dual-transport', action='store_true', help='require a same-level RakNet and NetherNet pair')
    evidence.add_argument('--same-transport', action='store_true', help='require two initialized players on the same transport')
    evidence.add_argument('--tick', action='store_true', help='require a native tick capture inside the 2/2 window')
    evidence.add_argument('--block', nargs=3, type=int, metavar=('X', 'Y', 'Z'),
                          help='require a mixed UpdateBlock submission at these coordinates after the 2/2 list')
    args = parser.parse_args()
    try:
        require(not args.require_bedrock_encryption or args.dual_transport or args.same_transport,
                "encryption_requires_transport_pair")
        run = args.run.resolve()
        receipt = json.loads((run / "server-receipt.json").read_text(encoding="utf-8-sig"))
        require(isinstance(receipt, dict) and isinstance(receipt.get("run"), str) and
                Path(receipt["run"]).resolve() == run, "receipt_run_mismatch")
        if args.tick:
            report = verify_tick(run, receipt)
        else:
            with (run / "live.log").open(encoding="utf-8-sig") as log:
                if args.dual_transport or args.same_transport:
                    report = verify_transport_pair(log, receipt, "pair" if args.dual_transport else "same_pair")
                    if args.require_bedrock_encryption:
                        require(report["bedrock_encryption_in_join_order"] == ["active", "active"],
                                "both_connections_must_be_encrypted")
                elif args.block is None:
                    report = verify(log, receipt)
                else:
                    report = verify_block(log, receipt, tuple(args.block))
    except Unverified as error:
        report = {"status": "unverified", "reason": str(error)}
    except (OSError, ValueError, RuntimeError):
        report = {"status": "unverified", "reason": "unreadable_or_invalid_run"}
    print(json.dumps(report, sort_keys=True))
    return 0 if report["status"] == "verified" else 1


if __name__ == "__main__":
    sys.exit(main())
