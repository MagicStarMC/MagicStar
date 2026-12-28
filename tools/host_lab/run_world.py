"""One interactive, loopback-only BDS process per isolated world. No installation or restart loop."""
from __future__ import annotations

import argparse
from contextlib import contextmanager
import ctypes
from ctypes import wintypes
from datetime import datetime, timezone
from enum import Enum
import hashlib
import json
import os
from pathlib import Path
import re
import socket
import subprocess as sp
import sys
import time

from build_probe import CLIENTS, Transport

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from extract_host_definitions import COMPONENTS, verified_components
from package_backend import check_installation, verified_definitions, targets, Target
from tick_trial import tick_trial

LIMITER = Path(__file__).with_name("limited_probe.py")
# Some repeated synthetic identities received disconnect 44 even after
# eight seconds on 26.32 and 26.60. Keep the gap outside measured ticks.
IDENTITY_REUSE_DELAY = 15


def digest(path: Path) -> str:
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def now() -> str:
    return datetime.now(timezone.utc).isoformat()


def write_json(path: Path, data: dict) -> None:
    with path.open("x", encoding="utf-8") as stream:
        json.dump(data, stream, indent=2, sort_keys=True)
        stream.write("\n")


def require_idle():
    # The lease only coordinates copies of this tool. Check for servers started elsewhere too.
    result = sp.run(["powershell.exe", "-NoProfile", "-NonInteractive", "-Command",
                     "$ErrorActionPreference='Stop';Get-Process | Where-Object {$_.ProcessName -like 'bedrock_server*'} "
                     "| ForEach-Object {$_.Id}"], creationflags=sp.CREATE_NO_WINDOW, check=True, capture_output=True)
    if result.stdout.strip():
        raise RuntimeError("another BDS is active, refusing to start a second one")


@contextmanager
def lease():
    kernel = ctypes.WinDLL("kernel32", use_last_error=True)
    kernel.CreateMutexW.argtypes = [ctypes.c_void_p, wintypes.BOOL, wintypes.LPCWSTR]
    kernel.CreateMutexW.restype = wintypes.HANDLE
    kernel.CloseHandle.argtypes = [wintypes.HANDLE]
    mutex = kernel.CreateMutexW(None, False, r"Local\MagicStarOneIsolatedBds")
    error = ctypes.get_last_error()
    if not mutex:
        raise ctypes.WinError(error)
    try:
        if error == 183:
            raise RuntimeError("another lab controller already holds the lease")
        require_idle()
        yield
    finally:
        kernel.CloseHandle(mutex)


class Access(Enum):
    PROBES = "probes"
    ONLINE = "online"


def properties(server: Path) -> dict[str, str]:
    settings = {}
    for raw in (server / "server.properties").read_text(encoding="utf-8-sig").splitlines():
        if not raw.strip() or raw.lstrip().startswith("#"):
            continue
        key, sep, value = raw.partition("=")
        if not sep or key.strip() in settings:
            raise ValueError("ambiguous server.properties")
        settings[key.strip()] = value.strip()
    return settings


def network_settings(access: Access, transport: Transport, port: int) -> dict[str, str]:
    required = {"server-ip": "127.0.0.1", "transport": transport.value, "enable-lan-visibility": "false",
                "online-mode": "true" if access == Access.ONLINE else "false"}
    if transport == Transport.NETHERNET:
        required.update({"max-players": "1", "server-udp-ports": f"127.0.0.1:{port}:{port}",
                         "allow-list": "true" if access == Access.ONLINE else "false"})
    return required


def checked_port(server: Path, access: Access = Access.PROBES, transport: Transport = Transport.RAKNET) -> int:
    settings = properties(server)
    port = int(settings["server-port"])
    required = network_settings(access, transport, port)
    if transport == Transport.RAKNET:
        required.update({"allow-list": "false", "server-udp-ports": f"127.0.0.1:{port}:{port}"})
    required.update({"level-type": "FLAT", "allow-cheats": "true"})
    if (not 1024 < port < 65535 or not re.fullmatch("mslab-[a-z0-9-]{1,48}", settings["level-name"])
            or any(settings.get(key) != value for key, value in required.items())):
        raise ValueError("only an explicitly isolated loopback test world is supported")
    allowed = json.loads((server / "allowlist.json").read_bytes())
    identities = {f"MSV040A{v}" for v in CLIENTS}
    if transport == Transport.NETHERNET and access == Access.ONLINE:
        if (len(allowed) != 1 or not re.fullmatch(r"[A-Za-z0-9 _-]{1,32}", allowed[0]["name"])
                or allowed[0]["name"] in identities or allowed[0].get("ignoresPlayerLimit") is not False):
            raise ValueError("one retail account required for the online NetherNet world")
    elif not allowed or any(row["name"] not in identities for row in allowed):
        raise ValueError("unexpected accounts in lab allowlist")
    return port


def signaling_ports(port: int, join_port: int) -> set[int]:
    if type(port) is not int or not 1024 < port < 65535:
        raise ValueError("invalid NetherNet server port")
    if type(join_port) is not int or (join_port != 0 and not 1024 <= join_port <= 65535) or join_port == port:
        raise ValueError("invalid NetherNet discovery port")
    return {port, join_port} if join_port else {port}


def verify_signaling(endpoints: list[dict], port: int, join_port: int = 0):
    # Both listeners belong to the same BDS process. A wildcard socket
    # would expose the local fixture even if ICE advertised loopback.
    expected = signaling_ports(port, join_port)
    if ({e["LocalPort"] for e in endpoints} != expected or
            any(e["LocalAddress"] not in ("127.0.0.1", "::ffff:127.0.0.1") for e in endpoints)):
        raise ValueError("expected a loopback-only NetherNet signaling listener")


OFFLINE_MAGIC = bytes.fromhex("00ffff00fefefefefdfdfdfd12345678")


def pong_receipt(packet: bytes, protocol: int, port: int) -> dict:
    if (not 35 < len(packet) <= 433 or packet[0] != 28 or packet[17:33] != OFFLINE_MAGIC
            or int.from_bytes(packet[33:35], "big") != len(packet) - 35):
        raise ValueError("invalid RakNet server list frame")
    fields = packet[35:].decode("utf-8").split(";")
    # The 26.32 loader can append its brand and update the length itself.
    if (fields[12:] not in ([""], ["LeviLamina", ""]) or fields[0] != "MCPE"
            or not fields[1] or fields[2] != str(protocol)
            or not fields[3] or fields[4] != "0" or int(fields[5]) < 1
            or fields[6] != str(int.from_bytes(packet[9:17], "big")) or not fields[7]
            or fields[10] != str(port) or fields[11] != str(port + 1)):
        raise ValueError("wrong server list advertisement")
    return {"bytes": len(packet), "text_bytes": len(packet) - 35, "protocol": protocol, "port": port,
            "sha256": hashlib.sha256(packet).hexdigest()}


def read_announcement(port: int) -> bytes:
    stamp = time.monotonic_ns().to_bytes(8, "big")
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as peer:
        peer.settimeout(2)
        peer.connect(("127.0.0.1", port))
        peer.send(b"\x01" + stamp + OFFLINE_MAGIC + os.urandom(8))
        packet = peer.recv(1024)
    if packet[1:9] != stamp:
        raise ValueError("unexpected RakNet ping response")
    return packet


def ready_marker(protocol: int, transport: Transport) -> str:
    if transport == Transport.RAKNET:
        return "MagicStar local lab admission enabled"
    if protocol == 2225:
        return "MagicStar enabled: canonical p2225"
    return f"MagicStar host ready protocol={protocol} mode=shared"


class World:
    def __init__(self, target: Target, server: Path, probes: Path, output: Path, access: Access = Access.PROBES,
                 transport: Transport = Transport.RAKNET):
        self.target = target
        self.access = access
        self.transport = transport
        self.root = server.resolve(strict=True)
        self.probes = probes.resolve(strict=True)
        self.output = output.resolve()
        self.log = self.output / "server.log"
        self.port = checked_port(self.root, self.access, self.transport)
        self.join_port = 0
        self.mod = self.root / target.install / "MagicStar"
        check_installation(target, self.root)
        verified_definitions(self.mod / "config/start-game.definitions")
        verified_components(self.mod / "config" / COMPONENTS)
        if any(not (self.mod / name).is_file() for name in ("MagicStar.dll", "LegacyLogin.dll")):
            raise ValueError("install a complete test candidate before starting")

    def command(self, text: str):
        self.process.stdin.write((text + "\n").encode())
        self.process.stdin.flush()

    def running(self) -> bool:
        return self.process.poll() is None

    def server_log(self) -> str:
        return self.log.read_text(encoding="utf-8", errors="replace")

    @contextmanager
    def serve(self):
        program = self.root / "bedrock_server_mod.exe"
        files = [program, self.root / "bedrock_runtime_data", self.root / "server.properties", self.root / "allowlist.json",
                 self.mod / "config/start-game.definitions", self.mod / "config" / COMPONENTS, self.mod / "manifest.json",
                 self.mod / "MagicStar.dll", self.mod / "LegacyLogin.dll",
                 self.root / self.target.install / "LeviLamina/LeviLamina.dll"]
        for name in ("msrak.dll", "config/config.json"):
            if (self.mod / name).exists():
                files.append(self.mod / name)
        loader_config = self.mod.parent / "LeviLamina/config/Config.json"
        if self.transport == Transport.NETHERNET and loader_config.is_file():
            files.append(loader_config)
        bound = {str(path.relative_to(self.root).as_posix()): digest(path) for path in files}
        settings = properties(self.root)
        if (checked_port(self.root, self.access, self.transport) != self.port
                or digest(self.root / "server.properties") != bound["server.properties"]
                or digest(self.root / "allowlist.json") != bound["allowlist.json"]):
            raise ValueError("lab configuration changed before launch")
        network = {k: settings[k] for k in network_settings(self.access, self.transport, self.port)}
        env = {k: v for k, v in os.environ.items() if not k.startswith("MAGICSTAR_")}
        ready = ready_marker(self.target.protocol, self.transport)
        if self.transport == Transport.RAKNET:
            # RakNet may ignore server-ip. Enforce admission on the actual peer.
            env["MAGICSTAR_LOOPBACK_ONLY"] = "isolated"
        else:
            config = json.loads((self.mod / "config/config.json").read_bytes())
            if config.get("dualTransport", {}).get("enabled") is not False:
                raise ValueError("the isolated NetherNet world cannot start a second transport")
            self.join_port = config.get("netherNetJoinPort", 0)
            signaling_ports(self.port, self.join_port)
            if self.join_port and self.target.protocol not in (1001, 2168, 2193):
                raise ValueError("invalid discovery listener for this BDS")
        require_idle()
        self.output.mkdir(parents=True)
        with self.log.open("xb") as log:
            self.process = sp.Popen([str(program)], cwd=self.root, stdin=sp.PIPE, stdout=log, stderr=sp.STDOUT,
                                    env=env,
                                    creationflags=sp.CREATE_NO_WINDOW)
            try:
                write_json(self.output / "launch.json", dict(started=now(), pid=self.process.pid,
                           target=self.target.name, host=self.target.protocol, port=self.port, files=bound,
                           access=self.access.value, network=network, join_port=self.join_port))
                deadline = time.monotonic() + 100
                while self.running() and time.monotonic() < deadline:
                    status = self.server_log()
                    if "is not allowed" in status and "allowlist without online" in status:
                        raise RuntimeError("unsupported allow-list in the offline test world")
                    if "Server started" in status and ready in status:
                        break
                    time.sleep(.25)
                else:
                    raise RuntimeError("BDS did not reach Server started")
                self.check_listeners()
                self.command("gamerule domobspawning false")
                self.command("gamerule dodaylightcycle false")
                self.command("time set day")
                if self.access == Access.PROBES:
                    self.command("scoreboard objectives add msproof dummy")
                print("ready", self.target.name, self.process.pid, self.port, flush=True)
                yield self
            finally:
                if self.running():
                    self.command("stop")
                    self.process.wait(timeout=90)
                write_json(self.output / "exit.json", dict(ended=now(), code=self.process.returncode,
                           clean="Quit correctly" in self.server_log(), log_sha256=digest(self.log)))
                print("stopped", self.process.pid, self.process.returncode, flush=True)

    def check_listeners(self):
        query = ("Get-NetTCPConnection -State Listen" if self.transport == Transport.NETHERNET
                 else "Get-NetUDPEndpoint")
        command = (f"$ErrorActionPreference='Stop'; {query} -OwningProcess {self.process.pid} | "
                   "Select-Object LocalAddress,LocalPort | ConvertTo-Json -Compress")
        output = sp.check_output(["powershell.exe", "-NoProfile", "-NonInteractive", "-Command", command],
                                 creationflags=sp.CREATE_NO_WINDOW)
        endpoints = json.loads(output)
        if not isinstance(endpoints, list):
            endpoints = [endpoints]
        if self.transport == Transport.NETHERNET:
            verify_signaling(endpoints, self.port, self.join_port)
            if self.join_port and f"MagicStar NetherNet join discovery port={self.join_port}" not in self.server_log():
                raise RuntimeError("discovery did not start in this BDS")
            write_json(self.output / "listeners.json", {"tcp": endpoints})
            return
        write_json(self.output / "listeners.json", {"udp": endpoints})
        listeners = [e for e in endpoints if e["LocalPort"] in (self.port, self.port + 1, 19132, 19133)]
        if "MagicStar local lab admission enabled" not in self.server_log():
            raise RuntimeError("loopback-only settings handler is missing, stopping")
        if (not any(e["LocalAddress"] in ("127.0.0.1", "0.0.0.0") and e["LocalPort"] == self.port for e in listeners)
                or any(e["LocalAddress"] not in ("127.0.0.1", "::1", "::", "0.0.0.0") for e in listeners)):
            raise RuntimeError("unexpected BDS gameplay listener, stopping")
        if "MagicStar supplying missing native RakNet status" in self.server_log():
            packet = read_announcement(self.port)
            with (self.output / "announcement.bin").open("xb") as out:
                out.write(packet)
            pong_receipt(packet, self.target.protocol, self.port)

    def client(self, folder: Path, protocol: int, mode: str, seconds: int = 0):
        if self.access != Access.PROBES:
            raise ValueError("synthetic probes are disabled for normal online authentication")
        if self.transport == Transport.NETHERNET and protocol != 2259:
            raise ValueError("this NetherNet lab uses the 2259 probe only")
        if protocol not in CLIENTS or mode not in {"move", "play", "return", "soak", "world", "pair"}:
            raise ValueError("unknown protocol or scenario")
        executable = self.probes / f"{protocol}.exe"
        expected = json.loads(executable.with_suffix(".sha256.json").read_bytes())
        if digest(executable) != expected[executable.name]:
            raise ValueError("probe digest mismatch")
        folder.mkdir()
        write_json(folder / "case.json", dict(protocol=protocol, mode=mode, seconds=seconds, started=now(),
                   server_offset=self.log.stat().st_size, client=expected))
        with (folder / "events.log").open("xb") as stream:
            return sp.Popen([sys.executable, "-B", str(LIMITER), str(executable), str(folder / "wire"),
                             f"127.0.0.1:{self.join_port or self.port}", mode], stdin=sp.DEVNULL, stdout=stream, stderr=sp.STDOUT,
                            env=dict(os.environ, MS_SOAK_SECONDS=str(seconds)), creationflags=sp.CREATE_NO_WINDOW)

    def finish(self, process, folder: Path):
        process.wait(timeout=60)
        event_log = folder / "events.log"
        events = event_log.read_text(errors="replace")
        trace = folder / "wire/packets.csv"
        write_json(folder / "exit.json", dict(code=process.returncode, ended=now(), server_offset=self.log.stat().st_size,
                   log_sha256=digest(event_log), trace_sha256=digest(trace) if trace.exists() else None))
        print(folder.name, "spawn" if "spawn " in events else "no-spawn",
              "move" if "leather_returned" in events else "-", "trade" if "trade_applied" in events else "-",
              "reopen" if "reopen_confirmed" in events else "-", "craft" if "craft_applied" in events else "-",
              events.splitlines()[-1][:150] if events else "no-events", flush=True)

    def world_interactions(self, process, folder: Path, name: str):
        def await_event(event, seconds):
            until = time.monotonic() + seconds
            while process.poll() is None and self.running() and time.monotonic() < until:
                if event in (folder / "events.log").read_text(errors="replace").splitlines():
                    return True
                time.sleep(.1)
            return False

        self.command(f"gamemode creative {name}")
        self.command("execute unless block 2 -60 0 air run setblock 2 -60 0 air")
        self.command("execute unless block 2 -59 0 air run setblock 2 -59 0 air")
        self.command("scoreboard objectives setdisplay sidebar msproof")
        self.command("scoreboard players set SlotProbe msproof 42")
        self.command(f"hud {name} hide paperdoll")
        time.sleep(.45)
        self.command(f"replaceitem entity {name} slot.hotbar 0 dirt 4")
        time.sleep(.45)
        self.command("setblock 2 -60 0 stone")
        if await_event("placed_observed", 2.5):
            self.command("testforblock 2 -59 0 dirt")
            if await_event("broken_observed", 2.5):
                self.command("testforblock 2 -59 0 air")
        if process.poll() is not None or not self.running():
            return
        self.command(f"hud {name} reset paperdoll")
        self.command("scoreboard players reset SlotProbe msproof")
        self.command("scoreboard objectives setdisplay sidebar")
        self.command(f"execute as {name} in nether run tp @s 0.5 73 0.5")
        if await_event("dimension 1", 3):
            # A fresh Nether may take over five seconds to send column 0,0
            # even to the native client. The probe has a 14-second deadline.
            await_event("terrain 1", 8)
        if process.poll() is None and self.running():
            self.command(f"execute as {name} in overworld run tp @s 0.5 -60 0.5")

    def supply(self, name: str, emeralds: int):
        for slot, item, count in [(5, "leather", 6), (6, "emerald", emeralds), (7, "air", 1),
                                  (2, "gold_ingot", 2), (3, "air", 1)]:
            self.command(f"replaceitem entity {name} slot.hotbar {slot} {item} {count}")

    def run_case(self, label: str, protocol: int, mode: str):
        folder = self.output / f"{label}-p{protocol}-{mode}"
        process = self.client(folder, protocol, mode)
        deadline = time.monotonic() + 32
        while self.running() and process.poll() is None and time.monotonic() < deadline:
            if b"spawn " in (folder / "events.log").read_bytes():
                if mode == "world":
                    self.world_interactions(process, folder, f"MSV040A{protocol}")
                elif mode in {"move", "play"}:
                    name = f"MSV040A{protocol}"
                    self.command("tp @e[type=villager_v2] 90 -60 90")
                    self.supply(name, 4)
                    time.sleep(.55)
                    self.command("setblock 2 -60 0 air")
                    self.command("setblock 2 -60 0 wooden_door")
                    time.sleep(.4)
                    self.command(f"execute at {name} run summon villager ~ ~ ~1 0 0 minecraft:become_farmer")
                break
            time.sleep(.10)
        self.finish(process, folder)
        until = time.monotonic() + 12
        offset = json.loads((folder / "case.json").read_bytes())["server_offset"]
        while self.running() and time.monotonic() < until:
            with self.log.open("rb") as log:
                log.seek(offset)
                part = log.read()
            if (f"Player connected: MSV040A{protocol}".encode() not in part
                    or f"Player disconnected: MSV040A{protocol}".encode() in part):
                break
            time.sleep(.1)
        time.sleep(.55)

    def paired_trades(self, label: str, pair: list[int]):
        if len(pair) != 2 or len(set(pair)) != 2 or not set(pair).issubset(CLIENTS):
            raise ValueError("paired trades need two distinct client protocols")
        self.command("tp @e[type=villager_v2] 90 -60 90")
        cases = []
        for v in pair:
            folder = self.output / f"{label}-p{v}-pair"
            cases.append((self.client(folder, v, "pair"), folder))
        deadline = time.monotonic() + 30
        while self.running() and time.monotonic() < deadline and all(p.poll() is None for p, _ in cases):
            if all(b"spawn " in (d / "events.log").read_bytes() for _, d in cases):
                # Separate farmers, concurrent requests with identical request IDs,
                # distinct balances and reverse-order reconnects expose shared state.
                for i, protocol in enumerate(pair):
                    name = f"MSV040A{protocol}"
                    self.command(f"tp {name} {i * 7 + 0.5} -60 0.5")
                    self.supply(name, 4 + 5 * i)
                time.sleep(1.1)
                for v in pair:
                    self.command(f"execute at MSV040A{v} run summon villager ~ ~ ~1 0 0 minecraft:become_farmer")
                break
            time.sleep(.1)
        for process, folder in cases:
            self.finish(process, folder)
        time.sleep(IDENTITY_REUSE_DELAY)
        for v in reversed(pair):
            if not self.running():
                return
            self.run_case(label, v, "return")

    def soak(self, label: str, pair: list[int], seconds: int):
        if len(set(pair)) != 2 or len(pair) != 2 or not 5 <= seconds <= 2400:
            raise ValueError("soak needs two distinct clients and 5 to 2400 seconds")
        cases = []
        for v in pair:
            folder = self.output / f"{label}-p{v}-soak"
            cases.append((self.client(folder, v, "soak", seconds), folder))
            time.sleep(1)
        until = time.monotonic() + 30
        while time.monotonic() < until and all(p.poll() is None for p, _ in cases):
            if all(b"spawn " in (d / "events.log").read_bytes() for _, d in cases):
                break
            time.sleep(.2)
        deadline = time.monotonic() + seconds + 32
        cycle = 0
        samples = self.output / f"{label}-clock.jsonl"

        def sample():
            with samples.open("a", encoding="utf-8") as stream:
                stream.write(json.dumps({"time_ns": time.monotonic_ns(),
                                         "offset": self.log.stat().st_size}) + "\n")
            self.command("time query gametime")

        while self.running() and all(p.poll() is None for p, _ in cases) and time.monotonic() < deadline:
            sample()
            self.command("list")
            self.command("setblock 2 -60 0 " + ("stone" if cycle % 2 else "air"))
            self.command(f"replaceitem entity MSV040A{pair[0]} slot.hotbar 0 leather {cycle % 6 + 1}")
            self.command(f"replaceitem entity MSV040A{pair[1]} slot.hotbar 0 emerald {cycle % 6 + 1}")
            cycle += 1
            for _ in range(60):
                if any(p.poll() is not None for p, _ in cases):
                    break
                time.sleep(.5)
        if self.running():
            sample()
        for process, folder in cases:
            if process.poll() is None:
                process.wait(timeout=seconds + 35)
            self.finish(process, folder)

    def showcase(self, label: str, profession: str):
        if profession not in {"leatherworker", "farmer"}:
            raise ValueError("unknown profession")
        marker = self.output / f"{label}-showcase.json"
        if marker.exists():
            raise ValueError("existing showcase")
        start = self.log.stat().st_size
        self.command("list")
        time.sleep(.75)
        roster = self.log.read_bytes()[start:]
        if not re.search(rb"There are 1/\d+ players online", roster) or b"MSV040A" in roster:
            raise ValueError("showcase requires exactly one retail player, no probes")
        write_json(marker, {"profession": profession, "started": now(), "server_offset": start})
        self.command("tp @e[type=villager_v2] 90 -60 90")
        # Keep the retail stall off the paths used by both moving clients.
        self.command("tp @p 0.5 -60 6.5 0 9")
        self.command("replaceitem entity @p slot.hotbar 5 leather 12")
        self.command("replaceitem entity @p slot.hotbar 6 emerald 8")
        self.command("fill -1 -60 7 1 -58 9 glass")
        self.command("fill 0 -60 8 0 -59 8 air")
        self.command("setblock 0 -59 7 air")
        self.command(f"summon villager 0.5 -60 8.5 180 0 minecraft:become_{profession}")
        print("showcase", label, profession, flush=True)

    def interact(self):
        for line in sys.stdin:
            if not self.running() or line.strip() == "stop":
                break
            try:
                label, action, *args = line.strip().split()
                if not re.fullmatch(r"[a-z0-9-]{1,32}", label):
                    raise ValueError("invalid case label")
                if action == "showcase" and len(args) == 1:
                    self.showcase(label, args[0])
                elif self.access == Access.ONLINE:
                    raise ValueError("online lab accepts only showcase and stop")
                elif action == "ticks" and len(args) == 1:
                    for round_id in range(1, 6):
                        # AB then BA starts B again.
                        if round_id > 1:
                            time.sleep(IDENTITY_REUSE_DELAY)
                        pair = [self.target.protocol, int(args[0])]
                        if round_id % 2 == 0:
                            pair.reverse()
                        if pair[0] == pair[1] or not set(pair).issubset(CLIENTS):
                            raise ValueError("ticks needs one non-native client")
                        for v in pair:
                            tick_trial(self, f"{label}-{round_id}", v, properties(self.root))
                elif action == "soak" and len(args) == 3:
                    self.soak(label, list(map(int, args[:2])), int(args[2]))
                elif action == "pair":
                    self.paired_trades(label, list(map(int, args)))
                elif action in {"play", "move", "return", "matrix", "world"}:
                    versions = CLIENTS if args == ["all"] else list(map(int, args))
                    if not versions or not set(versions).issubset(CLIENTS) or len(versions) != len(set(versions)):
                        raise ValueError("expected distinct supported protocols")
                    # Let BDS retire each previous identity. Keeping the full
                    # batch between rounds also tests persistence across joins.
                    for mode in (("play", "return") if action == "matrix" else (action,)):
                        if action == "matrix" and mode == "return" and len(versions) == 1:
                            time.sleep(IDENTITY_REUSE_DELAY)
                        for version in versions:
                            if not self.running():
                                break
                            self.run_case(label, version, mode)
                else:
                    raise ValueError("expected play, move, return, matrix, world, pair, soak, ticks, showcase or stop")
                print("batch_finished", label, flush=True)
            except (IndexError, ValueError, OSError) as error:
                print("case_error", error, flush=True)


def main():
    profiles = targets()
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("target", choices=profiles)
    parser.add_argument("server", type=Path)
    parser.add_argument("probes", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--access", choices=[mode.value for mode in Access], default=Access.PROBES.value)
    parser.add_argument("--transport", choices=[t.value for t in Transport], default=Transport.RAKNET.value)
    args = parser.parse_args()
    with lease():
        world = World(profiles[args.target], args.server, args.probes, args.output, Access(args.access),
                      Transport(args.transport))
        with world.serve():
            world.interact()


if __name__ == "__main__":
    main()
