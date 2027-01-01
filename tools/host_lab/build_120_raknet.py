"""Build a loopback 1.20 probe using the managed listener's pinned RakNet client."""
from __future__ import annotations

import argparse
import json
from pathlib import Path
import re

from build_probe import CLIENTS_120, build

RUNTIME = Path(__file__).resolve().parents[1] / "managed_raknet"
PACKAGE = "github.com/sandertv/go-raknet"
OLD = PACKAGE + " v1.12.0"
# The old Go client's Close returns immediately. The current transport can
# still be flushing its disconnect for up to five seconds at this point.
CLOSE = """_ = conn.conn.Close()
        if peer, ok := conn.conn.(*raknet.Conn); ok {
            select {
            case <-peer.Context().Done():
            case <-time.After(6 * time.Second):
                panic("RakNet disconnect did not complete")
            }
        }"""


def adapt(path: str, text: str) -> str:
    before = "raknet.ErrConnectionClosed(err)"
    if text.count(before) != 1 or text.count("raknet.") != 1 or '"net"' not in text:
        raise ValueError(f"unexpected 1.20 network adapter {path}")
    imports = "" if '"errors"' in text else '"errors"'
    if path == "conn.go":
        if text.count("_ = conn.conn.Close()") != 1 or '"time"' not in text:
            raise ValueError("unexpected 1.20 connection close")
        text = text.replace("_ = conn.conn.Close()", CLOSE)
        imports += '\n\t"' + PACKAGE + '"'
    return text.replace(before, "errors.Is(err, net.ErrClosed)").replace('"' + PACKAGE + '"', imports)


def prepare(module: Path, destination: Path) -> None:
    module = module.resolve(strict=True)
    mod = (module / "go.mod").read_text(encoding="utf-8")
    replacement = re.search(r'(?m)^replace github\.com/sandertv/gophertunnel => "?([^"\n]+)"?$', mod)
    if not replacement or mod.count(OLD) != 1 or mod.count(PACKAGE) != 1:
        raise ValueError("expected the reviewed local 1.20 module and original RakNet dependency")
    tunnel = (module / replacement[1]).resolve(strict=True)
    current = (RUNTIME / "go.mod").read_text(encoding="utf-8").split("require ")[-1].strip()
    if not re.fullmatch(re.escape(PACKAGE) + r" v[\w.-]+", current):
        raise ValueError("ambiguous managed RakNet pin")
    mod = mod.replace(replacement[0], f'replace github.com/sandertv/gophertunnel => "{tunnel.as_posix()}"')
    sums = (module / "go.sum").read_text().splitlines() + (RUNTIME / "go.sum").read_text().splitlines()
    overlay = json.loads((module / "overlay.json").read_bytes())["Replace"]
    overlay = {str((module / k).resolve()): str((module / v).resolve(strict=True)) for k, v in overlay.items()}
    destination.mkdir(parents=True)
    for filename in ("main.go", "version.go"):
        (destination / filename).write_bytes((module / filename).read_bytes())
    (destination / "go.mod").write_text(mod.replace(OLD, current), encoding="utf-8", newline="\n")
    (destination / "go.sum").write_text("\n".join(sorted(set(sums))) + "\n", encoding="utf-8", newline="\n")
    for filename in ("conn.go", "dial.go", "listener.go"):
        original = str(tunnel / "minecraft" / filename)
        source = Path(overlay.get(original, original)).read_text(encoding="utf-8")
        patched = destination / (filename + ".in")
        patched.write_text(adapt(filename, source), encoding="utf-8", newline="\n")
        overlay[original] = str(patched.resolve())
    (destination / "overlay.json").write_text(json.dumps({"Replace": overlay}), encoding="utf-8")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("protocol", type=int, choices=CLIENTS_120)
    parser.add_argument("module", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--cache", type=Path)
    args = parser.parse_args()
    directory = args.output.resolve()
    staged = directory / f"g{args.protocol}"
    executable = directory / f"{args.protocol}.exe"
    if executable.exists():
        parser.error("use a fresh output directory")
    prepare(args.module, staged)
    build(staged, args.protocol, executable, args.cache)
