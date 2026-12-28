<p align="center">
  <img src="assets/readme/magicstar-cover.jpg" alt="MagicStar" width="900">
</p>

<h1 align="center">MagicStar</h1>

<p align="center">
  <a href="#安装">安装</a> ·
  <a href="#开启双入口">开启双入口</a> ·
  <a href="#哪些客户端可以用">版本兼容</a> ·
  <a href="#配置">配置</a> ·
  <a href="docs/index.md">文档导航</a> ·
  <a href="docs/build.md">构建文档</a> ·
  <a href="docs/pixel-icons.md">像素图标</a> ·
  <a href="https://github.com/MagicStarMC/MagicStar/releases">发布下载</a>
</p>

MagicStar 是基岩版的跨版本插件。比如你的服务器还在跑 26.60，玩家已经更新到了 26.70，装上 MagicStar 就能让他们继续进服。插件只装在服务端，玩家照常填地址和端口就行。

<p align="center">
  <img src="assets/icons/magicstar-pixel-star.svg" alt="MagicStar 像素星" width="64">
  <img src="assets/icons/magicstar-pixel-network.svg" alt="多客户端连接到同一服务端" width="64">
  <img src="assets/icons/magicstar-pixel-terrain.svg" alt="地形和协议转换" width="64">
</p>

> **多后端开发版** 已为五组 LeviLamina SDK 分别构建。精确版本、配套文件及回退步骤见[多后端安装与构建](docs/multi-backend.md)。[120 组合核验](docs/evidence/multi-backend/README.md) 分开记录回放、探针、正式客户端和在线验证。

> **0.3.2** 支持在同一个 26.60 世界里同时接入 RakNet 和 NetherNet 玩家。双入口默认关闭，最多同时接入两个托管 RakNet 连接。旧服务端请查阅[独立后端说明](docs/backend-candidates.md)。

> **1.20.40 已在独立测试服实测可玩。** [下载 v0.3.3-exp.p120.8](https://github.com/MagicStarMC/MagicStar/releases/tag/v0.3.3-exp.p120.8) 需要 BDS 1.21.132.3 和 LeviLamina 1.9.9，仅限本机回环。请按[独立后端说明](backends/121132/README.md)安装，勿混用下方 26.60 的安装步骤或 DLL。

> 0.3.2 修复了 RakNet 误拒公网来源的问题。服务器列表显示全服在线人数和容量，托管 RakNet 仍限两个连接。公网接入需自行验证实际网络环境。

## 安装

MagicStar v0.3.2 需要 Windows x64、**BDS 1.26.60.6** 和 **LeviLamina 26.60.9**，运行时数据用 `26.60.6-server.17`。升级前先停服，备份存档和配置。

用 lip 0.40 或更高版本，在服务端目录运行这条命令就能安装。

```powershell
lip install github.com/MagicStarMC/MagicStar
```

也可以[直接下载压缩包](https://github.com/MagicStarMC/MagicStar/releases/download/v0.3.2/MagicStar-server-windows-x64.zip)，把里面的 `MagicStar` 文件夹放进服务端的 `mods` 目录。`mods/MagicStar/` 下应同时有 `MagicStar.dll`、`msrak.dll` 和 `manifest.json`。请成套更新，保留已有配置。

## 开启双入口

1. 停服后在 `server.properties` 中设置以下各项，每项只保留一行。把玩家加入允许名单。NetherNet 的 WebRTC 数据端口须避开 RakNet 使用的 UDP 端口。

   ```properties
   online-mode=true
   allow-list=true
   transport=nethernet
   server-port=19132
   enable-lan-visibility=false
   ```

2. 将 `mods/MagicStar/config/config.json` 顶层的 `"dualTransport": {"enabled": false}` 改为 `"dualTransport": {"enabled": true}`。旧配置没有这一项时手动添加。保留所需的兼容组。
3. 默认 RakNet 只监听 `127.0.0.1`。允许其他设备加入时，在启动 BDS 的同一 PowerShell 中设置 `$env:MAGICSTAR_RAKNET_IPV4 = "192.168.1.20"`，替换为服务器网卡实际拥有的 IPv4 地址。0.3.2 也支持直接分配给网卡的公网单播地址。若服务器位于 NAT 后，仍填内网网卡地址，公网玩家使用外部加入地址。副入口不接受通配地址或主机名。
4. 启动后检查 `dual_transport status=ipv4_bound`（0.3.1 为 `lan_bound`）或 `loopback_bound`。玩家在“服务器”页手动保存同一个地址和端口。26.70 走 NetherNet，26.50 等旧客户端走 RakNet。若显示 `unavailable`，先检查上述配置、端口和两个 DLL 的版本。

公网接入还取决于部署环境能否分别到达 RakNet UDP、原生 NetherNet 信令和 WebRTC 数据端口。插件不配置路由器、防火墙或端口转发，也不改变 BDS 的允许名单和登录验证。

关闭双入口时将 `enabled` 设回 `false` 并重启。升级或回退前用 `stop` 等待进程退出，禁止热卸载传输库。

### 26.70 怎么进服

先按玩家版本选择入口。**只把 RakNet 改为 NetherNet 会让旧协议玩家失去所需入口。** 即使旧客户端支持其他传输，正式包仍检查实际使用的路由。

| 客户端 | 0.3.2 正式包的路由要求 | 仅开 NetherNet 时 |
| --- | --- | --- |
| 已登记 1.21、26.00 至 26.51 | RakNet | 无法通过该单入口接入 |
| 26.60 / 26.65，协议 2225 | 交由 BDS 处理 | 取决于原生支持与配置 |
| 26.70，协议 2259 | NetherNet | 具备所需传输，仍需通过正常登录 |

正式包编译时启用了 `mixed_native_lanes`，它检查协议和传输是否匹配。运行时 `dualTransport.enabled` 控制是否请求托管 RakNet 监听，默认关闭。日志中的适配器 `ready` 只证明该版本通过了启动自检。实际监听结果请看 BDS 和副入口的启动日志。

- **单 RakNet** 保持 `transport=raknet` 和 `dualTransport.enabled=false`。需确认 BDS 和客户端支持该传输，26.70 无法从该入口加入。
- **混服** 按[开启双入口](#开启双入口)配置 NetherNet 主入口，并启用托管 RakNet，让旧客户端仍可达。托管副入口最多两个 RakNet 连接。
- **单 NetherNet** 若只需 26.70 和受原生支持的客户端，保留 `dualTransport.enabled=false`，将 `server.properties` 的传输设置为以下值，保存并重启。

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
| 1.20.x | [独立 1.21.132.3 后端](backends/121132/README.md)已实测 1.20.40 本机游玩，其余四组仅通过离线测试。26.60 后端进展见[回环实验记录](docs/bedrock-1.20.80-lab.md)。 |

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
  "translationCacheMiB": 24,
  "dualTransport": {"enabled": false}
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

26.50 与 26.70 的双人测试覆盖了同服、双方轮流退出重连、举盾受击和放盾、连续在线 30 分钟。其他版本组合的覆盖范围见[双入口验证记录](docs/managed-raknet-lab.md)。各版本的单人测试不能代替双人实测。

复测双入口时，请在“服务器”页保存测试服地址和 `server-port` 指定的端口再加入。两个入口共用这个端口号。26.50.4 和 26.70.3 均在默认端口 `19132` 完成了踢出后重连。局域网卡片在这两个版本上都曾于登录前报错。

## 从源码构建

接手开发或复测双入口时，先按[开发交接流程](docs/agent-workflow.md)确认工作树、构建类型和验收进度。

双入口正式版需要匹配的 Go 传输库和 C++ 插件。SDK、构建命令、回归测试和发布打包见[构建与维护](docs/build.md)。

## 代码从哪看

- [Native](src/MagicStar/Native) 接入 BDS，[Runtime](src/MagicStar/Runtime) 保存连接、会话和转换缓存状态。
- [PacketAdapters](src/MagicStar/PacketAdapters) 放各版本的包转换和注册表。处理某个版本的地形、背包或动作时，从这里找对应协议。
- [config](config) 固定服务端版本和镜像，[tools](tools) 放兼容检查和数据生成工具，[tests](tests) 放离线测试。
- [文档导航](docs/index.md) 按使用者、开发者和协议资料整理构建、兼容性和验收记录。

遇到问题，可以到 [Issues](https://github.com/MagicStarMC/MagicStar/issues) 附上客户端、BDS、LeviLamina 和 MagicStar 的版本，说明卡在连接、进世界还是某个具体操作，并附脱敏日志。

[更新记录](CHANGELOG.md) · [MIT 许可证](LICENSE) · [第三方声明](THIRD_PARTY_NOTICES.md)
