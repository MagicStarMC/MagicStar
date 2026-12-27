# Bedrock 1.21.0（协议 685）通过 MagicStar 在线登录时断开

**状态：正版客户端已复现，根因未确定。** 同一台 Windows 电脑、同一个已登录账号和同一个本机地址，1.21.0 客户端可以进入同版本原版 BDS，但连接 MagicStar 时在进入世界前断开。这是 `v0.4.0` 声明支持 1.21 全版本正版在线联机的阻塞项。

## 复现环境

| 项目 | 实测配置 |
| --- | --- |
| 客户端 | Windows 正版 Minecraft Bedrock，主菜单显示 `1.21.0`，协议 `685` |
| 原版对照服 | Microsoft 签名的 BDS `1.21.0.03` |
| MagicStar 对照服 | BDS `1.26.60.6`（协议 `2225`）、LeviLamina `26.60.9`、MagicStar 提交 `c9f436b` 的测试构建 |
| 连接设置 | `127.0.0.1:50648`，两台服串行运行；`online-mode=true`、`allow-list=false` |
| 测试日期 | 2026 年 12 月 26–27 日，本机时间 |

MagicStar DLL 的 SHA-256：`ecee13092633671e5bd6d298af3b9d1017ff8e99fc23a974c762865efc8b2f39`。

## 复现步骤和结果

1. 启动原版 BDS，用正版 1.21.0 客户端连接 `127.0.0.1:50648`。客户端正常渲染地形和生物；服务端先后记录 `Player connected` 和 `Player Spawned`。
2. 停止原版服，在同一地址启动 MagicStar 对照服。保留同一客户端和账号，使用同一个服务器条目重新连接。
3. 预期客户端通过在线认证并进入世界。实际客户端短暂显示「正在连接外部服务器」，随后显示「正在从服务器断开连接」，未进入世界。

MagicStar 服务端日志摘录：

```text
00:03:47.728 MagicStar latest_login stage=request_forward protocol=685 native_protocol=2225
00:03:47.888 MagicStar latest_login stage=prepared sequence=1 protocol=685 native_protocol=2225
00:03:48.412 MagicStar ingress status=close sequence=1
```

`prepared` 表示 MagicStar 已准备好交给后续流程的登录包。连接在该日志后约 0.52 秒关闭，当时服务端仍在运行。这次没有 `native_forward`、`Player connected` 或 `Player Spawned`。`native_forward` 在原生登录处理正常返回后才写入，因此缺少它不能单独证明原生处理器从未被调用。目前也没有得到可确认的断开原因码。

## 结论和验收

- 原版对照证明这次测试的客户端和账号可以在原版 1.21.0 BDS 上在线进世界。跨版本路径仍有问题；现有证据不足以归因到登录包封装、原生校验或 Mojang 签名公钥变更中的任何一项。
- 685 的离线出生和交互测试通过，但使用的是离线环境，不能代替正版在线验收。旧版 Go 探针曾在相同原版 BDS 上收到断开原因 `46`，与正版客户端成功进服的结果不同，也不能代替这次对照。
- 下一步检查从 `prepared` 到连接关闭之间是否完成原生解码和处理器调用。诊断只记录阶段和原生返回的错误类别，不记录证书、令牌或账号标识，保持原生认证和加密开启。
- 修复后用同一正版客户端复测，要求 MagicStar 服记录在线连接和出生，客户端能进入世界、移动，并在退出后重新连接。其他 1.21 协议的在线支持按各自验收结果记录。

离线玩法、其他协议的在线测试及已修复的问题见 [Bedrock 1.21 兼容性审计](bedrock-1.21-protocol-plan.md#040-compatibility-audit-unreleased)。
