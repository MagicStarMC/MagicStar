"""Compare the actual target packet bodies with locally retained standalone BDS captures."""
from __future__ import annotations

from collections import Counter
import csv
from pathlib import Path
import re
import struct
import sys

from evidence import checked, digest, read_json
from stock_images import PRIVATE, reference_build, reference_files

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "protocol_codegen"))
from compare_924_944 import ComponentReader

COMPARISON_COLUMNS = ("host", "client", "sample", "packet", "observation", "stock_size", "output_size",
                      "stock_sha256", "output_sha256", "stock_delta_flags", "output_delta_flags",
                      "first_byte_difference")
NAME = re.compile(r"minecraft:[a-z0-9_.]+")


class WireReader(ComponentReader):
    """Decode network NBT independently of the production C++ item table."""

    def unsigned(self, bits=32):
        result = 0
        for shift in range(0, bits, 7):
            octet = self.take(1)[0]
            result |= (octet & 127) << shift
            if octet < 128 and result < 1 << bits:
                return result
        raise ValueError("overlong registry integer")

    def scalar(self, fmt):
        if fmt in ("i", "q"):
            value = self.unsigned(32 if fmt == "i" else 64)
            return (value >> 1) ^ -(value & 1)
        return struct.unpack("<" + fmt, self.take(struct.calcsize(fmt)))[0]

    def text(self):
        return self.take(self.unsigned()).decode("utf-8")


def table(stream: WireReader, layout: str) -> dict:
    count = stream.unsigned()
    if not 0 < count <= 8192:
        raise ValueError("invalid registry length")
    rows, ids = {}, set()
    for _ in range(count):
        key = stream.text()
        if not NAME.fullmatch(key) or key in rows:
            raise ValueError("invalid or duplicate vanilla item")
        if layout == "components":
            network_id = flag = version = None
        else:
            network_id, flag = stream.scalar("h"), stream.scalar("B")
            version = stream.scalar("i") if layout == "registry" else None
            if flag not in (0, 1):
                raise ValueError("invalid item flag")
        compound = {}
        if layout != "embedded":
            if stream.take(2) != b"\x0a\0":
                raise ValueError("unnamed item root expected")
            compound = stream.value(10)
            if layout == "components":
                if compound.get("name") != (8, key) or compound.get("id", (None,))[0] != 3:
                    raise ValueError("unbound legacy component")
                network_id = compound["id"][1]
        if not network_id or network_id in ids:
            raise ValueError("invalid or duplicate item id")
        ids.add(network_id)
        rows[key] = (network_id, flag, version, compound)
    if layout != "embedded" and stream.stream.read(1):
        raise ValueError("trailing item data")
    return rows


def embedded_registry(body: bytes) -> dict:
    # Full vanilla counts occupy two varint bytes. Only accept a complete,
    # unambiguous run of named entries, never a prefix or a guessed field offset.
    found = []
    cursor = 0
    while (start := body.find(b"minecraft:", cursor)) != -1:
        cursor = start + 10
        if start < 3 or body[start - 3] < 128 or not 8 <= body[start - 2] < 64 or not 11 <= body[start - 1] < 128:
            continue
        reader = WireReader(body[start - 3:])
        try:
            entries = table(reader, "embedded")
        except (ValueError, UnicodeError):
            continue
        found.append(entries)
        cursor = start - 3 + reader.stream.tell()
    if len(found) != 1:
        raise ValueError("no unique complete embedded item registry")
    return found[0]


def registry_samples(paths: dict[str, Path], protocol: int) -> dict:
    early = protocol < 776
    components = table(WireReader(paths["162-01.bin"].read_bytes()), "components" if early else "registry")
    if not early:
        return {"registry": components}
    embedded = embedded_registry(paths["011-01.bin"].read_bytes())
    for key, row in components.items():
        if key not in embedded or embedded[key][0] != row[0]:
            raise ValueError("component and announced item table disagree")
    return {"embedded": embedded, "components": components}


def compare_table(stock: dict, output: dict) -> dict:
    shared = stock.keys() & output.keys()
    mismatches = sorted(key for key in shared if stock[key] != output[key])
    return {"stock": len(stock), "output": len(output), "matched": len(shared) - len(mismatches),
            "only_stock": sorted(stock.keys() - output.keys()), "only_output": sorted(output.keys() - stock.keys()),
            "different": mismatches,
            "id_only": sum(stock[k][1:] == output[k][1:] for k in mismatches),
            "flag_or_version": sum(stock[k][1:3] != output[k][1:3] for k in mismatches),
            "component": sum(stock[k][3] != output[k][3] for k in mismatches)}


def load_stock(lab: Path, config: dict) -> dict:
    index = read_json(lab / config["index"])
    samples = read_json(lab / config["locations"])
    if samples.keys() != index.keys():
        raise ValueError("incomplete standalone image audit")
    references = {}
    for key, source in samples.items():
        receipt = index[key]
        image = receipt["image"]
        if image["authenticode"] != "Valid" or image["publisher"] != "Microsoft Corporation":
            raise ValueError("missing signed image verdict")
        checked(lab / source["image"], image["sha256"])
        log = lab / source["log"]
        checked(log, receipt["log"])
        if reference_build(log.read_bytes()) != receipt["build"]:
            raise ValueError("inconsistent stock build")
        if receipt.get("layout", "indexed") != source.get("layout", "indexed"):
            raise ValueError("changed stock capture layout")
        if "receipt" in source:
            checked(lab / source["receipt"], receipt["receipt"])
        paths = reference_files(lab, source, image)
        if paths.keys() != receipt["files"].keys():
            raise ValueError("changed reference capture")
        for packet, path in paths.items():
            checked(path, receipt["files"][packet])
        registry = None if source.get("layout") == "recipe-only" else registry_samples(paths, int(key))
        references[int(key)] = (paths, receipt, registry)
    return references


def first_difference(a: bytes, b: bytes):
    if a == b:
        return ""
    return next((i for i, (x, y) in enumerate(zip(a, b)) if x != y), min(len(a), len(b)))


def leather_slots(raw: bytes) -> tuple:
    # Both captures move one leather to the cursor. The two network stack
    # IDs are newly assigned; validate their encoding and compare every other byte.
    reader = WireReader(raw)
    if reader.take(4) != b"\x01\x00\x05\x02":
        raise ValueError("not the reviewed 712 take response")
    slots = []
    for container in (12, 59):
        prefix = reader.take(9)
        if prefix[:6] != bytes([container, 0, 0, 0, 0, 1]) or reader.scalar("i") <= 0:
            raise ValueError("invalid dynamic container or stack id")
        slots.append(prefix + reader.take(2))
    if reader.stream.read(1):
        raise ValueError("trailing 712 response fields")
    return tuple(slots)


def merchant_event(raw: bytes) -> tuple:
    reader = WireReader(raw)
    player = reader.scalar("q")
    event = reader.scalar("i")
    flag = reader.scalar("B")
    merchant = reader.scalar("q")
    interaction = reader.scalar("i")
    if not player or not merchant or merchant == player or event != 1 or flag not in (0, 1):
        raise ValueError("not the reviewed merchant event")
    return event, flag, interaction, reader.stream.read()


def legacy_delta_flags(raw: bytes) -> int:
    reader = WireReader(raw)
    reader.unsigned(64)
    flags = reader.scalar("H")
    size = 4 * (flags & 7).bit_count() + (flags & 0x38).bit_count()
    if len(reader.stream.read()) != size:
        raise ValueError("invalid packed MoveActorDelta fields")
    return flags


def legacy_deltas(files: dict) -> dict:
    # The first nine bits describe this particular motion. Only the reserved
    # bits of independent pre-975 captures should match across entities.
    flags = [legacy_delta_flags(path.read_bytes()) for key, path in files.items() if key.startswith("111-")]
    return {"packets": len(flags), "reserved_set": sum(f >> 9 == 0x7f for f in flags)}


def semantics(stock: dict, registry: dict, output: dict, client: int) -> dict:
    if registry is None:
        return {"item_match": None, "reason": "stock-recipe-only"}
    projected = registry_samples(output, client)
    result = {key: compare_table(registry[key], values) for key, values in projected.items()}
    same = all(row["matched"] == row["stock"] == row["output"] for row in result.values())
    transaction = {}
    if client == 712:
        for name, decode in (("148-01.bin", leather_slots), ("065-01.bin", merchant_event)):
            if name in stock and name in output:
                a, b = stock[name].read_bytes(), output[name].read_bytes()
                transaction[name] = {"stock_bytes": len(a), "output_bytes": len(b),
                                     "same_after_id_normalization": decode(a) == decode(b)}
    summary = {"items": result, "merchant": transaction, "item_match": same}
    if client < 975:
        summary["actor_delta"] = {"stock": legacy_deltas(stock), "output": legacy_deltas(output)}
    return summary


def compare_login(reference, run: Path, client: int, proof: dict, *, comparison=None) -> dict:
    wire = run / proof["case"] / "wire"
    if not proof.get("start_game"):
        return {"status": "blocked", "case": proof["case"]}
    stock, receipt, registry = reference
    ledger = wire / "packets.csv"
    checked(ledger, proof["trace"])
    with ledger.open(newline="") as stream:
        trace = {f"{int(p['id']):03}-{int(p['index']):02}.bin": p for p in csv.DictReader(stream)
                 if p["direction"] == "down" and int(p["id"]) not in PRIVATE}
    files, hashes = {}, {}
    for path in wire.glob("down-*.bin"):
        key = path.name.removeprefix("down-")
        if not re.fullmatch(r"\d{3}-\d{2}\.bin", key) or int(key[:3]) in PRIVATE:
            continue
        if key not in trace or path.stat().st_size != int(trace[key]["bytes"]):
            raise ValueError("unattributed live packet")
        files[key] = path
        value = checked(path, trace[key]["sha256"])
        if key in ("011-01.bin", "162-01.bin", "065-01.bin", "148-01.bin", "052-01.bin"):
            hashes[key] = value
    if not {"011-01.bin", "162-01.bin"} <= files.keys():
        return {"status": "failed", "case": proof["case"], "files": hashes}
    result = {"status": "partial" if registry is None else "compared", "case": proof["case"], "files": hashes,
              "exact": {name: receipt["files"][name] == value for name, value in hashes.items() if name in stock},
              **semantics(stock, registry, files, client)}
    if comparison is not None:
        host, dest = comparison
        result["packets"] = compare_frames(reference, files, host, client, proof["case"], dest)
    return result


def compare_frames(reference, output: dict, host: int, client: int, sample: str, dest) -> dict:
    stock, receipt, registry = reference
    counts = Counter()
    # If the original capture only selected #52, other traffic was not sampled.
    names = stock.keys() if registry is None else stock.keys() | output.keys()
    for name in sorted(names):
        a, b = stock.get(name), output.get(name)
        source = receipt["files"][name] if a else ""
        target = digest(b) if b else ""
        offset = ""
        if not a:
            comparison = "output-only"
        elif not b:
            comparison = "stock-only"
        elif source == target:
            comparison = "equal"
        else:
            comparison = "different"
            offset = first_difference(a.read_bytes(), b.read_bytes())
        packed = client < 975 and name.startswith("111-")
        flags = [f"{legacy_delta_flags(p.read_bytes()):04x}" if packed and p else "" for p in (a, b)]
        counts[comparison] += 1
        dest.writerow([host, client, sample, name, comparison, a.stat().st_size if a else "",
                       b.stat().st_size if b else "", source, target, *flags, offset])
    return dict(counts)


def compare_capture(reference, directory: Path, host: int, client: int, dest) -> dict:
    if not reference:
        return {"status": "blocked", "reason": "no-audited-standalone-capture"}
    stock, receipt, registry = reference
    output = {p.name: p for p in directory.glob("*.bin") if int(p.name[:3]) not in PRIVATE}
    counts = compare_frames(reference, output, host, client, "replay", dest)
    return {"status": "partial" if registry is None else "compared", "build": receipt["build"], "packets": counts,
            "layout": receipt.get("layout", "indexed"), "original_receipt": receipt.get("receipt"),
            "stock_log": receipt["log"], "image": receipt["image"], **semantics(stock, registry, output, client)}
