"""Index standalone BDS samples. Never attribute a loader run to standalone BDS."""
import argparse
import json
from pathlib import Path
import re
import sys

from build_probe import CLIENTS
from evidence import digest, read_json

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from check_backend_candidate import read_signed_image
from package_backend import targets


PRIVATE = {1, 3, 4, 9, 10, 12, 63, 93}


def inventory(directory: Path) -> dict[str, Path]:
    samples = {}
    for path in directory.glob("*.bin"):
        matched = re.fullmatch(r"(?:down-)?(\d{3}-\d{2}\.bin)", path.name)
        if not matched or int(matched[1][:3]) in PRIVATE:
            continue
        if matched[1] in samples or path.stat().st_size > 8 << 20:
            raise ValueError("ambiguous or oversized reference packet")
        samples[matched[1]] = path
    if not {"011-01.bin", "162-01.bin"} <= samples.keys():
        raise ValueError("missing vanilla world or item registry")
    return samples


def reference_files(root: Path, entry: dict, image: dict) -> dict[str, Path]:
    directory = root / entry["samples"]
    layout = entry.get("layout", "indexed")
    if layout == "indexed":
        return inventory(directory)
    if layout == "recipe-only":
        path = directory / "52.bin"
        if not 0 < path.stat().st_size <= 8 << 20:
            raise ValueError("empty or oversized stock recipe packet")
        return {"052-01.bin": path}
    if layout != "zero-based":
        raise ValueError("unknown stock capture layout")
    receipt = read_json(root / entry["receipt"])
    if (receipt["probe_code"] != 0 or receipt["stop_code"] != 0
            or receipt["exe_sha256"].lower() != image["sha256"].lower()):
        raise ValueError("historical stock capture did not use this executable")
    counts = read_json(directory / "counts.json")
    samples = {}
    for pid, count in counts.items():
        if not re.fullmatch(r"[1-9]\d{0,2}", pid) or type(count) is not int or not 0 < count < 100:
            raise ValueError("invalid stock packet count")
        if int(pid) in PRIVATE:
            continue
        for i in range(count):
            path = directory / f"{pid}-{i}.bin"
            if not 0 < path.stat().st_size <= 8 << 20:
                raise ValueError("empty or oversized stock body")
            samples[f"{int(pid):03}-{i+1:02}.bin"] = path
    if not {"011-01.bin", "162-01.bin"} <= samples.keys():
        raise ValueError("historical capture lacks a registry")
    return samples


def reference_build(raw: bytes) -> str:
    versions = re.findall(rb"\bVersion: (\d+\.\d+\.\d+\.\d+)\b", raw)
    if (len(versions) != 1 or b"Server started" not in raw or b"Quit correctly" not in raw or
            b"[LeviLamina]" in raw or b"[MagicStar]" in raw):
        raise ValueError("expected a completed standalone BDS log")
    return versions[0].decode()


def audit(manifest: Path) -> dict:
    results = {}
    for key, entry in read_json(manifest).items():
        if int(key) not in CLIENTS:
            raise ValueError("unexpected reference client")
        log = manifest.parent / entry["log"]
        build = reference_build(log.read_bytes())
        image = read_signed_image(manifest.parent / entry["image"])
        if (image["authenticode"] != "Valid" or image["publisher"] != "Microsoft Corporation"
                or image["machine"] != "0x8664"):
            raise ValueError(f"invalid BDS image for {key}")
        if image["file_version"] and tuple(map(int, build.split("."))) != tuple(map(int, image["file_version"].split("."))):
            raise ValueError(f"BDS log and image version mismatch for {key}")
        if native := next((p for p in targets().values() if p.protocol == int(key)), None):
            if image["sha256"].upper() != native.sha256 or build != native.image:
                raise ValueError("stock release does not match the selected native host")
        files = reference_files(manifest.parent, entry, image)
        results[key] = {"build": build, "image": image, "log": digest(log),
                        "layout": entry.get("layout", "indexed"),
                        "files": {name: digest(file) for name, file in files.items()}}
        if "receipt" in entry:
            results[key]["receipt"] = digest(manifest.parent / entry["receipt"])
        print(key, build, len(files), image["authenticode"], flush=True)
    return results


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("manifest", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    if args.output.exists():
        parser.error("use a new audit output")
    receipt = audit(args.manifest)
    with args.output.open("x", encoding="utf-8", newline="\n") as stream:
        json.dump(receipt, stream, indent=2, sort_keys=True)
        stream.write("\n")
