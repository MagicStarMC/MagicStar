# 26.65 和 26.70 客户端连接 26.60 服务端

从 MagicStar 0.2.5 起，26.70 客户端可以连接运行 BDS `1.26.60.6` 和 LeviLamina `26.60.9` 的 Windows x64 服务器。

| 客户端 | 协议 | 服务端处理 |
| --- | ---: | --- |
| 26.65 | 2225 | 与 26.60 共用原生路径，不经过跨版本开关。 |
| 26.70 | 2259 | 自检通过后默认启用。关闭 `compatibility.1.26` 或将 `2259` 加入 `disabledProtocols` 后，BDS 按原有版本规则拒绝连接。 |

## 连接条件

26.70 随附的 BDS 文档说明该版本使用 WebRTC。面向正式客户端时需提供 NetherNet 信令和 UDP 传输。测试用的 26.60 后端可在 `server.properties` 设置 `transport=nethernet`。MagicStar 不改写服务器的监听方式、对外地址、版本广告或认证设置。只开放 RakNet 的服务器即使显示 `p2259_bootstrap stage=ready`，也无法靠包转换接收 WebRTC 连接。更改传输设置前请确认现有客户端的连接方式。

## 验证记录

2026 年 12 月 13 日，微软签名的 Windows 正式客户端 **1.26.70.3** 通过 NetherNet 加入了装有 MagicStar 的 BDS **1.26.60.6** / LeviLamina **26.60.9**。本次开启正版验证和允许名单，服务端记录了协议 2259 绑定、转入原生 2225 登录流程、Player Connected 与 Player Spawned，实机用户确认已进入世界，随后正常退出。为保护隐私不发布玩家名、账号标识或登录数据。实测 DLL 的 SHA-256 为 `03b8da7fc0611ecff3c1948caaf56d9423d042fe74303a976386f94d4cf0ab2b`。0.3.0-rc1 重新构建、链接后，仅 PE 时间戳和调试元数据改变，其他 DLL 字节不变。预发布 DLL SHA-256 为 `356995614ccf892c8993b9afcf9790d68901aa24232cdf4fd90e1ea738064818`。这是一次本机实测，不证明公网连接或长时间稳定性。

**早前的离线对照：** 2026 年 12 月 13 日，Windows 正式客户端 `1.26.70.3` 通过 NetherNet 进入了本机测试服。MagicStar 将协议 `2259` 的登录请求转给原生协议 `2225`，BDS 随后记录了 `Player Spawned`。这次保留了 LeviLamina 的 STUN 配置，测试服未开启在线验证。生产服请保留在线验证。

以下测试使用 Go 模拟客户端，单独验证包内容和交互。26.65 使用 gophertunnel `v1.63.0` 的协议实现，识别 LeviLamina 的 201 号扩展包。其原始 NetherNet 拨号在离线信令阶段返回错误 37，测试探针复用了 `v1.64.0` 的离线拨号处理。26.70 使用 `v1.64.0`。仅模拟客户端的 NetherNet 测试临时清空了 LeviLamina 的 STUN 列表。

- 两个版本均在 RakNet 和 NetherNet 探针下进世界。各自收到物品表、配方、创造目录、区块和 32 个非空子区块。服务端按移动后的位置选中了玩家，背包打开及 `/help` 均有应答。
- 两个客户端在同一台 NetherNet 服务器上同时在线，均收到对方的 `AddPlayer`。26.65 收到 26.70 发出的普通聊天。对于同一坐标的脚手架，原生连接收到 `0x94e65d0f`，26.70 收到 `0x18f0eed1`。两个连接关闭后，服务器停止时连接表为空。
- 26.70 将 3 颗钻石从快捷栏第 5 格移至第 6 格。请求 147 对应的响应 148 返回成功，原槽数量为零，目标槽数量为三。BDS 的 `hasitem` 查询独立确认了目标槽位及数量。
- 在 26.60 后端分别测试了禁用 `2259` 和关闭 `1.26` 组。26.70 均被拒绝，26.65 仍可进服。协议 898 的装鞍、附魔和选块也在新 DLL 上复测通过。

## 方块与物品

原版 BDS `1.26.70.3` 的 `*` 世界使用哈希方块 ID，注册表校验值为 `0x08d80af302da2883`。MagicStar 检查 26.60 的原版注册表和定义摘要，换入 125 条目标定义并保留玩家、世界和会话字段。探针解码后的定义、顺序和校验值与原版对照服一致。区块缓存协商对 2259 关闭，避免引用转换前的区块数据。

在 23,960 个源方块状态中，23,908 个可沿用。32 个中继器状态补 `locked=false`，16 个脚手架状态补 `bottom=false`。这两项仅表示显示默认值。4 个 `disc_press` 状态在地形中以唱片机显示。此替代不适用于物品、合成或交互。物品仍按 26.60 服务端下发的 2,080 项和栈 ID 处理。

## 仍需复测

正式客户端的公网服务器列表、各类方块渲染、交互界面和长时间游玩尚未完整验证。原生 26.70 新增的玩法、受管理聊天、虚拟容器、数据驱动界面和带方块乘坐状态的实体不在本轮验收范围内。混合手柄和鼠标输入按手柄处理，2259 新增的副手交换动作不下发到 2225。自定义方块、编辑器世界和分屏客户端暂不支持。

## 复现数据校验

协议对照使用 Mojang [26.60](https://github.com/Mojang/bedrock-protocol-docs/releases/tag/v1.26.60)、[26.65](https://github.com/Mojang/bedrock-protocol-docs/releases/tag/v1.26.65) 和 [26.70](https://github.com/Mojang/bedrock-protocol-docs/releases/tag/v1.26.70) 的 `metadata.zip`。26.60 与 26.65 的 1,014 份 schema、239 个包在去除版本元数据后相同。26.70 涉及 30 个共享包的变更，增加 7 个包，移除 2 个包。

把[数据来源说明](../THIRD_PARTY_NOTICES.md#bedrock-2670-block-data)中的两份 `block_palette.nbt` 分别命名为 `60-block_palette.nbt`、`70-block_palette.nbt`，将 26.70 的 `data_driven_blocks.nbt` 命名为 `70-definitions.nbt`。在仓库根目录执行以下校验。

```powershell
python -B tools/generate_p2259_block_projection.py --catalog-dir ./protocol-inputs --check
python -B tools/generate_p2259_definitions.py ./protocol-inputs/70-definitions.nbt --check
```
