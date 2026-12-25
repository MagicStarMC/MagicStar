"""Assemble isolated, checksum-pinned codecs without changing the Go module cache."""
import gzip
import hashlib
import json
import struct
import urllib.request
import os
from pathlib import Path
import shutil
import subprocess
import sys

ROOT = Path(__file__).resolve().parent
VERSIONS = {
    622: ("v1.33.0", "agNDZVSvy14DXEXnADUe408bG/9teYfPPnPwHipwe58="),
    630: ("v1.34.1", "gRU9KVT8GewlSPRCn3sQNw6RbTGyd02yyXZOXyIjz+o="),
    649: ("v1.35.0", "1QQ/FSvSBQ4nqYus7Br4ihDDoI6g+L4/4MYNpPrIDKs="),
    662: ("v1.36.1", "Ak078sWePrvhh1U8ylP/92W1muIISkjbII2sHCLHajM="),
    671: ("v1.37.0", "yPzOp4W1GahLjtxldXa5K25saJK/XG7SiyEt6oMjm0I="),
}
MODULE = "github.com/sandertv/gophertunnel"

PALETTES = {
    622: ("0b9b4920eee0d8fcde389b37c57a0f7a38eaa469", "8641d49e16919e52cd8aada1d799eb6abb13d0d7f4910978bf28a74dd1c06218"),
    630: ("13b1cfd35af739e4a6143278b9959495c3ea536d", "f7656cd113259a1c5adcfc22e73a5b73569423381d7f1276747b02edd2752800"),
    649: ("99f145ee24758c0a3c203f26788d21686dfe513b", "5599ccd644abd28d48fbdfcced9c94e79a3588022a457dfe31107bcb8633063c"),
    662: ("81705b2ba7062f1772bcf5cd51ab93fd88d8ea26", "5978d9546f17d9f068742f3b5b0fc3adb310cf7e9cf4c40a3d1079fab728cece"),
    671: ("838db1510c3a1c635adf30daa41b6497a8d93c44", "a88f9df54f944aa0f6836f6c39c8d63bd68317a11b3943693a4ef174d241f1c2"),
    898: ("cbcbb9a816f160db7c2142149542a7f06bcf2651", "51ff590dc5d38e6ebb352e71ee717f28724a3a6c962a313cce2fc186d083354c"),
}


def palettes(build):
    sys.path.insert(0, str(ROOT.parents[1] / "tools"))
    from generate_block_projection import canonical_hash
    from generate_p944_registry import PaletteReader
    for protocol, (revision, checksum) in PALETTES.items():
        path = build / f"palette{protocol}.nbt"
        if not path.exists():
            url = f"https://raw.githubusercontent.com/CloudburstMC/Data/{revision}/block_palette.nbt"
            with urllib.request.urlopen(url, timeout=40) as response:
                data = response.read(2 << 20)
        else:
            data = path.read_bytes()
        if hashlib.sha256(data).hexdigest() != checksum:
            raise ValueError(f"bad palette {protocol}")
        if not path.exists():
            path.write_bytes(data)
        if protocol == 649:
            # Cloudburst's 649 network_id field contains ordinals, while this lab publishes state hashes.
            rows = PaletteReader(gzip.decompress(data)).root()["blocks"][1][1]
            hashes = bytearray()
            for i, row in enumerate(rows):
                if row["network_id"] != (3, i):
                    raise ValueError("unexpected 649 ordinal")
                name = row["name"][1]
                fields = [(k, tag, value) for k, (tag, value) in row["states"][1].items()]
                value = 0xfffffffe if name == "minecraft:unknown" else canonical_hash(name, fields)
                hashes.extend(struct.pack("<I", value))
            (build / "649.hashes").write_bytes(hashes)
    subprocess.run(["go", "run", "-mod=readonly", ROOT / "palette.go"], cwd=build, check=True)


def prepare(build):
    build.mkdir(parents=True, exist_ok=True)
    for file in (ROOT / "codec").iterdir():
        if file.is_file():
            shutil.copyfile(file, build / file.name)
    for protocol, (version, digest) in VERSIONS.items():
        meta = json.loads(subprocess.check_output(
            ["go", "mod", "download", "-json", MODULE + "@" + version], cwd=build))
        if meta["Sum"] != "h1:" + digest:
            raise ValueError(f"codec {protocol}: unexpected module checksum")
        upstream = Path(meta["Dir"])
        package = f"p{protocol}"
        for sub in ("internal", "nbt", "protocol", "protocol/packet"):
            dest = build / package / sub
            dest.mkdir(parents=True, exist_ok=True)
            for src in (upstream / "minecraft" / sub).glob("*.go"):
                if src.name.endswith("_test.go"):
                    continue
                text = src.read_text(encoding="utf-8").replace(MODULE + "/minecraft/", f"magicstar/legacy/{package}/")
                (dest / src.name).write_text(text, encoding="utf-8")
        shutil.copyfile(upstream / "LICENSE", build / package / "LICENSE")
        for template in ROOT.glob("*.go.in"):
            name = template.name.removesuffix(".in").replace("version", package)
            source = template.read_text(encoding="utf-8").replace("VERSION", str(protocol))
            vehicle = "m.ClientPredictedVehicle=v.ClientPredictedVehicle" if protocol >= 649 else ""
            if protocol >= 662:
                vehicle += "; m.VehicleRotation=v.VehicleRotation"
            (build / name).write_text(source.replace("VEHICLE_FIELDS", vehicle), encoding="utf-8")

if __name__ == "__main__":
    output = Path(sys.argv[1]).resolve()
    prepare(output)
    if "--prepare" not in sys.argv:
        palettes(output)
        subprocess.run(["go", "test", "-mod=readonly", "."], cwd=output, check=True)
        subprocess.run(["go", "build", "-mod=readonly", "-buildmode=c-shared", "-o", "MagicStarCodec.dll", "."],
                       cwd=output, check=True, env=dict(os.environ, CGO_ENABLED="1", CC="zig cc -target x86_64-windows-gnu"))
