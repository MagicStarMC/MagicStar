#!/usr/bin/env python3
"""Verify original Windows 26.32 inputs. Not a release or gameplay preflight."""

import argparse
import hashlib
import json
from pathlib import Path
import subprocess
from zipfile import BadZipFile, ZipFile
import zlib

from check_backend_candidate import BDS, LOADER, RUNTIME_DATA, read_signed_image, read_windows_server_manifest
from check_release_zip import ROOT, read_json


BACKEND_PINS = ROOT / "config/backends"
PINS = {BDS: "1.26.32", LOADER: "26.32.0", RUNTIME_DATA: "26.32.2-server.4"}
BDS_ZIP = "865654f285231ee5e58fc1511d230a0d1b7c84e0024962af41074211619aeadf"
BDS_EXE = "10c680f00faffecdfb3743c5a8a71d6c73f176d148173ca19a99b0c80e40a83f"
LL_ZIP = "6bb41f35b60fc5d1f03dbeabdb176eba11d6932e8484fb324da4d390fcc669f3"
DATA_ZIP = "aeb1253d61012cdd217f9bf3a986bb33f14838c3532fb01f1c9d978c08344bd7"
REVISION = "ba81d713aa983bb6bc26fe662a9934c5de1838a5"
JSON_TREE = "806333fcc571b60de7a9a8f7fa7317ed0d42c601"


def require(condition, message):
    if not condition:
        raise ValueError(message)


def check_package(path, expected, member):
    with path.open("rb") as source:
        require(hashlib.file_digest(source, "sha256").hexdigest() == expected,
                f"Wrong upstream archive for {member}")
        source.seek(0)
        with ZipFile(source) as bundle, bundle.open(member) as entry:
            digest = hashlib.file_digest(entry, "sha256").hexdigest()
    return {"archive_sha256": expected, "member": member, "member_sha256": digest}


def git_id(kind, data):
    # Git object IDs identify this historic tree; distribution ZIPs use SHA-256.
    return hashlib.sha1(kind + b" " + str(len(data)).encode() + b"\0" + data).digest()


def check_schemas(archive):
    return check_schema_tree(archive, revision=REVISION, tree=JSON_TREE, protocol=1001,
                             version="1.26.30", packet_count=203)


def check_schema_tree(archive, *, revision, tree, protocol, version, packet_count):
    """Verify the original Git tree, including its type index, without extracting files."""
    prefix = f"bedrock-protocol-docs-{revision}/json/"
    files = {}
    remaining = 2 << 20
    with ZipFile(archive) as source:
        for info in source.infolist():
            if not info.filename.startswith(prefix) or info.is_dir():
                continue
            name = info.filename[len(prefix):]
            remaining -= info.file_size
            require(info.orig_filename == info.filename and name.isascii() and name.endswith(".json")
                    and "/" not in name and "\\" not in name and name not in files
                    and 0 < info.file_size and remaining >= 0 and len(files) <= packet_count,
                    "Invalid or duplicate Mojang schema entry")
            files[name] = source.read(info)
    nodes = b"".join(b"100644 " + name.encode() + b"\0" + git_id(b"blob", data)
                     for name, data in sorted(files.items()))
    require(len(files) == packet_count + 1 and git_id(b"tree", nodes).hex() == tree,
            f"Mojang json/ tree does not match the reviewed {version} source")
    # __protocoldoc.json is the type index, not a packet schema.
    files.pop("__protocoldoc.json")
    ids = set()
    for data in files.values():
        schema = read_json(data)
        packet = schema["$metaProperties"]["[cereal:packet]"]
        require(schema["x-protocol-version"] == protocol and schema["x-minecraft-version"] == version
                and type(packet) is int and packet >= 0 and packet not in ids, f"Invalid {protocol} packet schema")
        ids.add(packet)
    return {"revision": revision, "json_git_tree": tree, "protocol": protocol,
            "minecraft_version": version, "packet_count": len(ids)}


def check_inputs(args):
    profile = read_json((BACKEND_PINS / "2632-image.json").read_bytes())
    require(profile["protocol"] == 1001 and profile["bds_image_version"] == "1.26.32.2"
            and profile["bds_image_sha256"].lower() == BDS_EXE, "Unexpected 26.32 image profile")
    manifest = read_windows_server_manifest(BACKEND_PINS / "2632-legacy-tooth.json", "github.com/MagicStarMC/MagicStar")
    deps = manifest.variant["dependencies"]
    require(all(deps.get(key) == version for key, version in PINS.items()), "Wrong 26.32 installer pins")
    bds = check_package(args.bds, BDS_ZIP, "bedrock_server.exe")
    require(bds["member_sha256"] == BDS_EXE, "Wrong original executable inside BDS ZIP")
    image = read_signed_image(args.image)
    require(image["sha256"] == BDS_EXE and image["machine"] == "0x8664"
            and image["authenticode"] == "Valid" and image["publisher"] == "Microsoft Corporation",
            "Expected the original, Microsoft-signed Windows x64 BDS executable")
    # This particular signed image has no FileVersion or ProductVersion resources.
    # The version is tied to the exact original distribution, not inferred from a filename.
    for field in ("file_version", "product_version"):
        require(image[field] in (None, "", profile["bds_image_version"]), f"Conflicting BDS {field}")
    return {
        "outcome": "legacy_inputs_verified_only", "installer_pins": PINS,
        "bds": bds, "image": image,
        "levilamina": check_package(args.levilamina, LL_ZIP, "LeviLamina/LeviLamina.dll"),
        "runtime": check_package(args.runtime, DATA_ZIP, "bedrock_runtime_data"),
        "mojang_source": check_schemas(args.schemas),
        "release_metadata_verified": False, "runtime_tested": False,
    }


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for option, description in (
        ("bds", "Official 1.26.32.2 Windows server ZIP"),
        ("image", "Original bedrock_server.exe or unchanged .exe.bak"),
        ("levilamina", "Official 26.32.0 server ZIP"),
        ("runtime", "Official 26.32.2-server.4 Windows x64 ZIP"),
        ("schemas", f"Mojang bedrock-protocol-docs source ZIP at {REVISION}"),
    ):
        parser.add_argument("--" + option, type=Path, required=True, help=description)
    try:
        result = check_inputs(parser.parse_args())
    except (OSError, ValueError, KeyError, TypeError, AttributeError, BadZipFile,
            RuntimeError, subprocess.SubprocessError, zlib.error) as error:
        parser.exit(1, f"26.32 input check failed: {error}\n")
    print(json.dumps(result, indent=2))


if __name__ == "__main__":
    main()
