# MagicStar 1.0 预发布版 · 五个 LeviLamina 后端

本分支为 Windows x64 构建独立插件。先匹配下表，再看[按协议列出的验证结果](evidence/multi-backend/README.md)。当前包只供隔离测试。正式服请保留当前已验收的版本与世界备份。

| 系列 | 目标 | LeviLamina | 官方 BDS | 服务端运行数据 | 协议 | 安装位置 |
| --- | --- | --- | --- | --- | ---: | --- |
| 26.20 | 2620 | 26.20.7 | 1.26.20.5 | 26.20.5-server.7 | 975 | `plugins/MagicStar` |
| 26.30 | 2632 | 26.32.0 | 1.26.32.2 | 26.32.2-server.4 | 1001 | `plugins/MagicStar` |
| 26.40 | 2640 | 26.40.6 | 1.26.40.8 | 26.40.8-server.9 | 2168 | `plugins/MagicStar` |
| 26.50 | 2651 | 26.51.9 | 1.26.51.1 | 26.51.1-server.12 | 2193 | `plugins/MagicStar` |
| 26.60 | 2660 | 26.60.9 | 1.26.60.6 | 26.60.6-server.17 | 2225 | `mods/MagicStar` |

26.32 和 26.51 分别用于验证 26.30 和 26.50 协议系列。二进制没有在字面版本 26.30.x 或 26.50.x 上验收。同一协议号不足以判断 DLL 可否互换。

26.20、26.32、26.40 的签名镜像没有提供严格预检要求的版本资源。前两者另缺发布版协议元数据归档。原始摘要、签名、可核对的源码目录或历史归档各自记录，不据此解除发布限制。报告可在没有 BDS 和客户端的机器上复查。

```powershell
python -B tools/host_lab/verify_report.py docs/evidence/multi-backend
```

## 实机验证范围

同一组客户端协议可能有多个补丁。下面只列本机实际打开游戏、启用在线认证、完成皮匠成交并重连核账的路径。两个版本使用各自的隔离世界，未在一台电脑上同时运行两个客户端。

| 服务端 | 1.21.20.3（712） | 1.26.70.3（2259） | 传输限制 |
| --- | --- | --- | --- |
| 26.20.7 | RakNet 直连 | 受阻 | 指定 NetherNet 后未检测到该 BDS 进程的 TCP 信令监听 |
| 26.32.0 | RakNet 直连 | NetherNet 兼容端口 | 需要稳定的运营方身份，旧版公告缺失时在原端口补充 |
| 26.40.6 | RakNet 直连 | NetherNet 兼容端口 | 原生列表响应为空或无法识别新版查询 |
| 26.51.9 | RakNet 直连 | NetherNet 兼容端口 | 实机沿用原始 STUN 设置，探针另做回环对照 |
| 26.60.9 | RakNet 直连 | 原生 NetherNet | 本轮 NetherNet 回环使用空 STUN 列表，测试后恢复 |

26.70 来自本机的 LeviLauncher 实例。Windows 对该 EXE 的签名检查结果为 `HashMismatch`。报告保留其文件摘要、在线登录记录和界面核账结果，不据此认定 EXE 与微软分发文件相同。一次回环成功无法证明公网或 NAT 环境下可达。

本机没有安装 26.60 游戏客户端。26.60 进 26.20 的协议和玩法请查 [2225 探针记录](evidence/multi-backend/2620.json)。另两个已安装客户端 26.40.5 和 26.50.4 在选服前停在列表加载，26.40.5 的市场还出现过 `C-0010`。二者均没有向该测试服发起登录。微软列出的 [connect 深层链接](https://learn.microsoft.com/en-us/minecraft/creator/reference/content/deep-links?view=minecraft-bedrock-experimental#connect)取决于游戏版本及系统注册。本机直接将链接传给单独的 26.40.5 EXE 只打开主菜单，不能当作可靠的直连方式。

## 准备本地数据

[v1.0.0-pre.1](https://github.com/MagicStarMC/MagicStar/releases/tag/v1.0.0-pre.1) 的五个 ZIP 使用同一组数据。它们须由服主在本地准备。若没有原生 StartGame 包体或此前提取的定义文件，**先保留现有服务器版本**。不要从不明来源下载其他服务器的配置、身份文件或抓包。

下载[此版源码](https://github.com/MagicStarMC/MagicStar/archive/refs/tags/v1.0.0-pre.1.zip)，用 Python 3.11 或更新版本在解压后的源码根目录执行命令。

1. 准备自己测试服上协议 2193 或 2225 的一个原生 `StartGame`（#11）未压缩包体，以下假定已保存为 `./lab/011-01.bin`。也可传入已经提取的同版 `start-game.definitions`。工具只从中提取通过固定摘要检查的 98 项定义。完整流量文件、登录包、存档和 BDS 的 EXE 均不可作为输入。

   ```powershell
   python -B tools/extract_host_definitions.py ./lab/011-01.bin ./local-config/start-game.definitions
   ```

2. 兼容 1.21.0 至 1.21.50 协议组时，还需使用带历史记录的 [CloudburstMC/Data](https://github.com/CloudburstMC/Data) 仓库。已有仓库可以跳过克隆，直接传入其目录。生成器校验五次提交的源数据，只写入新文件。

   ```powershell
   git clone --mirror https://github.com/CloudburstMC/Data.git ./lab/CloudburstData.git
   python -B tools/protocol_codegen/legacy_components.py ./lab/CloudburstData.git ./local-config/legacy-item-components.bin
   ```

3. 将生成的文件放进目标插件的 `MagicStar/config/`。定义文件应为 72,860 字节，组件文件应为 180,529 字节。任一命令失败都应停止安装，先核对输入协议、文件和 Git 历史。缺少定义文件会阻止加载。缺少组件文件时早期客户端退回仅下发表内 ID 的路径，不适用完整的验证结论。

### 核验下载

将五份 ZIP 和 `SHA256SUMS.txt` 放在同一目录，安装 LLVM 并确保 `llvm-readobj` 在 PATH 中，即可逐个核对包清单、PE 架构、导出和实测 DLL 摘要。

```powershell
python -B tools/stage_prerelease.py ./downloads
```

只有一个 ZIP 时，可按下例检查 26.40.6。将 `./server` 替换为对应的隔离服务端根目录。若未准备早期物品组件，可省略 `--components` 及其文件名。

```powershell
python -B tools/package_backend.py 2640 ./downloads/MagicStar-LL-26.40.6-windows-x64.zip --verify --server ./server --definitions ./local-config/start-game.definitions --components ./local-config/legacy-item-components.bin
```

[里程碑记录](releases/1.0.0-pre.1.md)列出了实测包与预发布包的对应关系。归档记录的候选 ZIP 摘要和下载文件的摘要不同，DLL 内容一致。

## 构建和打包

环境要求见[构建文档](build.md)。[目标清单](../config/backends/targets.json)通过各自的镜像清单固定协议号与 BDS 摘要。每个目标在 `build/hosts/<目标>` 生成配置、头文件、对象文件和插件。仓库根的单独 xmake 工程保留 26.60 旧入口，供回归对照。

所有 xmake 构建串行运行，每个构建最多四个任务。示例使用本地 26.51 镜像和已取得的原版 StartGame 样本。在 PowerShell 中逐步运行，遇到非零退出码立即停止。

```powershell
python -B tools/build_backend.py 2651 -j 1
./tools/legacy_login/build.ps1 -HostBuild build/hosts/2651
python -B tools/extract_host_definitions.py ./lab/p2193/011-01.bin ./lab/start-game.definitions
python -B tools/protocol_codegen/legacy_components.py ./lab/CloudburstData.git ./lab/legacy-item-components.bin
python -B tools/package_backend.py 2651 build/MagicStar-LL-26.51.9-windows-x64.zip --server ./lab/2651 --definitions ./lab/start-game.definitions --components ./lab/legacy-item-components.bin
python -B tools/package_backend.py 2651 build/MagicStar-LL-26.51.9-windows-x64.zip --verify --server ./lab/2651 --definitions ./lab/start-game.definitions --components ./lab/legacy-item-components.bin
```

本机验证使用各目标已有的 SDK 缓存、相应的 LeviBuildScript 规则和 prelink。离线复现时传入 `--offline --repo <对应版本的本地仓库>`，按缓存实际位置设置 xmake 的包目录和 PATH。没有在空机器上验证全部历史依赖仍能从网上取得。打包时也可用 `--login <已构建的 LegacyLogin.dll>` 指向同一个经过验证的旧版登录组件。

仅在 2660 需要托管 RakNet 组件时执行以下命令。生成目录应为新路径。构建和打包必须引用同一套头文件与 DLL。

```powershell
python -B tools/check_managed_raknet.py --output build/msrak-candidate
python -B tools/build_backend.py 2660 -j 1 --transport build/msrak-candidate
./tools/legacy_login/build.ps1 -HostBuild build/hosts/2660
python -B tools/package_backend.py 2660 build/MagicStar-LL-26.60.9-windows-x64.zip --transport build/msrak-candidate --server ./lab/2660 --definitions ./lab/start-game.definitions --components ./lab/legacy-item-components.bin
```

## 安装与回退

1. 在隔离目录安装匹配的 BDS、加载器与运行数据。停服后完整备份世界、插件目录及配置。使用上面的 `--verify --server ... --definitions ...` 校验候选包。保留原始 BDS 或预加载器保存的 `.bak`。两者同时存在时必须都匹配。
2. 将 ZIP 内的 `MagicStar` 目录放到表中对应位置，避免多套一层同名目录。保留 `manifest.json`、`backend.json`、`MagicStar.dll`、`LegacyLogin.dll` 和许可文件。带托管入口的 2660 同时保留配套 `msrak.dll`。包名、SHA-256、插件内嵌版本、PE 导出和文件清单均可独立核对。
3. 按[本地数据说明](#准备本地数据)安装 `config/start-game.definitions`。请勿放入整个 #11 包或其他未通过校验的样本。
4. 需要支持协议 685 至 766 时，放入 `config/legacy-item-components.bin`。686 复用 685 的字段定义。组件版本记录在[注册表报告](../tools/protocol_codegen/generated/wave1-registry.json)。
5. 先单独测试原生客户端，再测试已启用的跨版客户端。开启 1.21 和 26.x 的配置示例如下。禁用列表只影响跨版连接。旧四个后端不能启用托管双入口。正式客户端 2259 还需要 NetherNet。不要将探针测试的离线设置、测试世界或环境变量用于对外服务。
6. 出现重复发包、物品计数异常、身份错配或启动校验失败时停服。恢复同一后端的上一套完整 DLL、清单、配置和定义文件。若有持久化异常，使用该后端的世界备份。重新检查启动日志、同版本进服和背包。不要热切换正在使用的转换器。

```json
{
  "compatibility": {"1.21": true, "1.26": true, "disabledProtocols": []},
  "translationCache": true,
  "translationCacheMiB": 24,
  "dualTransport": {"enabled": false}
}
```

## 26.70 客户端的 NetherNet 入口

26.32、26.40 和 26.51 可在原生 NetherNet 模式下启用兼容信令。客户端填写插件的 TCP 端口，BDS 仍在自己的端口处理 WebRTC 和游戏连接。两个端口属于同一进程。该配置不会在这三个旧后端同时启动 RakNet。需要接入 1.21.20 时，本轮验证单独启动了 RakNet 世界。26.60 有独立的传输设置，不使用下面的兼容端口。

以下是本机在线测试用的 26.40 示例。将已有玩家加入测试服的允许名单，停服后修改 `server.properties`，另在 `plugins/MagicStar/config/config.json` 的顶层加入 `"netherNetJoinPort": 50940`。保留 `dualTransport.enabled=false`。

```ini
transport=nethernet
server-ip=127.0.0.1
server-port=50840
server-udp-ports=127.0.0.1:50840:50840
enable-lan-visibility=false
online-mode=true
allow-list=true
max-players=1
```

启动日志应出现 `MagicStar NetherNet join discovery port=50940`。在 26.70 中连接 `127.0.0.1:50940`。默认值 0 关闭兼容端口，启用时只接受 1024 到 65535 且不同于 BDS 原端口的整数。显式指定 `server-ip`，非回环地址必须开启在线验证。此处仅验收回环连接，未验证公网、NAT 穿透或自定义信令服务。

- 26.40 的原端口可能返回空公告。26.40 和 26.51 不能直接识别带新版查询参数的服务器列表请求。插件按实际世界名、人数、协议和模式提供状态，只向配置的本机 BDS 转交加入请求。玩家登录、白名单、交易和游戏流量由 BDS 处理。
- 26.32 原生应答缺少新版客户端要求的服务器身份。插件按 [Mojang 接入指南 §5.2](https://github.com/Mojang/bedrock-protocol-docs/blob/main/additional_docs/NetherNetOnboardingGuide.md#52-producing-the-server-assertion-in-the-answer)为同一进程的原生应答补充运营方声明，保留 BDS 的 DTLS 指纹。已有的身份声明原样保留。首次连接可能出现信任提示，应先核对连接目标。
- 26.32 首次启用兼容端口时在 `plugins/MagicStar/config/nethernet-operator.dpapi` 创建身份文件。它使用 [Windows DPAPI 当前用户保护](https://learn.microsoft.com/en-us/windows/win32/api/dpapi/nf-dpapi-cryptprotectdata)。升级和回退时保留文件与服务账号，和世界一起做受控的私密备份。更换机器或账号不保证可直接解密。读取失败时不会覆盖旧身份，先检查账号和备份。移除文件后首次启动会创建新身份，玩家需要重新核实。不要把该文件加入仓库、安装包或报告。
- 26.32 使用 RakNet 时，只有本机回包的服务器 GUID 匹配且原生公告为空，插件才会在原端口补充公告。无需启用局域网可见性。

26.20 的限制出现在信令监听阶段。兼容端口依赖已有的原生 WebRTC 服务，无法独立承载游戏数据。[26.60 的托管组件](managed-raknet-lab.md)给已有 NetherNet 的 BDS 增加 RakNet 接入。把它装到只有 RakNet 的旧服上并不能提供 NetherNet。要接入 26.70，仍需另行验证该旧版的原生传输支持或开发能完成身份验证和连接清理的传输接入。

## 如何移植和验证

- [共享核心](../src/MagicStar/Translation)按源端和目标端选择布局。局部差异直接处理，交易、配方与背包共享语义，方块和物品在[注册表层](../src/MagicStar/Registries)确定可逆性。显示替代项不能用来反推玩家操作。只有同一源内容和协议组合下的不可变子区块存储前缀可以共享。
- 旧四个后端使用[公共原生绑定](../backends/host)。2660 保留原生身份与传输所有者，通过 [SharedWorld](../src/MagicStar/Native/SharedWorld.cpp) 接入同一转换会话。1.20 实验和 2660 的 2259 专用入口保留原有边界。原先三套实验后端、旧业务层与配套测试已移除，可通过 Git 提交 [`1889b84`](https://github.com/MagicStarMC/MagicStar/tree/1889b84fb1ab704189386c3cac5040514ecb03e5/backends) 查阅。镜像摘要和 26.32 的历史依赖清单保留在 `config/backends/`。
- 每个连接独立持有玩家标识、窗口、请求与注册表。旧客户端登录时若保存的物品早于注册表到达，会先暂存，再按验证后的表编码。#148 的 712 容器固定字段在[一个写入器](../src/MagicStar/Translation/StackResponse.h)处理。小栈 ID 的原版样本为 28 字节，较大的变长栈 ID 会增加总长度。
- [实体增量包 #111](../src/MagicStar/Translation/Actors.cpp) 的压缩标志在 944 及更早版本保留七个高位，原版将它们置为 1。975 和 1001 只保留六位，第十位用于完成上一段插值。回归测试同时覆盖两个压缩布局之间的转换和现代布局的往返。
- 旧 Windows 玩家在部分新服停在“定位服务器”，原因是 Cereal 写入 #63 玩家列表时不能表示旧 UWP 平台值，到了发送钩子只能看到截断后的包。2168 和 2193 的原生绑定在创建展示对象时映射成 Win32，2225 在原生发包前投影。处理范围限于 #63 和 #12，不修改登录身份或玩家对象。712 探针用旧平台值重测，原生接收端还要能读完整的双人列表。
- [实服工具](../tools/host_lab/README.md)说明回放、独立解码、并发交易、时长与证据。新增后端应先增加精确的镜像、SDK 和数据声明，核对原生 Hook，再为存在实际差异的包增加目标端布局和双向测试。不得在旧实验业务层复制 24 个客户端分支。
