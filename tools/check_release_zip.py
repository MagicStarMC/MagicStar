"""Check the MagicStar Windows x64 release ZIP without extracting or running it."""

import argparse
import hashlib
import json
from pathlib import Path
import re
import stat
import struct
import tomllib
from zipfile import BadZipFile, ZIP_DEFLATED, ZIP_STORED, ZipFile
import zlib


ROOT = Path(__file__).resolve().parents[1]
DIRECTORY = "MagicStar/"
DLL = DIRECTORY + "MagicStar.dll"
MANIFEST = DIRECTORY + "manifest.json"
LIMITS = {DLL: 128 * 1024 * 1024, MANIFEST: 64 * 1024}
TRANSPORT = DIRECTORY + "msrak.dll"
NOTICES = (
    "LICENSE", "THIRD_PARTY_NOTICES.md", "licenses/COPYING", "licenses/COPYING.LESSER",
    "licenses/fmt-MIT.txt", "licenses/JSPrismarine-MIT.txt", "licenses/CloudburstMC-Data-APACHE-2.0.txt",
    "licenses/go-raknet-MIT.txt", "licenses/Go-BSD.txt",
)
DUAL_LIMITS = {**LIMITS, TRANSPORT: 32 << 20, **{DIRECTORY + p: 128 << 10 for p in NOTICES}}
VERSION = re.compile(r"[0-9]+\.[0-9]+\.[0-9]+(?:-[0-9A-Za-z.-]+)?(?:\+[0-9A-Za-z.-]+)?")
COFF = struct.Struct("<4sHHIIIHH")


def read_json(data):
    def object_from_pairs(pairs):
        result = {}
        for key, value in pairs:
            if key in result:
                raise ValueError(f"Duplicate JSON key: {key!r}")
            result[key] = value
        return result

    def reject_constant(value):
        raise ValueError(f"Invalid JSON value: {value}")

    value = json.loads(data, object_pairs_hook=object_from_pairs, parse_constant=reject_constant)
    if not isinstance(value, dict):
        raise ValueError("Expected a JSON object")
    return value


def checkout_version():
    with (ROOT / "lip.toml").open("rb") as source:
        version = tomllib.load(source).get("version")
    if version != read_json((ROOT / "tooth.json").read_bytes()).get("version"):
        raise ValueError("lip.toml and tooth.json disagree on the release version")
    return version


def checked_members(bundle, limits=LIMITS):
    members = {}
    for info in bundle.infolist():
        name = info.orig_filename
        if name != info.filename or (name != DIRECTORY and name not in limits):
            raise ValueError(f"Unexpected ZIP path: {name!r}; files must be under MagicStar/")
        if name in members:
            raise ValueError(f"Duplicate ZIP path: {name!r}")
        directory = name == DIRECTORY
        mode = stat.S_IFMT(info.external_attr >> 16)
        if (mode not in (0, stat.S_IFDIR if directory else stat.S_IFREG)
                or (not directory and info.external_attr & 0x10)):
            raise ValueError(f"ZIP member has the wrong file type: {name}")
        if info.flag_bits & 1 or info.compress_type not in (ZIP_STORED, ZIP_DEFLATED):
            raise ValueError(f"ZIP member must use unencrypted store or deflate: {name}")
        if (directory and info.file_size != 0) or (
                not directory and not 0 < info.file_size <= limits[name]):
            raise ValueError(f"ZIP member size is outside the release limits: {name}")
        members[name] = info
    if missing := limits.keys() - members.keys():
        raise ValueError(f"Missing ZIP paths: {', '.join(sorted(missing))}")
    return members


def check_manifest(bundle, info, version):
    metadata = read_json(bundle.read(info))
    fields = {"name": "MagicStar", "entry": "MagicStar.dll", "type": "native",
              "platform": "server", "version": version}
    for key, expected in fields.items():
        actual = metadata.get(key)
        if actual != expected:
            raise ValueError(f"{MANIFEST}: {key} must be {expected!r}, got {actual!r}")


def checked_dll_digest(bundle, info):
    # PE/COFF: https://learn.microsoft.com/en-us/windows/win32/debug/pe-format
    with bundle.open(info) as source:
        dos = source.read(64)
        if len(dos) != 64 or dos[:2] != b"MZ":
            raise ValueError(f"{info.filename}: missing DOS image header")
        pe_offset = struct.unpack_from("<I", dos, 60)[0]
        if not 64 <= pe_offset <= info.file_size - COFF.size - 2:
            raise ValueError(f"{info.filename}: invalid PE header offset")
        source.seek(pe_offset)
        coff = source.read(COFF.size)
        if len(coff) != COFF.size:
            raise ValueError(f"{info.filename}: truncated PE header")
        signature, machine, section_count, _, _, _, optional_size, flags = COFF.unpack(coff)
        if (signature != b"PE\0\0" or machine != 0x8664 or not flags & 0x2000
                or source.read(2) != b"\x0b\x02"):
            raise ValueError(f"{info.filename}: expected a Windows x64 PE32+ DLL")
        if (section_count == 0 or optional_size < 112
                or pe_offset + COFF.size + optional_size + 40 * section_count > info.file_size):
            raise ValueError(f"{info.filename}: invalid PE image headers")
        source.seek(0)
        # Read the full member to check its ZIP CRC and compare the actual bytes.
        return hashlib.file_digest(source, "sha256").hexdigest()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("zip", type=Path, help="Final Windows x64 server ZIP")
    parser.add_argument("--version", help="Expected version (defaults to matching lip.toml and tooth.json)")
    parser.add_argument("--dll", type=Path, help="Compare the ZIP DLL with the file from this build")
    parser.add_argument("--json", action="store_true",
                        help="Emit a success receipt with ZIP and DLL SHA-256 digests")
    args = parser.parse_args()
    try:
        version = args.version if args.version is not None else checkout_version()
        if not isinstance(version, str) or not VERSION.fullmatch(version):
            raise ValueError("Specify a release version such as 0.2.0 or 0.2.1-rc.1")
        with args.zip.open("rb") as archive:
            with ZipFile(archive) as bundle:
                dual = tuple(map(int, version.split("-")[0].split("+")[0].split("."))) >= (0, 3, 1)
                members = checked_members(bundle, DUAL_LIMITS if dual else LIMITS)
                check_manifest(bundle, members[MANIFEST], version)
                digest = checked_dll_digest(bundle, members[DLL])
                if dual:
                    transport_digest = checked_dll_digest(bundle, members[TRANSPORT])
                    for notice in NOTICES:
                        bundle.read(members[DIRECTORY + notice])
            if args.json:
                zip_size = archive.seek(0, 2)
                archive.seek(0)
                zip_digest = hashlib.file_digest(archive, "sha256").hexdigest()
        if args.dll is not None:
            with args.dll.open("rb") as built:
                expected = hashlib.file_digest(built, "sha256").hexdigest()
            if digest != expected:
                raise ValueError(f"{DLL} differs from the build DLL: {args.dll}")
    except (BadZipFile, OSError, ValueError, zlib.error) as error:
        parser.exit(1, f"Release ZIP check failed: {error}\n")
    if args.json:
        receipt = {
            "schema_version": 1,
            "version": version,
            "target": "windows-x64-server",
            "zip": {"size_bytes": zip_size, "sha256": zip_digest},
            "dll": {"size_bytes": members[DLL].file_size, "sha256": digest,
                    "compared_to_build": args.dll is not None},
        }
        if dual:
            receipt["transport"] = {"size_bytes": members[TRANSPORT].file_size, "sha256": transport_digest}
        print(json.dumps(receipt, indent=2))
        return
    print(f"MagicStar {version}: Windows x64 server ZIP OK")
    print(f"DLL SHA-256: {digest}")


if __name__ == "__main__":
    main()
