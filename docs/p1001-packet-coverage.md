# Protocol 1001 coverage on the 2225 backend

The standard build includes Bedrock 26.30 (1001) on BDS 1.26.60.6 with LeviLamina 26.60.9. Activation depends on configuration and startup checks. This inventory covers the reviewed routes and known omissions.

The review used [Mojang 1001](https://github.com/Mojang/bedrock-protocol-docs/tree/ba81d713aa983bb6bc26fe662a9934c5de1838a5), [Mojang 2225](https://github.com/Mojang/bedrock-protocol-docs/tree/0879ab5c4c70be1bd520e32a8c49ea4a155616d6), the fixed gophertunnel serializers (`6353c49baf32`, `312cf3a12c0e`) and [Cloudburst Protocol](https://github.com/CloudburstMC/Protocol/tree/7163a6aedaefbc1d188431ef90ebc703b1138340). Equal packet IDs alone do not establish body or runtime ID compatibility.

| Direction | Disposition | Packet IDs and boundaries |
| --- | --- | --- |
| C2S | Bootstrap and world controls | `4/5/69/84/115/323/340` validated during bootstrap; `45/113/312` require a published player. |
| C2S | Existing conversions retained | `8/19/30/31/44/129/135/141/144/147/175`; player inputs check the authenticated primary connection and the expected player identity where the packet names it. |
| C2S | Validated gameplay | `9/27/33/34/35/36/47/48/56/60/62/64/68/75/77/78/92/97/98/101/102/105/109/123/125/131/132/138/139/140/152/154/155/171/177/178/184/185/190/194/306/307/321/322/329/342/350`. Schema-valid variants reach BDS on the current authenticated primary connection. BDS still decides permissions and gameplay. |
| C2S | Player-bound requests | Boss events (74) must match the StartGame unique ID. Skin updates (93) must match the authenticated player's UUID. Both require the announced runtime ID. |
| C2S | Projected requests | Structure edits (90), diagnostics (315) and screen closure (343). A close without a form ID is discarded. |
| C2S | Explicit discard | Unclassified requests including 332 and 354/356/357/358/360 are discarded. Duplicate 1/193 retain the handshake rejection. |
| S2C | Converted | `12/25/32/74/76/85/93/142/180`: player spawn, level effects, armor, boss events, command catalog, transfer, skin, completion of item use and dimension data. Variants without a safe representation are omitted, including block passengers in AddPlayer and gathering transfers. |
| S2C | Preserved after validation | `27/46/47/56/81/82/83/123/124/177/190/300/338` cover actor events, container open/close, block actor data, vanilla mount equipment layouts, resource-pack chunks, legacy sound/event, script/editor notifications, camera instructions and [spline definitions](managed-raknet-lab.md#相机样条与播放指令). |
| S2C | Explicit omission | `16/324/351/353/355/357/359`. `352` keeps its previous policy. The broadcast entry uses the same route selection as the single-send path for the new policies. |

Map updates (67) and scoreboard packets (108/112) share the legacy projection through protocol 1001. Mixed score changes and removals are sent in consecutive action groups. The 1001 adapter also projects armor damage (38), debug markers (164), entity overrides (325) and player location (326). Trade offers (80) retain their order and IDs after item and block validation. Broadcasts use the per-recipient dispatcher for every translated connection.

Offline fixtures cover the packet layouts. Retail client and multiplayer behavior still need verification.
