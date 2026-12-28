<h1 align="center">
  <img src="assets/readme/magicstar-milestone.svg" alt="MagicStar 1.0.0-pre.1 · 五个后端，共用一个协议转换核心" width="100%">
</h1>

<p align="center">
  <strong>让不同版本的基岩版玩家进入同一个世界。</strong><br>
  MagicStar 是安装在 LeviLamina 服务端的跨版本插件，玩家无需安装额外模组。
</p>

<p align="center">
  <a href="#安装"><strong>选择安装包</strong></a> ·
  <a href="#哪些客户端可以用">客户端兼容性</a> ·
  <a href="#配置">配置</a> ·
  <a href="docs/evidence/multi-backend/README.md">实测报告</a> ·
  <a href="docs/index.md">文档</a>
</p>

## 1.0 里程碑

从 [v1.0.0-pre.1](https://github.com/MagicStarMC/MagicStar/releases/tag/v1.0.0-pre.1) 开始，**五个 LeviLamina 后端共用一套协议转换核心**。服主可以留在现有的 BDS 版本，按加载器选择安装包。玩家可以用旧客户端进新服，也可以用新客户端进旧服。世界内容、权限、交易和背包仍由服务端决定。

这次变化可以从一张皮革看出来。1.21.20 的玩家在交易窗口拿起皮革，再放回背包，旧版客户端要求响应里写入两个固定宽度的容器字段。现在这条规则只在[一个写入器](src/MagicStar/Translation/StackResponse.h)里维护。五个后端的同一组样本都返回了与原版一致的 **28 字节**，成交后重连也保留了余额。

[这次重构改了什么](docs/releases/1.0.0-pre.1.md) · [与原版 BDS 逐包比较](docs/evidence/multi-backend/README.md) · [更新记录](CHANGELOG.md)

## 安装

> [!IMPORTANT]
> **这是 Windows x64 预发布版，请先用世界副本测试。** 五个包都需要本地的 `start-game.definitions`，ZIP 不包含这份数据。安装前先看[如何准备数据](docs/multi-backend.md#准备本地数据)。需要已发布的 26.60 稳定版时，请使用 [v0.3.2](https://github.com/MagicStarMC/MagicStar/releases/tag/v0.3.2)。

按**服务器的 LeviLamina 精确版本**下载。左列是安装包，最后一列是解压位置。请同时核对[运行时数据版本](docs/multi-backend.md)和 [SHA-256](https://github.com/MagicStarMC/MagicStar/releases/download/v1.0.0-pre.1/SHA256SUMS.txt)。

| LeviLamina · ZIP | 官方 BDS | 放入目录 |
| :--- | :--- | :--- |
| [26.60.9 ↓](https://github.com/MagicStarMC/MagicStar/releases/download/v1.0.0-pre.1/MagicStar-LL-26.60.9-windows-x64.zip) | 1.26.60.6 | `mods/` |
| [26.51.9 ↓](https://github.com/MagicStarMC/MagicStar/releases/download/v1.0.0-pre.1/MagicStar-LL-26.51.9-windows-x64.zip) | 1.26.51.1 | `plugins/` |
| [26.40.6 ↓](https://github.com/MagicStarMC/MagicStar/releases/download/v1.0.0-pre.1/MagicStar-LL-26.40.6-windows-x64.zip) | 1.26.40.8 | `plugins/` |
| [26.32.0 ↓](https://github.com/MagicStarMC/MagicStar/releases/download/v1.0.0-pre.1/MagicStar-LL-26.32.0-windows-x64.zip) | 1.26.32.2 | `plugins/` |
| [26.20.7 ↓](https://github.com/MagicStarMC/MagicStar/releases/download/v1.0.0-pre.1/MagicStar-LL-26.20.7-windows-x64.zip) | 1.26.20.5 | `plugins/` |

1. 停服，备份世界、插件和配置。26.30 与 26.50 系列分别实测了 **26.32.0** 和 **26.51.9**，请勿把 DLL 混装到其他补丁版本。
2. 将 ZIP 里的整个 `MagicStar` 文件夹放入上表对应目录。保留同包的 DLL、清单、`backend.json` 和许可文件。
3. 把 `start-game.definitions` 放进 `MagicStar/config/`。接入 1.21.0 至 1.21.50 协议组时，还应按[数据生成说明](docs/multi-backend.md#准备本地数据)放入 `legacy-item-components.bin`。
4. 保持在线认证，启动隔离服。先用同版本客户端进服，再测试需要的跨版本客户端。升级失败时，停服并[整套回退](docs/multi-backend.md#安装与回退)。

## 哪些客户端可以用

**实机验证**使用 Windows 游戏客户端，开启在线认证，完成进世界、皮匠交易和重连核账。

| 客户端 | 实测结果 |
| :--- | :--- |
| **1.21.20.3** · RakNet | 上表五个后端均通过。 |
| **1.26.70.3** · NetherNet | 26.32、26.40、26.51、26.60 通过。26.20 缺少信令监听。 |

26.70 使用本机 LeviLauncher 实例，Windows 文件签名检查返回 `HashMismatch`。这里记录的是在线认证和游戏内结果，未确认该文件与微软原包一致。两种客户端分开测试，公网和 NAT 环境还需自行验证。

**自动化验证**覆盖 16 组 1.21 协议、8 组 26.x 协议。五个后端的 [120 个组合](docs/evidence/multi-backend/README.md) 都通过了回放和探针玩法测试，其中 9 个组合另有上述实机记录。双人同服使用两个不同协议的探针，每个后端均超过五分钟。

<details>
<summary>查看协议范围和仍需验证的情况</summary>

- [1.21.x](docs/bedrock-1.21-protocol-plan.md) 覆盖协议 685 至 898 的 16 个稳定协议组。共用协议的补丁没有逐个实测。
- 26.x 包含 26.0、26.10、26.20、26.30、26.40、26.50、26.60 和 26.70 八组。26.60 进 26.20 的玩法已由协议 2225 探针验证。
- 26.20 的 1.21.20 路径在两轮采样中，服务端 tick 耗时的 p95 中位数分别比原生高 10.2% 和 12.7%，暂不建议扩大部署。26.20、26.32、26.40 的严格发布预检仍有[版本资料缺口](docs/multi-backend.md)。
- 只覆盖原版生存内容。旧服不会因为玩家使用新客户端而增加新版物品。未验收自定义注册表、编辑器、教育版、预览协议及自定义资源包下载。
- 1.20.40 的[独立回环实验](backends/121132/README.md)使用 BDS 1.21.132.3 和 LeviLamina 1.9.9，仍单独提供 [v0.3.3-exp.p120.8](https://github.com/MagicStarMC/MagicStar/releases/tag/v0.3.3-exp.p120.8)。

</details>

## 配置

在插件目录的 `config/config.json` 中设置兼容范围，保存后重启。下面的示例开放两个协议系列，并关闭托管双入口。

```json
{
  "compatibility": {
    "1.21": true,
    "1.26": true,
    "disabledProtocols": []
  },
  "translationCache": true,
  "translationCacheMiB": 24,
  "dualTransport": {"enabled": false}
}
```

`"1.26"` 对应游戏里的 26.x。只想关闭 26.70 的跨版连接时，填入 `"disabledProtocols": [2259]`。共用协议号的补丁一起生效。原生客户端不受这些跨版本开关影响。

### 26.70 怎么进服

- **26.32、26.40、26.51** 使用 `transport=nethernet`，另设 `netherNetJoinPort`。玩家填写该兼容端口。这三个后端每次只能选择一种传输，接入 1.21.20 时改回 RakNet。参见[26.40 配置示例与 26.32 身份备份](docs/multi-backend.md#2670-客户端的-nethernet-入口)。
- **26.60** 可以使用原生 NetherNet。若还要接入需要 RakNet 的旧客户端，按下方开启双入口。
- **26.20** 本次没有检测到原生 NetherNet 信令监听。即使 2259 探针能走 RakNet，26.70 游戏客户端仍无法从该入口加入。

### 开启双入口

仅适用于配套 `msrak.dll` 的 **26.60.9**。停服后给测试账号配置允许名单，确认 WebRTC 数据端口与托管 RakNet 的 UDP 端口不冲突，在 `server.properties` 中设置以下各项。

```properties
online-mode=true
allow-list=true
transport=nethernet
server-port=19132
enable-lan-visibility=false
```

将 `dualTransport.enabled` 改为 `true`，重启后检查日志中的 `dual_transport`。副入口默认只监听本机回环，最多接收两个托管 RakNet 连接。其他设备加入前，按[双入口指南](docs/managed-raknet-lab.md)核对网卡地址和监听状态。需要关闭时设回 `false` 并重启。

## 开发与反馈

想新增一个后端，可以从[目标清单](config/backends/targets.json)和[隔离构建](docs/multi-backend.md#构建和打包)开始。修复客户端行为时，先查看[共享转换核心](src/MagicStar/Translation)、[注册表](src/MagicStar/Registries)和[实服回归工具](tools/host_lab/README.md)。

遇到问题请[提交 Issue](https://github.com/MagicStarMC/MagicStar/issues/new/choose)，写明客户端、BDS、LeviLamina 和 MagicStar 的版本，实际连接方式以及报错前的最后一步。请只附脱敏日志。账号标识、身份文件和登录数据请留在本机。

[文档导航](docs/index.md) · [稳定版指南](https://github.com/MagicStarMC/MagicStar/blob/v0.3.2/README.md) · [MIT 许可](LICENSE) · [第三方声明](THIRD_PARTY_NOTICES.md)
