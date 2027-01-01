"""Stage or verify the dual-transport release ZIP. Does not install or publish it."""

import argparse
import hashlib
from io import BytesIO
import json
from pathlib import Path
import re
import subprocess
from zipfile import BadZipFile, ZIP_DEFLATED, ZipFile, ZipInfo

from check_managed_raknet import checked_header
from check_release_zip import (
    DIRECTORY, DLL, DUAL_LIMITS, MANIFEST, NOTICES, ROOT, TRANSPORT, checked_dll_digest,
    checked_members, check_manifest, checkout_version, read_json,
)


def check_transport(path):
    # Check the actual export table without loading a DLL into the verification process.
    definition = (ROOT / "tools/managed_raknet/native/msrak.def").read_text(encoding="ascii")
    required = set(re.findall(r"^\s*(MS\w+)\s*$", definition, re.MULTILINE))
    exports = subprocess.check_output(["llvm-readobj", "--coff-exports", path]).decode(errors="replace")
    actual = set(re.findall(r"^\s*Name:\s+(MS\w+)\s*$", exports, re.MULTILINE))
    if not required or not required <= actual:
        raise ValueError("Missing managed RakNet exports: " + ", ".join(sorted(required - actual)))
    modules = subprocess.check_output(["go", "version", "-m", path]).decode(errors="replace").splitlines()
    fields = [line.split() for line in modules]
    if (["path", "magicstar/managedraknet"] not in fields or
            ["build", "-trimpath=true"] not in fields or
            ["build", "-buildmode=c-shared"] not in fields or
            ["=>", "../raknet", "(devel)"] not in fields):
        raise ValueError("Rebuild the transport using check_managed_raknet.py")


def build_inputs(plugin, transport):
    paths = {DLL: plugin / "MagicStar.dll", MANIFEST: plugin / "manifest.json", TRANSPORT: transport}
    paths.update({DIRECTORY + name: ROOT / name for name in NOTICES})
    for member, path in paths.items():
        if not 0 < path.stat().st_size <= DUAL_LIMITS[member]:
            raise ValueError(f"Invalid build input size for {member}")
    metadata = read_json(paths[MANIFEST].read_bytes())
    version = metadata.get("version")
    if version != checkout_version() or set(metadata) != {"name", "entry", "version", "type", "platform"}:
        raise ValueError("Expected a dual-transport release manifest")
    image = paths[DLL].read_bytes()
    if not all(marker in image for marker in (b"MSClaimAvailable", b"MSSetServerStatus",
                                               b"MagicStar dual_transport status=requested",
                                               b"MagicStar mixed_players tick=")):
        raise ValueError("Build MagicStar with both managed_raknet_lab and mixed_native_lanes")
    check_transport(transport)
    header = transport.with_name("msrak.h").read_bytes()
    raw, _, _ = header.partition(b"\n#define MAGICSTAR_TESTED_RAKNET_PAIR ")
    checked, stamp = checked_header(raw, transport.read_bytes())
    if header != checked or stamp not in image:
        raise ValueError("The plugin, header and loopback-tested transport must come from the same build")
    return version, paths


def verify(archive, version, paths):
    digests = {}
    with ZipFile(archive) as bundle:
        members = checked_members(bundle, DUAL_LIMITS)
        check_manifest(bundle, members[MANIFEST], version)
        for member, path in paths.items():
            if member in (DLL, TRANSPORT):
                digest = checked_dll_digest(bundle, members[member])
                with path.open("rb") as built:
                    if digest != hashlib.file_digest(built, "sha256").hexdigest():
                        raise ValueError(f"{member} differs from this build")
                digests[member] = digest
            elif bundle.read(members[member]) != path.read_bytes():
                raise ValueError(f"{member} differs from its source")
    return digests


def stage(destination, version, paths):
    # Verify the full contents before creating a file. Never replace a prior candidate.
    archive = BytesIO()
    with ZipFile(archive, "w") as bundle:
        for name, path in paths.items():
            bundle.writestr(ZipInfo(name), path.read_bytes(), compress_type=ZIP_DEFLATED)
    digests = verify(archive, version, paths)
    with destination.open("xb") as output:
        output.write(archive.getbuffer())
    return digests


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("zip", type=Path)
    parser.add_argument("--plugin", type=Path, default=ROOT / "bin/MagicStar")
    parser.add_argument("--transport", type=Path, required=True, help="tested msrak.dll from this build")
    parser.add_argument("--verify", action="store_true", help="check an existing archive against its inputs")
    args = parser.parse_args()
    try:
        version, paths = build_inputs(args.plugin.resolve(), args.transport.resolve())
        check = verify if args.verify else stage
        digests = check(args.zip, version, paths)
        with args.zip.open("rb") as archive:
            digest = hashlib.file_digest(archive, "sha256").hexdigest()
        print(json.dumps({"version": version, "zip_sha256": digest, "dll_sha256": digests}))
    except (OSError, ValueError, BadZipFile, subprocess.CalledProcessError) as error:
        parser.error(str(error))


if __name__ == "__main__":
    main()
