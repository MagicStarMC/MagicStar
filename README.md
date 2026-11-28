# MagicStar

<img src="assets/magicstar-icon.png" alt="MagicStar 图标" width="128" height="128">

MagicStar 是面向 LeviLamina 的 Minecraft 基岩版专用服务器插件，负责按连接选择协议和转换受支持的包。玩家认证、权限和玩法判定仍由 BDS 处理。

| 客户端协议 | 支持范围 |
| --- | --- |
| `2225`（1.26.60 系列） | 默认包启用，走 BDS 原生路径。 |
| `2168`（1.26.40）、`2193`（1.26.50）、`1001`（1.26.30） | 隔离实验路径，默认关闭。部分构建已通过单客户端实测；不承诺所有玩法或混服场景。 |
| `2259` | 部分包有离线转换实现；没有可用的 MagicStar 原生后端。 |

## 安装

使用 Windows x64、**BDS `1.26.60.6`、LeviLamina `26.60.9`、运行时数据 `26.60.6-server.17`**。以 [构建与维护文档](docs/build.md) 生成默认包，或者使用随对应版本发布的 Windows x64 ZIP。停服后，把包里的 `MagicStar/` 放进服务器的 `mods/`，确认 `mods/MagicStar/manifest.json` 和 `mods/MagicStar/MagicStar.dll` 在同一目录，随后正常启动服务端。

保留 BDS 的在线认证与原有传输配置。MagicStar 在加载时核对实际镜像、加载器版本和协议；若启动日志提示目标不匹配，请检查这三项及运行时数据版本。升级前备份世界和服务端配置。

报告问题时，请提供服务器、加载器和客户端的版本、安装的是默认包还是实验包、最短复现步骤，以及必要的脱敏日志。请勿上传白名单、玩家标识、令牌、完整世界或原始登录包。

第三方代码与数据来源见 [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md)。
