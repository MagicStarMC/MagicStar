"""Check synthetic 1.20 + 26.70 and 818 + 819 pairs against the actual loaded components."""

import argparse
from datetime import datetime
import json
from pathlib import Path
import re
import shutil
from tempfile import TemporaryDirectory
from zipfile import ZipFile

from build_probe import CLIENTS_120, Transport
from decode_replay import decode_files
from development_report import build_targets, downstream, session_errors, verify, verify_host, verify_runtime
from evidence import checked, digest, paired_case, read_json, records, soak_case
from limited_probe import limit_process
from run_world import Access, managed_announcement, network_settings, reverse_join_port, verify_signaling


def ports(root: Path, target, launch: dict, log: str) -> tuple[int, int]:
    primary, join = launch["port"], launch["join_port"]
    transport = Transport.RAKNET if target.managed_nethernet else Transport.DUAL
    network = network_settings(Access.PROBES, transport, primary)
    if target.managed_raknet and (root / "capacity-full").is_dir():
        network["max-players"] = "32" if target.name == "2640" else "8"
    if (launch["topology"] != "dual" or not (target.managed_raknet or target.managed_nethernet)
            or launch["network"] != network):
        raise ValueError("expected two loopback-only transports for synthetic players")
    listeners = read_json(root / "listeners.json")
    if target.managed_nethernet:
        signaling = read_json(root / "signaling.json")
        actual = reverse_join_port(target, primary, join, log, signaling["tcp"])
        if (signaling["port"] != actual or "MagicStar local lab admission enabled" not in log
                or not any(e["LocalPort"] == primary and e["LocalAddress"] in ("127.0.0.1", "0.0.0.0")
                           for e in listeners["udp"])):
            raise ValueError("missing native RakNet or managed NetherNet listener")
        return primary, actual
    verify_signaling(listeners["tcp"], primary, join)
    port = join or primary
    advertised = 2193 if target.protocol == 2225 else target.protocol
    status = managed_announcement((root / "announcement.bin").read_bytes(), advertised, port, int(network["max-players"]))
    if (listeners["status"] != status or f"status=loopback_bound port={port} " not in log
            or [e["LocalAddress"] for e in listeners["udp"] if e["LocalPort"] == port] != ["127.0.0.1"]):
        raise ValueError("missing managed RakNet listener or incorrect advertisement")
    return port, port


def components(archive: Path, installed: Path, target, launch: dict) -> dict:
    files = verify(target, archive)["files"]
    fixture = None
    if target.managed_nethernet:
        fixture = "LegacyLogin.dll"
    elif target.managed_raknet:
        fixture = "MagicStar.dll"
    loaded = {}
    for path, expected in files.items():
        if not path.endswith((".dll", ".bin", ".definitions", "manifest.json")):
            continue
        name = path.removeprefix("MagicStar/")
        actual = checked(installed / name, launch["files"][target.install + "/" + path])
        if name == fixture:
            if actual == expected or b"MAGICSTAR_ISOLATED_FIXTURE" not in (installed / name).read_bytes():
                raise ValueError("missing isolated test build")
        elif name == "manifest.json" and target.managed_raknet:
            with ZipFile(archive) as package:
                manifest = json.loads(package.read(path))
            manifest["version"] += "-isolated-fixture"
            if read_json(installed / name) != manifest:
                raise ValueError("incorrect isolated plugin manifest")
        elif actual != expected:
            raise ValueError("installed component differs from archive: " + name)
        loaded[name] = actual
    return dict(candidate=digest(archive), substituted=fixture, loaded=loaded)


def check_connection(root, proof, launch, stop, transport, port):
    case = read_json(root / proof["case"] / "case.json")
    if ((case["server_pid"], case["transport"], case["port"]) != (launch["pid"], transport, port)
            or not (datetime.fromisoformat(launch["started"]) <= datetime.fromisoformat(proof["start"])
                    <= datetime.fromisoformat(proof["end"]) <= datetime.fromisoformat(stop["ended"]))):
        raise ValueError("probe connected to another server, port or session")


def roster_proof(root: Path, launch: dict, stop: dict, port: int, log: str) -> dict:
    capacity = int(launch["network"]["max-players"])
    if capacity not in (8, 32):
        raise ValueError("unexpected roster limit")
    levels = [n for n in (3, 8, 16, 32) if n <= capacity]
    for n in levels:
        if f"There are {n}/{capacity} players online" not in log:
            raise ValueError(f"missing BDS roster of {n}")
    traces = {}
    for i in range(capacity):
        replica, index = divmod(i, len(CLIENTS_120))
        version = CLIENTS_120[index]
        case = f"capacity-{replica}-p{version}-soak"
        proof, events, _ = records(root / case, version, "soak")
        check_connection(root, proof, launch, stop, "raknet", port)
        name = f"MSV040A{version + 10000 * replica}"
        if (proof["code"] or not proof["spawn"] or "soak_done " not in events or "peer_move " not in events
                or f"Player Spawned: {name} " not in log or f"Player disconnected: {name}," not in log):
            raise ValueError(f"missing roster evidence {case}")
        traces[case] = proof["trace"]
    full, refused, _ = records(root / "capacity-full", 671, "soak")
    refill, joined, _ = records(root / "capacity-refill", 671, "soak")
    for proof in (full, refill):
        check_connection(root, proof, launch, stop, "raknet", port)
    if (full["probe"] != refill["probe"] or full["spawn"] or "dial_error" not in refused
            or refill["code"] or not refill["spawn"] or "soak_done " not in joined
            or full["end"] >= refill["start"] or log.count("Player Spawned: MSV040A50671 ") != 1):
        raise ValueError("missing full-server or replacement evidence")
    return dict(levels=levels, clients=traces, overflow=full["events"], refill=refill["trace"])


def rejected_671(root: Path, launch: dict, stop: dict) -> dict:
    directory = root / "boundary-p671-return"
    proof, _, packets = records(directory, 671, "return")
    check_connection(root, proof, launch, stop, "raknet", launch["port"])
    # A connection timeout cannot prove that the native version check ran.
    if (proof["code"] or proof["spawn"] or not proof.get("settings_request_only")
            or proof.get("status_before_settings") != 1):
        raise ValueError("expected native 671 rejection before network settings")
    checked(directory / "wire/up-193-01.bin", packets[0]["sha256"])
    return dict(protocol=671, before_settings=True, play_status=1, probe=proof["probe"], trace=proof["trace"])


def check_close(events: str, scenario: str) -> None:
    # The pinned RakNet reader may report the probe's own asynchronous Close.
    # A close before the last transaction or balance check is still a failure.
    marker = {"pair": "finished", "return": "return_done"}[scenario]
    complete = False
    for line in events.splitlines():
        if line == marker:
            complete = True
        if line.startswith("error ") and not (
                complete and line.startswith("error reading from dialer connection:")
                and line.endswith(": use of closed network connection")):
            raise ValueError("unexpected probe transport error")
    if not complete:
        raise ValueError("probe did not reach its completion marker")


def read_packets(reader: Path, wire: Path, names: list[str]) -> list[str]:
    if reader.name not in {"898.exe", "2259.exe"}:
        return decode_files(reader, wire, names)
    # The archived 898 and 2259 probes take numeric file names. Keep the executable
    # used in the session and leave the original evidence directory untouched.
    with TemporaryDirectory() as folder:
        staged = Path(folder)
        numeric = [name.removeprefix("down-") for name in names]
        for original, name in zip(names, numeric, strict=True):
            shutil.copyfile(wire / original, staged / name)
        return decode_files(reader, staged, numeric)


def checked_pair_trace(directory: Path, protocol: int, scenario: str) -> tuple[dict, list[dict]]:
    proof, events, packets = records(directory, protocol, scenario)
    if proof.get("disconnect_packet") or session_errors(directory, protocol, proof, events, packets):
        raise ValueError("invalid or disconnected client in " + directory.name)
    check_close(events, scenario)
    return proof, packets


def decode_pairs(root: Path, pairs: dict, raknet: Path, nethernet: Path | None = None) -> dict:
    readers = {"raknet": raknet.resolve(strict=True)}
    if nethernet:
        readers["nethernet"] = nethernet.resolve(strict=True)
    decoded = {}
    for version, pair in pairs.items():
        for client in pair["clients"]:
            protocol = client["protocol"]
            reader = readers[client["transport"]] / f"{protocol}.exe"
            manifest = read_json(reader.with_suffix(".sha256.json"))
            if checked(reader, client["probe"]) != manifest[reader.name]:
                raise ValueError("reader differs from probe manifest")
            for scenario, trace in (("pair", "play"), ("return", "reconnect")):
                directory = root / f"pair{version}-p{protocol}-{scenario}"
                proof, packets = checked_pair_trace(directory, protocol, scenario)
                if proof["probe"] != client["probe"] or proof.get("trace") != client[trace]:
                    raise ValueError("probe or trace changed in " + directory.name)
                wire = directory / "wire"
                names = downstream(wire, packets, scenario)
                if not names or read_packets(reader, wire, names):
                    raise ValueError("incomplete packet decode in " + directory.name)
                decoded[directory.name] = dict(trace=proof["trace"], events=proof["events"],
                                               packets=len(packets), decoded=len(names))
    return decoded


def report(archive: Path, root: Path, installed: Path) -> dict:
    launch, stop = read_json(root / "launch.json"), read_json(root / "exit.json")
    target = build_targets()[launch["target"]]
    server = checked(root / "server.log", stop["log_sha256"])
    log = (root / "server.log").read_text(encoding="utf-8", errors="replace")
    if target.protocol == 819 and not target.managed_nethernet:
        verify_host(target, launch, stop, log, read_json(root / "listeners.json"))
        endpoints = (launch["port"], launch["port"])
        transports = ("raknet", "raknet")
        versions = (818,)
        peer_protocol = 819
        mode = "synthetic-raknet"
    else:
        verify_runtime(target, launch, stop, log)
        endpoints = ports(root, target, launch, log)
        transports = ("raknet", "nethernet")
        versions = CLIENTS_120
        peer_protocol = 2259
        mode = "synthetic-dual"
    result = components(archive, installed, target, launch)
    result.update(server_log=server, launch=digest(root / "launch.json"), listeners=digest(root / "listeners.json"),
                  mode=mode, host=target.protocol, pairs={})
    labels = {p.name.split("-")[0] for p in root.glob("pair*-p*") if p.is_dir()}
    if not labels or labels - {f"pair{v}" for v in versions}:
        raise ValueError("expected pair<client protocol> runs supported by this host")
    for label in sorted(labels):
        version = int(label[4:])
        protocols = (version, peer_protocol)
        trade = paired_case(root, label, protocols)
        if trade["status"] != "passed":
            raise ValueError(f"{label} did not complete concurrent transactions and reverse reconnect")
        clients = []
        for row, protocol, transport, port in zip(trade["clients"], protocols, transports, endpoints, strict=True):
            # A report without --readers still needs a complete, matching session.
            for scenario, stage in (("pair", "play"), ("return", "return")):
                directory = root / f"{label}-p{protocol}-{scenario}"
                proof, _ = checked_pair_trace(directory, protocol, scenario)
                if proof != row[stage]:
                    raise ValueError("session changed since transaction checks in " + directory.name)
                check_connection(root, proof, launch, stop, transport, port)
            clients.append(dict(protocol=protocol, transport=transport, port=port, play=row["play"]["trace"],
                                reconnect=row["return"]["trace"], probe=row["play"]["probe"],
                                initial_emeralds=row["observations"]["initial_emeralds"]))
        result["pairs"][str(version)] = dict(reverse_reconnect=trade["reverse_reconnect"],
                                              concurrent_requests=trade["concurrent_requests"], clients=clients)

    if any(root.glob("five-*")):
        soak_protocols = (versions[-1], peer_protocol)
        soak = soak_case(root, "five", soak_protocols)
        if soak["status"] != "passed":
            raise ValueError("incomplete five-minute soak")
        for row, transport, port in zip(soak["clients"], transports, endpoints, strict=True):
            check_connection(root, row["proof"], launch, stop, transport, port)
        clock = soak["clock"]
        result["soak"] = dict(protocols=list(soak_protocols), overlap_seconds=soak["estimated_overlap_seconds"],
                              server_seconds=round(clock["elapsed_ns"] / 1e9, 3), clock=clock["clock"],
                              players=clock["observed_populations"],
                              traces={str(c["protocol"]): c["proof"]["trace"] for c in soak["clients"]})
    sessions = len(labels) * 2 + int("soak" in result)
    if target.managed_raknet and (root / "capacity-full").is_dir():
        result["roster"] = roster_proof(root, launch, stop, endpoints[0], log)
        sessions += len(result["roster"]["clients"]) + 1
    if target.protocol == 819 and not target.managed_nethernet:
        if log.count("MagicStar route host=819 client=818") != sessions or "MagicStar route host=819 client=819" in log:
            raise ValueError("expected one translated client and one native client")
        if (root / "boundary-p671-return").exists():
            if "MagicStar route host=819 client=671" in log:
                raise ValueError("unexpected 1.20 translation on the 819 host")
            result["rejection"] = rejected_671(root, launch, stop)
    elif target.managed_nethernet:
        result["signaling"] = digest(root / "signaling.json")
        if log.count(f"MagicStar NN{target.name} login bound") != sessions:
            raise ValueError("NetherNet login count does not match the tested sessions")
    elif target.managed_raknet and (
            any(log.count("status=" + event) != sessions for event in ("peer_attached", "first_native_read", "peer_retired"))
            or re.search(r"status=(?:cleanup_pending|unavailable)|roster_decode_failed", log)):
        raise ValueError("incomplete managed RakNet lifecycle")
    return result


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("archive", type=Path)
    parser.add_argument("run", type=Path)
    parser.add_argument("installed", type=Path, help="MagicStar directory used during the run")
    parser.add_argument("output", type=Path)
    parser.add_argument("--readers", nargs="+", type=Path, metavar="DIRECTORY",
                        help="trusted RakNet and, for dual servers, NetherNet probe directories")
    args = parser.parse_args()
    record = report(args.archive, args.run, args.installed)
    if args.readers:
        if len(args.readers) != (1 if record["mode"] == "synthetic-raknet" else 2):
            parser.error("provide one trusted reader directory per transport")
        job = limit_process()
        record["wire"] = decode_pairs(args.run, record["pairs"], *args.readers)
    with args.output.open("x", encoding="utf-8", newline="\n") as stream:
        json.dump(record, stream, sort_keys=True, indent=2)
        stream.write("\n")
    print(f"Verified {len(record['pairs'])} {record['mode']} pairs for host {record['host']}")
