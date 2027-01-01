"""Check offline package metadata, protocol coverage and documentation links."""
import json
from pathlib import Path
import re
import tomllib
from urllib.parse import unquote, urlsplit

from build_backend import ROOT, build_targets, targets
from host_lab.build_probe import CLIENTS, CLIENTS_120
from protocol_codegen.wire_layouts import HEADER, render


def local_links(page: Path):
    content = page.read_text(encoding="utf-8")
    for raw in re.findall(r'\]\(([^\s)]+)\)|(?:src|href)="([^"]+)"', content):
        link = urlsplit(raw[0] or raw[1])
        if not link.scheme and not link.netloc and link.path:
            yield (page.parent / unquote(link.path)).resolve()


def check():
    if HEADER.read_text(encoding="utf-8") != render():
        raise ValueError("regenerate wire layouts with tools/protocol_codegen/wire_layouts.py")
    stable = targets()["2660"].version
    profiles = build_targets()
    current = profiles["2660"].version
    if (tomllib.loads((ROOT / "lip.toml").read_text(encoding="utf-8"))["version"] != stable
            or json.loads((ROOT / "tooth.json").read_bytes())["version"] != stable):
        raise ValueError("package manifests disagree with the stable profile")
    guide = (ROOT / "docs/development-1.2.md").read_text(encoding="utf-8")
    if f"`{current}`" not in guide or any(
            f"| {t.loader} | {t.image} | {t.install} |" not in guide for t in profiles.values()):
        raise ValueError("candidate installation table is stale")
    src = ROOT / "src/MagicStar"
    header = (src / "BackendProfile.h").read_text(encoding="utf-8")
    for line in profiles["2660"].header().splitlines():
        if line.startswith("inline constexpr") and "kHostTarget" not in line and line not in header:
            raise ValueError(f"default backend mismatch: {line}")
    early = (src / "Runtime/P120Protocol.h").read_text(encoding="utf-8")
    releases = (src / "PacketAdapters/P121/P121Protocol.h").read_text(encoding="utf-8")
    route = (src / "Translation/Route.h").read_text(encoding="utf-8")
    old = re.search(r"kP120Protocols\{([^}]+)\}", early)[1]
    modern = re.findall(r"P121Release\{(\d+),", releases)
    latest = re.search(r"clients26\[\] = \{([^}]+)\}", route)[1]
    if (tuple(sorted(map(int, old.split(",")))) != CLIENTS_120
            or tuple(map(int, modern + latest.split(","))) != CLIENTS):
        raise ValueError("probe and production protocol tables disagree")
    replay = json.loads((ROOT / "docs/evidence/1.3.0-dev.1/offline256.json").read_bytes())
    expected = {(name, profile.protocol, v) for name, profile in profiles.items() for v in CLIENTS_120 + CLIENTS}
    observed = {(row["target"], row["host"], row["client"]) for row in replay["routes"]}
    if (len(expected) != 256 or expected != observed or len(replay["routes"]) != len(expected)
            or set(replay["readerHashes"]) != set(map(str, CLIENTS_120 + CLIENTS))
            or any(row["bodies"] <= 0 or not re.fullmatch("[0-9a-f]{64}", row["ledger"]) for row in replay["routes"])):
        raise ValueError("incomplete eight-host offline replay matrix")
    pages = [ROOT / "README.md", ROOT / "CHANGELOG.md", ROOT / "tools/host_lab/README.md",
             *(ROOT / "docs").rglob("*.md")]
    for page in pages:
        for path in local_links(page):
            if not path.is_relative_to(ROOT) or not path.exists():
                raise ValueError(f"broken local link in {page.relative_to(ROOT)}: {path.name}")
    print(f"{stable} / {current}: {len(profiles)} loaders, {len(CLIENTS_120 + CLIENTS)} clients, {len(pages)} pages")


if __name__ == "__main__":
    check()
