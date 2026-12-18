"""Verify two players sharing a level before and after an encrypted reconnect."""

import argparse
import json
from pathlib import Path

from check_mixed_reconnect import LANE_PROTOCOLS, ShieldHold, require, timeline


class MixedShield:
    """Count a block only between consecutive samples of the same two players."""

    def __init__(self, transport):
        self.lane = {"raknet": "0", "nethernet": "3"}[transport]
        self.hold = None
        self.confirmed = 0

    def observe(self, message):
        match = ShieldHold.sample.fullmatch(message)
        require(match, "malformed_shield_sample")
        if self.hold is None or match[4] != self.lane:
            return
        tick = int(match[1])
        require(self.pair_tick < tick <= self.pair_tick + 20, "unpaired_shield_tick")
        self.hold.observe(message)

    def pair(self, tick, raknet, nethernet):
        route = raknet if self.lane == "0" else nethernet
        if self.hold is None or tick != self.pair_tick + 20:
            self.hold = ShieldHold()
            self.hold.begin(*route, self.lane)
        else:
            # Native shield samples precede the same tick's mixed_players record.
            require(self.hold.route == (*route, self.lane), "changed_shield_route")
            self.confirmed = max(self.confirmed, self.hold.confirmed)
        self.pair_tick = tick

    def end_pair(self):
        self.hold = None


def verify(lines, *, shield_transport=None):
    shield = MixedShield(shield_transport) if shield_transport is not None else None
    stream = iter(timeline(lines, shield=shield))

    def take(kind):
        event, fields = next(stream, (None, None))
        require(event == kind, "expected_" + kind)
        return fields

    take("session")
    props = json.loads(take("properties")[0])
    require(isinstance(props, dict) and props.get("online-mode") == props.get("allow-list") == "true"
            and props.get("transport") == "nethernet" and props.get("max-players") == "2", "settings")
    take("ready")
    routes, accounts, active = {}, {}, {}
    seen = set()
    # Bind lines omit the slot. Keep both possible matchings when two peers
    # attach together. A (slot, None) can bind once. Closing consumes it until
    # a new attachment, even if the native peer takes longer to retire.
    matchings = {frozenset()}
    pending = leaving = None
    samples = {}
    tick = 0
    for kind, values in stream:
        if kind == "stop":
            break
        if kind == "attached":
            slot, = values
            matchings = {peers | {(slot, None)} for peers in matchings}
        elif kind == "retired":
            slot, = values
            matchings = {peers - {(slot, None)} for peers in matchings if dict(peers).get(slot) is None}
        elif kind == "bind":
            seq, protocol, lane = values
            require(seq not in seen and int(seq) < 2**64 and protocol in LANE_PROTOCOLS[lane], "route")
            require(len(routes) < 2, "too_many_connections")
            if lane == "0":
                matchings = {
                    (peers - {(slot, None)}) | {(slot, seq)}
                    for peers in matchings for slot, owner in peers if owner is None
                }
            seen.add(seq)
            routes[seq] = (protocol, lane)
        elif kind == "handoff":
            seq, protocol = values
            require(seq in routes and routes[seq][0] == protocol and protocol != "2225"
                    and seq not in active and pending is None, "handoff")
            pending = seq
        elif kind == "connect":
            if pending is None:
                native = [s for s in routes if s not in active and routes[s][0] == "2225"]
                require(len(native) == 1, "ambiguous_native")
                pending = native[0]
            seq = pending
            pending = None
            require(seq in routes and not leaving, "missing_connection")
            require(take("encryption") == (seq, *routes[seq], "active"), "encryption")
            account = take("spawn")
            require(account[0] == values[0] and int(account[0]) < 2**64 and account[1], "identity")
            require(account not in active.values(), "duplicate_account")
            if account not in accounts:
                require(len(accounts) < 2 and all(a[0] != account[0] and a[1] != account[1]
                                                 for a in accounts), "third_account")
                accounts[account] = routes[seq]
            require(accounts[account] == routes[seq], "changed_route")
            active[seq] = account
        elif kind in ("pair", "same_pair"):
            current, *fields = values
            current = int(current)
            require(tick < current < 2**64 and current % 20 == 0 and not leaving and len(active) == 2,
                    "invalid_sample")
            tick = current
            lanes = ("0", "3") if kind == "pair" else (fields.pop(0),) * 2
            first, p, second, q = fields
            require({first, second} == active.keys() and routes[first] == (p, lanes[0])
                    and routes[second] == (q, lanes[1]), "stale_sample")
            if shield:
                require(kind == "pair", "expected_raknet_and_nethernet")
                shield.pair(tick, (first, p), (second, q))
            pair = tuple(next(s for s in active if active[s] == a) for a in accounts)
            samples[pair] = samples.get(pair, 0) + 1
        elif kind == "leave":
            require(leaving is None, "overlapping_leave")
            leaving = values
            require(leaving in active.values(), "unknown_leave")
            if shield:
                shield.end_pair()
        elif kind == "close":
            seq, = values
            require(seq in routes and seq != pending, "unknown_close")
            if seq in active:
                if shield:
                    shield.end_pair()
                account = active.pop(seq)
                require((leaving or take("leave")) == account, "wrong_leave")
                leaving = None
            if routes.pop(seq)[1] == "0":
                matchings = {frozenset(pair for pair in peers if pair[1] != seq) for peers in matchings}
        else:
            raise ValueError("unexpected_" + kind)
        require(matchings, "missing_raknet_peer")
    else:
        raise ValueError("missing_stop")
    require(not (routes or active or pending or leaving), "incomplete_teardown")
    take("empty")
    take("quit")
    require(next(stream, None) is None, "trailing_event")
    # One unchanged connection proves the other rejoined while it stayed online.
    pairs = list(samples)
    rejoined = [i for i in range(2) if any(a[i] != b[i] and a[1-i] == b[1-i]
                                          for a, b in zip(pairs, pairs[1:]))]
    require(rejoined, "no_rejoin_with_survivor")
    report = {"scope": "server_level_samples", "routes": [
        {"protocol": int(protocol), "transport": int(lane), "rejoined_with_survivor": i in rejoined}
        for i, (protocol, lane) in enumerate(accounts.values())], "samples_per_pair": list(samples.values())}
    if shield:
        require(shield.confirmed, "missing_paired_shield_hit_and_release")
        for route in report["routes"]:
            if route["transport"] == int(shield.lane):
                route["shield_hold_ticks"] = shield.confirmed
    return report


def require_mixed_rejoins(report, *, expected=None):
    routes = {row["transport"]: row for row in report["routes"]}
    require(routes.keys() == {0, 3}, "expected_raknet_and_nethernet")
    if expected is not None:
        require((routes[0]["protocol"], routes[3]["protocol"]) == tuple(expected),
                "unexpected_mixed_protocols")
    require(routes[0]["rejoined_with_survivor"], "missing_raknet_rejoin_with_survivor")
    require(routes[3]["rejoined_with_survivor"], "missing_nethernet_rejoin_with_survivor")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("log", type=Path)
    parser.add_argument("--require-mixed-both", action="store_true",
                        help="require each transport to reconnect while the other player remains online")
    parser.add_argument("--require-mixed-protocols", type=int, nargs=2, metavar=("RAKNET", "NETHERNET"),
                        help="require both rejoin directions with these exact protocols, in transport order")
    parser.add_argument("--require-shield-hit", choices=("raknet", "nethernet"),
                        help="verify a continuous shield block, hit and release during mixed play")
    args = parser.parse_args()
    try:
        with args.log.open(encoding="utf-8-sig") as source:
            report = verify(source, shield_transport=args.require_shield_hit)
        if args.require_mixed_both or args.require_mixed_protocols:
            require_mixed_rejoins(report, expected=args.require_mixed_protocols)
        print(json.dumps(report))
    except (OSError, ValueError) as error:
        parser.error(str(error))
