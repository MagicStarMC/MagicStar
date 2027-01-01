"""Count explicit protocol decisions in the shared core and native bindings at a source revision."""
import argparse
from collections import defaultdict
import json
from pathlib import Path
import re
import subprocess

from benchmark import BASELINE

ROOT = Path(__file__).resolve().parents[2]
GENERATED = {"src/MagicStar/Registries/NeutralStates.h", "src/MagicStar/Translation/WireLayouts.h",
             "src/MagicStar/PacketAdapters/P121/Data/P121RegistryDelta.h",
             "tools/protocol_codegen/generated/wave1-registry.json"}
CORE = ("src/MagicStar/Translation/", "src/MagicStar/Registries/")
PROTOCOLS = (975, 1001, 2168, 2193, 2225)


def git(*args: str) -> str:
    return subprocess.check_output(["git", *args], cwd=ROOT).decode("utf-8")


def category(path: str) -> str:
    if path in GENERATED:
        return "generated"
    if path.startswith(("backends/common/", "backends/2632/", "backends/2640/", "backends/2651/",
                        "backends/tests/")) or path == "backends/package.py":
        return "retired"
    if path.startswith("tools/legacy_login/") and path.endswith(".go"):
        return "tests" if path.endswith("_test.go") else "runtime"
    if path.startswith(("src/MagicStar/", "backends/host/")) and path.endswith((".cpp", ".h")):
        return "runtime"
    if path.startswith(("tests/", "tools/host_lab/")) or path == "tools/backend_replay.cpp":
        return "tests"
    return "other"


def footprint(revision: str) -> dict:
    if not re.fullmatch(r"[a-f0-9]{40}", revision):
        raise ValueError("full commit required")
    bases = defaultdict(lambda: dict(files=0, additions=0, deletions=0))
    for line in git("diff", "--numstat", "--no-renames", BASELINE, revision, "--").splitlines():
        added, deleted, path = line.split("\t", 2)
        # The emitted report includes compressed ledgers and would count
        # itself if this command were run against the delivery commit.
        if path.startswith("docs/evidence/multi-backend/"):
            continue
        entry = bases[category(path)]
        entry["files"] += 1
        if (added, deleted) == ("-", "-"):
            continue
        entry["additions"] += int(added)
        entry["deletions"] += int(deleted)

    # A case label is counted once even if it shares a branch body.
    # A threshold marks one boundary, not one branch per accepting host.
    sites = {str(v): {"cases": [], "host_equality": [], "host_threshold": []} for v in PROTOCOLS}
    bindings = {"common": [], "shared_world": []}
    for row in git("grep", "-n", "-E", r"\b(case|host|protocol|client)\b", revision, "--",
                   *CORE, "backends/host/*.cpp", "backends/host/*.h", "src/MagicStar/Native/SharedWorld*.cpp").splitlines():
        _, path, number, raw = row.split(":", 3)
        source = raw.split("//")[0]
        location = f"{path}:{number}"
        if path.startswith(CORE):
            for version in re.findall(r"\bcase\s+(\d+)\s*:", source):
                if version in sites:
                    sites[version]["cases"].append(location)
            for operator, version in re.findall(r"\bhost\s*([=!<>]+)\s*(\d+)\b", source):
                if version in sites:
                    key = "host_equality" if operator in ("==", "!=") else "host_threshold"
                    sites[version][key].append(location)
        else:
            for version in re.findall(r"\b(?:protocol|client)\s*[=!<>]+\s*(\d{3,4})\b", source):
                key = "common" if path.startswith("backends/") else "shared_world"
                bindings[key].append({"location": location, "protocol": int(version)})
    return {"baseline": BASELINE, "revision": revision, "diff": dict(bases),
            "generated_paths": sorted(GENERATED), "core_sites": sites, "native_client_checks": bindings}


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source")
    print(json.dumps(footprint(parser.parse_args().source), indent=2, sort_keys=True))
