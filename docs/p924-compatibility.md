# Bedrock 26.00 / protocol 924

The adapter targets BDS `1.26.60.6`, LeviLamina `26.60.9`, and native protocol
`2225`. The standard build admits 924 after the native source palette,
StartGame round trip, and shared hook checks pass. Startup then reports
`p924_bootstrap stage=ready`.

During login, MagicStar rewrites only the outer protocol number in
RequestNetworkSettings and Login. BDS sends NetworkSettings and PlayStatus,
handles the unchanged signed ConnectionRequest and both encryption handshake
packets, and decides whether the login is authenticated. The native
PlayerConnect event binds the primary player's identity to the current 924
connection. MagicStar translates the resource-pack exchange, StartGame and
ItemRegistry for that connection. World requests still require the native
player identity and the announced runtime ID.

## Live login diagnosis

The canary reached `p924_bootstrap stage=ready` on BDS `1.26.60.6`. With
`online-mode=true`, two loopback probes both received NetworkSettings and
reached `latest_login stage=native_forward`. The first used the unmodified,
account-free gophertunnel `v1.54.0` Login. Its self-signed certificate chain and
empty `Token` produced Disconnect `6a000000`: the first field is ZigZag `53`,
`LoginPacketNoCert` in the fixed LeviLamina SDK, not reason `106`. The second
used the newer gophertunnel offline request format while keeping protocol 924
and its packet codecs. BDS returned `5c000000` (`46`, `NotAuthenticated`). This
distinguishes the old probe's certificate rejection from the native online
authentication rejection. Neither probe supplied a valid account token. The
canary logs the outbound disconnect reason and connection sequence without
logging credentials or client claims.

The online encoders in gophertunnel `v1.54.0` and `312cf3a12c0e` use the same
ConnectionRequest envelope: a little-endian length and authentication JSON,
then a little-endian length and signed ClientData JWT. The default online
format has `AuthenticationType=Full` (`0`), the same string-valued
`Certificate` containing a chain JSON object, and the supplied OpenID `Token`.
Both references use the token's `cpk` to bind the client key. The older
account-free encoder instead uses `SelfSigned` (`2`) with an empty token. No
wire evidence calls for rewriting signed fields or converting an empty token
into online credentials. The reference comparison does not verify a current
service-issued token from an official 26.00 client, including its validity and
acceptance by the current backend.

BDS refused to start with `allow-list=true` and `online-mode=false`. With the
approved temporary `allow-list=false` configuration, the loopback 924 probe
completed the native encryption handshake, LoginSuccess, resource pack
exchange and `DoSpawnContext`. It received StartGame, ItemRegistry (1,895
items), AvailableActorIdentifiers, BiomeDefinitionList, CraftingData,
CreativeContent and 112 LevelChunk bodies. An explicit SubChunkRequest for an
announced chunk returned four successful non-empty block subchunks. The test
server stopped normally and its three configuration files and previous DLL
were restored byte for byte.

During the first world run, BDS sent SetSpawnPosition (43) with dimension `3`
and both positions set to `(INT32_MIN, INT32_MIN, INT32_MIN)`. That combination
clears the player's respawn point. The converter now preserves that exact
unset value, with each Y re-encoded as the 924 unsigned VarInt. Other uses of
dimension `3` still fail validation. The final loopback probe received the
expected 43 body and completed world entry again.

## Native 26.00 evidence

The reference is BDS `1.26.0.2` for Windows x64. The extracted executable's
Microsoft Corporation Authenticode signature was valid. Both capture files
matched their pinned digests; their recorded checksums, base version and 1,905
decoded item declarations also agreed. The raw-wire sample was checked
independently of those declarations.

| Artifact | SHA-256 |
| --- | --- |
| Official server ZIP | `b87522673ba9e94416b4e9f064e944e925f80558d7b50e249c026d35b479b84b` |
| Signed `bedrock_server.exe` | `a97c2acd61d7f00021de491f5d355d79b5e7067b04886cfdc611a6b9db69d65a` |
| Raw wire capture | `f7655c7e20ccb77fd58eddaf532f22f0b7cff482c8b3400d4225816c4b040510` |
| Repeat capture | `038eedb3b97ebf1892bb0fcad951fd65bd5b6cfcb97615416fbb0c177adaa724` |

| Native body | Cross-check |
| --- | --- |
| StartGame (992 bytes) | Cloudburst 924 consumed and re-encoded the native and projected bodies byte for byte. Both use checksum `8540414686134888609`, base game version `*`, hashed block IDs and the same present-empty join layout. The projected body preserves the source world's coordinates and disables client-side generation by design. |
| ItemRegistry (106,027 bytes) | All 1,905 names, IDs, component flags and versions match the pinned public declarations. The published 1,895-item intersection also matches the native typed NBT after mapping 584 IDs that differ from 2225. Ten `minecraft:item.*_door` aliases present only on the 924 side are not published or accepted by the plugin. |
| AvailableActorIdentifiers (8,777 bytes) | Identical to the directory shared with 944 (135 entries). |
| Four LevelChunk bodies | Uncached, limited subchunk-request mode. Each carried 24 biome storage layers and no inline block subchunks. These packets confirm the envelope and biome layout. |
| Four native SubChunk entries | An explicit post-spawn request to BDS `1.26.0.2` returned four non-empty v9 subchunks. All 38 palette slots (21 distinct block hashes) matched the pinned public 924 palette. This checks sampled terrain; there is no full native assigned-palette dump. |

## What changes from 944

| Area | 924 behavior |
| --- | --- |
| Packet IDs | 340 ResourcePacksReadyForValidation, 341 LocatorBar, 342 PartyChanged, 343 ServerboundDataDrivenScreenClosed, 344 SyncWorldClocks and 345 ClientboundAttributeLayerSync are absent. They are omitted or discarded by direction; 353–360 remain excluded. |
| Coordinates | Legacy `BlockPos` has unsigned VarInt Y with signed X/Z. The route rewrites StartGame spawn, both PlayerAction positions, UpdateBlock and UpdateBlockSynced, subchunk block updates, BlockActorData, BlockEvent, SetSpawnPosition, ContainerOpen, OpenSign and PlaySound. Subchunk center vectors and PlayerAuthInput block-action vectors keep signed XYZ. |
| Item use | InventoryTransaction and embedded PlayerAuthInput item use omit the cooldown byte. Native receives the legacy default `0`. Containers 64–66 are excluded from inventory and stack traffic. |
| Optional join | The present StartGame join envelope contains one absent inner field rather than the three optionals of 944. Nonempty gatherings, store or presence data are unsupported on this vanilla path. |
| Sound and particles | The 944 growth additions at sound IDs 597 and 598 and particle IDs 99 and 100 do not exist in 924. The bounded event and sound routes do not forward them. |
| Other codecs | Cloudburst replaces serializers for camera instruction and spline, two UI packets, input locks and VoxelShapes. Those features are outside the 924 route. Go also reports related helper/editor changes; a changed file is not necessarily a changed wire body. |
| Registries | All 15,845 shared block states, 1,905 item identities and their typed component data agree in the pinned public copies. 944 adds `minecraft:golden_dandelion` (block `0xd2c57059`, item `-1091`). The 135-entry entity directory is byte identical. |

The two versions share the 944 resource-pack exchange, StartGame world
validation, registry publication, dimension and biome handling, uncached
terrain, actor and movement handling, equipment, item and recipe catalogues,
inventory and stack traffic, command projection, chat, roster, skin, and
supported sign and event paths. The target registry binding belongs to its
connection generation and is checked again before inbound traffic is handed to
the server. New metadata and unknown outbound sign fields or command overloads
can be filtered individually by the shared converters. An unavailable flower
uses an air display alias; item, sound, event and inbound interaction mapping
never recover a source identity from that alias. The server owns authentication,
permissions, and all world and inventory updates.

Village trades, non-sign block-entity conversion, custom registries, client-side
terrain generation, optional camera/UI data, and unsupported event, sound and
input variants remain outside this slice. The original capture was from an
unauthenticated probe on the native 924 server. The live diagnostic confirmed
canary startup, offline world entry and native rejection of unauthenticated
online requests. Successful Xbox-authenticated login, official client
rendering and mixed-client behavior remain unverified.

The pinned Cloudburst 924 codec fully decoded and byte-for-byte re-encoded
146 converted bodies: one retained native 2225 StartGame, 16 native inventory
contents, one command catalogue fixture, 64 LevelChunk and 64 SubChunk fixture
bodies. The StartGame spawn Y (`32767`) and production checksum were also checked
against the native reference. The pure C++ suite independently
covers negative block Y, absent and present-empty StartGame join information,
legacy item-use cooldown, container bounds and unsupported IDs.

## Reproduce the registry and protocol comparison

Run `tools/protocol_codegen/compare_924_944.py` with `--cloudburst-data PATH`
and `--cloudburst-protocol PATH` pointing to existing Git checkouts, and
`--go-924 PATH` and `--go-944 PATH` pointing to the `minecraft/protocol` directories
in gophertunnel `v1.54.0` and `v1.55.0`. Use `--check` to verify the compact
header and [JSON comparison](../tools/protocol_codegen/generated/924-to-944.json).
The tool reads pinned Git blobs and local Go files; it does not fetch or change
the inputs. The packet report distinguishes new registrations from overridden
serializers and from Go file changes. The detailed 924 wire rules were reviewed
against pinned Cloudburst codec inheritance and the Go/Mojang references. The
existing Mojang IR emitter has no complete 924 JSON snapshot to ingest.
