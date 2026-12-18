# 2225 backend: six legacy gameplay routes

This review covers protocols 924, 944, 975, 1001, 2168 and 2193. Inputs are the pinned public serializers, the installed 26.60.9 SDK, the existing native packet replays, and logs from the 924 and 975 clients. A logged packet number and disposition do not identify the original field values.

| Gameplay | Packet paths checked | Fixes and coverage |
| --- | --- | --- |
| Eat, drink, charge and fire a bow, throw items, block with a shield | C2S `30`, embedded `144`, `36`, `31`. S2C `27/28/29/31/32/142` and inventory feedback. | All six treat ClickAir as having no world block claim, preserve prediction and cooldown when present, and accept the native empty-hand slot sentinel. `Release` and `Consume` keep their separate actions and main-hand defaults. Tests cover standalone and embedded item use in all six. 924 has no cooldown byte. 924/944/975 project completion and Feed using the connection's item binding. 1001 validates and retains its advertised IDs. 2168 and 2193 keep their binding policies. 2193 preserves confirmed stack merge feedback. |
| Fill or empty a bucket, ignite, place and mine, interact with doors, levers, buttons, beds and actors | C2S use-on-block, destroy, use-on-actor, release, player actions, movement block actions and stack requests. S2C `21/25/26/56/124/148/172`. | Block actions still resolve a claimed block with the target projection and the existing native validation. Entity attack and interaction retain their target runtime ID. 924/944/975 retain normal server-origin block entity NBT and project sign text separately. 924 converts negative block Y to its unsigned wire representation. Client block entity edits keep their existing checks. The 1001/2168/2193 level event path now handles the no-sound block destruction particle, with the strict block projection. |
| Move, sneak, sprint, swim, ride, respawn and switch dimensions | C2S `19/27/36/45/113/144/312/322`; S2C movement correction, actor links, `36/43/45/61/81/161`. | 924/944/975 send the shared dimension acknowledgement and the validated mount equipment layouts. The 924 acknowledgement converts both Y positions. The 1001 prediction report retains its twelve floats and validates its 130-bit actor flags. 2168/2193 keep existing prediction handling. The three older protocols use nine floats, so their prediction reports remain discarded. Valid movement and item input have separate routes. Only self Jump enters from `27`; Feed and damage are server notifications. |
| Hotbar, containers, inventory, crafting, creative and villager trading | C2S `30/31/47/48/144/147` and the existing workstation routes. S2C `46/47/49/50/51/79/80/81/91/148/199/145` and bound recipe/inventory traffic. | 924/944/975 now send eligible villager offers and mount windows after item publication. Known names and matching embedded block states are required. Offer order, request IDs, prices and native recipe behavior are preserved. Inventory, equipment and recipes still use their existing per-version bindings. |
| Actors, drops, damage, effects, animations and terrain | S2C `12/13/14/15/18/27/28/29/39/40/44/96/111/125/161/174` and actor catalogs. | 1001/2168/2193 remove individually ambiguous or unrepresentable metadata fields and recompute the count. Known fields, properties and supported display tiles remain. 924/944/975 retain their existing entry filtering. Verified shared status effects through ID 37 include Darkness, Wind Charged and Breath of the Nautilus. Freezing ID 38 is still excluded. 924/944 now route shared SetLastHurtBy values. |
| Commands and chat | C2S `9/77`. S2C `9/63/76/79/114`. | The six command-catalog routes distinguish a chained value index from its argument type. Unsupported overloads are removed while supported commands and enum indexes remain. 1001 reuses the 975 command mapping. 924/944/975 now accept known native command versions with player origin and publish valid command output. Chat and roster conversion retain the established per-version routes. |

### Additional survival notifications

The legacy routes accept AddPainting (22) on protocols 685 through 975 after checking both IDs,
finite coordinates, facing and the motif string. Resource pack availability still determines whether
the client has a matching image. ContainerRegistryCleanup (317) starts at 729 and preserves the
order, duplicates and optional dynamic IDs. The maximum container name is 63 through 924 and 66
on 944 and 975. MovementEffect (318) starts at 748 and carries only GlideBoost on these targets,
with a signed duration and a full 64-bit tick. Unsupported notices are omitted individually.

## Logged omissions and remaining boundaries

| Direction and packet | Disposition |
| --- | --- |
| C2S `30` on 975 | `transaction_unsupported` confirms a translation failure. The old ClickAir world lookup is a reproducible cause. The live log did not retain the body needed to prove its exact failing field. |
| S2C `56/76/96` on 924 and `76` on 975 | Ordinary block entities, command catalogs with a valid chained argument type and shared last-attacker notifications now have applicable routes. Malformed bodies, unknown target actors and unrepresentable command overloads remain excluded. |
| S2C `25/123/124` on 924 and 975 | These families are routed. The log lacks the event or sound selector. Unknown sound names, unmapped block states and unverified event data still omit the individual audiovisual notification. `124` has checked sleeping-player and explosion bodies. No opaque event payload is substituted. |
| S2C `65/201` on 924 and 975 | `65` is legacy telemetry and `201` is an optional LeviLamina registration notification. These sends remain omitted for the oldest paths. Gameplay handlers are independent of them. |
| S2C `316/320` on 924 and 975 | Clear is independent of presets. Named settings require a previously submitted preset on the same connection. Unknown targets, nonempty tags and families prevent publication. See the [aim assist checks](managed-raknet-lab.md#辅助瞄准). |
| S2C `198/300/338` on 924 | The preset adapter handles representable definitions. Camera instructions keep inline curves. A named lookup is omitted while other operations remain. See the [camera checks](managed-raknet-lab.md#相机样条与播放指令). |
| S2C `337/344` on 924 | Voxel shapes now end at the name table after source validation. See the [wire checks](managed-raknet-lab.md#260-方块形状同步). World clock sync is absent. |
| S2C `351` on 924 and 975 | Furnace preferences have no equivalent in these targets. Regular furnace containers and their inventory updates use the normal routes. |
| C2S `322` on 924 and 975 | After authenticated spawn, 924/944 reports gain the native writer's missing attribute values (1, 0, 1). The 975 layout already has all three. See the [prediction checks](managed-raknet-lab.md#移动预测同步). |

Wire and routing regressions are exercised offline. Real-client confirmation on the updated build still needs eating and drinking through consumption, ranged release, ordinary block and entity interaction, containers and trading, riding, world transitions, and command feedback. Backend startup readiness only verifies the enabled adapters and their startup contracts.
