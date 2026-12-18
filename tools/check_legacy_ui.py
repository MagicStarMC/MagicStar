"""Check legacy UI packet bodies with Go and, optionally, Cloudburst codecs."""

import argparse
import os
from pathlib import Path
import shutil
import subprocess
import tempfile


def check_cloudburst(work, codegen, classpath, jdk):
    if classpath.startswith("@"):
        classpath = Path(classpath[1:]).read_text(encoding="utf-8-sig")
    entries = [Path(entry).resolve().as_posix() for line in classpath.splitlines()
               for entry in line.split(os.pathsep) if entry]
    if not entries:
        raise ValueError("empty Cloudburst classpath")
    # Java's launcher reads @files in the platform encoding, including on Windows.
    args = work / "cloudburst.args"
    args.write_text(f'--class-path "{os.pathsep.join(entries)}"\n', encoding="locale")
    java = jdk / "bin/java" if jdk else "java"
    subprocess.run([java, "-Xmx256m", "@" + args.name, codegen / "CheckLegacyUi.java"],
                   cwd=work, check=True)


def check(modules, cloudburst_classpath=None, jdk=None):
    root = Path(__file__).resolve().parents[1]
    codegen = root / "tools/protocol_codegen"
    with tempfile.TemporaryDirectory(prefix="legacy-ui-") as name:
        work = Path(name)
        shutil.copyfile(modules / "native2225.mod", work / "go.mod")
        codecs = {}
        for protocol in (924, 944, 975, 1001, 2225):
            mod = modules / ("native2225.mod" if protocol == 2225 else f"p{protocol}.mod")
            sources = [codegen / "testdata/check_legacy_ui.go"]
            if protocol != 924:
                sources.append(codegen / "testdata/check_legacy_ui_forms.go")
            codec = work / f"p{protocol}.exe"
            subprocess.run(["go", "build", "-mod=readonly", f"-modfile={mod}", "-o", codec,
                            *sources], cwd=work, check=True)
            subprocess.run([codec, "encode", str(protocol)], cwd=work, check=True)
            codecs[protocol] = codec

        checker = work / "CheckLegacyUi.exe"
        subprocess.run(["clang++", "-std=c++20", "-Isrc", "-Itests", "-fconstexpr-steps=20000000",
                        codegen / "CheckLegacyUi.cpp", "-o", checker], cwd=root, check=True)
        subprocess.run([checker], cwd=work, check=True)
        for protocol, codec in codecs.items():
            subprocess.run([codec, "decode", str(protocol)], cwd=work, check=True)
        if cloudburst_classpath is not None:
            check_cloudburst(work, codegen, cloudburst_classpath, jdk)
            subprocess.run([checker, "--cloudburst"], cwd=work, check=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("modules", type=Path, help="p924, p944, p975, p1001 and native2225 .mod/.sum directory")
    parser.add_argument("--cloudburst-classpath", help="Cloudburst classes and dependencies, or @UTF-8-file "
                        "with a classpath or one entry per line")
    parser.add_argument("--jdk", type=Path, help="JDK home for Cloudburst source-file mode (default java on PATH)")
    args = parser.parse_args()
    check(args.modules.resolve(), args.cloudburst_classpath, args.jdk.resolve() if args.jdk else None)
