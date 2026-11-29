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
    ("MagicStar ingress status=bind ", rf"sequence={SEQ} protocol={PROTOCOL} transport=0", "bind"),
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


def authenticated_window(lines, receipt):
    records = list(events(lines))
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
                if kind not in {"request", "response", "list", "close"}]
    expected = ("session properties ready bind handoff connect spawn bind handoff connect spawn "
                "leave leave stop quit").split()
    require([kind for _, kind, _ in timeline] == expected, "incomplete_or_ambiguous_lifecycle")
    props = json.loads(timeline[1][2][0])
    ports = receipt.get("ports")
    require(isinstance(props, dict) and isinstance(receipt.get("run"), str) and
            props.get("level-name") == "live-" + Path(receipt["run"]).name and
            isinstance(ports, list) and len(ports) == 2 and
            [props.get("server-port"), props.get("server-portv6")] == [str(p) for p in ports] and
            props.get("online-mode") == "true" and
            props.get("allow-list") == "true" and props.get("transport") == "raknet" and
            props.get("max-players") == str(receipt["maxPlayers"]), "native_settings_mismatch")
    first, second = timeline[3:7], timeline[7:11]
    seq_protocol = [client[0][2] for client in (first, second)]
    require({protocol for _, protocol in seq_protocol} == {"2168", "2193"} and
            seq_protocol[0][0] != seq_protocol[1][0], "wrong_or_reused_binding")
    accounts = []
    for client, leave in zip((first, second), timeline[11:13]):
        bind, handoff, connect, spawn = client
        require(bind[2] == handoff[2], "handoff_mismatch")
        xuid, pfid = spawn[2]
        account = int(xuid), int(pfid, 16)
        require(account[0] < 2**64 and account[1] != 0 and connect[2] == (xuid,) and
                leave[2][0] == xuid and int(leave[2][1], 16) == account[1], "native_identity_mismatch")
        accounts.append(account)
    require(all(a != b for a, b in zip(*accounts)), "same_native_identity")
    require(all(receipt.get(field) == 2 for field in ("nativeConnections", "nativeSpawns", "nativeDisconnects")) and
            receipt.get("nativeLoginHandoffs") ==
            [{"sequence": int(seq), "protocol": int(protocol)} for seq, protocol in seq_protocol],
            "receipt_lifecycle_mismatch")
    closes = {}
    for n, kind, values in records:
        if kind == "close":
            seq, = values
            require(seq in {s for s, _ in seq_protocol} and seq not in closes, "unexpected_close")
            closes[seq] = n

    for n, kind, values in records:
        if kind not in {"request", "response"}:
            continue
        protocol, seq, _ = values
        require((seq, protocol) in seq_protocol, "unexpected_inventory_binding")
        index = seq_protocol.index((seq, protocol))
        start = (first, second)[index][1][0]
        end = timeline[11 + index][0]
        require(start < n < min(end, closes.get(seq, end)), "stale_inventory_observation")

    # Each proof is obtained while exactly one native account is present.
    # No cross-logger timestamp or display-name matching is involved.
    for (seq, protocol), (start, end) in zip(seq_protocol, (
        (first[-1][0], second[0][0]), (timeline[11][0], timeline[12][0]),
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
    window_end = min([timeline[11][0], *closes.values()])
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
    evidence = parser.add_mutually_exclusive_group()
    evidence.add_argument('--tick', action='store_true', help='require a native tick capture inside the 2/2 window')
    evidence.add_argument('--block', nargs=3, type=int, metavar=('X', 'Y', 'Z'),
                          help='require a mixed UpdateBlock submission at these coordinates after the 2/2 list')
    args = parser.parse_args()
    try:
        run = args.run.resolve()
        receipt = json.loads((run / "server-receipt.json").read_text(encoding="utf-8-sig"))
        require(isinstance(receipt, dict) and isinstance(receipt.get("run"), str) and
                Path(receipt["run"]).resolve() == run, "receipt_run_mismatch")
        if args.tick:
            report = verify_tick(run, receipt)
        else:
            with (run / "live.log").open(encoding="utf-8-sig") as log:
                if args.block is None:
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
