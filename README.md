# MagicStar

<img src="assets/magicstar-icon.png" alt="MagicStar 图标" width="128" height="128">

MagicStar 是面向 LeviLamina 的 Windows 基岩版服务端插件，让 Minecraft 基岩版 1.26.00 至 1.26.60 的受支持客户端连接同一个服务端端口。插件按连接选择协议并转换包，BDS 继续负责 Xbox 在线认证、权限和游戏状态。

| 客户端版本 | 协议 |
| --- | --- |
| 1.26.0（26.00） | `924` |
| 1.26.10 | `944` |
| 1.26.20 / 1.26.21 | `975` |
| 1.26.30 | `1001` |
| 1.26.40 | `2168` |
| 1.26.50 / 1.26.51 | `2193` |
| 1.26.60 | `2225`（BDS 原生） |

## 安装

本版要求 Windows x64、**BDS `1.26.60.6`、LeviLamina `26.60.9` 和运行时数据 `26.60.6-server.17`**。停服后用 lip v0.40 或更新版本安装，再正常启动服务器。

```sh
lip install github.com/MagicStarMC/MagicStar
```

也可以从 [GitHub Releases](https://github.com/MagicStarMC/MagicStar/releases) 下载 `MagicStar-server-windows-x64.zip`，把解压后的 `MagicStar/` 放进服务器的 `mods/`。从源码构建见[构建与维护文档](docs/build.md)。

保留原有 BDS 在线认证与传输配置。插件启动时核对镜像和 ABI，六个旧协议都随正式版提供，各自通过校验后自动开启。请在启动日志中确认目标协议为 `stage=ready`，升级前备份世界和服务端配置。

本版面向原版世界和受支持的包。自定义注册表、教育版、编辑器世界、预览协议及部分相机、UI 和事件功能不在支持范围内。旧客户端无法表示的内容可能只做显示替代，或省略相应通知。各包族的验证证据和剩余边界见[玩法兼容审计](docs/legacy-gameplay-audit.md)。报告问题请附服务端和客户端版本、最短复现步骤和脱敏日志。

## 转换缓存

默认启用转换缓存，无需创建配置。它为 `924`、`944` 和 `975` 复用已验证的地形与部分登录包转换；只有原始包体逐字节匹配才会复用，在线认证、权限和连接校验照常执行。

常见的子区块回复可跳过原生序列化来查缓存。插件会在启动时与 BDS 原生输出对照，确认字节一致后才采用这条路径。未命中、遇到其他包结构或自检不通过时，仍走原生序列化和校验。

要调整缓存，在 `mods/MagicStar/config/config.json` 设置以下字段，重启后生效：

```json
{
  "translationCache": true,
  "translationCacheMiB": 24
}
```

`translationCacheMiB` 设定缓存条目预算，范围为 `1` 至 `48` MiB。这个预算不包含服务端内存、正常发送期间的临时缓冲，以及已淘汰但仍正在发送或由连接使用的对象。`translationCache: false` 切回直接转换和普通包体缓冲，客户端收到的协议字节不变。启动日志 `MagicStar translation_cache` 会显示实际状态和预算。

MagicStar 采用 [MIT 许可证](LICENSE)。第三方依赖及数据来源见 [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md)。
