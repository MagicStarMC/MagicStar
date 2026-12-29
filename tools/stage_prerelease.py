"""Promote the exact five DLL sets from the audited matrix and verify downloaded assets."""
import argparse
from dataclasses import asdict, replace
from hashlib import sha256
from pathlib import Path
from tempfile import TemporaryDirectory
from zipfile import ZipFile

from build_backend import ROOT, Target, release_targets as targets
from check_release_zip import DLL, TRANSPORT, checkout_version, read_json
from package_backend import LOGIN, package, server_manifest, verify


EVIDENCE = ROOT / "docs/evidence/multi-backend"


def reviewed_target(target: Target, record: dict) -> Target:
    candidate = replace(target, version=record["target"]["version"])
    server = record["server"]
    if (asdict(candidate) != record["target"] or not server["clean_exit"]
            or server["archive_sha256"] != record["preflight"]["archive"]
            or server["archive"] != f"MagicStar-LL-{target.loader}-windows-x64.zip"):
        raise ValueError("candidate and release target differ")
    return candidate


def check_libraries(target: Target, files: dict, record: dict):
    for name in (DLL, LOGIN, TRANSPORT):
        measured = record["server"]["files"].get(target.install + "/" + name)
        if (not measured and name != TRANSPORT) or files.get(name) != measured or (
                record["preflight"]["files"].get(name) != measured):
            raise ValueError(f"{target.name} differs from the measured {name}")


def promote(target: Target, record: dict, source: Path, destination: Path, transport: Path):
    candidate = reviewed_target(target, record)
    if sha256(source.read_bytes()).hexdigest() != record["server"]["archive_sha256"]:
        raise ValueError(f"{target.name} candidate was not the measured archive")
    checked = verify(candidate, source)
    check_libraries(target, checked["files"], record)
    with TemporaryDirectory() as tmp, ZipFile(source) as bundle:
        project = Path(tmp)
        mod = project / "bin/MagicStar"
        mod.mkdir(parents=True)
        for member in (DLL, LOGIN):
            (mod / Path(member).name).write_bytes(bundle.read(member))
        (mod / "manifest.json").write_bytes(server_manifest(target.version))
        receipt = package(target, project, destination, mod / Path(LOGIN).name,
                          transport if TRANSPORT in checked["files"] else None)
        check_libraries(target, receipt["files"], record)


def release_set(directory: Path, candidates: Path | None = None, transport: Path | None = None):
    version = checkout_version()
    profiles = targets()
    if ("-pre." not in version or not all(t.version == version for t in profiles.values())
            or set(profiles) != {"2620", "2632", "2640", "2651", "2660"}):
        raise ValueError("expected matching prerelease versions and all five targets")
    checksums = read_json((EVIDENCE / "checksums.json").read_bytes())
    if candidates is not None:
        if transport is None:
            raise ValueError("need the tested 26.60 transport pair")
        directory.mkdir(parents=True, exist_ok=False)
    receipts = []
    for key, target in profiles.items():
        raw = (EVIDENCE / f"{key}.json").read_bytes()
        if sha256(raw).hexdigest() != checksums[f"{key}.json"]:
            raise ValueError(f"{key} evidence checksum mismatch")
        record = read_json(raw)
        archive = directory / f"MagicStar-LL-{target.loader}-windows-x64.zip"
        if candidates is not None:
            promote(target, record, candidates / archive.name, archive, transport)
        else:
            reviewed_target(target, record)
        release = verify(target, archive)
        check_libraries(target, release["files"], record)
        receipts.append(f"{sha256(archive.read_bytes()).hexdigest()}  {archive.name}\n")
    contents = "".join(receipts).encode("ascii")
    manifest = directory / "SHA256SUMS.txt"
    if candidates is not None:
        with manifest.open("xb") as stream:
            stream.write(contents)
    if manifest.read_bytes() != contents:
        raise ValueError("SHA256SUMS.txt does not match the verified release archives")
    print(f"MagicStar v{version}: five ZIPs match the measured DLLs and release checksums")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("directory", type=Path, help="release assets directory")
    parser.add_argument("--candidates", type=Path, help="create a new directory using the verified candidate ZIPs")
    parser.add_argument("--transport", type=Path, help="tested msrak.h and msrak.dll pair, only for packaging")
    args = parser.parse_args()
    if (args.candidates is None) != (args.transport is None):
        parser.error("specify both --candidates and --transport, or neither for verification")
    release_set(args.directory, args.candidates, args.transport)
