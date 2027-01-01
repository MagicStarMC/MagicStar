"""Measure a preconfigured Windows loopback BDS on a new disposable flat world."""

import argparse
import ctypes as ct
from hashlib import sha256
import http.client
import json
import math
import os
from pathlib import Path
from queue import Empty, Queue
import re
import statistics
import subprocess
from threading import Thread
import time

from check_managed_raknet import root

PROBE = root / "build/local-probes/raknet/MagicStarRakNetCheck.exe"


class MemoryCounters(ct.Structure):
    _fields_ = [("size", ct.c_uint32), ("faults", ct.c_uint32),
                ("peak", ct.c_size_t), ("working_set", ct.c_size_t),
                ("quotas", ct.c_size_t * 4), ("pagefile", ct.c_size_t), ("peak_pagefile", ct.c_size_t)]


def process_sample(process):
    kernel = ct.WinDLL("kernel32", use_last_error=True)
    handle = ct.c_void_p(int(process._handle))
    timestamps = [ct.c_uint64() for _ in range(4)]
    memory = MemoryCounters()
    memory.size = ct.sizeof(memory)
    if not kernel.GetProcessTimes(handle, *(ct.byref(t) for t in timestamps)):
        raise ct.WinError(ct.get_last_error())
    if not kernel.K32GetProcessMemoryInfo(handle, ct.byref(memory), memory.size):
        raise ct.WinError(ct.get_last_error())
    return (timestamps[2].value + timestamps[3].value) / 1e7, memory.working_set / (1 << 20)


def summarize(samples):
    ordered = sorted(samples)
    return {"n": len(samples), "median": round(statistics.median(samples), 3),
            "p95": round(ordered[math.ceil(len(ordered) * .95) - 1], 3), "max": round(ordered[-1], 3)}


def check_lab(lab):
    props = {}
    for line in (lab / "server.properties").read_text(encoding="utf-8-sig").splitlines():
        if not line.strip() or line.lstrip().startswith("#"):
            continue
        key, separator, value = line.partition("=")
        if not separator or key.strip() != key or key in props:
            raise ValueError("ambiguous server properties")
        props[key] = value
    required = {"online-mode": "true", "allow-list": "true", "transport": "nethernet",
                "server-ip": "127.0.0.1", "server-port": "19132", "enable-lan-visibility": "false",
                "max-players": "2", "level-type": "FLAT", "level-seed": "321984", "allow-cheats": "true",
                "server-udp-ports": "127.0.0.1:19264:19264", "pause-when-empty-seconds": "0"}
    if not required.items() <= props.items():
        raise ValueError("expected the dedicated loopback performance profile")
    name = props.get("level-name", "")
    worlds = lab / "worlds"
    if (not re.fullmatch(r"MagicStarPerf-[a-zA-Z0-9]+", name) or worlds.resolve() != worlds
            or os.path.lexists(worlds / name)):
        raise ValueError("use a fresh MagicStarPerf-<id> world in the isolated server")
    if not PROBE.is_file():
        raise ValueError("compile the local Go latency probe first")


def join_info():
    connection = http.client.HTTPConnection("127.0.0.1", 19132, timeout=3)
    try:
        start = time.perf_counter()
        connection.request("GET", "/v1/join")
        response = connection.getresponse()
        if response.status != 200 or not isinstance(json.load(response), dict):
            raise RuntimeError("NetherNet join information unavailable")
        return (time.perf_counter() - start) * 1000
    finally:
        connection.close()


def measure(lab):
    lab = lab.resolve()
    check_lab(lab)
    files = [lab / "mods/MagicStar" / name for name in ("MagicStar.dll", "msrak.dll", "manifest.json")]
    report = {"sha256": {path.name: sha256(path.read_bytes()).hexdigest() for path in [*files, PROBE]}}
    env = {k: v for k, v in os.environ.items() if not k.upper().startswith("MAGICSTAR_")}
    events = Queue()
    seen = {"attached": 0, "retired": 0, "connected": 0, "empty": 0, "cleanup_pending": 0}
    process = subprocess.Popen([lab / "bedrock_server_mod.exe"], cwd=lab, stdin=subprocess.PIPE,
                               stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                               env=env, creationflags=subprocess.CREATE_NO_WINDOW)

    def read_console():
        for raw in process.stdout:
            line = raw.decode(errors="replace")
            for name, marker in (("attached", "status=peer_attached "), ("retired", "status=peer_retired "),
                                 ("connected", "Player connected:"), ("empty", "ingress status=stop count=0"),
                                 ("cleanup_pending", "status=cleanup_pending")):
                if marker in line:
                    seen[name] += 1
            if "[Server]" in line or "status=loopback_bound" in line:
                events.put((time.perf_counter(), line))
        events.put((0, None))

    reader = Thread(target=read_console, daemon=True)
    reader.start()

    def wait_for(pattern, timeout=6):
        limit = time.perf_counter() + timeout
        while True:
            try:
                stamp, line = events.get(timeout=max(0, limit - time.perf_counter()))
            except Empty:
                raise TimeoutError("missing server response for " + pattern) from None
            if line is None or seen["connected"]:
                raise RuntimeError("server exited or a player entered the lab")
            match = re.search(pattern, line)
            if match:
                return stamp, match

    def command(text, pattern):
        start = time.perf_counter()
        process.stdin.write((text + "\n").encode())
        process.stdin.flush()
        stamp, match = wait_for(pattern)
        return (stamp - start) * 1000, match

    def game_tick():
        return int(command("time query gametime", r"Gametime is (\d+)")[1][1])

    probe = None
    try:
        wait_for(r"status=loopback_bound port=19132 advertised=2193 protocols=\d+ slots=(?:2|dynamic)", 100)
        command("list", "There are 0/2 players online")
        command("tickingarea add circle 0 64 0 3 msperf true", "Added ticking area")
        time.sleep(5)
        fill = "fill 0 64 0 31 67 31 "
        for block in ("stone", "glass"):
            command(fill + block, r"\b4096 blocks filled")
        join_info()
        idle_start = time.perf_counter()
        idle_cpu, _ = process_sample(process)
        time.sleep(5)
        cpu, _ = process_sample(process)
        idle_percent = 100 * (cpu - idle_cpu) / (time.perf_counter() - idle_start)
        ticks = game_tick()
        cpu_start, _ = process_sample(process)
        start = time.perf_counter()
        probe = subprocess.Popen([PROBE, "-test.v", "-test.count=1", "-test.timeout=70s",
                                  "-test.run=^TestLabLatency$", "-probe-lab", "-probe-pairs"],
                                 stdout=subprocess.PIPE, stderr=subprocess.STDOUT, env=env,
                                 creationflags=subprocess.CREATE_NO_WINDOW)
        fills, joins, rss = [], [], []
        for i in range(80):
            time.sleep(max(0, start + i * .25 - time.perf_counter()))
            elapsed, _ = command(fill + ("glass" if i % 2 else "stone"), r"\b4096 blocks filled")
            fills.append(elapsed)
            joins.append(join_info())
            rss.append(process_sample(process)[1])
        time.sleep(max(0, start + 20 - time.perf_counter()))
        tick_delta = game_tick() - ticks
        seconds = time.perf_counter() - start
        cpu_end, _ = process_sample(process)
        if seconds > 21 or probe.poll() is None:
            raise RuntimeError("workload exceeded the measurement window")
        transcript = probe.communicate(timeout=80)[0]
        pairs = re.findall(rb"settings_us first=(\d+) second=(\d+)", transcript)
        if probe.returncode or len(pairs) != 12 or b"--- PASS: TestLabLatency " not in transcript:
            raise RuntimeError(f"RakNet settings check failed after {len(pairs)} complete pairs")
        command("list", "There are 0/2 players online")
        samples = {"fill_ms": fills, "join_ms": joins, "rss_mib": rss,
                   "settings_ms": [int(value) / 1000 for pair in pairs for value in pair]}
        report["samples"] = samples
        report["summary"] = {name: summarize(values) for name, values in samples.items()}
        report["summary"].update(seconds=round(seconds, 3), ticks=tick_delta, tps=round(tick_delta / seconds, 3),
                                 cpu_one_core_pct=round(100 * (cpu_end - cpu_start) / seconds, 2),
                                 idle_one_core_pct=round(idle_percent, 2))
    finally:
        if process.poll() is None:
            process.stdin.write(b"stop\n")
            process.stdin.flush()
        process.wait(timeout=80)
        reader.join(timeout=5)
        if probe and probe.poll() is None:
            probe.communicate(timeout=80)
    if process.returncode or reader.is_alive() or seen != dict(attached=24, retired=24, connected=0, empty=1, cleanup_pending=0):
        raise RuntimeError(f"invalid teardown or connection counts: {seen}")
    report["connections"] = seen
    return report


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("isolated_server", type=Path)
    print(json.dumps(measure(parser.parse_args().isolated_server), indent=2))
