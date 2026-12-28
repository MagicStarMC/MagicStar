"""Build the two distributable protocol tables from pinned CloudburstMC/Data snapshots."""
from __future__ import annotations

import argparse
from hashlib import sha256
from pathlib import Path
import sys
from tempfile import TemporaryDirectory

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from compare_924_944 import git_blob
from extract_host_definitions import COMPONENTS, COMPONENT_DIGEST, COMPONENT_SIZE, DIGEST, SIZE
from generate_121_registry import expand_gzip
from generate_p2259_definitions import DefinitionReader, encode, varuint
from legacy_components import compile_catalog

BLOCK_REVISION = "e5c84599b43b2670e9c22ae3d032f925a7d9590c"
BLOCK_SOURCE = "6177d78243a36ec6e28d4b0d22df1fa3c191e0cd61082ab8c85df0b15a1e1d9d"


def compile_blocks(repo: Path) -> bytes:
    source = git_blob(repo, BLOCK_REVISION + ":data_driven_blocks.nbt")
    if sha256(source).hexdigest() != BLOCK_SOURCE:
        raise ValueError("unrecognised block input")
    entries = DefinitionReader(expand_gzip(source)).root()
    if len(entries) != 98:
        raise ValueError("unexpected block definition count")
    output = bytearray(varuint(len(entries)))
    for name, (kind, fields) in entries.items():
        if kind != 10 or not name.startswith("minecraft:"):
            raise ValueError("invalid block definition")
        output.extend(encode(8, name) + b"\x0a\x00" + encode(kind, fields))
    return bytes(output)


def generate(repo: Path, destination: Path):
    if destination.exists():
        raise FileExistsError(destination)
    tables = {"start-game.definitions": (compile_blocks(repo), SIZE, DIGEST),
              COMPONENTS: (compile_catalog(repo), COMPONENT_SIZE, COMPONENT_DIGEST)}
    destination.parent.mkdir(parents=True, exist_ok=True)
    with TemporaryDirectory(dir=destination.parent) as temporary:
        staged = Path(temporary) / "data"
        staged.mkdir()
        for name, (table, length, expected) in tables.items():
            if len(table) != length or sha256(table).hexdigest() != expected:
                raise ValueError(f"generated {name} differs from the runtime pin")
            (staged / name).write_bytes(table)
            print(expected, length, name)
        staged.rename(destination)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("repo", type=Path, help="CloudburstMC/Data checkout with pinned history")
    parser.add_argument("output", type=Path, help="new directory, normally build/runtime-data")
    args = parser.parse_args()
    generate(args.repo.resolve(strict=True), args.output)
