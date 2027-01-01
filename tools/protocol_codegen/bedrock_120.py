"""Pinned Bedrock 1.20 exports shared by the table generator and live wire checks."""

import gzip
import hashlib
import json
from pathlib import Path
import struct


# https://github.com/mc-zuri/bedrock-data/tree/<revision>/release/<build>/
REVISION = "f86a4c3d0e17598955068c4dc32b3bf10f1c92f6"
RELEASES = {
    589: ("1.20.0.01", "cd49b72fe469d7535dc44a9d3833b9ec5ade5ce80ecc8bf80d1e55fc3d7dca91"),
    594: ("1.20.11.01", "49780e28aec4f9aa9932c98ba2de47836ba9f77e5fc1da463b99b89363f5e87e"),
    618: ("1.20.30.02", "91b02f3739f37c277177ed216109a055e84e2358a4a38cbc872afeaf09a0e74c"),
    622: ("1.20.40.01", "853d175ff528e9ae088d4aad33ad36fd980f5e6f316a02d5b9b880063caefa54"),
    630: ("1.20.50.03", "039f63c1d4101130ae1f6b54e052997daaae6e7d0688deaeea6f9fb3719ab11d"),
    649: ("1.20.61.01", "a30b3bb453d5ebb83b903c978f8ec780571d0b4e537de5c50b83a04401969406"),
    662: ("1.20.71.01", "2847e5d573e8ac1dd1173aff133056bfe2488439e2d130aab35c3b76fcda9a82"),
    671: ("1.20.80.05", "e0643d70323e5dcc58ae5380a8135097c1c41acd802d59db33c14eee876e86ca"),
}
TAGS = {"end": 0, "byte": 1, "int": 3, "float": 5, "string": 8, "list": 9, "compound": 10}


def typed(kind: str, value, *, pack_float=struct.Struct("<f").pack):
    """Preserve NBT type, list order and binary32 precision, ignoring compound key order."""
    if kind == "compound":
        value = {k: typed(node["type"], node["value"], pack_float=pack_float) for k, node in value.items()}
    elif kind == "list":
        child = value["type"]
        value = (TAGS[child], [typed(child, entry, pack_float=pack_float)[1] for entry in value["value"]])
    elif kind == "float":
        value = pack_float(value)
    elif kind == "byte":
        value &= 255
    return TAGS[kind], value


def pinned_bytes(path: Path, checksum: str) -> bytes:
    raw = path.read_bytes()
    if hashlib.sha256(raw).hexdigest() != checksum:
        raise ValueError(f"digest mismatch for {path.name}")
    return raw


def export_rows(directory: Path, build: str, table: str, checksum: str) -> list:
    path = directory / f"{build}-{table}.json.gz"
    rows = json.loads(gzip.decompress(pinned_bytes(path, checksum)))[table]
    if not rows or any(len({r[k] for r in rows}) != len(rows) for k in ("name", "id")):
        raise ValueError(f"empty or duplicate {table} in BDS export {build}")
    return rows
