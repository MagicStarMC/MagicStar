"""Compare real 1.20 item, actor and biome packets to pinned, typed BDS exports."""
from __future__ import annotations

import argparse
import json
from pathlib import Path
import struct
import sys

from evidence import checked, digest, read_json, records
from stock_compare import WireReader, registry_samples

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "protocol_codegen"))
from bedrock_120 import RELEASES, REVISION, export_rows, typed


# SHA-256 of entities.json.gz and biomes.json.gz, respectively.
DIRECTORIES = {
    589: ("b33ca1890067a85355fa6fc6e3b3cda4196a1bfb0cde8e20f46edfb8718a0bd6",
          "af9e553a929aa71137a10efb91d7c90d246433dee48b918752b57cad23889aaa"),
    594: ("bed155af7609fafb7f6d96b02c17d4a254f9104a4e8bcd94e48058b5db0f0009",
          "af9e553a929aa71137a10efb91d7c90d246433dee48b918752b57cad23889aaa"),
    618: ("e4a1700cfd71a6b61a428de2440569b7266e8a6676fd3cf9c450952fd6e17c21",
          "af9e553a929aa71137a10efb91d7c90d246433dee48b918752b57cad23889aaa"),
    622: ("270dbe70f7189ce018b4d15479d0c0004cbf22c9cd5b9834633ddb1cdae6e889",
          "af9e553a929aa71137a10efb91d7c90d246433dee48b918752b57cad23889aaa"),
    630: ("768a6931c96a680ea9bb1f51dcbbc19d249ce47c4bbe79a8895e52c738e4bd4c",
          "af9e553a929aa71137a10efb91d7c90d246433dee48b918752b57cad23889aaa"),
    649: ("50465c1c9ed05a84f0890de374f69d733825317203f1e4ec144a8233330cbdaf",
          "4f652df12a54cc230fb21628dfe1f6ee0ecc7435a10cd94a8c8cd0f9968f54d0"),
    662: ("ad05d8360e7c045f7bab89587454af632dc7f376b7aeb85ff93a225ff7bd3eb8",
          "9edf6a2c90d7eea7bdc042fbf63b75708766156c8024c6cd4da9cf44e3452154"),
    671: ("ed094e328080661847b8894ea557e6287ff7b1eeda1c6ecd53f303702a7a4c1d",
          "9edf6a2c90d7eea7bdc042fbf63b75708766156c8024c6cd4da9cf44e3452154"),
}


def reference(directory: Path, protocol: int) -> dict:
    build, checksum = RELEASES[protocol]
    rows = export_rows(directory, build, "items", checksum)
    entries = {r["name"]: (r["id"], int(r["componentBased"]), None, {}) for r in rows}
    roots = {r["name"]: (r["id"], None, None, typed("compound", r["components"]["value"])[1])
             for r in rows if "components" in r}
    entities, biomes = DIRECTORIES[protocol]
    actors = {r["name"]: ((3, r["id"]), (1, int(r["hasSpawnEgg"])), (1, int(r["summonable"])))
              for r in export_rows(directory, build, "entities", entities)}
    climate = {r["name"]: r["definition"] for r in export_rows(directory, build, "biomes", biomes)}
    return dict(items={"embedded": entries, "components": roots}, actors=actors, biomes=climate)


def check_actors(root: dict, expected: dict) -> None:
    tag, (child, rows) = root["idlist"]
    if (tag, child) != (9, 10) or len(rows) != len(expected):
        raise ValueError("actor directory shape or count")
    seen = set()
    for row in rows:
        kind, name = row["id"]
        if (kind != 8 or name in seen
                or (row["rid"], row["hasspawnegg"], row["summonable"]) != expected.get(name)):
            raise ValueError("actor identity or flags")
        seen.add(name)


def check_biomes(root: dict, expected: dict) -> list[str]:
    if root.keys() != expected.keys():
        raise ValueError("biome names differ")
    reordered = []
    for name, (kind, body) in root.items():
        row = expected[name]
        if (kind != 10 or body["name_hash"] != (8, name) or body["rain"] != (1, int(row["rain"]))
                or any(body[k] != typed("float", row[k]) for k in ("temperature", "downfall", "depth"))):
            raise ValueError("biome identity or climate differs: " + name)
        rgb = 0
        for channel in "RGB":
            tag, raw = body["waterColor" + channel]
            value = struct.unpack("<f", raw)[0]
            if tag != 5 or not 0 <= value <= 1:
                raise ValueError("invalid water color")
            rgb = (rgb << 8) | round(value * 255)
        tag, (child, tags) = body["tags"]
        if rgb != row["mapWaterColor"] or (tag, child) != (9, 8) or sorted(tags) != sorted(row["tags"]):
            raise ValueError("biome water color or tags differ: " + name)
        if tags != row["tags"]:
            reordered.append(name)
    return sorted(reordered)


def compare(run: Path, evidence: dict, expected: dict[int, dict]) -> dict:
    launch = read_json(run / "launch.json")
    checked(run / "launch.json", evidence["launch"])
    checked(run / "server.log", evidence["server_log"])
    protocols = [c["protocol"] for c in evidence["clients"]]
    if (launch["host"] != evidence["host"] or sorted(protocols) != sorted(RELEASES)
            or evidence["mode"] != "synthetic-raknet"):
        raise ValueError("expected one verified development run covering all eight 1.20 protocols")
    comparisons = []
    for client in evidence["clients"]:
        version = client["protocol"]
        samples = [a for a in client["attempts"] if a["case"].endswith("-play") and not a["checks_failed"]]
        if client["missing"] or not samples:
            raise ValueError(f"incomplete probe {version}")
        for sample in samples:
            case = run / sample["case"]
            if case.resolve().parent != run.resolve() or not case.name.endswith(f"-p{version}-play"):
                raise ValueError("invalid case directory")
            proof, _, trace = records(case, version, "play")
            if proof["events"] != sample["events"] or proof["trace"] != sample["trace"]:
                raise ValueError("play trace differs from the recorded run")
            files = {}
            for pid in (11, 119, 122, 162):
                row = next(r for r in trace if r["direction"] == "down" and int(r["id"]) == pid and r["index"] == "1")
                name = f"{pid:03d}-01.bin"
                files[name] = case / "wire" / ("down-" + name)
                checked(files[name], row["sha256"])
            actual = registry_samples(files, version)
            facts = expected[version]
            if actual != facts["items"]:
                raise ValueError(f"BDS item identity, flags or typed NBT mismatch for {case.name}")
            check_actors(WireReader(files["119-01.bin"].read_bytes()).root(), facts["actors"])
            reordered = check_biomes(WireReader(files["122-01.bin"].read_bytes()).root(), facts["biomes"])
            comparisons.append(dict(protocol=version, trace=sample["trace"], items=len(actual["embedded"]),
                                    actors=len(facts["actors"]), biomes=len(facts["biomes"]), tag_order=reordered,
                                    components=len(actual["components"]), bodies={k: digest(p) for k, p in files.items()}))
    return dict(host=evidence["host"], archive=evidence["archive"], samples=comparisons)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("exports", type=Path, help="pinned <build>-{items,entities,biomes}.json.gz files")
    parser.add_argument("output", type=Path)
    parser.add_argument("--run", action="append", nargs=2, required=True, type=Path, metavar=("RUN", "REPORT"))
    args = parser.parse_args()
    expected = {v: reference(args.exports, v) for v in RELEASES}
    hosts = [compare(run, read_json(report), expected) for run, report in args.run]
    if len({h["host"] for h in hosts}) != len(hosts):
        raise ValueError("repeated host")
    with args.output.open("x", encoding="utf-8", newline="\n") as stream:
        json.dump(dict(revision=REVISION, sources=RELEASES, directories=DIRECTORIES, hosts=hosts),
                  stream, indent=2, sort_keys=True)
        stream.write("\n")
    print("hosts", len(hosts), "registry pairs", sum(len(h["samples"]) for h in hosts))
