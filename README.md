<h1 align="center">
  <img src="assets/readme/magicstar-milestone.svg" alt="MagicStar 1.0 · 五个后端，共用一个协议转换核心" width="100%">
</h1>

<p align="center">
  <strong>让不同版本的基岩版玩家进入同一个世界。</strong><br>
  装在 Windows x64 的 LeviLamina 服务端，玩家用原来的游戏就能加入。
</p>

<p align="center">
  <a href="#安装"><strong>下载安装包</strong></a> ·
  <a href="#开启双入口">新旧客户端同服</a> ·
  <a href="docs/releases/1.0.0.md">实测与限制</a> ·
  <a href="docs/multi-backend.md">安装排障</a> ·
  <a href="docs/index.md">文档</a>
</p>

## 安装

**停服备份 → 解压一个 ZIP → 启动。** [1.0.0 正式版](https://github.com/MagicStarMC/MagicStar/releases/tag/v1.0.0) 已带齐配套 DLL、方块定义和早期物品组件。安装无需抓包、下载源码或运行数据生成工具。

按**服务端的 LeviLamina 版本**选一行，保留 ZIP 里的整个 `MagicStar` 文件夹。不要按玩家的客户端版本下载。

| 下载对应的 LeviLamina 安装包 | BDS 版本 | 解压到 |
| :--- | :--- | :--- |
| [26.60.9](https://github.com/MagicStarMC/MagicStar/releases/download/v1.0.0/MagicStar-LL-26.60.9-windows-x64.zip) | 1.26.60.6 | `mods/` |
| [26.51.9](https://github.com/MagicStarMC/MagicStar/releases/download/v1.0.0/MagicStar-LL-26.51.9-windows-x64.zip) | 1.26.51.1 | `plugins/` |
| [26.40.6](https://github.com/MagicStarMC/MagicStar/releases/download/v1.0.0/MagicStar-LL-26.40.6-windows-x64.zip) | 1.26.40.8 | `plugins/` |
| [26.32.0](https://github.com/MagicStarMC/MagicStar/releases/download/v1.0.0/MagicStar-LL-26.32.0-windows-x64.zip) | 1.26.32.2 | `plugins/` |
| [26.20.7](https://github.com/MagicStarMC/MagicStar/releases/download/v1.0.0/MagicStar-LL-26.20.7-windows-x64.zip) | 1.26.20.5 | `plugins/` |

例如，使用 26.40.6 时，解压后应当能看到 `plugins/MagicStar/MagicStar.dll`。启动成功后会生成 `MagicStar/config/config.json`。已有配置保持原样。

**升级**时先备份世界、插件和 `config/`，再把同一版本 ZIP 的内容一起更新。26.32 要保留原服务账号和 `nethernet-operator.dpapi`。遇到异常可按[升级与回退指南](docs/multi-backend.md#安装与回退)恢复。

[下载校验和](https://github.com/MagicStarMC/MagicStar/releases/download/v1.0.0/SHA256SUMS.txt) · [核对运行时数据](docs/multi-backend.md#版本对照)

## 开启双入口

只接入原有传输的玩家时，可以保留 BDS 配置。**要让 1.21.20 和 26.70 同时加入**，先把玩家加入 BDS 允许名单，停服后核对 `server.properties` 中的三项设置，每项只保留一行。

```properties
transport=nethernet
online-mode=true
allow-list=true
```

26.32 及以上的四个安装包首次运行时自动请求双入口。从旧版升级时，若配置没有启用双入口，把 `config/config.json` 里的 `dualTransport.enabled` 设为 `true`。**同一台服务器的两种客户端填写相同地址和端口。**

| 后端 | BDS 使用 19132 时，玩家填什么端口 | 入口 |
| :--- | :--- | :--- |
| 26.32、26.40、26.51 | **19134** | 自动选择 `server-port + 2`，也可指定 `netherNetJoinPort` |
| 26.60 | **19132** | 直接共用 `server-port` |
| 26.20 | **19132** | 保留 `transport=raknet`，不支持 26.70 的 NetherNet 连接 |

启动日志里的 `dual_transport status=… port=…` 给出实际端口。`loopback_bound` 表示只接受本机 RakNet 连接。其他设备加入前，按[网卡与端口说明](docs/multi-backend.md#其他设备加入)选择本机 IPv4 地址，并检查 WebRTC 数据端口。**托管 RakNet 有两个连接槽**，两种入口共用 BDS 的玩家上限和允许名单。

## 哪些客户端可以用

| 游戏客户端 | 本轮开启在线认证的 Windows 实测 |
| :--- | :--- |
| 1.21.20.3 · RakNet | 五个后端均已进服、完成皮匠交易、退出并重连 |
| 1.26.70.3 · NetherNet | 26.32、26.40、26.51、26.60 完成同一组操作 |

每个双入口后端只启动一次，两个客户端先后进入同一世界。用 12 张皮革和 8 颗绿宝石开始，两个版本各做一笔交易，最后重连时有 10 颗绿宝石。**双正版客户端同时在线尚未实测。** [同服报告](docs/releases/1.0.0.md)单列了不同传输的双探针、客户端来源、失败重试与验证环境。

<details>
<summary>查看协议范围和仍需验证的情况</summary>

- [1.21.x](docs/bedrock-1.21-protocol-plan.md) 覆盖协议 685 至 898 的 16 个稳定协议组。共用协议的补丁没有逐个实测。
- 26.x 包含 26.0、26.10、26.20、26.30、26.40、26.50、26.60 和 26.70 八组。26.60 进 26.20 的玩法已由协议 2225 探针验证。
- 26.20 的 1.21.20 路径在两轮采样中，服务端 tick 耗时的 p95 中位数分别比原生高 10.2% 和 12.7%，暂不建议扩大部署。26.20、26.32、26.40 的严格发布预检仍有[版本资料缺口](docs/multi-backend.md)。
- 只覆盖原版生存内容。旧服不会因为玩家使用新客户端而增加新版物品。未验收自定义注册表、编辑器、教育版、预览协议及自定义资源包下载。
- 1.20.40 的[独立回环实验](backends/121132/README.md)使用 BDS 1.21.132.3 和 LeviLamina 1.9.9，仍单独提供 [v0.3.3-exp.p120.8](https://github.com/MagicStarMC/MagicStar/releases/tag/v0.3.3-exp.p120.8)。

</details>

## 1.0 里程碑

五个后端共用[协议转换核心](src/MagicStar/Translation)和[注册表](src/MagicStar/Registries)，各自按加载器和 BDS 版本构建。背包、交易和世界数据仍由 BDS 管理。上一个里程碑的 [120 组合报告](docs/evidence/multi-backend/README.md)覆盖 16 组 1.21 协议和 8 组 26.x 协议，保留了与原版 BDS 逐包比较的记录。那一轮的双人探针使用同一种传输。

[配置兼容范围](docs/multi-backend.md#兼容范围) · [开发和打包](docs/build.md) · [更新记录](CHANGELOG.md) · [反馈问题](https://github.com/MagicStarMC/MagicStar/issues/new/choose) · [MIT 许可](LICENSE) · [第三方声明](THIRD_PARTY_NOTICES.md)
