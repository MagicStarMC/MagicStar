"""Recheck an offline 1.0 evidence set, optionally including all downloaded Windows ZIPs."""
from __future__ import annotations

import argparse
from pathlib import Path
import sys

from build_backend import ROOT, targets
from check_release_zip import checkout_version
from package_backend import DLL, LOGIN, TABLES, TRANSPORT, verify

sys.path.insert(0, str(ROOT / "tools/host_lab"))
from dual_report import check_report, require
from evidence import checked, read_json

EVIDENCE = ROOT / "docs/evidence/1.0.0"


def validate(directory: Path | None = None, evidence: Path = EVIDENCE):
    version = checkout_version()
    profiles = targets()
    require("-" not in version and all(host.version == version for host in profiles.values())
            and set(profiles) == {"2620", "2632", "2640", "2651", "2660"}, "expected the five stable targets")
    checksums = read_json(evidence / "checksums.json")
    require(set(checksums) == {k + ".json" for k in profiles}, "missing or extra evidence file")
    manifest = []
    totals = {"packets": 0, "replays": 0, "authenticated_spawns": 0, "mixed_hosts": 0}
    for key, target in profiles.items():
        proof = evidence / (key + ".json")
        checked(proof, checksums[proof.name])
        report = read_json(proof)
        check_report(report, target)
        totals["replays"] += len(report["replay"])
        totals["packets"] += sum(row["packets"] for row in report["replay"].values())
        totals["authenticated_spawns"] += len(report["retail"]["spawns"])
        totals["mixed_hosts"] += int(report["mixed"] is not None)
        filename = f"MagicStar-LL-{target.loader}-windows-x64.zip"
        manifest.append(f"{report['archive']}  {filename}\n")
        if directory is not None:
            archive = directory / filename
            checked(archive, report["archive"])
            receipt = verify(target, archive)
            require(receipt["format"] == 2 and receipt["status"] == "release" and not receipt["required_local_input"],
                    "expected self-contained installation")
            require(receipt["files"].get(TRANSPORT) is not None if target.managed_raknet else
                    TRANSPORT not in receipt["files"], "incorrect transport packaging")
            for name in (DLL, LOGIN, TRANSPORT, *TABLES):
                require(receipt["files"].get(name) == report["retail"]["runtime"][name],
                        f"{key}: installed {name} differs from the measured binary or table")
    expected = "".join(manifest).encode("ascii")
    if directory is not None:
        require((directory / "SHA256SUMS.txt").read_bytes() == expected, "release checksums differ")
    return totals


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("directory", type=Path, nargs="?", help="directory with five ZIPs and SHA256SUMS.txt")
    args = parser.parse_args()
    print(validate(args.directory))
