# Threat Model

## 保护目标

- BDS 原生 Xbox 在线认证和加密链不被绕过。
- 玩家、世界、背包、实体和命令状态在跨版本写包后仍保持完整性。
- 连接协议映射不会串号、重放或因 GUID 重用泄漏到下一位玩家。
- 私有 hook 失效时不发送错误 schema，不让 BDS 进入不可控状态。

## 信任边界

```mermaid
flowchart LR
    C["Bedrock 客户端"] --> R["托管 RakNet"]
    C --> N["BDS 原生传输"]
    C --> WRTC["托管 NetherNet 信令与 WebRTC"]
    R --> H["连接绑定与协议转换"]
    N --> H
    WRTC --> H
    H --> B["BDS 登录与身份验证"]
    B --> W["BDS 世界与玩法"]
```

客户端的包、版本整数和 `ClientData` 都不可信。每个后端按版本只启用适用的入口。BDS 保留对登录、允许名单和世界权限的判定。MagicStar 不建立离线后端，也不把玩家身份复制到第二条连接。

### 1.2 开发版的托管 NetherNet

在 1.21.132.3 和 26.10 上，[V2 入口](../tools/legacy_login/nethernet_network_windows.go)要求显式开启在线认证。管理员还要选择具体 IPv4 网卡或 `0.0.0.0` 才能对其他设备提供服务。[BDS 的允许名单](https://learn.microsoft.com/en-us/minecraft/creator/documents/bedrockserver/server-properties?view=minecraft-bedrock-stable)由 `allow-list` 控制。关闭或省略它会允许名单以外的正版账户尝试加入。26.20 的 V1 入口仍要求回环地址和允许名单。

信令入口可在登录前返回服务器列表信息。HTTP 200 和 ICE 候选地址都不能证明玩家已获得进服权限。[传输实现](../tools/legacy_login/nethernet2620_windows.go)分别检查信令身份和连接归属，限制并发请求、请求体积和未认证连接等待时间。只开放实际使用的地址和端口。设置公网映射会同时公布所选网卡的内网候选地址。部署前请确认符合本机网络策略。

## 风险与控制目标

| 风险 | 控制 |
| --- | --- |
| 私有符号/对象布局变化 | 固定 BDS patch，启动自检，符号快照，失败则安全禁用 |
| 版本伪造/降级 | `RequestNetworkSettings` 精确 allowlist；不接受最近版本 |
| GUID 映射串号 | 完整键、登录失败/断开清理、TTL、GUID 重用测试 |
| 读上下文竞态 | `thread_local` RAII，不使用共享裸 `GlobalGuid` |
| 广播包版本污染 | per-client send 或复制 Packet，禁止共享可变 `mProtocolVersion` |
| 未知字段导致世界状态损坏 | 关键包 fail closed，禁止 raw fallback |
| 解压炸弹/超大包 | BDS 和插件双重长度/压缩比/分配预算 |
| Hook 异常 | 当前连接受控断开，异常不穿透主循环 |
| 旧版 runtime ID 误映射 | 固定 registry 表、golden capture、缺失映射立即拒绝 |
| 日志泄密 | 不记录 JWT、私钥、握手秘密和完整客户端数据 |
| 旁路入口 | 在线认证保持开启，沿用 BDS 的准入和权限设置，隔离探针组件不得进入正式安装包 |

## 部署与复验

1. 按[双入口说明](multi-backend.md#开启双入口)选择对应后端，在隔离服上启用正版认证和允许名单。1.0.0 的四个双入口包首次生成配置时会请求托管 RakNet，已有配置保留原值。1.2 开发版的两个外部入口另见[网卡和端口配置](development-1.2.md)。核对信令和数据端口的监听进程及绑定地址。
2. 按[协议矩阵](protocol-matrix.md)检查客户端与入口匹配。分别验证禁用的协议、错误的入口和允许名单之外的玩家。记录拒绝发生在哪一阶段。
3. [1.20 回环实验](bedrock-1.20.80-lab.md)仅在隔离实例运行。核对空闲连接超时后名额可复用、另一连接仍可用，以及旧连接的关闭回调不会清除重连后的记录。
4. 验证双人互见和重连时，按[世界归属说明](mixed-native-world.md)核对每次连接的加密、出生和收件人。分享日志前移除身份标识、地址和认证材料。
5. 升级或回退时正常停服，等待进程退出后成套更换插件、传输库和清单。
