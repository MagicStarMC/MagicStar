"""Build one Windows server profile without rewriting the checkout or other SDK caches."""
from __future__ import annotations

import argparse
from dataclasses import dataclass
import json
import os
from pathlib import Path
import re
import subprocess

from check_release_zip import VERSION, read_json

ROOT = Path(__file__).resolve().parents[1]
CONFIG = ROOT / "config/backends/targets.json"


@dataclass(frozen=True)
class Target:
    name: str
    version: str
    loader: str
    runtime: str
    image: str
    sha256: str
    protocol: int
    install: str

    @property
    def managed_raknet(self) -> bool:
        return self.name in ("2632", "2640", "2651", "2660")

    @property
    def managed_nethernet(self) -> bool:
        if (self.name, self.loader, self.protocol) == ("12193", "1.4.4", 819):
            return self.version not in {"1.2.0-dev.1", "1.2.0-dev.2", "1.2.0-rc.1", "1.2.0-rc.2", "1.3.0-dev.1"}
        return (self.name, self.loader, self.protocol) in {
            ("121132", "1.9.9", 898), ("2610", "26.10.14", 944), ("2620", "26.20.7", 975),
        }

    def matches_plugin(self, binary: bytes) -> bool:
        # A loader like 26.51.1 is also a suffix of the BDS version 1.26.51.1.
        # Require each embedded profile string to stand on its own.
        return all(b"\0" + value.encode("ascii") + b"\0" in binary
                   for value in (self.loader, self.image, self.sha256))

    def header(self) -> str:
        return f"""#pragma once
#include <string_view>

namespace magicstar::backend {{
inline constexpr std::string_view kHostTarget = "{self.name}";
inline constexpr int kProtocol = {self.protocol};
inline constexpr std::string_view kGameVersion = "{self.image.rsplit('.', 1)[0]}";
inline constexpr std::string_view kBdsImageVersion = "{self.image}";
inline constexpr std::string_view kBdsImageSha256 = "{self.sha256}";
inline constexpr std::string_view kLeviLaminaVersion = "{self.loader}";
}} // namespace magicstar::backend
"""


def read_profiles(config: dict) -> dict[str, Target]:
    version = config["version"]
    if not isinstance(version, str) or not VERSION.fullmatch(version):
        raise ValueError("invalid package version")
    result = {}
    for name, pin in config["targets"].items():
        image = read_json((ROOT / pin["image"]).read_bytes())
        loader, runtime = pin["loader"], pin["runtime"]
        bds, sha = image["bds_image_version"], image["bds_image_sha256"].upper()
        if name == "12193":
            matching = (loader, bds, runtime, image["protocol"], pin["install"]) == (
                "1.4.4", "1.21.93.1", "1.21.93-server.6", 819, "plugins")
        elif name == "121132":
            matching = (loader, bds, runtime, image["protocol"]) == (
                "1.9.9", "1.21.132.3", "1.21.132-server.10", 898)
        else:
            matching = (re.fullmatch(r"26\d\d", name)
                        and re.fullmatch(rf"26\.{name[2:]}\.\d+", loader)
                        and re.fullmatch(rf"1\.26\.{name[2:]}\.\d+", bds)
                        and re.fullmatch(re.escape(bds[2:]) + r"-server\.\d+", runtime))
        if (not matching
                or not re.fullmatch("[A-F0-9]{64}", sha)
                or type(image["protocol"]) is not int or image["protocol"] <= 0
                or pin["install"] not in ("plugins", "mods")):
            raise ValueError(f"inconsistent pins for {name}")
        result[name] = Target(name, version, loader, runtime, bds, sha, image["protocol"], pin["install"])
    if len({target.protocol for target in result.values()}) != len(result):
        raise ValueError("duplicate host protocol")
    return result


def targets() -> dict[str, Target]:
    return read_profiles(read_json(CONFIG.read_bytes()))


def build_targets() -> dict[str, Target]:
    # The published 1.1.0 verification matrix must remain reproducible.
    config = read_json(CONFIG.read_bytes())
    development = config["development"]
    if "-" not in development["version"] or config["targets"].keys() & development["targets"].keys():
        raise ValueError("development targets must be distinct prerelease profiles")
    return read_profiles({"version": development["version"],
                          "targets": {**config["targets"], **development["targets"]}})


def release_targets() -> dict[str, Target]:
    # Archived 1.0 reports cover only five hosts. Current packages use targets().
    return {key: target for key, target in targets().items() if key not in ("121132", "2610")}


def write_if_changed(path: Path, content: str) -> None:
    data = content.encode("utf-8")
    if not path.exists() or path.read_bytes() != data:
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(data)


def prepare(target: Target, directory: Path, *, preamble: str = "") -> Path:
    project = directory / target.name
    # A fresh project per SDK also isolates xmake's configuration cache and modpacker output.
    script = ROOT / ("xmake.lua" if target.name == "2660" else "backends/host/xmake.lua")
    write_if_changed(project / "xmake.lua",
                     'set_toolchains("clang-cl")\nset_runtimes("MD")\n'
                     f'{preamble}'
                     f'magicstar_host_version = "{target.version}"\n'
                     f'magicstar_host_loader = "{target.loader}"\n'
                     f'magicstar_managed_nethernet = {str(target.managed_nethernet).lower()}\n'
                     f'includes({json.dumps(script.as_posix(), ensure_ascii=False)})\n')
    write_if_changed(project / "manifest.json", (ROOT / "manifest.json").read_text(encoding="utf-8"))
    write_if_changed(project / "generated/MagicStar/BackendProfile.h", target.header())
    return project


def build(target: Target, project: Path, *, repo: str | None = None, offline: bool = False,
          transport: Path | None = None, jobs: int = 4) -> None:
    if not 1 <= jobs <= 4:
        raise ValueError("build requires 1 to 4 workers")
    options = ["-y", "-p", "windows", "-a", "x64", "-m", "release", "-o", "build", "--toolchain=clang-cl"]
    if repo:
        options.append("--levimc_repo=" + repo)
    if offline:
        options.extend(["--policies=network.mode:private,package.precompiled:n", "--ccache=n"])
    if transport and not target.managed_raknet:
        raise ValueError("managed RakNet requires a NetherNet-capable host")
    if target.managed_raknet:
        options.append("--managed_raknet_lab=" + (transport.resolve().as_posix() if transport else ""))
    if target.name == "2660":
        options.append("--mixed_native_lanes=" + ("y" if transport else "n"))
    # xmake otherwise discovers the parent checkout when invoked below build/.
    env = dict(os.environ, XMAKE_CONFIGDIR=str(project), XMAKE_JOBS=str(jobs))
    subprocess.run(["xmake", "f", "-P", ".", *options], cwd=project, env=env, check=True)
    subprocess.run(["xmake", "build", "-P", ".", "-j", str(jobs), "MagicStar"],
                   cwd=project, env=env, check=True)
    verify_output(target, project)


def verify_output(target: Target, project: Path) -> None:
    mod = project / "bin/MagicStar"
    manifest = read_json((mod / "manifest.json").read_bytes())
    if manifest != dict(name="MagicStar", entry="MagicStar.dll", type="native",
                        version=target.version, platform="server"):
        raise ValueError(f"unexpected manifest for {target.name}")
    library = (mod / "MagicStar.dll").read_bytes()
    if not target.matches_plugin(library):
        raise ValueError(f"DLL is not pinned to {target.name}")


def main() -> None:
    profiles = build_targets()
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("target", choices=profiles)
    parser.add_argument("--repo", help="LeviLamina xmake repository URL or absolute path")
    parser.add_argument("--offline", action="store_true")
    parser.add_argument("--transport", type=Path, help="verified msrak header and DLL directory")
    parser.add_argument("--prepare-only", action="store_true")
    parser.add_argument("-j", type=int, choices=range(1, 5), default=4)
    args = parser.parse_args()
    target = profiles[args.target]
    project = prepare(target, ROOT / "build/hosts")
    if not args.prepare_only:
        build(target, project, repo=args.repo, offline=args.offline, transport=args.transport, jobs=args.j)
    print(project)


if __name__ == "__main__":
    main()
