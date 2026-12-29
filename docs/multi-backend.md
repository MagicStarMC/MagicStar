# MagicStar 1.1 安装与连接

**首次安装只需要对应版本的一个 ZIP。** 如果你看到过提取 StartGame、克隆数据仓库的说明，那是 [1.0.0-pre.1 的旧流程](https://github.com/MagicStarMC/MagicStar/blob/v1.0.0-pre.1/docs/multi-backend.md)。从 [1.0.0 正式版](https://github.com/MagicStarMC/MagicStar/releases/tag/v1.0.0)起，两份协议表已经放进每个安装包。

## 安装与回退

1. 停服。备份世界、`server.properties` 和原有 `MagicStar` 目录。
2. [按 LeviLamina 版本下载 ZIP](../README.md#安装)，把其中的 `MagicStar` 文件夹直接解压到下表所列的 `plugins` 或 `mods` 目录。升级时合并目录并一起更新同包文件，保留自己的 `config/`。
3. 启动服务器。除 26.60 外查找 `MagicStar host ready`，26.60 查找 `MagicStar enabled: canonical p2225`。先用熟悉的客户端进入世界。要同时接入新旧客户端，再看[双入口设置](#开启双入口)。

以 26.40.6 为例，解压后检查下面的路径。若出现 `MagicStar/MagicStar/`，把内层文件夹放到 `plugins/` 下。

```text
plugins/
└─ MagicStar/
   ├─ MagicStar.dll
   ├─ LegacyLogin.dll
   ├─ msrak.dll
   ├─ manifest.json
   ├─ backend.json
   ├─ data/
   │  ├─ start-game.definitions
   │  └─ legacy-item-components.bin
   └─ config/                         首次启动时生成
      └─ config.json
```

1.9.9、26.10.14 和 26.20.7 没有 `msrak.dll`。26.60 改放在 `mods/` 下。保留随包提供的许可与声明文件。ZIP 不包含服务器、加载器、世界或账号信息。

**从预发布版升级**时，已有的 `config/config.json` 不会被重写。插件对两份数据分别优先检查 `config/` 中的旧文件，缺少时读取 `data/`。如果旧文件校验失败，先停服备份，再把出错文件移出插件目录，让插件使用随包版本。不要移走 `config/nethernet-operator.dpapi`。

**回退**时停服，恢复同一后端的整套旧插件、配置及原有身份文件。若世界已发生异常写入，恢复相应世界备份。重启后检查进服、背包与交易余额。

## 版本对照

| 系列 | 目标 | LeviLamina | 官方 BDS | 服务端运行数据 | 协议 | 安装位置 |
| --- | --- | --- | --- | --- | ---: | --- |
| 1.21.132 | 121132 | 1.9.9 | 1.21.132.3 | 1.21.132-server.10 | 898 | `plugins/MagicStar` |
| 26.10 | 2610 | 26.10.14 | 1.26.10.4 | 26.10.4-server.17 | 944 | `plugins/MagicStar` |
| 26.20 | 2620 | 26.20.7 | 1.26.20.5 | 26.20.5-server.7 | 975 | `plugins/MagicStar` |
| 26.30 | 2632 | 26.32.0 | 1.26.32.2 | 26.32.2-server.4 | 1001 | `plugins/MagicStar` |
| 26.40 | 2640 | 26.40.6 | 1.26.40.8 | 26.40.8-server.9 | 2168 | `plugins/MagicStar` |
| 26.50 | 2651 | 26.51.9 | 1.26.51.1 | 26.51.1-server.12 | 2193 | `plugins/MagicStar` |
| 26.60 | 2660 | 26.60.9 | 1.26.60.6 | 26.60.6-server.17 | 2225 | `mods/MagicStar` |

26.32 和 26.51 分别用于验证 26.30 和 26.50 协议系列。二进制没有在字面版本 26.30.x 或 26.50.x 上验收。同一协议号不足以判断 DLL 可否互换。

## 开启双入口

1.21.x 通过 RakNet 连接，26.70 通过 NetherNet 连接。两个入口都把玩家交给同一 BDS 进程，玩家权限、允许名单和世界保存由 BDS 管理。按下面两组选一种配置。

### 1.9.9、26.10.14 和 26.20.7

这三个包保留 BDS 原生 RakNet。新增的 **NetherNet 仅供本机连接**，默认关闭，不需要单独启动网关。先把玩家加入允许名单，再停服核对 `server.properties`，每个键只保留一行。玩家上限须显式设为 1 至 100。

```properties
transport=raknet
online-mode=true
allow-list=true
server-ip=127.0.0.1
server-port=19132
server-portv6=19133
max-players=10
```

在 `plugins/MagicStar/config/config.json` 合并下列配置。保留原有其他设置，确保 1.26 协议组与 2259 可用。

```json
{
  "dualTransport": {"enabled": true},
  "netherNetJoinPort": 0
}
```

启动后查看 `MagicStar NN121132`、`NN2610` 或 `NN2620` 的 `loopback TCP=` 日志。26.70 填 `127.0.0.1` 与该端口，旧版仍用原 UDP 端口。自动选择优先使用同号 TCP，冲突时尝试主端口加 2。显式指定的端口若被占用，插件会关闭新入口并保留 RakNet。

信令只监听回环，WebRTC 使用另外协商的本机 UDP 地址。旧 BDS 自带的 RakNet 可能监听所有网卡，请保留防火墙限制。持久身份写入 `plugins/MagicStar/config/nethernet-operator.dpapi`，不要与其他服务器共享。停服后还原 `dualTransport.enabled=false` 可回到单入口。

### 26.32.0、26.40.6、26.51.9 和 26.60.9

以下是本机测试示例。先把玩家加入允许名单，再停服修改 `server.properties`。已有键要原位修改，不要在文件末尾重复添加。已有端口可以保留，确保 WebRTC 数据使用的 UDP 端口与 RakNet 分开。

```properties
online-mode=true
allow-list=true
transport=nethernet
server-ip=127.0.0.1
server-port=19132
server-portv6=19133
server-udp-ports=127.0.0.1:19142:19142
enable-lan-visibility=false
```

新安装包会自动生成启用双入口的配置。旧配置没有 `dualTransport` 或此前选择了关闭时，在 `MagicStar/config/config.json` 中加入或修改 `"dualTransport": {"enabled": true}`，其他配置保留。重启后两种客户端都填下表同一行的玩家地址。

| 后端 | 示例玩家地址 | 端口如何选择 |
| --- | --- | --- |
| 26.32、26.40、26.51 | `127.0.0.1:19134` | 原生信令已占用 TCP 19132，插件为客户端共用 TCP 和 UDP 19134 |
| 26.60 | `127.0.0.1:19132` | 原生信令用 TCP 19132，托管 RakNet 用 UDP 19132 |

26.32、26.40、26.51 的 `netherNetJoinPort` 为 0 时，双入口通常使用 `server-port + 2`，避开原生端口、IPv6 端口和越界值。以 **`dual_transport status=… port=…`** 为准。若需固定玩家端口，设为 1024 至 65535 内的空闲整数。例如希望玩家沿用 19132，可将 BDS 的 `server-port` 调到空闲的 19134，另设 `"netherNetJoinPort": 19132`。端口冲突时插件会给出提示，不会尝试占用其他服务的端口。

不需要双入口时，设 `dualTransport.enabled=false` 后重启。使用 RakNet 主入口时由 BDS 直接监听。26.32、26.40、26.51 仅使用 NetherNet 兼容信令时仍可显式设置 `netherNetJoinPort`，设为 0 则关闭兼容端口。

### 其他设备加入

以下说明仅适用于 26.32 及以上的四个后端。前三个旧后端的内置 NetherNet 不支持远程连接。

- `127.0.0.1` 只适合本机。26.32、26.40、26.51 可将 `server-ip` 改成服务器实际持有的 IPv4 地址，同时调整 `server-udp-ports`。不要使用通配地址、域名或网关的公网地址作为网卡绑定地址。
- 26.60 沿用独立的 RakNet 绑定。要让其他设备访问，在**启动 BDS 的进程环境**中把 `MAGICSTAR_RAKNET_IPV4` 设成上述本机 IPv4 地址。启动后核对 `ipv4_bound` 日志。未配置时副入口默认只监听回环。
- 玩家只填写一个地址和端口。网络侧要保证信令 TCP、RakNet UDP 和 WebRTC 数据路径均可达。托管 RakNet 最多同时接收两个连接，BDS 的 `max-players` 限制全世界。公网、NAT 和跨设备连接未在本轮验收。

### 26.70 客户端的 NetherNet 入口

26.32、26.40、26.51 的兼容端口会回答新版服务器列表请求，只把加入请求发给当前进程的 BDS。客户端首次连接可能需要确认服务器身份，请核对地址和端口。

- 26.32 原生应答缺少新版客户端要求的服务器身份。插件按 [Mojang 接入指南 §5.2](https://github.com/Mojang/bedrock-protocol-docs/blob/main/additional_docs/NetherNetOnboardingGuide.md#52-producing-the-server-assertion-in-the-answer)为同一进程的原生应答补充运营方声明，保留 BDS 的 DTLS 指纹。已有的身份声明原样保留。首次连接可能出现信任提示，应先核对连接目标。
- 26.32 首次启用兼容端口时在 `plugins/MagicStar/config/nethernet-operator.dpapi` 创建身份文件。它使用 [Windows DPAPI 当前用户保护](https://learn.microsoft.com/en-us/windows/win32/api/dpapi/nf-dpapi-cryptprotectdata)。升级和回退时保留文件与服务账号，和世界一起做受控的私密备份。更换机器或账号不保证可直接解密。读取失败时不会覆盖旧身份，先检查账号和备份。移除文件后首次启动会创建新身份，玩家需要重新核实。不要把该文件加入仓库、安装包或报告。
- 26.32 使用 RakNet 时，只有本机回包的服务器 GUID 匹配且原生公告为空，插件才会在原端口补充公告。无需启用局域网可见性。

## 兼容范围

`config/config.json` 示例适用于启用双入口的服务器。26.60 省略 `netherNetJoinPort`。保存后重启。

```json
{
  "compatibility": {"1.21": true, "1.26": true, "disabledProtocols": []},
  "translationCache": true,
  "translationCacheMiB": 24,
  "dualTransport": {"enabled": true},
  "netherNetJoinPort": 0
}
```

`1.26` 对应游戏里的 26.x。将 `disabledProtocols` 设为 `[2259]` 可关闭 26.70 跨版连接。禁用规则按协议组生效，原生客户端不受影响。想保留双入口，请确保 2259 和需要接入的旧版协议都已启用。

## 连接排障

| 现象或日志 | 处理方法 |
| --- | --- |
| DLL 未加载、版本不匹配 | 按上表核对 BDS、LeviLamina 和运行数据，重新解压整个对应 ZIP |
| `missing or mismatched` | 检查同包的 `data/` 是否完整，再检查 `config/` 下的旧定义文件 |
| `reason=server_properties` | 检查在线认证、允许名单、主传输和端口，每项保留一行，端口只填写十进制数字 |
| `reason=port_conflict` 或 `discovery failed` | 核对兼容端口、TCP 占用、绑定地址和 26.32 身份文件 |
| 旧服 `unavailable stage=-1`、`-2` 或 `-3` | 依次对应属性不匹配、TCP 绑定失败、身份文件不可用。不要删除原身份文件 |
| `interface unavailable` 或 `event registration failed` | 核实主 DLL 与配套 DLL 来自同一个 ZIP，并检查加载器的精确版本 |
| `reason=secondary_start` | 核对本机 IPv4、UDP 占用及 WebRTC 数据端口。主入口照常运行 |
| `reason=transport_dependency` | 从同一 ZIP 恢复完整 DLL，重新启动，避免热切换 |
| 服务器可见，进服失败 | 重新选中目标服务器，核对玩家地址、端口、允许名单及本机网络。反馈时附上脱敏后的最后几行日志 |
| 服务器页无法加载 | 若页面仍有“我的服务器”，可从这里选择已保存的服务器。客户端尚未发起连接时，插件无法代替客户端加载市场或列表 |

## 核验下载

需要核对下载时，使用 Windows 自带的 PowerShell，比较目标 ZIP 的结果与 [SHA256SUMS.txt](https://github.com/MagicStarMC/MagicStar/releases/download/v1.1.0/SHA256SUMS.txt) 中同名文件的一行。

```powershell
Get-FileHash -Algorithm SHA256 .\MagicStar-LL-26.40.6-windows-x64.zip
```

## 实机验证范围

[1.1.0 验证记录](releases/1.1.0.md)列出新增的本机双入口、各版本的验证范围和限制。[1.0.0 同服记录](releases/1.0.0.md)列出客户端、传输方式、同世界重连、并发探针和未验证项。[预发布版 120 组合报告](evidence/multi-backend/README.md)保留原有逐包回放、独立解码和同传输对照，不能替代跨传输并发实测。

1.21.132 和 26.10 的旧版协议元数据缺口仍在。26.20、26.32、26.40 的签名镜像仍缺少严格预检要求的版本资源。前两者另缺发布版协议元数据归档。原始摘要、签名、源码目录或历史归档在报告中分开记录。这些预检项保持未通过，安装时仍校验目标加载器、BDS 摘要和 ABI。

## 构建和打包

[开发者构建文档](build.md)包括数据重建、按目标编译和完整包校验。使用发布 ZIP 的服主可以跳过这些步骤。

## 如何移植和验证

- [共享核心](../src/MagicStar/Translation)按源端和目标端选择布局。局部差异直接处理，交易、配方与背包共享语义，方块和物品在[注册表层](../src/MagicStar/Registries)确定可逆性。显示替代项不能用来反推玩家操作。只有同一源内容和协议组合下的不可变子区块存储前缀可以共享。
- 除 2660 外的六个后端使用[公共原生绑定](../backends/host)。2660 保留原生身份与传输所有者，通过 [SharedWorld](../src/MagicStar/Native/SharedWorld.cpp) 接入同一转换会话。1.20 实验和 2660 的 2259 专用入口保留原有边界。原先三套实验后端、旧业务层与配套测试已移除，可通过 Git 提交 [`1889b84`](https://github.com/MagicStarMC/MagicStar/tree/1889b84fb1ab704189386c3cac5040514ecb03e5/backends) 查阅。镜像摘要和 26.32 的历史依赖清单保留在 `config/backends/`。
- 每个连接独立持有玩家标识、窗口、请求与注册表。旧客户端登录时若保存的物品早于注册表到达，会先暂存，再按验证后的表编码。#148 的 712 容器固定字段在[一个写入器](../src/MagicStar/Translation/StackResponse.h)处理。小栈 ID 的原版样本为 28 字节，较大的变长栈 ID 会增加总长度。
- [实体增量包 #111](../src/MagicStar/Translation/Actors.cpp) 的压缩标志在 944 及更早版本保留七个高位，原版将它们置为 1。975 和 1001 只保留六位，第十位用于完成上一段插值。回归测试同时覆盖两个压缩布局之间的转换和现代布局的往返。
- 旧 Windows 玩家在部分新服停在“定位服务器”，原因是 Cereal 写入 #63 玩家列表时不能表示旧 UWP 平台值，到了发送钩子只能看到截断后的包。2168 和 2193 的原生绑定在创建展示对象时映射成 Win32，2225 在原生发包前投影。处理范围限于 #63 和 #12，不修改登录身份或玩家对象。712 探针用旧平台值重测，原生接收端还要能读完整的双人列表。
- [实服工具](../tools/host_lab/README.md)说明回放、独立解码、并发交易、时长与证据。新增后端应先增加精确的镜像、SDK 和数据声明，核对原生 Hook，再为存在实际差异的包增加目标端布局和双向测试。不得在旧实验业务层复制 24 个客户端分支。
