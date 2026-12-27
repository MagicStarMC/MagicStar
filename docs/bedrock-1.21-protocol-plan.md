# Bedrock 1.21 protocol family

MagicStar uses native protocol `2225` as the only server protocol. The nearest supported wire format, `924`, is the starting point for a shared 1.21 adapter. Protocols are selected by the exact negotiated protocol number. Client version strings are descriptive and do not select a codec.

## Stable releases and adjacent packet changes

The [Endstone protocol matrix](https://github.com/EndstoneMC/bedrock-protocol#supported-versions) supplies the release ranges. The effective codecs and [gophertunnel tags](https://github.com/sandertv/gophertunnel/tags) independently agree on all 16 protocol numbers and the first game version in each range. `898` is the stable 1.21.130 protocol. Cloudburst's `VERSIONS.md` still labels that row `897`, while its effective `Bedrock_v898.CODEC`, gophertunnel `v1.53.0`, and Endstone all report `898`. Mojang lists [1.21.110.26](https://feedback.minecraft.net/hc/en-us/articles/39096111326605-Minecraft-Beta-Preview-1-21-110-26) as Beta & Preview and [1.21.111](https://feedback.minecraft.net/hc/en-us/articles/39932063411213-Minecraft-Bedrock-Edition-1-21-111-The-Copper-Age) as the stable Copper Age release.

Each row compares the effective registry against the next newer release above it, including inherited registrations. `+/-` counts new and removed registrations in the newer codec. `Changed` counts changes to the name, direction, or serializer class at a common ID. `Replaced` counts a new serializer object of the same class at a common ID. `Go files` counts changed files common to the two `minecraft/protocol` trees. The [generated report](../tools/protocol_codegen/generated/stable-121-packet-diff.json) gives all IDs, names, directions, serializer versions, source file names and fingerprints, and Cloudburst helper and mapping changes.

| Wave | Protocol | Stable client range | gophertunnel | + / - | Changed | Replaced | Go files |
| --- | ---: | --- | --- | ---: | ---: | ---: | ---: |
| Existing | 924 | 1.26.0 | `v1.54.0` | | | | |
| 1 | 898 | 1.21.130-1.21.132 | `v1.53.0` | 7 / 0 | 11 | 1 | 19 |
| 1 | 860 | 1.21.124 | `v1.51.1` | 2 / 0 | 11 | 2 | 29 |
| 1 | 859 | 1.21.120-1.21.123 | `v1.51.0` | 0 / 0 | 0 | 0 | 5 |
| 1 | 844 | 1.21.111-1.21.114 | `v1.50.0` | 1 / 0 | 5 | 1 | 32 |
| 1 | 827 | 1.21.100-1.21.102 | `v1.49.0` | 1 / 0 | 2 | 3 | 14 |
| 2 | 819 | 1.21.93-1.21.95 | `v1.48.0` | 0 / 0 | 5 | 1 | 9 |
| 2 | 818 | 1.21.90-1.21.92 | `v1.47.0` | 0 / 0 | 0 | 1 | 15 |
| 2 | 800 | 1.21.80-1.21.84 | `v1.46.0` | 1 / 1 | 7 | 1 | 14 |
| 2 | 786 | 1.21.70-1.21.73 | `v1.45.0` | 2 / 3 | 4 | 1 | 11 |
| 2 | 776 | 1.21.60-1.21.62 | `v1.44.0` | 3 / 2 | 3 | 0 | 7 |
| 3 | 766 | 1.21.50-1.21.51 | `v1.43.0` | 2 / 0 | 8 | 0 | 19 |
| 3 | 748 | 1.21.40-1.21.44 | `v1.42.0` | 1 / 0 | 4 | 5 | 19 |
| 3 | 729 | 1.21.30-1.21.31 | `v1.41.0` | 2 / 0 | 8 | 0 | 16 |
| 3 | 712 | 1.21.20-1.21.23 | `v1.40.0` | 2 / 0 | 7 | 3 | 20 |
| 3 | 686 | 1.21.2-1.21.3 | `v1.39.0` | 4 / 0 | 14 | 3 | 33 |
| 3 | 685 | 1.21.0-1.21.1 | `v1.38.0` | 1 / 0 | 0 | 0 | 4 |

Registry differences identify where review begins. A common serializer class can still use a different helper, enum map, or external data set. Go source changes include comments and internal API changes. An unchanged registration or Go file provides no proof of byte equality or gameplay behavior. Check effective helpers and nested wire fields against independent codecs, fixtures, and the server.

## Shared adapter and data

- `PacketAdapters/P121/` defines the exact protocol IDs and shared packet variants. All 16 stable 1.21 protocols reuse the 924/944 ingress and egress implementation. Hook installation and per-protocol source checks make each of them eligible at startup. Ingress, direct send, broadcast and close use the same negotiated protocol and connection generation. The registry's native flag stays reserved for the native route.
- `844` through `898` share the 924 canonical 32-bit FNV-1a block hash projection. `827` applies the generated delta of 9 added and 569 removed states relative to the public 924 palette. Wave 2 uses one delta each for `776` and `786`, and a shared one for `800`, `818` and `819`. Wave 3 also builds on 924, including one shared overlay for `685` and `686`. Terrain may use a compatible display substitute for a missing state. Inbound block references and block-backed items require exact mappings.
- `StartGame` keeps the validated source hash mode and uses a zero target checksum, exercised by all three waves' version-matched Go decoders. The checksum was not captured from each historical BDS. The selected layouts account for the earlier world and movement fields, several gamerule encodings, the optional experiments flag, the death-system flag and the embedded item directory before `776`.
- The [registry generator](../tools/protocol_codegen/generate_121_registry.py) emits item, block, actor and sound differences against 924. The item registry uses Cloudburst numeric IDs consistently for every connection; creative, crafting, inventory, equipment and reverse translations use the same binding. Identical data are stored once, including the `685`/`686` and `859`/`860` overlays. The [registry report](../tools/protocol_codegen/generated/wave1-registry.json) retains its original filename and records all three waves, input hashes, cross-source differences and provenance.
- `translationCache` retains the existing aggregate 24 MiB default budget. Cache keys include the target protocol; validated native subchunk keys or full source comparisons determine reuse. `StartGame` and player-specific state remain outside the cache. The shared entity path filters unsupported metadata fields while preserving the known fields. Invalid bodies and unmapped identities for authoritative actions still fail closed.

## Wave 1 coverage and limits

The development build enables all five Wave 1 protocols by default after the pinned BDS image, ABI, hooks, source palette and `StartGame` checks pass. It handles resource pack negotiation, the initial world and inventory directories, terrain and updates, movement, entity and metadata projection, inventory transactions, stack requests, commands, chat, spawn positions and supported world events. The differing layouts include older resource pack stacks, 827 biome climate fields, bulk block update coordinates, old command catalogue indices and command output fields, `Interact`, animations, effects and 898 chat.

The gophertunnel 898 client uses an OIDC `Token` for online login. The 827–860 tags use the traditional certificate `chain`. MagicStar changes the outer Login protocol number and preserves the signed request. BDS still decides whether to accept the authentication and handles encryption and permissions. The initial Wave 1 tests used an offline login envelope. The release validation below adds a positive 898 online result; the other Wave 1 versions were not verified online.

Some native notifications do not have a reviewed, compatible representation. Examples include telemetry, unsupported camera presets, newer clock/timeline traffic and locator-bar features. The adjacent packet report is a source comparison rather than a guarantee that every packet variant passes. Long retail gameplay, mixed-version sessions and edge cases in crafting, combat and dimension changes need separate live tests.

## Wave 1 validation

On 2026-11-30, the Windows x64 Release build started on BDS `1.26.60.6` and LeviLamina `26.60.9` with no MagicStar config file or environment variables. The pinned image passed verification, and all 11 legacy protocols reported `stage=ready` alongside native `2225`.

Each probe used its matching gophertunnel tag with invalid and unknown packet checks enabled. Each completed `DoSpawnContext` and received `StartGame`, `ItemRegistry`, `AvailableActorIdentifiers`, `BiomeDefinitionList`, `CreativeContent`, `CraftingData`, `AvailableCommands`, `SetSpawnPosition` and `LevelChunk`. Each opened the inventory, got a `/help` response, sent periodic movement inputs, and received a server movement packet triggered by the new position. There were no unexpected disconnects or decode failures.

| Protocol | Time to world entry | Item entries | Nonempty subchunks | Movement inputs |
| ---: | ---: | ---: | ---: | ---: |
| 827 | 1,551 ms | 1,824 | 32/32 | 36 |
| 844 | 1,604 ms | 1,878 | 32/32 | 35 |
| 859 | 1,467 ms | 1,878 | 32/32 | 35 |
| 860 | 1,206 ms | 1,878 | 32/32 | 35 |
| 898 | 1,557 ms | 1,895 | 32/32 | 34 |

The empty server used 499.20 MiB working set and 425.48 MiB private memory after ten seconds. The earlier build with the same server and world snapshot used 504.71 MiB and 434.26 MiB, respectively. This single pair of observations showed no apparent increase. The test stopped normally with exit code `0`. The original world was unchanged, the three server configuration files were restored byte for byte, and the process and both UDP endpoints were gone.

`magicstar_tests`, 40 Python tests and both generator `--check` runs passed. Offline tests cover the Wave 1 layouts, vanilla actor spawn with newer metadata, block updates at negative Y, item stack requests, air-click item use, release/consume, and rejection of malformed bodies. The packaged DLL and linker output match, SHA-256 `c6797e2fdc2d50cf834603f73598514c53da6ad0585e3533101c4171c1ab7549`.

## Wave 2 coverage and validation

The standard build enables `776`, `786`, `800`, `818` and `819` after the existing startup checks. Shared conversion covers the world and item directories, terrain, entities, movement, inventory, stack requests, commands, chat, sounds and spawn positions. The earliest clients receive NBT biome definitions (`776`/`786`); `800` through `819` use structured definitions with an optional biome ID. Other version differences include the pre-818 resource pack info and subchunk heightmaps, pre-800 player-list entries, the 776 HUD encoding, movement corrections, actor metadata and inventory options. Packets absent from a target codec are filtered by version. Subclient login (94) remains disallowed by the primary-connection policy. Legacy client movement prediction sync (322) is not forwarded without a verified mapping for the native authority fields. Diagnostic traffic and unsupported camera data are also omitted.

On 2026-11-30, two runs on BDS `1.26.60.6` and LeviLamina `26.60.9` started with zero MagicStar configuration overrides. All 16 legacy protocols reported `stage=ready`. Both runs exercised the five Wave 2 gophertunnel codecs and a Wave 1 `827` regression probe with unknown and invalid packet checks enabled. In both runs every gameplay probe completed `DoSpawnContext`, decoded the startup directories, received 32 nonempty subchunks, sent movement that changed its position on the server, opened its inventory and got a `/help` response. No unexpected disconnect or decode error occurred in those gameplay probes.

| Protocol | Time to world entry (final run) | Item entries | Nonempty subchunks |
| ---: | ---: | ---: | ---: |
| 776 | 1,406 ms | 1,776 | 32/32 |
| 786 | 1,603 ms | 1,785 | 32/32 |
| 800 | 1,428 ms | 1,803 | 32/32 |
| 818 | 1,090 ms | 1,804 | 32/32 |
| 819 | 1,468 ms | 1,805 | 32/32 |
| 827 (regression) | 1,473 ms | 1,824 | 32/32 |

The two Wave 2 runs measured 502.38/424.51 MiB and 499.44/425.84 MiB (working set/private memory after ten seconds idle). The same runner and world snapshot with the Wave 1 DLL measured 501.95/426.63 MiB. These samples show no material increase. Both runs stopped normally with exit code `0`, restored the three configuration files byte for byte, left the original world and test snapshot unchanged, and released both UDP endpoints.

`magicstar_tests`, 42 Python tests, the two generator `--check` runs and the Windows x64 Release build passed. Offline regressions cover the startup layouts, reversible item mappings, exact vs. terrain-only block projection, subchunk heightmaps, movement correction, inventory options, sound IDs and malformed bodies. The packaged DLL and linker output match, SHA-256 `633a14f3f80b0561fccbc0943d2a498293c90d4d41370297f87fa3d30c4f8431`.

### Camera presets

For packet 198 the adapter reads every native field before publishing a list. It keeps the original preset order and projects optional fields by target layout. View offset and radius start at 712, rotation speed, snap and entity offset at 729, rotation limits and continued targeting at 748, tracking radius at 766, yaw limits and aim settings at 776, and control scheme at 800. Protocols 748 through 800 also require an absent alignment marker before the aim settings. A starting rotation or inherited rotation with a parent still prevents projection. Protocols 924 and 944 accept only an empty spline directory through the shared 975 converter.

A two-preset fixture decoded and re-encoded byte-for-byte with the matching Go codecs for the 16 registered 1.21 protocols and 924, 944, 975 and 1001. The fixture omitted the optional aim target mode because these Go versions model it as a 32-bit field. The C++ test separately checks the native one-byte enum. This validates packet layout, not in-game camera behaviour.

### Windows login and player lists on registered 1.21 protocols

On BDS `1.26.60.6`, the native decoder and login handler both check the Windows platform. For the 16 registered 1.21 protocols MagicStar presents deprecated UWP as Win32 during the matching native read and request validation. The signed request stays intact. Each protocol keeps its existing login envelope and disconnect reasons. This platform mapping cannot supply a missing identity token or establish that BDS accepts a historical login envelope.

When a native player list contains UWP entries, the writer serializes a private copy with those entries projected to Win32. Modern recipients use this copy. The 1.21 adapter restores UWP platform values by entry index while preserving real Win32 entries and removal order. Lists without UWP entries need no copy. Already serialized packet bodies do not expose native list fields.

On the same backend, the native AddPlayer writer stops after the device ID for a UWP player. A synthetic player with device ID `device` produced 94 bytes for UWP and 98 for Win32. MagicStar appends the missing little-endian platform field to a private body and validates the full player packet before sending it through the recipient's adapter. Registered 1.21 recipients get 7 and newer recipients get 8. The startup fixture compares the entire result with Win32 serialization for empty and nonempty device IDs, checks that the source stays unchanged, and excludes already wrapped packets from a second repair.

Protocols through `786` omit the four colour bytes on each added player. Protocols starting at `800` receive the colour in little-endian order before the trust list. Startup checks each layout independently and compares the modern projection with a native Win32 fixture. The unit tests cover scoped Windows reads and mixed add/remove runs. Retail login evidence below applies only to the listed clients.

On 2026-12-12, retail clients reported as 1.21.93 and 1.21.131 reached `Player Spawned` with online authentication enabled. The server recorded protocols `819` and `898` respectively. These sessions used the Windows login fixes before the configuration changes. On 1.21.131 the player reported missing enchanting options, unavailable middle-click block picking and a disconnect after saddling a horse.

On the 0.2.1 configuration build, a local offline `898` probe spawned, received 1,895 items and 32 nonempty subchunks, moved, opened the inventory and ran a command. The same checks passed with the older 1.26 adapters disabled. Putting `898` in `compatibility.disabledProtocols` resulted in an outdated-client response before login.

### Protocol 898 gameplay

On an isolated BDS `1.26.60.6` server with LeviLamina `26.60.9`, the offline protocol `898` Go client reproduced a disconnect on 0.2.1 after opening a tamed horse's inventory and moving a saddle to equipment slot 0. BDS omitted the optional container name on `InventorySlot` (50). The old adapter rejected this update. The new one writes the same unqualified name as the window's inventory snapshot when a regular window has neither a container name nor a storage item.

The development DLL passed four separate runs with strict packet decoding:

- The horse inventory showed the saddle in slot 0, the stack request succeeded and the horse's saddled flag changed. Direct interaction while holding a saddle also succeeded. BDS confirmed the horse had a saddle in both cases.
- The enchanting table sent three choices. The client selected one by its server-issued recipe ID. After closing the table, a fresh inventory snapshot contained the enchanted diamond pickaxe with the stack ID returned by BDS.
- A creative-mode `BlockPickRequest` (34) for a gold block put that block in the hotbar. The server confirmed the item independently.

These are protocol tests. The 1.21.131 retail UI and mouse input still need an in-game check on the updated build.

### Enchantment options and selections

The 16 pinned stable 1.21 codecs and 924/944 (gophertunnel v1.54.0/v1.55.0) read the cost in packet 146 as VarUInt32. The 2225 sender uses one byte. All targets preserve the LE32 slot, three groups of byte pairs, display string and VarUInt32 recipe network ID. Stable clients before 898 support the mace enchantments through Breach (40). 898 and later include Lunge (41). See the [1.21.130 stable release](https://www.minecraft.net/en-us/article/minecraft-1-21-130-bedrock-changelog) and [Bedrock numeric enchantment table](https://minecraft.wiki/w/Bedrock_Edition_data_values#Enchantment_IDs). An unsupported enchantment rejects the complete option list. The server still owns the recipe and the resulting inventory transaction.

The independent codecs decoded and re-encoded the projected empty, single and three-option bodies, plus three CraftRecipe selections per target. The 2225 codec also consumed the source and converted requests. This checks wire identity and complete consumption, not the retail UI.

### Legacy item registry order

The same 2,080 vanilla entries can appear in two known 113,566-byte orders on 26.60.6. Before applying any target-specific mapping, the adapter validates the input digest, reorders the alternate packet's original record views and verifies the whole reconstructed packet against the canonical SHA-256. This covers both embedded StartGame tables and the separate inventory registry. Both inputs produced byte-identical outputs per target on all 16 stable 1.21 protocols and 924/944. Examples include 1,804 entries for 818, 1,805 for 819, 1,878 for 860, 1,895 for 898 and 924, and 1,896 for 944. Equal counts do not imply equal wire bodies across targets.

For a local replay, use the two raw bodies without packet IDs. Keep them outside version control. The checker compares raw records, both output bodies, signed forward/reverse ID lookups, embedded tables and failed conversions with an existing binding.

```powershell
clang++ -std=c++20 -O2 -DNOMINMAX -Isrc -fconstexpr-steps=20000000 tools/protocol_codegen/CheckLegacyRegistry.cpp -o build/CheckLegacyRegistry.exe
if ($LASTEXITCODE) { throw "Registry checker build failed" }
./build/CheckLegacyRegistry.exe $original $alternate
```

To reproduce the order table, compile `tools/generate_p819_native_registry_order.cpp` with C++20, the `src` include directory and Windows CNG. Run it with the two raw item-registry bodies in the order recorded in `P819NativeRegistryOrder.h`. It checks all names, IDs and raw records before emitting the header.

### Wave 2 login formats

The version that changed the envelope is different from the version that introduced the multiplayer token. [The 818 codec](https://github.com/sandertv/gophertunnel/blob/v1.47.0/minecraft/protocol/login/request.go) moves the chain into `Certificate` for 1.21.90. The 800, 818 and 827 Go snapshots still use the same built-in public key for the legacy chain. [gophertunnel's multiplayer-token API](https://pkg.go.dev/github.com/sandertv/gophertunnel/minecraft#MultiplayerTokenSource) dates the new authorization service token to 1.21.100 (827). These boundaries identify wire and service changes; they do not date a Mojang signing-key rotation.

The pinned gophertunnel tags for `776`, `786` and `800` use an outer `{"chain":[...]}` object. For `818` and `819`, the offline encoder puts the chain JSON in `Certificate` and writes `AuthenticationType` and an empty `Token`. In the native BDS comparison, the first group received `NetworkSettings`, reached MagicStar's `prepared` log and disconnected before `native_forward`. The second group reached the original login handler and got `LoginPacketNoCert` (53). For `776`/`786`/`800`, putting the unchanged historical chain and client data into the newer `Certificate` wrapper with an empty `Token` reached the handler too, then got the same reason. Nothing in that control was re-signed.

The successful gameplay runs used the version-matched codecs with a modern offline login envelope against an offline server. MagicStar's production route still changes only the packet's outer protocol number; it neither wraps nor re-signs the identity data. BDS remains responsible for authentication and encryption. These tests do not establish whether the pinned BDS accepts a real Xbox session from those versions, and the certificate-only control is not a server-side authentication fix.

For a new online run on 818 or 819, follow the same `sequence` across the login logs. `prepared` now checks the [two length-prefixed members](https://github.com/Sandertv/gophertunnel/blob/v1.48.0/minecraft/protocol/login/request.go#L264-L273) without decoding either payload. `native_rejected` means MagicStar stopped the handoff, `native_exception` means the original handler threw, and `native_forward` is emitted only after the original handler returns. A return does not establish authentication or spawn. Earlier builds logged `native_forward` before the final connection check.

On an isolated test server, set `MAGICSTAR_P1219X_LOGIN_OBSERVATION=isolated` before launch to distinguish an outer format mismatch from a later failure. For primary 818/819 logins, `outer_shape` emits a fixed category: `chain_only`, `certificate_no_token_field`, `certificate_empty_token`, `certificate_with_token`, `token_only`, `other` or `unobserved`. The `layout` label is just the outer wire discriminator (full, guest, self_signed or legacy), not a sign-in result. The observer skips outer JSON over 64 KiB and never decodes a certificate, token or ClientData. `native_enter` marks the call to the original handler. When `observation_install` reports status 0, a `packet_violation` before that call also reports the numeric SDK error, category and response. The original BDS response is unchanged. If the native read-origin hook is available, a matched failure also logs opaque build-specific source locations; it ignores all native call-stack context and never reads the request a second time. Remove the variable and restart to disable these observations. The normal login path is identical in both modes.

On 26.60.6 the ordinary decoder can report success for a mismatched protocol while leaving the native connection request empty. The manual and Cereal readers both left it empty on the 819 controls. Delaying the version rewrite until the native handler therefore produced LoginPacketNoRequest (52). Keep the canonical protocol on input to the native decoder. Before the Windows login fix, a retail 1.21.93 client reached spawn on its stock online server while the cross-version path rejected the same client before native login with error 22.

The `disconnect` packet and `connection_closed` callback log their original numeric reasons separately. [818](https://github.com/PrismarineJS/minecraft-data/blob/master/data/bedrock/1.21.90/types.yml) and [819](https://github.com/PrismarineJS/minecraft-data/blob/master/data/bedrock/1.21.93/types.yml) end at 121. For [2225 reasons 122–150](https://mojang.github.io/bedrock-protocol-docs/1.26.60/types/disconnect-fail-reason/) the client receives `Unknown` with the native message fields preserved. This changes the error report only.

## Wave 3 coverage and validation

The standard `v0.2.0` build enables `685`, `686`, `712`, `729`, `748` and `766` after startup checks. It sends the older item directory inside `StartGame`, uses NBT biomes, and accounts for changes in resource packs, container identities, inventory and creative directories, item stack requests and responses, movement input, abilities, attributes, riding, potion effects and dimension packets. For `685` and `686`, BDS receives the original initialization and respawn acknowledgements. Only after validating both for the same authenticated player and connection generation does MagicStar supply the single initial loading completion that these clients lack. It does not accept a newer loading-screen packet from these clients.

On 2026-11-30 the Windows x64 Release started on BDS `1.26.60.6` and LeviLamina `26.60.9` with zero MagicStar overrides. All 22 legacy protocols reached `stage=ready`. The six matched Go probes and two regression probes completed `DoSpawnContext`, read the startup directories and chunk data, and opened the inventory and got `/help` output. Each sent movement input; the server confirmed its position change before returning the verification teleport. All eight runs had strict invalid and unknown packet checks enabled, with no decode error or unexpected disconnect.

| Protocol | Time to world entry | Item entries | Nonempty subchunks |
| ---: | ---: | ---: | ---: |
| 685 | 1,433 ms | 1,582 | 32/32 |
| 686 | 1,485 ms | 1,582 | 32/32 |
| 712 | 1,551 ms | 1,685 | 32/32 |
| 729 | 1,427 ms | 1,711 | 32/32 |
| 748 | 1,127 ms | 1,736 | 32/32 |
| 766 | 1,493 ms | 1,776 | 32/32 |
| 776 (regression) | 1,493 ms | 1,776 | 32/32 |
| 827 (regression) | 1,478 ms | 1,824 | 32/32 |

Ten-second idle use was 498.78 MiB working set and 437.96 MiB private memory. The final Wave 2 sample was 499.44 MiB and 425.84 MiB under the same runner, a difference of −0.66 MiB working set and +12.12 MiB private memory. These are individual process measurements. The shared conversion cache budget remains 24 MiB. The server stopped with exit code `0`; the original world and snapshot were unchanged, the three configuration files were restored byte for byte, and no test process or UDP endpoints remained.

The SDK-free C++ suite, 44 Python tests and both generator checks passed. The packaged and linked Windows x64 DLLs matched (SHA-256 `4f496a0762acafc8718b4b7669df87fe03990b4df2cb88c8d0f57bf9959acddc`).

This release targets ordinary vanilla gameplay. Some old door, gate or wall states use a display substitute; those substitutes cannot be used for authoritative block or inventory actions. Legacy Reality gaze input without a verified native equivalent is discarded. The 712 stack response follows the pinned Go codec where references differ; rare 729 dynamic single-slot notifications without a known capacity have no validated projection. The loopback run did not exercise every item, mount, potion or dimension variant.

### Online login on the release build

With `online-mode=true`, the stock `898` and `924` gophertunnel probes obtained official multiplayer tokens and reached the native login handler. BDS returned both `LoginSuccess` and the player spawn status. The separate token-only controls did not reach server negotiation and provide no evidence that BDS accepts or rejects a token-only request.

All six Wave 3 probes produced their original X.509 chain envelope and reached both the MagicStar negotiation and `prepared` stages. None reached `native_forward` or got a login/spawn status or a decoded disconnect reason. This pins the observed failure before the original login handler; it does not identify a cryptographic rejection or prove failure at a particular native field. The six offline gameplay successes used a current offline envelope and do not demonstrate stock online login. No login credentials or signed data were modified. Other 1.21 versions were not included in that online run.

## 0.4.0 compatibility audit (unreleased)

On 2026-12-26, the Windows x64 build of `3c6208e` reproduced strict decoding disconnects on `776` and `786` just after spawning. The pinned Go codecs expect named category groups and a group reference per preset in `CameraAimAssistPresets` (320). A later comparison against stock BDS `1.21.70.03` showed that the `786` reader rejects the official packet too. Use grouped categories for `766` and `776` and flat categories starting at `786`. Only `766` omits the update operation.

See the packet comparisons for [1.21.0–50](bedrock-1.21.0-50-bds-comparison.md) and [1.21.60–124](bedrock-1.21.60-124-bds-comparison.md) for the later measurements and test limits. The online matrix below records historical builds.

On `685` and `686`, the adapter was missing exact equivalents for block names split into separate names in `712`. Mining dirt on `685` removed the block on the server but missed both clients' destruction particles and disconnected the miner on the outgoing inventory transaction (30). The generated table now restores 168 one-to-one mappings using the pinned upgrade rules and the `685`, `712` and `924` palettes. The same lookup applies to terrain, particles and block items. Ambiguous states such as the old default and smooth stone bricks remain excluded from exact projection.

The block table alone did not restore red sand pickup: the diagnostic backend emitted the newer item ID `-949` with state `fc03c553` on a normal inventory transaction, and translating it disconnected a `686` miner. Microsoft-signed BDS `1.21.0.03` sent red sand as item `12`, metadata `0`, block `a6ca8193`; coarse dirt used item `3`, metadata `0`, block `4bda7708`. The adapter now translates these two exact inventory identities without publishing extra item IDs. Incoming equipment and transactions use the claimed block state to select the variant and verify it against the native item. A missing block hash cannot select the variant.

On the inventory fix build (DLL SHA-256 `ecee13092633671e5bd6d298af3b9d1017ff8e99fc23a974c762865efc8b2f39`), two strict Go clients on each of `685` and `686` observed the correct break particle and dropped item for both blocks. The miner picked up and equipped the item, the other client saw the equipped item, and both stayed connected after the inventory update. BDS confirmed that both mined blocks were replaced by air. The same build also passed the basic offline matrix for all 16 stable protocols.

With the corrected build on BDS `1.26.60.6` and LeviLamina `26.60.9`, all 16 stable protocols passed offline spawn, startup directories, terrain, inventory, `/help`, and movement confirmed by BDS. Protocols `685`, `712`, `766` and `898` also passed consumption, hunger updates and delivery of player and mob movement in a two-client fixture. `685`, `686` and `712` entered the Nether, decoded nonempty subchunks and moved there. The native `2225` control disconnected after spawning before a food result, both with and without MagicStar loaded.

In the separate stock online matrix on the same backend, `898` and the `924` control received both login-success and player-spawn status. `685` through `800` reached `prepared` without `native_forward`; `818` through `860` reached `native_forward` but received disconnect reason 53. The same stock `860` probe received both statuses on unmodified BDS `1.21.124.2` with online authentication enabled. That isolates the `860` failure to the cross-version route or its newer backend, rather than a general failure of the probe to authenticate. These are results from pinned Go probes; the earlier retail `819` result above remains separate. The offline matrix does not clear the online release gate.

The stock `685` Go probe also failed against the matching Microsoft-signed BDS `1.21.0.03` with online mode on. The unmodified server returned disconnect reason 46 before login success. This shows the probe's failure does not require MagicStar.

On December 26–27, 2026, a Windows retail client displaying `1.21.0` used the same signed-in account and local address in two serial tests. With online mode enabled, unmodified BDS `1.21.0.03` logged both connection and spawn, and the client rendered the world. With online mode still enabled on BDS `1.26.60.6` and the DLL above, MagicStar logged protocol `685` at `request_forward` and `prepared`; that connection closed about 0.5 seconds later, before the server shut down. The log contained no `native_forward`, connection, or spawn for that attempt. This reproduces the cross-version failure with a real client and leaves the exact rejection point unresolved. It does not establish a signing-key change.

See the [1.21.0 retail online login issue](bedrock-1.21.0-online-login-issue.md) for the reproduction steps, log excerpts, and acceptance criteria.

A separate client-side control used the same account and a fresh, officially issued multiplayer token bound to each connection. With the corrected DLL and native online authentication enabled, all six protocols `818`, `819`, `827`, `844`, `859` and `860` completed encryption and world entry using their matching gameplay codecs. `844` passed an individual rerun after its first attempt stopped before token issuance and BDS negotiation. These controls test whether BDS and the adapter can serve those wire versions with official credentials. They do not show which credentials an unmodified retail client of each version actually sends.

After adding the block-state table, the official-token control again entered the encrypted world for `827`, `844` and `859`. The `818`, `819` and `860` attempts did not obtain the official multiplayer token and did not establish a new backend login result.

## Reproduce the adjacent comparison

Use the checked-out [Cloudburst Protocol pin](https://github.com/CloudburstMC/Protocol/tree/7163a6aedaefbc1d188431ef90ebc703b1138340), a configured Gradle toolchain, Python 3.10+, and a local Go module cache. Run these commands from the MagicStar checkout. The generated report contains protocol facts and fingerprints, with no snapshots of upstream implementation source.

```powershell
$cloud = (Resolve-Path './protocol-inputs/CloudburstProtocol').Path
$inventory = (Resolve-Path 'tools/cloudburst_packet_inventory.gradle').Path
$versions = '685,686,712,729,748,766,776,786,800,818,819,827,844,859,860,898,924'
$goTags = 38..51 | ForEach-Object { "v1.$_.0" }
$goTags += 'v1.51.1', 'v1.53.0', 'v1.54.0'
$goTags | ForEach-Object { go mod download "github.com/sandertv/gophertunnel@$_" }
$goModules = Join-Path (go env GOMODCACHE) 'github.com/sandertv'
$tsv = Join-Path ([System.IO.Path]::GetTempPath()) 'stable-121-packets.tsv'
& "$cloud/gradlew.bat" -p $cloud --quiet --console=plain -I $inventory `
  "-PmagicstarProtocols=$versions" :bedrock-codec:magicstarPacketInventory |
  Set-Content -LiteralPath $tsv -Encoding utf8
python -B tools/protocol_codegen/compare_121_packets.py --cloudburst-tsv $tsv `
  --cloudburst-protocol $cloud --gophertunnel-modules $goModules --check
```

For existing compiled Cloudburst outputs, supply `-PmagicstarClasspath=<classpath-file>` to the same Gradle task. The UTF-8 file contains one platform-separated classpath generated from the pinned `bedrock-codec` runtime classpath.

To check the registry deltas, use a Cloudburst Data Git checkout containing the pinned revisions and the PMMP files named by `PMMP_NAMES` in the generator, saved as `<protocol>-<filename>` from the revisions in `PMMP_PINS`:

```powershell
python -B tools/protocol_codegen/generate_121_registry.py `
  --cloudburst-data ./protocol-inputs/CloudburstData `
  --pmmp-data ./protocol-inputs/pmmp --check
```
