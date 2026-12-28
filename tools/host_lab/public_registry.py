"""Check item names, wire identities and component fields against pinned public protocol data."""
import hashlib
import json
from pathlib import Path
import sys

from stock_compare import WireReader, table

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "protocol_codegen"))
from compare_924_944 import ComponentReader, DATA_REVISIONS, git_blob
from generate_121_registry import DATA_PINS, expand_gzip
from legacy_components import payload

REVISIONS = {
    898: DATA_PINS[898][0], **DATA_REVISIONS,
    975: "eb77f9f85261732d9dbd1d811b0eb75a9ea5df85",
    1001: "4634cd1725b4fb765c1c4431ae16a0bca77f93d0",
    2168: "619483eb88140f46b8933506c6263861c0d8fa43",
    2193: "a8a4341d7763d6eb8547cff3ca46b4153d60163d",
    2225: "293c848098cc636a2758937fb6610b8bed1f12c5",
    2259: "dd2130a5f71c598cd6ce59e15bf4af29fdfe5be0",
}


def public_tables(repo: Path) -> dict:
    tables = {}
    for version, revision in REVISIONS.items():
        source = git_blob(repo, revision + ":runtime_item_states.json")
        nbt = git_blob(repo, revision + ":item_components.nbt")
        rows = json.loads(source)
        components = ComponentReader(expand_gzip(nbt)).root()
        entries = {}
        for entry in rows:
            name = entry["name"]
            # Normalize fixed-width NBT endian order, preserving the exact
            # float bit patterns and distinguishing empty tags from absence.
            compound = WireReader(payload(*components[name])).value(10)
            entries[name] = (entry["id"], int(entry["componentBased"]), entry["version"], compound)
        if (entries.keys() != components.keys() or len(entries) != len(rows)
                or len({e[0] for e in entries.values()}) != len(entries)):
            raise ValueError("ambiguous public item definitions")
        tables[version] = (entries, {"revision": revision, "ids_sha256": hashlib.sha256(source).hexdigest(),
                                     "nbt_sha256": hashlib.sha256(nbt).hexdigest()})
    return tables


def compare_public(reference, received: Path) -> dict:
    expected, source = reference
    actual = table(WireReader(received.read_bytes()), "registry")
    in_both = actual.keys() & expected.keys()
    changed_ids = sorted(k for k in in_both if actual[k][0] != expected[k][0])
    flags = sorted(k for k in in_both if actual[k][1:3] != expected[k][1:3])
    changed_nbt = sorted(k for k in in_both if actual[k][3] != expected[k][3])
    return {"source": source, "reference": len(expected), "published": len(actual), "common": len(in_both),
            "only_reference": sorted(expected.keys() - actual.keys()), "only_published": sorted(actual.keys() - expected.keys()),
            "renumbered": len(changed_ids), "different_flags": flags, "different_components": changed_nbt,
            "assignment_sha256": hashlib.sha256(json.dumps(
                [(key, expected[key][0], actual[key][0]) for key in sorted(in_both)], separators=(",", ":")
            ).encode()).hexdigest()}
