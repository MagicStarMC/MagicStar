<p align="center">
  <img src="assets/readme/magicstar-cover.jpg" alt="MagicStar" width="900">
</p>

<h1 align="center">MagicStar</h1>

<p align="center">
  <a href="#安装">安装</a> ·
  <a href="#2670-怎么进服">26.70 进服</a> ·
  <a href="#哪些客户端可以用">版本兼容</a> ·
  <a href="#配置">配置</a> ·
  <a href="docs/build.md">构建文档</a> ·
  <a href="https://github.com/MagicStarMC/MagicStar/releases">发布下载</a>
</p>

MagicStar 是基岩版的跨版本插件。比如你的服务器还在跑 26.60，玩家已经更新到了 26.70，装上 MagicStar 就能让他们继续进服。插件只装在服务端，玩家照常填地址和端口就行。

> **0.3.0-rc1 预发布**的默认安装包适用于 26.60。另有 26.51 实验包和 26.40、26.32 源码目标。旧服的跨版本通道只面向 RakNet 协议 2225 主玩家，不能套用下方主版兼容表。请先查阅[后端版本、安装位置和验收范围](docs/backend-candidates.md)。

## 安装

MagicStar v0.3.0-rc1 主版需要 Windows x64、**BDS 1.26.60.6** 和 **LeviLamina 26.60.9**，运行时数据用 `26.60.6-server.17`。升级前先停服，备份存档和配置。

这是预发布版本，不替代最新正式版；请在独立测试世界使用。想用正式版时可用 lip 0.40 或更高版本，在服务端目录运行：

```powershell
lip install github.com/MagicStarMC/MagicStar
```

要测试本次候选版，请[直接下载预发布 ZIP](https://github.com/MagicStarMC/MagicStar/releases/download/v0.3.0-rc1/MagicStar-server-windows-x64.zip)，把里面的 `MagicStar` 文件夹放进服务端的 `mods` 目录。解压后检查一下，DLL 应该在 `mods/MagicStar/MagicStar.dll`，别多套一层文件夹。

### 26.70 怎么进服

26.70 客户端要用 NetherNet。如果你的服还在用 RakNet，先确认其他玩家的客户端也支持 NetherNet，再把 `server.properties` 里的 `transport` 改成下面这样，保存后重启服务器。

```properties
transport=nethernet
```

已经在用 NetherNet 的服不用改。MagicStar 默认开启 26.70 兼容，也不用关掉在线验证。要是连不上，先核对游戏里保存的 IP 和端口，再看[连接说明](docs/p2259-compatibility.md#连接条件)。

## 哪些客户端可以用

| 客户端 | 目前测过的情况 |
| --- | --- |
| 26.70 | Windows 1.26.70.3 已在开启正版验证的 26.60 测试服通过 NetherNet 登录并进世界。 |
| 26.60 / 26.65 | 两个版本共用服务端原生协议。26.65 用模拟客户端测过进服、移动和背包。 |
| 26.00、26.10、26.20 / 26.21、26.30、26.40、26.50 / 26.51 | 都已适配。26.00 已通过 Xbox 在线验证并进入世界。 |
| 1.21.0 至 1.21.132 | 16 组稳定协议都测过离线进服。1.21.93 和 1.21.131 也用正式客户端测过在线登录和进世界。 |
| 1.20.x | 还在开发，v0.3.0-rc1 里没有。 |

v0.2.5 修复了 1.21.131 上附魔台不显示选项、鼠标中键选不了方块、给马装鞍时掉线的问题。这三项都用[模拟客户端复测过](docs/bedrock-1.21-protocol-plan.md#protocol-898-gameplay)。

玩法以服务端的 26.60 为准。用 26.70 进服也不会多出新版的方块和物品。目前主要测试原版生存世界，暂不支持自定义方块和物品、编辑器和教育版世界、预览版客户端。

[1.21 小版本对照表](docs/bedrock-1.21-protocol-plan.md) · [26.65 和 26.70 测试记录](docs/p2259-compatibility.md) · [玩法兼容记录](docs/legacy-gameplay-audit.md)

## 配置

所有兼容选项默认都开着。想限制哪些版本能进服，再改这里就行。

第一次开服会生成 `mods/MagicStar/config/config.json`。升级时会保留旧配置，只有缓存选项的旧文件也能继续用。改完配置记得重启服务器。

```json
{
  "compatibility": {
    "1.21": true,
    "1.26": true,
    "disabledProtocols": []
  },
  "translationCache": true,
  "translationCacheMiB": 24
}
```

- 不想让 1.21 的玩家进服，就把 `"1.21"` 改成 `false`。关掉 `"1.26"` 会同时关闭 26.00 至 26.51 和 26.70 的兼容。26.60 和 26.65 不受这两个开关影响。
- 只想关掉 26.70，可以填 `"disabledProtocols": [2259]`。几个版本共用一个协议号时会一起关闭，比如 `[898]` 会同时关掉 1.21.130、1.21.131 和 1.21.132。
- 26.00、26.10、26.20、26.30、26.40、26.50 的协议号依次是 `924`、`944`、`975`、`1001`、`2168`、`2193`。
- `translationCache` 控制转换缓存。`translationCacheMiB` 是所有版本共用的缓存上限，默认 24 MiB，可设为 1–48。缓存设置无效时会跳过缓存。

启动日志中的 `stage=ready` 表示适配器已通过启动自检，`disabled_by_config` 表示配置已关闭，`contract_unavailable` 表示自检未通过。如果 JSON 损坏或兼容选项无效，跨版本适配会全部关闭，修正后重启即可。

## 一个端口，多个版本

<p align="center">
  <img src="assets/readme/magicstar-single-port.jpg" alt="多种客户端协议经过 MagicStar 汇入同一个 BDS 服务端" width="900">
</p>

MagicStar 为各版本客户端转换地形、物品、实体和动作等数据。账号验证、权限和世界状态继续由 BDS 管理。

## 从源码构建

准备 xmake 3.0+、LLVM（`clang-cl`）、Visual Studio C++ 工具与 Windows SDK。把源码放到纯英文、无空格的路径，在仓库根目录执行：

```powershell
xmake f -c -y -p windows -a x64 -m release
xmake build MagicStar
```

产物在 `bin/MagicStar/`。SDK 版本、回归测试和发布打包见 [构建与维护](docs/build.md)。

## 代码从哪看

- [Native](src/MagicStar/Native) 接入 BDS，[Runtime](src/MagicStar/Runtime) 保存连接、会话和转换缓存状态。
- [PacketAdapters](src/MagicStar/PacketAdapters) 放各版本的包转换和注册表。处理某个版本的地形、背包或动作时，从这里找对应协议。
- [config](config) 固定服务端版本和镜像，[tools](tools) 放兼容检查和数据生成工具，[tests](tests) 放离线测试。

遇到问题，可以到 [Issues](https://github.com/MagicStarMC/MagicStar/issues) 附上客户端、BDS、LeviLamina 和 MagicStar 的版本，说明卡在连接、进世界还是某个具体操作，并附脱敏日志。

[更新记录](CHANGELOG.md) · [MIT 许可证](LICENSE) · [第三方声明](THIRD_PARTY_NOTICES.md)
