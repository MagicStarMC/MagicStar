"""Check a MagicStar Windows server installation without starting or changing it."""

import argparse
import hashlib
import json
from pathlib import Path
import stat
import tomllib

from check_release_zip import ROOT, read_json


def read_small(path, limit=64 * 1024):
    with path.open("rb") as source:
        data = source.read(limit + 1)
    if len(data) > limit:
        raise ValueError("Configuration exceeds the size limit")
    return data


def nonempty_file(path):
    try:
        info = path.stat()
        return stat.S_ISREG(info.st_mode) and info.st_size > 0
    except OSError:
        return False


def pinned_image_present(root, expected):
    for filename in ("bedrock_server.exe", "bedrock_server.exe.bak", "bedrock_server_mod.exe"):
        try:
            if not nonempty_file(root / filename):
                continue
            with (root / filename).open("rb") as image:
                if hashlib.file_digest(image, "sha256").hexdigest() == expected:
                    return True
        except OSError:
            continue
    return False


def mods_directory(root):
    path = root / "PreLoaderConfig.json"
    if not path.exists():
        value = "mods"
    else:
        value = read_json(read_small(path)).get("modsPath", "mods")
    if not isinstance(value, str) or not value:
        raise ValueError("Invalid modsPath")
    directory = (root / value).resolve()
    if not directory.is_relative_to(root):
        raise ValueError("modsPath points outside the server directory")
    return directory


def manifest_matches(path, required, pinned_version=None):
    try:
        value = read_json(read_small(path))
    except (OSError, ValueError, RecursionError):
        return False
    if not all(value.get(key) == expected for key, expected in required.items()):
        return False
    version = value.get("version")
    return isinstance(version, str) and bool(version) and (
        pinned_version is None or version == pinned_version)


def transport(root):
    lines = read_small(root / "server.properties").decode("utf-8-sig").splitlines()
    configured = []
    for line in lines:
        key, sep, value = line.partition("=")
        if sep and key.strip() == "transport":
            configured.append(value.strip())
    return configured[0] if len(configured) == 1 else ("default" if not configured else "duplicate")


def check(root, out):
    root = root.resolve()
    if not root.is_dir():
        out("FAIL", "Choose the existing directory containing the BDS launcher.")
        return False
    pins = read_json((ROOT / "config" / "backend-image.json").read_bytes())
    with (ROOT / "lip.toml").open("rb") as source:
        loader_version = tomllib.load(source)["variants"][""][0]["deps"]["github.com/LiteLDev/LeviLamina"]
    checks = [
        (pinned_image_present(root, pins["bds_image_sha256"].lower()),
         "Official BDS image matches " + pins["bds_image_version"],
         "No official BDS image matches " + pins["bds_image_version"] +
         "; check bedrock_server.exe or the preloader's bedrock_server.exe.bak."),
        (nonempty_file(root / "bedrock_server_mod.exe") and nonempty_file(root / "PreLoader.dll"),
         "LeviLamina launcher files present",
         "Missing bedrock_server_mod.exe or PreLoader.dll; repair the LeviLamina installation."),
        (nonempty_file(root / "bedrock_runtime_data"),
         "bedrock_runtime_data present (version not checked)",
         "Missing or empty bedrock_runtime_data; install the runtime data required by LeviLamina."),
    ]
    try:
        mods = mods_directory(root)
    except (OSError, ValueError, RuntimeError):
        mods = None
        checks.append((False, "", "Invalid PreLoaderConfig.json or modsPath is outside the server directory."))
    if mods is not None:
        checks += [
            (nonempty_file(mods / "LeviLamina" / "LeviLamina.dll") and
             manifest_matches(mods / "LeviLamina" / "manifest.json",
                              {"name": "LeviLamina", "entry": "LeviLamina.dll"}, loader_version),
             "LeviLamina manifest matches " + loader_version,
             "LeviLamina DLL or manifest missing, or version differs from " + loader_version + "."),
            (nonempty_file(mods / "MagicStar" / "MagicStar.dll") and
             manifest_matches(mods / "MagicStar" / "manifest.json",
                              {"name": "MagicStar", "entry": "MagicStar.dll",
                               "type": "native", "platform": "server"}),
             "MagicStar DLL and server manifest present",
             "Put the MagicStar release folder under the configured mods directory, not inside another MagicStar folder."),
        ]
    for passed, good, bad in checks:
        out("OK" if passed else "FAIL", good if passed else bad)
    try:
        mode = transport(root)
        if mode == "raknet":
            out("WARN", "RakNet selected; use NetherNet for the supported BDS 26.60 connection path.")
        elif mode not in ("default", "nethernet"):
            out("WARN", "Unknown or repeated transport setting in server.properties.")
    except (OSError, ValueError):
        out("WARN", "Could not read server.properties; transport not checked.")
    return all(passed for passed, _, _ in checks)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("server_directory", type=Path)
    args = parser.parse_args()
    try:
        passed = check(args.server_directory, lambda level, message: print(f"[{level}] {message}"))
    except (OSError, ValueError, RuntimeError, KeyError, IndexError):
        parser.exit(1, "Could not read the server directory or this checkout's release profile.\n")
    return 0 if passed else 1


if __name__ == "__main__":
    raise SystemExit(main())
