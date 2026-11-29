"""Read BDS diagnostic captures for the mixed-session tick rehearsal."""

from base64 import b64decode
from datetime import time
import gzip
from io import BytesIO
import json
import math
from pathlib import Path
import re
import statistics
import zlib


_STAMP = r"[0-9]{2}:[0-9]{2}:[0-9]{2}\.[0-9]{3}"
_PREFIX = rf"(?P<stamp>{_STAMP}) IFO \[Server\] Diagnostics capture "
STARTED = re.compile(_PREFIX + r"started[ \t]*")
SAVED = re.compile(_PREFIX + r"stopped - saved to '(?P<path>[^'\r\n]+\.mcstats)'[ \t]*")
CAPTURE_FILE = re.compile(r"diagnostics_[0-9]{4}-[0-9]{2}-[0-9]{2}_[0-9]{2}-[0-9]{2}-[0-9]{2}\.mcstats")

# The retained short captures fit comfortably below both limits.
MAX_CAPTURE_BYTES = 1024 * 1024
_MAX_INFLATED_BYTES = 8 * 1024 * 1024

DIAGNOSTICS = Path.home() / 'AppData/Roaming/Minecraft Bedrock Server/logs/diagnostics'
ARCHIVE = 'level-tick.mcstats'


def saved_path(raw: str) -> Path:
    path = Path(raw)
    if path.parent != DIAGNOSTICS or not CAPTURE_FILE.fullmatch(path.name):
        raise ValueError('Unexpected BDS diagnostic path')
    return path


def capture_seconds(start_stamp: str, stop_stamp: str) -> float:
    stamps = []
    for stamp in (start_stamp, stop_stamp):
        if not re.fullmatch(_STAMP, stamp):
            raise ValueError("Invalid diagnostic timestamp")
        clock = time.fromisoformat(stamp)
        stamps.append((clock.hour * 3600 + clock.minute * 60 + clock.second) * 1000
                      + clock.microsecond // 1000)
    elapsed = (stamps[1] - stamps[0]) % 86_400_000
    if not 11_500 <= elapsed <= 14_000:
        raise ValueError("Diagnostic capture must last 11.5 to 14 seconds")
    return elapsed / 1000


def _unique_object(pairs):
    obj = {}
    for key, value in pairs:
        if key in obj:
            raise ValueError("Diagnostic capture has duplicate JSON keys")
        obj[key] = value
    return obj


def _reject_constant(_constant):
    raise ValueError("Diagnostic capture has a non-finite JSON number")


def _named_groups(groups, name):
    if not isinstance(groups, list) or any(
        not isinstance(group, dict) or not isinstance(group.get("name"), str) for group in groups
    ):
        raise ValueError("Invalid diagnostic statistics groups")
    return [group for group in groups if group["name"] == name]


def _level_ticks(payload: bytes) -> list[float]:
    if len(payload) > MAX_CAPTURE_BYTES:
        raise ValueError("Diagnostic capture exceeds the archive size limit")
    source = payload.decode("utf-8-sig").lstrip(" \t\r\n")
    decoder = json.JSONDecoder(object_pairs_hook=_unique_object, parse_constant=_reject_constant)
    header, end = decoder.raw_decode(source)
    if not isinstance(header, dict) or header.get("encoding") not in ("utf8", "base64-gzip"):
        raise ValueError("Unsupported diagnostic capture header")
    header_tail, _, frames = source[end:].partition("\n")
    if header_tail.strip(" \t\r"):
        raise ValueError("Diagnostic capture frames must start after the header line")

    remaining = _MAX_INFLATED_BYTES
    previous_tick = -1
    durations = []
    for line in frames.split("\n"):
        line = line.strip(" \t\r")
        if not line:
            continue
        if header["encoding"] == "base64-gzip":
            with gzip.GzipFile(fileobj=BytesIO(b64decode(line, validate=True))) as stream:
                inflated = stream.read(remaining + 1)
            remaining -= len(inflated)
            if remaining < 0:
                raise ValueError("Diagnostic capture exceeds the inflated size limit")
            line = inflated.decode("utf-8")
        frame = decoder.decode(line)
        tick = frame.get("tick") if isinstance(frame, dict) else None
        if type(tick) is not int or tick < 0:
            raise ValueError("Invalid diagnostic frame tick")
        groups = _named_groups(frame.get("stats"), "server_tick_timings")
        if not groups:
            continue
        if len(groups) != 1:
            raise ValueError("Ambiguous server_tick_timings groups")
        children = _named_groups(groups[0].get("children"), "level_tick")
        samples = children[0].get("values") if len(children) == 1 else None
        if not isinstance(samples, list) or not samples:
            raise ValueError("Expected one level_tick group with samples")
        if tick <= previous_tick:
            raise ValueError("Diagnostic timing ticks are out of order")
        previous_tick = tick
        for sample in samples:
            if type(sample) not in (int, float) or not math.isfinite(sample) or sample < 0:
                raise ValueError("Invalid level_tick sample")
            durations.append(sample / 1000)
    if not durations:
        raise ValueError("Diagnostic capture has no level_tick samples")
    return durations


def capture_summary(payload: bytes) -> dict[str, int | float]:
    try:
        durations = sorted(_level_ticks(payload))
    except (OSError, EOFError, OverflowError, RecursionError, zlib.error) as error:
        raise ValueError("Invalid diagnostic capture") from error
    count = len(durations)
    return {
        "samples": count,
        "medianMs": round(statistics.median(durations), 3),
        "meanMs": round(statistics.mean(durations), 3),
        "p95Ms": round(durations[(count * 95 + 99) // 100 - 1], 3),
        "maxMs": round(durations[-1], 3),
    }
