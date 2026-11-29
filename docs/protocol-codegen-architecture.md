# MagicStar protocol codegen MVP

MagicStar can automate the mechanical parts of adding a Bedrock protocol: normalize a pinned schema, compare its wire types, emit a body codec, and replay fixed samples. The tool lives under `tools/protocol_codegen/`. Its generated headers are independent of the LeviLamina SDK and are not included in either plugin build. The input is packet **bodies**; packet headers, compression, encryption, session ownership and dispatch remain outside the generator.

## Inputs and provenance

| Protocol | Local evidence checked | MVP use |
| --- | --- | --- |
| 944 (26.10) | Cloudburst effective codec; gophertunnel `v1.55.0`; CloudburstMC/Data `96e312d` and retained native fixtures | Serializer and registry cross-checks are available. No complete Mojang snapshot was verified in this pass. |
| 975 (26.20) | Cloudburst effective codec; gophertunnel `v1.56.0`; existing MagicStar palette/item generators and fixtures | Same. Go and Cloudburst are evidence, not substitute schemas. |
| 1001 (26.30) | Cloudburst; gophertunnel `6353c49b`; cached Mojang archive `ba81d713` | This archive was truncated. Use the other references for inspection; reacquire and pin a complete JSON manifest before generation. |
| 2168 (26.40) | Mojang `80f5254176d199507f83a22495cb54eeb4352cd5`, 971 JSON files; Cloudburst and gophertunnel `b36ddade` | Pinned and used for generation. |
| 2193 (26.50) | Mojang `475bd72ed89036af4eb18426774ef3b953de7603`, 982 JSON files; Cloudburst and gophertunnel `v1.62.0` | Parsed for analysis; no generation profile approved. |
| 2225 (26.60) | Mojang `0879ab5c4c70be1bd520e32a8c49ea4a155616d6`, 1,014 JSON files; Cloudburst and gophertunnel `312cf3a12c0e` | Pinned and used for generation. |

The code and tests are MagicStar implementations. No SculkCatalystMC repository or source file was accessed or used. The generator fetches nothing. The only machine input in this MVP is local Mojang JSON. Existing MagicStar protocol evidence fills a few gaps; Cloudburst, gophertunnel and BedrockData are independent references. External source archives, raw logs, and multi-megabyte IR outputs are not checked in.

## Pipeline

1. **IR.** Packet IDs point to named wire types. The IR keeps field ordinals, required/presence policy, refs, scalar encodings, bounds and explicit enum numbers (including aliases). It also retains array and tagged-union structure plus unmodeled annotations. Comparing expands local refs transitively, so a change in a nested type changes affected packets. Missing or recursive refs, unknown options, unknown enum numbers and optional fields without a wire rule remain incomplete. Directory fingerprints use sorted filenames and LF-normalized file bytes. That matches the existing coverage audit.
2. **Diff.** Match packet ID and symbol. `byte_identical` means the normalized layout and accepted value domain match; it is a candidate for zero-copy passthrough after review. `structural_delta` means both layouts are modeled but the wire or field domain differs. `semantic_or_registry_delta` collects unresolved layouts, registry/identity-sensitive cases and mismatched packet symbols. `unsupported_or_new` identifies source- or target-only IDs. The JSON records field changes, reasons and a separate `reviewed_for_generation` bit. Classification is not a claim about direction, packet availability in a connection phase, or production forwarding.
3. **C++ and tests.** The emitter requires pinned input and an explicit approval for that packet on both versions. It emits ordinary namespaces such as `magicstar::protocol::v2225`, avoiding ambiguity when versions coexist. It defines packet structs, enum values and typed nested structs. It generates `decode`, `encode` and two directional `project_*` functions, using `PacketWire.h` for project VarInts. Whole bodies must be consumed; fixed floats must be finite; booleans, enum values and integers are validated; and failed conversion does not publish partial output. Reordered fields are assigned by name. Integer narrowing is checked. New optional fields start absent; removing a present optional or adding/removing an unapproved required field fails. The demonstration has a standalone test runner beside the generated header; it does not register a test or source in `magicstar_tests` or xmake.

`profiles.json` is the review boundary: the 2168 JSON lacks binary enum values for `PlayStatus`, `PacketCompressionAlgorithm` and the `MovePlayer` mode. Their numbers come from MagicStar's existing bootstrap contract and 2225 enum metadata, with `None == 65535` cross-checked against the retained typed NetworkSettings body. The independent presence byte for `MovePlayer.Teleport Data` is recorded by the existing `P2225PlayerMovementCodec.h`; it is not inferred from JSON `required` or from the mode value. The `RequestNetworkSettings` rule rewrites a single checked BE32 version constant; it does not change negotiation/authentication state.

## Reproduce

Run from the repository in PowerShell with Python 3.10+ and Clang or GCC with a C++20 standard library. Place the pinned Mojang JSON directories under the path in `$cache`.

```powershell
$cache = './protocol-inputs'
$tool = 'tools/protocol_codegen'
python -B "$tool/protocol_codegen.py" `
  --source "$cache/mojang-2225-json" --target "$cache/mojang-2168-json" `
  --out "$tool/generated/2225-to-2168" --check
python -B -m unittest discover -s $tool -p 'test_*.py'
```

`--check` generates and compiles with `-Wall -Wextra -Werror`, then runs the generated cases. Use `--std c++23` to switch language mode or `--cxx` to select the executable. For new or unreviewed inputs, use `--analysis-only`; the directories must contain a single protocol's JSON files. Outputs are `ir-<protocol>.json`, `diff.json`, `generation.json`, `packets.h`, `wire.h`, `generated_tests.cpp` and the test executable when building. Recreating the output in a fresh subdirectory allows byte-for-byte comparison without relying on the timestamp or checkout path.

The pinned comparison finds 239 source packets and 229 target packets: **36** `byte_identical` candidates, **1** `structural_delta`, **192** `semantic_or_registry_delta`, and **10** `unsupported_or_new`. Five are approved for generation: PlayStatus, SetTime, MovePlayer, NetworkSettings and RequestNetworkSettings. Cases cover retained native 2225 PlayStatus/NetworkSettings body bytes and independent synthetic scalar/movement cases (including present and absent teleport data); expected 2168 bytes are separately declared in `fixtures.json`. Both projection directions run round trips, failure atomicity, in-place projection, all proper-prefix truncations, trailing bytes, and body-budget controls. The 2193 analysis has 231 target packets and remains inventory-only.

## What stays manual

Complex codecs still need reviewed wire rules or a hand-written adapter: chunk palettes and compression, network NBT and dynamic metadata, union selectors, array count encodings, registry remapping, and world- or session-dependent decisions. `ResourcePacksInfo` is analyzed but not generated: an array and nested pack structures are insufficient evidence for the exact wire encoding and exchange semantics. Keep existing project adapters for these cases. Put proven low-level layouts into the IR once they can be independently replayed; leave server permissions and packet routing in product code.

Use a deterministic review loop for every new pin: ingest the full schema, report differences, add narrowly scoped wire/semantic rules with provenance, regenerate, compile, compare against independently produced or retained native body bytes, and review any production routing separately. An LLM can propose a rule or test for a reported difference. It supplies the exact evidence and an expected output or explicit refusal; it does not fill an unknown ordinal, enum number, variant selector or identity based on plausibility. Rule changes and generated artifacts should be checked by reviewers and CI, and any native replay that is unavailable remains unverified. This lets a new version reuse the common codecs and narrows manual review to the actual differences without equating schema coverage with client support.
