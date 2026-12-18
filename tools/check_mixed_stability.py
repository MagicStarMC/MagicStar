"""Check server-side lifecycle evidence for a later isolated dual-transport stress run.

This does not run a server and does not verify client behavior, latency, or TPS.
Use the existing single-rehearsal checker for the separate first-join-order controls.
"""
import argparse
from collections import Counter
from dataclasses import dataclass
from hashlib import sha256
import json
from pathlib import Path
import re
import sys

from check_mixed_session import LANE_PROTOCOLS, NATIVE, PLUGIN, PREFIX, Unverified, events, require


LANES = {"0": "raknet", "3": "nethernet"}
PROFILES = {
    "native": ("2225", "2225"),
    "translated": ("2193", "2259"),
    **{f"{rak}/{nether}": (rak, nether)
       for rak in sorted(LANE_PROTOCOLS["0"], key=int) for nether in sorted(LANE_PROTOCOLS["3"], key=int)},
}
MAX_LOG_BYTES = 64 * 1024 * 1024
MAX_RECEIPT_BYTES = 2 * 1024 * 1024
MAX_LINE_CHARS = 64 * 1024
MAX_PAIR_GAP_TICKS = 100
MIN_OVERLAP_MS = 30 * 60 * 1000
MAX_PAIR_GAP_MS = 5000
MIN_RECONNECTS = 20
DAY_MS = 24 * 60 * 60 * 1000
STAMP = re.compile(r"^(\d{2}):(\d{2}):(\d{2})\.(\d{3}) ")
UINT64 = 2**64


class Clock:
    def __init__(self):
        self.previous = self.rollovers = 0

    def read(self, line):
        stamp = STAMP.match(line)
        require(stamp is not None, "missing_timestamp")
        h, m, s, ms = map(int, stamp.groups())
        require(h < 24 and m < 60 and s < 60, "invalid_timestamp")
        value = ((h * 60 + m) * 60 + s) * 1000 + ms
        if value < self.previous:
            # A sub-minute correction is not a new day. Permit at most one
            # midnight crossing and only near the actual boundary.
            require(not self.rollovers and self.previous >= DAY_MS - 60000 and value <= 60000,
                    "nonmonotonic_timestamp")
            self.rollovers += 1
        self.previous = value
        return value + self.rollovers * DAY_MS


@dataclass
class Peer:
    lane: str
    seq: str
    protocol: str
    account: tuple[int, int] | None = None
    xuid: int | None = None
    left: bool = False
    closed: bool = False
    handed_off: bool = False
    encrypted: bool = False
    waiting_for_survivor: str | None = None
    exit_survivor: str | None = None

    @property
    def live(self):
        return self.account is not None and not (self.left or self.closed)


class Lifecycle:
    def __init__(self, profile, first):
        self.expected = dict(zip(LANES.values(), PROFILES[profile]))
        self.first = first
        self.setup = []
        self.peers = {}
        self.slots = {}
        self.retired = {}
        self.accounts = {}
        self.pending = None
        self.counts = Counter()
        self.handoffs = []
        self.reconnects = Counter()
        self.last_reconnect = None
        self.list_witness = False
        self.done = False
        self.last_tick = 0
        self.first_sample = self.last_sample = None
        self.overlap_ms = 0

    def live_peer(self, lane):
        peer = self.slots.get(lane)
        return peer if peer and peer.live else None

    def other(self, lane):
        return self.live_peer("nethernet" if lane == "raknet" else "raknet")

    def reset_overlap(self):
        self.first_sample = self.last_sample = None

    def end(self, peer, already_departing):
        require(peer.account is not None and not peer.waiting_for_survivor, "peer_left_before_pair_confirmation")
        if not already_departing:
            survivor = self.other(peer.lane)
            peer.exit_survivor = survivor.seq if survivor else None
        if peer.left and peer.closed:
            require(self.slots[peer.lane] is peer, "stale_peer_teardown")
            del self.slots[peer.lane]
            self.retired[peer.lane] = peer
        self.reset_overlap()

    def step(self, kind, values, at):
        if len(self.setup) < 3:
            require(kind == ("session", "properties", "ready")[len(self.setup)], "wrong_server_envelope")
            self.setup.append(values)
            return
        require(not self.done, "event_after_quit")
        if kind == "bind":
            seq, protocol, transport = values
            lane = LANES.get(transport)
            require(lane in self.expected and self.expected[lane] == protocol, "wrong_transport_protocol")
            require(not self.counts["stop"] and not self.pending and lane not in self.slots and
                    seq not in self.peers and 0 < int(seq) < UINT64, "ambiguous_or_reused_binding")
            if not self.peers:
                require(lane == self.first, "wrong_first_transport")
            peer = self.slots[lane] = self.peers[seq] = Peer(lane, seq, protocol)
            self.pending = peer
            if lane in self.retired:
                old = self.retired[lane]
                survivor = self.other(lane)
                require(survivor and survivor.seq == old.exit_survivor and self.last_reconnect != lane,
                        "missing_or_replaced_surviving_peer")
                peer.waiting_for_survivor = survivor.seq
        elif kind == "handoff":
            seq, protocol = values
            peer = self.pending
            require(peer and peer.protocol != "2225" and peer.seq == seq and peer.protocol == protocol and
                    not peer.handed_off and peer.xuid is None, "wrong_native_handoff")
            peer.handed_off = True
            self.handoffs.append({"sequence": int(seq), "protocol": int(protocol)})
        elif kind == "connect":
            peer = self.pending
            xuid = int(values[0])
            require(peer and not peer.xuid and (peer.protocol == "2225" or peer.handed_off) and
                    0 < xuid < UINT64, "invalid_native_connect")
            peer.xuid = xuid
            self.counts[kind] += 1
        elif kind == "encryption":
            seq, protocol, transport, state = values
            peer = self.pending
            require(peer and peer.xuid is not None and peer.seq == seq and
                    peer.protocol == protocol and peer.lane == LANES.get(transport),
                    "unexpected_encryption_binding")
            require(not peer.encrypted, "duplicate_encryption_observation")
            require(state == "active", "bedrock_encryption_not_active")
            peer.encrypted = True
        elif kind == "spawn":
            peer = self.pending
            account = int(values[0]), int(values[1], 16)
            require(peer and peer.xuid == account[0] and 0 < account[1] < UINT64,
                    "invalid_native_spawn")
            require(peer.encrypted, "missing_bedrock_encryption")
            require((peer.lane not in self.accounts or self.accounts[peer.lane] == account) and
                    all(account[0] != other[0] and account[1] != other[1]
                        for lane, other in self.accounts.items() if lane != peer.lane),
                    "unexpected_native_identity")
            self.accounts[peer.lane] = peer.account = account
            self.pending = None
            self.counts[kind] += 1
            self.reset_overlap()
        elif kind == "close":
            peer = self.peers.get(values[0])
            require(peer and not peer.closed, "unknown_or_duplicate_close")
            peer.closed = True
            self.end(peer, peer.left)
        elif kind == "leave":
            account = int(values[0]), int(values[1], 16)
            peers = [p for p in self.slots.values() if not p.left and p.account == account]
            require(len(peers) == 1, "unknown_or_duplicate_leave")
            peer, = peers
            peer.left = True
            self.counts[kind] += 1
            self.end(peer, peer.closed)
        elif kind == "pair":
            self.sample(values, at)
        elif kind == "list":
            count, capacity = values
            live = sum(peer.live for peer in self.slots.values())
            require(capacity == "2" and live <= int(count) <= len(self.slots), "contradictory_player_list")
            if live == 2:
                self.list_witness = True
        elif kind == "stop":
            require(not self.counts["stop"] and not self.pending and not self.slots,
                    "unverified_active_peer_at_stop")
            self.counts[kind] += 1
        elif kind == "quit":
            require(self.counts["stop"] == 1, "quit_without_normal_stop")
            self.done = True
        elif kind not in {"request", "response"}:
            raise Unverified("unexpected_lifecycle_event")

    def sample(self, values, at):
        tick, *payload = values
        tick = int(tick)
        require(all(self.live_peer(lane) for lane in LANES.values()), "pair_without_two_live_peers")
        ordered = tuple(self.slots[lane] for lane in LANES.values())
        expected = [value for p in ordered for value in (p.seq, p.protocol)]
        require(payload == expected and self.last_tick < tick < UINT64 and tick % 20 == 0,
                "stale_or_ambiguous_pair")
        for peer in ordered:
            if peer.waiting_for_survivor:
                require(self.other(peer.lane).seq == peer.waiting_for_survivor, "wrong_reconnect_survivor")
                self.reconnects[peer.lane] += 1
                self.last_reconnect = peer.lane
                peer.waiting_for_survivor = None
        if (self.last_sample is None or at - self.last_sample > MAX_PAIR_GAP_MS or
                tick - self.last_tick > MAX_PAIR_GAP_TICKS):
            self.first_sample = at
        self.last_tick = tick
        self.last_sample = at
        self.overlap_ms = max(self.overlap_ms, at - self.first_sample)


def verify(raw, receipt, profile, first):
    require(0 < len(raw) <= MAX_LOG_BYTES and isinstance(receipt, dict), "invalid_receipt_or_log_size")
    require(receipt.get("liveLogSha256") == sha256(raw).hexdigest(), "wrong_log_digest")
    require(not ({"error", "finalVerificationError"} & receipt.keys()) and
            all(receipt.get(key) is True for key in (
                "success", "onlineMode", "ready", "normalStopLogged", "baseFilesRestored",
                "portsReleased", "otherEndpointsEqual",
            )) and type(receipt.get("exitCode")) is int and receipt["exitCode"] == 0,
            "isolated_online_run_not_confirmed")
    env = receipt.get("environment")
    ports = receipt.get("ports")
    require(isinstance(env, dict) and env.get("MAGICSTAR_MIXED_PLAYER_OBSERVATION") == "isolated" and
            isinstance(ports, list) and len(ports) == 2 and ports[0] == 19132 and
            all(type(p) is int and 1 <= p <= 65535 for p in ports) and
            receipt.get("maxPlayers") == receipt.get("allowlistEntries") == 2 and
            isinstance(receipt.get("run"), str), "missing_exact_isolated_test_settings")
    lines = raw.decode("utf-8-sig").splitlines()
    for line in lines:
        require(len(line) <= MAX_LINE_CHARS, "oversized_log_line")
        for logger, markers in (("Server", NATIVE), ("MagicStar", PLUGIN)):
            if f"[{logger}] " in line:
                body = line.split(f"[{logger}] ", 1)[1]
                if any(body.startswith(prefix) for prefix, _, _ in markers):
                    require(PREFIX.fullmatch(line), "unrecognized_lifecycle_log_envelope")
    clock = Clock()
    trace = Lifecycle(profile, first)
    for number, kind, values in events(lines):
        trace.step(kind, values, None if kind == "quit" else clock.read(lines[number - 1]))
    require(trace.done and trace.list_witness, "missing_normal_shutdown_or_two_online_list")
    props = json.loads(trace.setup[1][0])
    require(isinstance(props, dict) and props.get("level-name") == "live-" + Path(receipt["run"]).name and
            props.get("online-mode") == props.get("allow-list") == "true" and
            props.get("enable-lan-visibility") == "false" and props.get("max-players") == "2" and
            props.get("transport") in LANES.values() and
            [props.get(key) for key in ("server-port", "server-portv6")] == list(map(str, ports)),
            "native_settings_mismatch")
    handoffs = receipt.get("nativeLoginHandoffs")
    require(isinstance(handoffs, list) and handoffs == trace.handoffs and
            all(all(type(item[key]) is int for key in ("sequence", "protocol")) for item in handoffs),
            "receipt_handoff_mismatch")
    require(all(type(receipt.get(key)) is int and receipt[key] == trace.counts[kind]
                for key, kind in (("nativeConnections", "connect"), ("nativeSpawns", "spawn"),
                                  ("nativeDisconnects", "leave"))), "receipt_lifecycle_mismatch")
    require(sum(trace.reconnects.values()) >= MIN_RECONNECTS, "too_few_witnessed_reconnects")
    require(trace.overlap_ms >= MIN_OVERLAP_MS, "insufficient_continuous_overlap")
    return {"status": "verified", "scope": "server_side_lifecycle_only",
            "protocols": {lane: int(protocol) for lane, protocol in trace.expected.items()},
            "encrypted_joins": dict(Counter(peer.lane for peer in trace.peers.values() if peer.encrypted)),
            "first_transport": first, "verified_reconnects": dict(trace.reconnects),
            "continuous_pair_seconds": trace.overlap_ms // 1000}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("run", type=Path)
    parser.add_argument("--profile", choices=PROFILES, required=True, metavar="PROFILE",
                        help="native, translated or an explicit RakNet/NetherNet pair such as 898/2259")
    parser.add_argument("--first", choices=LANES.values(), required=True)
    args = parser.parse_args()
    try:
        run = args.run.resolve(strict=True)
        with (run / "server-receipt.json").open("rb") as source:
            metadata = source.read(MAX_RECEIPT_BYTES + 1)
        require(len(metadata) <= MAX_RECEIPT_BYTES, "oversized_receipt")
        receipt = json.loads(metadata.decode("utf-8-sig"))
        require(isinstance(receipt, dict) and isinstance(receipt.get("run"), str) and
                Path(receipt["run"]).resolve() == run, "receipt_run_mismatch")
        with (run / "live.log").open("rb") as log:
            transcript = log.read(MAX_LOG_BYTES + 1)
        result = verify(transcript, receipt, args.profile, args.first)
    except Unverified as error:
        result = {"status": "unverified", "reason": str(error)}
    except (OSError, ValueError, RuntimeError):
        result = {"status": "unverified", "reason": "unreadable_or_invalid_run"}
    print(json.dumps(result, sort_keys=True))
    return 0 if result["status"] == "verified" else 1


if __name__ == "__main__":
    sys.exit(main())
