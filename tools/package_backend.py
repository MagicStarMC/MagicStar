"""Package and independently verify one ABI-pinned MagicStar installation."""
from __future__ import annotations

import argparse
from dataclasses import asdict
from hashlib import sha256, file_digest
import json
from pathlib import Path
import re
import subprocess
from tempfile import TemporaryDirectory
from zipfile import ZIP_DEFLATED, ZipFile, ZipInfo

from build_backend import ROOT, Target, targets, verify_output
from check_managed_raknet import checked_header
from check_release_zip import (DIRECTORY, DLL, LIMITS, MANIFEST, NOTICES, TRANSPORT,
                               checked_dll_digest, checked_members, check_manifest, read_json)
from extract_host_definitions import (COMPONENTS, COMPONENT_DIGEST, COMPONENT_SIZE, DIGEST, SIZE,
                                      verified_components, verified_definitions)

LOGIN = DIRECTORY + "LegacyLogin.dll"
RECEIPT = DIRECTORY + "backend.json"
TABLES = {DIRECTORY + "data/start-game.definitions": (SIZE, DIGEST),
          DIRECTORY + "data/" + COMPONENTS: (COMPONENT_SIZE, COMPONENT_DIGEST)}
DATA_ROOT = ROOT / "build/runtime-data"
LEGACY_MEMBERS = {**LIMITS, LOGIN: 32 << 20, RECEIPT: 32 << 10,
                  **{DIRECTORY + name: 128 << 10 for name in NOTICES}}
MEMBERS = {**LEGACY_MEMBERS, **{name: size for name, (size, _) in TABLES.items()}}
LEGACY_VERSIONS = {"0.4.0-dev.multi.1", "1.0.0-pre.1"}
EXPORTS = {
    DLL: {"ll_mod_load", "ll_memory_operator_overrided"},
    LOGIN: {"VerifyLegacyLoginV1"},
    TRANSPORT: {"MSListenIPv4", "MSListenProtocol", "MSStop", "MSSetOnline", "MSSetServerStatus",
                "MSClaim", "MSClaimExcept", "MSDrop", "MSCompleted", "MSRead", "MSEnqueue"},
}
DISCOVERY_EXPORTS = {"MSStartDiscoveryV1", "MSUpdateDiscoveryV1", "MSStopDiscoveryV1"}
NETHERNET_EXPORTS = {"MSNNStartV1", "MSNNStop", "MSNNStatus", "MSNNClaim", "MSNNDrop",
                     "MSNNRead", "MSNNWrite", "MSNNSent", "MSNNLogin"}
PAIR = re.compile(rb"msrak-pair-sha256:[0-9a-f]{64}")


def server_manifest(version: str) -> bytes:
    # Match the Windows LL modpacker output, including CRLF, so archived
    # manifest hashes still identify the exact build the lab ran.
    template = (ROOT / "manifest.json").read_text(encoding="utf-8")
    text = template.replace("${modVersion}", version).replace("${modPlatform}", "server")
    return text.replace("\n", "\r\n").encode("utf-8")


def check_exports(name: str, path: Path) -> set[str]:
    # Parse the PE on disk. Never load a DLL into the packager's process.
    output = subprocess.run(["llvm-readobj", "--coff-exports", str(path)], capture_output=True,
                            text=True, encoding="utf-8", errors="replace", check=True).stdout
    found = set(re.findall(r"^\s*Name: (\S+)", output, flags=re.MULTILINE))
    if missing := EXPORTS[name] - found:
        raise ValueError(f"{name} missing exports {sorted(missing)}")
    return found


def check_installation(target: Target, server: Path) -> None:
    loader = server / target.install / "LeviLamina"
    manifest = read_json((loader / "manifest.json").read_bytes())
    if (manifest.get("name") != "LeviLamina" or manifest.get("version") != target.loader
            or not (loader / "LeviLamina.dll").is_file()):
        raise ValueError("installed LeviLamina does not match the selected host")
    # The preloader keeps the original under .bak. If both exist, a stale
    # backup cannot make an unrelated bedrock_server.exe eligible.
    originals = [p for p in (server / "bedrock_server.exe", server / "bedrock_server.exe.bak") if p.is_file()]
    if not originals:
        raise ValueError("missing original BDS image")
    for image in originals:
        with image.open("rb") as stream:
            if file_digest(stream, "sha256").hexdigest().upper() != target.sha256:
                raise ValueError(f"BDS image mismatch for {target.name}")


def receipt(target: Target, files: dict[str, str], stamp: str | None, binary: bytes = b"") -> dict:
    legacy = target.version in LEGACY_VERSIONS
    if legacy:
        status = "prerelease" if "-pre." in target.version else "local-candidate"
    else:
        candidate = "-" in target.version or (target.version == "1.0.0" and
            (target.name in ("121132", "2610") or b"MSNNStartV1" in binary))
        status = "candidate" if candidate else "release"
    return {"format": 1 if legacy else 2, "profile": asdict(target), "architecture": "windows-x64",
            "status": status,
            "install_directory": target.install + "/MagicStar",
            "required_local_input": {"config/start-game.definitions": DIGEST} if legacy else {},
            "managed_raknet_pair": stamp, "files": files}


def check_nethernet_pair(target: Target, binary: bytes, companion: bytes, exports: set[str]) -> None:
    if b"MAGICSTAR_ISOLATED_FIXTURE" in companion:
        raise ValueError("refusing a test-only login companion")
    # Keep previous single-transport ZIPs verifiable, but never mix their components.
    required = b"MSNNStartV1" in binary
    supplied = {name for name in exports if name.startswith("MSNN")}
    historical = target.version in LEGACY_VERSIONS or target.version == "1.0.0"
    if required or supplied or (target.managed_nethernet and not historical):
        if not target.managed_nethernet or not required or supplied != NETHERNET_EXPORTS:
            raise ValueError("incompatible managed NetherNet transport pair")


def verify(target: Target, archive: Path) -> dict:
    with ZipFile(archive) as bundle, TemporaryDirectory() as tmp:
        legacy = target.version in LEGACY_VERSIONS
        limits = dict(LEGACY_MEMBERS if legacy else MEMBERS)
        if target.managed_raknet and "-" not in target.version and TRANSPORT not in bundle.namelist():
            raise ValueError("release is missing the managed transport companion")
        if TRANSPORT in bundle.namelist():
            if not target.managed_raknet or (legacy and target.name != "2660"):
                raise ValueError("managed transport on an unverified host")
            limits[TRANSPORT] = 32 << 20
        members = checked_members(bundle, limits)
        check_manifest(bundle, members[MANIFEST], target.version)
        hashes = {}
        exports = {}
        for name in limits:
            if name == RECEIPT:
                continue
            if name in EXPORTS:
                hashes[name] = checked_dll_digest(bundle, members[name])
                local = Path(tmp) / Path(name).name
                local.write_bytes(bundle.read(name))
                exports[name] = check_exports(name, local)
            else:
                hashes[name] = sha256(bundle.read(name)).hexdigest()
                if name in TABLES and (members[name].file_size, hashes[name]) != TABLES[name]:
                    raise ValueError(f"runtime table mismatch: {name}")
        binary = (Path(tmp) / "MagicStar.dll").read_bytes()
        if b"MAGICSTAR_ISOLATED_FIXTURE" in binary:
            raise ValueError("refusing a test-only host build")
        check_nethernet_pair(target, binary, (Path(tmp) / "LegacyLogin.dll").read_bytes(), exports[LOGIN])
        if not target.matches_plugin(binary):
            raise ValueError("plugin does not match the archive profile")
        # Historical candidates predate the discovery ABI. Require its
        # complete export set whenever the native binding references it.
        if b"MSStartDiscoveryV1" in binary and not DISCOVERY_EXPORTS.issubset(exports[LOGIN]):
            raise ValueError("incompatible server discovery companion")
        stamps = set(PAIR.findall(binary))
        if len(stamps) != int(TRANSPORT in members):
            raise ValueError("missing or unexpected managed transport companion")
        stamp = next(iter(stamps)).decode("ascii") if stamps else None
        expected = receipt(target, hashes, stamp, binary)
        if read_json(bundle.read(RECEIPT)) != expected:
            raise ValueError("archive inventory or digest does not match the receipt")
        return expected


def package(target: Target, project: Path, archive: Path, login: Path,
            transport: Path | None = None) -> dict:
    verify_output(target, project)
    mod = project / "bin/MagicStar"
    files = {DLL: mod / "MagicStar.dll", MANIFEST: mod / "manifest.json", LOGIN: login,
             **{DIRECTORY + name: ROOT / name for name in NOTICES}}
    legacy = target.version in LEGACY_VERSIONS
    if not legacy:
        files.update({name: DATA_ROOT / Path(name).name for name in TABLES})
    stamp = None
    if transport:
        if not target.managed_raknet or (legacy and target.name != "2660"):
            raise ValueError("managed transport requires a NetherNet-capable host")
        files[TRANSPORT] = transport / "msrak.dll"
        header = (transport / "msrak.h").read_bytes()
        raw = header.rsplit(b'\n#define MAGICSTAR_TESTED_RAKNET_PAIR ', 1)[0]
        stamped, mark = checked_header(raw, files[TRANSPORT].read_bytes())
        if header != stamped or mark not in files[DLL].read_bytes():
            raise ValueError("transport header, DLL, source or linked plugin mismatch")
        stamp = mark.decode("ascii")
    if archive.exists():
        raise FileExistsError(archive)
    archive.parent.mkdir(parents=True, exist_ok=True)
    with TemporaryDirectory(dir=archive.parent) as tmp:
        staged = Path(tmp) / "candidate.zip"
        with ZipFile(staged, "x") as bundle:
            hashes = {}
            for name, path in sorted(files.items()):
                contents = path.read_bytes()
                hashes[name] = sha256(contents).hexdigest()
                bundle.writestr(ZipInfo(name), contents, compress_type=ZIP_DEFLATED)
            manifest = json.dumps(receipt(target, hashes, stamp, files[DLL].read_bytes()), sort_keys=True, indent=2) + "\n"
            bundle.writestr(ZipInfo(RECEIPT), manifest, compress_type=ZIP_DEFLATED)
        verified = verify(target, staged)
        staged.rename(archive)
        return verified


def main() -> None:
    profiles = targets()
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("target", choices=profiles)
    parser.add_argument("archive", type=Path)
    parser.add_argument("--verify", action="store_true", help="check an existing candidate")
    parser.add_argument("--server", type=Path, help="check the local loader and original BDS before installation")
    parser.add_argument("--definitions", type=Path, help="check locally supplied definitions without bundling them")
    parser.add_argument("--components", type=Path, help="check optional early 1.21 component metadata locally")
    parser.add_argument("--login", type=Path, help="verified LegacyLogin.dll from tools/legacy_login/build.ps1")
    parser.add_argument("--transport", type=Path, help="checked header and msrak.dll pair for a dual host")
    args = parser.parse_args()
    target = profiles[args.target]
    project = ROOT / "build/hosts" / target.name
    if args.server:
        check_installation(target, args.server)
    if args.definitions:
        verified_definitions(args.definitions)
    if args.components:
        verified_components(args.components)
    if args.verify:
        if args.login or args.transport:
            parser.error("verify reads companions from the archive")
        verify(target, args.archive)
    else:
        package(target, project, args.archive, args.login or project / "bin/MagicStar/LegacyLogin.dll", args.transport)
    with args.archive.open("rb") as stream:
        print(f"{file_digest(stream, 'sha256').hexdigest()}  {args.archive}")


if __name__ == "__main__":
    main()
