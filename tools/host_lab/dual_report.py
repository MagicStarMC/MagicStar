"""Redacted evidence for one authenticated retail run and a separate mixed-transport fixture."""
from __future__ import annotations

import argparse
from datetime import datetime
from dataclasses import asdict
from pathlib import Path
import re
import sys

from evidence import (checked, decode_error, digest, paired_case, paired_summary, read_json,
                      records, soak_case, soak_summary, world_case)
from run_world import Access, Transport, managed_announcement, network_settings, targets, verify_signaling, write_json

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from build_backend import ROOT
from package_backend import DLL, LOGIN, MANIFEST, RECEIPT, TABLES, TRANSPORT, verify
from build_probe import CLIENTS

PAIR = (712, 2259)
WIRE = {712: "raknet", 2259: "nethernet"}


def require(condition, message: str):
    if not condition:
        raise ValueError(message)


def survivor_overlap(live: dict, first: dict, second: dict) -> bool:
    times = [datetime.fromisoformat(s) for s in (live["start"], first["start"], first["end"],
                                                 second["start"], second["end"], live["end"])]
    return all(a < b for a, b in zip(times, times[1:])) and first["probe"] == second["probe"]


def survivor_case(root: Path, label: str, returning: int) -> dict:
    require(returning in PAIR, "unrecognised reconnect peer")
    staying = 2259 if returning == 712 else 712
    keeper = root / f"{label}-p{staying}-soak"
    visitors = [root / f"{label}-{n}-p{returning}-soak" for n in (1, 2)]
    entries = [records(keeper, staying, "soak"), *(records(v, returning, "soak") for v in visitors)]
    live, first, second = (record for record, _, _ in entries)
    peer_lists = [re.findall(r"^(?:other_)?peer (\d+)$", text, re.M) for _, text, _ in entries]
    actors, one, two = peer_lists
    lo, hi = live["server_bytes"]
    with (root / "server.log").open("rb") as stream:
        stream.seek(lo)
        section = stream.read(hi - lo)
    populations = [int(x) for x in re.findall(rb"There are (\d+)/\d+ players online", section)]
    checks = {
        "all_joined": all(p["spawn"] and p["network_settings"] and p["start_game"] and not p["code"]
                          and p.get("player_list", {}).get("complete") and not decode_error(text)
                          and re.search(r"^soak_done \d+$", text, re.M) for p, text, _ in entries),
        "single_survivor": survivor_overlap(live, first, second)
                           and section.count(b"Player connected:") == 3,
        "same_actor_seen_twice": len(one) == 1 and one == two,
        "visitor_reappeared": len(actors) == 2 and len(set(actors)) == 2,
        "roster": populations == [2, 1, 2, 1],
        "movement": all(re.search(r"^peer_move \d+ \d+ \d+$", text, re.M) for _, text, _ in entries),
    }
    return {"status": "passed" if all(checks.values()) else "failed", "staying": staying, "returning": returning,
            "checks": checks, "online": populations, "sessions": [live, first, second]}


def read_run(root: Path, target, access: Access, files: dict) -> tuple[dict, str]:
    launch, exit_record = (read_json(root / name) for name in ("launch.json", "exit.json"))
    checked(root / "server.log", exit_record["log_sha256"])
    log = (root / "server.log").read_text(encoding="utf-8", errors="replace")
    require(exit_record["clean"] and exit_record["code"] == 0 and "Quit correctly" in log, "unclean BDS exit")
    require(not any(token in log for token in ("MagicStar rejected ", "status=cleanup_pending",
                                               "status=unavailable", "roster_decode_failed")), "unresolved host error")
    require(launch["target"] == target.name and launch["host"] == target.protocol and
            launch["access"] == access.value, "inconsistent BDS run")
    topology = Transport.DUAL if target.managed_raknet else Transport.RAKNET
    require(launch["topology"] == topology.value and
            launch["network"] == network_settings(access, topology, launch["port"]), "incorrect lab network")
    installed = launch["files"]
    mod = target.install + "/"
    runtime = {k: installed.get(mod + k) for k in (DLL, LOGIN, TRANSPORT, *TABLES)}
    if access == Access.ONLINE:
        require(installed.get(mod + MANIFEST) == files[MANIFEST], "wrong installed plugin manifest")
    fixture = access == Access.PROBES
    for key, actual in runtime.items():
        if key == DLL and fixture:
            require(actual and actual != files[DLL], "probe build must be separate")
        else:
            require(actual == files.get(key), "installed runtime differs from tested package")
    require(mod + "MagicStar/config/config.json" not in installed and
            "MagicStar created config/config.json" in log, "expected a clean first start")
    port = launch["join_port"] or launch["port"]
    network = read_json(root / "listeners.json")
    if topology == Transport.DUAL:
        verify_signaling(network["tcp"], launch["port"], launch["join_port"])
        require([row["LocalAddress"] for row in network["udp"] if row["LocalPort"] == port] == ["127.0.0.1"]
                and f"status=loopback_bound port={port} " in log, "mixed listeners missing from this BDS")
        if fixture or "status" in network:
            status = managed_announcement((root / "announcement.bin").read_bytes(),
                                          2193 if target.protocol == 2225 else target.protocol, port)
            require(network["status"] == status, "bad RakNet status")
    else:
        require(any(row["LocalPort"] == port for row in network["udp"]) and
                "MagicStar local lab admission enabled" in log, "missing stock RakNet listener")
    return {"access": access.value, "topology": topology.value, "port": port,
            "primary_port": launch["port"], "log_sha256": exit_record["log_sha256"],
            "listeners_sha256": digest(root / "listeners.json"), "runtime": runtime,
            "started": launch["started"], "ended": exit_record["ended"],
            "first_start": True, "clean_exit": True}, log


def retail_run(root: Path, target, files: dict) -> dict:
    result, log = read_run(root, target, Access.ONLINE, files)
    latest = None
    sessions = []
    players = set()
    active = False
    for line in log.splitlines():
        route = re.search(r"MagicStar route host=\d+ client=(\d+)", line)
        if ingress := re.search(r"ingress status=bind sequence=\d+ protocol=(\d+) transport=(\d+)", line):
            latest = int(ingress[1])
            require((latest, int(ingress[2])) in ((712, 0), (2259, 3)), "unexpected retail transport")
        elif route:
            latest = int(route[1])
        elif "Player connected:" in line:
            require(not active and latest in PAIR, "unidentified or simultaneous retail session")
            active = True
        elif "Player Spawned:" in line:
            player = re.search(r" xuid: (\d+)", line)
            require(active and player and int(player[1]) > 0 and "MSV040A" not in line, "missing online spawn")
            players.add(player[1])
            sessions.append(latest)
        elif "Player disconnected:" in line:
            require(active, "unmatched disconnect")
            active, latest = False, None
    expected = [712, 712, 2259, 2259] if target.managed_raknet else [712, 712]
    require(not active and len(players) == 1 and sorted(sessions) == expected
            and log.count("Player connected:") == len(expected) == log.count("Player disconnected:"),
            "incomplete retail reconnects")
    result.update(spawns=sessions, same_account=True, simultaneous=False)
    return result


def mixed_run(root: Path, target, files: dict) -> dict:
    result, log = read_run(root, target, Access.PROBES, files)
    launch = read_json(root / "launch.json")
    cases = [(f"mixed-p{v}-{mode}", v) for v in PAIR for mode in ("pair", "return", "world", "soak")]
    labels = ["mixed"]
    if (root / "repeat-p712-pair").exists():
        labels.append("repeat")
        cases.extend((f"repeat-p{v}-{mode}", v) for v in PAIR for mode in ("pair", "return"))
    for label, v in (("keepnn", 712), ("keeprk", 2259)):
        other = 2259 if v == 712 else 712
        cases.append((f"{label}-p{other}-soak", other))
        cases.extend((f"{label}-{n}-p{v}-soak", v) for n in (1, 2))
    probes = {}
    for folder, v in cases:
        scenario = read_json(root / folder / "case.json")
        require((scenario["server_pid"], scenario["port"], scenario["transport"], scenario["protocol"])
                == (launch["pid"], result["port"], WIRE[v], v), f"wrong process or transport in {folder}")
        require(probes.setdefault(str(v), scenario["client"]) == scenario["client"], "probe changed between runs")
    require(log.count("Player Spawned:") == len(cases) == log.count("Player disconnected:"),
            "unaccounted fixture session")
    result.update(probes=probes, transports={str(v): WIRE[v] for v in PAIR}, sessions=len(cases),
                  paired=[paired_case(root, label, PAIR) for label in labels],
                  endurance=soak_case(root, "mixed", PAIR),
                  survivor=[survivor_case(root, k, v) for k, v in (("keepnn", 712), ("keeprk", 2259))],
                  worlds={str(v): world_case(root, "mixed", v) for v in PAIR})
    return result


def checked_install(root: Path, archive: Path, online: dict, target) -> None:
    receipt = read_json(root / "installed.json")
    require(receipt["archive"] == digest(archive) and receipt["name"] == archive.name
            and receipt["version"] == target.version and receipt["first_run"] and receipt["mode"] == "online"
            and receipt["config"]["dualTransport"]["enabled"] == target.managed_raknet
            and [receipt[k] for k in ("plugin", "companion", "transport")]
            == [online["runtime"][k] for k in (DLL, LOGIN, TRANSPORT)], "unverified installation receipt")


def release_changes(measured: dict, release: dict) -> list[str]:
    require(set(measured) == set(release), "package member sets differ")
    changed = [name for name in measured if measured[name] != release[name]]
    require(not changed or changed == ["MagicStar/THIRD_PARTY_NOTICES.md"],
            "only the third-party notice may change after gameplay checks")
    return sorted(changed + [RECEIPT]) if changed else []


def check_report(report: dict, target):
    """Re-evaluate the shared evidence predicates without access to private server logs."""
    require(report["target"] == asdict(target), "wrong host pins or release version")
    online, smoke = report["retail"], report["release_start"]
    for value in (report["archive"], report["measured_archive"], report["replay_binary"]):
        require(re.fullmatch("[0-9a-f]{64}", value), "invalid artifact digest")
    changed = [] if report["archive"] == report["measured_archive"] else sorted(
        ["MagicStar/THIRD_PARTY_NOTICES.md", RECEIPT])
    require(changed == report["changed_members"], "unaccounted packaging change")
    require(smoke["first_start"] and smoke["clean_exit"] and smoke["access"] == "online"
            and all(smoke[key] == online[key] for key in ("runtime", "topology", "port", "primary_port"))
            and smoke["log_sha256"] != online["log_sha256"], "missing separate release startup")
    require(smoke["port"] == smoke["primary_port"] + (2 if target.name in {"2632", "2640", "2651"} else 0),
            "wrong default join port")
    discovery = smoke["discovery"]
    require(set(discovery) == ({"udp", "get_join", "probe_settings_exit"} if target.managed_raknet else {"udp"}),
            "wrong discovery endpoints")
    for key in ("udp", "get_join") if target.managed_raknet else ("udp",):
        observation = discovery[key]
        require(set(observation) == ({"bytes", "sha256", "code"} if key == "get_join" else {"bytes", "sha256"})
                and 35 < observation["bytes"] <= 4096 and re.fullmatch("[0-9a-f]{64}", observation["sha256"]),
                "missing discovery response")
    if target.managed_raknet:
        require(discovery["get_join"]["code"] == 200 and discovery["probe_settings_exit"] == 0,
                "failed discovery or network settings")
    require(online["access"] == "online" and online["first_start"] and online["clean_exit"]
            and online["same_account"] and online["simultaneous"] is False, "expected serial authenticated sessions")
    expected = [712, 712, 2259, 2259] if target.managed_raknet else [712, 712]
    require(sorted(online["spawns"]) == expected, "missing authenticated client or reconnect")
    require(set(report["screens"]) == {str(v) for v in expected} and
            all(set(view) == {"before", "trade", "rejoin"} and
                all(re.fullmatch("[0-9a-f]{64}", value) for value in view.values())
                for view in report["screens"].values()), "missing visual checks")
    history = read_json(ROOT / f"docs/evidence/multi-backend/{target.name}.json")
    ledgers = {str(v): history["routes"][str(v)]["replay"]["core"] for v in CLIENTS}
    require(ledgers == report["replay"] and all(case["status"] == "passed" for case in ledgers.values()),
            "replayed ledger differs from the archived packet check")
    if not target.managed_raknet:
        require(online["topology"] == "raknet" and report["mixed"] is None, "no NetherNet on this host")
        return
    mixed = report["mixed"]
    require(mixed["access"] == "probes" and mixed["clean_exit"] and mixed["first_start"]
            and online["topology"] == mixed["topology"] == "dual"
            and mixed["port"] == online["port"] and mixed["primary_port"] == online["primary_port"]
            and mixed["runtime"][DLL] != online["runtime"][DLL]
            and all(mixed["runtime"][k] == online["runtime"][k] for k in (LOGIN, TRANSPORT, *TABLES)),
            "fixture is not an independent dual run on the same configuration")
    require(mixed["transports"] == {str(v): WIRE[v] for v in PAIR}
            and mixed["sessions"] == 10 + 4 * len(mixed["paired"]), "unexpected dual sessions")
    require(mixed["paired"] and mixed["paired"][-1]["status"] == "passed", "unverified concurrent trades")
    for pair in mixed["paired"]:
        require(pair["protocols"] == list(PAIR) and pair == paired_summary(pair["clients"], list(PAIR)),
                "invalid paired summary")
        for v, client in zip(PAIR, pair["clients"]):
            for step in ("play", "return"):
                require(client[step]["probe"] == mixed["probes"][str(v)][f"{v}.exe"], "wrong paired probe")
    soak = mixed["endurance"]
    require(soak["clock"]["observed_populations"] == [2] and soak["clock"]["extra_logins"] == 0 and
            soak["status"] == "passed" and soak == soak_summary(soak["clients"], soak["clock"]) and
            [v["protocol"] for v in soak["clients"]] == list(PAIR), "invalid mixed soak")
    require(len(mixed["survivor"]) == 2 and {r["returning"] for r in mixed["survivor"]} == set(PAIR),
            "missing survivor direction")
    for run in mixed["survivor"]:
        require(run["staying"] != run["returning"] and run["staying"] in PAIR and run["status"] == "passed"
                and set(run["checks"]) == {"all_joined", "single_survivor", "same_actor_seen_twice",
                                          "visitor_reappeared", "roster", "movement"}
                and all(run["checks"].values()) and run["online"] == [2, 1, 2, 1],
                "incomplete survivor run")
        require(len(run["sessions"]) == 3 and survivor_overlap(*run["sessions"]), "non-overlapping survivor")
        for v, session in zip((run["staying"], run["returning"], run["returning"]), run["sessions"], strict=True):
            require(session["probe"] == mixed["probes"][str(v)][f"{v}.exe"] and not session["code"]
                    and session["spawn"] and session["network_settings"] and session["start_game"]
                    and session["player_list"]["complete"], "invalid survivor session")
    for v, case in zip(PAIR, soak["clients"]):
        world = mixed["worlds"][str(v)]
        require(case["proof"]["probe"] == world["world"]["probe"] == mixed["probes"][str(v)][f"{v}.exe"]
                and world["status"] == "passed" and not world["missing_or_failed"]
                and all(world["observations"][k] for k in ("place", "break", "terrain", "dimensions", "clean_decode")),
                "invalid world or movement evidence")


def collect(target, archive: Path, replay: Path, online: Path, mixed: Path | None, screens: list[Path],
            *, release_start: Path, measured_archive: Path | None = None) -> dict:
    measured_archive = measured_archive or archive
    files = verify(target, archive)["files"]
    before = verify(target, measured_archive)["files"] if measured_archive != archive else files
    changed = release_changes(before, files)
    retail = retail_run(online, target, files)
    checked_install(online, measured_archive, retail, target)
    smoke, log = read_run(release_start, target, Access.ONLINE, files)
    require("Player connected:" not in log, "separate startup run expected")
    checked_install(release_start, archive, smoke, target)
    smoke["discovery"] = read_json(release_start / "release-check.json")
    groups = list(dict.fromkeys(retail["spawns"]))
    require(len(screens) == len(groups) * 3, "provide before, transaction and reconnect screenshots for each version")
    captures = {str(v): {k: digest(screens[i * 3 + n]) for n, k in enumerate(("before", "trade", "rejoin"))}
                for i, v in enumerate(groups)}
    ledgers = read_json(replay)
    cases = ledgers["hosts"][target.name]
    for case in cases.values():
        require(case.pop("matches_archive"), "current replay differs from archive")
    report = {"target": asdict(target), "archive": digest(archive), "screens": captures,
              "release_start": smoke, "measured_archive": digest(measured_archive), "changed_members": changed,
              "replay": cases, "replay_binary": ledgers["executable"], "retail": retail,
              "mixed": mixed_run(mixed, target, files) if mixed else None}
    check_report(report, target)
    return report


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("target", choices=targets())
    parser.add_argument("archive", type=Path)
    parser.add_argument("replay", type=Path)
    parser.add_argument("online", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--mixed", type=Path)
    parser.add_argument("--release-start", type=Path, required=True)
    parser.add_argument("--measured-archive", type=Path, help="only notices may differ from the final ZIP")
    parser.add_argument("--screens", nargs="+", type=Path, required=True)
    args = parser.parse_args()
    write_json(args.output, collect(targets()[args.target], args.archive, args.replay, args.online, args.mixed,
                                    args.screens, release_start=args.release_start, measured_archive=args.measured_archive))
