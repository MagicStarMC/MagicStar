# Threat Model

## 保护目标

- BDS 原生 Xbox 在线认证和加密链不被绕过。
- 玩家、世界、背包、实体和命令状态在跨版本写包后仍保持完整性。
- 连接协议映射不会串号、重放或因 GUID 重用泄漏到下一位玩家。
- 私有 hook 失效时不发送错误 schema，不让 BDS 进入不可控状态。

## 信任边界

```mermaid
flowchart LR
    C["Untrusted Bedrock client"] --> R["BDS RakNet/Login"]
    R --> H["MagicStar private hooks"]
    H --> W["BDS world and gameplay"]
```

客户端的 packet、版本整数和 `ClientData` 都不可信；BDS 的 JWT 验证、加密和会话状态仍是
最终认证边界。MagicStar 不建立离线后端，也不把玩家身份复制到第二条连接。

## 风险与控制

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
| 旁路入口 | BDS 正常在线认证和服务器 ACL 保持开启；不设置离线后端 |

## 安全默认值

- BDS `online-mode=true`。
- 支持协议固定为 `944/975/1001`，`766=false`。
- `allow_unknown_packets=false`。
- `allow_invalid_packets=false`。
- 关键包不允许 lossy/drop。
- 检测到不匹配的 BDS build、指针布局或 hook 安装失败时，插件不启用旧版转换。
- 管理命令只允许控制 feature flag、状态和 drain，不允许动态替换 schema。

## F001 安全验收

1. 使用同一 UDP 端口和原始 Ping，p975 客户端完成在线登录并进入世界。
2. 944/1001 客户端的版本整数被正确记录；adapter 未启用时收到明确断开，而不是错解包。
3. 非法/未知版本不会创建连接表项；登录失败、断开和服务器停止都会清理表项。
4. p975 透传模式下玩家身份由 BDS 原生验证，MagicStar 不保存或重签身份 token。
5. 重复 GUID、并发连接、Malformed varint/length 和 hook 异常都不导致崩溃或跨玩家串包。

F001 失败时停止旧版 schema 开发，先修正 hook/ABI 边界。
