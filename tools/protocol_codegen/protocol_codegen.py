"""Generate and optionally compile an offline 2225/2168 protocol preview."""

import argparse
import json
from pathlib import Path
import shutil
import subprocess
import sys

from generate import emit_header, emit_tests
from schema import compare, read_mojang


TOOLS = Path(__file__).resolve().parent
REPO = TOOLS.parents[1]


def write_json(path, data):
    path.write_text(json.dumps(data, indent=2, sort_keys=True, ensure_ascii=False) + "\n", encoding="utf-8", newline="\n")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--source", type=Path, required=True)
    parser.add_argument("--target", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--analysis-only", action="store_true", help="emit IR and diff without C++")
    parser.add_argument("--check", action="store_true", help="compile with Clang/GCC and run generated tests")
    parser.add_argument("--cxx", default="clang++")
    parser.add_argument("--std", choices=("c++20", "c++23"), default="c++20")
    args = parser.parse_args()
    try:
        out = args.out.resolve()
        generated = TOOLS / "generated"
        protected = (args.source.resolve(), args.target.resolve(), REPO / "src")
        if any(out == path or out.is_relative_to(path) or path.is_relative_to(out) for path in protected):
            raise ValueError("output must be separate from inputs, product source and tooling")
        if TOOLS.is_relative_to(out) or (out.is_relative_to(TOOLS) and not out.is_relative_to(generated)):
            raise ValueError("within the tool directory use generated/ for output")
        if args.analysis_only and args.check:
            raise ValueError("--analysis-only and --check are mutually exclusive")
        profiles = json.loads((TOOLS / "profiles.json").read_text(encoding="utf-8"))
        source, target = (read_mojang(path, profiles["pins"], profiles["overrides"])
                          for path in (args.source, args.target))
        a, b = source["protocol"], target["protocol"]
        if a == b:
            raise ValueError("supply two distinct protocols")
        report = compare(source, target, profiles["reviewed"])
        out.mkdir(parents=True, exist_ok=True)
        write_json(out / f"ir-{a}.json", source)
        write_json(out / f"ir-{b}.json", target)
        write_json(out / "diff.json", report)
        print(f"{a}: {len(source['packets'])} packets; {b}: {len(target['packets'])} packets; {report['counts']}", flush=True)
        if args.analysis_only:
            return 0
        if not any(row["reviewed_for_generation"] for row in report["packets"]):
            raise ValueError("no jointly reviewed packet codecs; rerun with --analysis-only for an inventory")
        header, selected = emit_header(source, target, report, profiles["protocol_fields"])
        fixtures = json.loads((TOOLS / "fixtures.json").read_text(encoding="utf-8"))
        expected = set(profiles["reviewed"][str(a)]) & set(profiles["reviewed"][str(b)])
        actual = {row["name"] for row in selected}
        if expected != actual:
            raise ValueError(f"reviewed packet generation became incomplete: {sorted(expected - actual)}")
        tests, cases = emit_tests(a, b, selected, fixtures)
        shutil.copyfile(TOOLS / "wire.h", out / "wire.h")
        (out / "packets.h").write_text(header, encoding="utf-8", newline="\n")
        (out / "generated_tests.cpp").write_text(tests, encoding="utf-8", newline="\n")
        write_json(out / "generation.json", {"packets": [row["name"] for row in selected], "directed_cases": cases})
        if args.check:
            executable = out / ("generated_tests.exe" if sys.platform == "win32" else "generated_tests")
            subprocess.run([args.cxx, f"-std={args.std}", "-Wall", "-Wextra", "-Werror", "-I", str(REPO / "src"),
                            str(out / "generated_tests.cpp"), "-o", str(executable)], check=True, cwd=out)
            subprocess.run([str(executable)], check=True, cwd=out)
    except (OSError, ValueError, KeyError, subprocess.CalledProcessError) as error:
        print(f"protocol_codegen: {error}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
