"""Build an isolated two-probe fixture outside every release project."""
from dataclasses import replace
from pathlib import Path
import argparse
import json
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from build_backend import ROOT, build, prepare, targets

if __name__ == "__main__":
    profiles = targets()
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("target", choices=[k for k, host in profiles.items() if host.managed_raknet])
    parser.add_argument("--repo")
    parser.add_argument("--offline", action="store_true")
    parser.add_argument("--transport", type=Path, required=True)
    parser.add_argument("-j", type=int, choices=range(1, 5), default=2)
    args = parser.parse_args()
    origin = profiles[args.target]
    fixture = replace(origin, version=origin.version + "-isolated-fixture")
    preamble = ('add_defines("MAGICSTAR_DUAL_FIXTURE=1")\n'
                f'add_includedirs({json.dumps(Path(__file__).resolve().parent.as_posix(), ensure_ascii=False)})\n')
    project = prepare(fixture, ROOT / "build/fixtures", preamble=preamble)
    build(fixture, project, repo=args.repo, offline=args.offline, transport=args.transport, jobs=args.j)
    if b"MAGICSTAR_ISOLATED_FIXTURE" not in (project / "bin/MagicStar/MagicStar.dll").read_bytes():
        raise ValueError("fixture marker missing")
