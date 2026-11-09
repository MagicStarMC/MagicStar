# MagicStar Protocol Plugin

MagicStar 是面向 LeviLamina / Bedrock Dedicated Server 的单端口多协议插件。
后端目标是 Minecraft Bedrock `1.26.20.5`，network protocol `975`。当前 F001 只对 `975`
做原生透传；历史版本先完成协议捕获和受控拒绝，后续 adapter 切片通过后才会声明支持：

- `1.26.10` / protocol `944`
- `1.26.20` / protocol `975`
- `1.26.30` / protocol `1001`

`1.21.50` / `766` 只列入研究队列，尚未支持。

## 当前架构

MagicStar 使用锁定 BDS/LeviLamina ABI 的原生 hook，在 `RequestNetworkSettings` 边界记录协议，
并让 canonical p975 继续走 BDS 原生在线认证。F001 尚未安装 Packet read/write 或历史 schema
转换 hook；944/1001/766/未知协议通过 BDS 原生 VersionMismatch 路径受控拒绝。

```mermaid
flowchart LR
    C["Client 944 / 975 / 1001"] -->|"one UDP endpoint"| R["RakNet + RequestNetworkSettings"]
    R --> H["MagicStar private hooks"]
    H -->|"p975 native pass-through"| W["World / gameplay"]
```

这不是纯公开 LeviLamina API 方案。它依赖 BDS 私有符号和精确 ABI，因此每个 BDS patch 必须有
独立构建、启动自检和真实客户端验收。Go/gophertunnel 保留为抓包、codec 对照和未来侧车备选，
不作为当前首版运行时依赖。

F001 的自动化负向矩阵和 p975 Login 阶段探针已通过；真实 Xbox 在线客户端的 StartGame、移动、
聊天和断开仍是发布门槛。

## 单端口行为

服务器列表 Ping 保持原始 p975 数据，不按版本修改。客户端真正连接后，在
`RequestNetworkSettingsPacket::mClientNetworkVersion` 中报告协议；MagicStar 用这个值做精确
allowlist 和每连接状态绑定。无法识别的协议会受控断开，不会选择“最近版本”。

## p1001 StartGame 实验转换

canary 构建现已包含按连接发送的 `StartGame` 格式转换。它在 p975 原始序列化结果的两个位置
补入 p1001 新增的三个字段，保留其余字段字节及发送优先级、可靠性、压缩属性和 subclient，
并关闭转换后包内的客户端地形生成开关，直到跨版本生成算法和运行时映射得到验证。
默认只支持普通世界；编辑器世界、启用 Education 的世界、格式异常及超出本地 8 MiB
预算的包会拒绝转换，并请求 BDS 断开该客户端。原始共享 Packet 不会被修改。

此路径需要 `xmake f --p1001_login_canary=y`，并同时设置
`MAGICSTAR_P1001_LOGIN_CANARY=isolated` 和 `MAGICSTAR_P1001_START_GAME_ADAPTER=isolated`。
它在网络设置协商时绑定原始协议和 connection token，独立于阶段诊断开关；新增发送 hook 安装失败
时会关闭 p1001 canary 的转发。正式构建仍不启用 p1001。

协议路由与 10 秒登录准入记录分开保存，持续到原连接关闭或服务器停止，资源包下载较慢不会使
路由过期。协商后的路由先等待 Login，只有协议、token 和未过期准入记录均匹配才进入转发阶段。
Login 前的子区块/资源包分块请求及不匹配的 Login 协议会被拒绝。路由表最多保存 128 个转换连接，
重复 owner、表满或分配失败会在转发网络设置之前拒绝。
每次查询、关闭标记和移除都核对 connection token，不匹配的旧 token 无法删除当前绑定。
原生连接重用与回调生命周期仍需完整验收。
这些元数据只用于选择格式，不代表认证成功，也不延长登录准入时间。

再设置 `MAGICSTAR_P1001_CHUNK_REQUEST_ADAPTER=isolated` 可启用入站请求转换，需要前述两个开关。
它在原生连接收到完整明文包后，仅对匹配 p1001 路由的请求处理格式：子区块请求转换数组长度、
字段顺序和中心坐标编码，客户端缓存状态包重排缺失/命中哈希的数量与分组；资源包分块请求拒绝
负数索引。包头、subclient、偏移和哈希字节保持不变。
选定帧采用本地 1 MiB 预算，格式错误返回原生 `BrokenData` 并关闭该路由，不转交部分结果。
其他包体及在线认证、加密、解压逻辑仍由 BDS 处理。

启用前会检查 BDS 原生 `StartGame`、人工子区块请求和客户端缓存状态包的序列化契约。契约或必需 hook 不可用时，
p1001 实验转发关闭。`prelogin_frame_verified` 仅表示接收边界观察到了完整的网络设置请求，
不代表已验证 p1001 的认证、子区块请求或世界进入。

StartGame 启用前还核对原生生成开关的 false/true 对照，以及带字典、标签、surface/subsurface builder、
材质和 Mesa 数据的人工生物群系包读写往返。当前固定 BDS 的这一结构已匹配 p1001，无需重排原生
生物群系字节。客户端生成只在转换后的 StartGame 中关闭，服务器配置和 p975 行为保持原样；这不
替代真实区块渲染、完整生物群系数据和物品/方块运行时映射验收。

存在转换连接时，插件回调会拒绝热禁用；请先断开这些连接或正常停止服务器。hook 或监听器清理
失败时保留其所有权，拒绝重新启用及卸载，允许重试清理。只有清理完成才返回禁用/卸载成功，
避免活动连接在转换过程中退回原生格式。这些保护不替代真实客户端和完整原生生命周期验收。

设置 `MAGICSTAR_P1001_INVENTORY_ADAPTER=isolated` 可启用背包内容和护甲发包转换，需要已有
Login/StartGame 开关。转换物品 ID、空气物品、堆叠网络 ID 标签和方块 ID 的编码；超出 signed16
的物品 ID、错误前缀/长度及本地 8 MiB 输出预算会拒绝转换。物品额外数据保持原样，不解析或记录 NBT。
原始 Packet 不变，转换包保存自己的 ID、名称和字节，并保留原发送属性。

混合版本广播按接收者分别发送；纯 p975 广播保留原路径。接收者快照通过原生按类型构造接口建立，
核对标识与连接 token 所需地址是否等价，避免借用列表在重入清理时失效；不使用原始内存复制。
返回快照前还使用实际路由函数核对完整 owner key 和 connection token，包括 RakNet 索引及其他传输的
序列化标识，避免复制后找不到原路由而误选旧格式；这些标识不会写入日志。
原生默认背包/护甲包必须通过格式门槛，首次协商还检查实际连接的快照能力；失败关闭实验转发。
背包与事务启用前还检查原生石头、带耐久元数据的钻石剑和盾牌，分别使用 0/17 的人工堆叠网络 ID，
核对实际背包写出、双向转换及非空事务读取后的字段。背包会在 ID 为 0 时仍发送该字段；检查保留
这种存在标记。描述对象自身的通用 `write` 不是背包包的物品序列化入口，格式契约以实际包为准。
共享广播 hook 和首次快照检查也适用于只开启 StartGame 的组合。缺少广播 hook 时不发布该组合的
准入；首次快照判定在完整管线发布后串行执行，避免并发初始请求的迟到失败撤销已验证的发送格式。

设置 `MAGICSTAR_P1001_SOUND_ADAPTER=isolated` 可启用声音事件的双向转换，需要 Login、StartGame
及入站请求三个开关，背包开关可独立选择。声音数字 ID 与名称只接受后端原生双向表中的精确匹配，
未知名称、别名或无法往返的 ID 均拒绝；其他字段字节保持不变。坐标必须有限，布尔值、变长整数、
长度和完整包尾均检查，采用本地 1 MiB 包预算与 1024 字节声音名称预算。
声音包在 Login 前拒绝；入站请求路径启用而声音转换未启用时，也拒绝新格式声音包。
启用前用原生人工声音包核对写出格式及双向转换，声音和背包共用广播 hook 与接收者快照门槛。
声音附加整数所引用的物品/方块语义仍需后续映射，本切片只转换包格式。

设置 `MAGICSTAR_P1001_TRANSACTION_ADAPTER=isolated` 可启用入站背包事务转换，需要 Login、StartGame
及入站请求开关。它处理 ID 30 的五类事务，转换存在标记、legacy 槽位列表、动作来源和新物品前缀，
保留包头、subclient、物品额外数据与其余字段的值。保留符号的容器 ID、动作类型和物品 ID 会按旧格式
重新编码；负数动作无法转换到旧版无符号字段时拒绝。未知动作来源或事务类型、矛盾的存在标记、
非零保留标签和无法无损表示的空气物品均拒绝。本地输入/输出预算为 1 MiB，检查完整包尾与有限坐标。
原生人工事务必须通过 legacy 列表和五类事务格式门槛；Login 前或接收路径启用而事务转换关闭时拒绝
新格式事务。BDS 继续检查事务平衡和物品真实性。PlayerAuthInput 内嵌交互由下面的独立开关处理；
物品/方块运行时 ID 映射仍未提供，仍需真实客户端验收。

设置 `MAGICSTAR_P1001_PLAYER_AUTH_INPUT_ADAPTER=isolated` 可转换移动输入中的物品交互，需要前述
事务开关及其前置条件。普通移动不改写；内嵌交互按自己的动作/触发来源/方块面编码转换，复用物品和
动作来源解析，保留输入标记、tick、坐标、包头和 subclient。检查有限的公共浮点字段、规范的 65 位
输入标记及本地 1 MiB 输入/输出预算。无堆叠请求或方块动作时检查完整移动尾部；包含这些可选部分时，
原样保留尾部，由 BDS 检查其内部格式和完整性。转换关闭时仍透传普通移动，拒绝需要转换的内嵌交互。
启用前以人工普通移动、legacy 交互、最高标记位、空方块动作和载具样本执行原生读写往返及字段核对。
这些格式门槛不代表真实客户端移动、物品操作或世界进入已经验收。

入站请求开关同时校验移动预测同步（ID 322）。当前固定 BDS 的原生格式已包含 p1001 的 12 个
浮点字段和 130 位状态标记，字节保持不变；旧 Go 参考中较短的布局不适用于这里。启用前核对人工
原生写出和读取结果，包括最高标记位；格式门槛不符时关闭该接收路径的实验准入。该包检查规范标记、
有限浮点数、实体编号编码、布尔值和完整包尾，采用本地 128 字节预算，Login 前拒绝。

StartGame 实验发送路径同时转换 BossEvent（ID 74），把原生按事件选择的字段展开为 p1001 完整记录，
保留相关 ID、标题、血量与原生颜色值。事件不使用的字段填零默认值；旧视觉标志字在新记录中没有
对应字段，不复制这些位，视觉效果仍需客户端验收。入站请求路径将三类玩家注册/注销/查询记录还原
为原生格式，拒绝其他客户端事件方向；保留包头和 subclient，检查规范整数/长度、有限血量、枚举及
完整包尾，采用本地 1 MiB 预算。启用前核对九类原生写出和三类确认读取，不另增开关或 hook。

这只是实验性发包实现，尚未完成真实客户端验收。它不解决原生在线认证、后续 chunk/运行时 ID
转换；完整进服与移动能力仍待验证。只有已实现且有匹配 p1001 路由的发包进入转换，物品/方块
运行时 ID 的跨版本映射及未实现的包型仍未完成。请仅在隔离实例中试验。

## 文档

- [系统架构](docs/architecture.md)
- [协议与测试矩阵](docs/protocol-matrix.md)
- [威胁模型](docs/threat-model.md)

## 参考与许可证

- [LeviLamina Network API](https://github.com/LiteLDev/LeviLamina/blob/main/docs/main/contents/api_reference/network.zh.md)
- [gophertunnel v1.56.0](https://github.com/Sandertv/gophertunnel/tree/v1.56.0)
- [Mojang Bedrock protocol docs](https://github.com/Mojang/bedrock-protocol-docs)
- 本机 Glacie 源码仅作为 hook 设计参考，不直接复制实现；其构建文件声明 LGPL-3，具体复用须先完成许可证审查。
- SculkCatalystMC/Protocol 为 MPL-2.0，当前只作为协议模型参考，不直接链接其运行时。
