> **[1.3.0-dev.2 / LL 26.60.14](docs/releases/1.3.0-dev.2.md)** - This dual-transport prerelease allows offline logins for protocol 2259. Do not use it for Xbox-only deployments. The stable installation table below is for 1.1.0.

<h1 align="center">
  <img src="assets/readme/magicstar-milestone.svg" alt="MagicStar 1.1 · 七个后端，共用一个协议转换核心" width="100%">
</h1>

<p align="center">
  <strong>让不同版本的基岩版玩家进入同一个世界。</strong><br>
  装在 Windows x64 的 LeviLamina 服务端，玩家用原来的游戏就能加入。
</p>

<p align="center">
  <a href="#安装"><strong>下载安装包</strong></a> ·
  <a href="#开启双入口">新旧客户端同服</a> ·
  <a href="docs/releases/1.1.0.md">实测与限制</a> ·
  <a href="docs/multi-backend.md">安装排障</a> ·
  <a href="docs/development-1.2.md">1.2 候选版</a> ·
  <a href="docs/implementation-plan-1.2-1.3.md">实施计划</a> ·
  <a href="docs/index.md">文档</a>
</p>

> **[1.2 候选版](docs/development-1.2.md)** 仍在本地验证。原有七个后端新增 1.20 的八个正式协议组。新增的 LeviLamina 1.4.4 后端仅接入 1.21.90 和原生 1.21.93 协议组。1.21.132.3、26.10 和 26.20 可配置[跨设备 NetherNet](docs/development-1.2.md#跨设备-nethernet)，允许名单跟随 BDS。下方安装包和配置说明适用于 1.1.0 正式版。

## 安装

**停服备份 → 解压一个 ZIP → 启动。** [1.1.0 正式版](https://github.com/MagicStarMC/MagicStar/releases/tag/v1.1.0) 已带齐配套 DLL、方块定义和早期物品组件。安装无需抓包、下载源码或运行数据生成工具。

按**服务端的 LeviLamina 版本**选一行，保留 ZIP 里的整个 `MagicStar` 文件夹。不要按玩家的客户端版本下载。

| 下载对应的 LeviLamina 安装包 | BDS 版本 | 解压到 |
| :--- | :--- | :--- |
| [26.60.9](https://github.com/MagicStarMC/MagicStar/releases/download/v1.1.0/MagicStar-LL-26.60.9-windows-x64.zip) | 1.26.60.6 | `mods/` |
| [26.51.9](https://github.com/MagicStarMC/MagicStar/releases/download/v1.1.0/MagicStar-LL-26.51.9-windows-x64.zip) | 1.26.51.1 | `plugins/` |
| [26.40.6](https://github.com/MagicStarMC/MagicStar/releases/download/v1.1.0/MagicStar-LL-26.40.6-windows-x64.zip) | 1.26.40.8 | `plugins/` |
| [26.32.0](https://github.com/MagicStarMC/MagicStar/releases/download/v1.1.0/MagicStar-LL-26.32.0-windows-x64.zip) | 1.26.32.2 | `plugins/` |
| [26.20.7](https://github.com/MagicStarMC/MagicStar/releases/download/v1.1.0/MagicStar-LL-26.20.7-windows-x64.zip) | 1.26.20.5 | `plugins/` |
| [26.10.14](https://github.com/MagicStarMC/MagicStar/releases/download/v1.1.0/MagicStar-LL-26.10.14-windows-x64.zip) | 1.26.10.4 | `plugins/` |
| [1.9.9](https://github.com/MagicStarMC/MagicStar/releases/download/v1.1.0/MagicStar-LL-1.9.9-windows-x64.zip) | 1.21.132.3 | `plugins/` |

例如，使用 26.40.6 时，解压后应当能看到 `plugins/MagicStar/MagicStar.dll`。启动成功后会生成 `MagicStar/config/config.json`。已有配置保持原样。

**升级**时先备份世界、插件和 `config/`，再把同一版本 ZIP 的内容一起更新。启用过身份验证的服务器要保留原服务账号和 `nethernet-operator.dpapi`。遇到异常可按[升级与回退指南](docs/multi-backend.md#安装与回退)恢复。

[下载校验和](https://github.com/MagicStarMC/MagicStar/releases/download/v1.1.0/SHA256SUMS.txt) · [核对运行时数据](docs/multi-backend.md#版本对照)

## 开启双入口

先把玩家加入 BDS 允许名单。停服后按版本选择主传输，保持 `online-mode=true` 和 `allow-list=true`。已有配置不会自动改写。

| LeviLamina | `server.properties` | 当 `server-port=19132` 时的玩家端口 |
| :--- | :--- | :--- |
| 1.9.9、26.10.14、26.20.7 | `transport=raknet` | 原生 RakNet 用 19132。可选的**本机 NetherNet** 优先用 TCP 19132，占用时尝试 19134 |
| 26.32.0、26.40.6、26.51.9 | `transport=nethernet` | 默认都填 19134，也可指定 `netherNetJoinPort` |
| 26.60.9 | `transport=nethernet` | 都填 19132 |

**前三个版本**默认只开 RakNet。要在同一台电脑上用 26.70 加入，请设 `server-ip=127.0.0.1`、`max-players=10`（允许 1 至 100），并在 `MagicStar/config/config.json` 合并 `"dualTransport": {"enabled": true}`。重启后以日志 `loopback TCP=` 为准。这个 NetherNet 入口不接受其他设备，信令失败时保留原生 RakNet。详见[配置示例与回退](docs/multi-backend.md#开启双入口)。

**26.32 及以上**首次运行默认请求双入口。旧配置需自行启用 `dualTransport.enabled`。日志 `dual_transport status=… port=…` 给出实际端口。托管 RakNet 有两个连接槽。[网卡与端口说明](docs/multi-backend.md#其他设备加入)中列出了 WebRTC 数据端口要求。

## 哪些客户端可以用

覆盖 1.21.x 和 26.x 的 24 个协议组。**LeviLamina 1.9.9 与 26.10.14 的正式包都已实测正版客户端进服、皮匠交易和重连。** 同一台电脑分次运行 1.21.131（RakNet）和 26.70（NetherNet），四组交易后的背包数量均与服务端一致。

1.21.131 首次连接 1.21.132.3 时失败，原端口重试成功。两种传输同时在线由隔离探针验证，尚未实测两台正版设备同时在线。[查看连接记录、验证范围与限制](docs/releases/1.1.0.md)

<details>
<summary>查看协议范围和仍需验证的情况</summary>

- [1.21.x](docs/bedrock-1.21-protocol-plan.md) 覆盖协议 685 至 898 的 16 个稳定协议组。共用协议的补丁没有逐个实测。
- 26.x 包含 26.0、26.10、26.20、26.30、26.40、26.50、26.60 和 26.70 八组。26.60 进 26.20 的玩法已由协议 2225 探针验证。
- 26.20 的 1.21.20 路径在两轮采样中，服务端 tick 耗时的 p95 中位数分别比原生高 10.2% 和 12.7%，暂不建议扩大部署。26.20、26.32、26.40 的严格发布预检仍有[版本资料缺口](docs/multi-backend.md)。
- 只覆盖原版生存内容。旧服不会因为玩家使用新客户端而增加新版物品。未验收自定义注册表、编辑器、教育版、预览协议及自定义资源包下载。
- 1.20.40 的[独立回环实验](backends/121132/README.md)使用 BDS 1.21.132.3 和 LeviLamina 1.9.9，仍单独提供 [v0.3.3-exp.p120.8](https://github.com/MagicStarMC/MagicStar/releases/tag/v0.3.3-exp.p120.8)。

</details>

## 从五个后端到七个

七个后端共用[协议转换核心](src/MagicStar/Translation)和[注册表](src/MagicStar/Registries)，各自按加载器和 BDS 版本构建。背包、交易和世界数据仍由 BDS 管理。上一个里程碑的 [120 组合报告](docs/evidence/multi-backend/README.md)覆盖 16 组 1.21 协议和 8 组 26.x 协议，保留了与原版 BDS 逐包比较的记录。那一轮的双人探针使用同一种传输。

[配置兼容范围](docs/multi-backend.md#兼容范围) · [开发和打包](docs/build.md) · [更新记录](CHANGELOG.md) · [反馈问题](https://github.com/MagicStarMC/MagicStar/issues/new/choose) · [MIT 许可](LICENSE) · [第三方声明](THIRD_PARTY_NOTICES.md)
