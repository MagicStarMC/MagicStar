"""Cross-check 1.21 world packets, player equipment and play events through 26.70."""

import argparse
import os
from pathlib import Path
import shutil
import subprocess
import tempfile

from protocol_codegen.compare_121_packets import GO_TAGS


MODERN_EQUIPMENT = (975, 1001, 2168, 2193, 2225, 2259)
EVENT_MODULES = (924, 944, *MODERN_EQUIPMENT)


def check(clients, mod898, equipment=None, *, spawn=False, modern_equipment=None, events=None):
    root = Path(__file__).resolve().parents[1]
    codegen = root / "tools/protocol_codegen"
    with tempfile.TemporaryDirectory(prefix="world121-") as name:
        work = Path(name)
        def export(source, *inputs, sources=()):
            exe = work / (source + ".exe")
            subprocess.run(["clang++", "-std=c++20", "-Isrc", "-Itests", "-fconstexpr-steps=20000000",
                            codegen / (source + ".cpp"), *sources, "-o", exe], cwd=root, check=True)
            subprocess.run([exe, *inputs], cwd=work, check=True)
            return exe

        export("Export121World")
        shutil.copyfile(mod898, work / "go.mod")
        shutil.copyfile(mod898.with_suffix(".sum"), work / "go.sum")
        modules = {p: clients / f"p{p}/probe.mod" for p in GO_TAGS if p < 898}
        modules[898] = work / "go.mod"

        def decode(protocol, mode, *senders):
            mod = modules[protocol]
            subprocess.run(["go", "run", "-mod=readonly", f"-modfile={mod}", codegen / "testdata/read_packet.go",
                            codegen / f"testdata/read_{mode}.go", str(protocol), *map(str, senders)], cwd=work, check=True)

        for protocol in modules:
            decode(protocol, "world")
        if spawn:
            for protocol in modules:
                mod = clients / f"p{protocol}/probe.mod"
                subprocess.run(["go", "test", "-count=1", "-mod=readonly", f"-modfile={mod}",
                                "-run", "^TestLabStartGameRegistry$", "github.com/sandertv/gophertunnel/minecraft"],
                               cwd=work, check=True, env={**os.environ, "MAGICSTAR_LAB_SPAWN_OUTPUT": str(work)})
            export("Check121Spawn")
        if equipment:
            registry, mod924, mod944 = equipment
            exporter = export("ExportLegacyEquipment", registry.resolve())
            modules.update({924: mod924.resolve(), 944: mod944.resolve()})
            if modern_equipment:
                modules.update((p, mod.resolve()) for p, mod in zip(MODERN_EQUIPMENT, modern_equipment, strict=True))
            senders = list(modules) if modern_equipment else []
            for protocol in modules:
                decode(protocol, "equipment", *senders)
            if senders:
                subprocess.run([exporter, registry.resolve(), "--pairs"], cwd=work, check=True)
        if events:
            modules.update((p, mod.resolve()) for p, mod in zip(EVENT_MODULES, events, strict=True))
            for protocol in modules:
                decode(protocol, "events", *modules)
            decode(2259, "camera")
            export("CheckPlayEvents", *map(str, modules),
                   sources=["src/MagicStar/PacketAdapters/Preview/PreviewBackendProjection.cpp"])


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("clients", type=Path, help="output of build_121_lab_client.py for all protocols below 898")
    parser.add_argument("mod898", type=Path, help="898 .mod with matching .sum")
    parser.add_argument("--spawn", action="store_true", help="check Go spawn frames against C++ ingress (requires p898 lab build too)")
    parser.add_argument("--equipment", type=Path, nargs=3, metavar=("REGISTRY", "MOD924", "MOD944"),
                        help="also check held items and armor with the pinned 2225 registry on Windows")
    parser.add_argument("--modern-equipment", type=Path, nargs=len(MODERN_EQUIPMENT),
                        metavar=tuple(f"MOD{p}" for p in MODERN_EQUIPMENT),
                        help="extend --equipment to 26.20 through 26.70")
    parser.add_argument("--events", type=Path, nargs=len(EVENT_MODULES),
                        metavar=tuple(f"MOD{p}" for p in EVENT_MODULES),
                        help="check disconnects, sounds, chat, screen events and camera motion through 26.70")
    args = parser.parse_args()
    if args.modern_equipment and not args.equipment:
        parser.error("--modern-equipment requires --equipment")
    check(args.clients.resolve(), args.mod898.resolve(), args.equipment, spawn=args.spawn,
          modern_equipment=args.modern_equipment, events=args.events)
