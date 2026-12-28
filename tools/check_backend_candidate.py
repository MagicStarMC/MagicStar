#!/usr/bin/env python3
"""Compare a signed Windows BDS image with local public release declarations."""

from __future__ import annotations

import argparse
from dataclasses import dataclass
import hashlib
import json
import os
from pathlib import Path
import re
import struct
import subprocess
import sys
import tomllib
from zipfile import BadZipFile

from compare_mojang_protocol import load_metadata


BDS = "github.com/LiteLDev/bds"
LOADER = "github.com/LiteLDev/LeviLamina"
RUNTIME_DATA = "github.com/LiteLDev/bedrock-runtime-data"
IMAGE_VERSION = r"\d+\.\d+\.\d+\.\d+"
SERVER_DATA_VERSION = r"(\d+\.\d+\.\d+)-server\.\d+"
WINDOWS_IMAGE_SOURCE = re.compile(rf"\bversion://windows/({IMAGE_VERSION})(?=$|[\s\"'])")
PROJECT_PROFILE = Path(__file__).resolve().parents[1] / "config" / "backend-image.json"

READ_IMAGE_RESOURCES = """
$ErrorActionPreference = 'Stop'
$image = Get-Item -LiteralPath $env:MAGICSTAR_CANDIDATE_IMAGE
$signature = Get-AuthenticodeSignature -LiteralPath $image.FullName
$publisher = if ($signature.SignerCertificate) {
    $signature.SignerCertificate.GetNameInfo(
        [System.Security.Cryptography.X509Certificates.X509NameType]::SimpleName, $false
    )
}
[pscustomobject]@{
    file_version = $image.VersionInfo.FileVersion
    product_version = $image.VersionInfo.ProductVersion
    authenticode = $signature.Status.ToString()
    publisher = $publisher
} | ConvertTo-Json -Compress
"""


@dataclass(frozen=True)
class ServerManifest:
    version: str
    variant: dict
    sha256: str


@dataclass(frozen=True)
class ImageProfile:
    bds_image_version: str
    bds_image_sha256: str
    protocol: int
    metadata_sha256: str

    @classmethod
    def read(cls, path: Path) -> ImageProfile:
        pins = json.loads(path.read_bytes())
        if not isinstance(pins, dict):
            raise ValueError(f"{path}: expected an image profile object")
        version = pins.get("bds_image_version")
        if not isinstance(version, str) or not re.fullmatch(IMAGE_VERSION, version):
            raise ValueError(f"{path}: expected a four-component bds_image_version")
        protocol = pins.get("protocol")
        if type(protocol) is not int or protocol <= 0:
            raise ValueError(f"{path}: expected a positive integer protocol")
        for name in ("bds_image_sha256", "metadata_sha256"):
            if not isinstance(pins.get(name), str) or not re.fullmatch(r"[0-9a-fA-F]{64}", pins[name]):
                raise ValueError(f"{path}: expected a SHA-256 digest for {name}")
        return cls(version, pins["bds_image_sha256"].lower(), protocol, pins["metadata_sha256"].lower())


def read_windows_server_manifest(path: Path, package: str) -> ServerManifest:
    contents = path.read_bytes()
    if path.suffix.lower() == ".toml":
        manifest = tomllib.loads(contents.decode("utf-8"))
        if manifest.get("format") != 4 or not isinstance(manifest.get("variants"), dict):
            raise ValueError(f"{path.name} does not use lip format 4")
        identity = manifest.get("id")
        candidates = (entry for entries in manifest["variants"].values() for entry in entries)
        servers = [entry for entry in candidates
                   if entry.get("platform") == "win-x64" and entry.get("side") == "server"]
    else:
        manifest = json.loads(contents)
        if not isinstance(manifest, dict) or manifest.get("format_version") != 3:
            raise ValueError(f"{path.name} does not use tooth format 3")
        identity = manifest.get("tooth")
        servers = [entry for entry in manifest.get("variants", [])
                   if entry.get("platform") == "win-x64" and entry.get("label", "") in ("", "server")]
    if identity != package:
        raise ValueError(f"{path.name} is not a manifest for {package}")
    if len(servers) != 1:
        raise ValueError(f"{path.name} has {len(servers)} Windows x64 server entries")
    version = manifest.get("version")
    if not isinstance(version, str) or not version:
        raise ValueError(f"{path.name} has no package version")
    return ServerManifest(version, servers[0], hashlib.sha256(contents).hexdigest())


def read_bds_package(path: Path) -> dict:
    package = read_windows_server_manifest(path, BDS)
    hooks = package.variant.get("hooks", package.variant.get("scripts", {}))
    commands = (*hooks.get("install", []), *hooks.get("post_install", []))
    image_versions = {version for command in commands for version in WINDOWS_IMAGE_SOURCE.findall(command)}
    if len(image_versions) != 1:
        raise ValueError(f"{path.name} does not declare one Windows BDS image version")
    return {"version": package.version, "image_version": image_versions.pop(), "sha256": package.sha256}


def read_loader(path: Path) -> dict:
    package = read_windows_server_manifest(path, LOADER)
    deps = package.variant.get("deps", package.variant.get("dependencies", {}))
    return {"version": package.version, "bds_package": deps.get(BDS),
            "runtime_data": deps.get(RUNTIME_DATA), "sha256": package.sha256}


def read_sdk_recipe(path: Path) -> dict:
    # The xmake repository identifies each SDK release in the recipe filename.
    version = path.stem.replace("_", ".")
    if not re.fullmatch(r"\d+\.\d+\.\d+", version):
        raise ValueError("use the published SDK recipe filename, for example 26_60_9.lua")
    contents = path.read_bytes()
    blocks = re.findall(r"^\s*local\s+deps_server\s*=\s*\{([^}]*)\}", contents.decode("utf-8"), re.M)
    if len(blocks) != 1:
        raise ValueError(f"{path.name} does not declare one SDK server dependency list")
    pins = re.findall(rf"""['"]bedrockdata\s+v?({SERVER_DATA_VERSION})['"]""", blocks[0])
    if len(pins) != 1:
        raise ValueError(f"{path.name} does not pin one SDK server runtime data release")
    return {"version": version, "runtime_data": pins[0][0], "sha256": hashlib.sha256(contents).hexdigest()}


def read_runtime_data(path: Path) -> dict:
    package = read_windows_server_manifest(path, RUNTIME_DATA)
    if not re.fullmatch(SERVER_DATA_VERSION, package.version):
        raise ValueError(f"{path.name} is not a versioned server runtime data package")
    return {"version": package.version, "sha256": package.sha256}


def read_signed_image(path: Path) -> dict:
    path = path.resolve(strict=True)
    with path.open("rb") as stream:
        original = os.fstat(stream.fileno())
        dos_header = stream.read(64)
        if len(dos_header) != 64 or not dos_header.startswith(b"MZ"):
            raise ValueError("the image is not a Windows executable")
        stream.seek(struct.unpack_from("<I", dos_header, 60)[0])
        pe_header = stream.read(6)
        if len(pe_header) != 6 or not pe_header.startswith(b"PE\0\0"):
            raise ValueError("the image has no PE machine header")
        machine = struct.unpack_from("<H", pe_header, 4)[0]
        stream.seek(0)
        digest = hashlib.file_digest(stream, "sha256").hexdigest()
    environment = {**os.environ, "MAGICSTAR_CANDIDATE_IMAGE": str(path)}
    signature = subprocess.run(
        ["pwsh", "-NoLogo", "-NoProfile", "-NonInteractive", "-Command", READ_IMAGE_RESOURCES],
        env=environment, capture_output=True, check=True, text=True, encoding="utf-8", timeout=60,
    )
    current = path.stat()
    if (original.st_ino, original.st_size, original.st_mtime_ns) != (current.st_ino, current.st_size, current.st_mtime_ns):
        raise ValueError("the executable changed while its signature was being read")
    return {**json.loads(signature.stdout), "sha256": digest, "machine": f"0x{machine:04x}"}


def runtime_image_version(pin: str | None) -> str | None:
    version = re.fullmatch(SERVER_DATA_VERSION, pin) if isinstance(pin, str) else None
    return version[1] if version else None


def check_candidate(args: argparse.Namespace) -> dict:
    image = read_signed_image(args.image)
    _, _, metadata = load_metadata(args.metadata)
    bds = read_bds_package(args.bds_package) if args.bds_package else {}
    loader = read_loader(args.loader_manifest) if args.loader_manifest else {}
    sdk = read_sdk_recipe(args.sdk_recipe) if args.sdk_recipe else {}
    runtime = read_runtime_data(args.runtime_data_manifest) if args.runtime_data_manifest else {}

    manifests = {"bds": bds, "loader": loader, "sdk_recipe": sdk, "runtime_data": runtime}
    return compare_declarations(image, metadata, manifests, args.protocol, getattr(args, "candidate_profile", None),
                                image_sha256=args.image_sha256, metadata_sha256=args.metadata_sha256)


def compare_declarations(image: dict, metadata: dict, manifests: dict, protocol: int,
                         candidate_profile: Path | None, *, image_sha256: str | None = None,
                         metadata_sha256: str | None = None) -> dict:
    """Apply the same version and digest pins to fresh or archived observations."""
    bds, loader = manifests["bds"], manifests["loader"]
    sdk, runtime = manifests["sdk_recipe"], manifests["runtime_data"]
    version = image["file_version"]
    if not isinstance(version, str) or not re.fullmatch(IMAGE_VERSION, version):
        raise ValueError("the image has no four-component file version")
    runtime_image = version.split(".", 1)[1]
    checks = [
        ("windows_machine", "0x8664", image["machine"]),
        ("authenticode", "Valid", image["authenticode"]),
        ("publisher", "Microsoft Corporation", image["publisher"]),
        ("product_version", version, image["product_version"]),
        ("mojang_protocol", protocol, metadata["protocol"]),
        ("bds_package_image", version, bds.get("image_version")),
        ("loader_bds_package", bds.get("version"), loader.get("bds_package")),
        ("loader_sdk_version", loader.get("version"), sdk.get("version")),
        ("loader_sdk_runtime_data", loader.get("runtime_data"), sdk.get("runtime_data")),
        ("runtime_data_manifest", loader.get("runtime_data"), runtime.get("version")),
        ("loader_runtime_image", runtime_image, runtime_image_version(loader.get("runtime_data"))),
        ("sdk_runtime_image", runtime_image, runtime_image_version(sdk.get("runtime_data"))),
        ("runtime_data_image", runtime_image, runtime_image_version(runtime.get("version"))),
    ]
    project = ImageProfile.read(PROJECT_PROFILE)
    profiles = {}
    if candidate_profile:
        profiles["candidate"] = ImageProfile.read(candidate_profile)
    # A review for another release cannot reassign the project's executable to a different protocol.
    if not profiles or image["sha256"] == project.bds_image_sha256:
        profiles["project"] = project
    for source, profile in profiles.items():
        checks.extend([
            (f"{source}_image_version", profile.bds_image_version, version),
            (f"{source}_image_sha256", profile.bds_image_sha256, image["sha256"]),
            (f"{source}_declared_protocol", profile.protocol, protocol),
            (f"{source}_archive_protocol", profile.protocol, metadata["protocol"]),
            (f"{source}_metadata_sha256", profile.metadata_sha256, metadata["sha256"]),
        ])
    if image_sha256:
        checks.append(("image_sha256", image_sha256, image["sha256"]))
    if metadata_sha256:
        checks.append(("metadata_sha256", metadata_sha256, metadata["sha256"]))

    observations = []
    for name, expected, observed in checks:
        if expected is None or observed is None:
            status = "missing"
        else:
            status = "match" if expected == observed else "mismatch"
        observations.append({"check": name, "status": status, "expected": expected, "observed": observed})
    statuses = {check["status"] for check in observations}
    if "mismatch" in statuses:
        outcome = "mismatch"
    elif "missing" in statuses:
        outcome = "incomplete"
    else:
        outcome = "manifests_match"
    return {"outcome": outcome, "image": image, "metadata": metadata,
            "manifests": manifests, "checks": observations}


def sha256_argument(value: str) -> str:
    if not re.fullmatch(r"[0-9a-fA-F]{64}", value):
        raise argparse.ArgumentTypeError("expected a SHA-256 digest")
    return value.lower()


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--image", type=Path, required=True, help="original Windows BDS executable")
    parser.add_argument("--metadata", type=Path, required=True, help="Mojang release metadata.zip")
    parser.add_argument("--protocol", type=int, required=True, help="expected candidate protocol")
    parser.add_argument("--candidate-profile", type=Path,
                        help="independently reviewed JSON pins for another release, in config/backend-image.json format")
    parser.add_argument("--bds-package", type=Path, help="BDS tooth.json or lip.toml")
    parser.add_argument("--loader-manifest", type=Path, help="LeviLamina tooth.json or lip.toml")
    parser.add_argument("--sdk-recipe", type=Path, help="versioned LeviLamina server SDK xmake recipe")
    parser.add_argument("--runtime-data-manifest", type=Path, help="server runtime data tooth.json or lip.toml")
    parser.add_argument("--image-sha256", type=sha256_argument, help="pin the expected executable digest")
    parser.add_argument("--metadata-sha256", type=sha256_argument, help="pin the expected metadata archive digest")
    args = parser.parse_args()
    try:
        report = check_candidate(args)
    except (OSError, ValueError, subprocess.SubprocessError, BadZipFile, KeyError, TypeError, AttributeError) as error:
        print(f"Backend candidate could not be read. {error}", file=sys.stderr)
        return 2
    print(json.dumps(report, indent=2))
    return {"manifests_match": 0, "mismatch": 1, "incomplete": 2}[report["outcome"]]


if __name__ == "__main__":
    raise SystemExit(main())
