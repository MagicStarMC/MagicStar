# Protocol 1001 coverage on the 2225 backend

Target: Bedrock 26.30 (1001), BDS 1.26.60.6, LeviLamina 26.60.9. These routes are available in the isolated latest-backend canary. The default build does not enable them. This is an inventory of the reviewed routes, omissions and remaining gaps; it does not certify every packet or variant.

The review used [Mojang 1001](https://github.com/Mojang/bedrock-protocol-docs/tree/ba81d713aa983bb6bc26fe662a9934c5de1838a5), [Mojang 2225](https://github.com/Mojang/bedrock-protocol-docs/tree/0879ab5c4c70be1bd520e32a8c49ea4a155616d6), the fixed gophertunnel serializers (`6353c49baf32`, `312cf3a12c0e`) and [Cloudburst Protocol](https://github.com/CloudburstMC/Protocol/tree/7163a6aedaefbc1d188431ef90ebc703b1138340). Equal packet IDs alone do not establish body or runtime ID compatibility.

| Direction | Disposition | Packet IDs and boundaries |
| --- | --- | --- |
| C2S | Bootstrap and world controls | `4/5/69/84/115/323/340` validated during bootstrap; `45/113/312` require a published player. |
| C2S | Existing conversions retained | `8/19/30/31/44/129/135/141/144/147/175`; player inputs check the authenticated primary connection and the expected player identity where the packet names it. |
| C2S | Validated gameplay | `9/27/33/34/35/36/47/48/56/60/62/64/68/75/77/78/92/97/98/101/102/105/109/123/125/131/132/138/139/140/152/154/155/171/177/178/184/185/190/194/306/307/321/322/329/342/350`. Schema-valid variants reach BDS on the current authenticated primary connection. BDS still decides permissions and gameplay. |
| C2S | Explicit discard | `354/356/357/358/360` have no supported request path. Unclassified requests, including `74/90/93/315/332/343`, are dropped because their identity or variant semantics are unconfirmed. Duplicate `1/193` retain the handshake rejection. |
| S2C | Converted | `12/25/32/74/76/85/93/142/180`: player spawn, level effects, armor, boss events, command catalog, transfer, skin, completion of item use and dimension data. Variants without a safe representation are omitted, including block passengers in AddPlayer and gathering transfers. |
| S2C | Preserved after validation | `27/46/47/56/81/82/83/123/124/177/190/338`: actor events, container open/close, block actor data, vanilla mount equipment layouts, resource-pack chunks, legacy sound/event, script/editor notifications and an empty camera spline list. |
| S2C | Explicit omission | `16/324/351/353/355/357/359`. `352` keeps its previous policy. The broadcast entry uses the same route selection as the single-send path for the new policies. |

Other existing S2C routes keep their prior behavior. The inherited native fallback still needs per-packet review; examples include map `67`, trading `80`, scoreboard `108/112`, mob-property `325` and player location `326`. The historical 26.30.5 chest result applies to its original build. The new routes passed offline codec tests and 26.60.9 Release builds; no real client, server or multiplayer test was run for this change.
