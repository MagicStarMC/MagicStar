# 本机协议回归

这组工具在单独的平坦世界中分别运行合成探针和正式客户端测试。使用版本匹配的签名 BDS 与 LeviLamina。普通服务端和玩家存档不能作为测试目录。

## 准备探针

每个客户端协议有一个独立的 Go 模块，包含固定依赖的 `go.mod`、`go.sum`、入口 `main.go` 和版本适配 `version.go`。版本适配提供 `probeLogger`、`finishLoading` 和 `movementInput`。已有的 1.21 实验模块使用 [旧版传输适配](../build_121_lab_client.py)。旧模块的离线连接只使用本机合成身份。挂载的外部模块和官方样本不随源码分发。

`build_probe.py` 通过 Go overlay 只替换入口，保留模块对协议读写器的显式修正。它禁用联网下载，记录最终源码、模块声明、调用到的本地覆盖文件和可执行文件的 SHA-256。缺少对应协议的本地模块时，该组合不能标为已经实测。不要用其他协议的探针改握手版本代替。

```powershell
python -B tools/host_lab/build_probe.py 712 ./lab/g712 ./lab/probes/712.exe --cache ./lab/go-cache
```

运行时还会核对编译时的 `protocol.CurrentProtocol`。712 探针显式使用旧 Windows 平台 7，其余协议保留各自库的默认值。探针在进入世界前就开始读取 #63，逐条核对长度、条目数和剩余字节。明细只保留这些统计和包摘要。每个客户端进程通过 Windows 作业对象限额 192 MiB。该限制不应用于 BDS。

## 隔离服

先用 [构建工具](../build_backend.py) 和 [候选包检查](../package_backend.py) 生成、核对对应 DLL。安装到独立测试目录。配置中的版本组均开启，主矩阵使用原生 RakNet。关闭公开可见性，不使用端口转发。BDS 不允许为离线模式开启白名单。只在隔离测试目录使用以下配置，禁止复制到对外服务的安装目录。

```ini
server-ip=127.0.0.1
server-port=50851
server-portv6=50852
server-udp-ports=127.0.0.1:50851:50851
enable-lan-visibility=false
transport=raknet
online-mode=false
allow-list=false
level-type=FLAT
level-name=mslab-fresh
level-seed=712
allow-cheats=true
gamemode=survival
force-gamemode=true
difficulty=peaceful
max-players=6
view-distance=8
tick-distance=4
diagnostics-capture-auto-start=false
diagnostics-capture-max-files=1000
```

`allowlist.json` 仅作为测试身份清单，内容为各协议的 `{"name":"MSV040A712","ignoresPlayerLimit":false}` 对象组成的数组。离线 BDS 不执行该清单。启动器会检查配置、加载器和原始镜像，向本次进程传入 `MAGICSTAR_LOOPBACK_ONLY=isolated`。插件在处理网络设置前检查实际 RakNet 对端，只接受回环地址。启动器检查已启用相应钩子的日志及实际 UDP 监听，并把结果保存在 `listeners.json`。监听在通配地址不代表套接字只绑定回环。测试进程的准入限制不能替代公网服务器的正版认证。

每次启动前检查运行中的 BDS，测试工具之间共用一把临时互斥锁。重复使用同一测试目录和可执行文件路径，每次换一个输出目录。一个进程可接收多条测试命令，退出时发送 `stop` 并等候日志和退出码。

如 26.32 启动日志显示补充 RakNet 状态，测试工具会向同一回环端口发出一次 Unconnected Ping。开始游戏前必须收到匹配的时间戳、离线标识、GUID、协议和端口。公告由 33 字节包头、两字节大端 UTF-8 长度及正文组成。正文可带加载器追加的 `LeviLamina;`。本机留存 `announcement.bin`，公开报告只记录长度与摘要等验证字段。

探针以平地出生点为准。先完成自动化场景，再操作正式客户端。若出生点下方曾被挖空，首包的临时高度不能用于估算到村民的距离。保留这轮失败记录，把 `level-name` 换成未使用的测试世界再运行。

```powershell
python -B tools/host_lab/run_world.py 2651 ./lab/2651 ./lab/probes ./lab/run-2651
```

在该终端依次输入下列命令，首列是本次输出标签。每组标签、协议和场景必须唯一。

```text
native matrix 2193
first matrix 712 2225
batch matrix all
ground world all
mixed pair 712 2225
endurance soak 712 2225 318
stop
```

- `move` 仅验证农民交易窗口、皮革移到光标再放回、关闭和重开。
- `play` 还会请求两个子区块，尝试一次未付款的交易，按当前报价购买面包，重开核对次数，再尝试将金锭合成为金粒。
- `return` 用同一个合成身份重连，仅观察服务端回传的背包。
- `matrix` 先完成整批协议的 `play`，再按相同顺序分别 `return`。这样为 BDS 释放上次登录身份留出时间，同时能核对其他玩家加入后原背包是否仍然正确。
- `world` 由探针发出放置和破坏动作，控制台两次执行 `testforblock`。同时切换侧栏分数和 HUD。换维度后等待正确列到达，再请求非空子区块并返回主世界。
- `pair` 两个协议使用相同的请求序号，面对不同的农民，各自持有 4 和 9 个绿宝石。两组交易请求的时间范围必须重叠。两人完成后反序重连，各自核实余额、成交和合成产物。
- `soak` 同时连接两个不同协议的探针。每 30 秒刷新手持物和测试方块。跳过登录时恢复的旧物品栈，等下一次服务端更新后再丢弃。每端都需观测对方的移动、装备和掉落物。持续时间按双方实际重叠的时段核算。要求探针重叠时间和服务端双人采样都达到 5 分钟。示例使用 318 秒为先后进服留出余量，期间保持两名玩家在线。协议 2259 探针每发送 200 次移动输入再发送一条完整的 `ClientMovementPredictionSync`（#322）。核对 `prediction` 事件数和前 16 条采样摘要，避免只测移动而漏掉旧服读取新版预测属性时发生的断线。
- `bench ticks 712` 在同一进程交替进行五轮原生与 712 探针测试，记录官方 `level_tick` 分布。依赖 [BDS 诊断命令](https://learn.microsoft.com/en-us/minecraft/creator/commands/commands/script?view=minecraft-bedrock-experimental) 和[诊断文件保留设置](https://learn.microsoft.com/en-us/minecraft/creator/documents/bedrockserver/server-properties?view=minecraft-bedrock-stable)。隔离服须关闭自动采集，并给 `diagnostics-capture-max-files` 留出高于当前文件数和新增采样数的余量。本机设置为 1000。工具在启动每轮前检查余量，防止轮转旧记录。
- `shop showcase leatherworker` 或 `shop showcase farmer` 要求隔离服只有一个正式客户端在线，且没有探针。工具摆放交易摊位、发放测试物品并生成村民。交易仍由客户端完成。使用 `--access online` 启动时必须配套 `online-mode=true`，禁止合成探针。只在整个实机回合结束后退出服务端。

每轮诊断的 12 秒内还按 250 毫秒间隔记录 48 对 BDS 工作集和私有提交量样本。报告先取每轮各自峰值，再对原生和 712 各取五轮中位数。整进程复用会保留缓存。采样窗口以外的分配、短时峰值与插件单独占用量无法由这个指标推断。

交易请求顺序参考 [LeviMC 的 Bedrock 工作站差异记录](https://levimc.org/bedboo/reference/differences/crafting)。报价和实测结果以本机匹配版本 BDS 的实际响应为准。收到成功响应仍须核对消耗、产物、交易次数与重连后计数。

原始二进制包、世界、服务器日志和 DLL 留在本机。网络记录跳过登录和握手包。对外报告只保留去身份化的观察结果、摘要和样本索引。

## 以原生 RakNet 为主入口的本机验证

适用于带 `MSNNStartV1` 接口的目标 `121132`、`2610`、`2620`。按[本机配置](../../docs/multi-backend.md#开启双入口)启用双入口。将下方命令的 `2620` 换成实际目标。使用本页原有的隔离平坦世界，保持 `transport=raknet`。将 `server-udp-ports` 设为 `127.0.0.1:50820:50820`，`server-port=50820`，`server-portv6=50821`。允许名单只放一个正式测试账号。

```powershell
python -B tools/host_lab/run_world.py 2620 ./lab/server ./lab/probes ./lab/nn20-online --access online --transport dual
```

启动器核对同一 PID 的原生 UDP 和回环 TCP，并对照日志确认实际信令端口。分别启动旧版与 26.70，在同一进程内核对余额。使用 `stop` 正常退出。正式 DLL 拒绝离线探针模式。测试专用配套 DLL 只能在另行准备的本机离线世界使用，不随候选分发。

## 26.70 的 NetherNet 入口

26.70 正式客户端需要 NetherNet。主矩阵保留 RakNet 探针的实测结果，带托管入口的 2660 应明确拒绝该连接。其他后端即使允许 2259 探针走 RakNet，也不代表正式客户端能加入。仅在目标 BDS 支持绑定本机信令端口时启动下面的隔离世界。另建探针时使用相同的 2259 模块和不同的输出目录。本机 NetherNet 探针只接受双方的 IPv4 回环候选，依赖含完整预测包写入器的 gophertunnel v1.64.0。两者的模块、版本适配和候选包摘要须能交叉核对。

在上面的隔离配置中改用 `transport=nethernet`、`max-players=1` 和新的 `level-name`。插件的 `dualTransport.enabled` 设为 `false`。保留回环地址，`server-udp-ports` 的地址和两个端口均须与本机测试地址和端口相符。BDS 以 TCP 接收信令，游戏流量经协商后的 UDP 连接传输。启动器检查该进程的 TCP 监听，拒绝通配地址、非回环地址和意外端口。RakNet 的对端检查只用于 RakNet。

26.32、26.40 和 26.51 的兼容入口按[配置说明](../../docs/multi-backend.md#开启双入口)另设 `netherNetJoinPort`。本机测试分别采用 50932、50940 和 50951，BDS 原生端口分别为 50832、50840 和 50851。启动工具核对同一 PID 的两个回环监听及插件的启动记录，再把探针连接到配置的兼容端口。26.32 在 BDS 私有配置目录保存由 Windows 保护的服务器身份。复用同一实例时保留该文件，严禁把密钥及协商原文归档。26.60 使用原生信令端口。

```powershell
python -B tools/host_lab/build_probe.py 2259 ./lab/g2259 ./lab/nethernet/2259.exe --transport nethernet --cache ./lab/go-cache
python -B tools/host_lab/run_world.py 2660 ./lab/2660 ./lab/nethernet ./lab/signal-2660 --transport nethernet
```

依次执行 `signal matrix 2259` 和 `signal world 2259`。同一身份的两组操作之间留出至少 15 秒，等待 BDS 释放上一连接。结束后发送 `stop`。在证据清单的相应目标下配置 `"nethernet": {"run": "signal-2660", "probes": "nethernet", "labels": ["signal"]}`。报告分列两个入口，优先核对已进入世界的 NetherNet 连接。一个入口的进服、背包和区块记录不能与另一入口拼接。

如果测试服已报告启动和插件就绪，但同一 PID 上完全没有 TCP 监听，保留启动、退出、服务端日志和 `<运行名>-session.log`。报告清单可以用 `"nethernet": {"run": "webrtc14-2620", "reason": "no-signaling-listener"}` 记录这一阻断。只接受开启在线认证的隔离服、匹配该进程的监听查询无结果、没有玩家连接、正常退出且部署与主矩阵一致的证据。通用命令失败、超时和无文件均不能单独证明无监听。

正式客户端另用新世界和输出目录，启用 `online-mode=true` 和 `allow-list=true`，允许名单只留一名测试玩家，`ignoresPlayerLimit` 设为 `false`。启动时同时指定 `--transport nethernet --access online`。使用正式客户端登录，此模式拒绝合成探针。允许名单、日志和截图仅保留在本机。

在隔离世界排查信令超时，可对照测试空 STUN 列表。先备份该实例的 LeviLamina 配置并核对摘要，停服后只修改 `targeted.netherNetPatch.stunServers`。记录对照前后的运行条件，实验结束后核对备份并恢复原文件，验证恢复后的摘要。这只能证明本机回环路径，不能证明跨网可达。

## 1.0 双入口同服回归

[正式版记录](../../docs/releases/1.0.0.md)包含三类独立运行。每次只启动一个 BDS，使用相同的程序目录、独立的平坦世界和新的输出目录。在更换插件或世界前先执行 `stop` 并确认干净退出。每次保留启动清单、监听、日志与退出摘要。

1. **正式包在线测试**使用 `--transport dual --access online`，只允许自己的测试账号。先用一个客户端登录、交易、退出、重连核账，再依次换另一个客户端。全程复用同一 BDS 和世界，不重置物品。只有一台客户端时，不能据此认定双正版同时在线。
2. **双探针测试**使用单独编译的回环测试 DLL 和合成身份。712 用 RakNet，2259 用 NetherNet，两者都连接同一 BDS 的同一玩家端口。单个探针不能选择 `dual`。
3. **最终 ZIP 启动检查**重新解压发布包，保留在线认证和允许名单，在没有旧配置和玩家的情况下核实自动配置、同进程监听、公告与正常停服。

1.0.0 的四个双入口目标都用 `server-ip=127.0.0.1`、`transport=nethernet`、`max-players=2`、`enable-lan-visibility=false`。本机隔离工具要求 WebRTC UDP 使用主端口加 10，例如 26.40 的 `server-port=50840` 对应 `server-udp-ports=127.0.0.1:50850:50850`。两个玩家均填 50842。正式包使用 `online-mode=true`、`allow-list=true`。1.0.0 的 26.20 只运行 RakNet 实机与启动检查。

在独立测试目录用 [构建说明](../../docs/build.md#生成发布包) 的同一套依赖构建测试 DLL。将 `build/fixtures/2640/bin/MagicStar/MagicStar.dll` 只放进隔离服的对应插件目录，其他 DLL 和数据仍取自该版本正式包。确认仅有回环地址、禁止 LAN、没有转发、用户名单仅含两个合成身份，再使用上文的离线设置。测试 DLL 带独立标记，由工具在受限子进程中启用。启动器拒绝混用，打包器拒绝分发这个 DLL。

```powershell
python -B tools/host_lab/build_dual_fixture.py 2640 --transport build/msrak-1 -j 2
python -B tools/host_lab/run_world.py 2640 ./lab/2640 ./lab/probes ./lab/dual-2640 --transport dual --nethernet-probes ./lab/nethernet
```

分别按前文生成 712 和 2259 探针。确认服务端就绪后按顺序运行下列命令。两组之间留出至少 15 秒释放身份。两次 `survivor` 分别指定退出后重连的一端，另一端须保持原连接，同时核对双方的玩家列表、移动和控制台人数变化。

```text
mixed pair 712 2259
mixed soak 712 2259 318
keepnn survivor 712
keeprk survivor 2259
mixed world 2259 712
stop
```

`dual_report.py` 从受控目录复核进程、协议、传输、启动回执、分项日志、重连与截图摘要。每次安装的 `installed.json` 需记录安装包名称和 SHA-256、版本、运行模式、是否首次启动、加载后的配置与各运行库的摘要。最终启动目录另用 `release-check.json` 记录 `udp` 公告的 `bytes` 和 `sha256`。双入口还要记录同端口 `GET /v1/join` 响应的 `get_join` 对象（`code`、`bytes`、`sha256`）与 712 网络设置探针的退出码 `probe_settings_exit`。若实机 ZIP 与最终包不同，使用 `--measured-archive` 提供原包，仅允许变更第三方声明与其清单。任何运行库、数据或插件清单变更都要重新实测。原始记录留在本地。

在源码根目录可用下面的命令复核已发布的脱敏记录。第二条命令还需要 LLVM 和同一目录中的五个 ZIP 及 `SHA256SUMS.txt`。这两条命令仅供开发者复核，服主无需执行。

```powershell
python -B tools/verify_stable_release.py
python -B tools/verify_stable_release.py ./downloads
```

## 包回放和性能

先按[构建文档](../../docs/build.md#生成发布包)准备 `start-game.definitions`和同目录下的 `legacy-item-components.bin`。每个服务端使用与其协议匹配的原生包体目录，例如 `p2193/011-01.bin`。输入包按客户端协议放在 `input/<协议>/`，包括 #30、#47、#144 和 #147。默认不包含传输握手和登录原文。可选的 `reconnect/` 放置早到的 #50 和 #30。每次回放使用新的输出目录。

```powershell
xmake build -P tests/pure -j 1 magicstar_tests
./build/windows/x64/release/magicstar_tests.exe
xmake build -P tests/pure -j 1 magicstar_backend_replay
./build/windows/x64/release/magicstar_backend_replay.exe 2193 ./lab/p2193 ./lab/input ./lab/start-game.definitions ./lab/replay/2193
python -B tools/host_lab/decode_replay.py ./lab/replay ./lab/probes ./lab/readers.json --hosts 2193
```

完整矩阵按服务端协议 975、1001、2168、2193、2225 分别回放，之后省略 `--hosts` 以核验五个目录。独立读取器逐个检查输出，未识别、截断、剩余字节、超时和丢失结果都不能通过。

性能工具在独立二进制中编译固定提交的头文件，避免和当前代码混用同名内联函数。原生对照的 #174 来自本机对应版本进入世界后实际返回的非空子区块。原生目录还需 #111、#148 和 #162。示例给出 2660 的五轮交错对照。

```powershell
git archive --format=zip --output=build/bench-e50b2af.zip a6af5eb14ab9d5c49aceb5d2262b816ff1122cc4 src/MagicStar
Expand-Archive -LiteralPath build/bench-e50b2af.zip -DestinationPath build/bench-e50b2af
xmake build -P tests/pure -j 1 magicstar_bench_reference
xmake build -P tests/pure -j 1 magicstar_bench_shared
python -B tools/host_lab/benchmark.py 2660 ./lab/p2225 ./lab/input ./lab/p2225/174-01.bin ./lab/profile-2660.json
```

每轮每种操作取 512 批，每批 16 次。p50 和 p95 来自每批平均值，汇总采用五轮中位数。计数器覆盖普通 C++ new 分配。frame_bytes 为显式生成的最终帧字节数，未统计编译器和依赖库内部全部复制。空缓存测量在计时前准备新缓存，热缓存要求已有预热记录，三种路径必须逐字节一致。该工具不测 BDS 帧耗时，实服诊断和游戏时间采样另列。


## 每个目标的证据

[完整矩阵](../../docs/evidence/multi-backend/README.md)按五个服务端协议和 24 个客户端协议列出结果。原版 BDS 目录和安装了 LeviLamina 的原生连接分开保存。前者通过 `stock_images.py` 检查微软签名、机器类型、启动版本、退出日志、样本清单和摘要。后者保留启动日志、运行的插件摘要和各个原生探针记录。签名检查要求原始 EXE 在本机可用。不要在运行中的服务端替换文件。

每个目标应先跑通原生 `play`、`return`、`world`，再调用 `project.py`。它把同协议的原生样本与这次实服的事件、子区块、重连和显示包组成输入目录，记录每个源文件的出处。示例假设原生回合的标签是 `trial`。

```powershell
python -B tools/host_lab/project.py 2651 ./lab/native/p2193 ./lab/input ./lab/start-game.definitions ./lab/run-2651 ./lab/samples/p2193 ./lab/replay/2193
python -B tools/host_lab/decode_replay.py ./lab/replay ./lab/probes ./lab/readers.json
python -B tools/host_lab/audit_candidates.py ./lab build/host-candidates/delta2 ./lab/preflight.json --strict 2651 build/abi-check2651.json --strict 2660 build/abi-check2660.json
python -B tools/host_lab/stock_images.py ./lab/locations.json ./lab/stock.json
python -B tools/host_lab/report.py ./lab/evidence.json ./lab/report
python -B tools/host_lab/verify_report.py ./lab/report
```

`locations.json` 用十进制协议号作键，每项包含独立原版 BDS 的 `image`、`log` 和 `samples` 相对路径。样本采用 `011-01.bin` 或 `down-011-01.bin` 命名。对照按同一 ID 内的序号进行，未配对的包和首个不同的字节另列。#11 与 #162 的物品表按名字比较 ID、标记和带类型的 NBT。712 的 #65 和 #148 另外核对交互类型、事件载荷、动态容器字段和槽位，允许本次新分配的实体或栈 ID 不同。975 之前的 #111 逐包检查坐标、角度字段长度和七个保留位。表内 `stock_delta_flags` 与 `output_delta_flags` 分别为两端按小端序读取的十六进制标志值。

旧采样器使用 `layout: zero-based` 的清单，要求同目录有 `counts.json` 且 `receipt` 指定原进程的核对记录。加载时将 `11-0.bin` 归一为 `011-01.bin`，验证进程退出码、镜像摘要和所有序号。若原版仅留下 #52，指定 `layout: recipe-only`，仅比较 `52.bin`，不认定有物品表。上述两种记录仍须验证签名和完整启停日志。导出的 `standalone.csv.gz` 以 `sample` 区分 `replay` 和各次实服采样。#63 和 #12 不保存玩家原始内容。

`audit_candidates.py` 的 `--supporting` 参数可指向独立的输入清单。键 `975_schemas` 和 `1001_schemas` 分别引用 [26.20](https://github.com/Mojang/bedrock-protocol-docs/tree/436df94790d4ed1132a4db2985962c281f63eda3/json) 与 [26.30](https://github.com/Mojang/bedrock-protocol-docs/tree/ba81d713aa983bb6bc26fe662a9934c5de1838a5/json) 对应提交的完整源码 ZIP。键 `1001_bds`、`1001_levilamina`、`1001_runtime` 引用[三个归档](../../docs/legacy-2632-inputs.md)，`2168_metadata` 引用 26.40 发布的 metadata.zip。通过这些检查只补充来源证据，不改变严格预检状态。

`evidence.json` 引用本地样本、读包器、运行目录和已核对的实机截图。归档只含脱敏摘要。最后一条命令可以在没有测试服、原始包或客户端的环境中复查归档摘要、120 个组合、每行次序、逐路由流水摘要和 Markdown 汇总。检查器也会根据各自的交易时段和重连记录重算并发结果，检查采样顺序、探针版本和内存峰值，再重算五轮 tick 中位数与 p95 倍率。原始二进制、正式身份、截图和完整日志仍需留在受控的本地环境。

实机记录的 `via` 默认为 `direct`。若服务器列表阶段已失败，填写 `failure: "before-routing"` 并给出截图索引和未发生玩家路由的日志区间。只有这种失败允许空区间。本机转发实验补齐了空公告时，标记 `via: "status-control"`，保存 `status-trial.log` 中的本机端口和补齐次数。此类对照不计入直连、在线验证和成交统计。 外置信令对照使用 `via: "join-control"` 和 `join-control.log`，同样不算直连。候选包内置的兼容端口须有启动日志和监听记录。实机成交、重新登录后核账必须对应同一协议、客户端构建、候选包、进程和不重叠的日志区间。若记录了客户端可执行文件摘要，两次也须一致。
