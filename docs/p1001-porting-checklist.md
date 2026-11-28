# MagicStar 开发历程与多版本移植核对表

当前 26.60.9 后端上的 1001 路由和验证边界见 [1001 包覆盖记录](p1001-packet-coverage.md)。下文为历史移植记录。

更新日期：2026-11-17。本文是后续版本移植的入口；具体证据见 `feature.md`、`process.md` 和 `.codex/process-feature/`。不能把编译通过、原生读包通过或界面打开，直接记成玩法验收。

## 当前版本与目标

- 当前原生后端：BDS 1.26.60.6 / 协议 2225，LeviLamina 26.60.6。
- 当前兼容客户端：协议 1001。方块目标数据固定为 1.26.30.31 候选表；不以它推定所有客户端补丁完全一致。
- 用户测试服：127.0.0.1:50520，隔离 RakNet/offline 配置，允许测试命令。生产认证和准入代码未随此测试改动。
- 用户明确验收：创造取物、放置方块、攻击生物；放置验收包含先前栅栏问题的修复反馈。挖掘、陆地/水中栅栏有独立原生世界验证，仍与每个 GUI 场景的验收区分。
- 用户本轮补充验收：基础配方、进入下界后返回。用户随后明确更正此前“基础附魔台可用”的表述，实际指基础配方；附魔台 GUI 不据此记为通过。铁砧真实客户端曾触发 Bat，须单独复测。
- 用户要求一个插件同时支持多个客户端版本，下一版本已指定26.40并交给独立会话开发。其结果仍须独立验收，不能由本表的1001证据推定。
- 旧 `P1001...ToP975` 路径是向旧后端转换，不等于已经支持“975 客户端连接 2225 后端”，不能反向复用这一结论。

## 开发历程

| 阶段 | 主要内容 | 已有记录/提交 |
|---|---|---|
| 实体元数据广播 | 选定收件人的 metadata 转换与广播路由 | `f700667` |
| 区块缺省值 | 保留原生 SubChunk 缺省语义，原生工厂校验 | `c71230e` |
| 实体生成 | AddActor 与共享 metadata/properties 转换 | `d9c4f2a` |
| 原生世界进入 | LoadingScreenEnd、所属玩家位置、原生移动结果 | `cc49447` |
| 首批交互 | ItemStackRequest 常见动作、嵌入式方块破坏 | `2805b98` |
| 方块全表 | 23,960 原生状态；精确/同名映射；124 新名称显式地形替代 | `5b67043` |
| 掉落物 | AddItemActor15 的旧物品与 metadata 格式 | `244155a` |
| 创造结果 | 旧 action19 到新版具名结果物品，原生取物成功 | `3cc7e15` |
| 放置/挖掘/挥手 | standalone30、嵌入144、装备31、挥手44 | `b041282` |
| 栅栏验证 | 陆地 air→fence→air，水中 water→fence→water | `d02719d` |
| 攻击实体 | packet30 variant3、原生生命值10→9，用户确认可用 | `5012e5c` |
| 物品使用与工作站 | release4、回传use/actor/release、自动合成13、声音86/348/352 | `f6e3bdd`；各结果分层记录如下 |
| 铁砧断线跟进 | 旧AnvilDamage141移除已废弃Damage字节，保留三个有符号坐标和子客户端头 | 本轮独立编解码及原生/隔离服复测 |

## 功能与包路径矩阵

验证层级：**GUI**=用户明确验收；**原生**=真实服务端世界/库存/属性结果；**编解码**=固定独立格式及原生读写；**待测**=尚无相应行为证据。

| 功能 | 关键路径 | 实现位置 | 当前证据/后续补测 |
|---|---|---|---|
| 登录和资源包 | 1、8、6/7、11 | `P1001LoginFrame.h`、`P2225ResourcePacks.h`、`P2225StartGameToP1001.h` | 原生登录与进入世界；签名、认证、准入由原生保留 |
| 玩家移动 | 19、144；所属玩家 tick | `P2225PlayerMovement.h`、`P2225PlayerAuthInput.h`、`MovementPositionProbe.h` | 原生位置移动，不用客户端自报坐标充当结果 |
| 地形和更新 | 58/174、21/110/172 | `P2225ChunkDelivery.h`、`P2225BlockUpdates.h`、`P2225BlockProjection*.h` | 全表及真实 voxel 校验；替代物只用于显示 |
| 实体与掉落物 | 13、15、39、111 | `P2225AddActor.h`、`P2225AddItemActor.h`、`P2225ActorData.h`、`P2225PlayerMovement.h` | 原生包和旧 SDK 完整解码 |
| 创造取物 | 147 actions14/19/1，148 | `P1001ItemStackRequest.h`、`P2225Inventory.h` | GUI；原生 response status0 |
| 放置方块 | 144 flag34 / 30 variant2；31、44 | `P1001InventoryTransaction.h`、`P2225PlayerAuthInput.h`、`P2225Animate.h` | GUI；真实方块变化 |
| 挖掘方块 | 144 flags34/35/36；147 action11；44 | 同上 | 原生 air/stone/fence/water 结果 |
| 攻击生物 | 30 variant3 + 44 attack | `P1001InventoryTransaction.h`、`MagicStar.cpp` | GUI；原生健康值10→9 |
| 吃喝与蓄力释放 | 144 item interaction、30 variant4；147 consume5 | `P1001InventoryTransaction.h`、`P1001ItemStackRequest.h` | 原生：苹果3→2、饥饿6→10；牛奶移除缓慢并留下空桶；夜视药水真实产生效果16并留下玻璃瓶。30回传use/actor/release也必须转换；GUI各细项待测 |
| 投掷与弓弩 | 144 use-item、30 release、AddActor13 | 同上与 `P2225AddActor.h` | 原生：雪球、鸡蛋各生成实体且3→2；弓和弩各生成箭且弹药3→2；旧SDK完整解码 |
| 倒水与取水 | 144 use-item、库存及方块更新 | 既有物品使用与方块更新转换 | 原生：倒水后目标water且留下空桶；取水后目标air且得到water_bucket |
| 唱片/唱片机 | use-item；86 PlaySound；348 Stop；352 RecordStarted | `P2225Sound.h` 与拥有者发送/广播路径 | 本批原生实测：插入cat唱片收到PlaySound，弹出收到同handle Stop；旧SDK完整消费，无原始352；客户端听感待用户验收 |
| 箱子/潜影盒 | 46/47、49/50、147 take/place/swap | 容器开关同格式直通，库存由 `P2225Inventory.h` 转换 | 原生实测分别通过：存3石头→关闭重开仍3→取回，双向response status0；GUI待用户验收 |
| 工作台 | 147 recipe12 / auto13 / consume5 / results19 | `P1001ItemStackRequest.h`、`P2225CraftingData.h` | 用户确认基础配方可用；原生auto13：1橡木原木→4橡木板、输入slot32清空、status0；不扩大为所有配方通过 |
| 铁砧/制图台 | 147 optional15、results19、过滤字符串；141 AnvilDamage | `P1001ItemStackRequest.h`、`P1001AnvilDamage.h` | 铁砧打开和slot1入料status0；旧141已复现断线并补转换；临时改名探针首动作18与公开Geyser期望15不同，其InvalidCraftResult9不能归因于转换。改名/修复和制图台完整结果仍待测 |
| 附魔台 | enchant options、147 recipe12/consume5/results19 | `P1001ItemStackRequest.h` 与原生附魔流程 | 原生：slot14剑、slot15青金石、3选项、recipe12 status0、青金石3→2、实际经验30→29；2026-11-17补充槽位丢弃后独立接收AddItemActor，确认原生产物带附魔NBT；重启后磁盘持久化与GUI仍待测 |
| 维度往返 | 原生切换维度及现有世界路径 | 原生维度处理及现有适配 | 用户明确确认进入下界后正常返回；末地等其他场景待测 |
| 命令与 OP | 77/79、可用命令；权限/作弊配置 | 默认由原生处理，隔离测试服单独配置 | 服务端permission list确认用户OP；临时旧SDK探针用version="latest"成功执行tp/gamemode/give；GUI命令待用户测试 |


## 2026-11-16 本批验证与部署

- 实际缺陷：旧出站库存交易只接受variant0/1，吃苹果时服务器回传30（79字节）被拒绝，造成断线。补齐native use2、actor3、release4的出站字段转换；移除新增hand，转换held-item netID与方块投影；未知/截断/尾字节仍原子拒绝。不是仅补入站release就算完成。
- 固定公开来源为gophertunnel `6353c49baf32` / `312cf3a12c0e` 与原生SDK26.60.6。独立临时检查：物品/声音2179，新增出站6519，攻击11689，放置4490，方块边界47921，动画1800，创造请求71914，均通过。项目测试源码未改。
- 50522原生fixture覆盖use、actor、release双向往返与auto13；声音86/348/352原生读写通过。实际玩法证据在`.tmp/artifacts/usage-live-result8.log`、`usage-enchant-final1.log`、`usage-anvil-final1.log`及两个`usage-acceptance-*`日志目录。早期失败来自探针未持续处于支撑平台、未应用response槽位更新、错误工作站槽号等，保留为探针失败，不包装为产品验收。
- 50520部署canary SHA-256：`83518BD18FF4531BAC5BEC6DD06FB5684447559304AB8549EBA52F0BDE5D784F`。默认关闭canary构建：`340A9C5634E6E247F55FAF222F75A14DA9D796F63BDEA7CB851FC515972252AD`。两模式构建打包均通过，最终构建开关/tests均关闭；测试服单独使用固定canary。
- 21:57:32（Asia/Shanghai）测试服PID6632绑定50520/50521，新的原生校验与login/startgame ready通过。用户OP/allow-cheats保留，Windows通知已提交。部署回滚DLL/三份配置备份与收据在`.tmp/artifacts/usage-deploy-20261116-215617/`、`usage-delivery.json`；次级50522已正常停服，三份配置与DLL字节恢复。
- 补充原生审计：`.tmp/artifacts/usage-items-result1.log`覆盖牛奶、药水、雪球、鸡蛋、弓、弩、水桶倒水/取水的实际状态；`usage-enchant-final2.log`和`final3.log`确认经验30→29，尚未证实保存后附魔NBT。
- 目标仍进行中：用户接手客户端测试；铁砧改名/修复、最终附魔NBT和各项GUI结果不能记作完成。下一版本保持同一DLL按连接选择，先完成本批实际验收。

## 2026-11-16 铁砧断线跟进

- 真实隔离服复现：铁砧打开后发送旧141，修复前立即断开，修复后保持连接且后续`testforblock`命令成功。该证据仅证明这处断线修复；改名/修复完整结果继续待用户测试。
- 新增`P1001AnvilDamage.h`：完整验证18字节上限、包头及三个有符号坐标的规范varint，移除旧Damage字节，保留坐标和子客户端头。没有改原生铁砧、经验或物品规则。
- 固定两端Go SDK独立生成320组样本，18104项临时检查通过；原生三组读写通过。旧Damage255有时会与下一varint合并，导致旧包仍能完整解码但坐标错误；不能把所有旧包“必须解码失败”当作正确校验条件。
- canary与默认构建/打包通过；当前50520 SHA-256为`AFF625223865BFC8E4687C647A7A01D0BE5B9BBA1843264CC11D5234A315B271`，默认构建为`F8EDA578158F6283582BA80A74F65DBDAD95C1D371506B6AA31CA5AC1EA7910F`，最终构建开关/tests关闭。PID20732绑定50520/50521，原生校验与登录/世界准备就绪，用户OP保留，Windows通知已提交。
- 收据`.tmp/artifacts/anvil-delivery.json`，日志`anvil-damage-before.log`、`anvil-damage-after.log`及`anvil-gui-acceptance-20261116-222837/`；回滚备份`anvil-deploy-20261116-222837/`。次级服正常停止并恢复配置/DLL；断线残留测试方块已在区域加载后清理。

## 本批声音兼容政策

p1001 的 PlaySound 没有新的循环次数、强制距离开关与播放偏移。当前旧版表现为从开头播放一次，并使用旧客户端的听距；保留同一 sound handle，唱片弹出可按 handle 停止。此处不声称重现新版本的循环、偏移或全距离播放。

348 中 Stop 转为旧字符串 `Stop`。其余六种具名控制没有旧版对应操作，完整校验后省略。352 仅是新的唱片开始通知；实际声音仍由86承载，因此校验后省略通知。未知或畸形输入不能当作正常省略。以后若要精确暂停/续播/音量变化，应独立设计并验证，不能默默扩大本政策。

## 移植时必须重新核对

1. 固定目标协议、原生 SDK、公共源码提交和数据文件摘要。协议号、文件行号、palette 索引、网络 hash 是不同概念。
2. 按功能检查入站与出站，再检查单发与广播。只加一个 send 分支会漏掉原生广播。
3. 比对完整包体：Cereal variant 与 legacy selector、presence、optional、计数类型、固定整数/变长整数、字符串枚举、尾部字段、hand 的位置。
4. 区分 ItemInstance、ItemInstanceNew、结果具名 descriptor、配方 ingredient。旧 netID selector 不能原样保留；use/attack 的 hand 在物品前，release 的 hand 在头部坐标后。
   铁砧也须检查独立的141：旧Damage字节已被新格式移除。旧包有时仍能被新解码器完整消费，但坐标已经改变，不能以“读包没报错”判定格式相同。
5. 地形替代只能正向投影；放置/库存必须保留实际物品与方块身份。不能反转有多义性的显示别名。
6. 检查物品/窗口/container ID、配方 network ID、旧 action 与新 variant 索引。删除/插入的动作会使数字错位。
7. 检查已认证 owner/token、同一 ingress generation、弱引用所有权和原生玩家 runtime ID。跨 tick 不保存 Actor/Player 指针。
8. 输入有上限、完整消费、有限浮点、失败原子性、输入输出别名与拒绝控制。禁止未知布局直接作为旧包发送。
9. 先固定两端独立 codec，再检查实际原生 populated read/write，再验证世界/库存/生命/饥饿/经验/NBT 结果，最后 GUI。
10. 每个功能记录证据层级、限制、回归命令和提交。未验证的玩法继续标记待测，不因为共享包已通过就自动升级。

## 自动探针经验

- DoSpawn 后显式发 LoadingScreenEnd；等世界交互条件成立。
- StartGame 的初始 Y 可能是临时值32768；使用确认后的真实位置。
- 在操作期间持续发送正常 PlayerAuthInput；高空测试给玩家和目标保留支撑方块。
- 用实际位置/标识匹配自己刚生成的目标，不能拿第一只同类生物的 runtime ID。
- 界面打开、包被接受、没有断线，都不能替代最终状态检查。
- 原生 before/after 采样要绑定同一连接和目标；冷却内未扣血不意味着攻击转换失败。
- 有意创建的方块/实体要先确认区域，再清理；测试配置/DLL 备份、正常停服并恢复。不要触碰用户测试服以外的世界。
- 测试服的配置已写入、被服务端加载、客户端实际拥有权限，是三个不同证据阶段。

## 多版本接入队列

2026-11-17补充验证和失败记录见[p1001物品交互补充验证](p1001-usage-verification-20261117.md)。该记录针对50520所用的固定构建，不替代26.40未提交适配的验证。

26.40已交给独立会话开发，进度另见`docs/p2168-compatibility.md`和对应会话。为下一客户端增加独立协议入口、格式表与固定 fixtures，复用共同的原生边界和玩法验收；保持2225原生直通、1001现有路径，在同一 DLL 中按连接协议选择适配。

下一版本验收必须包括：原生2225不回归、1001不回归、新协议全矩阵、混合收件人广播、同时在线/断线重连、未知版本拒绝。不要通过交替构建不同 canary DLL 来宣称一个插件同时支持多版本。
