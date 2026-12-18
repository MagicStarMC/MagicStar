"""Offline evidence sanity tests with invented accounts and no network."""
from hashlib import sha256
import json
from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import check_mixed_stability as stability


class Rehearsal:
    def __init__(self, profile="translated", first="raknet", gap=5000, cycles=20,
                 add_first_rejoin_sample=True, alternate=True):
        self.text = []
        self.stamp = stability.DAY_MS - 13000
        self.tick = 0
        self.seq = 0
        self.counts = {"connect": 0, "spawn": 0, "leave": 0}
        self.handoffs = []
        self.protocols = dict(zip(stability.LANES.values(), stability.PROFILES[profile]))
        self.active = {}
        self.run = "/tmp/live-12345"
        self.log("Server", "Session ID: 00000000-0000-0000-0000-000000000008")
        self.log("Server", "Contents of server.properties: " + json.dumps({
            "level-name": "live-live-12345", "online-mode": "true", "allow-list": "true",
            "enable-lan-visibility": "false", "max-players": "2",
            "server-port": "19132", "server-portv6": "19133", "transport": "nethernet",
        }))
        self.log("Server", "Server started in 1s")
        self.join(first)
        self.join("nethernet" if first == "raknet" else "raknet")
        self.log("Server", "There are 2/2 players online:")
        self.sample()
        for _ in range(360):
            self.advance(gap)
            self.tick += 80
            self.sample()
        self.first_rejoin_pair = None
        for n in range(cycles):
            lane = "nethernet" if n % 2 and alternate else "raknet"
            self.leave(lane)
            self.join(lane)
            if n or add_first_rejoin_sample:
                self.sample()
                if n == 0:
                    self.first_rejoin_pair = len(self.text) - 1
        self.leave("raknet")
        self.leave("nethernet")
        self.log("Server", "Stopping server...")
        self.text.append("Quit correctly")

    def advance(self, ms):
        self.stamp += ms

    def log(self, kind, msg):
        self.stamp += 1
        s, ms = divmod(self.stamp % stability.DAY_MS, 1000)
        h, s = divmod(s, 3600)
        m, s = divmod(s, 60)
        self.text.append(f"{h:02}:{m:02}:{s:02}.{ms:03} IFO [{kind}] {msg}")

    def join(self, lane):
        self.seq += 1
        seq, protocol = self.seq, self.protocols[lane]
        rak = lane == "raknet"
        xuid, pfid = (111, "A123") if rak else (555, "B456")
        self.active[lane] = seq, xuid, pfid
        self.log("MagicStar", f"MagicStar ingress status=bind sequence={seq} protocol={protocol} transport={0 if rak else 3}")
        if protocol != "2225":
            self.log("MagicStar", f"MagicStar latest_login stage=native_forward sequence={seq} protocol={protocol} native_protocol=2225")
            self.handoffs.append({"protocol": int(protocol), "sequence": seq})
        self.log("Server", f"Player connected: mock-{lane}, xuid: {xuid}")
        self.log("MagicStar", f"MagicStar world_encryption sequence={seq} protocol={protocol} "
                              f"transport={0 if rak else 3} bedrock=active")
        self.log("Server", f"Player Spawned: mock-{lane} xuid: {xuid}, pfid: {pfid}")
        self.counts["connect"] += 1
        self.counts["spawn"] += 1

    def leave(self, lane):
        seq, xuid, pfid = self.active.pop(lane)
        if lane == "nethernet":
            self.log("MagicStar", f"MagicStar ingress status=close sequence={seq}")
        self.log("Server", f"Player disconnected: mock-{lane}, xuid: {xuid}, pfid: {pfid}")
        if lane == "raknet":
            self.log("MagicStar", f"MagicStar ingress status=close sequence={seq}")
        self.counts["leave"] += 1

    def sample(self):
        self.tick += 20
        self.log("MagicStar", f"MagicStar mixed_players tick={self.tick} raknet_sequence={self.active['raknet'][0]} "
                              f"raknet_protocol={self.protocols['raknet']} nethernet_sequence={self.active['nethernet'][0]} "
                              f"nethernet_protocol={self.protocols['nethernet']}")

    def data(self):
        raw = ("\n".join(self.text) + "\n").encode()
        receipt = {
            "run": self.run, "liveLogSha256": sha256(raw).hexdigest(), "ports": [19132, 19133],
            "environment": {"MAGICSTAR_MIXED_PLAYER_OBSERVATION": "isolated"},
            "nativeLoginHandoffs": self.handoffs, "exitCode": 0,
            "nativeConnections": self.counts["connect"], "nativeSpawns": self.counts["spawn"],
            "nativeDisconnects": self.counts["leave"], "maxPlayers": 2, "allowlistEntries": 2,
            **dict.fromkeys(("success", "onlineMode", "ready", "normalStopLogged", "baseFilesRestored",
                             "portsReleased", "otherEndpointsEqual"), True),
        }
        return raw, receipt


class StabilityTests(unittest.TestCase):
    def reject(self, reason, rehearsal, **updates):
        raw, receipt = rehearsal.data()
        receipt.update(updates)
        with self.assertRaisesRegex(stability.Unverified, reason):
            stability.verify(raw, receipt, "translated", "raknet")

    def test_explicit_profiles_and_first_orders_with_midnight_rollover(self):
        for profile in stability.PROFILES:
            for first in stability.LANES.values():
                with self.subTest(profile=profile, first=first):
                    case = Rehearsal(profile, first, gap=4999)
                    report = stability.verify(*case.data(), profile, first)
                    self.assertEqual(report["verified_reconnects"], {"nethernet": 10, "raknet": 10})
                    self.assertEqual(report["encrypted_joins"], {"nethernet": 11, "raknet": 11})
                    self.assertEqual(report["protocols"], {k: int(v) for k, v in case.protocols.items()})
                    self.assertGreaterEqual(report["continuous_pair_seconds"], 1800)
                    self.assertEqual(report["scope"], "server_side_lifecycle_only")
                    self.assertNotIn("xuid", json.dumps(report))
                    self.assertNotIn("pfid", json.dumps(report))

    def test_profile_pairs_follow_transport_allowlists(self):
        pairs = {name for name in stability.PROFILES if "/" in name}
        self.assertEqual(len(pairs), 46)
        self.assertIn("685/2225", pairs)
        self.assertIn("898/2259", pairs)
        self.assertNotIn("2259/2225", pairs)
        self.assertNotIn("898/2193", pairs)
        self.assertEqual(stability.PROFILES["native"], stability.PROFILES["2225/2225"])
        self.assertEqual(stability.PROFILES["translated"], stability.PROFILES["2193/2259"])
        with self.assertRaisesRegex(stability.Unverified, "wrong_transport_protocol"):
            stability.verify(*Rehearsal("898/2259", gap=4999).data(), "819/2259", "raknet")

    def test_every_initial_and_returning_player_requires_encryption(self):
        for seq in (1, 2, 3, 4, 21, 22):
            for state in (None, "inactive", "absent"):
                with self.subTest(seq=seq, state=state):
                    case = Rehearsal(gap=4999)
                    i = next(i for i, line in enumerate(case.text) if f"world_encryption sequence={seq} " in line)
                    if state is None:
                        del case.text[i]
                        self.reject("missing_bedrock_encryption", case)
                    else:
                        case.text[i] = case.text[i].replace("bedrock=active", f"bedrock={state}")
                        self.reject("bedrock_encryption_not_active", case)

    def test_encryption_cannot_be_reused_or_reassigned(self):
        for old, new in (("sequence=3 ", "sequence=1 "), ("protocol=2193", "protocol=2225"),
                         ("transport=0", "transport=3")):
            case = Rehearsal(gap=4999)
            i = next(i for i, line in enumerate(case.text) if "world_encryption sequence=3 " in line)
            case.text[i] = case.text[i].replace(old, new)
            self.reject("unexpected_encryption_binding", case)
        case = Rehearsal(gap=4999)
        i = next(i for i, line in enumerate(case.text) if "world_encryption sequence=4 " in line)
        case.text.insert(i, case.text[i])
        self.reject("duplicate_encryption_observation", case)
        for offset, reason in ((-1, "unexpected_encryption_binding"), (1, "missing_bedrock_encryption")):
            case = Rehearsal(gap=4999)
            i = next(i for i, line in enumerate(case.text) if "world_encryption sequence=4 " in line)
            first = min(i, i + offset)
            left, right = case.text[first:first + 2]
            case.text[first:first + 2] = [left[:12] + right[12:], right[:12] + left[12:]]
            self.reject(reason, case)

    def test_reconnect_target_and_cadence_are_independent(self):
        self.reject("too_few_witnessed_reconnects", Rehearsal(gap=4999, cycles=19))
        self.reject("insufficient_continuous_overlap", Rehearsal(gap=5001))
        self.reject("missing_or_replaced_surviving_peer", Rehearsal(gap=4999, alternate=False))
        self.reject("wrong_reconnect_survivor", Rehearsal(gap=4999, add_first_rejoin_sample=False))

    def test_exact_current_pair_and_confirmed_teardown(self):
        stale = Rehearsal(gap=4999)
        n = stale.first_rejoin_pair
        stale.text[n] = stale.text[n].replace("raknet_sequence=3 ", "raknet_sequence=1 ")
        self.reject("stale_or_ambiguous_pair", stale)
        close_missing = Rehearsal(gap=4999)
        close_missing.text = [line for line in close_missing.text if not line.endswith("status=close sequence=1")]
        self.reject("ambiguous_or_reused_binding", close_missing)

    def test_old_one_player_cannot_hide_disconnected_survivor(self):
        case = Rehearsal(gap=4999)
        n = case.first_rejoin_pair
        line = case.text[n]
        seq = "2"
        close = line.split(" IFO ", 1)[0] + f" IFO [MagicStar] MagicStar ingress status=close sequence={seq}"
        case.text.insert(n, close)
        self.reject("pair_without_two_live_peers", case)

    def test_mode_digest_and_original_auth_check(self):
        good = Rehearsal(gap=4999)
        self.reject("wrong_log_digest", good, liveLogSha256="0" * 64)
        self.reject("isolated_online_run_not_confirmed", good, onlineMode=False)
        self.reject("wrong_first_transport", Rehearsal(first="nethernet", gap=4999))
        self.reject("wrong_transport_protocol", Rehearsal(profile="native", gap=4999))
        unverified = Rehearsal(gap=4999)
        unverified.text = [line for line in unverified.text if "native_forward sequence=1 " not in line]
        self.reject("invalid_native_connect", unverified)

    def test_tick_gaps_and_broken_event_envelope_are_unverified(self):
        broken = Rehearsal(gap=4999)
        index = next(n for n, line in enumerate(broken.text) if "Player Spawned:" in line)
        broken.text[index] = broken.text[index].replace(" IFO ", " INFO ")
        self.reject("unrecognized_lifecycle_log_envelope", broken)
        gap = Rehearsal(gap=4999)
        prefix, tick_add = "MagicStar mixed_players tick=", 120
        lines = []
        for line in gap.text:
            if prefix in line:
                a, rest = line.split(prefix, 1)
                tick, suffix = rest.split(" ", 1)
                line = f"{a}{prefix}{int(tick) + tick_add} {suffix}"
                tick_add += 120
            lines.append(line)
        gap.text = lines
        self.reject("insufficient_continuous_overlap", gap)

    def test_list_cannot_contradict_live_pair(self):
        case = Rehearsal(gap=4999)
        i = next(i for i, line in enumerate(case.text) if "mixed_players" in line)
        case.text.insert(i, case.text[i][:12] + " IFO [Server] There are 1/2 players online:")
        self.reject("contradictory_player_list", case)

    def test_single_millisecond_backstep_not_a_midnight_rollover(self):
        bad = Rehearsal(gap=4999)
        i = next(i for i, line in enumerate(bad.text) if "mixed_players" in line)
        bad.text[i] = "23:59:45.000" + bad.text[i][12:]
        self.reject("nonmonotonic_timestamp", bad)


if __name__ == "__main__":
    unittest.main()
