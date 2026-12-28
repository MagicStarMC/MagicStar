# 协议与验收矩阵

## 26.60 服务端

1.0.0 的五个服务端目标请查[版本对照和玩家端口](multi-backend.md)及[同服记录](releases/1.0.0.md)。下表保留 0.3.2 双入口构建和 1.20 回环实验的对照。

| 客户端 | 协议号 | 入口与验证范围 |
| --- | --- | --- |
| 26.60 / 26.65 | 2225 | BDS 原生处理。26.65 有模拟客户端记录 |
| 26.70 | 2259 | NetherNet，已有 Windows 正版客户端进世界记录 |
| 26.00、26.10、26.20 / 26.21、26.30、26.40、26.50 / 26.51 | 924、944、975、1001、2168、2193 | RakNet。26.50 与 26.70 有双人重连、举盾和 30 分钟同服记录 |
| 1.21.0 至 1.21.132 | [16 组协议](../src/MagicStar/PacketAdapters/P121/P121Protocol.h) | RakNet，均有离线进服记录。1.21.93、1.21.131 另有正版客户端在线进服记录 |
| 1.20.40 至 1.20.80 | 622、630、649、662、671 | [实验分支回环测试](bedrock-1.20.80-lab.md)，默认关闭。已验证协商和空闲回收，正版登录与进世界待测 |

[注册表](../src/MagicStar/ProtocolRegistry.cpp)记录协议身份，原生协议由后端决定。判断跨版本能否加入，还要核对[入口路由](../src/MagicStar/Runtime/MixedNativeLane.h)、[配置与启动日志](multi-backend.md#连接排障)以及真实客户端到达的阶段。

复测时记录插件版本、协议、入口和客户端类型。依次记录网络设置、在线认证、资源包、出生和断线重连。双人测试再核对留服者看到的状态，详见[验收流程](agent-workflow.md)。

---

# 历史记录 · p975 后端

以下内容保留 F001 至 F003 的原始方案、探针和验收结论。文中的版本开关和发布条件仅适用于当时的构建。

## 版本范围

| 客户端 | Network protocol | 目标状态 | BDS 处理 |
| --- | ---: | --- | --- |
| 1.26.10 | 944 | 计划支持 | 连接表记录 944，按旧版 adapter 写包 |
| 1.26.20 | 975 | F001 基线 | 原生 p975 透传 |
| 1.26.30 | 1001 | F003-S5D entry-only Login validation diagnostic；生产仍 disabled | 默认原生拒绝；完整 canary opt-in 后只改写 Request/Login 协议整数并记录受控入口计数 |
| 1.26.40 | 2168 | F003-S3C 身份 provenance + S4C5 所选包身份参考目录，runtime disabled | 生产合同尚未登记，按未知协议拒绝 |
| 1.21.50 | 766 | 禁用/研究 | 精确拒绝，不进入生产 allowlist |

版本整数证据：本机 gophertunnel `v1.56.0` 的 `minecraft/protocol/info.go` 声明
`CurrentProtocol = 975`、`CurrentVersion = "1.26.20"`；本机设计记录和 Sculk Protocol
reference commit `e61289fb9fa27d8085074f1d5856772cca9bd04d` 给出 `944/1.26.10`、
`975/1.26.20`、`1001/1.26.30` 的映射。F003-S3B 又用精确官方 BDS 动态确认了
`1001/1.26.30.5` 和 `2168/1.26.40.8` 的预登录协议身份；这仍不是 Login、schema 或 codec
证据，生产启用前还需真实 Login、资源包及 StartGame 抓包确认。禁止按版本号递增猜测协议。

S4C5 的独立 `P2168ReferencePacketCatalog.h` 固定 gophertunnel commit
`b36ddade9b46092f7520c4bc5d0cf0ae00c69e31` 的 13 项所选初始包 ID、预期方向、符号与源文件路径。
它是不可转换为生产 AdapterKey 的参考元数据，不表示完整覆盖、schema 等价或 p2168 进服通过；
`kModernTargets` 中对应 protocol 仍为空，生产注册表与 adapter-pair 策略保持拒绝。
完整出处和校验边界见 [local verification records)。

本机 BDS 日志曾打印 protocol 944，但 `country-remake` 的独立验收记录指出这属于 LeviLamina
横幅错误值；官方 `bedrock-server-1.26.20.5.zip` 和 p975 gophertunnel 客户端均已用于同一
测试服。BDS patch/version 以官方包、Build ID 和可复现 fixture 为准，不能只看启动横幅。

## 单端口验证

Ping 固定广告 p975，不修改 Ping 字段。版本选择发生在真实连接后的
`RequestNetworkSettingsPacket::mClientNetworkVersion`：

| 场景 | 预期 |
| --- | --- |
| Ping | 一直返回 p975 原始 BDS 数据 |
| Client 944 | 读取 944，若 adapter 未启用则受控断开 |
| Client 975 | 读取 975，进入原生 BDS 登录和游戏 |
| Client 1001 | 默认原生版本拒绝；仅 S5A 隔离 canary ready 时记录 1001，并向 BDS 转交 canonical 975 |
| Client 1.26.40 | 读取 2168；生产合同未登记，按 unknown fail closed，不写入连接表 |
| Client 766/未知 | 不写入连接表，立即断开 |

如果 Bedrock 客户端 UI 因 Ping 版本不匹配而阻止加入，这属于必须记录的客户端行为；不能用
伪造 Pong 掩盖它。首版文档应提供手动输入同一地址/端口的路径。

F001 的自动化探针只把 server-to-client PlayStatus 状态 `1`（client outdated）或 `2`
（server outdated）认定为版本拒绝；缺失、畸形、登录成功或认证阶段错误都失败。最终 release
package 在隔离服 `online-mode=true` 下对 1001、766 和未知协议稳定得到状态 2/1/2，944 的
多次重试得到状态 1；一次 UDP close 竞态丢失 PlayStatus 被严格探针保留为失败证据。

## 支持定义

版本只有完整通过下列能力才可以写作“支持”：

- 在线身份验证、加密握手和登录失败路径。
- NetworkSettings 压缩阈值/算法和批处理。
- ResourcePacksInfo/Stack/ClientResponse/Chunk 流程。
- PlayStatus、StartGame、biome/entity/item registry。
- 移动、聊天、方块、实体、背包、容器、交易、命令、配方和 chunk。
- 断线、重连、服务器 drain、世界切换和长连接稳定性。

只通过 Login 或看到 StartGame 不等于版本支持。

## F003-S1 现代 bootstrap 门

F003-S1 只定义证据合同，不改变 admission。1.26.30/p1001 必须同时通过以下六个独立门，
且每个门为 `Verified` 才能进入后续 adapter 切片：

1. protocol identity
2. packet ID map
3. schema diff
4. golden round-trip
5. required bootstrap coverage
6. LL/BDS hook ABI

当前 p1001 的 13 个 bootstrap 包需求（Login、NetworkSettings、资源包序列、PlayStatus、
StartGame、biome、ItemRegistry 等）全部标记为 `ReferenceOnly`；因此评估结果必须是 blocked，
`ProtocolRegistry` 仍只启用 p975，生产 adapter 表保持为空。F003-S1 当时没有 1.26.40 protocol
identity，评估在第一道门直接返回 `MissingProtocolIdentity`；S3B 的外部验证结果尚未由 S3C
写入生产合同，因此当前评估行为不变。任何关键包 `lossy`/`drop`、重复 report、非法枚举或
不完整覆盖都 fail closed。

这些门是 evidence-only 状态，不是运行时授权；只有后续切片在独立抓包、脱敏、hash、schema
round-trip 和 ABI 验证全部完成后，才可以单独打开 p1001。

## F003-S2 capture manifest

F003-S2 对 13 项 p1001 bootstrap fixture 做纯内存预检，自动检查完整覆盖、重复项、fixture
索引、方向/协议对、来源一致性、redaction/长度/hash 以及 wire payload evidence。它不读取文件、
不保存 live payload，也不连接运行时 hook。

packet ID 必须按捕获所在的 wire side 解释：C2S fixture 位于 adapter source/client side，因此
必须等于 requirement 的 source packet ID；S2C fixture 位于 adapter target/client side，而
requirement key 保存 canonical p975 source ID，两者允许不同，manifest row 显式建立对应关系。
同一方向重复 client-wire ID、混用不同 capture run、遗漏/重复 requirement 都 fail closed。

`ValidForReview` 只表示全部 13 项 fixture 通过结构、安全和 retained-redacted payload 检查，
**不等于** `EvidenceState::Verified`，不会改变 activation gate、production adapter table 或
`ProtocolRegistry`。当前仓库仍没有真实 p1001 payload；metadata-only/reference manifest 只能
得到 `MissingWirePayload`。S3B 已外部验证 1.26.40/p2168 身份，但该结果不提供 wire payload。

## F003-S3A schema fingerprint

F003-S3A 为每一项 canonical p1001 bootstrap requirement 定义纯结构 fingerprint。descriptor
只包含协议/方向/client-wire packet ID、严格递增的顶层字段 ordinal、显式大小端 wire type、
required/optional/repeated、受限 condition/nested-schema/enum-domain tag，以及固定来源 revision。
canonical bytes 使用版本化 magic、显式 big-endian 整数、稳定 enum code 和 u16 长度前缀；不依赖
C++ 对象布局、地址、JSON/map 顺序或编译器反射字符串。

这是 **top-level、ReferenceOnly 的 schema identity**：它可以检测两份 reference descriptor
是否发生结构漂移，但不能证明 packet ID/schema 与 p1001 真实 wire 一致。成功结果也不会把 target
或 requirement 提升为 `Verified`，不会通过 golden/coverage/ABI gate，不会填充 production adapter
table、启用 p1001 或安装 hook。S2C fingerprint 使用 client-wire packet ID；在目标 ID 尚未独立核验
时，不能把 canonical p975 source ID 当作已确认的 p1001 ID。

fingerprint 输入和产物都不得包含 raw payload、payload hash、JWT/证书/密钥、XUID/GUID/player、
地址、时间、聊天内容、skin/client identity 或运行时/世界字段值。tag 只能是最长 64 字节的 lowercase
ASCII schema 标识符，provenance 每项最长 128 字节且不得来自运行时。Login 和 StartGame/biome/item
registry 的真实数据不会为了满足 manifest/golden 门而持久化。现有 SHA-256 helper 在固定 52024
字节 canonical 上限之后调用，但内部仍使用有界临时分配，因此不宣称全链路 allocation-free。

schema fingerprint、synthetic golden 和 captured-wire evidence 是三种不同证据。F003-S3A 只完成
第一种；后两种以及完整 nested schema、目标 codec 和真实客户端行为仍是后续 gate，当前 p1001
继续 disabled；1.26.40/p2168 只具备外部资产/预登录身份结果，生产合同仍保持 unknown。

## F003-S3B 官方资产与预登录身份

F003-S3B 的探针直接使用 RakNet，只发送一个 RequestNetworkSettings application packet，
`login_packets_sent=0`。NetworkSettings body 只作为 `1..64` 字节 opaque 数据识别，不借用
p975 schema。版本拒绝只接受四字节 PlayStatus 状态 1/2，或该 PlayStatus 后紧跟一个 bounded、
零 subclient 的 Disconnect；其他额外包、未知包、坏长度或状态全部 fail closed。

| BDS | Protocol | 官方 ZIP | ZIP 结构 | bedrock_server.exe | 签名 / Build ID | 动态控制 |
| --- | ---: | --- | --- | --- | --- | --- |
| 1.26.30.5 | 1001 | 83,725,962 bytes; SHA-256 `ba45398e0a611d570732ffbddbc4d195d0902fd4437cbb9e371dfccb4b290e37` | 9,759 entries; 293,209,395 expanded bytes | 207,170,376 bytes; SHA-256 `faab0dd816aa146896c22d15b90effb51d2b27724ab675cd48151c45b42ee7fc` | Microsoft Authenticode `Valid`; thumbprint `AB172913A2960A224809EE8A0C371CD47A079B72`; Build ID `46323734` | p1001 NetworkSettings; p1000/p1002 VersionMismatch |
| 1.26.40.8 | 2168 | 94,954,789 bytes; SHA-256 `7b649671e1d88f8bd1499c580910f099e27533efc213f9faf5a5c68dd41a77c9` | 10,915 entries; 317,107,941 expanded bytes | 219,248,496 bytes; SHA-256 `e7775e636b9fdcbc354823d92d0c22c12738a2141d12557d856744293d258372` | Microsoft Authenticode `Valid`; thumbprint `1D77A9B9E8FE2075D9AD15123257FB90DB0DA4A1`; Build ID `48609425` | p2168 NetworkSettings; p2167/p2169 VersionMismatch |

两者均来自固定 `https://www.minecraft.net/bedrockdedicatedserver/bin-win/` URL，签名主体为
`Microsoft Corporation`。成功只证明精确资产来源和 no-Login 协议身份；
`codec_runtime_development_authorized=false`，不会提升 schema/golden/coverage/ABI gate，不填充
production adapter table，也不启用 p1001 或 p2168。

## F003-S3C 身份 provenance 隔离

F003-S3C 把 S3B 的两个 exact official asset/no-Login identity 写入独立 C++ provenance 表。
该表与 bootstrap 的 `EvidenceState`、target 和 evaluator 在物理存储及 C++ 类型上隔离；exact
lookup 只表示能找到已记录的身份来源，不表示版本支持，也不授权 Login、schema、golden、ABI、
codec 或客户端行为。

p1001 bootstrap target 和全部 13 项 requirement 仍为 `ReferenceOnly`。1.26.40 bootstrap target
仍是 protocol-null，evaluator 仍返回 `MissingProtocolIdentity`；p2168 没有 packet catalog、
`ProtocolRegistry` 项、adapter pair 或 adapter row。production adapter table 保持为空，p1001 和
p2168 均保持 disabled。

## F003-S4A p1001 bootstrap reference catalog

F003-S4A 增加一个 value-free、header-only 的 p1001 bootstrap packet reference catalog。来源固定为
Sandertv/gophertunnel Git commit `6353c49baf32edb06fb6af7a3c9c29baff9e2f6f`，并分别引用
`minecraft/protocol/info.go` 与 `minecraft/protocol/packet/id.go`。该 commit 声明 upstream protocol
`1001`、upstream version `1.26.30`；13 行 catalog 只把现有 canonical requirement key 和明确的
client-wire packet ID、上游 packet symbol 建立一一对应。

这是独立上游实现的固定参考，不是 Mojang 官方 `1.26.30.5` wire、schema、codec 或客户端行为
证明，也不代表版本支持。catalog-local `ReferenceOnly` 状态不会转换成 `EvidenceState`，不会通过
activation gate，不会授权 adapter、registry、runtime hook 或 codec。catalog 不包含 payload、hash、
身份或世界数据；p1001 仍 disabled，p2168 没有 catalog row，使用 p2168 requirement key 的 lookup
不会命中，production adapter 表继续为空。

## F003-S4B catalog-bound schema fingerprint v2

F003-S4B 新增独立、header-only 的 v2 canonical fingerprint，把 S3A 的完整 v1 schema canonical
bytes 与 S4A 的固定 p1001 reference catalog 行绑定。外层记录 catalog format/ID、Git commit、精确
upstream packet symbol、方向、requirement 协议对、source packet ID 和 client-wire packet ID；不编码
repository、path、license、upstream version、官方资产或运行时值。两种 catalog lookup 必须命中同一
完整 `ReferenceOnly` 行，因此会拒绝 v1 允许的错误非零 S2C wire ID 和跨行 wire identity。

该结果仍是 **value-free、reference-only、non-authorizing** 的结构身份，不是 Mojang official schema、
真实 wire、codec、golden round-trip 或客户端行为支持证据。独立 `CatalogBoundSchemaTrust` 不转换为
`EvidenceState`，不会通过 bootstrap gate、填充 adapter/registry、安装 runtime hook、授权 codec 或
启用 p1001。p1001 继续 disabled，p2168 继续 unknown 且没有 catalog；descriptor、canonical bytes 和
digest 均不持久化 raw payload、身份、世界字段值或其他运行时数据。

## F003-S4C1 reference bootstrap body codec

F003-S4C1 增加独立、header-only、无状态的 reference codec，只覆盖三个精确 packet body：C2S
RequestNetworkSettings（ID 193，4 字节 big-endian protocol）、S2C NetworkSettings（ID 143，10 字节）
和 S2C PlayStatus（ID 2，4 字节 big-endian status）。它明确不处理 packet ID/header、subclient、batch、
compression、encryption 或 RakNet framing。NetworkSettings 的字段顺序固定为 little-endian threshold、
little-endian algorithm、单字节 bool、单字节 throttle threshold 和 little-endian finite float；algorithm
只接受 `0`、`1`、`0xffff`，PlayStatus 只接受 `0..9`，Request protocol 只接受 `975/1001`。

来源固定为 Sandertv/gophertunnel p975 `v1.56.0` commit
`2fcb63f75180dc8e107abb43a80875bd4e202ccf` 与 p1001 commit
`6353c49baf32edb06fb6af7a3c9c29baff9e2f6f`；S4C1 的这三个 packet schema 文件在两 commit
byte-identical。
合同绑定 S4A catalog 行和 S4B descriptor。测试中的 body 常量是人工构造的 schema KAT，不是抓包、
wire fixture、payload hash 或 `FixtureEnvelope`，因此不构成真实 wire/golden evidence。

成功结果最多带 codec-local `ReferenceOnly` trust；它不转换为 `EvidenceState`，不产生
`ConversionReport`，不填充 adapter row/registry，不安装 hook，也不授权 BDS/runtime API。p1001 继续
disabled，p2168 继续 unknown，golden round-trip gate 不会因人工 round-trip 提升；这三个 body codec
不能被描述为 p1001 支持证据。

## F003-S4C2 ResourcePackChunkRequest reference body codec

F003-S4C2 在 S4C1 之外增加第四个精确 reference body codec：C2S ResourcePackChunkRequest
（ID 84）。它仍只处理 packet body，不处理 packet ID/header、subclient、batch、compression、
encryption 或 RakNet framing。来源固定为上述两个 gophertunnel commit 的
`minecraft/protocol/packet/resource_pack_chunk_request.go`：p975 file blob
`c309f160f248d00478070262a42e858ba8c80d05` 使用 UUID string、`ChunkIndex uint32` 和 `io.Uint32`；
p1001 file blob `896b2bc9d7422ff689efe6b346b407c7728ba63c` 使用相同 string 字段，但改为
`ChunkIndex int32` 和 `io.Int32`。

string 的 wire 形式是 canonical varuint32 字节长度前缀后接原始字节；codec 拒绝非 canonical、
截断或越界的长度。测试只使用借用的 opaque artificial pack ID，不把它解释为真实 UUID、资源包身份
或 captured payload。两版本在 `0..INT32_MAX` 范围内的 chunk index 都是相同的四字节
little-endian 编码；S4C2 只记录 p1001 -> p975 的非负转换，p1001 负数 fail closed，不据此推导其他
方向或范围的兼容性。

S4C1 与 S4C2 合计只有四个 reference body codecs。人工 body KAT 和 round-trip 不是 captured-wire、
fixture 或 golden evidence，不提升 `GoldenRoundTrip`、bootstrap coverage、adapter、registry、hook
或 runtime 状态，也不产生生产授权。p1001 继续 disabled，p2168 继续 unknown；这些 reference codec
不能用于宣称 1.26.30 可以连接或已经获得版本支持。

## F003-S4C3 ResourcePackClientResponse reference body codec

F003-S4C3 在 S4C1/S4C2 之外增加第五个精确 reference body codec：C2S
ResourcePackClientResponse（ID 8）。它仍是 body-only、`ReferenceOnly`，不处理 packet ID/header、
subclient、batch、compression、encryption 或 RakNet framing。来源固定为上述两个 gophertunnel commit
的 `minecraft/protocol/packet/resource_pack_client_response.go`；p975 与 p1001 文件共享 Git blob
`ce20e832ac6f91a139f452f2dd573864abf3778a`，wire-bearing source byte-identical。

body 依次编码单字节 response、little-endian `uint16` string count，以及该数量的 canonical
varuint32 字节长度前缀 opaque string。response 只接受 source-defined 的 `1` Refused、`2` SendPacks、
`3` AllPacksDownloaded 和 `4` Completed。pinned `Marshal` 不强制 response/list 状态组合，因此 codec
同样只验证 enum 与 schema，不推断资源包状态规则；空字符串、重复字符串、空 SendPacks 和其他 response
携带非空列表仍是 schema-valid。测试只使用人工 opaque 值，不包含真实 pack identity 或 captured payload。

decode 使用 caller-owned `string_view` workspace，成功后的 entry 借用输入字节；encode 使用 caller-owned
byte scratch。容量只来自 wire type（count 为 `uint16`、各字符串长度为 `uint32`）和 caller spans，不发明
固定 item/body 限制。失败保持 workspace/output 原子不变；encode 拒绝 scratch 与 output 或任一 borrowed
string alias，p1001 到 p975 的转换在完整验证后使用 overlap-safe copy，支持 exact、left 和 right overlap。

S4C1 至 S4C3 合计只覆盖 13 个 bootstrap requirements 中的 5 个 reference body codec。人工 body KAT
和 round-trip 不是 capture、fixture 或 golden evidence，不提升 schema、`GoldenRoundTrip` 或 bootstrap
coverage gate，不填充或启用 adapter、registry、runtime hook。p1001 继续 disabled，p2168 继续 unknown；
这些 codec 不能用于宣称 1.26.30 可以连接、已获得客户端支持或 runtime 支持。

## F003-S4C4 reference packet framing 与 plain batch envelope

F003-S4C4 增加独立、header-only、`ReferenceOnly` 的完整 packet framing 和 plain batch envelope codec。
packet header 是 canonical varuint32：bits 0..9 为非零的 10-bit packet ID，bits 10..11 为 2-bit sender
subclient，bits 12..13 为 2-bit target subclient；bits 14..31 保留并 fail closed。plain batch payload 是
重复的 canonical varuint32 非零 entry 长度及其完整 packet bytes；outer batch header 固定为 `0xfe`。
S4C1 至 S4C3 的 body-only 覆盖仍为 13 个 bootstrap requirements 中的 5 个，并未因 framing 增加 body
schema 覆盖。

compression envelope 使用显式协商状态。`BeforeNegotiation` 时 `0xfe` 后直接是 plain batch payload，
没有 algorithm marker；Flate 或 Snappy 协商后必须有 marker，`0xff` 表示 plain，匹配协商算法的 `0`
Flate 或 `1` Snappy 只分类为 `NeedsDecompression`。compressed bytes 保持借用且不被解析；本切片不引入
Flate/Snappy 依赖，不执行解压或 post-decompression 隐私扫描，缺失、未知或与协商不匹配的 marker 均
fail closed。entry 数量只受 wire `uint32` 长度和 caller workspace 约束，不把上游可选的 812-entry
decoder policy 发明成 wire limit；空 batch 按固定 encoder/decoder 行为接受。

来源固定为 Sandertv/gophertunnel p975 commit
`2fcb63f75180dc8e107abb43a80875bd4e202ccf` 与 p1001 commit
`6353c49baf32edb06fb6af7a3c9c29baff9e2f6f`。两版本的 packet header、compression 常量和
NetworkSettings algorithm schema 共享 source blob，但 encoder/decoder implementation blob 各不相同；
本地合同只记录共同 wire 结构，并采用严格、fail-closed 的 reference policy，不声称上游实现相同。

现有人工 body 可以组成完整 synthetic packet 和 batch，用于分层 KAT；这些字节不是 capture、fixture、
captured full-packet golden 或真实客户端行为证据，因此不提升 `GoldenRoundTrip`、coverage、framing、
compression 或 ABI gate。S4C4 不处理 encryption、RakNet、private BDS packet ABI 或 runtime hook，也不
填充 production adapter table。p1001 继续 disabled，p2168 继续 unknown，adapter table 保持为空；
reference framing 不能用于宣称 1.26.30 可以连接、已获得客户端支持或 runtime 支持。

## F003-S5A p1001 隔离 Login canary

S5A 是为了尽快测量 26.3x 纵向登录路径的受控实验，不是 production adapter。它必须同时满足两个
独立开关：构建时显式设置 `p1001_login_canary=y`，运行时环境变量精确等于
`MAGICSTAR_P1001_LOGIN_CANARY=isolated`。默认构建、未设置环境变量或值不完全匹配时都不安装
Login hook，p1001 继续走 BDS 原生版本拒绝。Ping 仍逐字节保持 p975 原始响应。

基础 RequestNetworkSettings/connection-close hooks 仍按 F001 顺序安装和整体回滚。双重 opt-in 后才尝试
`ServerNetworkHandler::$handle(NetworkIdentifier const&, shared_ptr<LoginPacket>)`；只有返回成功后 canary
ready 才对新连接可见。Login hook 解析或安装失败只关闭 canary，不卸载已经验证的基础 hooks，也不影响
p975。停服时先清除 ready，再卸载 Login、close 和 Request hooks，最后清理 listener 与内存会话。

canary 只执行两次整数改写：RequestNetworkSettings 捕获真实 1001、以局部 packet 的 975 调用 BDS；
同一连接随后只有一次 `Pending -> LoginForwarded` 原子转换成功时，才把已解码 Login 的 protocol 1001
改为 975 并调用原 handler。key、connection token、protocol、state、10 秒 TTL 或 128 pre-auth cap 任一
不匹配都 fail closed；无 session、超时和重复 p1001 Login 不进入原 handler。Pending 与 LoginForwarded
共同占用 cap 并受 TTL，PlayerConnect、断线和停服继续使用现有认证/清理路径。

MagicStar 不读取、复制、序列化、hash 或记录 Login 的 ConnectionRequest、JWT、用户名、XUID、skin、
client data、聊天或 packet bytes；既有 `sessionIdentity()` 只为内存会话 key 临时派生地址/GUID，不写日志或
新增持久化。认证与身份校验仍由 pinned BDS `online-mode=true` 原生完成。
日志只允许固定 stage、protocol 整数和泛化结果。`ProtocolRegistry.cpp` 的 p1001 row 仍是 disabled，生产
adapter table 仍为空，全部 ReferenceOnly/schema/golden/coverage/framing/compression/ABI gate 均不提升。

隔离运行矩阵如下，所有真实客户端步骤都使用新建的 ignored server copy、allow-list、随机高 UDP 端口、
可丢弃世界和单客户端：

| 构建 / 运行开关 | p975 | p1001 | 判定 |
| --- | --- | --- | --- |
| 默认构建 | 原生登录 | 原生版本拒绝 | 必须与 F001 基线一致 |
| canary build，无变量或错误值 | 原生登录 | 原生版本拒绝 | Login hook 不安装 |
| canary build，`isolated`，Login hook 失败 | 原生登录 | 原生版本拒绝 | 只关闭 canary，基础 hooks 保留 |
| canary build，`isolated`，Login hook ready | 原生登录 | 允许一次配对 Request/Login 改写 | 仅限隔离测量，仍非支持状态 |

真实 26.32 客户端只能在默认/Canary 构建、C++/Go 回归、package、隐私审计、raw Pong、p975 和相邻协议
控制、hook ready 及服务器存活全部通过后进入。只保留“到达阶段、客户端可见错误、服务器是否存活”三类
结果。崩溃、未知 packet 行为、身份数据进入日志或世界异常时立即停止并丢弃该世界。回滚必须停服，清除
环境变量并部署 default-off/此前验证 DLL；SessionMap 只在内存中，重启无需迁移。

即使客户端完成在线认证、PlayerConnect、StartGame、移动或聊天，也只证明该次 canary 的到达范围。
ResourcePack、registry、world/chunk 和持续游戏包尚未全部验证，因此不能把 S5A 写作 p1001/1.26.30 支持。

S5A 自动隔离结果：default-off build 即使设置运行变量仍原生拒绝 p1001；canary build 未设置变量也原生
拒绝；只有双重 opt-in 才让 p1001 依次到达 RequestNetworkSettings、NetworkSettings 和 decoded Login。
p975 在全部矩阵行均到达 Login，p1000/p1002 保持版本拒绝。相同 BDS 进程中，MagicStar enable 前与
canary ready 后的 raw Pong 均为同一份 160 字节响应，SHA-256
`0EE7DA84B89F5E7F2728507DD7586F572FA56E09AF45EB31227D945E47E6A70B`。真实 26.32 Ping 正常并完成
Request/Login forwarding，但持续停留在“连接外部服务器”，最终由主机断开；BDS 仍存活且 allow-list 未完成
身份填充。因此 S5A 以负面的 post-Login 结果结束，不能写作 p1001 支持。

## F003-S5B p1001 隔离握手阶段探针

S5B 只定位 S5A 的首个未知边界，不转换 packet。它复用 canary build，并要求两个运行变量都精确等于
`isolated`：`MAGICSTAR_P1001_LOGIN_CANARY` 和 `MAGICSTAR_P1001_STAGE_PROBE`。默认构建、任一变量缺失或
错误、Login canary 未 ready 时都不安装 stage probe。p1001 registry 继续 disabled，production adapter
table 与全部 evidence/coverage gate 保持不变。

探针只观察三个固定阶段：

| Stage token | 观察边界 | 明确不代表 |
| --- | --- | --- |
| `server_to_client_handshake_send_call` | `NetworkSystem::send` 收到 packet ID 3 的调用 | UDP 已发送或客户端已收到 |
| `client_to_server_handshake_handle` | payload-free packet ID 4 已进入 typed BDS handler | native handshake 已成功完成 |
| `player_connect_event` | LL `PlayerConnectEvent` 到达，随后才执行现有 SessionMap 认证转换 | StartGame、进世界或可持续游玩 |

每条 occurrence 只写固定 stage token、原始 protocol `975/1001` 和该 stage+protocol 在本次 enable 周期内的
单调 `uint64` count。协议关联复用现有 `sessionIdentity()` 与 SessionMap key/token 比对，因此会临时派生
endpoint/GUID key；它不增加身份字段、持久化或日志输出。探针不读取 handshake payload、packet bytes、
ConnectionRequest/JWT、玩家/XUID/skin/client data、disconnect message 或 session summary，也不把
endpoint/GUID 值传给 logger。

入站 typed hook 是 probe-ready 的必要条件；安装失败只关闭 S5B，保留 S5A。较宽的
`NetworkSystem::send` hook 是可选观察点，失败只令 S2C stage unavailable。停服顺序固定为 probe-ready
false、send hook、inbound hook、Login hook、connection-close/Request hooks。全部 origin 参数原样透传。

| 构建 / 运行开关 | S5A Login canary | S5B stage probe |
| --- | --- | --- |
| 默认构建，即使设置两个变量 | 不编译 | 不编译 |
| canary build，仅 Login 变量 | ready（若 hook 成功） | 不安装 |
| canary build，仅 stage-probe 变量 | 不 ready | 不安装 |
| canary build，两个变量，inbound hook 失败 | ready | 不 ready，S5A 保留 |
| canary build，两个变量，inbound 成功/send 失败 | ready | C2S + PlayerConnect 可用，S2C unavailable |
| canary build，两个变量，全部 hook 成功 | ready | 三个 stage 可用 |

p975 必须先在同一构建证明每个已启用观察点。只有此控制通过后，p1001 的 `S2C=0` 才表示同一入口没有
被观察到；`S2C>0/C2S=0` 把边界缩到服务端 send-call 之后、客户端 handshake handler 之前；
`C2S>0/PlayerConnect=0` 把边界缩到 native handshake handler 与 PlayerConnect 之间；`PlayerConnect>0`
才允许下一切片研究 ResourcePacksInfo/StartGame。重复 count 只表示重复调用，不推断多个玩家或会话。

上游交叉核验没有发现 p975/p1001 的 ES384、ECDH 或 SHA-256 handshake 算法差异。Prismarine
`bedrock-protocol` commit `95ff7a10d9873c214f0df8a7bfb65b89fd55081c` 只佐证 Login 后 S2C/C2S handshake
状态序列，不提供 p975/p1001 完整 schema。Mojang protocol docs commit
`7330880ab78ef001cad0b9cdfedb3aa3eaa6d4af` 的当前 schema 是 p2169；其历史 changelog 只证明 p995/p997/
p999 期间 StartGame 持续变化，不能授权 p1001 字段布局。因此 S5B 不借这些资料猜测或启用转换。

Endweave commit `cbbaf792ac43701d07358e5dc702c1e1fb04704f` 可作为 p975->p1001 差异候选清单：它在
Endstone 的明文 packet receive/send events 上实现 Python pipeline，并包含 StartGame 等字段级处理；但它
没有 RakNet、compression、encryption 或独立 auth transport，且默认 raw passthrough、修改 server-list
version、失败时可落盘 payload。这些行为不能移植进 MagicStar。后续只能固定 commit、逐包交叉核验并独立
实现严格 C++ adapter；不能加载 wheel，也不能把 Endweave 的 can-connect 反馈当作当前 BDS 的支持证据。

PowerNukkitX commit `f4e39a427a4a8473479bb0098d97ef56386e97d3` 当前固定 p2168/1.26.40，其历史 p975 和
p1001 提交可交叉核验登录状态机、compression/encryption 切换顺序以及 packet schema。它是完整 Java
server，不是版本 translator，StartGame/resource-pack/runtime registry 又依赖完整世界状态。仓库根 LICENSE
为 LGPL-3.0，而 build metadata 另称 MIT；许可证边界未澄清前禁止复制或逐行翻译代码，只记录协议事实和
独立来源。当前 p2168 codec 还来自外部 `bedrock-connection` dependency，不能仅凭 PowerNukkitX 授权适配。

## F003-S5C p1001 隔离 raw stage 诊断

S5B 最新真实 p1001 客户端测量中，`request_forward` 与 `login_forward` 均成功，但
`server_to_client_handshake_send_call`、`client_to_server_handshake_handle` 和 `player_connect_event` 三个
correlated stage 均为零。该结果混合了 identity/SessionMap lookup、connection token mismatch、10 秒 TTL
以及 hook coverage，不能解释为客户端未认证，也不能解释为 BDS 未生成或未发送握手。S5C 只增加不依赖
SessionMap 关联的 raw entry 诊断，用来把“入口未发生”和“入口发生但关联失败”分开；它仍不是版本支持。

fresh p975 真人窗口已经命中 native auth、ID-3 `NetworkSystem::send`、C2S handshake 和 PlayerConnect，
并观察到 Spawn 与正常断开。`ServerToClientHandshakePacket::write(BinaryStream&)` 的 concrete hook
raw=0，证明该 hook 不覆盖真实路径；因此 write 不属于 S5C raw 观察点，也不能据此推断 serialization
或 wire delivery。

S5C 增加第四个精确开关 `MAGICSTAR_P1001_STAGE_DIAGNOSTIC=isolated`。它仍要求 canary build，并要求
`MAGICSTAR_P1001_LOGIN_CANARY=isolated`、`MAGICSTAR_P1001_STAGE_PROBE=isolated` 同时成立且 S5A/S5B
均 ready；缺少任一条件、值不完全匹配或默认构建时都不安装 S5C hooks。诊断只允许以下四个固定 raw
stage token：

| Raw stage token | 观察边界 | 明确不代表 |
| --- | --- | --- |
| `native_auth_success_callback_entry` | native auth success callback 入口被调用 | 在线身份验证已经成功 |
| `server_to_client_handshake_send_call_uncorrelated` | handshake 的 `NetworkSystem::send` 调用在关联前被观察到 | UDP 已发送或客户端已收到 |
| `client_to_server_handshake_handle_uncorrelated` | client-to-server handshake typed handler 入口在关联前被观察到 | native handshake 已成功完成 |
| `player_connect_event_uncorrelated` | LL PlayerConnect event 在 SessionMap 关联前到达 | StartGame、进世界或可持续游玩 |

raw 日志每条只包含固定 stage token 和该 stage 在当前 enable 周期内的单调 `uint64` count；不记录 protocol、
endpoint/GUID、connection token、SessionMap key 或其他身份字段。新增 auth hook 不读取任何参数、payload、
JWT 或 stream，只在函数入口增加固定计数并原样调用 origin。其余 raw 观察点同样不得读取 handshake
payload、packet bytes、身份数据或断线文本。

只有新增 auth hook、S5B 既有 inbound/send hooks 和 PlayerConnect listener 全部可用，且前三个
开关、S5A ready 和 S5B ready 仍成立时，S5C 才能置 ready。raw send、raw C2S 和 raw PlayerConnect
计数发生在既有 S5B hook/listener 的关联或生命周期处理之前，不另装三组 hook。新增 auth hook 解析或
安装失败必须仅把 S5C ready 清零并卸载已安装的 S5C auth hook；S5B 及其 correlated hooks 保持 ready。
完整停服的回滚顺序为：S5C ready false、S5C auth hook、S5B ready false、S5B
send/inbound hooks，再进入既有 S5A/base lifecycle，卸载 Login、connection-close/Request hooks，最后清理
listener 和内存会话。不得让部分 S5C hook 对新连接可见。

S5C 提供仅用于确定性回滚验证的故障注入变量
`MAGICSTAR_P1001_STAGE_DIAGNOSTIC_FAULT`。只有 canary build、Login/Stage/Diagnostic 三个运行变量都精确等于
`isolated`，且 S5A Login hook、S5B inbound/send hooks 等 lower hooks 均 ready 后，才允许读取该变量；任一
前置 gate 缺失时不得读取、解析或记录它。真实 p975 与 p1001 客户端测量窗口必须不设置该变量。

允许值仅为 `auth_hook_install_failure` 和 `player_connect_listener_unavailable`；未设置表示正常安装。
旧值 `write_hook_install_failure` 与空值、未知值、大小写变化和过长值均为非法输入，一律 fail closed，
只允许固定日志 `MagicStar stage_diagnostic status=fault_rejected`，不得回显、截断或 hash 原值，也不得尝试
auth hook。故障命中只允许固定日志
`MagicStar stage_diagnostic status=fault_injected fault=<允许值>`，随后使用既有终态日志；不得增加自由文本。

以下每一行都必须使用全新的 BDS 进程、相同 DLL hash、无客户端连接的 isolated smoke；不得在同一进程中
切换变量或复用 hook/session 状态：

| Fault 变量 / 前置条件 | 必须执行的真实操作与注入点 | 固定 fault 日志与既有终态 | S5C 结果 |
| --- | --- | --- | --- |
| 未设置，全部前置 gate ready | 真实安装 auth，并使用真实 PlayerConnect listener | 无 fault 日志；`status=ready` | ready |
| `auth_hook_install_failure`，全部前置 gate ready | 跳过真实 auth 安装 | `status=fault_injected fault=auth_hook_install_failure`；`status=hooks_unavailable` | 不 ready |
| `player_connect_listener_unavailable`，全部前置 gate ready | 真实安装 auth；保留真实 listener 供 base/S5B 使用，只对 S5C readiness 模拟不可用，再回滚 auth | `status=fault_injected fault=player_connect_listener_unavailable`；`status=listener_unavailable` | 不 ready |
| `write_hook_install_failure`、空、未知、大小写变化或过长值，全部前置 gate ready | fail closed，不尝试 auth hook | 仅 `status=fault_rejected`，不回显原值 | 不 ready |
| 任一 canary/Login/Stage/Diagnostic gate 或 lower hook readiness 缺失 | 不读取 fault 变量，不安装 S5C hook | 无 `fault_injected`/`fault_rejected` 日志；沿用缺失前置条件的既有终态 | 不 ready |

两个合法 fault 行和非法输入行都必须同时证明 S5A、S5B 和 F001 保持 ready，S5C 不 ready，不出现任何
`unhook_failed` 或 `exception` 状态，raw Ping 不变且 BDS 进程仍存活。该机制只在 MagicStar 控制流中跳过
指定安装步骤或遮蔽 S5C readiness 输入，用于验证部分安装的逆序回滚；它不声称触发或验证 LeviLamina
resolver、hook engine 或 EventBus 的内部失败机制。

p975 与 p1001 必须使用两个相互独立的测量窗口：每个协议都启动全新的服务器进程，加载同一 DLL hash，
不设置 fault 变量，只连接一个客户端，不存在自动登录或其他背景登录流量，且所有 raw/correlated count
都从零开始。fresh p975 gate 必须证明 auth、send、C2S 和 PlayerConnect 四个 raw 点均大于零，并以同一
连接观察到 Spawn 和正常断开作为佐证；否则 p1001 的任何 raw 零值都只能记为 coverage 未证明，不能定位
协议边界。该 gate 中的 raw send 只证明 `NetworkSystem::send` 调用，不证明 packet serialization、wire
delivery 或客户端收到数据。不得用同一进程中的先后连接、遗留 SessionMap/TTL 状态或累计 count 作协议比较。

核心 S2C 解释矩阵只比较 Auth raw、Send raw 与既有 Send correlated：

| Auth raw | Send raw | Send correlated | 允许的解释 |
| ---: | ---: | ---: | --- |
| 0 | 0 | 0 | 仅在 fresh p975 gate 已通过后，说明本窗口未观察到 auth callback 入口 |
| >0 | 0 | 0 | auth callback 入口到达，但未观察到 handshake 的 `NetworkSystem::send` 调用 |
| >0 | >0 | 0 | `NetworkSystem::send` 调用已发生，但 protocol/identity/SessionMap/token/TTL 关联失败或已过期 |
| >0 | >0 | >0 | 已观察到关联后的 `NetworkSystem::send` 调用；仍不证明 serialization 或 wire delivery |

除上述四行外的所有组合均记为 `unclassified`，不得用调用次数或线程时序补推状态机。auth raw 不等于
auth success；send raw 只证明 `NetworkSystem::send` 调用，不证明 serialization 或 wire delivery；C2S raw
与 PlayerConnect raw 也只表示各自入口到达，不提升这些结论。p1001 仍只用于隔离测量，不构成生产支持。

S5C 禁止修改 10 秒 TTL，禁止转换任何包，禁止新增 adapter、registry row 或 evidence promotion，也不得
把 raw/correlated 结果写回 bootstrap gate。`ProtocolRegistry.cpp` 的 p1001 row 仍为 disabled，production
adapter table 仍为空；故障注入也不得修改 TTL、packet、registry 或 adapter。S5C 结果只能作为下一诊断
切片的边界证据。

## F003-S5D native Login validation 入口诊断

S5C 的同一 reduced-DLL 对照已证明 p975 可进入 native auth、ID-3 send、C2S handshake 和 PlayerConnect，
而 p1001 只到达 Request/Login forwarding。当前 LL 26.20 生成头声明了精确的
`ServerNetworkHandler::$_validateLoginPacket(NetworkIdentifier const&, LoginPacket const&)`，返回
`std::optional<PlayerAuthenticationInfo>`。S5D 只把它作为进一步的观测边界，不把声明当作跨 patch ABI
承诺；目标 BDS 映像仍必须通过固定 SHA-256 门。

S5D 仅在现有 canary 编译门以及 `MAGICSTAR_P1001_LOGIN_CANARY=isolated`、
`MAGICSTAR_P1001_STAGE_PROBE=isolated`、`MAGICSTAR_P1001_STAGE_DIAGNOSTIC=isolated` 三个精确运行门同时
成立时编译和安装。入口 hook 不读取 `source`、`packet` 或 optional 返回值，直接执行
`return origin(source, packet)`，并只记录固定 token `native_login_validation_entry` 与进程内单调
`uint64` count。它不触碰 ConnectionRequest、JWT、PlayerAuthenticationInfo、XUID、玩家名、包字节或
断线文本，也不改变 `online-mode=true`、ProtocolRegistry、adapter、evidence 或 Ping。

诊断 ready 现在要求 validation、auth、S5B inbound/send hooks 和 PlayerConnect listener 全部可用；发布
ready 前任何部分安装都会逆序回滚，停服时先清 ready，再卸载 validation、auth、S5B hooks。新增固定故障值
`validation_hook_install_failure` 在 auth 已真实安装后注入并回滚 auth；旧
`write_hook_install_failure`、空值、未知值、大小写变化和过长值仍只产生固定
`MagicStar stage_diagnostic status=fault_rejected`，不回显输入。故障注入只验证 MagicStar 自身的回滚，
不模拟 LL resolver 或 EventBus 内部失败。

入口计数的解释必须以同一 DLL 的 fresh p975 coverage 为前置：

| Validation raw | Auth raw | Send raw | Send correlated | 允许的解释 |
| ---: | ---: | ---: | ---: | --- |
| 0 | 0 | 0 | 0 | p975 覆盖已证明时，validation 入口未被观察到 |
| >0 | 0 | 0 | 0 | validation 入口已到达；async-auth 入口未被观察到 |
| >0 | >0 | 0 | 0 | auth 入口已到达；ID-3 send-call 未被观察到 |
| >0 | >0 | >0 | 0 | send-call 已发生，但关联失败或已过期 |
| >0 | >0 | >0 | >0 | 已观察到关联 send-call；仍不证明序列化或 wire delivery |

其它组合均为 `unclassified`。若 fresh p1001 得到 validation>0 且 auth=0，S5D 关闭 entry-probe 路线；后续
只能引入新的精确 auth ABI 证据，或另行批准 trusted-proxy 身份转移架构，不能继续堆叠私有入口 hook。

2026-08-11 的 fresh p975/1.26.20 控制使用 canary DLL
`0BD8BD395B33CEFF9D00A776C2DF7C9A8204BEB29C7D2AB8FBE6B6CCE7954B31`，且未设置 fault。validation、native
auth、ID-3 `NetworkSystem::send`、C2S handshake 和 PlayerConnect 的 raw count 均为 `1`；同一窗口的 p975
相关 send/C2S/PlayerConnect count 也均为 `1`。客户端进入世界后正常断开，服务器通过同一 stdin 通道正常
停服，UDP `57057` 释放且没有目标进程残留。该结果只关闭 p1001 解释所需的 p975 coverage prerequisite；
它不证明任何 p1001 schema、序列化、wire delivery 或生产支持，也不把玩家身份写入本仓库。

2026-08-12 的 fresh p1001/26.30 控制使用同一 canary DLL。客户端产生两次 `request_forward`、两次
`login_forward`，并两次进入 `native_login_validation_entry`；native async-auth、ID-3 send、C2S handshake、
PlayerConnect 及其相关 stage 均为零。客户端显示“多人游戏连接失败/主机连接已断开”，BDS 保持存活并通过
stdin 正常停服，UDP `57057` 释放且无目标进程残留。该结果只把诊断边界定位为“validator entry 已到达、
async-auth entry 未观察到”；它不能证明 JWT/ConnectionRequest 被拒绝、不能证明 schema/serialization/wire
不兼容，也不能授权任何 p1001 adapter 或生产支持。依据 S5D stop rule，不再添加 entry-only 私有 hook；
下一步必须先取得精确 native auth ABI 证据，或另行设计并审核 trusted-proxy 身份转移安全模型。

自动化驱动位于 `tests/runtime/Invoke-S5DLoginBoundaryMatrix.ps1`。它只接受调用者提供的 disposable 部署、
marker nonce、固定 BDS/DLL SHA-256 和 UDP 端口；`-ServerExecutableRelativePath` 是 LL 启动器，
`-BdsImageRelativePath`（默认 `bedrock_server.exe.bak`）才是被锁定 SHA-256 校验的原始 BDS 映像。驱动
在启动前强制校验 `online-mode=true`、allow-list、level/world/logs 的隔离标记、端口空闲和路径非 reparse
point；每个 case 使用 stdin `stop`，要求退出码 0、Pong ID `0x1c`、端口释放、无残留目标进程和无强杀。
持久 JSON 只保留固定 MagicStar token/count、哈希、Pong 结构和生命周期事实，普通 BDS 玩家日志只在内存中
用于 allowlist 判定，case 结束后删除。

PowerNukkitX 仅作为次级 oracle：固定 HEAD
`f4e39a427a4a8473479bb0098d97ef56386e97d3` 当前为 p2168，p1001 migration commit 为
`040d4a280f778f880b2f99cb89a68303af6d5dcf`，p2168 update commit 为
`6a11aa395b4b4d7c8cf0cae599dcb424346d09dc`；精确 p975 history 尚未证明。它只能辅助核验状态流或 schema
候选，不能替代本地 hook 测量或真实 wire 证据。其仓库根 LGPL-3.0 与 POM MIT 声明冲突，在许可证边界
澄清前不得复制或逐行翻译代码。

## 包处理策略

| 类型 | 策略 |
| --- | --- |
| 连接控制包 | BDS 原生处理；hook 只选择协议和转换上下文 |
| 完全相同的包 | 经过 schema/方向/长度 allowlist 后 exact |
| 字段/枚举变化 | 当前 Packet 类 + 版本 adapter 重编码 |
| runtime ID/palette/actor/inventory/command | session-scoped 状态映射 |
| 未知 ID、尾部字节、缺失映射、坏长度 | fail closed |
| 非关键且明确允许的字段 | 可 loss/drop，但必须有指标和回滚开关 |

## 自动化测试

1. `ProtocolRegistry` 单元测试：944/975/1001 精确匹配，766/未知拒绝，重复注册失败。
2. Session map 测试：GUID 创建/替换/清理/重用、LoginForwarded 精确转换、pre-auth cap/TTL 和并发单胜者。
3. Hook smoke：在 fixture BDS 中加载插件，p975 完成登录/游戏/断开；S5A 隔离构建另验 Login hook ready。
4. Single-port matrix：同一地址/端口依次使用 944/975/1001 客户端，记录 UI/Ping 与 Login 结果。
5. Golden codec：每版本保存脱敏包，读写 round-trip 和语义不变量检查。
6. Fuzz：varint、长度、压缩、packet read/write 和 adapter 不得 panic 或无限分配。
7. Soak：长连接、频繁进退服、资源包和 chunk 压力下检查内存、线程和延迟。
8. Schema fingerprint：手写 canonical KAT、SHA-256 known answer、结构变更敏感性、13 项绑定、
   非法 enum/target/evidence/tag/ordinal/bounds 全部 fail closed。

## 发布门

- 插件只在匹配的 BDS build/ABI 下启用；自检失败则禁用旧版 adapters。
- p975 原生透传必须先稳定，p944/p1001 各自可单独关闭。
- 关键包不允许静默 `lossy`、`drop` 或 raw fallback。
- 日志不得包含 JWT、密钥、完整 skin/client payload 或未脱敏身份链。
