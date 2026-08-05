# MagicStar Protocol Gateway

MagicStar 是为 LeviLamina / Bedrock Dedicated Server 设计的多协议兼容网关。
目标后端固定为 Minecraft Bedrock `1.26.20`（network protocol `975`），首期计划接入
`1.26.10`（`944`）、`1.26.20`（`975`）和 `1.26.30`（`1001`）客户端。

> 当前状态：架构设计完成，尚无可运行的协议转换代码。`1.21.50`（`766`）仅为远期研究目标，
> 不能宣称已支持。

## 为什么不是纯 LeviLamina 插件

LeviLamina 的公开 Network API 面向自定义数据包，公开事件也发生在 Bedrock 登录协议之后。
它没有稳定的 RakNet、`RequestNetworkSettings`、`Login`、加密握手或 `StartGame` 前置拦截接口。
直接 hook BDS 私有符号会把实现绑定到每个 BDS ABI，无法成为可维护的多版本方案。

因此 MagicStar 作为一套产品交付两个组件：

- `magicstar-gateway`：Go 独立进程，处理 RakNet、认证、加密、压缩和协议转换。
- `magicstar-ll`：薄 LeviLamina C++ 插件，负责会话证明、状态、排空和服内管理，不处理协议数据面。

```mermaid
flowchart LR
    C["Bedrock clients<br/>944 / 975 / 1001"] -->|"public UDP"| G["magicstar-gateway"]
    G -->|"private protocol 975"| B["BDS 1.26.20"]
    P["magicstar-ll control plugin"] <-->|"local authenticated control"| G
    P --- B
```

## 安全前提

协议翻译必须终止客户端会话，因此不能把原客户端的端到端加密直接转发给 BDS。
推荐模式是由公网网关验证 Xbox 身份，BDS 仅绑定回环或受保护私网并关闭自身在线认证，
网关只转交它已经验证过的玩家名、UUID 和 XUID。BDS 端口一旦可被公网或不可信主机直连，
该模式立即失去安全性。

不支持以下做法：

- 为了兼容而跳过公网客户端身份验证。
- 使用代理自己的 Xbox 账号代表所有玩家登录后端。
- 信任客户端可修改的 `ClientData` 中的 XUID。
- 对未知包、未知枚举或缺失 runtime ID 映射做原始字节兜底。

## 文档

- [系统架构](docs/architecture.md)
- [协议与测试矩阵](docs/protocol-matrix.md)
- [威胁模型](docs/threat-model.md)

## 主要证据

- [LeviLamina Network API](https://github.com/LiteLDev/LeviLamina/blob/main/docs/main/contents/api_reference/network.zh.md)
- [LeviLamina Event API](https://github.com/LiteLDev/LeviLamina/blob/main/docs/main/contents/api_reference/event.zh.md)
- [gophertunnel Protocol interface](https://github.com/Sandertv/gophertunnel/blob/master/minecraft/protocol.go)
- [gophertunnel listener configuration](https://github.com/Sandertv/gophertunnel/blob/master/minecraft/listener.go)
- [gophertunnel dialer identity behavior](https://github.com/Sandertv/gophertunnel/blob/master/minecraft/dial.go)
- [Mojang Bedrock protocol docs](https://github.com/Mojang/bedrock-protocol-docs)

依赖许可证将在引入代码时逐项记录。gophertunnel 为 MIT；Mojang 协议文档不是可直接复制的
宽松许可证代码来源；SculkCatalystMC/Protocol 为 MPL-2.0，当前设计不依赖它。
