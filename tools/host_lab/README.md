# 本机协议回归

这组工具在单独的平坦世界中分别运行合成探针和正式客户端测试。使用版本匹配的签名 BDS 与 LeviLamina。普通服务端和玩家存档不能作为测试目录。

## 准备探针

每个客户端协议有一个独立的 Go 模块，包含固定依赖的 `go.mod`、`go.sum`、入口 `main.go` 和版本适配 `version.go`。版本适配提供 `probeLogger`、`finishLoading` 和 `movementInput`。已有的 1.21 实验模块使用 [旧版传输适配](../build_121_lab_client.py)。旧模块的离线连接只使用本机合成身份。挂载的外部模块和官方样本不随源码分发。

`build_probe.py` 通过 Go overlay 替换入口，并在需要时修正指定版本的读写器，不改动原始模块。它禁用联网下载，记录最终源码、模块声明、调用到的本地覆盖文件和可执行文件的 SHA-256。缺少对应协议的本地模块时，该组合不能标为已经实测。不要用其他协议的探针改握手版本代替。

```powershell
python -B tools/host_lab/build_probe.py 712 ./lab/g712 ./lab/probes/712.exe --cache ./lab/go-cache
```

运行时还会核对编译时的 `protocol.CurrentProtocol`。712 探针显式使用旧 Windows 平台 7，其余协议保留各自库的默认值。探针在进入世界前就开始读取 #63，逐条核对长度、条目数和剩余字节。明细只保留这些统计和包摘要。每个客户端进程通过 Windows 作业对象限额 192 MiB。该限制不应用于 BDS。

## 开发版的 1.20 和 1.21.90 回归

`all` 始终表示已发布 1.1.0 的 24 个协议。测试开发版时，给七个原后端准备以下八套独立的 gophertunnel 编解码器。沿用已有实验模块的本机离线身份封装，保留 `go.mod` 中指向该版本本地 `gophertunnel` 目录的替换声明。构建器通过 Go overlay 修正读包差异。649 的 #161 在 tick 之后还有一个预测类型字节，671 的交互事件还需读取目标实体 ID。

旧版批量方块更新 #172 的子区块原点和每个变化位置均使用无符号 VarInt 传输 Y 的 32 位值。构建器只在相应读取器中调整这些字段，保留 #174 和 #175 的有符号中心坐标。`world` 同时观察 #21 和 #172 的主层。报告检查原点对齐、每条更新的坐标范围和指定位置的方块状态，按收包顺序匹配放置与破坏，并要求 BDS 两次 `testforblock` 成功。准备场地时的空气更新、相邻方块和次层水块都不能用作破坏证据。

| 协议 | 589 | 594 | 618 | 622 | 630 | 649 | 662 | 671 |
| --- | --- | --- | --- | --- | --- | --- | --- | --- |
| Go 模块版本 | v1.30.0 | v1.31.0 | v1.32.0 | v1.33.0 | v1.34.1 | v1.35.0 | v1.36.1 | v1.37.0 |

`12193` 使用 818、819 的**原版**登录包格式，单独输出到另一目录。传入 `--host-protocol 819` 后，818 的离线包会显式写入该 BDS 要求的离线类型。禁止将这种探针用于在线认证。

```powershell
foreach ($p in 589,594,618,622,630,649,662,671) {
    python -B tools/host_lab/build_probe.py $p ./lab/g$p ./lab/probes120/$p.exe --cache ./lab/go-cache
    if ($LASTEXITCODE) { throw "probe $p" }
}
foreach ($p in 818,819) {
    python -B tools/host_lab/build_probe.py $p ./lab/g$p ./lab/probes819/$p.exe --host-protocol 819 --cache ./lab/go-cache
    if ($LASTEXITCODE) { throw "probe $p" }
}
```

在 26.32、26.40、26.51 和 26.60 的双入口隔离服上，另用下列命令构建 1.20 探针。它保留每版的游戏编解码器，使用与托管监听器同一版本的 RakNet 处理握手，在进程结束前等候传输层确认关闭。原始模块及 Go 缓存内的源码均不改动。不要为兼容旧探针关闭服务端的握手校验。

```powershell
python -B tools/host_lab/build_120_raknet.py 589 ./lab/g589 ./lab/dual120 --cache ./lab/go-cache
```

按下节配置隔离服。为避免 BDS 短时间内仍保留前一次的玩家名额，八协议测试建议设置 `max-players=10`，探针仍逐一运行。示例使用 LL 1.4.4，其他后端替换目标名、服务端目录、探针目录和包名，另取新输出目录。

```powershell
python -B tools/host_lab/run_world.py 12193 ./lab/12193 ./lab/probes819 ./lab/run-12193
```

在运行中的终端输入 `first development`，等到 `batch_finished first` 再输入 `stop`。命令依次检查每种协议的交易与合成、重连、方块和维度切换。1.20 会使用一根金合欢原木合成四块木板，重连检查原料和产物，再用原先的木板放置方块并破坏。仅在 1.21.93 的测试世界临时预加载下界中心区块，结束时移除常加载区。必须实际收到下界区块和主世界返回包才算通过。

```powershell
python -B tools/host_lab/development_report.py ./lab/MagicStar-LL-1.4.4-windows-x64.zip ./lab/run-12193 ./lab/verified-12193.json --probes ./lab/probes819
```

报告核对候选包、BDS 和加载器版本、进程、监听端口、客户端握手、服务端出生记录和包摘要。`--probes` 只指向自己构建的受信目录。工具核对可执行文件摘要后，逐个解码采样策略保留的下行包体。缺测、未知包、读包失败或剩余字节都会导致非零退出，补测后会保留所有尝试并注明重试。此命令只接受同一进程的隔离 RakNet 记录，无法证明正版登录、NetherNet 或跨网连接。不要上传原始测试世界、流量或登录资料。

按[版本清单](../protocol_codegen/bedrock_120.py)从 [mc-zuri/bedrock-data 的固定版本](https://github.com/mc-zuri/bedrock-data/tree/f86a4c3d0e17598955068c4dc32b3bf10f1c92f6)取得八个 `release/<build>/` 目录下的 `items.json.gz`、`entities.json.gz`、`biomes.json.gz`。将文件保存到 `./lab/items/`，文件名前加 `<build>-`。例如 `1.20.62.03` 的移动样本和协议 649 的注册表来源独立，注册表使用清单固定的 `1.20.61.01-items.json.gz` 等三个文件。

工具先核对 24 份原始文件的 SHA-256，再逐项比较 #11 的物品编号和标记、#162 的 NBT 类型、浮点精度、列表顺序和字段值、#119 的实体编号、刷怪蛋和召唤标记，以及 #122 的群系名称、气候、降雨、水色和标签。群系标签只改变顺序时会记入 `tag_order`。可重复指定 `--run` 加入其他后端。来源是 Linux BDS 的类型化导出，不能替代同版本的正版客户端进服记录。

```powershell
python -B tools/host_lab/check_120_registry.py ./lab/items ./lab/registry.json --run ./lab/run-2610 ./lab/verified-2610.json
```

### 村民交易专项

在 1.21.132.3 隔离服运行一次 `all villager 898`，使用 898 原生探针采集 13 个职业首次打开和重开的报价。测试期间复用同一进程。等到批次结束后输入 `stop`。将原生采集目录记作 `./lab/native-898`。另在各个后端的 1.20 隔离测试中依次输入 `leatherworker villager 1.20`、`mason villager 1.20`，每批等到完成再继续。也可以在同一进程追加 `first development`。专项只移动并归还一张皮革，核对报价、关窗和重开。实际成交需另外验证。

给离线回放准备一份完整的 898 输入副本 `./lab/with-offers`，其中原有的 `080-01.bin` 仍须匹配交易请求。`stage` 在副本里新建 `offers/`，把 26 份原生报价排在原交易之后。重新使用已有输出目录会报错。以下命令沿用本页的 1.20 回放输入、读包器和映射仓库。

```powershell
python -B tools/host_lab/check_120_trades.py stage ./lab/native-898 ./lab/probes898 ./lab/with-offers
./build/windows/x64/release/magicstar_backend_replay.exe 898 ./lab/with-offers ./lab/input120 ./lab/data/start-game.definitions ./lab/merchants/898 --1.20
python -B tools/host_lab/check_120_trades.py check ./lab/native-898 ./lab/probes898 ./lab/merchants.json ./lab/merchants ./lab/probes120 ./lab/Data ./lab/BedrockBlockUpgradeSchema ./lab/BedrockItemUpgradeSchema
python -B tools/host_lab/check_120_trades.py live ./lab/run-2610 ./lab/probes120 ./lab/merchants-2610.json
```

工具逐项检查网络 ID、顺序、价格、使用次数和附加 NBT。旧版海龟鳞甲使用 `scute` 名称，石匠等职业的方块物品使用同一版创造栏对应的名称和完整状态。所有转换后的物品名必须能在该连接的注册表中找到。

### 重新生成 1.20 物品表

仅维护协议表时需要以下步骤。普通安装和编译都使用源码中已有的头文件。准备保留固定提交历史的 [CloudburstMC/Data](https://github.com/CloudburstMC/Data) 本地 Git 仓库，并按[物品生成器](../protocol_codegen/generate_120_items.py)里的 `PMMP` 清单，从 [pmmp/BedrockData](https://github.com/pmmp/BedrockData) 对应提交取得七份 `required_item_list.json`。按协议号命名，例如 `./lab/pmmp/589-required_item_list.json`。第一项输入沿用上文的八个物品文件。

```powershell
python -B tools/protocol_codegen/generate_120_items.py ./lab/items ./lab/Data ./lab/pmmp --check
python -B tools/protocol_codegen/generate_120_items.py ./lab/items ./lab/Data ./lab/pmmp --output ./lab/rebuilt-120
```

`--check` 只校验，`--output` 只写新目录。生成器用 BDS 和 Cloudburst 两侧的注册名与数字编号交叉核对，并从带类型的 NBT 生成组件包体。649 起保留与 PocketMine 编号是否一致的独立标记。只有 618 和 622 的物品、标记及组件包体完全相同时才能共用头文件。

### 核对方块与物品映射

另用保留固定提交历史的[方块升级规则](https://github.com/opencollab-incubator/BedrockBlockUpgradeSchema)和[物品升级规则](https://github.com/opencollab-incubator/BedrockItemUpgradeSchema)两个本地仓库核验方块及物品映射。最后一个目录需要同版本原生 BDS 的 `145-01.bin` 和 `162-01.bin`。每个 `--run` 对应一个宿主。

```powershell
python -B tools/protocol_codegen/generate_120_blocks.py ./lab/Data ./lab/BedrockBlockUpgradeSchema --check
python -B tools/protocol_codegen/generate_120_variants.py ./lab/Data ./lab/BedrockBlockUpgradeSchema ./lab/BedrockItemUpgradeSchema --check
python -B tools/host_lab/check_120_creative.py ./lab/Data ./lab/BedrockBlockUpgradeSchema ./lab/BedrockItemUpgradeSchema ./lab/creative.json --run ./lab/run-2610 ./lab/verified-2610.json ./lab/p944
```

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

适用于 `121132`、`2610`、`2620`。1.2 开发版前两个目标通过 `MSNNStartV2` 启动，`2620` 仍使用 `MSNNStartV1`。按[本机配置](../../docs/multi-backend.md#开启双入口)启用双入口。将下方命令的 `2620` 换成实际目标。使用本页原有的隔离平坦世界，保持 `transport=raknet` 和 `server-ip=127.0.0.1`。将 `server-udp-ports` 设为 `127.0.0.1:50820:50820`，`server-port=50820`，`server-portv6=50821`。允许名单只放一个正式测试账号。

```powershell
python -B tools/host_lab/run_world.py 2620 ./lab/server ./lab/probes ./lab/nn20-online --access online --transport dual
```

启动器核对同一 PID 的原生 UDP 和回环 TCP，并对照日志确认实际信令端口。分别启动旧版与 26.70，在同一进程内核对余额。使用 `stop` 正常退出。正式 DLL 拒绝离线探针模式。测试专用配套 DLL 只能在另行准备的本机离线世界使用，不随候选分发。

### V2 网卡与端口映射测试

下面的 Go 测试独立于 BDS。只在有权限使用的测试网络执行。它会短暂绑定一张私有 IPv4 网卡，还会访问 Minecraft 在线认证服务验证未受信身份被拒。按[构建说明](../../docs/build.md)准备 Windows x64 和 CGO，在仓库根目录的新 PowerShell 会话中执行。重复测试时可以复用编译好的程序。

```powershell
go -C tools/legacy_login test -c -mod=readonly -tags nethernet2620 -o ../../build/nn.test.exe .
if ($LASTEXITCODE) { throw "NetherNet test build" }
$env:MAGICSTAR_TEST_NN_INTERFACE = "1"
$env:MAGICSTAR_TEST_LIVE_AUTHORITY = "1"
& ./build/nn.test.exe "-test.v"
if ($LASTEXITCODE) { throw "NetherNet tests" }
```

检查 `TestNNLiveAuthority` 和 `TestNetherNetInterface` 是否实际运行。后者同时建立三条 WebRTC 数据通道，验证各自收到正确回应及 ICE 实际选中的地址和端口。两条连接只选择私网地址。第三条只选择映射地址，测试套接字在本机模拟相同 UDP 端口的静态转发，并拒绝私网直连。示例公网地址不会收到真实数据。该测试无法覆盖实际路由器、防火墙或异地玩家网络。

### 用正式客户端核对 V2 入口

适用于 1.21.132.3 和 26.10。选择独立测试世界，按[开发版指南](../../docs/development-1.2.md#在-1211323-或-2610-上开启跨设备-nethernet)使用完整候选包、`transport=raknet`、`online-mode=true`。记录 ZIP、加载组件和启动前配置的摘要。以下检查使用正式客户端，常规 `run_world.py` 仍只接受其限定的本机配置。

1. 指定一张私网网卡，开启允许名单，只加入测试账号。核对同一 BDS 进程拥有 RakNet UDP、信令 TCP 和 WebRTC UDP 三个端口。使用私网地址进服，确认 `NN… login bound`、`Player Spawned` 和 `client=2259` 出现在同一次连接中。
2. 在登录前、出生后、退出后、重连后和再次退出后分别请求 `GET /v1/join`。核对 `players` 依次为 0、1、0、1、0。查验每次退出后的 `retired`，并用 BDS 检查交易后、重连后、重新打开并关闭交易窗口后的物品数量。
3. 名单对照只在限制本机连接的独立世界进行。使用回环地址和 `MAGICSTAR_LOOPBACK_ONLY=isolated`，核实 `local lab admission enabled` 和 `loopback TCP=`。准备空的 `allowlist.json`，分别以 `allow-list=true`、`allow-list=false`、省略该键启动。第一组要求客户端明确提示未获邀请，登录绑定后释放连接，BDS 没有玩家出生。后两组要求同一正版账号正常出生、退出，人数回到 0。超时或未完成信任确认都不能算作名单拒绝。
4. 停服并恢复测试前的文件，核对摘要。公开记录只保留脱敏结果和摘要。账号、身份文件、日志、截图和抓包留在本机。同机私网地址的结果与跨设备、公网实测分开记录。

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

## 1.20 与 26.70 的混连回归

在下节的双入口隔离环境中使用 1.20 探针和 2259 探针。禁用外部访问，只允许测试进程连接。BDS 1.21.132.3、26.10 和 26.20 使用原生 RakNet 与回环测试版 `LegacyLogin.dll`。26.32 至 26.60 使用原生 NetherNet 与隔离版 `MagicStar.dll`，配套清单的版本后缀为 `-isolated-fixture`。不要把隔离组件装入正式服。

每个协议组运行 `pair589 pair 589 2259` 形式的命令，按实际协议同时替换两处 `589`。相邻两组之间等待至少 16 秒。同一轮可追加一次 `five soak 671 2259 310`，再执行 `stop`。保留停服时的插件目录并用原 ZIP 核对。

```powershell
python -B tools/host_lab/paired_120_report.py ./lab/MagicStar-LL-26.10.14-windows-x64.zip ./lab/run-2610 ./lab/2610/plugins/MagicStar ./lab/pairs-2610.json --readers ./lab/probes120 ./lab/nethernet
```

校验器核对每次游戏及重连的 BDS 进程、时间、端口、协议和传输，要求两人交易请求有重叠、余额分离、合成及交易物品在反向重连后持久化。输出仅覆盖本轮实际执行的组。探针用替代组件，不能用作完整开发包的正版登录证明。

无论是否指定读取器，交易或重连结束前的传输错误、服务端断开包和缺少出生记录都会导致校验失败。RakNet 探针主动退出时，异步读取可能报告 `use of closed network connection`。只有该提示出现在 `finished` 或 `return_done` 之后才视为正常关闭。

`--readers` 后按顺序指定这次使用的 RakNet 和 NetherNet 探针目录。只传入自己构建的可信程序。26.32 至 26.60 的第一个目录应改为 `./lab/dual120`。工具核对程序摘要和握手版本，重读每次交易和反向重连中两端留存的下行包体。省略 `--readers` 时，报告不含 `wire` 逐次解码记录。五分钟同服测试单独统计。

### 1.21.90 与原生 1.21.93 同服

为 `12193` 新建独立的 RakNet 隔离世界。使用原 ZIP 内的 `MagicStar.dll` 和清单，保留服务端的原生 819 登录路径。运行 `pair818 pair 818 819`，等重连结束并等待至少 16 秒后执行 `five soak 818 819 310`，最后执行 `stop`。检查两个探针是否都连到同一个 RakNet 端口，且只有 818 进入转换路径。

也可先把已验证的 671 探针及其摘要清单放入同一探针目录，执行 `boundary return 671`。工具要求 671 只发送网络设置请求，随即收到状态码 1 的 PlayStatus，不能将连接超时或其他拒绝原因计为版本检查通过。

```powershell
python -B tools/host_lab/paired_120_report.py ./lab/MagicStar-LL-1.4.4-windows-x64.zip ./lab/run-818-819 ./lab/12193/plugins/MagicStar ./lab/pairs-818-819.json --readers ./lab/probes819
```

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

开发版可在两条回放命令末尾都追加 `--1.20`，单独运行 589 至 671 的八组输入，输出到新目录。使用同一场景的原生包作为对照。#30 交互目标和 #147 的物品栈编号随会话变化，在测试副本中按实体和物品对应关系统一编号，并保留原始包与更改记录。#47 采用该客户端的实际关窗格式。#144 缺少新版镜头和碰撞字段，按动作语义验证，不能计为逐字节相同。

例如，`first` 这轮使用同一农民交易场景。准备工具会先核对探针的输入包摘要，再检查 #30 和 #147 除动态编号外的字段与 685 对照一致。它只取四种上行包，在新目录写入原始和回放摘要。对照输入目录应有 685 和七个宿主的原版样本。

```powershell
python -B tools/host_lab/prepare_120_replay.py ./lab/run-2660 first ./lab/input ./lab/input-120
./build/windows/x64/release/magicstar_backend_replay.exe 2225 ./lab/p2225 ./lab/input-120 ./lab/start-game.definitions ./lab/replay-120/2225 --1.20
python -B tools/host_lab/decode_replay.py ./lab/replay-120 ./lab/probes120 ./lab/readers-120.json --hosts 2225 --1.20
```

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
