#!/usr/bin/env python3
"""Inventory adjacent stable Bedrock 1.21 codecs and corroborating Go source changes."""

import argparse
from collections import defaultdict
import hashlib
import json
from pathlib import Path
import re
import subprocess


CLOUDBURST_COMMIT = "7163a6aedaefbc1d188431ef90ebc703b1138340"
CODEC_ROOT = "bedrock-codec/src/main/java/org/cloudburstmc/protocol/bedrock/codec"
GO_TAGS = {
    685: "v1.38.0", 686: "v1.39.0", 712: "v1.40.0", 729: "v1.41.0",
    748: "v1.42.0", 766: "v1.43.0", 776: "v1.44.0", 786: "v1.45.0",
    800: "v1.46.0", 818: "v1.47.0", 819: "v1.48.0", 827: "v1.49.0",
    844: "v1.50.0", 859: "v1.51.0", 860: "v1.51.1", 898: "v1.53.0",
    924: "v1.54.0",
}
OUTPUT = Path(__file__).with_name("generated") / "stable-121-packet-diff.json"


def read_cloudburst_inventory(path):
    header, *lines = path.read_text(encoding="utf-8-sig").splitlines()
    if header != "protocol\tid\tpacket\trecipient\tserializer":
        raise ValueError("expected Cloudburst Gradle packet inventory")
    context, packets, replaced = {}, defaultdict(dict), defaultdict(set)
    for line in lines:
        match line.split("\t"):
            case ["#codec", protocol, version, raknet, helper]:
                number = int(protocol)
                if number in context:
                    raise ValueError(f"duplicate codec {number}")
                context[number] = {"minecraft": version, "raknet": int(raknet), "helper": helper}
            case ["#serializer_replaced", protocol, packet_id]:
                replaced[int(protocol)].add(int(packet_id))
            case [protocol, packet_id, packet, recipient, serializer]:
                number, packet_id = int(protocol), int(packet_id)
                if not 0 <= packet_id < 1024 or packet_id in packets[number]:
                    raise ValueError(f"{number}: invalid or duplicate ID {packet_id}")
                if recipient not in {"CLIENT", "SERVER", "BOTH"}:
                    raise ValueError(f"{number}:{packet_id}: unrecognized recipient {recipient}")
                packets[number][packet_id] = {
                    "name": packet,
                    "direction": {"CLIENT": "S2C", "SERVER": "C2S", "BOTH": "both"}[recipient],
                    "serializer": serializer.rsplit(".", 1)[-1],
                }
            case _:
                raise ValueError(f"unexpected inventory line: {line}")
    if list(context) != list(GO_TAGS) or set(packets) != set(GO_TAGS):
        raise ValueError("inventory must cover all pinned protocols in ascending order")
    if replaced.keys() - packets.keys() or replaced.get(next(iter(GO_TAGS))):
        raise ValueError("invalid same-class replacement marker")
    return context, packets, replaced


def cloudburst_mappings(repo, protocol, version):
    source = subprocess.check_output(
        ["git", "-C", str(repo), "show",
         f"{CLOUDBURST_COMMIT}:{CODEC_ROOT}/v{protocol}/Bedrock_v{protocol}.java"],
        text=True, encoding="utf-8",
    )
    if f'.minecraftVersion("{version}")' not in source or f".protocolVersion({protocol})" not in source:
        raise ValueError(f"compiled codec {protocol} version does not match pinned source")
    return sorted(re.findall(
        r"\bstatic final (?:TypeMap<\w+>|EntityDataTypeMap) ([A-Z_]+)\s*=", source))


def read_go_protocol(root, protocol, version):
    directory = root / f"gophertunnel@{GO_TAGS[protocol]}" / "minecraft" / "protocol"
    files = {path.relative_to(directory).as_posix(): path.read_bytes().replace(b"\r\n", b"\n")
             for path in directory.rglob("*.go")}
    info = files.get("info.go", b"").decode()
    if not re.search(rf"\bCurrentProtocol\s*=\s*{protocol}\b", info):
        raise ValueError(f"missing or mismatched gophertunnel protocol {protocol} at {directory}")
    if not re.search(rf'\bCurrentVersion\s*=\s*"{re.escape(version)}"', info):
        raise ValueError(f"gophertunnel protocol {protocol} reports different game version")
    hashes = {name: hashlib.sha256(contents).hexdigest() for name, contents in files.items()}
    manifest = "".join(f"{hashes[name]}  {name}\n" for name in sorted(hashes))
    return hashes, hashlib.sha256(manifest.encode("utf-8")).hexdigest()


def compare_packets(older, newer, replaced):
    common = older.keys() & newer.keys()
    if any(packet_id not in common or older[packet_id]["serializer"] != newer[packet_id]["serializer"]
           for packet_id in replaced):
        raise ValueError("same-class replacement marker does not match packet registries")
    return {
        "added_in_newer": {number: newer[number] for number in sorted(newer.keys() - older.keys())},
        "removed_in_newer": {number: older[number] for number in sorted(older.keys() - newer.keys())},
        "changed": {
            number: {"older": older[number], "newer": newer[number]}
            for number in sorted(common) if older[number] != newer[number]
        },
        "same_class_new_serializer": {number: newer[number] for number in sorted(replaced)},
    }


def compare(args):
    context, packets, replaced = read_cloudburst_inventory(args.cloudburst_tsv)
    go = {}
    for protocol, metadata in context.items():
        metadata["packet_count"] = len(packets[protocol])
        metadata["declared_mapping_changes"] = cloudburst_mappings(
            args.cloudburst_protocol, protocol, metadata["minecraft"])
        go[protocol], metadata["gophertunnel_protocol_sha256"] = read_go_protocol(
            args.gophertunnel_modules, protocol, metadata["minecraft"])
        metadata["gophertunnel"] = GO_TAGS[protocol]
    transitions = []
    for older, newer in zip(GO_TAGS, list(GO_TAGS)[1:]):
        old_go, new_go = go[older], go[newer]
        transitions.append({
            "older": older,
            "newer": newer,
            "cloudburst": compare_packets(packets[older], packets[newer], replaced.get(newer, ())),
            "gophertunnel": {
                "added_in_newer": sorted(new_go.keys() - old_go.keys()),
                "removed_in_newer": sorted(old_go.keys() - new_go.keys()),
                "changed": sorted(name for name in old_go.keys() & new_go.keys()
                                  if old_go[name] != new_go[name]),
            },
        })
    return {
        "cloudburst_protocol_commit": CLOUDBURST_COMMIT,
        "protocols": context,
        "adjacent_transitions": transitions,
    }


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("cloudburst-tsv", "cloudburst-protocol", "gophertunnel-modules"):
        parser.add_argument(f"--{name}", type=Path, required=True)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    report = compare(args)
    content = (json.dumps(report, indent=2) + "\n").encode()
    if args.check:
        if OUTPUT.read_bytes() != content:
            raise ValueError(f"stale artifact: {OUTPUT.name}")
    else:
        OUTPUT.write_bytes(content)
    print(f"{OUTPUT.name}: {len(report['protocols'])} codecs, "
          f"{len(report['adjacent_transitions'])} adjacent comparisons")


if __name__ == "__main__":
    main()
