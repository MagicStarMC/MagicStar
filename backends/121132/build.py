"""Link the MagicStar target to the verified 898 release SDK inputs."""

import argparse
from concurrent.futures import ThreadPoolExecutor
from hashlib import sha256
import sys
from pathlib import Path
import os
import re
from shutil import copyfile, copytree
import subprocess

parser = argparse.ArgumentParser(description=__doc__)
for option in ("sdk", "output", "prelink", "manifest", "recipe", "llvm", "msvc", "windows-sdk"):
    parser.add_argument("--" + option, type=Path, required=True)
parser.add_argument("--sdk-version", required=True)
args = parser.parse_args()
root = Path(__file__).resolve().parents[2]
evidence = args.output.resolve()
sdk = args.sdk.resolve()
headers = sdk / "LeviLamina-1.9.9"
sdk_data = sdk / "runtime/bedrock_runtime_data"
ll_imports = sdk / "LeviLamina.lib"
prelink = args.prelink.resolve()
manifest = args.manifest.resolve()
cache = manifest.parents[4]
deps = {}
versions = {}
for name, quoted_name, buildhash, version in re.findall(
    r'(?:(\w+)|\["([^"]+)"\])\s*=\s*\{\s*buildhash\s*=\s*"([^"]+)",\s*version\s*=\s*"([^"]+)"',
    manifest.read_text(),
):
    name = name or quoted_name
    if name not in {"bedrockdata", "prelink"}:
        deps[name] = cache / name[0] / name / version / buildhash
        versions[name] = version
recipe = args.recipe.resolve()
common = recipe.read_text().split("local deps_server", 1)[0]
for name, version in re.findall(r'"([\w-]+) ([\w.]+)"', common):
    if versions.get(name) != version:
        raise SystemExit(f"Missing exact common dependency {name} {version}")
if not all((package / "manifest.txt").is_file() for package in deps.values()):
    raise SystemExit("A pinned common dependency is missing")

include_dirs = [headers / "src-server", headers / "src"]
include_dirs += [package / "include" for package in deps.values() if (package / "include").is_dir()]
include_dirs += [deps["stb"] / "include/stb", deps["concurrentqueue"] / "include/concurrentqueue/moodycamel"]
# Later RapidJSON revisions disallow assignment to the immutable string view.
# Keep the official recipe's ABI and apply only that compiler fix in this build.
rapidjson = deps["rapidjson"] / "include" / "rapidjson"
document = (rapidjson / "document.h").read_bytes()
if sha256(document).hexdigest() != "da02371e1747e869c56fbe0a66d66630aefbefee6d615740f2895342c924fc8c":
    raise SystemExit("Unexpected RapidJSON header revision")
bad_assignment = b"GenericStringRef& operator=(const GenericStringRef& rhs) { s = rhs.s; length = rhs.length; }"
if document.count(bad_assignment) != 1:
    raise SystemExit("RapidJSON assignment overlay did not match")
rapidjson_overlay = evidence / "overlay" / "rapidjson"
copytree(rapidjson, rapidjson_overlay, dirs_exist_ok=True)
(rapidjson_overlay / "document.h").write_bytes(
    document.replace(bad_assignment, b"GenericStringRef& operator=(const GenericStringRef&) = delete;")
)
include_dirs.insert(0, rapidjson_overlay.parent)
if not (deps["concurrentqueue"] / "include/concurrentqueue/concurrentqueue.h").is_file():
    overlay = evidence / "overlay" / "concurrentqueue" / "concurrentqueue.h"
    overlay.parent.mkdir(parents=True, exist_ok=True)
    overlay.write_text("#include <concurrentqueue.h>\n", encoding="ascii")
libs = [ll_imports, *(lib for package in deps.values() for lib in (package / "lib").glob("*.lib"))]

llvm = args.llvm.resolve()
msvc = args.msvc.resolve()
win_sdk = args.windows_sdk.resolve()
win_sdk_version = args.sdk_version
scratch = evidence / "scratch"
objects_dir = evidence / "objects"
prelink_dir = evidence / "prelink"
for directory in (scratch, objects_dir, prelink_dir / "lib"):
    directory.mkdir(parents=True, exist_ok=True)
env = os.environ | {
    "INCLUDE": ";".join(str(p) for p in (
        msvc / "include", *(win_sdk / "Include" / win_sdk_version / name for name in ("ucrt", "shared", "um", "winrt")),
    )),
    "LIB": ";".join(str(p) for p in (
        msvc / "lib/x64", *(win_sdk / "Lib" / win_sdk_version / name / "x64" for name in ("ucrt", "um")),
    )),
    "TEMP": str(scratch),
    "TMP": str(scratch),
}
flags = [
    "/c", "/O2", "/Z7", "/MD", "/std:c++20", "/EHa", "/EHs", "/utf-8",
    "/DNDEBUG", "/DLL_PLAT_S", "/DNOMINMAX", "/DUNICODE", "/DENTT_PACKED_PAGE=128",
    "/DENTT_SPARSE_PAGE=2048", "/DENTT_NO_MIXIN", "/DFMT_USE_FULL_CACHE_DRAGONBOX=1",
    "/I" + str(root / "src"), *("/I" + str(directory) for directory in include_dirs),
]
def run(arguments, logfile):
    with logfile.open("w", encoding="utf-8") as log:
        print(subprocess.list2cmdline([str(part) for part in arguments]), file=log, flush=True)
        return subprocess.run(arguments, cwd=root, env=env, stdout=log, stderr=subprocess.STDOUT).returncode


def compile_source(source_name):
    source = Path(source_name)
    output = objects_dir / f"{source.stem}.obj"
    logfile = evidence / f"compile-{source.stem}.log"
    status = run([llvm / "clang-cl.exe", *flags, source, "/Fo" + str(output)], logfile)
    print(source, status, logfile, flush=True)
    return output, status


if __name__ == "__main__":
    with ThreadPoolExecutor(max_workers=2) as workers:
        results = list(workers.map(compile_source, [root / "backends/121132/Plugin.cpp", root / "src/MagicStar/MemoryOperators.cpp"]))
    if any(status for _, status in results):
        raise SystemExit(1)
    objects = [output for output, _ in results]
    status = run([prelink, "server-windows-x64", prelink_dir, sdk_data, *objects, *libs], evidence / "prelink.log")
    if status:
        raise SystemExit(status)
    status = run([
        llvm / "lld-link.exe", "/DLL", "/DEBUG", "/OPT:REF", "/OPT:ICF", "/PDBALTPATH:MagicStar.pdb",
        "/MAP:" + str(evidence / "MagicStar.map"),
        "/OUT:" + str(evidence / "MagicStar.dll"), "/DELAYLOAD:bedrock_runtime.dll",
        *objects, *libs, prelink_dir / "lib/bedrock_runtime_api.lib",
        "delayimp.lib", "user32.lib", "advapi32.lib", "shell32.lib", "ole32.lib", "crypt32.lib", "bcrypt.lib",
    ], evidence / "link.log")
    if status:
        raise SystemExit(status)
    assets = evidence / "assets"
    assets.mkdir(exist_ok=True)
    exporter = evidence / "Catalogues.exe"
    status = run([llvm / "clang-cl.exe", *flags[1:], root / "backends/121132/Catalogues.cpp",
                  "/Fo" + str(objects_dir / "Catalogues.obj"), "/Fe" + str(exporter)], evidence / "catalogues.log")
    if status:
        raise SystemExit(status)
    subprocess.run([exporter], cwd=assets, check=True)
    subprocess.run([sys.executable, "-B", Path(__file__).with_name("assemble.py").resolve(), evidence], check=True)
    copyfile(Path(__file__).with_name("manifest.json"), evidence / "manifest.json")
