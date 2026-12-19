"""Check a MagicStar Windows server installation without starting or changing it."""

import argparse
import hashlib
from pathlib import Path
import stat
import tomllib

from check_release_zip import ROOT, read_json
from raknet_settings_log import PROTOCOLS as RAKNET_PROTOCOLS


TRANSLATED_PROTOCOLS = set(RAKNET_PROTOCOLS).difference({2225}) | {2259}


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


def dual_requested(mod):
    try:
        config = read_json(read_small(mod / "config" / "config.json").decode("utf-8-sig"))
    except FileNotFoundError:
        return False
    # RuntimeConfig rejects a broken compatibility policy before reading dualTransport.
    policy = config.get("compatibility", {})
    if not isinstance(policy, dict) or policy.keys() - {"1.21", "1.26", "disabledProtocols"}:
        raise ValueError("invalid compatibility object")
    if any(not isinstance(policy.get(key, True), bool) for key in ("1.21", "1.26")):
        raise ValueError("invalid compatibility switch")
    disabled = policy.get("disabledProtocols", [])
    if not isinstance(disabled, list) or any(type(p) is not int or p not in TRANSLATED_PROTOCOLS for p in disabled):
        raise ValueError("invalid disabledProtocols")
    if "dualTransport" not in config:
        return False
    dual = config["dualTransport"]
    if not isinstance(dual, dict) or dual.keys() != {"enabled"} or not isinstance(dual["enabled"], bool):
        raise ValueError("invalid dualTransport")
    return dual["enabled"]


def transport_library(mod):
    try:
        info = (mod / "msrak.dll").stat()
    except FileNotFoundError:
        return "msrak.dll missing"
    except OSError:
        return "msrak.dll inaccessible"
    if not stat.S_ISREG(info.st_mode):
        return "msrak.dll must be a regular file"
    if not info.st_size:
        return "msrak.dll empty"
    return None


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
    primary = all(passed for passed, _, _ in checks)
    requested = False
    missing = None
    if mods is not None:
        mod = mods / "MagicStar"
        try:
            requested = dual_requested(mod)
        except (OSError, ValueError, RecursionError):
            out("WARN", "Invalid or unreadable MagicStar/config/config.json. Check compatibility and "
                        "dualTransport (only a boolean enabled field). No secondary assumed.")
        if requested:
            missing = transport_library(mod)
            if missing:
                out("FAIL", f"{missing} in the MagicStar directory. Managed RakNet unavailable. "
                            "Install the matching transport DLL from the same package.")
            else:
                out("OK", "msrak.dll present. Confirm DLL loading and the secondary listener in the startup logs.")
    try:
        mode = transport(root)
        if mode == "raknet":
            out("WARN", "RakNet only. 26.70 (2259) requires NetherNet. Keep RakNet reachable for legacy clients.")
            if requested:
                out("WARN", "Managed RakNet requires transport=nethernet for the primary listener.")
        elif mode == "nethernet":
            if requested and not missing:
                out("INFO", "NetherNet primary and managed RakNet requested. Check online-mode, allow-list, "
                            "server-port and the bound status in the logs.")
            else:
                out("WARN", "NetherNet only. Registered 1.21 (including 898) and 26.00-26.51 (including 2193) "
                            "require RakNet in the dual-capable build.")
        elif mode == "default":
            out("WARN", "No explicit transport in server.properties. Confirm the primary listener in the logs.")
        else:
            out("WARN", "Unknown or repeated transport setting in server.properties.")
    except (OSError, ValueError):
        out("WARN", "Could not read server.properties; transport not checked.")
    out("INFO", "Protocol 2225 is handled by BDS. Adapter readiness does not confirm a listening port.")
    return primary and missing is None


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
