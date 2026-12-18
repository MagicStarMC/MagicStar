import json
from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from check_pair_rejoins import require_mixed_rejoins, verify


def fixture(rejoins=(0,), lanes=(0, 3)):
    server = "12:00:00.000 IFO [Server] "
    plugin = "12:00:00.000 IFO [MagicStar] MagicStar "
    peer = plugin + "dual_transport status=peer_"
    yield server + "Session ID: 12345678-1234-1234-1234-123456789abc"
    yield server + "Contents of server.properties: " + json.dumps({
        "online-mode": "true", "allow-list": "true", "max-players": "2", "transport": "nethernet"})
    yield server + "Server started in 3 seconds"

    sessions = [1, 2]
    protocols = [version if lane == 0 else 2259 for lane, version in zip(lanes, (2193, 898), strict=True)]
    accounts = [123, 456]

    def join(player):
        seq, protocol, lane, account = sessions[player], protocols[player], lanes[player], accounts[player]
        if lane == 0:
            yield peer + f"attached slot={player}"
        route = f"sequence={seq} protocol={protocol} transport={lane}"
        yield plugin + "ingress status=bind " + route
        yield plugin + f"latest_login stage=native_forward sequence={seq} protocol={protocol} native_protocol=2225"
        yield server + f"Player connected: Test, xuid: {account}"
        yield plugin + "world_encryption " + route + " bedrock=active"
        yield server + f"Player Spawned: Test xuid: {account}, pfid: a{account}"

    def leave(player):
        seq, account = sessions[player], accounts[player]
        yield server + f"Player disconnected: Test, xuid: {account}, pfid: a{account}"
        yield plugin + f"ingress status=close sequence={seq}"
        if lanes[player] == 0:
            yield peer + f"retired slot={player}"

    yield from join(0)
    yield from join(1)
    for index, player in enumerate((*rejoins, None), 1):
        if lanes[0] == lanes[1]:
            (first, p), (second, q) = sorted(zip(sessions, protocols))
            yield plugin + (f"same_transport_players tick={index * 20} transport={lanes[0]} "
                            f"first_sequence={first} first_protocol={p} second_sequence={second} second_protocol={q}")
        else:
            rak, nether = lanes.index(0), lanes.index(3)
            yield plugin + (f"mixed_players tick={index * 20} raknet_sequence={sessions[rak]} "
                            f"raknet_protocol={protocols[rak]} nethernet_sequence={sessions[nether]} "
                            f"nethernet_protocol={protocols[nether]}")
        if player is not None:
            yield from leave(player)
            sessions[player] = index + 2
            yield from join(player)
    yield from leave(0)
    yield from leave(1)
    yield server + "Stopping server..."
    yield plugin + "ingress status=stop count=0"
    yield "Quit correctly"


def shield_fixture(lane=3):
    log = list(fixture((0, 1)))
    index = next(i for i, line in enumerate(log) if "mixed_players tick=20 " in line)
    pair = log[index]
    route = {0: "sequence=1 protocol=2193 transport=0", 3: "sequence=2 protocol=2259 transport=3"}

    def sample(tick, player, blocking, blocked):
        return (f"12:00:00.000 IFO [MagicStar] MagicStar shield_state tick={tick} {route[player]} "
                f"main=false offhand=true raising=false blocking={blocking} blocked={blocked} damaged=false")

    interval = [sample(tick, lane, "true", "true" if tick == 36 else "false") for tick in range(21, 41)]
    interval += [sample(40, 3 - lane, "false", "false"), pair.replace("tick=20 ", "tick=40 "),
                 sample(60, lane, "false", "false"), pair.replace("tick=20 ", "tick=60 ")]
    later = [line.replace("tick=40 ", "tick=80 ").replace("tick=60 ", "tick=100 ")
             for line in log[index+1:]]
    return log[:index+1] + interval + later


class PairRejoins(unittest.TestCase):
    def test_paired_shield_hit_both_lanes(self):
        for lane, name in ((0, "raknet"), (3, "nethernet")):
            log = shield_fixture(lane)
            report = verify(log, shield_transport=name)
            require_mixed_rejoins(report)
            self.assertEqual(report["samples_per_pair"], [3, 1, 1])
            for route in report["routes"]:
                self.assertEqual(route.get("shield_hold_ticks"), 20 if route["transport"] == lane else None)
            self.assertNotIn("shield_hold_ticks", json.dumps(verify(log)))
            with self.assertRaisesRegex(ValueError, "missing_paired_shield"):
                verify(log, shield_transport="nethernet" if lane == 0 else "raknet")

    def test_paired_shield_requires_a_complete_hold_and_release(self):
        log = shield_fixture()
        for missing in ("shield_state tick=25 ", "shield_state tick=60 ", "mixed_players tick=20 ",
                        "mixed_players tick=40 ", "mixed_players tick=60 "):
            with self.subTest(missing=missing), self.assertRaises(ValueError):
                verify((line for line in log if missing not in line), shield_transport="nethernet")
        for old, new in (("sequence=2", "sequence=4"), ("protocol=2259", "protocol=898"),
                         ("transport=3", "transport=0"), ("blocked=true", "blocked=false"),
                         ("main=false offhand=true", "main=true offhand=false"), ("tick=36", "tick=35")):
            with self.subTest(field=old), self.assertRaises(ValueError):
                verify((line.replace(old, new) if "shield_state tick=36 " in line else line for line in log),
                       shield_transport="nethernet")
        with self.assertRaisesRegex(ValueError, "expected_raknet_and_nethernet"):
            verify(fixture(lanes=(0, 0)), shield_transport="raknet")

    def test_pair_heartbeat_cannot_replace_missing_shield_heartbeat(self):
        for lane, name in ((0, "raknet"), (3, "nethernet")):
            log = shield_fixture(lane)
            release = next(i for i, line in enumerate(log) if "shield_state tick=60 " in line)
            # Both players remain on the same connection at ticks 60 and 80,
            # but only tick 80 carries the target's idle shield sample.
            log.insert(release, log[release + 1])
            for i in range(release + 1, len(log)):
                for tick in (100, 80, 60):
                    log[i] = log[i].replace(f"tick={tick} ", f"tick={tick + 20} ")
            with self.subTest(lane=name), self.assertRaisesRegex(ValueError, "missing_paired_shield"):
                verify(log, shield_transport=name)
            require_mixed_rejoins(verify(log))

    def test_paired_shield_cannot_release_after_the_other_player_rejoins(self):
        log = shield_fixture()
        boundary = next(i for i, line in enumerate(log) if "mixed_players tick=40 " in line)
        release = log.pop(boundary + 1)
        log.pop(boundary + 1)
        next_pair = next(i for i, line in enumerate(log) if "mixed_players tick=80 " in line)
        log.insert(next_pair, release)
        with self.assertRaisesRegex(ValueError, "missing_paired_shield"):
            verify(log, shield_transport="nethernet")

    def test_only_one_side_rejoined(self):
        report = verify(fixture())
        self.assertEqual([row["rejoined_with_survivor"] for row in report["routes"]], [True, False])
        self.assertEqual(report["samples_per_pair"], [1, 1])
        self.assertNotIn("123", json.dumps(report))

    def test_mixed_both_requires_each_survivor(self):
        for order in ((0, 1), (1, 0)):
            report = verify(fixture(order))
            require_mixed_rejoins(report)
            self.assertEqual(report["samples_per_pair"], [1, 1, 1])
            with self.assertRaisesRegex(ValueError, "no_rejoin_with_survivor"):
                verify(line for line in fixture(order) if "tick=40 " not in line)
        for player, missing in ((0, "nethernet"), (1, "raknet")):
            with self.assertRaisesRegex(ValueError, f"missing_{missing}_rejoin"):
                require_mixed_rejoins(verify(fixture((player, player))))
        with self.assertRaisesRegex(ValueError, "expected_raknet_and_nethernet"):
            require_mixed_rejoins({"routes": [{"transport": 0, "rejoined_with_survivor": True}] * 2})

    def test_expected_protocols_follow_transport_not_join_order(self):
        for lanes, raknet in (((0, 3), 2193), ((3, 0), 898)):
            report = verify(fixture((0, 1), lanes))
            require_mixed_rejoins(report, expected=(raknet, 2259))
            for wrong in ((2259, raknet), (2225, 2259), (raknet, 2225)):
                with self.subTest(lanes=lanes, wrong=wrong), self.assertRaisesRegex(
                        ValueError, "unexpected_mixed_protocols"):
                    require_mixed_rejoins(report, expected=wrong)
        with self.assertRaisesRegex(ValueError, "missing_nethernet_rejoin"):
            require_mixed_rejoins(verify(fixture()), expected=(2193, 2259))

    def test_hex_identity_is_numeric(self):
        require_mixed_rejoins(verify(line.replace("a123", "0A123") if "disconnected" in line else line
                                     for line in fixture((0, 1))))
        with self.assertRaisesRegex(ValueError, "third_account"):
            verify(line.replace("a456", "00A123") for line in fixture())
        with self.assertRaisesRegex(ValueError, "identity"):
            verify(line.replace("a123", "0000") for line in fixture())

    def test_raknet_routes_require_attached_peers_until_close(self):
        for lanes in ((0, 3), (0, 0)):
            with self.subTest(lanes=lanes):
                log = list(fixture(lanes=lanes))
                self.assertEqual(verify(log)["samples_per_pair"], [1, 1])
                missing = "slot=1" if lanes[1] == 0 else "slot=0"
                with self.assertRaisesRegex(ValueError, "missing_raknet_peer"):
                    verify(line for line in log if missing not in line)
                close = next(i for i, line in enumerate(log) if "status=close sequence=1" in line)
                log[close], log[close+1] = log[close+1], log[close]
                with self.assertRaisesRegex(ValueError, "missing_raknet_peer"):
                    verify(log)
        self.assertEqual(verify(fixture(lanes=(3, 3)))["samples_per_pair"], [1, 1])

    def test_rejoin_while_old_peer_retires_on_sibling_slot(self):
        log = list(fixture())
        i = next(i for i, line in enumerate(log) if "retired slot=0" in line)
        retired = log.pop(i)
        log[i:] = [line.replace("slot=0", "slot=1") for line in log[i:]]
        log.insert(i + 2, retired)
        self.assertEqual(verify(log)["samples_per_pair"], [1, 1])

    def test_rejoin_needs_a_new_attachment(self):
        log = list(fixture((0, 1)))
        i = next(i for i, line in enumerate(log) if "retired slot=0" in line)
        retired, attached = log[i:i+2]
        unused = [event.replace("slot=0", "slot=1") for event in (attached, retired)]
        for between in ([], unused):
            with self.subTest(between=between), self.assertRaisesRegex(ValueError, "missing_raknet_peer"):
                verify(log[:i] + between + log[i+2:])

    def test_sibling_cannot_mask_retirement_of_live_peer(self):
        log = list(fixture())
        i = next(i for i, line in enumerate(log) if "retired slot=0" in line)
        retired = log.pop(i)
        attached = log.pop(i).replace("slot=0", "slot=1")
        log[i:] = [line.replace("slot=0", "slot=1") for line in log[i:]]
        log[i-2:i-2] = [attached, retired]
        with self.assertRaisesRegex(ValueError, "missing_raknet_peer"):
            verify(log)

    def test_two_attachments_before_bind_can_resolve_in_either_order(self):
        log = list(fixture((0, 1), lanes=(0, 0)))
        i = next(i for i, line in enumerate(log) if "attached slot=0" in line)
        j = next(i for i, line in enumerate(log) if "attached slot=1" in line)
        log.insert(i, log.pop(j))
        # Keep the same prefix. Only the first retirement reveals the mapping.
        swapped = [line.replace("slot=0", "slot=1") if "slot=0" in line else line.replace("slot=1", "slot=0")
                   for line in log[i+2:]]
        for events in (log, log[:i+2] + swapped):
            self.assertEqual(verify(events)["samples_per_pair"], [1, 1, 1])

    def test_unused_probe_can_retire_while_the_player_stays(self):
        log = list(fixture())
        i = next(i for i, line in enumerate(log) if "retired slot=0" in line)
        j = next(i for i, line in enumerate(log) if "tick=20 " in line)
        log[j:j] = [line.replace("slot=0", "slot=1") for line in (log[i+1], log[i])]
        self.assertEqual(verify(log)["samples_per_pair"], [1, 1])

    def test_level_sampling_ticks(self):
        for lanes in ((0, 3), (0, 0)):
            log = list(fixture(lanes=lanes))
            for tick in (0, 20, 41, 2**64 + 4):
                with self.subTest(lanes=lanes, tick=tick), self.assertRaises(ValueError):
                    verify(line.replace("tick=40 ", f"tick={tick} ") for line in log)
            report = verify(line.replace("tick=40 ", "tick=80 ") for line in log)
            self.assertEqual(report["samples_per_pair"], [1, 1])

    def test_reject_invalid_evidence(self):
        log = "\n".join(fixture())
        for old, new in [("bedrock=active", "bedrock=inactive"), ("retired slot=0", "retired slot=1"),
                         ("raknet_sequence=3", "raknet_sequence=1"),
                         ("pfid: a123", "pfid: b123"),
                         ("nethernet_protocol=2259", "nethernet_protocol=2225"),
                         ('"online-mode": "true"', '"online-mode": "false"'),
                         ("Quit correctly", "")]:
            with self.subTest(old=old), self.assertRaises(ValueError):
                verify(log.replace(old, new, 1).splitlines())
        with self.assertRaises(ValueError):
            verify(line for line in fixture() if "tick=40 " not in line)
