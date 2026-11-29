# p1001 terrain compatibility with Bedrock 1.26.60

This is a display compatibility policy for the isolated latest-backend p1001 canary.
It does not enable production admission or establish exact equivalence to every old client patch.

## Data and identifiers

- Source: actual BDS 1.26.60.6 hashed native registry, 1,480 names / 23,960 states,
  MSBR SHA-256 `6e4b9e116054552ff2fe4849072ad817e3dd36dc7f8b04ac278f5a2677c9f6ad`.
- Target: [PMMP BedrockData at bdb44a48](https://github.com/pmmp/BedrockData/tree/bdb44a48fb6beffb6e9f6864f06d2232eb62b6a3),
  candidate 1.26.30.31 / p1001, 1,356 names / 16,913 states, canonical NBT SHA-256
  `d10d06a8af1fa062350c6919bc52d8980003ab745bb94920a6b0d9caad49d040`.
- Public cross-check: PrismarineJS [1.26.30](https://github.com/PrismarineJS/minecraft-data/tree/master/data/bedrock/1.26.30)
  and [1.26.60](https://github.com/PrismarineJS/minecraft-data/tree/master/data/bedrock/1.26.60).
  The newer version file identifies protocol 2225. JSON palette indices and block entry IDs
  are not used as network IDs; the generator recomputes typed canonical NBT hashes and
  verifies the actual captured native ID/hash pairs. `minecraft:unknown` retains its reserved ID.

## Same-name states

The existing strict projection has 16,296 identical states and 5,584 unique same-name
typed subsets. New corner, connection and redstone properties are omitted only when the
old state is a unique typed subset. All retained properties keep their types and values.
Zero or multiple candidates fail generation. This slice does not change those rows.

[Cloudburst's 1.26.50 updater](https://github.com/CloudburstMC/BlockStateUpdater/blob/master/src/main/java/org/cloudburstmc/blockstateupdater/BlockStateUpdater_1_26_50.java)
documents new stair corners and horizontal connectivity. Comparing the two public tables
also finds six-way chorus connections, fire connections and redstone wire side properties.
An old block name alone therefore does not imply identical state hashes across versions.

## Missing-name display replacements

All 124 missing names / 2,080 source states must appear in the separate terrain alias table.
Generation refuses missing policy entries, extra entries, invalid discarded-property schemas,
ambiguous target states, changed input pins or changed coverage counts.

| New family | p1001 display replacement | Preserved state / approximation |
|---|---|---|
| 16-color wool and concrete stairs, slabs and double slabs (96 names) | Existing corresponding shapes, materials below | Rotation and half retained; explicit stair corner omitted |
| 17 `poplar_*` wood shapes plus two stripped log/wood names | Corresponding birch shapes | All shared state retained; stair corner and four fence connections omitted |
| Orange/red/yellow poplar leaves | Acacia/cherry/birch leaves | Persistent/update bits retained; colors approximate |
| `straw_bed` | `bed` | Head/occupied bits retained; south/west/north/east converted to legacy direction 0/1/2/3 |
| `icicle` | `pointed_dripstone` | Thickness and hanging retained; attached bit omitted |
| `ice_crystal` | `amethyst_cluster` | Block face retained |
| `red_shrub` | `poppy` | No source state |
| `shelf_mushroom` | `brown_mushroom` | Growth and direction omitted; shape and bounce behavior are not reproduced |
| `disc_press` | `jukebox` | Direction omitted; technical behavior is not reproduced |

Color materials are explicit approximations, chosen to retain the stair/slab shape:

| Color | Material | Color | Material |
|---|---|---|---|
| White | Quartz | Orange | Red sandstone |
| Magenta | Purpur | Light blue | Prismarine brick |
| Yellow | Sandstone | Lime | End stone brick |
| Pink | Cherry | Gray | Polished andesite |
| Light gray | Stone brick | Cyan | Prismarine |
| Purple | Purpur | Blue | Warped wood |
| Brown | Dark oak | Green | Mossy stone brick |
| Red | Red nether brick | Black | Blackstone |

SubChunk palettes and UpdateBlock / UpdateBlockSynced / UpdateSubChunkBlocks share the
terrain lookup. Palette slots, voxel indices, words and suffixes are preserved. Unknown
source IDs still fail; there is no generic air substitution or original-ID forwarding.

Strict inventory/creative mappings remain separate. Every new-name state remains unavailable
there, so a display replacement cannot silently change item identity. Multiple source states
may share a display state; reversing that mapping for placement or transactions is invalid.

The server keeps its actual block. Old-client textures, collision prediction, special block
entity payloads and interaction behavior may differ from the displayed substitute. This
slice covers terrain IDs and update packets; it does not implement all new block mechanics.

## Reported 16-color seats

The user reports playing with 16-color seats. Searches for `seat`, `pillow`, `cushion`,
`pad` and `stool` found no matching registration names in either public palette or the
pinned native registry. All 124 new names have been accounted for above. This result
does not establish absence from the user's game: the actual registered identifier and
content source remain unresolved. No invented seat IDs or mappings are added.

## Validation scope

Deterministic generation, complete mapping coverage, typed property preservation, packet
conversion and V9 voxel checks can be verified offline. Canary/default-off builds are
separate evidence. Client rendering, flying, collision and block interaction require an
actual client session and are not established by those checks.

## Dropped item packet follow-up (2026-11-15)

GUI InitialConnection-90 persisted after terrain coverage. An account-free p1001 probe
verified the actual converted StartGame fields and identified raw AddItemActor15 packets
that could not decode. Packet15 is now included in the selected send route. Its item uses
legacy ItemInstance (signed-varint item ID and block ID, no New-format netID selector),
while inventory retains its separate ItemInstanceNew representation. Metadata-only
projection is shared without appending the entity-property lists used by packets13/39.
IDs, count, extra data, position, velocity and fishing flag are preserved. Unsupported block
items, non-air empty user data and malformed input refuse with output unchanged.

Native populated packet roundtrip/conversion55->53 and existing13/39 guards pass.
The final actual probe decodes six dropped-item packets completely and spawns, then closes
normally and leaves zero players. This fixes a demonstrated packet-format defect; the
original GUI InitialConnection-90 still requires the user's direct Minecraft retest.

## Creative result action follow-up (2026-11-15)

The user can enter the game, but taking a block failed because the legacy request147
contained action19 (CraftResultsDeprecated), which the converter refused. Native2225
requires action20 plus a variant selector and named result-item descriptors. The adapter
now resolves the signed numeric item ID through the live native registry and preserves
aux, count, opaque user data and craft count. Nonzero client block hashes must match the
strict projection of the resolved native item's block. Display aliases are never inverted.
Empty result lists and air results remain unsupported, as do unknown item identities or
mismatched block states. Native server validation of the request is retained.

Independent pinned codec fixtures, full-table boundary checks and native147 roundtrips
pass. A real account-free three-action creative request (47->73 bytes) received status0
and a fully decoded response after opening inventory and using CreatedOutput slot50
and Hotbar slot0. Earlier synthetic context/slot errors are not acceptance evidence.
The user still needs to retest the actual Minecraft UI.


## Placement and mining (2026-11-15)

Creative take-block is user-accepted. Item-use inputs now convert standalone30 and embedded144 interaction34, single stack-request36 and existing block35 actions; hand defaults to main hand, and equipment31 is translated both ways. Nonzero held-item block IDs must equal strict forward projection of the actual native item. Clicked block claims are matched against the owned player dimension on the observed server thread and then projected forward; display aliases are never inverted. An unchanged exact state hash may be retained as the original client claim for native stale-state validation. Original item/transaction authority remains native.

Pinned-codec/native guards pass. An account-free p1001 probe with LoadingScreen End actually placed and mined a stone through embedded inputs; native testforblock confirmed air->stone->air, and the initial-air probe area was cleared. Standalone30 codec/read-write passes, while its separate authoritative-mode probe did not change world; no standalone gameplay acceptance is inferred. GUI acceptance and survival/tool durability behavior await user testing. Test runtime remains isolated offline50520; production remains unchanged.

GUI follow-up: land/water fence placement produced Bat disconnect on the earlier DLL. Animate44 was still unconverted and lacked native Hand; injecting old build swing reproduced the disconnect before placement. Final converter adds main hand0 inbound and uses legacy one-arm display for native0/1 outbound. Same swing-place-mine probe now passes and50520 is updated. This is actual repro evidence for44; user fence/water and survival/tool acceptance remain pending.


Land and water fence verification: unchanged final b041282 DLL passed actual p1001 build/mine swing plus oak-fence placement/removal on isolated50522. Native world queries confirm air->fence->air and water->fence->water, including four adjacent solid blocks that create a connected native fence state. Six initial-air fixture cells were restored; secondary config/DLL restored and server stopped normally. Primary50520 stayed available. GUI retest remains separate from this automated world evidence. Receipt: `local verification records`.


## Actor attack follow-up (2026-11-15)

Placement is user accepted. Packet30 variant3 now converts actor interaction/attack:
retain the unsigned runtime ID, action0/1 and hotbar slot0..8; insert native main hand0;
convert the legacy held item using the same forward item/block identity checks.
Six finite position/hit floats and complete bounded input are required. Unknown actions,
zero/overflow runtime IDs, unsupported items, truncation and trailing input refuse atomically.
Native combat handles the converted packet with its original target and damage rules.

Pinned independent old/new codecs cover96 fixtures and11689 temporary controls; native
interact42->41 and held attack58->56 roundtrip/semantic guards pass. The final isolated
p1001 probe performs ordinary interaction then one empty-hand attack against a freshly
spawned position-matched pig: the opt-in native event/tick observer records health10->9.
The observer never changes or cancels the native event, retains no actor pointer, and
checks the authenticated ingress plus player/target runtime and unique identities.
Failed early probe samples are not acceptance: the harness required regular auth inputs,
a floor under its player and position-matched target selection. No distance-limit claim
is inferred from exploratory creative-mode attacks. Live GUI attack acceptance follows
user testing at127.0.0.1:50520. No project test-source or production/auth changes.
