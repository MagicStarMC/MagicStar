# Packet Fixtures

This fixture set is intentionally redacted and protocol-only. It must not contain JWTs,
skin payloads, client identity chains, or production world data.

The negative probe cases are:

| Client protocol | Registry state | Expected action | Session entry |
| ---: | --- | --- | --- |
| 975 | enabled | call native BDS handler | one pending entry |
| 944 | known/disabled | controlled `VersionMismatch` disconnect | none |
| 1001 | known/disabled | controlled `VersionMismatch` disconnect | none |
| 766 | known/disabled | controlled `VersionMismatch` disconnect | none |
| unknown | unknown | controlled `VersionMismatch` disconnect | none |

Run the pure state-machine checks with:

```powershell
xmake f -m release -p windows -a x64 --tests=y --target_type=server
xmake run magicstar_tests
```

The live probe must use a disposable copy of the official BDS `1.26.20.5` fixture with
`online-mode=true`. Capture the raw RakNet unconnected Pong before and after plugin load and
compare bytes; do not modify the retained test-server directory.

## S2 Fixture Envelope

S2 adds the schema-v1 envelope contract but no tracked packet captures. Each record includes source
kind/id/build, client and canonical protocols, direction and protocol pair, packet id/name,
compression, raw/encoded lengths, payload SHA-256, redaction state, and optional retained bytes.

| Source kind | Redaction | Retained payload | Qualifies as wire-payload evidence under S2 policy |
| --- | --- | --- | --- |
| `synthetic_protocol_only` | `not_applicable` | forbidden | no |
| `reference_schema` | `not_applicable` | forbidden | no |
| `captured_redacted` | `metadata_only` | forbidden | no |
| `captured_redacted` | `payload_redacted` | retained bytes plus hash, possibly zero bytes | yes |

A payload-bearing record is accepted only when the retained bytes are at most 1 MiB, both lengths
equal the retained byte count, and the lowercase SHA-256 matches those bytes. An empty retained body
is unambiguous because it carries the standard SHA-256 of an empty byte sequence; a metadata-only
capture has zero lengths and an empty hash. The source id/build are claimed provenance metadata, not
cryptographic proof. Schema v1 accepts only `uncompressed` captured payloads.
`zlib` and `snappy` remain named metadata values but cannot carry retained bytes until bounded
decompression and post-decompression secret scanning exist.

CR/LF and identity/secret markers are forbidden in source metadata. Retained payload scans reject
obvious JWT, private-key, bearer-token, XUID/GUID, and identity-chain markers. This bounded marker
scan is defense in depth, not proof that arbitrary binary data is sanitized. Future captures must
come from a disposable `online-mode=true` BDS instance, pass an independent secret/identity scan
before retention, and never modify the retained fixture or production-world directories.
