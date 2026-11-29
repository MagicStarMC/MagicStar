#!/usr/bin/env python3
"""Correlate selected grindstone requests and BDS responses in local isolation logs."""

from __future__ import annotations

import argparse
from dataclasses import dataclass
from hashlib import sha256
import json
from pathlib import Path
import re
import subprocess
import sys
from tempfile import TemporaryDirectory


PROTOCOLS = (2168, 2193, 2225)
FIXED = 2225
OBSERVATION = re.compile(
    r"[0-9]{2}:[0-9]{2}:[0-9]{2}\.[0-9]{3} IFO \[MagicStar\] "
    r"MagicStar inventory_observation stage=(request_body|response_submitted)\b(.*)"
)
CONNECTION = r" protocol=([0-9]+) sequence=([1-9][0-9]*)"
BODY_HEX = r"(?:[0-9a-f]{2}){1,1024}"
REQUEST = re.compile(
    CONNECTION + rf" packet_id=147 source_body_hex=(-|{BODY_HEX}) native_body_hex=({BODY_HEX})"
)
RESPONSE = re.compile(
    CONNECTION + r" request_id=(0|-?[1-9][0-9]*) status=([0-9]+) index=([0-9]+) count=([1-9][0-9]*)"
)


@dataclass(frozen=True)
class Trial:
    protocol: int
    sequence: int
    request_id: int
    log: Path

    @property
    def label(self) -> str:
        return f"protocol {self.protocol}, generation {self.sequence}, request {self.request_id}"


def parse_trial(fields: list[str]) -> Trial:
    protocol, sequence, request_id = map(int, fields[:3])
    if protocol not in PROTOCOLS or sequence <= 0 or not -(2**31) <= request_id < 2**31:
        raise ValueError(f"invalid protocol, generation or request ID: {' '.join(fields[:3])}")
    return Trial(protocol, sequence, request_id, Path(fields[3]).resolve(strict=True))


def describe(replay: Path, version: int, body: bytes, temporary_body: Path) -> list[dict]:
    temporary_body.write_bytes(body)
    described = subprocess.run(
        [replay, f"describe-{version}", "147", temporary_body],
        capture_output=True, encoding="utf-8", check=False, timeout=30,
    )
    if described.returncode != 0 or described.stderr:
        raise ValueError(f"the {version} descriptor refused a recorded request body")
    report = json.loads(described.stdout)
    if (report["packet_id"], report["wire_model"], report["body_bytes"]) != (147, str(version), len(body)):
        raise ValueError(f"unexpected {version} descriptor output")
    requests = report["requests"]
    if not isinstance(requests, list) or any(type(request["request_id"]) is not int for request in requests):
        raise ValueError(f"invalid {version} descriptor request list")
    return requests


def match_request(trial: Trial, replay: Path, temporary_body: Path,
                  source_hex: str, native_hex: str, line: int) -> dict | None:
    fixed = trial.protocol == FIXED
    if fixed != (source_hex == "-"):
        raise ValueError(f"{trial.label}: unexpected source body marker on line {line}")

    native_bytes = bytes.fromhex(native_hex)
    source_bytes = native_bytes if fixed else bytes.fromhex(source_hex)
    client = describe(replay, trial.protocol, source_bytes, temporary_body)
    client_ids = [request["request_id"] for request in client]
    if trial.request_id not in client_ids:
        return None
    if client_ids.count(trial.request_id) != 1:
        raise ValueError(f"{trial.label}: duplicate request ID in the batch on line {line}")

    native = client if fixed else describe(replay, FIXED, native_bytes, temporary_body)
    if client_ids != [request["request_id"] for request in native]:
        raise ValueError(f"{trial.label}: forwarding changed request batch membership or order on line {line}")

    index = client_ids.index(trial.request_id)
    client_actions = client[index]["actions"]
    native_actions = native[index]["actions"]
    if not any("grindstone" in action for action in client_actions):
        raise ValueError(f"{trial.label}: selected request is not a grindstone craft on line {line}")
    return {
        "line": line, "batch_index": index, "batch_count": len(client),
        "source_body_sha256": None if fixed else sha256(source_bytes).hexdigest(),
        "native_body_sha256": sha256(native_bytes).hexdigest(),
        "client_actions": None if fixed else client_actions,
        "native_actions": native_actions,
    }


def correlate(trial: Trial, replay: Path, temporary_body: Path) -> dict:
    request = response = None
    with trial.log.open(encoding="utf-8-sig") as log:
        for line, raw in enumerate(log, 1):
            observation = OBSERVATION.fullmatch(raw.rstrip("\r\n"))
            if observation is None:
                continue
            stage, fields = observation.groups()
            matched = (REQUEST if stage == "request_body" else RESPONSE).fullmatch(fields)
            if matched is None:
                raise ValueError(f"{trial.log.name}:{line}: malformed {stage} observation")
            protocol, sequence = map(int, matched.groups()[:2])
            if (protocol, sequence) != (trial.protocol, trial.sequence):
                continue

            if stage == "request_body":
                candidate = match_request(trial, replay, temporary_body, *matched.groups()[2:], line)
                if candidate is None:
                    continue
                if request is not None:
                    raise ValueError(f"{trial.label}: multiple request-body observations")
                request = candidate
            else:
                request_id, status, index, count = map(int, matched.groups()[2:])
                if request_id != trial.request_id:
                    continue
                if response is not None:
                    raise ValueError(f"{trial.label}: multiple native response observations")
                if status > 255 or index >= count:
                    raise ValueError(f"{trial.label}: invalid response metadata on line {line}")
                response = {"line": line, "status": status, "batch_index": index, "batch_count": count}

    if request is None:
        raise ValueError(f"{trial.label}: missing request body")
    if response is None:
        raise ValueError(f"{trial.label}: missing native response")
    if response["line"] <= request["line"]:
        raise ValueError(f"{trial.label}: native response precedes the request body")
    return {
        "protocol": trial.protocol, "sequence": trial.sequence, "request_id": trial.request_id,
        "log": str(trial.log), "request": request, "response": response,
    }


def compare_actions(left: list[dict], right: list[dict]) -> dict[str, bool]:
    left_order = [action["native_selector"] for action in left]
    right_order = [action["native_selector"] for action in right]
    equal_order = left_order == right_order
    return {
        "native_action_order_equal": equal_order,
        "exact_action_payloads_equal": equal_order and
        [action["payload_hex"] for action in left] == [action["payload_hex"] for action in right],
        "grindstone_fields_equal":
        [action.get("grindstone") for action in left] == [action.get("grindstone") for action in right],
        "derived_items_equal":
        [(action.get("result_crafts"), action.get("results")) for action in left] ==
        [(action.get("result_crafts"), action.get("results")) for action in right],
        "stack_slots_equal": [action.get("slots") for action in left] == [action.get("slots") for action in right],
    }


def compare_trials(trials: list[dict]) -> list[dict]:
    fixed = next(trial for trial in trials if trial["protocol"] == FIXED)
    return [
        {
            "protocol": trial["protocol"],
            "client_to_native": compare_actions(trial["request"]["client_actions"], trial["request"]["native_actions"]),
            "native_vs_2225": compare_actions(trial["request"]["native_actions"], fixed["request"]["native_actions"]),
            "status_matches_2225": trial["response"]["status"] == fixed["response"]["status"],
        }
        for trial in trials if trial["protocol"] != FIXED
    ]


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--replay", type=Path, required=True, help="built replay_stack_request executable")
    parser.add_argument("--trial", action="append", nargs=4, required=True,
                        metavar=("PROTOCOL", "GENERATION", "REQUEST_ID", "LOG"))
    parser.add_argument("--scratch-dir", type=Path, help="optional directory for the temporary packet body")
    args = parser.parse_args()
    try:
        trials = sorted((parse_trial(fields) for fields in args.trial), key=lambda trial: trial.protocol)
        if tuple(trial.protocol for trial in trials) != PROTOCOLS:
            raise ValueError("select one trial each for 2168, 2193 and 2225")
        if len({(trial.log, trial.sequence) for trial in trials}) != len(trials):
            raise ValueError("each generation in the same log must belong to only one trial")

        replay = args.replay.resolve(strict=True)
        with TemporaryDirectory(prefix="magicstar-grindstone-", dir=args.scratch_dir) as temporary:
            body = Path(temporary) / "request.bin"
            observations = [correlate(trial, replay, body) for trial in trials]
        print(json.dumps({
            "trials": observations,
            "comparisons": compare_trials(observations),
        }, indent=2))
        return 0
    except (OSError, ValueError, TypeError, KeyError, subprocess.SubprocessError) as error:
        print(f"Grindstone evidence could not be correlated. {error}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
