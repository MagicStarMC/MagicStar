# Changelog

All notable changes to MagicStar are documented here. The format follows
[Keep a Changelog](https://keepachangelog.com/en/1.1.0/).

## [Unreleased]

### Added

- All seven 1.1.0 backends now accept the eight stable Bedrock 1.20 protocol groups over RakNet. Server owners can disable individual protocols or the entire series.
- A separate LeviLamina 1.4.4 build for BDS 1.21.93.1 accepts 1.21.90 clients (818) alongside native clients (819).
- On BDS 1.21.132.3 and 1.26.10.4, the optional NetherNet listener can bind to a LAN interface and advertise a static public IPv4 address. Online authentication remains mandatory and BDS controls the allowlist. The 26.20 listener remains local.

### Fixed

- Managed RakNet on 26.32, 26.40, 26.51 and 26.60 now follows the server player limit up to 128 transport slots. Reconnecting clients wait for all matching native routes to retire.
- Preserve native-only configurations when upgrading from 1.1. New configurations carry a schema version.
- Project the 1.21.93 disc as a display-only unknown item for 818 inventory, equipment and dropped stacks.
- Restore 1.20 chain, hanging sign, lightning rod and banner pattern recipes and the spreadplayers directory entry. The 589 command directory retains the terminal execute run form.

- Restored leatherworker and mason offers on 1.20 clients by translating turtle scute names and block states inside trades. The [development report](docs/development-1.2.md) covers retail purchases, crafting, reconnections and the limits of the same-machine network tests.

## [1.1.0](https://github.com/MagicStarMC/MagicStar/releases/tag/v1.1.0) - 2026-12-29

### Added

- Windows x64 packages for LeviLamina 1.9.9 (BDS 1.21.132.3) and 26.10.14 (BDS 1.26.10.4) bring the shared protocol core to seven servers.
- On those two builds and 26.20.7, a 26.70 client on the same PC can join over NetherNet while the server keeps native RakNet. This optional listener requires online authentication, an allowlist and an explicit loopback address. It is disabled by default. See the [configuration guide](docs/multi-backend.md#开启双入口).
- The [release report](docs/releases/1.1.0.md) separates the 168 offline replay routes from mixed-probe and retail sessions. The Windows packages still include all runtime tables.

### Fixed

- Translate the 1.21.132 text type names used on the wire and the older locator bar size field for modern clients. These discrepancies interrupted mixed sessions during gameplay.
- Convert movement prediction reports in both directions. Older hosts could disconnect 26.70 players with a packet read error after a new villager appeared.
- Give players up to 30 seconds for transport setup while confirming the local server on first join. Keep identity verification and login timeouts separate.
- Reduced allocations for movement and subchunk translation and avoided committing unchanged session state. See the [packet benchmarks](docs/performance-1.0.md) for the measured workloads.

## [1.0.0](https://github.com/MagicStarMC/MagicStar/releases/tag/v1.0.0) - 2026-12-28

### Installation

- Each Windows x64 ZIP now includes its runtime libraries, 98 block definitions and the five early item component tables. No capture, source checkout or data generator is needed for installation. Select the package by the exact LeviLamina version in the [installation guide](docs/multi-backend.md).
- First startup writes defaults. Upgrades preserve the existing configuration, operator identity and individually verified local table overrides. Invalid overrides fail validation.

### Shared worlds

- LeviLamina 26.32.0, 26.40.6 and 26.51.9 now accept managed RakNet and NetherNet in one BDS world on a common player port. The default is the BDS port plus two. LeviLamina 26.60.9 keeps its shared BDS port. The 26.20.7 package remains RakNet only.
- Added server list fallback for empty announcements, binding diagnostics, per-connection routing and reconnect checks. Dual ingress requires online authentication and the BDS allowlist. Each managed RakNet listener has two slots.

### Verification

- Replayed 8,892 packet steps across 120 routes. One account completed 18 authenticated joins across nine client and server combinations. The mixed RakNet and NetherNet sessions used separate loopback probes. Two simultaneous retail accounts and public network traversal remain untested.
- See the [1.0.0 report](docs/releases/1.0.0.md) for the transaction retry, the 26.20 performance warning and outstanding metadata checks.

## [1.0.0-pre.1](https://github.com/MagicStarMC/MagicStar/releases/tag/v1.0.0-pre.1) - 2026-12-28

### Project milestone

- Five Windows x64 builds now share one protocol translation core. Select the ZIP for LeviLamina 26.20.7, 26.32.0, 26.40.6, 26.51.9 or 26.60.9. Each build checks its own BDS image and runtime. See the [installation guide](docs/multi-backend.md) for the required local definitions.
- Replaced the experimental host-specific packet dispatchers with shared rules for 24 client protocols. Each connection owns its window, requests and item mappings. Returning inventory waits for the new session's registry.
- Added NetherNet discovery for 26.32, 26.40 and 26.51. These targets run one transport at a time. 26.20 has no verified NetherNet listener. The managed RakNet companion remains specific to 26.60.9.

### Verification

- Recorded 120 replay and probe combinations, nine authenticated game-client combinations and five mixed-protocol sessions lasting at least five minutes. The [report](docs/evidence/multi-backend/README.md) distinguishes real clients, synthetic probes, original BDS comparisons and blocked checks.
- The preview carries the tested DLLs. Packaging changes, missing historical version metadata, the 26.70 executable signature result and the 26.20 tick-time regression are documented in the [milestone record](docs/releases/1.0.0-pre.1.md).

### Fixed

- Restored the fixed-width container fields for 1.21.20 inventory responses. Corrected actor movement flags and player lists for early Windows clients. The same trade sample now matches the original 28-byte response on all five hosts.

- Use grouped aim-assist categories for Bedrock 1.21.50–1.21.73. This fixes a preset decoding disconnect on 1.21.60–1.21.73 and lets 1.21.50–1.21.51 receive compatible replacement presets. Protocol 800 and newer keep their flat layouts.
- Restore exact mappings for 168 block states on Bedrock 1.21.0–1.21.3, including dirt, coarse dirt, and red sand. Terrain, break particles, and inventory packets use the same block-state mappings. Digging ordinary dirt no longer drops the break particles or disconnects on the resulting inventory transaction.
- Preserve red sand and coarse dirt when 1.21.0–1.21.3 players mine and collect them. The original client uses the ordinary item ID and a distinct block state for each variant.

## [0.3.3-exp.p120.8] - 2026-12-25

- Added a separate loopback plugin for BDS 1.21.132.3 and LeviLamina 1.9.9. A Bedrock 1.20.40 player confirmed normal gameplay in the Overworld.
- Translate login envelopes, terrain, movement, inventory and recipes for the legacy client. Native BDS handles authentication and transactions. Other 1.20 profiles have offline coverage only.

## [0.3.3-exp.p120.7] - 2026-12-24

- Added an opt-in loopback RakNet path for Bedrock protocols 622, 630, 649, 662 and 671. Protocols 622 and 630 use fixed DEFLATE for their first compressed batch.
- Reclaim idle experimental login slots after the pending session expires. Check the connection generation before closing a peer.

- Added three transparent 16×16 pixel-art SVG icons for the project mark, multi-client routing and terrain conversion. See [the icon guide](docs/pixel-icons.md).
- Documented the 1.20.40–1.20.80 loopback experiment as separate from the 0.3.2 release. The experiment remains disabled by default and does not claim retail-client login or world-entry support.

## [0.3.2] - 2026-12-19

- Correct legacy inline LevelChunk headers, restore enchantment options and accept both verified vanilla item registry orders. Validate eight-bit palette indices with an unsigned maximum.
- Resolve failed StartGame reservations without disturbing replacement connections.
- Show the BDS roster and capacity in RakNet discovery while retaining two managed slots. Check for the companion DLL when dual transport is enabled and clarify single-transport requirements.
- Package older backends using their own pinned release versions.

- Accept public IPv4 RakNet peers behind port forwarding and allow explicitly selected local public IPv4 interfaces. Keep loopback as the default, with online authentication and the allow-list required.
- Avoid a timer allocation on each incoming batch when the native reader has capacity. Preserve the five-second backpressure timeout. Reduce repeated connection identity lookups for two-player sessions.

## [0.3.1] - 2026-12-18

- Added opt-in managed RakNet alongside native NetherNet on the same server port and level. The secondary listener supports loopback or a private IPv4 interface, with two RakNet slots. BDS retains online authentication, the allow-list and encryption.
- Isolated reconnects by connection generation and checked recipients before publishing world, inventory, equipment and command updates. Improved cross-version shield, dimension and player synchronization.
- Ship the matched transport DLL and license notices with the Windows x64 mod. Stop the server before upgrading. See [setup and limits](README.md#开启双入口).

## [0.3.0] - 2026-12-13

### Added

- Verified authenticated NetherNet login and spawning with the Windows 1.26.70.3 retail client on BDS 1.26.60.6, using the identical DLL shipped in the default package.
- Added separate Windows x64 targets for LeviLamina 26.32.0, 26.40.6 and 26.51.9. Only the RakNet primary-player protocol 2225 path is targeted on these older servers. See [the build and validation matrix](docs/backend-candidates.md) before selecting a package. The 26.51 package is experimental. The 26.40 and 26.32 targets are source-only.
- Added fixed-profile packaging checks, SDK-free session tests and a reproducible projection benchmark. The source export excludes private runtime inputs.

### Fixed

- Preserved native authentication sequencing, handled an optional empty resource-pack acknowledgement on the 26.32 target and checked delivery before advancing session state.
- On the default server, fixed inventory action lengths when a converted field changes size, rejected invalid map dimensions and handled additional protocol 1001 packets.

### Performance

- Narrowed four block-state searches with a 32 KiB index and reduced 4-bit subchunk validation work. These are local CPU improvements, not a server TPS claim.
- Replaced full-session scans on legacy authentication queries with bounded per-connection checks.

## [0.2.5] - 2026-12-13

### Added

- Added a 26.70 client adapter (protocol `2259`) for LeviLamina 26.60.9. It follows the `1.26` configuration switch. Bedrock 26.65 uses the existing native protocol `2225`.
- The Windows 1.26.70.3 client joined a local 26.60 server over NetherNet with online authentication disabled. See [connection settings and test coverage](docs/p2259-compatibility.md).

### Fixed

- Kept per-player packet translation bound to the NetherNet network ID when the WebRTC endpoint changes during login.
- For Bedrock 1.21.130–1.21.132 (protocol `898`), fixed disconnections when equipping a horse with a saddle, restored enchanting table options and handled `BlockPickRequest` for creative block picking.

## [0.2.1] - 2026-12-12

### Added

- MagicStar creates `config/config.json` on first launch. All built-in adapters are enabled by default after startup checks. Server owners can turn off a whole client family or exclude individual protocols. Existing files are left intact.

### Fixed

- Fixed Windows login and mixed-platform player lists for protocols `818`, `819` and `898`. The same clients now accept either known vanilla item order on BDS `1.26.60.6`.

### Known issues

- On 1.21.131, enchanting and middle-click block picking are unavailable. Equipping a horse with a saddle can disconnect the player.

## [0.2.0] - 2026-11-30

### Added

- Added all 16 stable Bedrock 1.21 protocols, from 1.21.0 (`685`) to 1.21.132 (`898`). Adapters start automatically after the usual BDS image, ABI and protocol checks. The backend remains BDS `1.26.60.6` and LeviLamina `26.60.9` on Windows x64.
- Shared registry deltas and codecs cover terrain, movement, entity and item state, inventory and commands. The translation cache retains its shared 24 MiB default budget.

### Fixed

- Adapted early clients' ability layers, attribute bounds, effect ticks and rider links. Protocols `685` and `686` now complete initial loading after their own initialization and respawn acknowledgements, allowing normal movement.

### Compatibility

- Version-matched offline probes verified world entry, 32 nonempty subchunks, movement, inventory and a command on every 1.21 protocol during its integration wave.
- Stock probes authenticated online and spawned on `898` and `924`. The six historical certificate-chain probes (`685`, `686`, `712`, `729`, `748`, `766`) did not log in on the pinned backend. Online login for the other 1.21 protocols was not verified. BDS still performs authentication; see the [1.21 validation record](docs/bedrock-1.21-protocol-plan.md) for the evidence and remaining limits.

## [0.1.0] - 2026-11-29

### Added

- Windows x64 server release for LeviLamina `26.60.9` and Bedrock Dedicated Server `1.26.60.6`.
- Single-port compatibility for Bedrock 1.26.00, 1.26.10, 1.26.20/1.26.21, 1.26.30, 1.26.40 and 1.26.50/1.26.51 clients, alongside the native 1.26.60 protocol.
- The standard build enables each legacy protocol once its startup checks pass. Install with `lip install github.com/MagicStarMC/MagicStar`.

### Fixed

- Legacy item use and release now accept valid air-click placeholders and preserve native world checks for actual block interactions. Added consumption feedback, command catalogue fixes and improvements to entity, inventory and world synchronization.

### Compatibility

- BDS still performs Xbox authentication, permissions and gameplay decisions. The plugin verifies the pinned server image and ABI before enabling adapters.
- The release targets vanilla worlds. Custom registries, Editor/Education worlds and preview protocols are outside its support scope. Some target clients omit events or presentation features they cannot represent.
- MagicStar is MIT licensed. See the [license](https://github.com/MagicStarMC/MagicStar/blob/v0.1.0/LICENSE) and [third-party notices](https://github.com/MagicStarMC/MagicStar/blob/v0.1.0/THIRD_PARTY_NOTICES.md).
