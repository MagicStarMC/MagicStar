import json
from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from check_mixed_reconnect import LANE_PROTOCOLS, verify


def fixture(routes=((0, 2193), (3, 2259)), probe_protocols=LANE_PROTOCOLS["0"]):
    server = "12:00:00.000 IFO [Server] "
    plugin = "12:00:00.000 IFO [MagicStar] MagicStar "
    peer = plugin + "dual_transport status=peer_"
    props = {"online-mode": "true", "allow-list": "true", "transport": "nethernet", "max-players": "2"}
    yield server + "Session ID: 12345678-1234-1234-1234-123456789abc"
    yield server + "Contents of server.properties: " + json.dumps(props)
    yield server + "Server started in 3 seconds"
    seq = 0
    for lane, version in routes:
        for attempt in range(2):
            seq += 1
            if lane == 0:
                yield peer + "attached slot=0"
            route = f"sequence={seq} protocol={version} transport={lane}"
            yield plugin + "ingress status=bind " + route
            if version != 2225:
                yield plugin + f"latest_login stage=native_forward sequence={seq} protocol={version} native_protocol=2225"
            yield server + "Player connected: Test, xuid: 123"
            yield plugin + "world_encryption " + route + " bedrock=active"
            yield server + "Player Spawned: Test xuid: 123, pfid: abc"
            close = plugin + f"ingress status=close sequence={seq}"
            if not attempt:
                slot = 1 if lane == 0 else 0
                for protocol in sorted(probe_protocols):
                    seq += 1
                    yield peer + f"attached slot={slot}"
                    yield plugin + f"ingress status=bind sequence={seq} protocol={protocol} transport=0"
                    yield plugin + f"ingress status=close sequence={seq}"
                    yield peer + f"retired slot={slot}"
            yield server + "Player disconnected: Test, xuid: 123, pfid: abc"
            yield close
            if lane == 0:
                yield peer + "retired slot=0"
    yield server + "Stopping server..."
    yield plugin + "ingress status=stop count=0"
    yield "Quit correctly"


def probe_transcript():
    protocols = sorted(LANE_PROTOCOLS["0"])
    return "\n".join(
        [f"fixture.go:1: {p} NetworkSettings received; no Login sent" for p in protocols]
        + [f"--- PASS: TestLabCoexistence/{p} (1s)" for p in protocols] + ["PASS"])


def kick_fixture(lane=3, protocol=2259):
    log = [line.replace("Test", "Fixture Player") for line in fixture([(lane, protocol)])]
    first_leave = next(i for i, line in enumerate(log) if "Player disconnected:" in line)
    log[first_leave:first_leave] = [
        "12:00:00.000 IFO [Server] There are 1/2 players online:",
        "12:00:00.000 IFO [Server] Kicked Fixture Player from the game: 'MagicStar reconnect test'",
    ]
    return log


def shield_trace(lane=3, protocol=2259):
    log = list(fixture([(lane, protocol)]))
    where = next(i for i, line in enumerate(log) if "Player Spawned" in line) + 1
    samples = []
    for tick in [*range(10, 30), 40]:
        samples.append(
            f"12:00:00.000 IFO [MagicStar] MagicStar shield_state tick={tick} sequence=1 protocol={protocol} "
            f"transport={lane} main=false offhand=true raising=false blocking={'true' if tick < 40 else 'false'} "
            f"blocked={'true' if tick == 20 else 'false'} damaged=false")
    log[where:where] = samples
    return log, where


class ShieldReconnectTests(unittest.TestCase):
    def test_encrypted_hold_on_each_lane(self):
        for lane, protocol in ((0, 685), (0, 2193), (3, 2225), (3, 2259)):
            log, _ = shield_trace(lane, protocol)
            options = {"nethernet_only": [protocol]} if lane else {"raknet_protocols": [protocol]}
            report = verify(log, require_shield_hit=True, **options)
            self.assertEqual(report["routes"][0]["shield_hold_ticks"], 20)
            self.assertNotIn("shield_hold_ticks", verify(log, **options)["routes"][0])
        log, where = shield_trace()
        log[where + 10] = log[where + 10].replace("blocked=true damaged=false", "blocked=false damaged=true")
        log.insert(where + 20, log[where+20].replace("tick=40", "tick=30").replace("damaged=false", "damaged=true"))
        self.assertEqual(verify(log, nethernet_only=[2259], require_shield_hit=True)["spawns"], 2)

    def test_release_cannot_skip_a_heartbeat(self):
        log, start = shield_trace()
        log[start + 20] = log[start + 20].replace("tick=40 ", "tick=60 ")
        with self.assertRaisesRegex(ValueError, "missing_continuous_shield"):
            verify(log, nethernet_only=[2259], require_shield_hit=True)

        # A fresh, complete block on this connection can still qualify.
        retry = [line.replace(f"tick={tick} ", f"tick={tick + 60} ")
                 for tick, line in enumerate(log[start:start + 20], 10)]
        retry.append(log[start + 20].replace("tick=60 ", "tick=100 "))
        log[start + 21:start + 21] = retry
        report = verify(log, nethernet_only=[2259], require_shield_hit=True)
        self.assertEqual(report["routes"][0]["shield_hold_ticks"], 20)

    def test_require_live_continuous_hold(self):
        log, start = shield_trace()
        for i in range(21):
            with self.subTest(omitted=i), self.assertRaises(ValueError):
                verify(log[:start+i] + log[start+i+1:], nethernet_only=[2259], require_shield_hit=True)
        with self.assertRaisesRegex(ValueError, "invalid_shield_heartbeat"):
            verify([line.replace("tick=40", "tick=41") for line in log], nethernet_only=[2259], require_shield_hit=True)
        for old, new in (("sequence=1", "sequence=2"), ("protocol=2259", "protocol=2225"),
                         ("transport=3", "transport=0"), ("offhand=true", "offhand=false"),
                         ("main=false", "main=true"), ("tick=20", "tick=19"),
                         ("blocking=true", "blocking=false"), ("blocked=true", "blocked=false")):
            changed = log.copy()
            changed[start+10] = changed[start+10].replace(old, new)
            with self.subTest(field=old), self.assertRaises(ValueError):
                verify(changed, nethernet_only=[2259], require_shield_hit=True)
        for hit in (0, 19):
            changed = log.copy()
            changed[start+10] = changed[start+10].replace("blocked=true", "blocked=false")
            changed[start+hit] = changed[start+hit].replace("blocked=false", "blocked=true")
            with self.subTest(hit=hit), self.assertRaises(ValueError):
                verify(changed, nethernet_only=[2259], require_shield_hit=True)

    def test_reject_samples_outside_visit(self):
        log, start = shield_trace()
        end = next(i for i, line in enumerate(log) if "Player disconnected" in line)
        for index in (start-1, end+1, len(log)):
            changed = log.copy()
            changed.insert(index, changed[start+20].replace("tick=40", "tick=60"))
            with self.subTest(index=index), self.assertRaises(ValueError):
                verify(changed, nethernet_only=[2259], require_shield_hit=True)


def exchange_trace():
    plugin = "12:00:00.000 IFO [MagicStar] MagicStar "
    offhand = "main=false offhand=true"
    main = "main=true offhand=false"
    hands = (offhand, main, offhand)
    visit = 0
    for line in fixture(((3, 2259),)):
        yield line
        if "Server started" in line:
            yield plugin + "offhand_preflight take=verified put=verified"
        if "Player Spawned" not in line:
            continue
        seq = 1 + visit * (1 + len(LANE_PROTOCOLS["0"]))
        start = 20 + 60 * visit

        def idle(tick, hand):
            return (plugin + f"shield_state tick={tick} sequence={seq} protocol=2259 transport=3 {hand} "
                    "raising=false blocking=false blocked=false damaged=false")

        yield idle(start, hands[visit])
        yield (plugin + f"swap_offhand sequence={seq} protocol=2259 packet_id=144 disposition=removed "
               "item_interaction=false stack_request=false capture=ready")
        yield plugin + f"offhand_trial sequence={seq} stage=submitted"
        yield idle(start + 20, hands[visit+1])
        yield idle(start + 40, hands[visit+1])
        visit += 1


class ShieldExchangeTests(unittest.TestCase):
    def verify_exchange(self, log):
        return verify(log, nethernet_only=[2259], probes=[probe_transcript()], require_offhand_roundtrip=True)

    def test_server_roundtrip_is_optional_and_independent_of_hit(self):
        log = list(exchange_trace())
        report = self.verify_exchange(log)
        self.assertTrue(report["routes"][0]["server_shield_roundtrip"])
        self.assertTrue(report["probe_replies_checked"])
        self.assertNotIn("server_shield_roundtrip", verify(log, nethernet_only=[2259])["routes"][0])
        with self.assertRaisesRegex(ValueError, "missing_continuous_shield_hit"):
            verify(log, nethernet_only=[2259], require_offhand_roundtrip=True, require_shield_hit=True)
        for route in ({}, {"nethernet_only": [2225]}, {"raknet_protocols": [2193]}):
            with self.subTest(route=route), self.assertRaisesRegex(ValueError, "swap_requires"):
                verify(log, require_offhand_roundtrip=True, **route)

    def test_no_missing_or_duplicate_swap_events(self):
        log = list(exchange_trace())
        for i, line in enumerate(log):
            if not any(part in line for part in ("offhand_preflight", "shield_state", "swap_offhand", "offhand_trial")):
                continue
            for copies in (0, 2):
                with self.subTest(index=i, copies=copies), self.assertRaises(ValueError):
                    self.verify_exchange(log[:i] + [line] * copies + log[i+1:])

    def test_reject_wrong_hand_route_or_submission(self):
        log = list(exchange_trace())
        for marker, old, new in (
            ("offhand_preflight", "put=verified", "put=omitted_stack_id"),
            ("swap_offhand", "capture=ready", "capture=ineligible"),
            ("swap_offhand", "item_interaction=false", "item_interaction=true"),
            ("swap_offhand", "stack_request=false", "stack_request=true"),
            ("swap_offhand", "sequence=1 ", "sequence=2 "),
            ("offhand_trial", "stage=submitted", "stage=hands_changed"),
            ("offhand_trial", "sequence=1 ", "sequence=2 "),
            ("tick=40 ", "main=true", "main=false"),
            ("tick=60 ", "offhand=false", "offhand=true"),
            ("tick=80 ", "main=true offhand=false", "main=false offhand=true"),
            ("tick=80 ", "tick=80 ", "tick=20 "),
            ("tick=100 ", "protocol=2259", "protocol=2225"),
            ("tick=120 ", "transport=3", "transport=0"),
            ("tick=120 ", "blocking=false", "blocking=true"),
        ):
            changed = [row.replace(old, new) if marker in row else row for row in log]
            with self.subTest(marker=marker, field=old):
                self.assertNotEqual(log, changed)
                with self.assertRaises(ValueError):
                    self.verify_exchange(changed)

    def test_never_borrow_evidence_from_outside_the_visit(self):
        log = list(exchange_trace())
        press = next(i for i, row in enumerate(log) if "swap_offhand" in row)
        spawn = next(i for i, row in enumerate(log) if "Player Spawned" in row)
        leave = next(i for i, row in enumerate(log) if "Player disconnected" in row)
        for src, dst in ((press, press+1), (press-1, spawn), (press+3, leave), (press+3, len(log))):
            changed = log.copy()
            changed.insert(dst, changed.pop(src))
            with self.subTest(src=src, dst=dst), self.assertRaises(ValueError):
                self.verify_exchange(changed)


class MixedReconnectTests(unittest.TestCase):
    def test_numeric_playfab_identity_across_reconnect_and_departures(self):
        log = list(fixture([(0, 2193)], ()))
        events = [i for i, line in enumerate(log) if "pfid: " in line]
        for i, pfid in zip(events, ("abc", "0AbC", "00ABC", "aBc"), strict=True):
            log[i] = log[i].replace("pfid: abc", f"pfid: {pfid}")
        self.assertEqual(verify(log, sequential_raknet=[2193])["spawns"], 2)
        for i in events:
            with self.subTest(event=i), self.assertRaises(ValueError):
                changed = log.copy()
                changed[i] = log[i].rsplit(" ", 1)[0] + " 00DEF"
                verify(changed, sequential_raknet=[2193])
        with self.assertRaisesRegex(ValueError, "changed_account"):
            second = events[1] + 1
            verify(log[:second] + [line.replace("xuid: 123", "xuid: 456") for line in log[second:]],
                   sequential_raknet=[2193])
        with self.assertRaisesRegex(ValueError, "invalid_spawn_identity"):
            verify((line.replace("pfid: abc", "pfid: 000") for line in fixture([(0, 2193)], ())),
                   sequential_raknet=[2193])

    def test_sequential_native_and_translated(self):
        plan = [2225, 898]
        log = list(fixture([(0, p) for p in plan], ()))
        i = next(i for i, line in enumerate(log) if "Player disconnected:" in line)
        log[i], log[i+1] = log[i+1], log[i]
        report = verify(log, sequential_raknet=plan)
        self.assertEqual(report["spawns"], 4)
        self.assertEqual(report["overlapping_probe_bindings"], 0)
        self.assertFalse(report["probe_replies_checked"])
        with self.assertRaises(ValueError):
            verify(log, plan)
        with self.assertRaises(ValueError):
            verify(log, probes=[], sequential_raknet=plan)
        for change in (log[i], log[i+1].replace("abc", "def"), log[i].replace("=1", "=2")):
            with self.assertRaises(ValueError):
                verify(log[:i+1] + [change] + log[i+2:], sequential_raknet=plan)
        with self.assertRaises(ValueError):
            verify([line for line in log if "world_encryption sequence=1 " not in line], sequential_raknet=plan)

    def test_rehearsal(self):
        report = verify(fixture())
        self.assertEqual(report["overlapping_probe_bindings"], 46)
        self.assertEqual(report["spawns"], 4)
        self.assertNotIn("123", json.dumps(report))

    def test_nethernet_reconnect_requires_full_sweep(self):
        log = list(fixture([(3, 2259)]))
        report = verify(log, nethernet_only=[2259])
        self.assertEqual(report["routes"], [{"transport": 3, "protocol": 2259}])
        self.assertEqual(report["overlapping_probe_bindings"], 23)
        self.assertEqual(report["spawns"], 2)
        for plan in (None, [], [2225], [2259, 2259]):
            with self.subTest(plan=plan), self.assertRaises(ValueError):
                verify(log, nethernet_only=plan)
        for invalid in (fixture([(3, 2259)], ()), fixture([(0, 2225)]),
                        [line.replace("retired slot=0", "retired slot=1") for line in log],
                        [line for line in log if "world_encryption sequence=25 " not in line]):
            with self.assertRaises(ValueError):
                verify(invalid, nethernet_only=[2259])
        with self.assertRaises(ValueError):
            verify(log, [2225], nethernet_only=[2259])

    def test_failed_secondary_requires_two_encrypted_nethernet_spawns(self):
        base = list(fixture([(3, 2259)], ()))
        warning = ("12:00:00.000 WRN [MagicStar] MagicStar dual_transport "
                   "status=unavailable reason=secondary_start primary=unchanged")
        bound = "12:00:00.000 IFO [MagicStar] MagicStar dual_transport status=loopback_bound port=19132"
        log = base[:3] + [warning] + base[3:]
        report = verify(log, fallback_nethernet=2259)
        self.assertEqual(report["spawns"], 2)
        self.assertEqual(report["overlapping_probe_bindings"], 0)
        self.assertEqual(report["scope"], "nethernet_reconnect_after_secondary_failure")
        for status in ("ipv4_bound", "lan_bound"):
            with self.subTest(status=status), self.assertRaisesRegex(ValueError, "conflicting_secondary_state"):
                verify(log + [bound.replace("loopback_bound", status)], fallback_nethernet=2259)
        for invalid in (base, log[:3] + [bound] + log[3:], log + [bound], log + [warning],
                        log + [warning.replace("unavailable", "cleanup_pending")],
                        [line for line in log if "world_encryption sequence=2 " not in line],
                        [line.replace("transport=3", "transport=0") for line in log]):
            with self.assertRaises(ValueError):
                verify(invalid, fallback_nethernet=2259)
        with self.assertRaises(ValueError):
            verify(log, fallback_nethernet=2259, probes=[])

    def test_sibling_reuse_during_native_drain(self):
        log = list(fixture([(3, 2259)]))
        i = next(i for i, line in enumerate(log) if "retired slot=0" in line)
        first = log.pop(i)
        log[i] = log[i].replace("slot=0", "slot=1")
        log[i+3] = log[i+3].replace("slot=0", "slot=1")
        for offset in range(5):
            with self.subTest(offset=offset):
                ordered = log[:i+offset] + [first] + log[i+offset:]
                self.assertEqual(verify(ordered, nethernet_only=[2259])["spawns"], 2)
        for invalid in (log, log[:i+5] + [first] + log[i+5:],
                        log[:i-1] + [first] + log[i-1:], log[:i] + [first, first] + log[i:]):
            with self.assertRaises(ValueError):
                verify(invalid, nethernet_only=[2259])

    def test_raknet_switch_requires_exact_order(self):
        log = list(fixture([(0, 2168), (0, 1001)]))
        self.assertEqual(verify(log, [2168, 1001])["spawns"], 4)
        for plan in (None, [2168], [1001, 2168], []):
            with self.subTest(plan=plan), self.assertRaises(ValueError):
                verify(log, plan)

    def test_probe_replies_match_server_order(self):
        transcript = probe_transcript()
        self.assertTrue(verify(fixture(), probes=[transcript, transcript])["probe_replies_checked"])
        for probes in ([transcript], [transcript, transcript.replace("685", "686")],
                       [transcript, transcript[:-4]], [transcript, transcript + "\n--- FAIL"]):
            with self.assertRaises(ValueError):
                verify(fixture(), probes=probes)

    def test_native_kick_then_encrypted_reconnect(self):
        for lane, protocol, route in ((3, 2259, {"nethernet_only": [2259]}), (0, 2225, {"raknet_protocols": [2225]})):
            with self.subTest(lane=lane):
                log = kick_fixture(lane, protocol)
                report = verify(log, **route, require_kick=True, probes=[probe_transcript()])
                self.assertEqual(report["scope"], "single_account_encrypted_kick_reconnect")
                self.assertEqual(report["spawns"], 2)
                self.assertEqual(report["overlapping_probe_bindings"], 23)
                self.assertTrue(report["probe_replies_checked"])
                for private in ("Fixture Player", "123", "abc", "MagicStar reconnect test"):
                    self.assertNotIn(private, json.dumps(report))
                self.assertEqual(verify(log, **route)["scope"], "single_account_sequential_encrypted_reconnect")

    def test_kick_allows_one_empty_list_after_final_retirement(self):
        empty = "12:00:00.000 IFO [Server] There are 0/2 players online:"
        for lane, protocol, route in ((3, 2259, {"nethernet_only": [2259]}), (0, 819, {"raknet_protocols": [819]})):
            log = kick_fixture(lane, protocol)
            stop = next(i for i, line in enumerate(log) if "Stopping server" in line)
            log.insert(stop, empty)
            self.assertEqual(verify(log, **route, require_kick=True)["spawns"], 2)
            for i, message in ((stop, empty), (stop-1, empty), (stop, empty.replace("0/2", "1/2"))):
                with self.assertRaises(ValueError):
                    verify(log[:i] + [message] + log[i:], **route, require_kick=True)

    def test_kick_requires_one_probed_route(self):
        for route in ({}, {"nethernet_only": [2259, 2259]}, {"raknet_protocols": [2225, 898]},
                      {"sequential_raknet": [2225]}, {"fallback_nethernet": 2259}):
            with self.subTest(route=route), self.assertRaisesRegex(ValueError, "kick_requires_single_probe_route"):
                verify([], **route, require_kick=True)

    def test_kick_rejects_incomplete_or_misordered_evidence(self):
        log = kick_fixture()
        i = next(i for i, line in enumerate(log) if "There are " in line)
        online, kick = log[i:i+2]
        before, after = log[:i], log[i+2:]
        for evidence in ([], [online], [kick], [kick, online], [online, online, kick], [online, kick, kick],
                         [online.replace("1/2", "2/2"), kick], [online.replace("[Server]", "[MagicStar]"), kick],
                         [online, kick.replace("[Server]", "[MagicStar]")], [online, kick.replace("IFO", "WRN")],
                         [online, kick.replace("Fixture Player", "Other Player")],
                         [online, kick.replace("reconnect test", "other reason")], [online, kick + " extra"]):
            with self.subTest(evidence=evidence), self.assertRaises(ValueError) as error:
                verify(before + evidence + after, nethernet_only=[2259], require_kick=True)
            self.assertNotIn("Player", str(error.exception))
        for invalid in (
            before[:-1] + [online, kick, before[-1]] + after,
            before + [online, after[0], kick] + after[1:],
            before + [online, after[1], kick, after[0]] + after[2:],
            log[:-5] + [kick] + log[-5:],
            log + [kick],
            [line for line in log if "world_encryption sequence=25 " not in line],
            [line.replace("bedrock=active", "bedrock=inactive") for line in log],
            [line.replace("pfid: abc", "pfid: def") if "Player Spawned:" in line else line for line in log],
        ):
            with self.assertRaises(ValueError):
                verify(invalid, nethernet_only=[2259], require_kick=True)
        with self.assertRaises(ValueError):
            verify(log, nethernet_only=[2259], require_kick=True, probes=[probe_transcript()[:-4]])

    def test_invalid_evidence(self):
        log = "\n".join(fixture())
        for old, new in [
            ("bedrock=active", "bedrock=inactive"),
            ("world_encryption", "missing"),
            ("sequence=2 ", "sequence=1 "),
            ("protocol=686 ", "protocol=685 "),
            ("retired slot=1", "retired slot=0"),
            ("pfid: abc", "pfid: def"),
            ('"online-mode": "true"', '"online-mode": "false"'),
            ("count=0", "count=1"),
            ("Quit correctly", ""),
        ]:
            with self.subTest(old=old), self.assertRaises(ValueError):
                verify(log.replace(old, new, 1).splitlines())
