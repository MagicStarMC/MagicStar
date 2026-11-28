# Offline packet coverage: native 2225 → target 2168

## 阶段 1：固定注册表方向收口

在 229 个共有官方 ID 中，基线的 5 个 `no_declared_route` 方向全部有明确策略。审计依据是固定 Mojang 包 ID、Cloudburst 方向与本仓声明；它不代表每个变体或原生权限均已实测。

| ID 与方向 | 2168 和 2193 策略 |
| --- | --- |
| C2S 27 ActorEvent / EntityEvent | 只转发当前玩家自己的 Jump 通知，要求附加数据为零且无位置。其他事件、非本人目标及错误包体明确丢弃。 |
| C2S 177 ScriptMessage | 完整校验频道字符串和限长消息，二进制消息原样交给 BDS。 |
| C2S / S2C 190 EditorNetwork | 按 Mojang 和先前原生回放校验布尔值、变体名与不透明数据字符串，保持原字节。Go 与 Cloudburst 的 NBT 模型不作为这里的 wire 布局。 |
| C2S 194 GameTestRequest | 检查非负计数、旋转 0–3、布尔值、有符号三轴坐标和测试名，再交给 BDS。 |
| S2C 353 / 355 / 357 / 359 | 旧协议没有匹配状态、切石机选择回显、方块乘客增量和签名音频播放的等价包，序列化前省略。 |
| C2S 354 / 356 / 357 / 358 / 360 | 丢弃源端独有的切石机选择、取消匹配、方块乘客状态、游标拖动和音频注册。357 是服务端状态。 |

新上行只允许当前代次已认证且出生的主玩家；编辑器下行也复核同代主玩家。脚本频道、编辑器模式和 GameTest 权限由 BDS 裁决。无效请求丢弃单帧，不回退到宽松透传。限量日志记录相关方向的丢弃或省略，不记录包体。

2168 的 137 沿用既有双端原生回放支持，包括 Agent 和外链选项；2193 仅发送共同格式。338 在两版继续发送空列表，非空定义明确省略。345 保留各自已验证的属性投影及省略策略。未作真机权限或渲染验收。

## 合并树审计更新

2026-11-23，合并树接入 26.40 Editor 的 StartGame 11 与 ItemRegistry 162 修复。StartGame 仅在关闭成就、`EditorProject` 和 `MatchWorldType` 同时成立时省略值为 1 的迁移标记。Editor 物品表须包含完整普通注册表和已核实的 `editor:map_marker_spawn_egg`。发送时沿用后端 ID 885，并从实际公布的条目建立当前连接绑定。

合并树基线拒绝 8 份 Editor StartGame 样本和 Editor 注册表。更新后 420 份 StartGame 接受样本、11 份拒绝样本及 8,351 项注册表检查全部通过。普通世界输出与参考字节一致，488 条包方向记录与基线一致。两种 Release 构建在固定服务端路径完成登录前验证，退出后恢复隔离配置和端口。回执和回放在 `.tmp/comp-editor-bootstrap/`。Editor 出生及教程的实机证据来自独立分支，此次合并构建的客户端 Editor 玩法仍待验收。

26.40 的 `Block / ClientDisconnection-90` 在测试世界复现时，服务端拒绝了 13 `AddActor`。复制该世界后，诊断版抓到运输矿车的完整 434 字节包体。非零显示方块 ID 位于整型元数据键 16，固定映射中两版均为 `0xdbf44120`。2168 现在仅对已确认的 `minecraft:chest_minecart` 通过该映射处理键 16，保留实体和其他字段。其他实体类型仍使用原有校验。

只修正生成时，同一运输矿车随后在 39 `SetActorData` 再次触发拒绝。诊断版抓到完整的 327 字节更新，运行时 ID 和显示方块均与生成包一致。生成包转换成功后登记当前主连接看到的运输矿车，供后续更新识别。同一连接中的新实体登记覆盖重用身份，实体移除、维度切换及连接结束也清理关联。26.40.5 在原失败世界的独立副本中两次进入并渲染游戏画面。第一次通过传送门后保存退出，服务端确认零玩家；第二次由验证定时器正常结束。日志未出现 13 或 39 拒绝。

26.40 省略匹配状态 353、切石机选择回显 355、方块座位更新 357 和签名音频播放 359。这四个包在序列化前省略，切石机仍由旧客户端按配方网络 ID 发起制作。玩家和实体出生包 12、13 使用共享原生读取器， 保留可表达字段及普通实体连接，去掉方块座位字段。原生 2225 收件人继续接收原包。未适配但确认可省略的通知按此规则维持连接。尚缺客户端侧方块座位呈现验证。

已认证的 2168 主连接在收到 StartGame、物品注册表和出生通知后，会省略以下无法表达的下行变体。ActorEvent 27 仅省略已识别呈现事件中缺少目标解释的数据。CompletedUsingItem 146 要求当前转换已取得物品绑定。CameraPresets 198 要先完整解析，再识别目标版无法表达的继承或初始旋转。已支持的变体依照原路由发送，启动阶段继续执行各自的校验。

2026-11-22 热修复测。26.40 实机在 09:43:26 出生后，同一连接的 25 多次因缺少映射被省略。09:45:21 击杀遥测 65 转换成功，09:45:29 原生服务器仍确认一名玩家在线。09:45:54 离开前没有适配路由拒绝。回执为 evidence-20261122-093253-647251。

进服后的路由兜底对当前已认证、已发送 StartGame 与出生状态、已发布物品注册表的 2168 主连接省略未接通的下行。没有适配器的包无需序列化。已验证的 25、123、124 正常发出，无法表达的效果省略。登录、建世界及注册表继续使用各自的检查。3280 项提取分支检查、三组 C++ 测试、Go 测试及两种构建均通过。

2026-11-22 实机回归。合并版 15919f7 的 26.40 客户端两次完成原生登录和出生。第一次击杀羊时，击杀遥测 65 已通过，然后原生下行世界事件 25 被适配路由拒绝，引发断开。第二次的首个出站拒绝也是 25。测试服回执为 evidence-20261122-091604-231762。热修对格式完整而缺少目标映射的 25 省略单帧，并在当前连接限量记录事件编号、数据和检查状态。已验证映射继续发出。512 个提取收发分支检查和隔离版编译已通过。更新后的隔离服回执为 evidence-20261122-093253-647251。

修正 Login 审计识别，兼容合并后共用的 `InspectLoginPrefix(frame, record.protocol)`。当前接管的主连接初次 Login 仍走原生认证。C2S 94 分屏登录明确丢弃，避免影响同批合法帧，也避免借用主玩家的映射。229 个共有 ID 中仍留有 C2S 27、177、190、194 和 S2C 190 五个方向。已确认 177 与 194 的包体可以解码，但处理权限和行为待验证。190 已通过两版原生包体回放，编辑器变体与权限仍待核验。2225 独有的 353–360 仍需独立行为策略，真机与混合客户端验收仍待执行。

后续独立核对确认，27 的 SDK 注册表声明 C2S，现有服务端行为说明只涵盖实体通知。177 双向使用且包体已有回放，仍需证实发送者与脚本频道的原生授权。190 的 2168 与 2225 原生工厂完整读取并精确重写了四份非空合成包体。两版原生确认是布尔值、变体名称字符串及数据字符串，和三版 Mojang 定义一致。现有 Go 与 Cloudburst 的布尔值加 NBT 模型与原生不同。正式 Editor 变体和模式权限仍需要功能验收。194 的原生测试入口存在，待核对普通玩家、获准测试员及禁用测试系统的行为。

353–360 的历史调查显示，Mojang 将 357 定义为仅由服务器发送，Cloudburst 还注册了上行。匹配状态和取消请求依赖同一张票据，切石机选择索引与配方网络 ID 属于不同字段，签名音频在 2168 缺少等价的普通音效表达。现行策略见上方阶段 1 表。


## Automation and GameTest output, 2026-11-21

89 AddBehaviorTree, 95 AutomationClientConnect and 195 GameTestResults send the original BDS packet to the current primary 2168 recipient. The two native factories created those packets and 194 GameTestRequest. Both native and four reference codecs each rewrote ten supported bodies byte for byte. Both BDS readers rejected four empty inputs.

The 6,912 added mixed-send decisions, 863 ingress body checks, 2,374 ingress route decisions, both builds, four isolated settings exchanges and fourteen offline tests passed. The corpus exercised serialization with a reserved example URI. The audit leaves five C2S and one S2C directions across five common IDs, plus eight 2225-only IDs. Incoming 194 requires native authorization evidence. Actual automation, world behavior and mixed play remain open. See `.tmp/artifacts/p2168-next/automation-tests-20261121/`.

## EDU photos and Code Builder, 2026-11-21

99 PhotoTransfer and 150 CodeBuilder use the primary native send path. The photo contents remain opaque bytes. 171 CreatePhoto and 178 CodeBuilderSource are passed to BDS after StartGame for the current authenticated primary player. The ingress reader checks the eight-byte actor field and two strings for 171, and the three shared byte enum ranges for 178.

Both native codecs, both fixed Go codecs and both effective Cloudburst codecs reproduced all 92 supported bodies. The cases include a 37,120-byte binary photo and all 72 documented Code Builder enum combinations. The 858 body cases, 2,364 receive decisions, fifteen baseline receive scenarios and 4,608 added mixed send decisions passed. Both builds, four isolated NetworkSettings exchanges and fourteen offline tests passed. The audit leaves five C2S and four S2C directions across eight common IDs, plus eight 2225-only IDs. Actual EDU behavior and mixed gameplay remain open. Evidence is in `.tmp/artifacts/p2168-next/edu-creation-20261121/`.

## EDU classroom packets, 2026-11-21

109 LabTable admits StartCombine after StartGame for the current authenticated primary player. The three signed coordinates and shared reaction ordinal are preserved. BDS handles the request and owns the reaction. Lab-table effects, education settings 137, agent responses 181 and lesson progress 183 use the native primary-recipient send path.

The two BDS versions produced identical output for 76 bodies. They preserved 58 inputs byte for byte and identically normalized eighteen agent JSON responses. The fixed 2225 Go SDK matches all 76 native outputs. The 2168 Go SDK matches 74 and both effective Cloudburst codecs match 72. The differences involve the 137 nested agent capability and external link options. Both native versions carry the same optional URL and display-name strings.

The 212 body checks, 610 receive decisions and 9,216 added mixed send decisions passed. Both builds, four isolated NetworkSettings exchanges and fourteen offline tests passed. The audit leaves 7 C2S and 6 S2C directions across 12 common IDs, plus eight 2225-only IDs. EDU classroom behavior on actual clients and mixed gameplay remain open. See `.tmp/artifacts/p2168-next/edu-classroom-20261121/`.

## Inbound connection and diagnostic traffic, 2026-11-21

5 Disconnect accepts the shared reasons 0 through 147 and the complete native message variant. It goes to the native handler for the current primary connection after Login dispatch, including before a player is bound. 155 DebugInfo takes the existing authenticated primary service path. The actor ID and opaque debug string remain intact. Both dedicated-server handlers lack a PacketViolationWarning override. The 2168 receive path discards 156 and continues the batch.

Both native versions and both fixed Go codecs rewrote all 22 accepted fixtures. The effective Cloudburst codecs matched 21 in each version and reject the 32,769-byte debug specimen at their generic 32,768-byte limit. The two native codecs accept that specimen. The 104 body checks, 682 receive decisions, fifteen earlier receive regressions and 283,392 mixed send regression checks passed. Both builds, four isolated NetworkSettings exchanges and fourteen offline tests passed. The audit leaves 8 C2S and 10 S2C directions across 16 common IDs. Eight 2225-only IDs remain. Client-side disconnect and reconnect behavior and mixed gameplay remain open. See `.tmp/artifacts/p2168-next/connection-diagnostics-20261121/`.

## Purchase receipts, entitlement refresh and achievements, 2026-11-21

92 PurchaseReceipt admits complete vectors of up to 10,000 entries on the authenticated primary service path. The bridge keeps the original string bytes, and BDS validates each receipt. Both native readers accept 10,000 entries and a single string of 128 KiB plus one byte. The fixed Go readers apply a generic 1,024-entry cap. Relaxing that cap in the codec probe recovers byte identity. Both Cloudburst codecs reject the 10,000-entry vector and the string above 128 KiB, so the bridge uses the documented and observed BDS limits.

305 RefreshEntitlements is empty in both native versions. Neither pinned ServerNetworkHandler declares an override for it. The 2168 route discards it and continues the receive batch, including before StartGame. 309 AwardAchievement preserves the native signed little-endian ID on the current primary send route.

Both native codecs rewrote twelve accepted fixtures. The 78 body checks, 345 receive decisions, fifteen existing receive regressions and 2,304 added send decisions passed. Both build variants, four isolated NetworkSettings exchanges and fourteen offline tests passed. The audit leaves 11 C2S and 10 S2C undeclared directions across 19 common IDs. Eight 2225-only IDs remain. Actual purchase and achievement behavior and mixed gameplay remain open. See `.tmp/artifacts/p2168-next/commerce-20261121/` and the native captures under `player-services-20261121/`.

## Party and server information, 2026-11-21

342 PartyChanged and 350 PartyDestinationCookieResponse retain their original bodies after checking the 49-byte party ID and 2,048-byte cookie boundaries. They may pass once the current primary player is authenticated and bound, including before StartGame. BDS remains responsible for party membership and the cookie response. The bridge preserves cookies as opaque bytes. Invalid requests are discarded and the batch continues.

346 ServerStoreInfo, 347 ServerPresenceInfo and 349 SendPartyDestinationCookie use the native primary-recipient path. The native 347 configuration uses a nested optional rich presence ID. Both BDS versions and both effective Cloudburst codecs match all 33 fixtures. The pinned 2225 Go SDK agrees. The pinned 2168 Go SDK still expects the legacy three-field presence configuration and rejects four native present configurations. Both native versions encode 349 with the strings `notify`, `optin` and `optout`.

The 56 body cases, 247 receive decisions, fifteen earlier receive regressions, 6,912 added send decisions, both packages, four isolated NetworkSettings exchanges and fourteen offline tests passed. The audit leaves 13 C2S and 11 S2C undeclared directions across 22 common IDs. Eight 2225-only packet IDs still need handling. Real party services and mixed gameplay remain open. See `.tmp/artifacts/p2168-next/player-services-20261121/`.

## Movement directions and level sound, 2026-11-21

The 2168 send path delivers the native `ChangeDimensionAck` value of PlayerAction 36 for the current primary connection. Mojang 2225 describes this server-originated action, and the pinned 2168 Go SDK describes the client's completion acknowledgement under ChangeDimension. The two native enums use value 14. The existing incoming acknowledgement remains on the native player-action path. Other outgoing 36 actions have no documented client notification and are omitted on the 2168 route.

123 LevelSoundEvent now admits the shared sound name and field grammar for the authenticated primary player and forwards the original request to BDS. The shared data policy accepts `-1`, `0` and the verified opaque signed32 field for `splash`. Unproven auxiliary data is discarded. The two dedicated-server SDKs declare no gameplay handler override for 18, 19, 32, 39, 40, 41 or 326. Their ingress IDs explicitly use the existing rejection path, which continues the receive batch after StartGame. The fixed Cloudburst direction declarations remain visible in the inventory.

Both native runtimes and both fixed Go SDKs rewrote 44 fixtures each. All 1,617 incoming body cases, 3,564 receive decisions, fifteen earlier receive regressions, 94,464 added send decisions and 1,185 sound egress cases passed. Both products, four isolated NetworkSettings exchanges and fourteen offline tests passed. The audit leaves 15 C2S and 14 S2C undeclared directions across 27 of the 229 common IDs, plus eight outstanding 2225-only IDs. Real dimension changes, client sound behavior and mixed gameplay remain open. See `.tmp/artifacts/p2168-next/movement-directions-20261121/`.

## World settings, 2026-11-21

60 SetDifficulty, 62 SetPlayerGameType, 105 SetDefaultGameType and 139 MultiplayerSettings use the same request bodies in 2168 and 2225. The bridge validates the documented difficulty, game-type and multiplayer action values, then forwards the original bytes from the authenticated primary player after StartGame. BDS controls whether the request can change a setting. The corresponding 139 Education Edition response uses the current primary connection's native send route.

Each pinned runtime read and rewrote 17 supported bodies byte for byte. The 54 body cases, 210 receive decisions, fifteen existing receive regressions and 2,304 added send decisions passed. Both products built and four isolated NetworkSettings exchanges passed without sending Login. Fourteen offline tests passed. The audit leaves 23 C2S and 15 S2C undeclared directions across 36 of the 229 common IDs. Eight 2225-only IDs still need compatibility behavior. Actual permission effects, Education Edition join codes and mixed gameplay remain unverified. See `.tmp/artifacts/p2168-next/world-settings-20261121/`.

## Graphics and debug presentation, 2026-11-21

130 OnScreenTextureAnimation, 164 ClientboundDebugRenderer, 168 SimulationType, and 331 GraphicsOverrideParameter keep their native bodies. The original four formats matched 66 samples across the pinned runtimes. This includes the native string-valued marker actions and the optional marker, keyframe, vector and player fields.

328 keeps all shared shape and partial-update bytes and removes the newer text line-gap float. The payload tag locates the text even when the shape type is absent or different. Both native runtimes normalize the tested unequal cylinder radii in the same way. The 21 projection pairs use each runtime's actual rewritten bytes. The retail path for 324 is an explicit omission before serialization. Neither pinned native factory can create it and the fixed SDK documents capture as development-only.

All 1,770 body cases, 87,552 added send decisions, both packages, four isolated settings exchanges and fourteen offline tests passed. The current audit leaves 16 S2C and 27 C2S undeclared directions across 40 common packet IDs. Actual client rendering, login, and mixed-session behavior remain open. See `.tmp/artifacts/p2168-next/graphics-debug-20261121/`.

## Attribute-layer synchronization, 2026-11-21

345 forwards layer settings and attribute removals with their original bytes. Snapshot and update records project constants, identical transition operands, and the destination operand of a settled ordinary transition with an empty clock name. The legacy color operand uses four little-endian int32 channels. A mixed update retains the supported records in order. A layer snapshot also retains the layer settings. An update whose only records are unsupported timelines is omitted for the current connection. Other active transitions need a legacy current value or carry named-clock and noise state that the legacy record does not encode. Active transition rendering remains open. Mojang's pinned 2225 packet description marks this feature disabled.

Native 2225 and 2168 respectively rewrote 29 source and 20 target fixture bodies exactly, with another 24 operation and length controls on each runtime. All 2,737 body cases, 94,464 added send decisions, both packages, four isolated NetworkSettings exchanges and fourteen offline tests passed. The audited coverage now has 22 S2C and 27 C2S undeclared directions across 46 common packet IDs. See `.tmp/artifacts/p2168-next/attribute-layer-20261121/`.

## Entity presentation and boss events, 2026-11-21

22 AddPainting, 325 PlayerUpdateEntityOverrides and 339 CameraAimAssistActorPriority use the native serialization for the current primary 2168 recipient. The fixed readers and writers agree on five painting bodies, all four override variants and three priority lists. Both override readers reject a mismatched variant name.

The 2168 BossEvent body carries a player unique actor ID after the boss ID. Downstream notifications insert the native 2168 default player ID of zero. The three client request actions have an explicit omission policy on that send path. Upstream register, unregister and query are admitted only for the currently authenticated primary player. The legacy player ID must match the unique actor ID published with that connection's StartGame. The converter then removes that field and delivers the original boss ID and shared payload to BDS for membership and query handling. Both codecs reject names over 256 bytes and unknown actions, colors and overlays.

The two pinned runtimes each rewrote 43 samples exactly, including 27 BossEvent pairs. The adapter and actual route extractions passed 1,739 incoming body checks, 2,019 receive decisions, 5,209 outgoing body checks and 43,776 added send decisions. The StartGame publication check covers initial, repeated, mismatched and stale-generation identities. Both packages and four isolated NetworkSettings exchanges passed, along with fourteen offline tests. The audit leaves 23 S2C and 27 C2S undeclared directions across 47 common IDs. Real 26.40 boss actions and mixed play remain open. The active desktop client was 26.50 during the final checks. See `.tmp/artifacts/p2168-next/entity-boss-20261121/`.

## Connection and diagnostics, 2026-11-21

Disconnect (5) still goes through the terminal control path in login and closing. For 2168, 2225-only reasons 148–150 become the shared Unknown reason, and the native message variant and its strings are preserved. SimpleEvent (64) and DebugInfo (155) retain their native outbound bodies. Initialized SimpleEvent requests forward from the authenticated primary player. Native handlers own command and world template permissions.

ServerboundDiagnostics (315) preserves the nine timing values and shared array records. Each translated entity report carries absent position and dimension fields. Both pinned runtime codecs use the same system category presence flag, including present-empty. The earlier 2168 layout without that flag failed native replay for populated categories. The 2168 PersonaTextures counter has no 2225 category. Omit it and shift the later counters to their matching 2225 ordinals.

The pinned runtimes read and exactly rewrote 27 source-client and 36 backend samples. The final 1,769 body checks, 1,916 receive checks, 69,120 added send decisions, fifteen ingress regressions and fourteen offline tests passed. Both products built and passed package hash checks. The canary completed four isolated NetworkSettings exchanges. The audit has 27 S2C and 28 C2S undeclared directions across 51 common IDs. Keep ingress 5 and 155 under direction review, since the public purpose is server-to-client and the shared registry and server declarations also allow decoding. Live diagnostics, settings authorization and world acceptance remain open. See `.tmp/artifacts/p2168-next/lifecycle-diagnostics-20261121/`.

## Player controls, 2026-11-21

The authenticated primary-player route forwards 48 PlayerHotbar, 75 ShowCredits, 140 SettingsCommand and 141 AnvilDamage with their original bytes. The credits completion must match the player's StartGame runtime ID. The backend checks inventory selection, command permissions and anvil state.

Both pinned native versions fully decoded and exactly rewrote 22 shared bodies. The 598 body checks and 753 receive checks cover integer and body limits, flags, truncation, credits state and identity, phase, subclients and replaced connections. Fifteen existing ingress scenarios and fourteen offline tests also passed. Both products built and passed package hash checks. The canary completed four isolated NetworkSettings exchanges and stopped with the configuration restored. The current inventory has 29 S2C and 30 C2S undeclared directions across 53 common IDs. Live player-control actions remain open. See `.tmp/artifacts/p2168-next/player-controls-20261121/`.

## Resource packs and client settings, 2026-11-21

191 S2C preserves the native feature names and opaque binary JSON. 323 C2S preserves the two independent graphics and profanity optionals. Empty 340 and valid 323 reach BDS on the current primary connection after Login has been forwarded, including before StartGame. BDS controls pack exchange order. 329 requires the authenticated primary player and admits the shared float, boolean and string variants. BDS resolves the pack and validates the setting. The list variant is exclusive to 2225.

The two native codecs read and exactly rewrote 27 common samples. Both rejected a 129-byte setting name. The 2168 reader rejected the list control that 2225 accepted. Body and route checks cover truncation, option flags and enums, the 128-byte name boundary, login and StartGame phase, subclients and connection replacement. All 729 body, 905 receive and 2,304 new send checks passed. Both products built and passed the isolated settings exchanges. The inventory has 29 S2C and 34 C2S undeclared directions across 57 common IDs. Client resource loading, setting changes and client-side generation remain open. See `.tmp/artifacts/p2168-next/resource-settings-20261121/`.

## Block events, particles and entity presentation, 2026-11-21

The native S2C route now covers 26, 118, 166, 167 and 182. The current inventory has 30 S2C and 37 C2S undeclared directions across 61 common IDs. The five additions use the original objects and the existing recipient and generation checks.

2168 fully decoded and exactly rewrote all 15 bodies written from typed 2225 packets. Samples include signed block-event fields, absent and present Molang maps, wide volume entity IDs, vanilla dimensions, nested component NBT and mixed property values. Both readers rejected a 118 body missing the presence byte. The target replay uses independent fixture lines. It has no client display evidence.

All 11,520 added send cases passed. Both products built and packaged successfully, and the isolated canary answered four NetworkSettings requests. Evidence is under `.tmp/artifacts/p2168-next/world-presentation-20261121/` and `world-presentation-replay-20261121/`.

## Data-driven UI and data stores, 2026-11-21

Added native S2C 330 and 333–336 and authenticated C2S 332 and 343. The pinned direction audit leaves 35 S2C and 37 C2S undeclared directions across 66 common IDs. Both native versions read and rewrote 37 matching bodies in both directions. Packet 330 started from independent wire fixtures. Its variants and recursive values were fully read and reserialized. The other six packets also had typed native writer samples.

Packet 343 uses an LE32 form ID followed by a lowercase reason string. Both native versions rejected the five numeric controls. The 332 validator checks the three value types, names, finite numbers and both counters. Packet 336 retains the native current-before-total tick order. Native S2C routes preserve the original objects and enforce the common batch count, screen identifier limit and texture-shift action range.

The exact route and body tests passed 499 body, 749 receive and 43,776 new S2C cases. Both products built and the isolated canary passed four settings exchanges. Client UI, data-store authorization and script callbacks remain unverified. Evidence is under `.tmp/artifacts/p2168-next/data-driven-ui-20261121/`.

## World editor requests and replies, 2026-11-21

The fixed official and Protocol inventories now have five more C2S declarations (78, 90, 98, 125 and 132) and one S2C declaration (133). This leaves 40 S2C and 39 C2S undeclared directions for 73 common IDs.

Both native versions wrote identical bodies for all 36 pairs and decoded all cross-version bodies. CommandBlockUpdate uses two consecutive strings for its name, with empty filtered names normalized to absent. StructureBlockUpdate uses an explicit optional filtered name in both native versions. The older Go snapshot and the fixed Cloudburst serializer disagree on that field. Both native readers normalize the same 132 seed to the same value. The route forwards original validated request bytes and keeps backend authority. The typed 133 writer preserves the optional Network Little Endian compound and the three common response types.

The extracted validators and routes passed 1,611 body, 3,401 receive and 11,520 added reply cases, and retained the prior receive and locator regressions. The two package hashes matched the builds, and four isolated NetworkSettings exchanges passed. Native request handling, editor permissions and client UI remain unverified. Captures and final receipts are under `.tmp/artifacts/p2168-next/world-editors-20261121/`.

## Player location and locator bar, 2026-11-21

Packets 326 and 341 use the native serializer for the current primary 2168 recipient. The official and Cloudburst audit gained two S2C declarations. Among the 229 common official IDs, 41 S2C and 44 C2S directions remain undeclared for 79 distinct IDs. Cloudburst registers 326 as `BOTH`. Mojang describes server-originated traffic, and the C2S entry remains open for direction verification.

Both BDS versions consumed and rewrote all 538 valid native samples byte for byte. Packet 326 uses outer variant 1 and inner enum 1 for Hide (`01 02`). Both readers reject inner enum 0 on that variant. The pinned 2168 Go writer emits `01 00` for Hide, which explains its seven rewrite differences. The 341 corpus covers all 128 optional combinations for each of the four actions, independent actor IDs, all three vanilla dimensions, packed color and arrays through 40,000 entries. Both Go readers agree with the typed values. The 40,000-entry check uses the SDK reader without its generic slice budget.

The production send branch passed 39,168 extracted routing cases, including secondary subclients, generation changes during inspection, invalid variants and waypoint bounds. The two packages and the isolated 2168/1001/2225/2168 settings exchanges passed. Client locator rendering remains unverified. Receipts are under `.tmp/artifacts/p2168-next/locator-20261121/`.

## Combat telemetry, prediction reports and receive continuity, 2026-11-21

The 229 common official IDs now have 43 undeclared server-to-client directions and 44 undeclared client-to-server directions across 80 distinct IDs. Packet 65 is registered for the client in both Cloudburst versions and packet 322 for the server. Gophertunnel names packet 65 `Event`. Discarding an unsupported frame does not count as a declared packet conversion.

| Direction | Packet | Evidence |
| --- | --- | --- |
| 2225 → 2168 | LegacyTelemetryEvent (65) | 47 cross-version native samples cover all 22 event payload variants, including eight mob kills. The adapter passed 2,377 cases covering target representation, item registry binding and malformed input. Unrepresentable optional notifications are omitted at the sender. |
| 2168 → 2225 | ClientMovementPredictionSync (322) | 159 pairs of native bodies agree on all 131 flag positions and the remaining fields. The validator passed 10,413 calls. A current authenticated primary session may report another predicted actor, including a ridden vehicle. |

The extracted receive hook delivered a valid converted 144 after discarding a bad 322 in the same call. Sixteen scenarios exercise batching, native status propagation, connection generations, player and transport disconnects, and callback reentry. The harness used controlled network services. On the previous release, two official client sessions reached native spawn before the respective failures. New real-client mining and combat observations are pending.

## Ordered bootstrap inventory and service packets, 2026-11-21

The 14:57 retry on primary release `245517d` reached packet 50 after 30. Both preceded the registry. The target route now holds an owning copy of each waiting 30/49/50 packet. An item-free notification can go first. Once an update needs the registry, subsequent inventory follows it. The native 162 send happens before replay. The binding becomes public when the last batch drains. Reentry, replacement, stale selections, subclients, 512 packets and 8 MiB were tested. The 4,578 checks include both registered and deferred replay of 180 native transactions. Stored evidence is `join-services-20261121/queue_receipt.json`.

Seven outbound routes now cover debug positions (16), transfer (85), store offers (91), education links (170), script messages (177), server statistics (192) and agent animations (304). Store redirects allow 0–2 and agent animations allow 0–1. Both pinned native versions and SDK checks agreed on 97 samples for those packets, including 32 gathering combinations. For the 2168 Go SDK the debug-position check used its Vec3 primitive. The separate eight texture-animation (130) samples established a four-byte field only. Client effect identities are open.

595,584 new service routing cases, 309,888 older movement cases, 386,565 prior content checks and 2,352 connection selection/identity cases passed. Among 229 common official IDs, the directional audit now has 88 native and 46 converted/validated S2C declarations, one unreachable in no-cache mode and 44 open. C2S has 39 handled, one deliberately rejected and 45 open. The current and baseline full unit executables both built and first failed on `975 must be enabled`. Fourteen Python offline tests, both product builds and four isolated settings exchanges passed. See `services-native-20261121/native-sdk.json` and `join-services-20261121/service-check/service-summary.json`.

## Official IDs and the pre-registry inventory transaction, 2026-11-21

The two pinned Mojang releases publish 229 and 239 packet IDs. All 229 target IDs are shared. IDs 351 through 360 first appear in the source protocol. Compiling the pinned Cloudburst codecs gives 235 and 245 registrations. The optional audit joins them by numeric ID and preserves differences between each reference. For example, both Mojang releases publish the conditional debug packet 16, which the target Go SDK omits.

| Common official IDs, filtered by Cloudburst recipient | S2C | C2S |
|---|---:|---:|
| Declared direction | 179 | 85 |
| Native send branch | 81 | 0 |
| Conversion, validation or protocol control | 46 | 39 |
| Unreachable after disabling cache (136) or explicitly rejected (135) | 1 | 1 |
| No matching product route declaration | 51 | 45 |

Eight IDs lack both directions, leaving 88 distinct common IDs with at least one open direction. Cloudburst marks some directions more broadly than native game modes use. The tool also distinguishes forwarding a validated empty spline (338) from omitting the validated 351/352 notifications. Run `tools/audit_protocol_coverage.py` with both pinned Mojang roots (`--source-official` and `--target-official`) and the TSV exported by `tools/cloudburst_packet_inventory.gradle` (`--cloudburst-tsv`). The compiled registries and complete audit receipts are under `.tmp/artifacts/p2168-next/movement-controls-20261121/` and `coverage-official-20261121/`.

For packet 30, the actual old and new primary send branches were compiled against the registered native fixture pairs. All 180 registered conversions match the original target bytes. Thirteen bootstrap conversions match independently specified target bytes, 603 failures preserve the output, and 90 secondary-client combinations reject before binding. BDS negotiation on isolated 50524 succeeded for 2168, 1001, 2225 and 2168 in the same process. The original real-client incident predates the candidate DLL. The original capture contained no transaction body. See `join-compat-20261121/join30_receipt.json` and its build and negotiation receipts.

## Movement prediction and input controls, 2026-11-21

Four native S2C notifications now reach the primary 2168 player after connection and generation checks. Both BDS versions emitted identical bodies and read back the original field values in 242 writer-first cases per version. Both fixed Go SDKs consumed and reproduced all 242 bodies. The input-lock category and type enums match across the installed native SDKs.

| ID | Packet | Verified behavior | Native cases per version |
|---:|---|---|---:|
| 157 | MotionPredictionHints | Keeps the runtime ID, X/Y/Z float bits including signed zero, and the on-ground flag. | 36 |
| 196 | UpdateClientInputLocks | Keeps the entire packed `uint32`. The checks include all 32 single bits, combined masks and unlocking with zero. | 39 |
| 318 | MovementEffect | Accepts effects 0–2. Keeps the signed tick duration and the full unsigned 64-bit input tick. | 162 |
| 327 | ClientboundControlSchemeSet | Accepts schemes 0–4, including player-relative strafe. | 5 |

Cloudburst's running 2168 and 2225 registries select the same serializer for each of these packets. Its Java encoders reproduced every native body for 157, 196 and 327. For 318, its serializer writes two unsigned varints. Both BDS versions write ZigZag varints for effect and duration. For example, effect 1 and duration 64 occupy `02 80 01` in BDS and `01 40` in Cloudburst. This produced different bytes for 156 of the 162 effect cases per version. MagicStar calls the native writer and rejects out-of-range effect and control-scheme enum values. [Cloudburst serializer](https://github.com/CloudburstMC/Protocol/blob/7163a6aedaefbc1d188431ef90ebc703b1138340/bedrock-codec/src/main/java/org/cloudburstmc/protocol/bedrock/codec/v748/serializer/MovementEffectSerializer_v748.java#L17-L30) · [Mojang 2168 payload](https://github.com/Mojang/bedrock-protocol-docs/blob/80f5254176d199507f83a22495cb54eeb4352cd5/json/MovementEffectPacketPayload.json) · [Mojang 2225 payload](https://github.com/Mojang/bedrock-protocol-docs/blob/0879ab5c4c70be1bd520e32a8c49ea4a155616d6/json/MovementEffectPacketPayload.json)

From a Cloudburst Protocol checkout at `7163a6aedaefbc1d188431ef90ebc703b1138340`, run the following with its Gradle wrapper. The TSV lists the effective packet class, recipient and serializer for each registered ID. The upstream registries contain 235 IDs in 2168 and 245 in 2225. Of the 235 shared IDs, 20 select a different serializer class. Helper implementations and enum tables can also change within a shared serializer.

```powershell
.\gradlew.bat --quiet --console=plain -I '<repo>/tools/cloudburst_packet_inventory.gradle' :bedrock-codec:magicstarPacketInventory > cloudburst-packets.tsv
```

The MagicStar audit still covers 244 IDs. The four new S2C registrations bring native forwarding to 81 and the absent count to 106. The other S2C counts are 46 handled, 2 optional omissions and 9 unregistered. C2S has 38 handled, 47 absent and 159 unregistered. The extracted selection and send paths passed 309,888 cases covering current and stale connections, disposition, all subclient pairs, enum boundaries and the 1001/2225 pass-through paths. The existing inventory and map suite passed 386,565 checks. These route runs substitute native objects and transport. The isolated canary completed four pre-Login settings exchanges and stopped normally. Client input, movement prediction and camera behavior in a live game remain open.

Receipts are under `.tmp/artifacts/p2168-next/movement-controls-20261121/`. `cloudburst.tsv` contains the upstream inventory, `cloudburst-wire.json` records the actual Java comparisons, `native-sdk.json` records both native and Go round trips, and `routes.json` contains the four-ID coverage change. `build-receipt.json` and `negotiation-20261121-140902-646907/receipt.json` identify the verified canary.

All 14 existing offline Python tests passed. The native C++ test target compiled in a fresh directory and stopped at `975 must be enabled`, the same first failure recorded at the parent commit. The current run is in `unit.json`.

## Vanilla mount equipment and registry order

On 2026-11-21 the 2168 outbound route gained UpdateEquip (81) for the four vanilla slot layouts observed across ten mount species. The validator accepts an unnamed network compound, unique typed fields in any compound order, the original slot and accepted-item order, and named wildcard descriptors. It retains the complete body. Compound extensions, custom slot definitions, repeated fields and unknown names are outside this policy. Both fixed schemas declare the same header and leave the embedded data unspecified. [Mojang 2168 schema](https://github.com/Mojang/bedrock-protocol-docs/blob/80f5254176d199507f83a22495cb54eeb4352cd5/json/UpdateEquipPacketPayload.json) · [Mojang 2225 schema](https://github.com/Mojang/bedrock-protocol-docs/blob/0879ab5c4c70be1bd520e32a8c49ea4a155616d6/json/UpdateEquipPacketPayload.json)

| Vanilla mounts | Equipment slots |
|---|---|
| Donkey, mule, camel, camel husk | Saddle in slot 0 |
| Horse, zombie horse | Saddle in slot 0 and horse armor in slot 1 |
| Llama, trader llama | Carpet in slot 1, resolving to all 16 carpet colors |
| Nautilus, zombie nautilus | Saddle in slot 0 and five accepted armor items in slot 1. The native default marker `minecraft:nautilusarmor` has no enumerated item members |

CloudburstMC/Protocol provides a second wire-format reference at commit `7163a6aeda`. Its codec definitions identify 1.26.40 as 2168 and 1.26.60 as 2225. Its UpdateEquip serializer independently agrees on the two one-byte window fields, signed VarInt size, signed VarLong entity ID and final NBT compound. The Java serializer treats the slot contents as a general compound. The four mount layouts above come from the native entity captures. [2168 codec](https://github.com/CloudburstMC/Protocol/blob/7163a6aedaefbc1d188431ef90ebc703b1138340/bedrock-codec/src/main/java/org/cloudburstmc/protocol/bedrock/codec/v2168/Bedrock_v2168.java#L81-L82) · [2225 codec](https://github.com/CloudburstMC/Protocol/blob/7163a6aedaefbc1d188431ef90ebc703b1138340/bedrock-codec/src/main/java/org/cloudburstmc/protocol/bedrock/codec/v2225/Bedrock_v2225.java#L65-L66) · [UpdateEquip serializer](https://github.com/CloudburstMC/Protocol/blob/7163a6aedaefbc1d188431ef90ebc703b1138340/bedrock-codec/src/main/java/org/cloudburstmc/protocol/bedrock/codec/v291/serializer/UpdateEquipSerializer_v291.java#L18-L32)

Real 2168 entities produced all four complete packets. The 2225 SDK marks its component packet generator unavailable. Both versions produced matching serialized descriptors from their entities, and the 2225 runtime read and rewrote the target bodies. Native Chested flags confirmed the chest events on both versions for donkey, mule, llama and trader llama. Their equipment descriptors and target slot layouts also match their ordinary variants. The actual component emits size 0 in these captures. The adapter retains nonnegative signed-32 sizes, and independent native header controls exercised sizes 27 and 31. The native signed container ID of -1 and the Go unsigned ID of 255 preserve the same wire byte. Each native reader accepted reordered compound keys in all four layouts and its writer restored canonical order. A real source gameplay send, GUI rendering, item transfer and persistence are still open.

Registry publication is scoped to the primary player. In a source-extracted sequence, sending 162 from subclient 0 to subclient 1 previously published the connection's binding. The branch now checks both subclients before registry preparation. A valid primary send publishes only after native send returns and the connection generation is rechecked. The 81 branch requires that binding and uses the common generation check before sending. The sequence tests substitute transport and connection lookup.

| Verification | Receipt under `.tmp/artifacts/p2168-next/` |
|---|---|
| Ten mount components per version, 14 distinct descriptor names, 15 bodies per fixed SDK in the ordinary run | `equipment-final-20261121/native-sdk.json` |
| Four chested species per version, four reordered compounds per version, 19 bodies per fixed SDK in the chested run | `equipment-release-20261121/final-audit.json` |
| 13,814 body checks, 72,576 extracted egress cases and 19 registry/equipment sequences | `equipment-final-20261121/route.json`, `equipment-final-20261121/order-final.json` |
| Original side-recipient publication reproduced before the fix | `equipment-validation-20261121/order-baseline.json` |
| Trade, map/inventory and tracking regressions on the final source | `equipment-trade-final-20261121/receipt.json`, `equipment-content-final-20261121/egress-receipt.json`, `equipment-tracking-final-20261121/receipt.json` |
| Canary and default builds and packages match, four NetworkSettings exchanges, zero Login packets, normal stop and config restoration | `equipment-release-20261121/build-receipt.json`, `equipment-release-20261121/negotiation-20261121-123505-789212/receipt.json` |

The union remains 244 packets. S2C now has 77 trusted native, 46 handled, 2 explicit omissions, 110 absent and 9 unregistered. C2S remains at 38 handled, 47 absent and 159 unregistered. The audit confirmed 81 is the only new route. The early isolated descriptor probe exited with an access violation. Two subsequent captures stopped normally but failed their controller's module-name check because a summon loop reused the expected plugin name. Those runs were retained and excluded. The final controller verified the exact loaded modules and hashes, zero players, normal stops and restoration in both runtimes.

## 2026-11-20: native trade item paths and UpdateTrade80

80 now parses its complete header and network Compound, inspects only `Recipes[].buyA/buyB/sell`, requires advertised named items and verified named Block states, and preserves the complete original body on success. Dynamic `netId`, prices, demand, usage, tiers, order and opaque fields remain intact. Interpreted duplicate keys, malformed fields and unknown references reject the whole packet without partial output. The existing primary sender/recipient, published binding and current-generation exit guard this serialized route.81 remains unadmitted.

Actual source ItemStack save produces23921 nonempty items from all23960 source states. Both native loaders replay them:2225 exactly matches source reload23921/23921;2168 matches projected source reload for22078 advertised rows, including431 rows empty in both runtimes.1409 rows are unadvertised;434 rows from four shared names load empty only on2168. The24 nonempty raw-state differences are also produced by source reload and are shared normalization, not a target projection defect. Native target loading discards new properties and obtains the strict target state; no terrain aliases or inferred state deletion are used.

Independent name construction covers2080registry entries at aux0/7/32767 (6240/version), then replays6228 nonempty source tags in both runtimes.2168 has5853 matching projected loads,303 unadvertised inputs and72 empty-target cases from24 shared names. Those24 experimental names are explicitly unavailable for80. One trip_wire aux differs while the actual block matches strict projection: aux is derived from each version's state layout, so source Damage is retained. Native default-world loader evidence does not prove experimental client behavior or arbitrary custom NBT semantics. All embedded Block versions observed are18168865; other versions remain unavailable.

| Validation | Receipt below `.tmp/artifacts/p2168-next/` |
|---|---|
|23960 state construction,23921/version block replay,6240/version name construction,6228/version item replay|`trade-validation-20261120/native-verification.json`|
|Both native MerchantRecipeList generators, including empty Recipes;10typed observations/version|`trade-extra-native-20261120/evidence-*/capture/report.json`|
|9unique actual80bodies/version, complete SDK consumption and stable typed fields|`trade-validation-20261120/sdk-verification.json`|
|43558 body checks,43558 aliases,12416 actual extracted egress checks|`trade-validation-20261120/receipt.json`|
|Existing content386565egress; tracking6436/126528 and request1830/606208|`trade-regression-20261120/egress-receipt.json`, `trade-tracking-regression-20261120/receipt.json`|
|Canarya591da8d17cf/defaultf762e0291333, source/package/config matching|`trade-build-20261120/build-receipt.json`|
|2168/1001/2225/2168 settings/noLogin, normalstop0/restored/primary unchanged|`trade-build-20261120/negotiation-*/receipt.json`|
|23project test paths/hashes unchanged, formatting/diff and evidence pins|`trade-build-20261120/final-audit.json`|

The initial native capture's controller rejected a dynamic UDP pair64040/64042 because it assumed adjacency. That failed receipt is retained; the server stopped normally and restored. After querying both Windows UDP dynamic ranges, only the new probe controller accepts the observed IPv4/IPv6 pair within49152..65535 without adjacency, retaining exact gameplay ports and module ownership checks. Subsequent runs passed. Fixed SDK NBT key order is not a general exact-byte guarantee; this9-body run happened to re-encode exactly. Egress probes substitute native packets, sender and connection lookup; they do not verify native permissions or trading UI. Current coverage is77trusted/45handled/2omission/111absent/9notregistered S2C,38handled/47absent/159notregistered C2S. Full2168 completion remains open.

ARCH131 subsequently confirmed the trading UI and a native farmer transaction on both 2168 and 2193. The authenticated player carried the first purchase across the version switch and bought another six bread from the same farmer. Both sessions received successful native inventory responses. [ARCH131 acceptance](../process.md#arch131-native-villager-trading-across-sequential-clients)

## 2026-11-20: position tracking request and response

153 now validates Action0..2, the complete signed32 database ID bit pattern and a complete network-NBT Compound under a local1MiB budget before retaining the original body.154 accepts Query0 and signed32 ID through the existing authenticated-primary StartGame/runtime/token/current-generation request group. Tracking IDs are independent of player identity; unknown record keys and the original ID string survive.153 uses the serialized primary-only route and common generation recheck, not a naked trusted-ID admission.

The combined153/154/80 experiment obtains actual2168 TrackingRecord::serialize records (`dim/id/pos/status/version`, ID `0x80000000`) and actual MerchantRecipeList::createTag output on both versions.2225 TrackingRecord::serialize is unavailable and was not invoked. Target190/source181 native observations fully consume, preserve typed fields and exactly rewrite;95 shared cross inputs agree. Both fixed SDKs fully read95 inputs each with matching typed fields. Go NBT map iteration changes first-write tag order (36target/34source nonexact in the recorded run); this is recorded, not called byte-exact. No SDK corrections were needed. Synthetic packet data is separate from actual record/tag generation, and neither establishes GUI or handler behavior.

| Validation | Receipt below `.tmp/artifacts/p2168-next/` |
|---|---|
|Dual-native and SDK field comparison; actual tag-generation scope|`tracking-trade-cross-20261120/verification.json`|
|6436 response bodies/126528 egress cases;1830 requests/606208 ingress cases|`tracking-validation-20261120/receipt.json`|
|Existing content77015/49152 and386565 egress regression checks|`tracking-regression-20261120/{request,egress}-receipt.json`|
|Canaryc10c484e7ebc/default03bbd6b528ef; source/package/config verified|`tracking-build-20261120/build-receipt.json`|
|2168/1001/2225/2168 NetworkSettings, noLogin; normalstop0/restore/primary unchanged|`tracking-build-20261120/negotiation-*/receipt.json`|
|23project test files unchanged; format/diff checks; no runtime left running|`tracking-build-20261120/final-audit.json`|

The actual source route is compiled in temporary probes with substitute transport and connection/session stores. A reused ingress harness initially assumed all routed fixtures were valid; it was corrected to retain expected validity for negative routing cases. The first native build lacked GameRefsEntity's complete type and passed after adding that probe-only include. No production permission/gameplay checks were replaced. Full audit now has77trusted/44handled/2omission/112absent/9notregistered S2C and38handled/47absent/159notregistered C2S.80/81 remain unadmitted: native trade items use Recipes[].buyA/buyB/sell Name, with embedded Block name/states/version for block items; block-state semantics need their own proof. Whole2168 completion and current-client acceptance remain open.

## 2026-11-20: inventory feedback, maps and containers

Trusted native S2C38/142/146/149/317 and converted67 are integrated, together with authenticated primary C2S68/131/306. HurtArmor uses unsigned slots in both native versions. CompletedUsingItem retains advertised source item IDs and methods -1..16; ContainerRegistryCleanup accepts only target names0..66 and preserves dynamic optional IDs and duplicates. Enchant options retain all server recipe IDs. Requests retain native gameplay authority and current session/generation checks.

Map67 completely parses nine independent optionals, including tracked type Other=2. Icons0..24 retain their bytes;25..29 explicitly use MarkerSign7 while retaining pairing, position, rotation, label and color. Unknown types/icons refuse atomically. The8MiB budget is local. Request68 uses a fixed32 count with no1024-element cap; native controls accept16384 entries but reject pixel indices above16383. Map IDs are not player identities. Crafter306 is fixed BlockPos, byte slot0..8 and strict bool.

Both native versions processed644 projected controls each (595map bodies and49typed controls), all fully read with stable second writes.504 first rewrites normalize independently constructed optionals; lone scale4 without an update flag becomes0. These synthetic normalizations are not byte-exact or universally field-preserving claims. Original invalid index/icon controls remain recorded. Each corrected fixed SDK passes1214 full/exact/typed rounds. Both upstream SDKs reject native Other tracking;2168 also misreads five canonical unsigned armor masks. Two high-bit mask cases per SDK are native bitset normalization differences, not SDK defects. The corrected bounded oracle disables the Go1024 slice cap; module caches are unchanged.

| Validation | Receipt below `.tmp/artifacts/p2168-next/` |
|---|---|
|77015 request bodies;49152 actual extracted ingress checks|`content-validation-20261120/request-receipt.json`|
|29344 map checks;605 controls;595 native replay bodies|`content-validation-20261120/map-receipt.json`|
|386565 actual extracted outbound checks with genuine item binding|`content-validation-20261120/egress-receipt.json`|
|Two-native controls and SDK corrections/normalizations|`content-validation-20261120/sdk-receipt.json`, `content-projected-native-20261120/evidence-*/receipt.json`|
|Old requests56415/147456; emotes24846/32768|`content-regression-20261120/{controls,emote}/receipt.json`|
|Canary37d63587aa25/defaultb20cabb8d475; build/package match, config restored|`content-build-20261120/build-receipt.json`|
|Same-process2168/1001/2225/2168 settings; noLogin; stop0/restored/primary unchanged|`content-build-20261120/negotiation-*/receipt.json`|
|23 project test files unchanged; source hashes match products; format/diff checks|`content-build-20261120/final-audit.json`|

The corrected MapData audit alias yields union244: S2Ctrusted77/handled43/omission2/absent113/notregistered9; C2Shandled37/absent48/notregistered159. Pool registration is not a gameplay denominator.80/81 and153/154 remain closed pending their own evidence; Boss74/Painting22 remain unresolved. Route probes substitute session/native transport seams. No client acceptance, deployment, project-test changes, goal calls or per-group commit.

## 2026-11-20: Emotes and native CameraInstruction

Emote138 and EmoteList152 now accept complete bounded primary-player requests after authenticated Forwarded Login and matching StartGame runtime, token and current generation. The runtime prefix must name the sender; opaque emote/XUID/platform strings do not become authentication state. UUID order and duplicates remain intact, flags are restricted to the two known bits, and the1MiB input limit is local policy. Both packets also retain trusted native S2C serialization; outbound subjects may differ from the recipient. CameraInstruction300 retains the native writer under the same existing primary/current-generation outbound gate.

Both native versions use mandatory spline type/name/load fields. The fixed2168Go optional representation is contradicted by16explicit rejected candidate bodies/version and by typed native mutation/readback of every spline field. These mutations start from an accepted synthetic native seed, not a gameplay-produced camera. The temporary2168oracle corrects only these three fields; the original executable and948upstream failures remain recorded. Both native versions reject inverse_lerp, which the Go SDK lists but the native enum identifies as Count32. Six SDK rewrites/version quantize float RGB values; native cross-version bytes and typed fields remain exact. No camera motion, emote entitlements or rendering acceptance is claimed.

| Validation | Receipt below `.tmp/artifacts/p2168-next/` |
|---|---|
|134successful initial native controls/version;16incorrect optional-spline failures/version|`entity-camera-native-20261120/verification.json`|
|942successful cross-native controls/version;512top-level option combinations,256Set masks,32easing types;2826SDKreads/version|`entity-camera-cross-20261120/verification.json`|
|24846new body checks and32768actual extracted ingress cases|`entity-camera-validation-20261120/receipt.json`|
|Existing requests56415body/147456route and19396actual native/skin/NBTegress checks|`entity-camera-regression-20261120/controls/receipt.json`, `entity-camera-regression-20261120/skin-egress/egress-receipt.json`|
|Canary8401a861d222/default2b91b71101b1build/package match; config restored|`entity-camera-build-20261120/build-receipt.json`|
|Same-process2168/1001/2225/2168NetworkSettings; noLogin; stop0/restored/primary unchanged|`entity-camera-build-20261120/negotiation-20261120-125014-693067/receipt.json`|
|23project test files unchanged; finalsource hashes and postbuild formatting note|`entity-camera-build-20261120/final-audit.json`|

The first cross-native run failed the existing dynamic UDP isolation check and stopped/restored normally; the unchanged check passed on retry. Probe compile issues and relocated-harness encoding/include failures were corrected; they are not native packet failures. Native Boss74's default PlayerIDis0 and its27writer-first controls/version pass, but visual/C2Sidentity policy remains unresolved. Painting22has wire evidence, while all51declared2225Motif accessors fail linking; resource equality is not established. Neither74nor22was admitted. Full union244audit remains intact: S2Ctrusted72/handled42/omission2/absent119/notregistered9; C2Shandled34/absent51/notregistered159. Pool declarations are not a gameplay denominator. Whole2168delivery remains open and uncommitted; fall work stays deferred, no goal calls.

## 2026-11-20: UI/player requests and player skin/block-entity data

The current instruction defers fall/synchronization repair and continues the complete2168 compatibility effort without using the goal service. The native UI/scoreboard set adds20IDs (54/73/75/79/100/103/104/105/106/107/108/112/159/169/176/179/186/303/308/310). Authenticated primary C2S requests add34/35/36/77/97/101/102/184/185. Commands retain native authority and40dual-native-proven version strings, including latest, whose semantics intentionally follow the2225 backend. SetScore108 retains the2225 native writer: writer-first remove-objective absent/present-empty/nonempty controls prove empty normalization and nonempty preservation. Modal JSON normalization is not input-byte identity. Undefined default game type and unrepresentable command output origins/types are explicit notification omissions.

Skin93 now converts both directions using the shared modern roster tail, removing2168 PlayFabID on ingress and inserting an empty value on egress. Empty/nonempty values, animated/persona skins, default native skins and a non-symmetric UUID were checked in both native versions. The same UUID is formatted as00112233-4455-6677-8899-aabbccddeeff at both ends. Source-to-target converted packets pass both native readers; JSON formatting and NBT ordering may change on a first native rewrite, but normalized typed fields and second rewrites agree.

Native PlayerConnect binds UUID/runtime by value to the current retained2168 generation. Connect and StartGame may arrive in either order; their runtime IDs must agree, and a different identity cannot replace an existing binding. Incoming93 additionally matches its UUID; incoming56 requires the same primary/authenticated/StartGame identity checks. Both recheck session/token/record after parsing before publishing the frame. Outgoing93 may describe a different player than its recipient. Both S2C routes require primary sender/recipient and the existing current-generation tail. StartGame checks the native player's runtime before send and again when recording delivery.

BlockActorData56 validates three signed coordinates and a complete network-NBT root Compound, then preserves all bytes and unknown keys. The8MiB bound is local policy. Shared NBT framing accepts Java TAG12 LongArray, but both native readers rejected the explicit controls; those observations are excluded from successful native counts. Supported native tags0..11, nested unknown keys, arrays/lists and negativeY were checked separately. No arbitrary NBT integer is guessed to be a registry ID. Native packet reading and gameplay handlers still own tag support, permissions and content validity; no unauthorized-world-edit handler test or live skin rendering is claimed.

| Validation | Receipt below `.tmp/artifacts/p2168-next/` |
|---|---|
|554typed native UI/player checks;1662full/exact rounds per fixed SDK|`ui-player-controls-cross-20261120/verification.json`|
|56415request body checks,147456ingress routes; chat1327/32768 and244SDK rounds/version|`controls-validation-20261120/receipt.json`, `controls-chat-replay-20261120/receipt.json`|
|Controls canary5b2c22adb9ad/default121ad55160b1; same-process2168/1001/2225/2168 negotiation|`controls-build-20261120/build-receipt.json`, `controls-build-20261120/negotiation-20261120-115244-448183/receipt.json`|
|89recipe scenarios,89678event policies/512routes plus564ordinary/11734generic/7040event routes|`controls-recipe-replay-20261120/receipt.json`, `controls-event-replay-20261120/{receipt,events-receipt}.json`|
|500287skin/NBT codec checks,39additional budget/boolean/finite/depth boundaries;78SDK reads/version|`skin-nbt-20261120/{codec-receipt,boundary-receipt}.json`|
|44cross-native observations/version,132SDK reads/version; no normalized typed changes|`skin-nbt-cross-20261120/{verification,sdk-verification}.json`|
|262163actual extracted identity/ingress checks;19204native UI and skin/NBT egress checks|`skin-nbt-20261120/{route-receipt,egress-receipt}.json`|
|2768old roster scenarios retain both1001/2168output/status and alias results|`skin-roster-replay-20261120/receipt.json`|
|Skin/NBT canary9013f851edd4/default0e59720b42af build/package match; build flags restored|`skin-nbt-build-20261120/build-receipt.json`|
|Final same-process2168/1001/2225/2168settings; noLogin; stop0/restored/primary unchanged|`skin-nbt-build-20261120/negotiation-20261120-121706-244307/receipt.json`|

Route probes compile the current source branches and identity/ownership methods, but substitute native event objects, session storage, transport and some selection seams. Native codec probes run the installed pinned binaries without players. Initial missing2168 isValid probe API and roster manifest encoding failures remain recorded as harness failures, followed by successful corrected runs. All owned runtimes are stopped/restored; protected50520/50521 remains unchanged. The full packet denominator and remaining Boss/Camera/entity/content/service families remain open. No project test sources or per-packet commits.

## 2026-11-20: explosion and cracking events; synchronization diagnosis remains open

The user reports a creeper explosion followed by Block, then no damage after a fall of at least four blocks with apparent lost synchronization. A distinct automated mining attempt captured the actual first outbound rejection: packet25/event3600/data1092, body `a038000020410000a042000058428811`, under `gameplay-ingress-diagnostic-20261120/capture/1-reject-25-1.bin`. That proves an ordinary cracking-policy gap, not the original creeper or fall root cause.

The target now preserves ordinary2025/data0,3601/data0 and nonnegative int32 speeds for3600/3602. Generic124/event2026 is inspected as bare unordered NBT children with four finite float fields(originX/Y/Z,radius), integer size, every pos{i}x/y/z and a required unique final End. Radius must be nonnegative. Fields may appear in any order, including size last; unknown, duplicate, incomplete, invalid-index and trailing data refuse. The1MiB/4096position bounds are local inspection policy. The original body is retained;9801 keeps its existing1KiB budget and2029 remains an explicit omission. Current-generation and primary-subclient send boundaries are unchanged.

| Validation | Receipt below `.tmp/artifacts/p2168-next/` |
|---|---|
|22 native cases per version:17 ordinary and5 generic, complete reads and exact rewrites;264 fixed-SDK read/write checks and40End counterexamples|`explosion-native-20261120/sdk-verification.json`|
|89,678 unchanged particle/Fizz cases plus512 existing send controls|`explosion-events-20261120/receipt.json`|
|109 new fixtures;564 ordinary checks,11,734 generic checks and7,040 extracted event/send-tail controls|`explosion-events-20261120/events-receipt.json`|
|89 recipe scenarios;1,327 chat bodies,32,768 ingress cases,244 exact round trips per SDK|`explosion-recipe-replay-20261120/receipt.json`, `explosion-chat-replay-20261120/receipt.json`|
|Canary `bfe5c5a6e1c1`, default `9cd7f7f5fb12`; build/package identity and byte-exact build-config restoration|`explosion-build-20261120/build-receipt.json`|
|2168→1001→2225→2168 NetworkSettings in one process; no Login; normal exit0/restore/primary unchanged|`explosion-build-20261120/negotiation-20261120-021141-*/receipt.json`|
|23 project test files unchanged, current source hashes and acceptance limits|`explosion-build-20261120/final-audit.json`|

Native2026 fixtures were generated by2168 `ParticlesBlockExplosionEvent::save`;2225 read those bodies and checked typed NBT. The2225 typed event save was not verified. These are codec observations, not actual client explosion acceptance. The native probe's old `source-pins.json` predates the corrected2225 branch/controller and is historical, not a current-source hash record.

The prior Closing observer covered only `RejectLatestIngressSelection`; three other direct Closing assignments were not observed. Native position sampling also depended on Authenticated/Forwarded, so disappearing samples and no closing log do not establish transport failure. Static review has not found a proven fall-input field loss. A new ignored `fall-sync-diagnostic-20261120/` observes all four Closing paths, raw receive counts, converted144 tick/delta/flags, server heartbeat and native player state independently of login gating for up to300seconds. Diagnostic DLL `ac27517e8fd5` compiled, but has not run. Its observation-only diff is saved; diagnostic load is not product acceptance.

Client automation is authorized again, superseding the earlier manual-only handoff. The attempted new client inventory reported a physical Escape stop before any input, so no final-build mining/explosion/fall test took place. No owned runtime remains running; primary50520/50521 PID27480 is preserved. Whole feature remains in progress and uncommitted; no per-packet commit or project test-source changes.

## 2026-11-20: Feed binding and explicit Fizz omission; manual client handoff

The current source preserves nonzero `ActorEvent/Feed` only when its signed high-16-bit item ID belongs to the selected immutable advertised-item binding and the low-16-bit auxiliary value is zero. The advertised registry retains source IDs, so a fixed target-ID replacement would be incorrect. The observed `0x01130000` resolves to advertised source item 275 (`minecraft:chicken`). The fixed Dragonfly source and paired native reads/writes are retained under `feed-check-20261119/` and `feed-native-20261119/`. This does not admit arbitrary nonzero actor-event data.

The subsequent diagnostic first refused `LevelEvent` 25 at 23:08:54 on November 19 (China time): body `da1fc340b7c0b4247a421c054e428208`, event 2029/Fizz, data 513. Its data semantics remain unproved. After complete bounded/canonical parsing, finite position checks and full consumption, the target policy now explicitly returns `kOmitted` for 2029. It leaves output unchanged, including aliased output; the sender returns without sending an empty packet. This deliberately loses Fizz presentation for all valid 2029 payloads and is not semantic equivalence. Other particle events retain their existing policies. Primary sender/recipient checks remain, and the common omission exit rechecks the retained connection. The existing rejection helper matches the peer, sequence and connection identity before closing, so an obsolete selection does not target a replacement connection.

| Current validation | Receipt below `.tmp/artifacts/p2168-next/` |
|---|---|
| Original rejection reproduced; 89,678 policy cases on each baseline/current header, including all 23,960 block rows, captured Fizz, malformed data, finite boundaries and aliases | `fizz-omit-20261119/receipt.json` |
| 512 extracted LevelEvent/LevelSoundEvent case and common-tail controls; primary/subclient/current/expired selection, no empty sends | `fizz-omit-20261119/receipt.json` |
| Feed: 329,720 policy controls, 128 extracted native-send controls and actual 1,976-entry binding | `fizz-feed-replay-20261119/receipt.json` |
| 89 recipe scenarios; 1,327 chat bodies, 32,768 ingress combinations and 244 exact round trips per fixed SDK | `fizz-recipe-replay-20261119/receipt.json`, `fizz-chat-replay-20261119/receipt.json` |
| Both product builds; build/package/saved hashes match and build config restored byte-for-byte | `fizz-build-20261119/build-receipt.json` |
| 2168, 1001, 2225, 2168 NetworkSettings on the same canary process, zero probe Login; normal exit 0, secondary restored, primary unchanged | `fizz-build-20261119/negotiation-20261119-235514-659850/receipt.json` |
| Full fixed-SDK route inventory regenerated; declarations are not gameplay evidence | `fizz-build-20261119/coverage.json` |

The uninstrumented canary SHA-256 is `b073f3343033e797a8b8b84c496edeb8efdcbccd5ed93cb0ab0417cf6b3981b0`; default is `8efacd2c522fbbee096e9a4868e6689dd9defe05e44385cb97e3eb763b994910`. The 23 existing project test files match the pre-edit snapshot. No project tests were added or changed. The header passes the established explicit Google clang-format style; an initial check without `--style=Google` selected the repository's different default and failed. The known `975 must be enabled` baseline failure remains historical and is not a full-suite pass.

The earlier Feed-only product `98054b5d7fc7` rendered terrain/HUD after spawn at 22:53:23 on November 19, then showed Block at 23:02:48. Its separate diagnostic `2c4c2adb1b61` identified Fizz as above; all sampled move directions were zero, so coordinate changes do not prove deliberate movement. Both runs stopped normally and restored the secondary. Their receipts are `feed-build-20261119/official-client.json` and `recipe-unlock-native/evidence-20261119-230517-222667/receipt.json`. The older 15:34 Feed rejection was followed by a logged disconnect, but its post-disconnect GUI popup was not observed.

The user has taken over all further real-client validation. No computer-use action is needed. At 00:06 on November 20, the final uninstrumented canary was started on `127.0.0.1:50524` / IPv6 50525 as isolated PID 15424, with startup contracts/readiness verified and the prior test player temporarily allowlisted. This is a running manual-test handoff, not a completed runtime/restore receipt. The controller's two-hour hold normally stops and restores around 02:06 China time, or can be stopped earlier through its command file. Evidence: `recipe-unlock-native/evidence-20261120-000556-341493/`; the protected primary remains PID 27480 on 50520/50521. Current-build terrain, deliberate server-confirmed movement, ordinary chat, save/quit/rejoin, interactions and mixed-client acceptance remain pending the user's run. Source is uncommitted; no per-packet commit or push was made.

## 2026-11-19 15:35: Official client rejoin and ordinary chat

The uninstrumented canary on `50524` authenticated the official Windows 1.26.40 client and displayed forest terrain and the HUD at night and on rejoin. It echoed `ms2168 product check` as a normal authored chat line. BDS logged spawn at 15:18:52, the first user-initiated Save & Quit disconnect at 15:22:29, a second spawn at 15:24:24, and the second Save & Quit disconnect at 15:25:49 (China time). The diagnostic at 15:02:38 independently recorded `PlayerChatEvent` for the ordinary `ms2168 check` message and the UI echoed it. Its first session ran from 15:01:58 to user-initiated exit at 15:12:27, and it also rendered terrain on rejoin. Neither of these two runs showed Block before the intentional exits. This is single-client evidence; delivery to a second client was not exercised.

The typed native ActorEvent policy now preserves the observed `CaravanUpdated/2` (`24400400`) and `LeashDestroyed/1` (`073f0200`) notifications. The latter was the first rejection after the Caravan-only diagnostic had been in world for about 160 seconds. For each event, both pinned native BDS versions 1.26.40.8 and 1.26.60.6 fully read and exactly rewrote the real capture and 13 signed-value controls twice. This shows codec agreement, not arbitrary nonzero-value gameplay semantics. The prior Hurt, Shake and zero-data policy, primary subclient checks, and connection-generation checks remain unchanged. No broad nonzero pass-through was added.

**Movement is not verified.** A separate diagnostic sampled the owned 2168 player's `PlayerAuthInput` (144) float prefix before replacing the frame and recorded acceptance by the adapter. It logged 156 samples (last sampled frame 3101; it logs every 20th frame plus every directional or rejected frame within the diagnostic budget). No nonzero direction or rejected 144 appeared, including across the W/D/S/A and jump input attempt. Native samples and the reported client position stayed at `(13.5, 83.62001, 54.5)` for runtime ID 1. This distinguishes accepted stationary input from a proven failure to apply a nonzero move. It does not distinguish the input tool from a client-side gameplay/input-state issue. The two bindings used in an earlier attempted mouse-input workaround were restored and visually checked against the originals.

**Remaining unexpected disconnect:** the movement diagnostic first refused outbound `ActorEvent/Feed=57` at 15:34:44 (`21398080981100`: runtime 33, signed data `18022400` / `0x01130000`, no firing position), leading to disconnect. Neither the underlying data meaning nor target item identity is established by the capture alone. The next steps are to verify the Feed payload's semantic projection and get real nonzero directional input with a same-player server-position delta. The separate nonfatal one-byte C2S 102 refusal coincided with opening the settings UI; it did not interrupt either diagnostic session at that time.

| Verification | Receipt under `.tmp/artifacts/p2168-next/` |
|---|---|
| Caravan dual native replays | `caravan-native-20261119/evidence-2168-20261119-143742-183571/`, `caravan-native-20261119/evidence-2225-20261119-143758-883794/` |
| Leash dual native replays | `leash-native-20261119/evidence-2168-20261119-145549-248994/`, `leash-native-20261119/evidence-2225-20261119-145605-508483/` |
| Paired product build/config restore: isolated `e4a3941e22af`, default `923625f095a4` | `leash-build-20261119/build-receipt.json` |
| 2168 → 1001 → 2225 → 2168 on one canary, all NetworkSettings, zero Login packets | `leash-build-20261119/negotiation-20261119-145925-037763/receipt.json` |
| 89 recipe cases; 1,327 chat bodies and 32,768 ingress combinations | `leash-recipe-replay-20261119/receipt.json`, `leash-chat-replay-20261119/receipt.json` |
| Caravan-only disconnect; Leash diagnostic chat/rejoin; product chat/rejoin | `recipe-unlock-native/evidence-20261119-144502-211828/`, `recipe-unlock-native/evidence-20261119-150058-592468/`, `recipe-unlock-native/evidence-20261119-151632-242233/` |
| Stationary 144 ingress and Feed rejection | `movement-ingress-diagnostic-20261119/`, `recipe-unlock-native/evidence-20261119-153050-294847/` |

All owned runs ended with exit code 0 and restored the secondary. The primary process and modules on `50520/50521` were unchanged. Probe sources and binaries remain ignored; no project test files were added or edited. The earlier `975 must be enabled` baseline finding is unchanged, not a passing full-suite result.

## 2026-11-19 follow-up: Optional audio and damage notifications

Common `LevelSoundEvent` names still forward when their extra data is `-1` or `0`; `splash` retains its prior signed32 policy. For a well-formed advisory sound with a common name but unproven extra data, omit it rather than guess its meaning or close the connection. Unknown names other than the native `undefined` sentinel and malformed bodies are still refused. This can mute some sounds for 2168. The new policy passes 1,185 focused cases including the actual `fall`/Air capture.

An isolated follow-up then reached `SetLastHurtBy` (96). Five native varint32 fixtures (including Skeleton) fully decode and rewrite identically twice on each installed version; five fixed-width alternatives per version do not consume the body. The fixed ActorType headers differ only by source additions Frostbite and IceBall. The product forwards the native packet under the existing primary/current-generation guard and omits those two source-only attackers rather than misidentify them. No client ingress was added.

Latest products: `96b1e05f0200` isolated canary and `589a06e337eb` default. Both builds and bin hashes matched; the same process returned NetworkSettings for 2168, 1001, 2225 and 2168 with no probe Login. One earlier launch stopped/restored after the native dynamic UDP pair failed the controller's isolation check; the retry passed with the isolation checks unchanged. The 89 recipe and 1,327 chat body/32,768 route replays used final sources. Evidence: `world-hurt-build-20261119/`, `world-optional-sound-build-20261119/sound-policy/`, `hurt-notification-native-20261119/`, `world-hurt-recipe-replay-20261119/`, `world-hurt-chat-replay-20261119/` under ignored `.tmp/artifacts/p2168-next/`.

After the Microsoft authentication error, the client was normally closed, reopened, and left until the existing sign-in completed. The final product canary authenticated again at 14:12:08 China time and rendered the forest and HUD, then reported Block about 24 seconds after the server's spawn. The final diagnostic captured the next first rejection at 14:23:18: ActorEvent (27), `CaravanUpdated=64`, data `2`, body `24400400`, no trigger position. Both fixed headers identify the event, but no evidence yet defines its nonzero data semantics. Next compare real caravan updates in the two native versions and group the nonzero actor notifications by data semantics. The failure is after authentication; no server-confirmed player movement, clean save/exit-and-rejoin, or chat delivery was verified. All owned isolated runs stopped and restored; `50520/50521` remained unchanged. See `world-hurt-build-20261119/official-client.json` for product and diagnostic timelines.

## 2026-11-19: World entry and audiovisual notifications

The Windows 1.26.40 client authenticated on isolated `50524`, loaded the world, and displayed forest terrain, rain and the gameplay HUD. This was observed on the `460b7e49d06d` product canary and on the latest isolated diagnostic. The product session on the former lasted about 92 seconds from the server's spawn log to disconnect. The latest diagnostic also reached the normal chat UI, but disconnected before a chat message was sent. No sustained play, server-confirmed movement, clean exit/rejoin, or chat delivery is claimed. The older Guardian login snapshot below is historical.

- **LevelEvent (25):** weather 3001-3004 stays byte-preserving. Destroy-block particles (2001) use the strict block projection; unresolved states are not substituted with terrain aliases. Bubble (2015) preserves the observed data value 8. Other unproven events/data remain unsupported.
- **ActorEvent (27):** the existing selected-generation native route preserves Hurt and now the observed Shake data value 7, plus the prior zero-data policy for the accepted shared enum values. Both installed native codecs read the Shake capture fully and wrote the same bytes twice.
- **LevelSoundEvent (123):** omit a fully validated native `undefined` sound for the primary 2168 route; do not send it or invent a replacement. Unknown names, malformed bodies and other unproven extra-data values still follow existing refusal policy. This does not change 1001 or native 2225 routing.

The earlier product canary `1cee6bc7730f` authenticated and spawned on `50524`, then reported Block after 26 seconds. The separate diagnostic `a2c28e8d43a2` rendered terrain and then logged the first outgoing rejection (`123`, `fall`, extra-data bits `0xdbf44120`, entity `minecraft:creeper`) at 13:24:25 China time. The pinned 2168 registry identifies that shared ID as `minecraft:air`. That is consistent with a block ID or a default sentinel, not proof that the whole event uses one encoding. Next compare native `fall` across distinct landing surfaces and check the corresponding `step`/block sound policies before projecting any extra-data field.

| Verification | Receipt below `.tmp/artifacts/p2168-next/` |
|---|---|
| 200 LevelEvent native cases (100/version), 1,200 exact SDK round trips, 24,044 policy cases | `block-particles-native-20261119/sdk-verification.json`, `block-particles-native-20261119/policy/check.log` |
| ActorEvent shared enum controls (245/version), plus actual Shake on both versions and 1,536 policy cases | `actor-events-native-20261119/`, `world-effects-actor-native-20261119/` |
| 613 sound policy cases including actual Undefined, known-name regression, truncation, invalid bools and nonfinite position | `world-audiovisual-build-20261119/sound-policy/check.log` |
| Final recipe and ordinary chat replay: 89 recipe scenarios, 1,327 chat bodies, 32,768 route cases, 244 exact chat round trips per SDK | `world-audiovisual-recipe-replay-20261119/receipt.json`, `world-audiovisual-chat-replay-20261119/receipt.json` |
| Final product builds, package hashes and 2168/1001/2225/2168 NetworkSettings (no probe Login) | `world-audiovisual-build-20261119/build-receipt.json`, `world-audiovisual-build-20261119/negotiation-20261119-131601-724673/receipt.json` |
| Official client timeline and cleanup | `world-audiovisual-build-20261119/official-client.json`, `recipe-unlock-native/evidence-20261119-132137-296383/receipt.json` |

The isolated runs stopped normally and restored the secondary files. The primary `50520/50521` process and module identity stayed unchanged. The default build/package file for that checkpoint was `f6b028db6d76`; its build flags were restored. No new project test sources or main-server deployment. The earlier `975 must be enabled` baseline failure remains separate from these scoped checks.

## 2026-11-19 配方、玩家聊天和正式客户端验收

修复前，正式 26.40 客户端在玩家生成后显示 `Block`。当时第一处出站拒绝是配方解锁包 199。当前构建把包 52 中保留的具名配方保存在每个收件人自己的目录里。包 199 依据该目录过滤名称，保留原顺序和重复项。完整的原生目录有 4,770 条配方，转换后保留 4,057 条、过滤 713 条，目标 SDK 解出 3,954 个不同的配方名称。89 个回放用例覆盖全部五种解锁操作、目录追加、替换和两个独立收件人的状态。

普通玩家聊天可以从 2168 交给 BDS 的原生聊天处理器。入站只接受已认证主玩家的 `AuthoredMessage / Chat`，复核连接代次与 StartGame 的玩家运行时 ID，然后完整转交原始帧。`Localize=0/1` 均可接受，其他值仍拒绝；这不开放翻译通知或命令包。两版原生都能读入缺席、显式空串和非空过滤文本；写回时将显式空串统一编码为缺席。已有的出站 Text 按收件人发送，真实聊天送达还没有测到。

在 `50524` 的同一隔离进程中，测试 DLL `f825752f33e7…` 对 `2168 → 1001 → 2225 → 2168` 四次独立连接均返回 `NetworkSettings`。探针未发送 Login。默认 DLL `afd69cde1551…` 也构建成功；两种构建的输出与 `bin/MagicStar/MagicStar.dll` 各自匹配，默认配置按字节恢复。历史 ZIP 未更新。

11 月 19 日 00:42（北京时间），正式 `1.26.40.5` 客户端尝试连接该隔离服，显示 `Guardian / InitialConnection-146`（需要通过 Microsoft 服务身份验证）。服务端未记录 2168 登录转交、玩家连接或生成。重启客户端后，服务器列表仍停在加载界面，未发起第二次连接。隔离服正常退出并恢复配置，`50520/50521` 主服未变。本轮无法判断旧的 `Block / ClientDisconnection-90` 是否已消失；实际地形、移动、退出重连与聊天验收仍未完成。

现有 `magicstar_tests` 编译成功，但执行到协议注册表测试时报 `975 must be enabled`。用未修改的 `fbf7370` 源码在忽略目录重编，复现同一错误。未改动项目测试，也未调整 975 注册策略。

| 验证 | 复现入口或收据（位于 `.tmp/artifacts/p2168-next/`） |
|---|---|
| 当前目录及解锁名单的 89 项回放 | `recipe-final-20261118/verify.py`、`recipe-final-20261118/receipt.json` |
| 聊天 1,327 个包体、32,768 个入站分派组合，两套 SDK 各 244 次完整读取并逐字节写回 | `player-chat-final-20261118/check.py`、`player-chat-final-20261118/receipt.json` |
| 双原生聊天样本与显式空值的独立读入 | `player-chat-native-20261118/`、`player-chat-read-20261118/` |
| 默认构建与测试构建、隔离服握手 | `player-chat-build-final-20261118/build-receipt.json`、`player-chat-build-final-20261118/negotiation-20261118-231818-314183/receipt.json` |
| 正式 26.40 客户端尝试、隔离服回收 | `player-chat-build-final-20261118/client-20261119.json`、`recipe-unlock-native/evidence-20261119-003412-795039/receipt.json` |
| 既有套件与 HEAD 对照结果 | `player-chat-build-final-20261118/existing-tests-run.log`、`player-chat-build-final-20261118/baseline-head/receipt.log` |

当前包清单中 S2C 有 40 个转换或校验分支、47 个受信任原生分支和 2 个可选省略分支。C2S 有 21 个处理分支。报告见 `player-chat-final-20261118/coverage.json`。下方表格保留此前各阶段的计数。

## Earlier snapshots

Snapshot: 2026-11-17. This inventories the full SDK packet denominator and current declared product routes. It is not gameplay acceptance. Protocol 2168 production admission remains false; this audit changes no runtime policy, protocol 1001 path, or port configuration.

2026-11-18 follow-up: validated and enabled 14 additional trusted server-to-client notifications as a group: 9, 18, 28, 41, 51, 61, 66, 87, 88, 114, 151, 158, 161, 189. The updated audit reports 47 trusted declarations and 149 absent S2C declarations; the table below preserves the initial snapshot. The existing dispatch still checks the selected connection generation and both sub-client IDs. This adds no client-to-server routes.

Both native versions produced identical writer bytes for all 77 paired fixtures. The 57 non-CommandOutput fixtures per version matched their expected typed fields and both exact native rewrites; both fixed SDK readers consumed and re-encoded all 77 original bodies from each capture. ContainerOpen/Close are still excluded: the ordinary sample is compatible, but source types 37 and 38 are absent on the target. CommandOutput is also excluded: 15 cases are stable after accounting for the dataset fixture's string-versus-object expectation, while five dedicated-server-origin samples fail native reads on both versions. See ignored `gameplay-family-native/` for captures, SDK comparisons, updated coverage and the product startup receipt. The rebuilt canary passed isolated startup and normal restoration on 50524/50525. Real client login, terrain, movement, and mixed-client behavior are still open.

Machine report: `.tmp/artifacts/p2168-next/systematic-protocol-coverage/coverage.json` (ignored, regenerate locally). It contains every row, ID/name/file SHA-256, pool directions, presence/ID changes, Marshal token fingerprints, IO calls, selected protocol dependencies, route evidence, source pins and limits. Tracked files contain no copied third-party packet implementations.

The fully read `minecraft/protocol/info.go` declarations verify source **2225 / 1.26.60**, SDK `v1.63.1-0.20261110114853-312cf3a12c0e`, and target **2168 / 1.26.40**, SDK `v1.57.2-0.20260805192436-b36ddade9b46`. The report pins info/id/pool hashes independently of directory names.

The subsequent container batch adds guarded S2C ContainerOpen/Close and C2S SetPlayerInventoryOptions. Container kinds `-9`, `-1`, and `0..36` are shared; unknown kinds, including 2225 types `37/38`, are rejected in the 2168 path. Inbound close also checks the boolean and exact body length. Inventory options require the primary player after StartGame and canonical enum and boolean bytes. Coverage now lists 39 handled S2C and 20 handled C2S declarations. An offline harness replayed all 1,792 original inventory options bodies, checked malformed mutations, and exhausted the 65,536 container-type and close-flag pairs. The rebuilt canary passed isolated startup and restoration (`container-runtime/evidence-20261118-120129-897053` under ignored `gameplay-family-native`); live client container interaction remains unverified.

The denominator is the union of all `id.go` constants and all constant packet `ID()` implementations, including unregistered entries. Source: **244**; target: **233**; union: **244**; common: **233**; source-only: **11**; target-only: **0**; changed IDs among common names: **0**. Dynamic `Unknown.ID()` is recorded separately because it has no finite ID. No selected bootstrap catalog substitutes for this denominator.

Real client checkpoint, 2026-11-18: Windows 1.26.40 reports `RakNet:2168` and `ClientDisconnection-90` (Block) on the updated canary. Server spawn precedes disconnection. A second run of the same source with only bounded rejection logging identifies the first rejected outbound packet as UnlockedRecipes (199), at the final no-conversion branch, immediately before disconnect. The packet was not sent. Both isolated runs stopped normally, restored the secondary and left 50520 unchanged. Receipts are `gameplay-family-native/container-runtime/evidence-20261118-120522-808470` and `container-block-diagnostic/runtime/evidence-20261118-121727-958597` under the ignored `p2168-next` root.

Both fixed SDKs declare the same 199 wire grammar (LE32 operation, counted recipe names). Isolated writer-first probes in `recipe-unlock-native/evidence-2168-20261118-123104-694173` and `recipe-unlock-native/evidence-2225-20261118-123124-241952` verified all five operations, each with empty, singleton and duplicate-containing lists. All 30 bodies and 60 rewrites matched an independent wire encoding and the expected native fields. Both runs stopped normally and restored their configurations. That build still rejected 199. The recipe and unlock replay above covers the subsequent implementation.

| Family | Union | Marshal same/different/N/A | S2C handled/native/omit/absent/unreg | C2S handled/absent/unreg |
|---|---:|---|---|---|
| UI/optional | 35 | 29 / 6 / 0 | 1 / 1 / 1 / 31 / 1 | 0 / 8 / 27 |
| actors/entity | 26 | 9 / 16 / 1 | 6 / 6 / 0 / 14 / 0 | 1 / 2 / 23 |
| bootstrap/control | 28 | 22 / 6 / 0 | 2 / 15 / 0 / 11 / 0 | 5 / 8 / 15 |
| cache/resources | 12 | 12 / 0 / 0 | 4 / 0 / 0 / 7 / 1 | 4 / 1 / 7 |
| chat/commands | 12 | 8 / 4 / 0 | 1 / 0 / 0 / 11 / 0 | 0 / 8 / 4 |
| inventory/items/crafting | 30 | 19 / 7 / 4 | 9 / 3 / 1 / 15 / 2 | 4 / 4 / 22 |
| movement/interaction | 19 | 7 / 11 / 1 | 2 / 2 / 0 / 15 / 0 | 3 / 5 / 11 |
| sounds/events | 15 | 4 / 8 / 3 | 6 / 0 / 0 / 8 / 1 | 0 / 5 / 10 |
| terrain/block | 22 | 18 / 4 / 0 | 6 / 6 / 0 / 10 / 0 | 2 / 5 / 15 |
| unclassified | 45 | 36 / 7 / 2 | 0 / 0 / 0 / 41 / 4 | 0 / 20 / 25 |
| **Total** | **244** | **164 / 69 / 11** | **37 / 33 / 2 / 163 / 9** | **19 / 66 / 159** |

Families use an explicit, reviewable name mapping (`FAMILIES` in the tool and `family_mapping` in JSON). Unmapped names remain `unclassified`; those 45 need manual scope decisions. The UI family does not declare every UI packet optional. Directions come solely from `pool.go` maps and their registration loops. The SDK server pool includes a TODO acknowledging over-registration, so S2C counts include declarations that may not reflect real server emissions. `unreg` means unregistered for this direction, not unsupported gameplay. C2S uses the target pool and S2C the source pool.

`handled` means an exact adapter/validator branch was found, with payload and state preconditions still applicable. `native` means the existing trusted in-process native switch or explicit bootstrap control branch; it is not an independent safety finding. `omit` is restricted optional omission (empty CameraSpline or validated furnace options). `absent` means no declaration found in the scanned entry points. Login and negotiation before `PrepareP2168IngressFrame` need separate inspection; their absence here does not establish login failure. The LeviLamina runtime registration recognizer lies outside the SDK denominator. Generic fallbacks never create safe coverage. Routing uses a conservative source-pattern recognizer, not a C++ control-flow proof.

Prioritize complete functional slices, including both directions and failure behavior:

| Priority slice | Declared gaps to review together |
|---|---|
| Terrain and world lifecycle | S2C BlockActorData, BlockEvent, ChangeDimension; C2S BlockActorData. Existing chunk branches still require palette, block identity and generation checks. |
| Inventory and crafting | S2C ContainerOpen/Close, ContainerSetData, ContainerRegistryCleanup, UnlockedRecipes; C2S ContainerOpen, SetPlayerInventoryOptions. Existing item adapters still require item identity, authoritative transaction and recipe checks. |
| Movement and interaction | C2S PlayerAction, MovePlayer, BlockPickRequest, ActorPickRequest, ClientMovementPredictionSync; S2C MoveActorAbsolute and CorrectPlayerMovePrediction. Pool registration alone does not establish which movement mode is required. |
| Actors and effects | S2C MobEffect, SetActorLink, PlayerSkin, SpawnExperienceOrb, AnimateEntity; C2S PlayerSkin, SetActorLink. Review metadata and runtime identities across the entire family. |
| Chat and commands | Text both ways; C2S CommandRequest; S2C CommandOutput, UpdateSoftEnum. AvailableCommands alone does not cover command execution. |
| Sounds, cache and UI | S2C StopSound, ActorEvent, ClientCacheMissResponse, SetTitle, ModalFormRequest; C2S LevelSoundEvent, ModalFormResponse. Classify requirements and optional policies explicitly. |

The 11 source-only packets are ServerPlayerPostMovePosition (16), SetPlayerFurnaceOptions (351), RecordStarted (352), ClientboundMatchmakingState (353), ServerboundStonecutterSetRecipe (354), ClientboundStonecutterSetRecipe (355), ServerboundMatchmakingCancel (356), SetPassengerOfBlock (357), ServerboundCursorItemDrag (358), ClientboundPlayAudioContent (359), ServerboundRegisterAudioContent (360). Their absence in target requires deliberate translation, narrowly verified omission, or rejection; it cannot authorize generic forwarding.

All **164 equal direct Marshal token streams** are marked `needs_transitive_review`, with `complete_transitive_equal: false`. Comments and whitespace are excluded from direct comparison while token boundaries and literal contents are retained; no whitespace-concatenation equality is used. Receiver Marshal symbols and IO calls are extracted lexically. Selected packet-file `protocol.*` type references resolve to declaring-file fingerprints; changed files may over-report. IO implementations, helper functions, constants, external dependencies and generated data are not a complete transitive graph. This is deliberately conservative, not a Go AST/type-check proof. Same-schema is only a review candidate and never runtime authorization. Block/item identities, actor metadata, native ABI, and session/generation invariants require separate verification, followed by actual gameplay evidence.

Reproduce with Python standard library only; SDK paths can point to another locally installed version (including 26.50). Diffing is version-independent. Current product route recognition specifically declares 2225 → 2168; other protocol pairs receive `not_applicable` routes rather than borrowed coverage.

```powershell
python -B tools/audit_protocol_coverage.py --source-sdk '<go-mod-cache>/github.com/sandertv/gophertunnel@v1.63.1-0.20261110114853-312cf3a12c0e' --target-sdk '<go-mod-cache>/github.com/sandertv/gophertunnel@v1.57.2-0.20260805192436-b36ddade9b46' --repo . --output-json .tmp/artifacts/p2168-next/systematic-protocol-coverage/coverage.json
python -B .tmp/artifacts/p2168-next/systematic-protocol-coverage/verify_audit.py
```

The first command fully reads protocol/version declarations and embeds their hashes; unsupported constant expressions, pool registration shapes, missing entry points and pool/ID mismatches fail the audit. Ignored fixtures verify iota/explicit constants/holes, comments and quoted/raw strings, token boundary ambiguity, unknown route rejection, full denominator and representative exact routes. No packages were downloaded. No server or client was started.
