"""Build, package and verify the alternative Windows x64 MagicStar backends.

No SDK, server binary or user configuration is copied into these archives.
The legacy target and the default 26.60 plugin have different runtime files.
"""
from __future__ import annotations

import argparse
import hashlib
import json
from pathlib import Path
import re
import subprocess
import sys
import tempfile
from zipfile import ZIP_DEFLATED, ZipFile, ZipInfo

ROOT = Path(__file__).resolve().parent
sys.path.insert(0, str(ROOT.parent / "tools"))
from check_release_zip import (DLL, MANIFEST, LIMITS, VERSION, check_manifest,
                               checked_dll_digest, checkout_version, read_json)

PROFILES = {"26.32.0": "2632", "26.40.6": "2640", "26.51.9": "2651"}
DEFINITIONS = (72860, "1e7e585257e8f57e4bf29f8c84f8b43683b007772ace91355302f0a22897d247")
# Mirror the lengths and digests enforced by each native startup path.
RUNTIME = {
    "26.32.0": {
        "config/p1001-start-game.definitions": DEFINITIONS,
        "config/p1001-client-items.bin": (
            113566, "43a9ef888f7d13911c9203daf5a533000cdb62602a2886d54ffc2e4bea70e71b"),
        "config/p1001-client-actors.bin": (
            8971, "5f01f36caa4ea927e62a544b9e887415bdc43c3d4a7a3e994299871d589036bb"),
    },
    "26.40.6": {"config/p2168-start-game.definitions": DEFINITIONS},
    "26.51.9": {},
}


def digest(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def read_regular(path: Path, parent: Path, limit: int) -> bytes:
    if (path.resolve(strict=True) != parent.resolve(strict=True) / path.relative_to(parent)
            or not path.is_file() or not 0 < path.stat().st_size <= limit):
        raise ValueError(f"Not a regular build input of the expected size: {path.name}")
    return path.read_bytes()


def profile_version(project: Path) -> str:
    # Legacy backends have their own release cadence and manifest template.
    version = read_json((project / "tooth.json").read_bytes()).get("version")
    if not isinstance(version, str) or not VERSION.fullmatch(version):
        raise ValueError("Invalid backend version")
    script = (project / "xmake.lua").read_text(encoding="utf-8")
    pins = re.findall(r"^[ \t]*modVersion[ \t]*=(.*)$", script, re.M)
    if len(pins) != 1 or not re.fullmatch(rf'\s*"{re.escape(version)}"\s*,?\s*', pins[0]):
        raise ValueError("Expected a single modVersion matching backend tooth.json")
    if read_json((project / "manifest.json").read_bytes()).get("version") != "${modVersion}":
        raise ValueError("Unexpected backend manifest version template")
    return version


def collect(project: Path, loader: str, version: str) -> dict[str, bytes]:
    if not VERSION.fullmatch(version):
        raise ValueError("Invalid release version")
    image = read_json((project / "config/backend-image.json").read_bytes())
    tooth = read_json((project / "tooth.json").read_bytes())
    if (tooth.get("version") != version
            or tooth["variants"][0]["dependencies"].get("github.com/LiteLDev/LeviLamina") != loader):
        raise ValueError(f"Incorrect package pins for LeviLamina {loader}")
    mod = project / "bin/MagicStar"
    payload = {name: read_regular(mod / Path(name).name, project, limit)
               for name, limit in LIMITS.items()}
    manifest = read_json(payload[MANIFEST])
    expected = {"name": "MagicStar", "entry": "MagicStar.dll", "version": version,
                "type": "native", "platform": "server"}
    if manifest != expected:
        raise ValueError(f"Stale or unexpected built manifest for LeviLamina {loader}")
    for value in (loader, image["bds_image_version"], image["bds_image_sha256"].upper()):
        if value.encode("ascii") not in payload[DLL]:
            raise ValueError(f"DLL does not match the pinned backend for LeviLamina {loader}")
    for name, (size, sha) in RUNTIME[loader].items():
        data = read_regular(project / "runtime" / name, project, size)
        if len(data) != size or digest(data) != sha:
            raise ValueError(f"Unexpected runtime asset for {loader}: {name}")
        payload["MagicStar/" + name] = data
    return payload


def verify(archive: Path, payload: dict[str, bytes], version: str) -> None:
    with ZipFile(archive) as bundle:
        names = [entry.orig_filename for entry in bundle.infolist()]
        if sorted(names) != sorted(payload):
            raise ValueError("Unexpected, duplicate or missing member in release archive")
        for name, data in payload.items():
            info = bundle.getinfo(name)
            if info.file_size != len(data) or bundle.read(info) != data:
                raise ValueError(f"Packaged content differs from input for {name}")
        check_manifest(bundle, bundle.getinfo(MANIFEST), version)
        if checked_dll_digest(bundle, bundle.getinfo(DLL)) != digest(payload[DLL]):
            raise ValueError("Packaged DLL differs from build")


def package(loader: str, output: Path, build: bool) -> dict:
    project = ROOT / PROFILES[loader]
    release = profile_version(project)
    if build:
        subprocess.run(["xmake", "f", "-P", str(project), "-p", "windows", "-a", "x64",
                        "-m", "release", "-y"], cwd=project, check=True)
        subprocess.run(["xmake", "build", "-P", str(project), "-j", "4", "MagicStar"], cwd=project, check=True)
    payload = collect(project, loader, release)
    output.mkdir(parents=True, exist_ok=True)
    archive = output / f"MagicStar-{release}-LL-{loader}-windows-x64.zip"
    with tempfile.TemporaryDirectory(dir=output) as temp:
        candidate = Path(temp) / archive.name
        with ZipFile(candidate, "w") as bundle:
            for name in sorted(payload):
                info = ZipInfo(name)
                info.create_system = 3
                info.external_attr = 0o100644 << 16
                bundle.writestr(info, payload[name], compress_type=ZIP_DEFLATED, compresslevel=9)
        verify(candidate, payload, release)
        candidate.replace(archive)
    return {"file": archive.name, "version": release, "levilamina": loader,
            "sha256": digest(archive.read_bytes()), "size": archive.stat().st_size,
            "members": {key: digest(value) for key, value in payload.items()}}


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--version", choices=PROFILES, help="LeviLamina version (default: all three)")
    parser.add_argument("--package-only", action="store_true", help="Use the existing profile builds")
    parser.add_argument("--output", type=Path, default=ROOT.parent / "dist")
    args = parser.parse_args()
    for selected in ([args.version] if args.version else PROFILES):
        print(json.dumps(package(selected, args.output, not args.package_only), sort_keys=True))
