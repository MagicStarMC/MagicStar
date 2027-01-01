"""Verify the complete current eight-host candidate against pinned package and lab records."""
import argparse
from dataclasses import replace
from hashlib import file_digest
from pathlib import Path
import re
from zipfile import ZipFile

from build_backend import ROOT, build_targets
from check_release_zip import DLL, TRANSPORT, read_json
from package_backend import verify
from host_lab.build_probe import CLIENTS, CLIENTS_120, PROFESSIONS


def require(condition, reason):
    if not condition:
        raise ValueError(reason)


def digest(path):
    with path.open("rb") as stream:
        return file_digest(stream, "sha256").hexdigest()


def audit_matrix(records, profiles):
    historical = profiles["12193"].version in {"1.2.0-rc.1", "1.2.0-rc.2"}
    expected = {(key, protocol) for key in profiles
                for protocol in ((818, 819) if historical and key == "12193" else CLIENTS_120 + CLIENTS)}
    seen = set()
    failures = []
    fields = ("replay", "bds", "retail", "multiplayer", "network", "performance")
    for row in records:
        pair = row["target"], row["client"]
        require(type(pair[1]) is int and pair in expected and pair not in seen,
                f"unexpected or duplicate route {pair}")
        seen.add(pair)
        for field in fields:
            require(row[field] in {"passed", "failed", "blocked", "untested", "n/a"},
                    f"invalid status for {pair}/{field}")
            if row[field] in {"passed", "failed"}:
                require(re.fullmatch("[0-9a-f]{64}", row["evidence"].get(field, "")),
                        f"missing proof for {pair}/{field}")
            if row[field] == "failed":
                failures.append(f"{pair[0]}/{pair[1]} {field}")
        if pair[0] == "12193" or pair[1] in CLIENTS_120:
            require(row["bds"] == "passed", f"missing candidate gameplay {pair}")
        if pair[0] != "12193" or not historical:
            require(row["replay"] == "passed", f"missing candidate replay {pair}")
            if (pair[1] in (685, 712, profiles[pair[0]].protocol)
                    or pair == ("2620", 2225) or (pair[0] == "2660" and pair[1] in (2193, 819, 898))):
                require(row["bds"] == "passed", f"missing control gameplay {pair}")
    require(seen == expected and len(expected) == (226 if historical else 256), "incomplete candidate matrix")
    return failures


def check_pair(target, record):
    pair = record["pair"]
    expected = [818, 819] if target.name == "12193" and not target.managed_nethernet else [671, 2259]
    fixture = ("MagicStar.dll" if target.managed_raknet else
               "LegacyLogin.dll" if target.managed_nethernet else None)
    require(pair["protocols"] == expected and pair["seconds"] >= 300
            and pair["substituted"] == fixture and re.fullmatch("[0-9a-f]{64}", pair["report"]),
            f"{target.name}: incomplete pair evidence")
    for path, checksum in record["files"].items():
        if path.endswith((".dll", ".bin", ".definitions", "manifest.json")):
            name = path.removeprefix("MagicStar/")
            actual = pair["loaded"].get(name, "")
            changed = name == fixture or (target.managed_raknet and name == "manifest.json")
            require(re.fullmatch("[0-9a-f]{64}", actual) and (actual != checksum) == changed,
                    f"{target.name}: wrong loaded component {name}")
    if target.managed_raknet:
        levels = [3, 8, 16, 32] if target.name == "2640" else [3, 8]
        require(record["capacity"]["levels"] == levels
                and re.fullmatch("[0-9a-f]{64}", record["capacity"]["report"]),
                f"{target.name}: missing capacity test")


def merchant_failures(proof, archive):
    require(proof["backend"] == "121132" and proof["protocol"] == 622, "wrong merchant route")
    require(set(proof["merchants"]) == {*PROFESSIONS, "wandering_trader"}, "missing merchant coverage")
    failures = []
    for job, case in proof["merchants"].items():
        run = proof["runs"][case["run"]]
        require(run["archive"] == archive and all(re.fullmatch("[0-9a-f]{64}", value) for value in
                (run["server"], run["launch"], run["exit"], case["play"], case["events"], case["rejoin"])),
                f"{job}: wrong package or missing merchant evidence")
        if case["status"] != "passed":
            failures.append(f"121132/622 {job}")
        else:
            require(all(type(case[key]) is int and 1 <= case[key] <= 64 for key in ("cost", "count"))
                    and case["uses"] > 0 and case["payment"] and case["product"], f"{job}: invalid transaction")
    return failures


def validate(directory, evidence, *, version=None):
    profiles = build_targets()
    current = profiles["2660"].version
    if version is None:
        version = current
    if version != current:
        require(version in {"1.2.0-rc.1", "1.2.0-rc.2"}, "unrecognized candidate history")
        profiles = {k: replace(t, version=version) for k, t in profiles.items()}
    require(len(profiles) == 8 and evidence["version"] == version
            and all(t.version == version for t in profiles.values()), "wrong candidate version")
    require(evidence["hosts"].keys() == profiles.keys(), "wrong backend set")
    expected = {}
    for key, target in profiles.items():
        name = f"MagicStar-LL-{target.loader}-windows-x64.zip"
        path = directory / name
        record = evidence["hosts"][key]
        require(record["protocol"] == target.protocol and record["bds_sha256"] == target.sha256.lower(),
                f"{key}: wrong server image")
        require((record["loader"], record["install"], record["bds"]) == (target.loader, target.install, target.image),
                f"{key}: wrong installation profile")
        check_pair(target, record)
        require(record["archive"] == name and record["sha256"] == digest(path),
                f"{key}: archive differs from tested candidate")
        receipt = verify(target, path)
        require(receipt["status"] == "candidate" and receipt["format"] == 2
                and not receipt["required_local_input"] and receipt["files"] == record["files"],
                f"{key}: inconsistent package")
        require((TRANSPORT in receipt["files"]) == target.managed_raknet, f"{key}: transport mismatch")
        if target.managed_raknet:
            with ZipFile(path) as archive:
                require(b"MSClaimAvailable" in archive.read(DLL), f"{key}: missing dynamic slots")
        expected[name] = record["sha256"]
    require({p.name for p in directory.iterdir() if p.suffix.lower() == ".zip"} == expected.keys(),
            "unexpected ZIP set")
    checksums = "".join(f"{expected[name]}  {name}\n" for name in sorted(expected))
    require((directory / "SHA256SUMS.txt").read_bytes() == checksums.encode("ascii"), "checksum mismatch")
    for row in evidence["routes"]:
        host = evidence["hosts"][row["target"]]
        require(row["archive"] == host["sha256"], "route package mismatch")
        if row["client"] in host["pair"]["protocols"]:
            require(row["multiplayer"] == "passed" and row["evidence"]["multiplayer"] == host["pair"]["report"],
                    "missing paired route")
        if row["client"] == 2259 and host["pair"]["localIce"]:
            require(row["network"] != "passed" and host["iceControl"]["servers"] == 0,
                    "a local ICE override cannot qualify the default transport")
        if row["client"] in CLIENTS_120 or row["target"] == "12193":
            require(row["evidence"]["bds"] == host["gameplay"], "unrelated gameplay record")
        if (row["target"], row["client"]) == ("2651", 712):
            retail = host["retail712"]
            require(retail["online"] is True and retail["allowlist"] is True and retail["spawns"] == 2
                    and retail["leatherEmerald"] == [[12, 8], [6, 9], [6, 9]]
                    and row["retail"] == "passed" and row["evidence"]["retail"] == retail["server"],
                    "missing signed client trade and reconnect")
    failures = audit_matrix(evidence["routes"], profiles)
    if version == "1.2.0-rc.2":
        gameplay = ROOT / "docs/evidence" / version / "gameplay.json"
        require(evidence["gameplay"] == digest(gameplay), "unrelated merchant report")
        failures.extend(merchant_failures(read_json(gameplay.read_bytes()), evidence["hosts"]["121132"]["sha256"]))
    return failures


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("directory", type=Path)
    current = build_targets()["2660"].version
    parser.add_argument("--version", choices=[current, "1.2.0-rc.1", "1.2.0-rc.2"], default=current)
    args = parser.parse_args()
    proof = ROOT / "docs/evidence" / args.version / "matrix.json"
    if not proof.is_file():
        parser.exit(1, f"Candidate on hold: missing evidence for {args.version}\n")
    evidence = read_json(proof.read_bytes())
    failures = validate(args.directory, evidence, version=args.version)
    print(f"{evidence['version']}: eight candidate archives and {len(evidence['routes'])} records verified. See matrix for untested scope.")
    if failures:
        parser.exit(1, "Candidate on hold: " + ", ".join(failures) + "\n")
