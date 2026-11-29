#!/usr/bin/env python3
"""Verify the stale-Take and setter-only control evidence in two complete BDS logs."""

import argparse
from collections import defaultdict
from enum import Enum
from hashlib import sha256
import json
from pathlib import Path
import re
import sys


PROTOCOL = 2168
LIMIT = 200
SLOT = 26
CHEST = (0, 240, 2)
BACKEND_VERSION = re.compile(r"Version: (1\.26\.60\.6)\(ProtocolVersion (2225)\) with LeviLamina-(26\.60\.[69])")
SCOPE_NOTICE = (
    "Server log observations only. Client rendering and run receipt safety require independent verification."
)
PREFIX = r"[0-9]{2}:[0-9]{2}:[0-9]{2}\.[0-9]{3} IFO "
NATIVE_LOGGER = re.compile(PREFIX + r"\[MagicStar\] (.+)")
SERVER_LOGGER = re.compile(PREFIX + r"\[Server\] (.+)")
OBSERVER = "MagicStar inventory_observer"
BIND = re.compile(r"MagicStar ingress status=bind sequence=([1-9][0-9]*) protocol=2168 transport=[0-9]+")
CONNECT = re.compile(r"Player connected: (.+), xuid: ([0-9]+)")
SPAWN = re.compile(r"Player Spawned: (.+) xuid: ([0-9]+), pfid: .+")
DISCONNECT = re.compile(r"Player disconnected: (.+), xuid: ([0-9]+), pfid: .+")
TOKEN = r"[a-z][a-z0-9_]*=[A-Za-z0-9_-]+"
FIELD_LIST = re.compile(TOKEN + r"(?: " + TOKEN + r")*")
INTEGER = re.compile(r"(?:0|-?[1-9][0-9]*)")
BASE = frozenset("stage ordinal protocol sequence packet_id".split())
IDENTITY = frozenset("request_id window slot origin".split())
STOCK = ("item_id", "count", "has_stack_id", "stack_id")
ORIGINS = {"idle", "fixture_write", "fixture_control_write", "native_request"}
NETWORK_ID_TYPES = {"ItemStackNetId", "ItemStackRequestId", "ItemStackLegacyRequestId"}
FIXTURE_STAGES = {"fixture_write_begin", "fixture_write_end", "native_request_begin", "native_request_end"}


class FixtureTrial(Enum):
    STALE = "fixture_write"
    CONTROL = "fixture_control_write"


def require(condition, message):
    if not condition:
        raise ValueError(message)


def exactly_one(rows, message):
    require(len(rows) == 1, f"{message} (observed {len(rows)})")
    return rows[0]


def matched_message(rows, prefix, pattern):
    line, message = exactly_one([(line, text) for line, text in rows if text.startswith(prefix)],
                                f"expected one {prefix} message")
    match = pattern.fullmatch(message)
    require(match, f"invalid {prefix} message on line {line}")
    return line, match.groups()


def read_session(log):
    require(log.endswith(b"\n"), "log has an unfinished last line")
    lines = log.decode("utf-8-sig").splitlines()
    require(lines and lines[-1] == "Quit correctly", "missing normal BDS exit")
    server = []
    plugin = []
    for number, line in enumerate(lines, 1):
        if match := SERVER_LOGGER.fullmatch(line):
            server.append((number, match[1]))
        if match := NATIVE_LOGGER.fullmatch(line):
            plugin.append((number, match[1]))
        elif OBSERVER in line:
            raise ValueError(f"invalid inventory observer logger on line {number}")

    start = exactly_one([line for line, message in server if message == "Starting Server"], "expected BDS startup")
    version_at, (bds_version, backend_protocol, loader_version) = matched_message(server, "Version:", BACKEND_VERSION)
    bind_at, (sequence,) = matched_message(plugin, "MagicStar ingress status=bind", BIND)
    connect_at, connected = matched_message(server, "Player connected:", CONNECT)
    spawn_at, spawned = matched_message(server, "Player Spawned:", SPAWN)
    stop_at = exactly_one([line for line, message in server if message == "Server stop requested."],
                          "expected one BDS stop request")
    require(start < version_at < bind_at < connect_at < spawn_at < stop_at and connected == spawned,
            "BDS startup, connection, spawn, or shutdown order is inconsistent")
    disconnects = [(line, message) for line, message in server if message.startswith("Player disconnected:")]
    end_at = stop_at
    if disconnects:
        disconnect_at, message = exactly_one(disconnects, "expected at most one player disconnect")
        match = DISCONNECT.fullmatch(message)
        require(match and match.groups() == spawned and spawn_at < disconnect_at, "player disconnect mismatch")
        end_at = min(disconnect_at, stop_at)
    backend = {"bdsVersion": bds_version, "protocol": int(backend_protocol), "levilaminaVersion": loader_version}
    return plugin, int(sequence), bind_at, spawn_at, end_at, backend


def observer_schema(row):
    stage, packet = row.get("stage"), row.get("packet_id")
    if stage == "hook_install":
        require(packet in (144, 147) and row.get("status") == 0, "unexpected observer hook installation")
        return {"stage", "packet_id", "status"}
    if stage in FIXTURE_STAGES:
        fields = BASE | IDENTITY
        if stage == "fixture_write_begin":
            return fields | {"old_stack_id"}
        if stage == "fixture_write_end":
            return fields | {"new_count"}
        return fields
    if stage == "ingress_native_parsed" and packet in (144, 147):
        return BASE | {"batch_size", "batch_index", "request_id", "actions"}
    if stage == "ingress_native_action" and packet in (144, 147):
        return BASE | {"batch_index", "request_id", "action_index", "action", "action_type", "count"} | {
            f"{endpoint}_{field}" for endpoint in ("src", "dst")
            for field in ("container", "dynamic_id", "slot", "net_kind", "net_id")
        }
    if stage in ("egress_native", "egress_sent"):
        if packet in (46, 47) and stage == "egress_native":
            return BASE | {"window", "type"} | ({"x", "y", "z"} if packet == 46 else set())
        if packet in (49, 50, 148) and row.get("decode") == "unavailable":
            require(stage == "egress_sent" or packet == 148, "unexpected native decode failure row")
            return BASE | {"decode"} | ({"body_bytes"} if stage == "egress_sent" else set())
        if packet == 148:
            return BASE | {"batch_size", "batch_index", "request_id", "status", "containers", "origin"}
        if packet == 49:
            fields = BASE | {"body_bytes", "window", "entries"}
            if stage == "egress_sent" and "slot" not in row:
                return fields
            return fields | set(STOCK) | {"slot", "origin"}
        if packet == 50:
            fields = BASE | {"body_bytes", "window", "slot", "count", "has_stack_id", "stack_id"}
            if stage == "egress_sent" and row.get("slot") != SLOT and "item_id" not in row:
                return fields
            return fields | {"item_id", "origin"}
    raise ValueError(f"unexpected observer stage or packet ({stage}, {packet})")


def validate_fields(row):
    for key, value in row.items():
        if key == "stage":
            continue
        if key == "origin":
            require(value in ORIGINS, "invalid observation origin")
        elif key == "decode":
            require(value == "unavailable", "invalid decode marker")
        elif key == "action":
            require(value in ("Take", "Place", "Swap"), "invalid action name")
        elif key.endswith("_net_kind"):
            require(value in NETWORK_ID_TYPES, "invalid stack identity kind")
        elif key in ("packet_id", "request_id", "count", "src_dynamic_id", "dst_dynamic_id") and value == "none":
            require((row["stage"] in FIXTURE_STAGES and key in ("packet_id", "request_id"))
                    or (row["stage"] == "ingress_native_action" and
                        (key.endswith("_dynamic_id") or (key == "count" and row["action"] == "Swap"))),
                    f"unexpected none for {key}")
        else:
            require(type(value) is int, f"expected integer field {key}")
    if "has_stack_id" in row:
        require(row["has_stack_id"] in (0, 1), "invalid stack ID presence flag")
    for key in ("actions", "action_index", "batch_index", "batch_size", "body_bytes", "containers", "entries",
                "count", "slot", "status"):
        if type(row.get(key)) is int:
            require(row[key] >= 0, f"invalid negative {key}")


def read_observations(plugin, sequence, bind_at):
    rows = []
    installed = set()
    for line, message in plugin:
        if not message.startswith(OBSERVER):
            require(OBSERVER not in message, f"invalid observer marker on line {line}")
            continue
        field_text = message.removeprefix(OBSERVER + " ")
        try:
            require(FIELD_LIST.fullmatch(field_text), "malformed observer fields")
            row = {}
            for field in field_text.split(" "):
                key, value = field.split("=", 1)
                require(key not in row, f"duplicate field {key}")
                row[key] = int(value) if INTEGER.fullmatch(value) else value
            require(row.keys() == observer_schema(row), "observer fields do not match the stage schema")
            validate_fields(row)
            if row["stage"] == "hook_install":
                require(line < bind_at, "observer hook installed after connection bind")
                require(row["packet_id"] not in installed, "duplicate inventory observer installation")
                installed.add(row["packet_id"])
                continue
            require(bind_at < line, "observation precedes the connection bind")
            require((row["protocol"], row["sequence"]) == (PROTOCOL, sequence), "observer connection mismatch")
            require(row["ordinal"] == len(rows) + 1, "observer ordinals are not continuous from 1")
            require(row["ordinal"] < LIMIT, "observer reached its 200-row limit")
            rows.append({**row, "line": line})
        except ValueError as error:
            raise ValueError(f"line {line}: {error}") from None
    require(installed == {144, 147}, "missing one or both inventory observer installations")
    require(rows, "no numbered inventory observations")
    return rows


def identity(row):
    return tuple(row[key] for key in ("packet_id", "request_id", "window", "slot", "origin"))


def stock(row):
    return tuple(row[key] for key in STOCK)


def signature(row):
    return (row["protocol"], row["sequence"], row["window"], row["slot"], row["packet_id"],
            row.get("entries"), stock(row), row["origin"])


def between(rows, begin, end):
    return [row for row in rows if begin["line"] < row["line"] < end["line"]]


def target_updates(rows, window):
    return [row for row in rows if row["packet_id"] in (49, 50) and
            (row.get("decode") == "unavailable" or
             (row.get("window") == window and row.get("slot", SLOT) == SLOT))]


def match_updates(rows, expected_origin):
    matches = []
    incomplete = []
    grouped = defaultdict(list)
    for row in rows:
        if "item_id" not in row:
            incomplete.append({"reason": "slot-decode-unavailable", "rows": [row]})
        elif row["origin"] != expected_origin:
            incomplete.append({"reason": "unexpected-origin-for-scope", "rows": [row]})
        else:
            grouped[signature(row)].append(row)

    for siblings in grouped.values():
        pending = []
        for row in siblings:
            if row["stage"] == "egress_native":
                pending.append(row)
            elif len(pending) == 1:
                matches.append({"native": pending.pop(), "projected": row})
            else:
                incomplete.append({"reason": "non-unique-or-missing-native", "rows": [*pending, row]})
                pending.clear()
        if pending:
            incomplete.append({"reason": "missing-projected", "rows": pending})
    matches.sort(key=lambda pair: pair["projected"]["line"])
    incomplete.sort(key=lambda entry: entry["rows"][0]["line"])
    return {"emptyPairs": [pair for pair in matches if stock(pair["native"]) == (0, 0, 0, 0)],
            "otherPairs": [pair for pair in matches if stock(pair["native"]) != (0, 0, 0, 0)],
            "incomplete": incomplete}


def verify_initial_slot(window_rows, opening, begin):
    initial = target_updates(between(window_rows, opening, begin), opening["window"])
    matched = match_updates(initial, "idle")
    require(not matched["incomplete"], "initial target slot observations are incomplete or ambiguous")
    expected = (20, 2, 1, begin["old_stack_id"])
    require(len(initial) >= 2 and matched["otherPairs"], "missing paired initial target slot observation")
    pair = matched["otherPairs"][-1]
    require(initial[-1] == pair["projected"] and stock(pair["native"]) == expected,
            "last projected target slot is not paired two-glass evidence for the old stack ID")
    return pair


def verify_fixture(rows, open_after, session_end, trial):
    stages = defaultdict(list)
    for row in rows:
        stages[row["stage"]].append(row)

    window_opens = [row for row in stages["egress_native"] if row["packet_id"] == 46]
    opening = exactly_one([row for row in window_opens if open_after < row["line"] < session_end and row["type"] == 0 and
                           tuple(row[axis] for axis in "xyz") == CHEST], "expected one target chest opening")
    require(0 < opening["window"] <= 127, "invalid dynamic chest window")
    end = min([{"line": session_end, "event": "session-end"}] + [
        row for row in stages["egress_native"] if opening["line"] < row["line"] and
        (row["packet_id"] == 46 or (row["packet_id"] == 47 and row["window"] == opening["window"]))
    ], key=lambda row: row["line"])
    window_rows = between(rows, opening, end)
    begin = exactly_one(stages["fixture_write_begin"], "expected one fixture setter begin")
    finish = exactly_one(stages["fixture_write_end"], "expected one fixture setter end")
    origin = trial.value
    stale = trial is FixtureTrial.STALE
    require(begin in window_rows and finish in window_rows and begin["line"] < finish["line"],
            "fixture setter is outside the open target chest window or out of order")
    require(identity(begin) == identity(finish) and (begin["window"], begin["slot"], begin["origin"]) ==
            (opening["window"], SLOT, origin), "fixture setter target or origin mismatch")
    require(begin["old_stack_id"] > 0 and finish["new_count"] == 0, "fixture setter did not clear an identified stack")
    require((begin["packet_id"] == 147 and type(begin["request_id"]) is int) if stale else
            (begin["packet_id"], begin["request_id"]) == ("none", "none"), "fixture setter request identity mismatch")
    initial = verify_initial_slot(window_rows, opening, begin)
    updates = target_updates(window_rows, opening["window"])
    fixture_evidence = {"opening": opening, "observationEnd": end, "initialSlot": initial,
                        "fixtureWrite": {"begin": begin, "end": finish},
                        "setterUpdates": match_updates(between(updates, begin, finish), origin)}
    if stale:
        return {**fixture_evidence, **verify_stale(stages, window_rows, begin, finish, updates, end)}

    require(not (stages["native_request_begin"] or stages["native_request_end"]), "control contains a request handler")
    require(not any(row["stage"].startswith("ingress_native_") or row["packet_id"] == 148 for row in window_rows),
            "control contains inventory request or response evidence while the chest was open")
    return {**fixture_evidence, "idleAfterSetter": match_updates(between(updates, finish, end), "idle")}


def verify_stale(stages, window_rows, begin, finish, updates, end):
    ingress = [row for row in window_rows if row["stage"].startswith("ingress_native_") and
               row["line"] < begin["line"]]
    request = exactly_one([row for row in ingress if row["stage"] == "ingress_native_parsed"],
                          "expected one parsed request before the stale setter")
    action = exactly_one([row for row in ingress if row["stage"] == "ingress_native_action"],
                         "expected one detailed action before the stale setter")
    require(request["line"] < action["line"] < begin["line"] and
            all((row["packet_id"], row["request_id"], row["batch_index"]) == (147, begin["request_id"], 0)
                for row in (request, action)) and (request["batch_size"], request["actions"]) == (1, 1),
            "stale setter and singleton parsed request do not correlate")
    require(tuple(action[key] for key in ("action_index", "action", "action_type", "count", "src_container",
                                          "src_dynamic_id", "src_slot", "src_net_kind", "src_net_id",
                                          "dst_container", "dst_dynamic_id", "dst_slot")) ==
            (0, "Take", 0, 2, 7, "none", SLOT, "ItemStackNetId", begin["old_stack_id"], 59, "none", 0),
            "request action does not match the stale two-glass chest Take")

    handler_begin = exactly_one(stages["native_request_begin"], "expected one native request handler begin")
    handler_end = exactly_one(stages["native_request_end"], "expected one native request handler end")
    require(handler_begin in window_rows and handler_end in window_rows and
            action["line"] < begin["line"] < finish["line"] < handler_begin["line"] < handler_end["line"],
            "request handler is outside the open target chest window or out of order")
    expected = (*identity(begin)[:-1], "native_request")
    require(identity(handler_begin) == identity(handler_end) == expected, "request handler identity mismatch")
    require(not any(row["stage"].startswith("ingress_native_") for row in between(window_rows, begin, handler_end)),
            "another request overlaps the fixture setter or native handler")

    scope_rows = between(window_rows, handler_begin, handler_end)
    responses = [row for row in scope_rows if row["packet_id"] == 148]
    native = exactly_one([row for row in responses if row["stage"] == "egress_native"],
                         "expected one native response in the handler")
    projected = exactly_one([row for row in responses if row["stage"] == "egress_sent"],
                            "expected one projected response in the handler")
    require(native["line"] < projected["line"] and
            all((row.get("request_id"), row.get("batch_index"), row.get("batch_size"), row.get("origin")) ==
                (request["request_id"], request["batch_index"], 1, "native_request") for row in (native, projected)),
            "native and projected responses are undecoded, out of order, or have mismatched identities")
    require(native["status"] == projected["status"] and 0 < native["status"] <= 255,
            "native and projected 148 do not show the same nonzero rejection status")

    post = match_updates(between(updates, projected, handler_end), "native_request")
    if post["incomplete"]:
        correction = {**post, "outcome": "ambiguous-post-rejection-observations",
                      "candidateEmptyPairs": post["emptyPairs"], "emptyPairs": []}
    else:
        correction = {**post, "outcome": "observed" if post["emptyPairs"] else "not-observed-in-valid-range"}
    return {
        "request": request, "action": action, "handler": {"begin": handler_begin, "end": handler_end},
        "rejection": {"native": native, "projected": projected},
        "beforeProjectedRejection": match_updates(between(updates, handler_begin, projected), "native_request"),
        "betweenSetterAndHandler": match_updates(between(updates, finish, handler_begin), "idle"),
        "idleAfterHandler": match_updates(between(updates, handler_end, end), "idle"),
        "independentCorrection": correction,
    }


def verify_log(path, trial):
    log = path.read_bytes()
    plugin, sequence, bind_at, spawn_at, end_at, backend = read_session(log)
    rows = read_observations(plugin, sequence, bind_at)
    return {"path": str(path.resolve()), "sha256": sha256(log).hexdigest(), "protocol": PROTOCOL, "backend": backend,
            "sequence": sequence, "observationCount": len(rows), **verify_fixture(rows, spawn_at, end_at, trial)}


def main():
    parser = argparse.ArgumentParser(description=__doc__, epilog=SCOPE_NOTICE)
    parser.add_argument("stale_log", type=Path)
    parser.add_argument("control_log", type=Path)
    options = parser.parse_args()
    try:
        require(options.stale_log.resolve() != options.control_log.resolve(), "expected two distinct log files")
        reports = {}
        for trial, path in ((FixtureTrial.STALE, options.stale_log), (FixtureTrial.CONTROL, options.control_log)):
            name = trial.name.lower()
            try:
                reports[name] = verify_log(path, trial)
            except (OSError, ValueError) as error:
                raise ValueError(f"{name} log {path}: {error}") from None
        require(reports["stale"]["backend"] == reports["control"]["backend"],
                "stale and control logs use different BDS backends or LeviLamina versions")
        print(json.dumps({"scope": SCOPE_NOTICE, **reports}, indent=2))
    except ValueError as error:
        print(f"Inventory correction evidence invalid: {error}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
