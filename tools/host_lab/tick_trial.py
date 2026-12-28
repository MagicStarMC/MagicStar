"""Short BDS level_tick samples during one controlled movement trial."""
from __future__ import annotations

import ctypes
from ctypes import wintypes
import hashlib
import json
import re
import time
from pathlib import Path

from native_tick_capture import (ARCHIVE, CAPTURE_FILE, DIAGNOSTICS, MAX_CAPTURE_BYTES, capture_seconds,
                                 capture_summary)


# 26.20 writes directly below Roaming. Later builds add a product subdirectory.
CAPTURE_ROOTS = (DIAGNOSTICS, Path.home() / "AppData/Roaming/logs/diagnostics")


def capture_path(raw: str) -> Path:
    path = Path(raw)
    if path.parent not in CAPTURE_ROOTS or not CAPTURE_FILE.fullmatch(path.name):
        raise ValueError("unexpected diagnostic path")
    return path


def verify_retention(settings: dict[str, str]) -> None:
    # BDS rotates historical captures in a shared per-user directory. Never
    # start a trial if the next capture might evict an older file.
    retained = max(len(list(root.glob("*.mcstats"))) for root in CAPTURE_ROOTS)
    if (settings.get("diagnostics-capture-auto-start", "false") != "false"
            or int(settings.get("diagnostics-capture-max-files", "5")) <= retained + 10):
        raise ValueError("insufficient headroom for diagnostic captures")


def parse_capture(section: str) -> tuple[float, str]:
    stamp = r"(\d\d:\d\d:\d\d\.\d{3})\s+\w+\s+\[Server\] Diagnostics capture "
    start = re.findall(stamp + "started", section)
    stop = re.findall(stamp + r"stopped - saved to '([^']+\.mcstats)'", section)
    if len(start) != 1 or len(stop) != 1:
        raise ValueError("BDS did not acknowledge a single diagnostics capture")
    return capture_seconds(start[0], stop[0][0]), stop[0][1]


class ProcessMemory(ctypes.Structure):
    # PROCESS_MEMORY_COUNTERS_EX. The OS peak spans the entire reused server
    # process, so only compare instantaneous working sets and private commit.
    _fields_ = [("cb", wintypes.DWORD), ("faults", wintypes.DWORD),
                ("peak_working_set", ctypes.c_size_t), ("working_set", ctypes.c_size_t),
                ("quota_and_pagefile", ctypes.c_size_t * 6), ("private", ctypes.c_size_t)]


def memory_sample(process) -> tuple[int, int]:
    counters = ProcessMemory(cb=ctypes.sizeof(ProcessMemory))
    query = ctypes.WinDLL("kernel32", use_last_error=True).K32GetProcessMemoryInfo
    query.argtypes = [wintypes.HANDLE, ctypes.POINTER(ProcessMemory), wintypes.DWORD]
    query.restype = wintypes.BOOL
    if not query(int(process._handle), ctypes.byref(counters), counters.cb):
        raise ctypes.WinError(ctypes.get_last_error())
    return counters.working_set, counters.private


def memory_peaks(samples: list) -> dict:
    if len(samples) != 48 or not all(len(s) == 2 and all(type(v) is int and v > 0 for v in s) for s in samples):
        raise ValueError("incomplete BDS memory samples")
    working_set, private = zip(*samples)
    return {"working_set": max(working_set), "private": max(private)}


def tick_trial(world, label: str, protocol: int, settings: dict[str, str]):
    verify_retention(settings)
    folder = world.output / f"{label}-p{protocol}-ticks"
    process = world.client(folder, protocol, "soak", 18)
    try:
        until = time.monotonic() + 26
        events = folder / "events.log"
        while b"spawn " not in events.read_bytes():
            if process.poll() is not None or not world.running() or time.monotonic() >= until:
                raise ValueError("tick trial failed to spawn")
            time.sleep(.1)
        time.sleep(1.5)
        offset = world.log.stat().st_size
        world.command("list")
        memory = []
        world.command("script diagnostics startcapture")
        try:
            for index in range(6):
                if process.poll() is not None or not world.running():
                    raise ValueError("interrupted tick sample")
                world.command("setblock 2 -60 0 " + ("stone" if index % 2 else "air"))
                start = time.monotonic()
                for i in range(8):
                    memory.append(memory_sample(world.process))
                    time.sleep(max(0, start + (i + 1) * .25 - time.monotonic()))
        finally:
            if world.running():
                world.command("script diagnostics stopcapture")
        deadline = time.monotonic() + 6
        while time.monotonic() < deadline:
            section = world.log.read_bytes()[offset:].decode("utf-8", "replace")
            if ".mcstats'" in section:
                break
            time.sleep(.15)
        elapsed, location = parse_capture(section)
        if (not re.search(r"There are 1/\d+ players online", section) or f"MSV040A{protocol}" not in section
                or "Player disconnected:" in section or "Player connected:" in section):
            raise ValueError("unexpected tick population")
        source = capture_path(location)
        with source.open("rb") as stream:
            capture = stream.read(MAX_CAPTURE_BYTES + 1)
        summary = capture_summary(capture)
        if summary["samples"] < 180:
            raise ValueError("insufficient level_tick samples")
        with (folder / ARCHIVE).open("xb") as stream:
            stream.write(capture)
        record = {"duration": elapsed, "protocol": protocol, "host": world.target.protocol, "stats": summary,
                  "memory_samples": memory, "sampled_peak_bytes": memory_peaks(memory),
                  "capture": hashlib.sha256(capture).hexdigest()}
        with (folder / "ticks.json").open("x", encoding="utf-8") as stream:
            json.dump(record, stream, sort_keys=True)
    finally:
        world.finish(process, folder)
        time.sleep(1)
