"""Verify single-account encrypted reconnects in one stopped BDS log."""

import argparse
import json
from pathlib import Path
import re

from check_mixed_session import LANE_PROTOCOLS, PREFIX, Unverified, events, require


SECONDARY_FAILED = re.compile(
    r"\d{2}:\d{2}:\d{2}\.\d{3} WRN \[MagicStar\] MagicStar dual_transport "
    r"status=unavailable reason=secondary_start primary=unchanged")


class ShieldSamples:
    sample = re.compile(
        r"MagicStar shield_state tick=([1-9]\d*) sequence=([1-9]\d*) protocol=(\d+) transport=([03]) "
        r"main=(true|false) offhand=(true|false) raising=(true|false) blocking=(true|false) "
        r"blocked=(true|false) damaged=(true|false)")

    def __init__(self):
        self.route = None
        self.tick = 0

    def read(self, message):
        match = self.sample.fullmatch(message)
        require(match and match.groups()[1:4] == self.route, "unexpected_shield_route")
        tick = int(match[1])
        require(self.tick < tick < 2**64, "invalid_shield_tick")
        self.tick = tick
        flags = tuple(value == "true" for value in match.groups()[4:])
        if not any(flags[2:]):
            require(tick % 20 == 0, "invalid_shield_heartbeat")
        return flags


class ShieldHold(ShieldSamples):
    def begin(self, seq, protocol, lane):
        self.route = (seq, protocol, lane)
        self.hand = None
        self.run = self.awaiting_release = self.confirmed = 0
        self.hit = self.held_after_hit = self.previous_hit = False

    def observe(self, message):
        previous_tick = self.tick
        main, offhand, raising, blocking, blocked, damaged = self.read(message)
        # Even an idle player is sampled every 20 ticks. A later idle sample
        # cannot prove release across a missing mandatory heartbeat.
        if self.awaiting_release and self.tick > (previous_tick // 20 + 1) * 20:
            self.awaiting_release = 0
        hand = (main, offhand)
        if not blocking:
            # The last hit bit can linger after blocking ends. Wait for a live idle heartbeat.
            if not (raising or blocked or damaged):
                self.confirmed = max(self.confirmed, self.awaiting_release)
                self.awaiting_release = 0
            self.run = 0
        elif not (main or offhand):
            self.run = 0
        else:
            if not self.run or self.hand != hand or self.tick != previous_tick + 1:
                self.run = 0
                self.hit = self.held_after_hit = False
            self.run += 1
            self.held_after_hit |= self.hit
            self.hit |= self.run > 1 and not self.previous_hit and (blocked or damaged)
            if self.run >= 20 and self.held_after_hit:
                self.awaiting_release = max(self.awaiting_release, self.run)
        self.previous_hit = blocked or damaged
        self.hand = hand


class ShieldExchange(ShieldSamples):
    def begin(self, seq, attempt):
        self.route = seq, "2259", "3"
        self.start_main = attempt == 1
        self.stage = "initial"
        self.after = 0

    def observe(self, message):
        require(self.route is not None, "swap_outside_visit")
        seq = self.route[0]
        if message.startswith("MagicStar swap_offhand"):
            require(self.stage == "ready" and message == (
                f"MagicStar swap_offhand sequence={seq} protocol=2259 packet_id=144 disposition=removed "
                "item_interaction=false stack_request=false capture=ready"), "unexpected_swap_input")
            self.stage = "input"
        elif message.startswith("MagicStar offhand_trial"):
            require(self.stage == "input" and message == f"MagicStar offhand_trial sequence={seq} stage=submitted",
                    "unexpected_swap_transaction")
            self.stage = "submitted"
        else:
            main, offhand, *activity = self.read(message)
            expected_main = not self.start_main if self.stage == "submitted" else self.start_main
            require(main != offhand and main == expected_main, "unexpected_swap_hand")
            if not any(activity):
                if self.stage == "initial":
                    self.stage = "ready"
                elif self.stage == "submitted":
                    self.after += 1

    def finish(self):
        require(self.after >= 2, "missing_stable_swap_result")
        self.route = None


def timeline(lines, *, require_kick=False, shield=None, exchange=None):
    occupied = set()
    bound = False
    unavailable = False
    expected_kick = None
    for line in lines:
        line = line.rstrip("\r\n")
        if "MagicStar dual_transport status=cleanup_pending" in line:
            raise ValueError("unfinished_cleanup")
        if SECONDARY_FAILED.fullmatch(line):
            require(not bound and not unavailable, "conflicting_secondary_state")
            unavailable = True
            yield "secondary_failed", ()
            continue
        entry = PREFIX.fullmatch(line)
        if require_kick and "] Kicked " in line:
            require(entry and entry[1] == "Server" and entry[2] == expected_kick, "invalid_native_kick")
            yield "kick", ()
            continue
        if entry and entry[1] == "MagicStar":
            message = entry[2]
            if exchange and message.startswith("MagicStar offhand_preflight"):
                require(message == "MagicStar offhand_preflight take=verified put=verified", "failed_swap_preflight")
                yield "swap_preflight", ()
                continue
            if exchange and message.startswith(("MagicStar swap_offhand", "MagicStar offhand_trial", "MagicStar shield_state")):
                exchange.observe(message)
            if shield and message.startswith("MagicStar shield_state "):
                shield.observe(message)
                continue
            require("cleanup_pending" not in message, "unfinished_cleanup")
            if message.startswith(("MagicStar dual_transport status=loopback_bound ",
                                   "MagicStar dual_transport status=ipv4_bound ",
                                   "MagicStar dual_transport status=lan_bound ")):
                require(not unavailable, "conflicting_secondary_state")
                bound = True
            if message.startswith("MagicStar dual_transport status=peer_"):
                slot = re.fullmatch(r"MagicStar dual_transport status=peer_(attached|draining|retired) slot=([01])", message)
                require(slot, "unexpected_peer_event")
                if slot[1] == "attached":
                    require(slot[2] not in occupied, "slot_already_occupied")
                    occupied.add(slot[2])
                else:
                    require(slot[2] in occupied, "slot_not_occupied")
                    if slot[1] == "draining":
                        continue
                    occupied.remove(slot[2])
                yield slot[1], (slot[2],)
                continue
            if message.startswith("MagicStar ingress status=stop"):
                require(not occupied and message == "MagicStar ingress status=stop count=0", "outstanding_connections")
                yield "empty", ()
        for _, kind, values in events([line]):
            if require_kick and kind == "spawn":
                # The shared parser validates the identity but omits the display name.
                name = entry[2].removeprefix("Player Spawned: ").rsplit(" xuid: ", 1)[0]
                require(name.strip(), "invalid_spawn_name")
                expected_kick = f"Kicked {name} from the game: 'MagicStar reconnect test'"
            if require_kick and kind == "list":
                yield kind, values
            if kind in ("spawn", "leave"):
                # PlayFab IDs may differ in hex casing or leading zeroes across native events.
                xuid, pfid = values
                values = xuid, int(pfid, 16)
            if kind not in {"list", "request", "response"}:
                yield kind, values


def verify_probe(transcript, protocols):
    replies = re.findall(r": (\d+) NetworkSettings received; no Login sent", transcript)
    passed = re.findall(r"--- PASS: TestLabCoexistence/(\d+) ", transcript)
    require(replies == passed == protocols and "--- FAIL" not in transcript and
            transcript.splitlines().count("PASS") == 1 and "FAIL" not in transcript.splitlines(),
            "probe_transcript_mismatch")


def verify(lines, raknet_protocols=None, probes=None, *, sequential_raknet=None, nethernet_only=None,
           fallback_nethernet=None, require_kick=False, require_shield_hit=False, require_offhand_roundtrip=False):
    if fallback_nethernet is not None:
        require(all(arg is None for arg in (raknet_protocols, sequential_raknet, nethernet_only, probes)),
                "conflicting_rehearsals")
        plan = [("3", str(fallback_nethernet))]
    elif nethernet_only is not None:
        require(raknet_protocols is None and sequential_raknet is None, "conflicting_rehearsals")
        plan = [("3", str(protocol)) for protocol in nethernet_only]
    elif sequential_raknet is not None:
        require(raknet_protocols is None and probes is None, "conflicting_rehearsals")
        plan = [("0", str(protocol)) for protocol in sequential_raknet]
    elif raknet_protocols is not None:
        plan = [("0", str(protocol)) for protocol in raknet_protocols]
    else:
        plan = [("0", None), ("3", None)]
    if require_kick:
        require(len(plan) == 1 and sequential_raknet is None and fallback_nethernet is None,
                "kick_requires_single_probe_route")
    shield = ShieldHold() if require_shield_hit else None
    exchange = ShieldExchange() if require_offhand_roundtrip else None
    if exchange:
        require(nethernet_only is not None and plan == [("3", "2259")], "swap_requires_nethernet_2259")
    stream = iter(timeline(lines, require_kick=require_kick, shield=shield, exchange=exchange))
    generations = set()
    retiring_probes = set()

    def take(kind, expected=None):
        actual, values = next(stream, (None, None))
        # The next probe can bind on the sibling slot while the native
        # connection of the previous, already closed probe is draining.
        while actual == "retired" and values in retiring_probes:
            retiring_probes.remove(values)
            actual, values = next(stream, (None, None))
        require(actual == kind and (expected is None or values == expected), "expected_" + kind)
        return values

    def bind(lane):
        seq, protocol, transport = take("bind")
        require(transport == lane and protocol in LANE_PROTOCOLS[lane], "unexpected_route")
        require(seq not in generations and int(seq) < 2**64, "invalid_generation")
        generations.add(seq)
        return seq, protocol

    take("session")
    props = json.loads(take("properties")[0])
    require(isinstance(props, dict) and props.get("online-mode") == props.get("allow-list") == "true"
            and props.get("transport") == "nethernet" and props.get("max-players") == "2", "unexpected_settings")
    take("ready")
    if exchange:
        take("swap_preflight")
    if fallback_nethernet is not None:
        take("secondary_failed")
    identity = None
    routes = []
    require(plan, "empty_plan")
    require(probes is None or len(probes) == len(plan), "probe_count_mismatch")
    for index, (lane, expected_protocol) in enumerate(plan):
        for attempt in range(2):
            if lane == "0":
                take("attached", ("0",))
            seq, protocol = bind(lane)
            if attempt == 0:
                require(expected_protocol in (None, protocol), "unexpected_protocol")
                routes.append({"transport": int(lane), "protocol": int(protocol)})
            require(routes[-1]["protocol"] == int(protocol), "protocol_changed_on_reconnect")
            if protocol != "2225":
                take("handoff", (seq, protocol))
            xuid, = take("connect")
            take("encryption", (seq, protocol, lane, "active"))
            player = take("spawn")
            require(player[0] == xuid and int(xuid) < 2**64 and player[1] != 0,
                    "invalid_spawn_identity")
            if identity is None:
                identity = player
            require(player == identity, "changed_account")
            if shield:
                shield.begin(seq, protocol, lane)
            if exchange:
                exchange.begin(seq, attempt)
            if attempt == 0 and sequential_raknet is None and fallback_nethernet is None:
                remaining = LANE_PROTOCOLS["0"].copy()
                observed = []
                while remaining:
                    slot = take("attached", ("1",) if lane == "0" else None)
                    probe, version = bind("0")
                    require(version in remaining, "duplicate_probe")
                    remaining.remove(version)
                    observed.append(version)
                    take("close", (probe,))
                    retiring_probes.add(slot)
                while retiring_probes:
                    kind, slot = next(stream, (None, None))
                    require(kind == "retired" and slot in retiring_probes, "expected_probe_retirement")
                    retiring_probes.remove(slot)
                if probes is not None:
                    verify_probe(probes[index], observed)
                if require_kick:
                    take("list", ("1", "2"))
                    take("kick")
            # Native disconnect and ingress cleanup can run in either order.
            # Both must finish before the slot retires or another peer binds.
            teardown = {("leave", identity), ("close", (seq,))}
            for _ in range(2):
                event = next(stream, None)
                require(event in teardown, "unexpected_teardown")
                if exchange and exchange.route:
                    exchange.finish()
                    if attempt == 1:
                        routes[-1]["server_shield_roundtrip"] = True
                if shield and shield.route:
                    shield.route = None
                    if attempt == 0:
                        require(shield.confirmed, "missing_continuous_shield_hit_and_release")
                        routes[-1]["shield_hold_ticks"] = shield.confirmed
                teardown.remove(event)
            if lane == "0":
                take("retired", ("0",))
    # The lab supervisor checks the world is empty before issuing stop.
    shutdown = next(stream, None)
    if shutdown == ("list", ("0", "2")):
        shutdown = next(stream, None)
    require(shutdown == ("stop", ()), "expected_stop")
    take("empty")
    take("quit")
    require(next(stream, None) is None, "unexpected_trailing_event")
    spawns = 2 * len(routes)
    scope = ("single_account_raknet_reconnect_without_probes" if sequential_raknet is not None
             else "single_account_sequential_encrypted_reconnect")
    if fallback_nethernet is not None:
        scope = "nethernet_reconnect_after_secondary_failure"
    if require_kick:
        scope = "single_account_encrypted_kick_reconnect"
    return {"scope": scope, "routes": routes,
            "spawns": spawns, "overlapping_probe_bindings": len(generations) - spawns,
            "probe_replies_checked": probes is not None}


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("log", type=Path)
    parser.add_argument("--probes", nargs="+", type=Path, help="verbose TestLabCoexistence logs in client order")
    parser.add_argument("--require-kick", action="store_true",
                        help="require a 1/2 list and native test kick after all probes on one --raknet-only or --nethernet-only route")
    parser.add_argument("--require-shield-hit", action="store_true",
                        help="require 20 continuous shield ticks, a new block hit, continued blocking and release before each first exit")
    parser.add_argument("--require-offhand-roundtrip", action="store_true",
                        help="check server-side offhand to main hand and back across a --nethernet-only 2259 reconnect")
    route = parser.add_mutually_exclusive_group()
    route.add_argument("--raknet-only", nargs="+", type=int, metavar="PROTOCOL",
                       help="expect these RakNet clients in order instead of a RakNet/NetherNet run")
    route.add_argument("--nethernet-only", nargs="+", type=int, metavar="PROTOCOL",
                       help="expect these NetherNet clients with concurrent RakNet probes")
    route.add_argument("--fallback-nethernet", type=int, metavar="PROTOCOL",
                       help="require a failed RakNet bind and two encrypted NetherNet spawns")
    route.add_argument("--sequential-raknet", nargs="+", type=int, metavar="PROTOCOL",
                       help="verify two encrypted spawns per RakNet version without concurrent probes")
    args = parser.parse_args()
    try:
        if args.probes:
            require(len({path.resolve() for path in args.probes}) == len(args.probes), "reused_probe_log")
        probes = [path.read_text(encoding="utf-8-sig") for path in args.probes] if args.probes else None
        with args.log.open(encoding="utf-8-sig") as source:
            print(json.dumps(verify((line.rstrip("\r\n") for line in source), args.raknet_only, probes,
                                    sequential_raknet=args.sequential_raknet, nethernet_only=args.nethernet_only,
                                    fallback_nethernet=args.fallback_nethernet, require_kick=args.require_kick,
                                    require_shield_hit=args.require_shield_hit,
                                    require_offhand_roundtrip=args.require_offhand_roundtrip)))
    except Unverified as error:
        parser.error(str(error))
    except (OSError, ValueError, RuntimeError):
        parser.error("unreadable_or_invalid_log")
