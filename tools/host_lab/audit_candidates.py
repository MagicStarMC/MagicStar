"""Verify the real local DLLs, signed stock images and rejection of every mismatched archive."""
from __future__ import annotations

import argparse
import json
from pathlib import Path
import sys

from evidence import digest, read_json

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from check_backend_candidate import read_signed_image
from check_legacy_2632_inputs import check_inputs, check_schema_tree
from compare_mojang_protocol import load_metadata
from build_backend import release_targets as targets
from package_backend import ROOT, check_installation, verify


def supporting_inputs(lab: Path, inputs: Path) -> dict:
    # These sources corroborate individual inputs. They cannot supply
    # missing PE version resources or replace a release metadata archive.
    paths = {k: inputs.parent / v for k, v in read_json(inputs).items()}
    schemas = check_schema_tree(paths["975_schemas"],
                                revision="436df94790d4ed1132a4db2985962c281f63eda3",
                                tree="8797a2457f726c6ad0e1a9e4463112d21968f223",
                                protocol=975, version="1.26.20", packet_count=190)
    args = argparse.Namespace(**{k: paths["1001_" + k] for k in ("schemas", "bds", "levilamina", "runtime")})
    args.image = lab / "2632" / "bedrock_server.exe"
    if not args.image.is_file():
        args.image = args.image.with_suffix(".exe.bak")
    historical = check_inputs(args)
    _, _, metadata = load_metadata(paths["2168_metadata"])
    profile = read_json(ROOT / "config/backends/2640-image.json")
    if metadata["protocol"] != 2168 or metadata["sha256"] != profile["metadata_sha256"]:
        raise ValueError("unexpected Mojang 2168 release metadata")
    return {"2620": {"mojang_source": schemas}, "2632": historical, "2640": {"metadata": metadata}}


def audit(lab: Path, candidates: Path, strict: dict[str, Path], inputs: Path | None = None) -> dict:
    profiles = targets()
    if not strict.keys() <= profiles.keys():
        raise ValueError("unexpected strict candidate profile")
    results = {}
    supporting = supporting_inputs(lab, inputs) if inputs else {}
    for key, target in profiles.items():
        folder = lab / key
        check_installation(target, folder)
        image = folder / "bedrock_server.exe"
        image = image if image.exists() else folder / "bedrock_server.exe.bak"
        details = read_signed_image(image)
        if (details["sha256"].upper() != target.sha256 or details["machine"] != "0x8664"
                or details["authenticode"] != "Valid" or details["publisher"] != "Microsoft Corporation"):
            raise ValueError(f"{key} stock executable identity mismatch")
        archive = candidates / f"MagicStar-LL-{target.loader}-windows-x64.zip"
        inventory = verify(target, archive)
        negative = []
        for other, wrong in profiles.items():
            if key == other:
                continue
            try:
                verify(wrong, archive)
            except ValueError as error:
                negative.append({"other": other, "error": str(error)})
            else:
                raise ValueError(f"{key} archive accepted for {other}")
        verdict = {"image": details, "loader": target.loader, "protocol": target.protocol,
                   "archive": digest(archive), "files": inventory["files"], "wrong_targets": negative,
                   "strict": "blocked", "checks": []}
        verdict["runtime_data"] = digest(folder / "bedrock_runtime_data")
        verdict["loader_dll"] = digest(folder / target.install / "LeviLamina/LeviLamina.dll")
        if key in supporting:
            evidence = supporting[key]
            if key == "2632" and (evidence["image"] != details
                    or evidence["runtime"]["member_sha256"] != verdict["runtime_data"]
                    or evidence["levilamina"]["member_sha256"] != verdict["loader_dll"]):
                raise ValueError("installed 26.32 runtime differs from the original downloads")
            verdict["supporting"] = evidence
        if key in strict:
            reference = read_json(strict[key])
            if (reference["image"] != details or reference["outcome"] != "manifests_match"
                    or reference["metadata"]["protocol"] != target.protocol
                    or reference["manifests"]["loader"]["version"] != target.loader
                    or reference["manifests"]["runtime_data"]["version"] != target.runtime
                    or not reference["checks"] or any(item["status"] != "match" for item in reference["checks"])):
                raise ValueError(f"{key} strict preflight does not match the installed target")
            verdict.update(strict="manifests_match", checks=reference["checks"],
                           metadata=reference["metadata"], manifests=reference["manifests"])
        results[key] = verdict
        print(key, details["file_version"], verdict["strict"], len(negative), "rejected", flush=True)
    return results


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("lab", type=Path)
    parser.add_argument("archives", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--strict", nargs=2, action="append", default=[], metavar=("TARGET", "RECEIPT"))
    parser.add_argument("--supporting", type=Path, help="additional historical Mojang and loader inputs")
    args = parser.parse_args()
    if args.output.exists():
        parser.error("use a new output file")
    receipts = {key: Path(path) for key, path in args.strict}
    if len(receipts) != len(args.strict):
        parser.error("duplicate target")
    result = audit(args.lab, args.archives, receipts, args.supporting)
    with args.output.open("x", encoding="utf-8", newline="\n") as stream:
        json.dump(result, stream, indent=2, sort_keys=True)
        stream.write("\n")
