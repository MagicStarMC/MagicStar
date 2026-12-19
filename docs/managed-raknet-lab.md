# 2225 双入口隔离实验

> 0.3.2 的托管 RakNet 已取消客户端私网限制。非回环绑定日志为 `ipv4_bound`。本地实验仍固定使用回环地址，历史版本的绑定限制见下文。公网真实链路与本地地址模拟分开记录。

> 0.3.1 正式版的安装和启用见[使用说明](../README.md#开启双入口)，构建见[正式包构建](build.md)。下文按实验阶段保留历史记录。用户已确认 2193 与 2259 同服、双向留服重连、举盾受击及放盾、连续在线 30 分钟通过。正式包在隔离服另行验证了 23 种 RakNet 首包、NetherNet 加入信息和正常停服，未用该包复跑双人登录。

## 当前目标与验收边界

在同一台原生 2225 隔离服上保留 NetherNet 主入口，让本机 RakNet 连接交给
BDS 原生认证和加密。先分别通过两个入口完成正版登录、进世界、退出和重连，
再核实副入口绑定失败时 NetherNet 仍能进服。本机一次最多运行一个 Minecraft，
依次进服不能证明两人同时在线。双人同服验收需两个不同的获授权账号，
双端画面互见还需另一台设备。

2026-12-15 在 1.26.60.6 / LL 26.60.9 实测了以下阶段。

- 主入口成功登录信令服务，RakNet 客户端连续两次收到 BDS 的 2225
  `NetworkSettings`。两次连接代次为 2、3，各自只产生一次 ingress close，
  均观察到 `peer_retired`，停服时 ingress 数量为 0，进程退出码为 0。
- 预先占用 UDP 19132 后，副入口报告 `secondary_start` 失败，原生服仍正常
  响应 `list` 并以 0 退出。此项没有验证 NetherNet 玩家在冲突期间能进服。
- 这轮首包测试未发送 Login。

2026-12-16 实验版 lab.3 在同一 BDS 进程中按 2193、2225、2193、2225
顺序完成四次 RakNet 首包协商。四次均收到合法的 NetworkSettings，原生入站
记录的协议与请求一致，每代各关闭一次并回收，停服时连接数为零，退出码为零。
26.70.3 零售客户端此前尝试连接 lab.2 时出现系统网络权限提示和多人连接失败，
未观察到对应登录，原因尚未确定。

2026-12-16 04:41 用 lab.3 复测主入口发现。预先占用本机 UDP 19132 后，
副入口报告 `secondary_start`，此时对同端口 TCP 执行 `GET /v1/join` 得到
HTTP 200 和服务器信息 JSON。释放端口并重启后，在 2225 RakNet 首包协商
前后各请求一次，均得到 HTTP 200 和同样的字段。两次停服退出码均为 0。
这些检查覆盖主入口发现，不涉及 NetherNet 加入、玩家身份验证或世界加载。

2026-12-16 06:48–06:49，lab.3 开启 online-mode 和允许名单，26.70.3 零售客户端
通过 NetherNet 登录两次（2259，transport=3，sequence 1、3）。两次均看到平坦世界，
BDS 记录 Player Spawned，保存退出后各有一次 Player disconnected 和 ingress close。
首次在线时，2193 RakNet 探针（sequence 2）完成 NetworkSettings 并回收，没有发送
Login。此项只证明两条传输可同时收发，不能计为两名玩家同时出生。

06:53–06:55，关闭 26.70.3 后，用 26.50.4 零售客户端连接同一进程、同一世界的
127.0.0.1:19132。两次 RakNet 登录（2193，transport=0，sequence 4、6）均完成
资源协商、出生和保存退出，均看到世界和生物。每次退出后各出现一次 ingress close、
peer_draining 和 peer_retired。重连在客户端等待约一分钟，期间 sequence 5 是独立
首包探针。真实连接从 bind 到出生分别约 2.32 秒和 1.22 秒。第二次在线期间，
NetherNet 发现请求仍返回 HTTP 200。停服时 ingress count=0，进程退出码 0。

四次真实登录均有 native_forward 到 2225，使用原生认证与加密路径。未单独观测
加密启用状态，也未做双人互见、踢出、超时或端口冲突下的真实登录测试。
隔离环境启动时报告缺少 LL 语言目录、分析器配置和 CrashLogger 守护进程。

仅用于 BDS 1.26.60.6、LeviLamina 26.60.9、Windows x64 的独立副本。使用新世界、
两名获授权的正版玩家和允许名单。不要覆盖现有服务器配置。
lab.5 的两个 RakNet 槽共享一个监听器，独立处理写队列、断线和回收。默认绑定
127.0.0.1。要让另一台设备加入，可仅为隔离服子进程指定 `MAGICSTAR_RAKNET_IPV4`，
值填本机网卡实际拥有的 RFC 1918 地址。拒绝通配地址、公网地址和主机名，
绑定失败时保持主入口不变。两端使用同一局域网地址。不要将实验端口映射到公网。
原生 2225 始终可用，启动时额外接收已就绪的 1.21 和 26.00–26.50 协议。
发现响应在 2193 就绪时公布 2193，否则公布 2225。发现信息只有一个版本字段，
各零售客户端能否忽略版本差异并连接，需在客户端上分别验证。
2259 仅走 BDS 的 NetherNet 主入口。确认 WebRTC 数据端口不占用 `server-port` 对应的 UDP 端口。

## 构建

从工作树根目录运行，使用一个不存在的输出目录。回环检查使用本机临时 TCP 和 UDP 端口。

```powershell
$transport = Join-Path (Get-Location) "build/msrak-2225"
python -B tools/check_managed_raknet.py --output $transport
if ($LASTEXITCODE) { throw "RakNet 检查失败" }
xmake f -P . -p windows -a x64 -m release --mixed_native_lanes=y "--managed_raknet_lab=$transport"
if ($LASTEXITCODE) { throw "xmake 配置失败" }
xmake build -P . -j 3 MagicStar
if ($LASTEXITCODE) { throw "MagicStar 构建失败" }
```

以下命令只在本地生成和核对隔离测试包，不安装或发布。需要 Go 和 LLVM 的
`llvm-readobj`。请为每轮检查指定新的文件名，已有文件不会被替换。

```powershell
$zip = Join-Path (Get-Location) "build/MagicStar-mixed-lab.zip"
$dll = Join-Path $transport "msrak.dll"
python -B tools/stage_mixed_lab.py $zip --transport $dll
if ($LASTEXITCODE) { throw "双入口打包失败" }
python -B tools/stage_mixed_lab.py $zip --transport $dll --verify
```

构建脚本在临时副本中测试固定版本的 go-raknet。握手尚未完成时，如果首个
`OpenConnectionReply2` 丢失，只有同一端点、相同 GUID、相同协商 MTU 和
有效 cookie 的重试能再次得到回复。旧连接仍在时，离线探测不会延长其存活时间。
每条连接的已组装收包队列最多容纳 4096 帧、16 MiB。任一上限耗尽时只断开
积压的连接，避免共用的 UDP 监听线程等待它，也不会因此封禁同一 IP 的其他玩家。
这些限制与写入队列分别计算。测试用同一 IP 下的两个端点检查隔离，并用回环拨号
验证丢掉首次回复后仍能双向传输。

`tools/check_managed_raknet.py` 和 `tools/check_raknet_rejoin.py` 先用 `go test -c`
编译，再从同一个固定路径 `build/local-probes/raknet/MagicStarRakNetCheck.exe` 运行。
临时目录只存放编译输出。脚本会锁定该路径直到检查退出，另一轮检查须等当前进程结束
再启动。编译失败或未产生新程序时不会运行旧程序。Windows 在首次使用此路径或工作树
迁移后仍可能询问网络权限。脚本不修改防火墙规则。

上述测试及 DLL 回环测试通过后，构建脚本将原始 C 头文件和 DLL 的组合摘要写入生成的头文件。
插件编译时会嵌入该摘要。打包时复核摘要、实验版本、传输接口导出表和两个 DLL 的架构，
再把包内文件与构建产物逐一核对。该检查用于发现混用的构建，不代表发行签名。
`--offline` 保留内存检查，跳过所有套接字测试，不生成可用于打包的摘要。
压缩包只包含两个 DLL、模组清单、许可证和第三方声明。配置、日志、截图和调试文件均不在包内。

实验版本为 `0.3.1-exp.raknet-lab.7`，监听接口为 `MSListenIPv4`。本轮 MagicStar.dll 依赖
msrak.dll 新增的 `MSClaimExcept` 导出。停服后将同一轮生成的两个 DLL 和 manifest.json 一起放入
隔离模组目录，不能仅凭版本号复用旧 DLL。常规构建不指定 managed_raknet_lab，
也无需加载 Go DLL。既有实验构建目录可用 `--managed_raknet_lab=` 清空路径。

同一客户端 GUID 快速重连时，如果旧连接已取消而原生槽位还在回收，新连接会保留首包，
等待旧槽位释放。旧连接仍在线时拒绝重复 GUID。新连接有 5 秒发送有效首包，
首包通过检查后单独给原生接管留 6 秒。后续数据不能延长接管期限。原生侧确认
旧路由已经消失时，在同一次网络事件中再尝试接管一次，不重复处理留服者的发送队列。

收到有效的 RequestNetworkSettings 后，若 60 秒内没有第二个 Bedrock 批次，Go 端按
连接代次关闭该连接。RakNet 保活不延长期限。收到第二批后不再使用这个计时器，
后续登录校验、加密和游戏超时仍由 BDS 处理。计时器不读取登录内容。

## 启用条件

在隔离服的 server.properties 中各保留一行以下配置，关闭局域网发现，限制玩家数为 2。

```properties
online-mode=true
allow-list=true
transport=nethernet
server-port=19132
enable-lan-visibility=false
max-players=2
```

RakNet 启动时读取同一份 `server-port`，公告使用实际绑定的端口号。可换成 1 至 65535
之间的十进制整数。空值、重复项、前导零、空格和超范围的值会阻止副入口启动。
不从 `server-portv6` 读取 IPv4 端口。变更后重启隔离服。

2026-12-18 在本机临时端口 54906 验证了同一 BDS 进程的 TCP 和 UDP 监听。
服务器列表返回对应端口。RakNet 通过同一 GUID 的 46 次重连协商，期间 NetherNet
拒绝无身份请求并返回 37。停服后还原配置。该轮未发送 Login。

隔离模组的 config/config.json 使用以下设置，先关闭跨版本转换。

```json
{"dualTransport":{"enabled":true},"compatibility":{"1.21":false,"1.26":false}}
```

全协议实验需使用匹配的方块注册表和启动资源，并把上面的配置换为

```json
{"dualTransport":{"enabled":true},"compatibility":{"1.21":true,"1.26":true,"disabledProtocols":[]}}
```

确认日志出现 `p2193_login stage=ready`、`p2259_bootstrap stage=ready` 和
`loopback_bound port=19132 advertised=2193`。2193 首包检查在下方命令末尾加
`-probe-protocol=2193`。客户端登录及加密仍由 BDS 处理。

lab.7 还需要 `MAGICSTAR_MANAGED_RAKNET=isolated`。0.3.1 只需配置文件显式启用并满足上述认证与端口条件。
如需同刻采样，只给隔离服子进程设置 `MAGICSTAR_MIXED_PLAYER_OBSERVATION=isolated`。
lab.6 在开启同刻采样时还会在 StartGame 分发前读取当前连接的
`EncryptedNetworkPeer::isEncrypted()`。日志 `world_encryption` 只包含连接代次、
协议、传输和 Bedrock 应用层状态。校验器按加入顺序报告观测值，缺失为
`unobserved`。同服采样通过不代表加密通过，该标志也不能证明 NetherNet 的 DTLS 状态。
验收两个正版连接时，给 `tools/check_mixed_session.py` 的 `--dual-transport`
或 `--same-transport` 加上 `--require-bedrock-encryption`。两名玩家各自的
原生连接建立后、出生前都必须有且只有一条对应代次的 `bedrock=active`。
停服使用原生 stop 并等待进程退出，禁止热卸载 Go DLL。回退时从隔离副本移除实验模组。

## 首包回环检查

仅在确认隔离服已打印 `loopback_bound`、没有其他玩家占用 RakNet 槽位时执行。
从工作树根目录运行以下命令。非默认端口时，Go 检查在 `-args` 后加
`-probe-port=端口号`，`tools/check_raknet_rejoin.py` 加 `--port 端口号`。
第一条检查默认只连接本机 UDP 19132，发送一次 2225
`RequestNetworkSettings`，收到响应或超时即断开，不发送 Login。

```powershell
go -C tools/managed_raknet test -count=1 -timeout=20s -v -run '^TestLabSettings$' . -args -probe-lab
go -C tools/managed_raknet test -count=1 -timeout=15m -v -run '^TestLabPairs$' . -args -probe-lab -probe-pairs
```

第二条命令要求回环入口日志包含 `protocols=23 slots=2`。它按加入顺序遍历
23 × 23 组 RakNet 首包，保留第一条连接直到第二条收到响应，不发送 Login。
检查器要求响应是单个未压缩的主客户端 `NetworkSettings`，并校验包头、长度、
压缩算法和节流开关。等到 `peer_retired` 再重试。构建脚本的 DLL 回环测试
使用合成响应，不能代替此步骤。真实响应也只证明协商首包往返。

独立运行整组测试，将第二条命令的详细输出保存为 UTF-8。正常停服后执行
`python -B tools/check_mixed_pairs.py server.log probe.log`，交叉核对双方记录。
每组需按顺序观察到两个连接各自的首次原生读取、协议绑定和首次 RakNet 回写。
两次回写前，组内任一槽位开始关闭都会使该组失败。已关闭连接的槽位允许在下一组
协商期间回收，回收前不可复用。网络层代次和入站连接序号分别检查，不假定二者相等。
该轮不要混入其他客户端。另有 C++ 路由测试覆盖 25 × 25 组接收者，
包括原生 2225 的两种入口，检查同服连接的独立选择、关闭与换代。
该测试不执行 BDS 登录和游戏包转换。

2026-12-18 在启用正版验证和允许名单的隔离服上复跑，529 组均通过。
服务端的 1058 次接入、首次读取、首次回写、关闭和槽位回收逐一匹配。
随后用开启持盾观测的构建另起进程，同一 GUID 的 46 次重连协商通过。
并发的 NetherNet 无身份请求被拒绝，错误码为 37。两次测试均未发送 Login，
停服前人数为 0/2，两个进程均正常退出。持盾观测还需要真实玩家触发。

另起一轮空服，运行 `python -B tools/check_raknet_rejoin.py`。第一条 2225 连接保持在线，
第二条连接使用自己的同一随机 GUID，依次协商 23 个协议并重复两轮。每次等到本地关闭便发起
下一次连接。第二轮还复用上一次的本地 UDP 端口，在客户端丢掉每次握手收到的首个
`OpenConnectionReply2`，确认重试后仍收到设置。检查服务端第一条连接最后回收，
两槽共接入、关闭和回收各 47 次。
测试仅在临时依赖副本中复用拨号标识，不修改共享缓存或服务端 DLL，也不发送 Login。

保存上述探针输出，再于停服后交叉检查。2026-12-18 的隔离服实测中，2225 首条
连接最后关闭，第二条连接完成 46 次协商，包括第二轮的 23 次同端口丢包重试。
47 个传输代次均有首读和首写，47 个
入站序号均关闭，槽位全部回收。检查器允许原生关闭记录与对应的排空记录顺序互换，
但不允许留服槽位提前排空。日志没有跨层身份字段，不能推断账号或证明进世界。

```powershell
python -B tools/check_raknet_rejoin_log.py server.log rejoin-probes.log --require-retries
```

2026-12-18 改用固定路径之后再次执行上述检查。运行时进程路径确认为
`build/local-probes/raknet/MagicStarRakNetCheck.exe`。在隔离服上核对了 46 次协商、
23 次同端口丢包重试和 47 次完整回收。停服前为 0/2，服务端退出码为 0。

另起一轮空服检查未继续登录的连接回收。先让 685 停在网络设置阶段，45 秒后接入
2225。等待 685 超时后用 686 复用槽位，核对 2225 在此期间仍在线。

```powershell
go -C tools/managed_raknet test -count=1 -timeout=95s -v -run '^TestLabSettingsTimeout$' . -args -probe-lab -probe-idle
```

单账号重连测试单独开服，确认 `protocols=23 slots=2`。每个客户端首次出生后，
保持玩家在线，执行一次以下命令。子测试逐个退出，每次只占用一个额外槽位。

```powershell
go -C tools/managed_raknet test -count=1 -timeout=3m -v -run '^TestLabCoexistence$' . -args -probe-lab
```

## 隔离服记录（2026-12-16）

在 BDS 1.26.60.6、LL 26.60.9 上，lab.4 完成 529 组有序双连接首包协商。
服务端记录了 1,058 次绑定、关闭和槽位回收，没有 cleanup_pending。
lab.5 使用同一世界和在线认证，1.21.131（898）两次出生、保存退出并回收槽位。
两次在线期间分别由第二个槽位完成 685 和 898 协商，探针均未登录。
重连时客户端等待约一分钟，服务端收到请求后成功出生。尚无双玩家互见证据。

lab.5 调整 2193 出生状态提交后，26.50.4 首次进世界、保存退出并回收槽位，
重连再次记录原生登录转交与出生。约 24 分钟后隔离服按定时器正常退出，
停服时记录仍有一条连接。该次停服不计入第二次主动离开。

lab.6 在 26.50.4 的 StartGame 分发前记录到 `bedrock=active`，随后原生服
记录玩家出生。此时第二个槽位依次完成全部 23 个协议的首包测试，各回收一次。
第一位玩家仍在世界中，客户端可见地形和动物，保存退出后第一个槽位正常回收。
同一客户端重连后使用新代次 25，依次记录原生登录转发、`bedrock=active`、
玩家出生。再次保存退出后出现玩家断开和槽位 0 回收，客户端返回服务器列表。

关闭 26.50.4 后，26.70.3 通过 NetherNet 加入同一个 BDS 和世界。代次 26
和 50 都记录了原生转发、`bedrock=active`、出生、断开和关闭。首次出生后，
RakNet 槽位 0 依次完成 23 个协议的 NetworkSettings 收发并回收，客户端仍可见
地形和动物。第二次保存退出后正常停服，剩余连接为零。全程只有一个正版账号。

用 `python -B tools/check_mixed_reconnect.py <完整停服日志>` 复核这套固定流程。
先 RakNet 再 NetherNet，各两次进出，分别在首次出生后逐一运行全套 RakNet
首包测试，等待每次回收。脚本核对身份连续性、加密观测、出生、关闭及重连，
只统计与在线玩家重叠的探测绑定。收包成功需另查探测端输出。此流程无法验证
两个已认证玩家同时在线或相互可见。

单独测试 RakNet 时，按客户端使用顺序指定 `--raknet-only` 后的协议号。
每个版本均需完成首次进服、23 个首包探测、退出、重连和再次退出。
在 `--probes` 后依次传入每轮 TestLabCoexistence 的独立详细日志，可核对
响应顺序和子测试结果。没提供日志时报告 `probe_replies_checked=false`。
lab.6 分别在两次独立开服中验证了 26.40.5 和 26.30.5，各两个代次均观测到
应用层加密、原生出生、退出和回收，两个探测日志各有 23 个响应。26.30.5
省略了 351 号通知，仍可见地形、动物和降雨。两轮分别用下列命令复核。

```powershell
python -B tools/check_mixed_reconnect.py server-2168.log --raknet-only 2168 --probes 2168-probes.log
python -B tools/check_mixed_reconnect.py server-1001.log --raknet-only 1001 --probes 1001-probes.log
```

2026-12-17 在 lab.7 上单独复测 26.70.3。通过已保存的 19132 地址直连，
NetherNet 代次 1、25 均完成原生登录、加密、出生与主动退出，重连后可见
此前选中的下界合金剑，地形加载完成后可切回砖墙。首次在线期间 23 个
RakNet 协议均收到 NetworkSettings，未发送 Login。两条 RakNet 槽位均可供
探测使用，前一条连接关闭后允许另一槽位先绑定，原槽位必须回收后才能复用。
最后一条探测回收后玩家才退出，正常停服时剩余连接为零。
本轮通过局域网卡片加入曾报 Door，未见对应登录，结论限于保存地址直连。

```powershell
python -B tools/check_mixed_reconnect.py server-2259.log --nethernet-only 2259 --probes 2259-probes.log
```

随后在独立的 lab.7 进程中验证了 26.21（975，RakNet）。同一账号仍选中
26.70.3 退出前使用的砖墙。换成箱子后保存退出，重连可见箱子、马和牛，
再切到不死图腾并退出。代次 1、25 均记录到加密、出生、断开和槽位回收。
首次在线时另一个槽位完成全部 23 个首包探测，停服后剩余连接为零。

26.3（924，RakNet）在第三个 lab.7 进程中进入同一世界，首次手持不死图腾。
换成铁砧后保存退出，再次进服时铁砧仍在手中，马和地形可见，切回砖墙后
主动退出。代次 1、25 的加密、出生、断开和回收均通过核对，首次在线期间
另一个槽位也完成了 23 个首包探测。以上三轮共用世界存档，均为单账号验证。

```powershell
python -B tools/check_mixed_reconnect.py server-975.log --raknet-only 975 --probes 975-probes.log
python -B tools/check_mixed_reconnect.py server-924.log --raknet-only 924 --probes 924-probes.log
```

### 1.21.93 持盾重连

2026-12-17，Windows 1.21.93（819）通过局域网卡片进入隔离服。举盾后出现断线，
不运行其他探测时也能复现持盾存档在登录后、出生前断开。原生关闭原因 66 不能
单独说明原因。诊断构建在断开前记录了包 50 的 `slot_inventory_unnamed` 和
`egress_rejected`，即 BDS 省略了玩家背包单槽更新中的容器名。

现在，玩家背包窗口 0 在没有存储物品时采用背包快照的未限定容器名。物品仍按
当前连接的注册表转换，保留槽号、堆栈 ID 和盾牌格挡计时。
原存档未经编辑。修复后合并构建的代次 1、25 都完成原生登录、加密、出生和保存退出，
重连后第七格仍选中盾牌。首次在线期间另外一个槽位完成 23 个首包往返并全部回收。
停服退出码 0。短按潜行和切换物品后保持在线，持续举盾受击仍待单独验证。

后续检查发现，[副手窗口为 119，护甲窗口为 120](https://github.com/Sandertv/gophertunnel/blob/v1.53.0/minecraft/protocol/inventory.go#L14-L19)。
对要求容器名的旧端，玩家背包窗口 0 和副手窗口 119 第 0 格的无名单槽更新，
在没有存储物品或显式携带规范空物品时采用未限定容器名。空物品要求编号、数量、元数据、
方块编号全为零，无堆栈编号和额外数据。非空存储不走该回退。坐骑另须匹配已打开的装备槽。
显式容器名按原规则转换。685 至 712 原有的容器字段处理保持不变。

隔离构建开启背包观测后，`inventory_empty_storage_converted` 和
`offhand_empty_storage_converted` 分别标记这两个窗口显式空存储的无名更新。
`offhand_unnamed_converted` 对应未带存储字段的副手更新，
`shield_block_sound_converted` 对应格挡音效。这些记录按调用点和包号限频，
不记录包体，不能代替客户端接收确认。早期断线记录没有证明故障包带有显式空存储。

2026-12-18 的隔离构建用原生 2225 库存包工厂分别生成背包第七格和副手第零格的清空更新。
每格各试一次省略存储、显式空存储。四份包体均由 BDS 完整读回并逐字节重写，
每个窗口的两种形式均投影成相同的六字节 819 包。该测试不操作玩家存档。
同一构建的 46 次 RakNet 重连协商通过，47 个连接全部回收。无身份的 NetherNet
请求返回 37。隔离服以 0 退出，未发送玩家 Login。

2026-12-18，Windows 1.21.93 在独立的生存测试世界中由 BDS 装备副手盾牌。
短按潜行并移动，切到简单难度后在玩家正面生成一只僵尸，15 秒后恢复和平。
客户端看到僵尸近身，仍能打开背包。保存退出再进世界后仍能看到左手盾牌。
两次出生都启用了加密，首次在线期间的 23 个协议探测均有回复，最终人数回到 0/2。
这轮未记录上述两个观测点，无法确认长按潜行、成功格挡或无名副手更新实际发生。
近身期间记录到 322 号预测同步请求被丢弃，没有引起断线。

```powershell
python -B tools/check_mixed_reconnect.py server-819.log --raknet-only 819 --probes 819-probes.log
```

### 从 1.21.93 换到 26.70.3 的副手盾验证

2026-12-18，在保留正版验证和允许名单的同一个 BDS 进程内，同一账号先使用
1.21.93（819，RakNet），再使用 26.70.3（2259，NetherNet）。全机同时只有一个游戏客户端。
每个版本首次出生时，另开 RakNet 连接逐一完成 23 次网络设置探测。两轮均核对了响应。

- 1.21.93 把快捷栏第七格的盾牌移到副手，主手选择下界合金剑。保存退出并完整重启游戏，
  再次进世界后仍是左手盾、右手剑，第七格为空。切换背包界面期间出现 307 号请求被丢弃的记录。
- 26.70.3 第一次连接已保存地址时出现 `InitialConnection-95`，没有对应的游戏登录。
  同一服务进程上重试成功。进世界时副手盾和主手剑仍在，背包第一排第四格有 64 个脚手架。
  把盾牌放回第七格并选中，保存退出，重连后第七格仍选中且主手持盾。
- 四次出生的连接代次为 1、25、26、50，均记录了 `bedrock=active`。最后一次退出后
  人数为 0/2，隔离服退出码为 0。该流程未覆盖两名玩家同时在线或持续格挡受击。

```powershell
python -B tools/check_mixed_reconnect.py server.log --probes probes-819.log probes-2259.log
```

### 持盾受击的额外检查

可在启动混合隔离服前设置 `MAGICSTAR_SHIELD_OBSERVATION=isolated`。默认关闭。
仅在连接对象、协议、已认证会话和当前世界玩家相符时记录格挡状态。
每次举盾、格挡或挡下一击期间按游戏刻采样，空闲时每 20 刻采样一次，
每个进程至多输出 12000 条。观测仅记录连接代次、协议、传输、游戏刻和状态位。

首次出生后，用同一只手持续持盾格挡至少 20 个连续游戏刻。期间挡下一击，
受击后继续格挡至少一刻。放下盾牌后等到出现空闲采样再退出，完成正常重连。
使用原有首包探测流程，并在单账号检查命令上追加 `--require-shield-hit`。
检查器要求每个版本的首次连接独立满足上述条件，不跨连接或缺失的游戏刻累计。
该项核对 BDS 的持盾与格挡标志，不推断伤害数值或旁观者画面。

### 26.70.3 生存世界重连

2026-12-18，合入连接标识冲突修复后，在保留 1.21.93 副手盾的同一份生存存档上
启动新的隔离进程。26.70.3 首次从局域网卡片进入时显示 `Door / InitialConnection-100`，
服务端没有对应的连接绑定或登录记录。此结果不足以定位失败原因。

从“我的服务器”选择保存的 `127.0.0.1:19132` 后，26.70.3 通过 NetherNet 进世界，
短按潜行并移动，保存退出，再从同一地址重连。两次进世界都能看到副手盾。
两次连接代次为 1、25，均有原生登录转交、`bedrock=active`、出生及正常关闭。
首次在线期间 23 个 RakNet 网络设置探测全部完成，未发送 Login。每次退出后均确认
在线人数为 0/2，服务端退出码为 0。本次只验证单个正版账号。

```powershell
python -B tools/check_mixed_reconnect.py server.log --nethernet-only 2259 --probes probes-2259.log
```

2026-12-18 在同一个 26.60.6 隔离服进程再次验证 26.70.3。首次进世界时副手持盾，
从背包把盾放到已选中的第一格，服务端记录从副手变为主手。保存退出再登录后，
客户端和服务端都显示主手持盾。通过背包换回副手后再次正常退出。连接代次 1、25
均有 `bedrock=active` 和出生记录，两次离开后人数均为 0/2，停服退出码为 0。
首轮期间 23 个 RakNet 首包应答均与日志匹配。没有采到连续格挡或挡下一击。
两次在世界中按 F 均未观察到手位变化，背包操作通过不能作为快捷键通过的依据。

同日另两次从保存的地址加入失败。17:25:25 时 898 玩家已在线，18:13:34 时隔离服为空。
两次客户端均显示 `NetherNet:2259 / InitialConnection-95`，服务端均未记录对应的
2259 连接绑定或登录。空服测试中，本机 `/v1/join` 返回 HTTP 200，界面出现过
“信任并加入”，未确认是否完成点击。HTTP 响应只能证明能读取加入信息。现有记录不足以
判定失败原因，也不能据此计为 2259 与 898 的同服验证。

### 切换维度的离线对照

2026-12-18，使用 24 个协议的 Go 编解码器，分别组合三个原版维度、两种重生状态，
以及无编号、编号 0、37 和 4294967295。每个协议各 24 个切换维度包，共 576 个。
以 2225 的输出为基准，685、686 通过旧版转换去掉整个可选编号字段，其他协议保留。
712 起的 22 个协议另写入加载开始和结束，1,056 个确认包均通过共同的控制包解析器
和 2193 的加载状态检查。此项没有执行账号登录或双人传送。

同日将 `33fad8c` 的 lab.7 构建放入隔离服。开启在线认证和允许名单时，NetherNet
加入信息返回预期的测试服名，同端口的 23 个 RakNet 首包探测全部收到响应。
探测没有发送 Login，前后人数均为 0/2，停服时剩余连接为零，进程退出码为 0。

### 26.70 副手快捷键

开启 `MAGICSTAR_SHIELD_OBSERVATION=isolated` 后，2259 输入包 144 整包转换成功且
重新核对已认证连接代次后，才记录被移除的 `SwapOffhand`。每个进程最多 32 条。
`item_interaction` 和 `stack_request` 只描述同帧是否还携带物品交互或物品栈请求，
不记录包体和账号。标志 65 在 2225 中表示 `InternalUpdate`，不能原位转发。

2026-12-18 使用加入观测的构建复测，26.70.3 首次出生和重连后各按一次 F，
代次 1、25 各记录一次 `swap_offhand`，两次的两个物品标志均为 `false`。
服务端仍采到副手盾，客户端也未换手。两次均为加密连接，正常退出，
并发首包探测 23 项通过。这一轮只开启了输入观测。

在双入口实验构建中，额外设置 `MAGICSTAR_OFFHAND_SWAP_TRIAL=isolated` 后，
只尝试处理 2259 独立换手输入。要求玩家已通过认证并出生，非旁观，主副手一边是
单个带服务端物品栈编号的盾牌，另一边为空。按键时记录玩家、快捷栏槽、盾牌所在手
和栈编号。先交付移动包，下次原生收包时最多取一次请求，超过一个服务端刻就丢弃。
交付事务前重新核对上述状态、连接代次和线程。普通移动以及带物品操作的输入不能触发换手。

实验使用 BDS 的普通背包事务，原生读回后逐项检查两个容器、槽位和物品描述。
不直接写背包，也不借用客户端的物品栈请求编号。日志 `offhand_trial` 中的
`submitted` 仅表示事务进入原生收包路径。判断换手还需对照服务端 `shield_state`
与客户端手位，重连后再检查物品。默认构建不包含这条实验路径。

启用实验后，先用独立的临时盾牌对两个方向执行原生写包和读回。确认出现
`offhand_preflight take=verified put=verified` 才能处理玩家输入。自检产生的包不会发送。
两处非空物品描述都要显式携带同一个栈编号。省略时，两个方向读回的编号都不匹配。

2026-12-18 的首次成功提交中，客户端选中第五格，按 F 后 BDS 连续 38 次采到
主手盾、副手空，保存退出并重连后第五格确有盾牌。再次按 F 后连续 42 次采到
副手盾、主手空。两次各一笔事务。此时客户端只即时更新了副手，快捷栏仍保留旧画面。
后续实现会在提交后的下一个游戏刻重新核对原连接和玩家，再请求 BDS 发送一次
当前背包，不切换选中槽位。该刷新不依赖服务端接受事务，拒绝时也以服务端状态为准。

加入刷新后，26.70.3 零售客户端在同一个隔离服进程上通过 NetherNet 复测。
第一次进入时第五格为空，按 F 后该格立即显示盾牌，角色只在主手持盾。
保存退出并重新进入，盾牌仍在第五格。再按 F，第五格立即清空，角色只在副手持盾，
打开背包也只看到副手一面盾。BDS 两次分别记录一条输入和一笔提交，随后分别有
39 次主手盾、30 次副手盾采样。代次 1 和 25 都启用了原生加密，保存退出后人数
分别回到 0/2，停服退出码为 0。首轮 23 个 RakNet 网络设置探测均有应答。
本次仅验证单个盾牌和空手间的交换，未验证持续格挡受击或另一名玩家所见的手位。

可用下面的命令复核**服务端**换手记录。启动前同时开启换手实验和持盾观测。
首次出生时让副手持盾、主手为空，等到空闲采样再按一次 F。首次在线期间完成
23 个 RakNet 设置探测。保持选中同一格，等至少两次换手后的空闲采样再退出。
重连后先确认主手盾，等到空闲采样再按一次 F，等两次副手盾空闲采样后退出并正常停服。

```powershell
python -B tools/check_mixed_reconnect.py server.log --nethernet-only 2259 --probes probes.log --require-offhand-roundtrip
```

`server_shield_roundtrip` 为真仅说明 BDS 在两次已加密的连接中各处理一笔换手，
且两次的手位采样相符。上面快捷栏画面滞后的旧构建也能通过这项服务端检查。
另行核对客户端手位和背包。格挡受击仍用 `--require-shield-hit`。

2026-12-18 重新构建后在同一隔离服进程复测，保留在线认证、允许名单与加密。
26.70.3 首次进世界时副手持盾，按 F 后盾进入第五格。首次保存退出后，
一次重连在客户端提示 Microsoft 身份验证失败（Guardian），服务端日志未出现对应的
新连接绑定。用同一入口重试后出生成功，盾仍在已选中的第五格。再次按 F 后第五格
清空，盾回到副手。两次出生的 NetherNet 连接代次为 1、25，均记录了加密生效。
首次在线期间有 23 次 RakNet 设置应答。两次保存退出后人数均为 0/2，隔离服正常停止。
换手检查通过。未观察到持续格挡或挡下一击，本次只有一名登录玩家。

### 26.70 配方目录与解锁

2259 的 CraftingData（52）按配方整体过滤无法表示的方块产物。UnlockedRecipes（199）
只保留该连接已发送目录中的名称，操作码和空列表仍保留。目录的清空标志决定替换或追加。
若解锁早于首个目录，先暂存，等原生发送返回并且原连接和发送序号仍匹配后再处理。
单条损坏的解锁不会阻塞后续通知。目录损坏或发送结果不明会停用该代连接的配方队列。
原生 BDS 仍负责决定可合成配方及扣料。

离线测试覆盖双人目录隔离、提前解锁、收发重入、目录替换、关闭和换代。
隔离服开启背包观测时，`recipe_submitted` 只表示该包首次通过原生发送调用，
不代表玩家已经看到解锁提示。检查 `recipe_delivery_stopped` 可定位队列停用。

### 副入口绑定失败后的主入口重连

2026-12-17 在启动 lab.7 前独占本机 UDP 19132，直至服端退出后才释放。
确认副入口记录 `secondary_start primary=unchanged`，未建立 RakNet 监听。
26.70.3 用已保存的本机地址通过 NetherNet 两次进入同一进程的世界。
首次从砖墙切到箱子并保存退出，重连后手中仍是箱子，切回砖墙再保存退出。
代次 1、2 均有原生登录转交、`bedrock=active`、出生、退出和关闭记录。
停服前在线人数 0/2，正常退出码 0。该轮没有运行 RakNet 首包探测。

```powershell
python -B tools/check_mixed_reconnect.py server-fallback.log --fallback-nethernet 2259
```

### 服务端踢出后重连

2026-12-17，合并方块物品、配方与交易转换后，26.70.3 通过 NetherNet 进入同一隔离世界。
客户端从创造目录取得一组脚手架，放入背包第一排第四格，关闭并重开背包后仍为 64 个。
第七格选中盾牌，短按潜行和移动后仍在线。23 个 RakNet 首包探测均有回应并全部回收。
确认隔离服仅有该测试玩家后，由原生控制台踢出，客户端显示 `MagicStar reconnect test`。
在同一进程重连后仍手持盾牌，脚手架位置和数量未变。第二次保存退出后人数归零，正常停服。
代次 1、25 的加密、出生和关闭均通过下列检查。

```powershell
python -B tools/check_mixed_reconnect.py server-kick.log --nethernet-only 2259 --probes kick-probes.log --require-kick
```

2026-12-18，关闭 26.70.3 后，用 26.50.4 连接保留同一存档的 lab.7。
局域网卡片提示“游戏需要更新”，服务端未看到对应登录。改用“服务器”页保存的
`127.0.0.1:19132` 后，RakNet 代次 1 和踢出后重连的代次 25 均通过原生认证，
在 `bedrock=active` 后出生。第一次在线期间另一个槽位完成并回收了 23 个协议探测，
客户端收到与上面相同的踢出原因。两次进世界时均选中第七格的盾牌，背包第一排第四格
均有上轮存入的 64 个脚手架。重连后列表显示 1/2，保存退出后为 0/2，隔离服正常停止。
本次验证了同一账号换版本后的物品保留和单端重连，未覆盖另一名真人玩家同时在线的情况。

```powershell
python -B tools/check_mixed_reconnect.py server-kick-raknet.log --raknet-only 2193 --probes kick-raknet-probes.log --require-kick
```

首次探测完成后，先执行 `list`，确认只有
当前获授权的测试账号，再用 `kick "<测试玩家名>" MagicStar reconnect test`。检查器要求
原生记录中的名字和原因完全匹配，第二次退出后允许额外一次 0/2 人数检查。客户端画面、
物品内容和断开提示需要现场核对，检查器只核对服务端日志和探测结果。

## 单账号按版本重连

设置 `MAGICSTAR_MIXED_PLAYER_OBSERVATION=isolated`，保持在线认证和白名单开启。
同一个测试账号按指定顺序切换 RakNet 版本，每个版本登录、出生、退出两次。
每次退出后等待服务端人数归零和槽位释放。正常停服后检查完整日志。

```powershell
python -B tools/check_mixed_reconnect.py server.log --sequential-raknet 2225 1001 2168 898
```

本轮在同一进程验证了上述四个协议的八次加密出生和退出。原生 2225
直接发送 StartGame，观察器通过已认证连接获取 peer，复核连接代次后记录加密状态。
玩家退出和连接关闭两条记录可先后互换，必须在槽位释放前全部出现。
此模式不插入并发探测，不能用来证明双人互见或两种传输同时在线。

旧版 Go 库的在线测试仍有缺口。685 在 prepared 后未到达原生登录处理，
818、844、859 到达原生处理后未出生，其中 818 收到断开原因 53。
这些结果只适用于该批 Go 客户端，不能据此推断相应零售客户端的认证结果。
26.70 Go 客户端的本机 NetherNet 信令请求返回 HTTP 504，未形成游戏连接。

### 1.21 原生登录读包诊断

仅在隔离服启动前设置 `MAGICSTAR_P121_LOGIN_OBSERVATION=isolated`，可按连接代次跟踪
16 个 1.21 协议的主客户端。关闭进程并移除变量即可停用。该开关沿用已安装的原生读取路径，
不会启用额外的违规处理钩子。原有 `MAGICSTAR_P1219X_LOGIN_OBSERVATION` 仍只针对 818 和 819。

- `prepared` 记录协议号改写。只有包头中的四字节协议号会改变，签名内容交给 BDS。
- `outer_shape` 仅给出外层结构分类和认证类型枚举。两个成员必须长度完整，
  外层超过 64 KiB 则跳过分类。既不解析令牌、证书内容或 ClientData，也不记录请求原文。
- `native_read` 记录与本代次相符的原生读包返回值 `decoded` 或 `failed`。
  缺失该行不能推断读包失败。单次读包成功也不能证明认证成功。
- `native_enter` 和 `native_forward` 分别表示调用原生登录处理和正常返回。
  还须核对加密状态、出生及实际客户端画面。

2026-12-18，Windows 1.21.131（898）在隔离生存服两次通过 RakNet 进世界。
代次 1 和 25 均记录了 `certificate_with_token`、`layout=full`、`native_read` 返回
`decoded`、`native_enter`、`native_forward`、Bedrock 加密生效及出生。
两次均看到副手盾，保存退出后在线人数均回到 0/2。首次在线期间，服务端提交了 316 和 320，
另有 23 次 RakNet 网络设置探测得到应答。该轮只使用一个真实账号，未验证受击时持续举盾。

```powershell
python -B tools/check_mixed_reconnect.py server.log --raknet-only 898 --probes probes-898.log
```

2026-12-18 17:12 至 17:50，基于 `9a78ded` 构建的隔离服另用已授权的 Go 测试玩家
（1.21.130，898）验证了单账号 RakNet 重连。第一次连接保持约 26 分钟，退出后
回收槽位 0。第二次连接代次从 1 变为 2，两次原生认证的账号一致，都记录到
`bedrock=active` 和出生。第二次退出后在线人数为 0/2，连接表为空，进程退出码为 0。
这轮没有首包探测，未记录到 2259 出生或双人同世界采样。

```powershell
python -B tools/check_mixed_reconnect.py server.log --sequential-raknet 898
```

### 26.70 本机信令对照

从工作树根目录执行以下命令。`$modules` 提供 2259 对应的 Go 模块和校验文件，
`$playerSource` 提供测试玩家的 WebRTC v4 回环地址过滤配置。
直接执行带监听的 `go test` 会从不同的 `go-build` 临时目录启动程序，可能反复触发
Windows 防火墙提示。先用 `go test -c` 编译到固定位置。固定路径本身不能消除提示，
只过滤 ICE 候选地址也不会关闭 Pion 默认的多播 DNS 监听。日常回归使用下方的进程内测试。

```powershell
$work = (New-Item -ItemType Directory -Force -Path build/local-probes/nethernet).FullName
$probe = Join-Path $work 'MagicStarNetherNetCheck.exe'
Copy-Item tools/protocol_codegen/testdata/nethernet_loopback_test.go, "$playerSource\webrtc4.go" $work -ErrorAction Stop
Copy-Item "$modules\p2259.mod" "$work\go.mod" -ErrorAction Stop
Copy-Item "$modules\p2259.sum" "$work\go.sum" -ErrorAction Stop
go -C "$work" test -c -tags nethernet -mod=readonly -o "$probe" .
if ($LASTEXITCODE -ne 0) { throw 'NetherNet probe build failed' }
```

默认测试通过内存里的 HTTP 处理器完成信令，连接双方共用 Pion 的虚拟 IPv4 回环网络，
关闭多播 DNS。每轮检查发现、首次连接和重连，分别验证两条 WebRTC 数据通道收到的消息。
不传参数时，真实套接字和 BDS 测试都会跳过。

```powershell
& $probe '-test.timeout=45s' '-test.count=10' '-test.run=^TestNetherNetInProcess$'
```

2026-12-18 连续 50 轮首次连接和重连均通过。按测试进程号采样 113 次，未发现系统
TCP 或 UDP 端点。这个检查没有经过 Windows 网络栈，也不连接 BDS。

需要核对测试玩家的实际回环配置时，显式指定 `-host-loopback`。这项测试和下面的
BDS 身份检查会使用系统套接字，可能触发防火墙提示。此前真实回环测试通过十轮。
两种回环测试中的临时自签名身份都只用于测试端点，不能证明微软账号已登录或玩家已进世界。

```powershell
& $probe '-test.timeout=45s' '-test.count=10' '-test.run=^TestNetherNetLoopback$' -host-loopback
```

要单独核对原生 BDS 的拒绝行为，在已启用在线认证和允许名单的双入口隔离服上，
使用同一个 `$probe` 并明确传入 `server-name`。默认只连接本机 19132，
其他端口追加 `-bds-lab-port=端口号`。使用回环 ICE 候选，
不设置身份断言，不发送 Login。发现的协议、名称和两人容量必须符合预期。

```powershell
& $probe '-test.timeout=30s' '-test.count=1' '-test.v' '-test.run=^TestNetherNetRequiresIdentity$' -bds-lab-name=ShieldLab37
```

2026-12-18，RakNet 保持 2225 首条连接并执行两轮重连期间，该检查在发送 offer 后
收到原生拒绝码 37（`ErrorCodeIdentityNotAllowed`），未建立数据通道，两轮 RakNet
协商均完成。HTTP 504 或普通超时不能通过此检查。这个结果不解释此前 Go 玩家的 504。

### 旧版 Go 游戏包与现代在线认证

旧版 gophertunnel 的登录实现和当前认证流程不同。要单独验证服务器的旧版游戏包转换，
可以用本机已缓存的对应版本构建测试客户端。提供本地 Go 测试玩家源码、协议 898 的
模块文件及同名 .sum，输出到新的临时目录。例如在仓库根目录执行

```powershell
python -B tools/build_121_lab_client.py $playerSource $mod898 $newOutput 685 818 844 859
```

工具在输出目录生成独立模块，不修改 Go 缓存。沿用 v1.53.0 的在线登录、握手、
加密和压缩，按指定版本编译游戏包。776 之前从 StartGame 读取物品表，776 起等待
单独的 ItemRegistry。构建前用内存连接检查物品表、盾牌 ID、区块半径请求次数和
出生前所期待的包。区块半径更新和出生通知按两种顺序送达，收到两者后才排队发送
玩家初始化包。685、686 随后发送带相同玩家 ID 的 Respawn 状态 2，其余版本发送
加载结束包。工具不会启动玩家、读取账号缓存或发起登录。

685 至 898 的 16 个协议均已构建并通过上述内存测试。这些客户端使用现代登录格式，
只能在实际登录后验证旧版游戏包互通。即使登录成功，也须另测对应零售版的原始登录格式。

区块半径请求 69 的第一个字段是带符号变长整数，最大半径只占一个字节。
两个值都为 16 时，含包头的完整帧为 `45 20 10`。最大半径为 64 时则是
`45 20 40`。参见 [Mojang 1.21 请求格式](https://raw.githubusercontent.com/Mojang/bedrock-protocol-docs/11e5e7d2ac7bfe4cf5ed66cf291dc3fc73fd6bc3/dot/RequestChunkRadiusPacket.dot#L8-L12)
和 [Cloudburst 最大半径写入器](https://raw.githubusercontent.com/CloudburstMC/Protocol/7163a6aedaefbc1d188431ef90ebc703b1138340/bedrock-codec/src/main/java/org/cloudburstmc/protocol/bedrock/codec/v582/serializer/RequestChunkRadiusSerializer_v582.java#L14-L21)。
685 至 844 的 Go 测试模块在生成时修正第二个字段，服务端继续按单字节读取。

[Mojang 1.21 多方块更新格式](https://raw.githubusercontent.com/Mojang/bedrock-protocol-docs/11e5e7d2ac7bfe4cf5ed66cf291dc3fc73fd6bc3/dot/UpdateSubChunkBlocksPacket.dot#L34-L56)
中，172 号包的中心、普通层和附加层均使用
[NetworkBlockPosition](https://raw.githubusercontent.com/Mojang/bedrock-protocol-docs/11e5e7d2ac7bfe4cf5ed66cf291dc3fc73fd6bc3/dot/NetworkBlockPosition.dot#L10-L16)。
1.21 客户端按无符号变长整数读 Y，X 和 Z 仍带符号。
[1.21.110 的格式](https://raw.githubusercontent.com/Mojang/bedrock-protocol-docs/dde7580f247ead8734bdb94672654ef9016c946a/dot/UpdateSubChunkBlocksPacket.dot#L51-L86)
也逐项列出这三个 Y 字段。685 至 844 的旧版 Go 测试模块修正中心，
685 和 686 还须修正两层条目。独立的子区块请求使用自己的坐标定义。
重新生成测试模块后，`--spawn` 对照旧端编码和服务端的两层转换结果，
覆盖中心 Y=-1、普通层 Y=-4、附加层 Y=64，以及超过 32 位的同步实体编号。
2026-12-18 离线对照通过全部 16 个协议。另取 9 个高度逐一比较中心和两层坐标，
修正前 144 组中有 104 组不一致，修正后全部一致。这项检查不涉及登录或在线重连。

护甲损伤包 149 在四个测试模块中使用了校正后的游戏包实现。协议 712、729、748
的旧版 Go 标志位从 1 起算，临时副本改为从 0 起算，对照
[PocketMine 1.21.30](https://github.com/pmmp/BedrockProtocol/blob/440c8078c66cc2a8f2abf58468df7df7246ee33b/src/PlayerArmorDamagePacket.php)
和 [Cloudburst 的掩码解码](https://github.com/CloudburstMC/Protocol/blob/7163a6aedaefbc1d188431ef90ebc703b1138340/bedrock-codec/src/main/java/org/cloudburstmc/protocol/bedrock/codec/v407/serializer/PlayerArmorDamageSerializer_v407.java)。
协议 844 使用[无符号列表长度](https://github.com/pmmp/BedrockProtocol/blob/d464862a0112f3538b70f98c807a2fbf9f1ae275/src/PlayerArmorDamagePacket.php)
和[单字节槽号](https://github.com/pmmp/BedrockProtocol/blob/d464862a0112f3538b70f98c807a2fbf9f1ae275/src/types/ArmorSlotAndDamagePair.php)，
对应 [gophertunnel v1.50.1](https://github.com/Sandertv/gophertunnel/blob/v1.50.1/minecraft/protocol/packet/player_armour_damage.go)。
校正只涉及新生成的测试目录。复测请重新生成这些模块，不会修改已有缓存、登录或加密代码。

### 1.21 进世界和双人列表的离线交叉检查

准备全部旧版模块后，在有 clang++ 和 Go 的环境下执行

```powershell
python -B tools/build_121_lab_client.py $playerSource $mod898 $newOutput 685 686 712 729 748 766 776 786 800 818 819 827 844 859 860 898
python -B tools/check_121_world.py $newOutput $mod898 --spawn
```

第二条命令在临时目录用 C++ 转换器生成合成样本。每个 Go 解码器先检查协议号，
再完整读取并逐字节回写资源包公告、资源包栈、StartGame、生物群系、AddPlayer
和三组玩家列表变更。776 之前核对 StartGame 内嵌的物品表，776 起另读一份
单条目的 ItemRegistry 样本。检查包含负出生高度、物品有符号 ID、访客和留服者的
不同 UUID、访客实体和列表的一致性、退出对象以及重加后的列表字段。
每版还验证一条表情广播、三种断开提示、护甲损伤、可用的显示通知和玩家状态。
包 149 在 685、686 使用四位掩码，712 至 827 使用五位掩码，844 使用字节槽号，
859 起使用有符号变长槽号。旧端按位次读取伤害值，测试故意让原生列表顺序不同。
加上 `--spawn` 后，另用内存连接生成 16 组共 48 帧合成请求，交给 C++ 的路由和
入口解析器检查。验证区块半径、玩家初始化和加载确认，带玩家 ID 的确认还需拒绝
不匹配的 ID。此检查不连接服务器，不覆盖认证、原生会话绑定、实际出生或画面。

### 旧版客户端断开提示

685 和 686 的 Disconnect 只有一个提示字符串。原生 2225 有非空过滤提示时使用该提示，
否则使用原提示。隐藏提示的包不携带字符串。712 起保留两个字符串。685 和 686 与
818、819 一样，将 122 至 150 的新版原因回退为 Unknown，保留原生断开流程。
这只验证了原生提示的格式转换，仍需在已登录的旧版客户端上验证提示显示和重连。

客户端发出的 5 号包归属当前主连接。685 至 975 在原生登录转交后校验消息结构，
685、686 的可见消息补一个空的过滤串。到 844 保守接受 0 至 121，859 至 975
接受 0 至 124。2259 在等待玩家绑定时也走原有的原因转换，拒绝 2225 没有的原因。
原版客户端还可以直接关闭传输，看到离线记录不能证明它发送过 5 号游戏包。

### 旧版玩家动作与世界设置

36 号 PlayerAction 的动作编号 36 在 685 至 800 的 Go 编解码器中是
`ClientAckServerData`，转为 2225 的 `ReceivedServerData`。818 至 975 的固定版本
将该位置留空，因此继续丢弃。动作 37 从 748 开始接收，见
[Cloudburst 动作表](https://raw.githubusercontent.com/CloudburstMC/Protocol/7163a6aedaefbc1d188431ef90ebc703b1138340/bedrock-codec/src/main/java/org/cloudburstmc/protocol/bedrock/data/PlayerActionType.java#L68-L75)。
924 及以前还会将两组方块坐标的 Y 转成有符号变长整数，要求运行时编号与玩家匹配。

685 至 975 的难度（60）、个人游戏模式（62）和默认游戏模式（105）请求沿用
[Cloudburst 登记的双向包](https://raw.githubusercontent.com/CloudburstMC/Protocol/7163a6aedaefbc1d188431ef90ebc703b1138340/bedrock-codec/src/main/java/org/cloudburstmc/protocol/bedrock/codec/v291/Bedrock_v291.java#L683-L728)。
只在已认证的主玩家进入世界后接受，难度限 0 至 3，模式限 0、1、2、5、6。
服务端收到原始请求后仍由 BDS 判断权限。2026-12-18，19 个旧协议的 2,280 个动作
与 437 个设置样本均符合预期，其中包括 171 份非法设置。测试没有修改在线世界设置。

同一构建的隔离服通过 46 次 RakNet 设置重连、23 次同端口丢包重试和 47 次完整回收。
第一条 RakNet 连接仍在线时，NetherNet 对无身份请求返回拒绝码 37。
两种探测均未发送 Login，不能证明已认证玩家能在游戏内更改设置。

### 出生时序与背包窗口

- 1.21、924、944、975 和 2259 的 45、113、312 号确认可以在收到 StartGame
  后、PlayerConnect 事件发布前到达。只允许已经转交原生登录或已认证的同一连接，
  两次复核代次和 StartGame 的玩家编号。45 要求状态 2，45 和 113 还要核对包内
  玩家编号。685、686 没有 312，仍在绑定认证玩家且收到两种确认后补发加载完成。
- 2193 在群系已发出、出生通知尚未发出时，丢弃提前到达的 30、31、33、36、44、
  144、147、322 号游戏操作。区块半径和加载确认保留各自的原生处理顺序。
- 33 号交互包的打开背包动作接受空目标或当前玩家的运行时编号。离开载具、悬停与
  NPC 交互可以指向其他实体。2168 在玩家尚未绑定时丢弃交互，等待登录继续完成。
- 944、975 仅在当前连接完成认证并收到出生通知后处理 78、90、132 号编辑请求。
  命令方块和结构模板请求校验后交给 BDS，结构方块更新转换过滤名和保存模式。
  版本路由和包体有离线对照，权限与实际编辑结果尚未用零售端验证。
- 1.21、924、944 在坐骑装备窗口打开时核对原生装备布局和该连接的物品表。
  坐骑专用的无名槽位回退只适用于已确认的装备槽。
  [原生单槽包](https://raw.githubusercontent.com/Mojang/bedrock-protocol-docs/v1.26.60/json/InventorySlotPacketPayload.json#L20-L50)
  中的容器名和存储物品分别可选。省略存储和显式规范空物品会生成相同的旧端清空更新。
  18 个协议的 Go 解码器均读回了 2 号窗口第 1 格的空物品，重写后字节完全一致。
  非空存储和带有残留字段的空物品不获得新回退。
  关闭或替换窗口、切换维度会清除记录。此前 898 的普通窗口和玩家自身背包的
  兼容规则保留。离线覆盖鞍、地毯、马铠和鹦鹉螺铠甲，新增窗口跟踪仍需实机验证。
- 729 至 944 在普通容器打开后，按同一连接的 49 号完整快照确认 27 格或 54 格箱子。
  窗口编号、LevelEntity 容器名、空存储和无动态编号都要匹配。随后的 50 号更新
  缺少容器名时，只在已确认的槽位范围内补入该名称。显式名称优先。关闭或重新打开、
  换维度、换代或收到不匹配的同窗口快照时，不再沿用上次的箱子布局。
  15 版 Go 解码器分别读回单箱和大箱的快照、最后一格取空和放回苹果，共 90 份包体。
  窗口复用、槽位越界和显式存储另有单元测试。该检查没有改变真实存档中的物品。
- 2168 的 148 号物品操作响应不依赖物品编号，可以在物品表到达前单独发送。
  前面还有更新等待，或正在发送物品表时，响应会按原顺序排队。
- 2193 发送 StartGame 后会保留等待物品表的背包快照、槽位和本人装备更新。
  物品表发出后，按该连接的编号表转换。补发期间新增的更新排在当前批次后面。
  物品表发布失败或连接换代时，旧批次不会转移给新连接。离线测试验证了苹果编号
  883 转为 882、副手清空、操作响应和补发期间再次更新的顺序。

2026-12-18，用上述构建在启用正版验证和允许名单的隔离服复测。
46 次 RakNet 网络设置重连中有 23 次复用同一端口并丢弃第一次握手回复。
47 条连接各有一次接入、首读、首写、关闭和回收。NetherNet 拒绝无身份请求，返回 37。
停服前人数为 0/2，退出码为 0。没有发送玩家 Login，实机开箱与双人同时拾取仍待验证。

### 拾取与实体位置

17 号拾取通知保留掉落物和拾取者的运行时编号。18 号绝对移动在 975 及以前只保留
着地和传送标志，移除目标版本无法表达的强制移动、强制完成标志，位置和旋转保持不变。
2026-12-18 离线核对了 24 版拾取通知及 16 种标志组合共 384 份绝对移动包。
实际拾取结果仍由 BDS 决定。

### 输入限制与屏幕效果

196 号输入限制包在 685 至 924 上还需要接收者的位置。仅当当前线程为服务端世界
线程、连接代次和已认证玩家均能确认时，从原生玩家读取坐标。该包不在不同玩家间
共享，无法取得位置时省略该次通知。944 起不附带坐标。944 及更早版本只保留
镜头和移动两项，切换成只禁跳等旧版没有的限制时会清除先前的整项移动锁。
服务端对动作的判断仍由 BDS 执行。975 保留所有已知限制位。

28 号生物效果和 130 号屏幕动画共用接收方的编号上限。898 之前支持编号 1 至 36，
898 至 2193 还支持鹦鹉螺之息（37）。冰冻（38）只发给 2225 和 2259。旧端不认识的
效果只对该接收者省略，不改变服务端状态。748 之前的生物效果使用固定八字节游戏刻，
748 起使用变长整数。环境效果标记从 898 起保留。

2026-12-18 的 `--events` 检查对照 24 个版本的 Go 写入器，覆盖效果 36 至 38 的
新增、修改、移除，以及编号 28、29、36、37、38 的屏幕动画。188 份可用包逐字节
匹配，148 份超出版本上限的包均按预期省略。另有 19 个协议的 38,912 份输入限制
全部匹配。样本包含负持续时间和超过 32 位的游戏刻，未验证客户端画面。

2026-12-18，在开启正版认证和允许名单的隔离生存服上，Windows 1.21.131 通过
RakNet 进入游戏。首次出生后，控制台禁止移动并在两秒后恢复。先后观察到
`positioned_input_lock_submitted` 和 `positioned_input_clear_submitted`。
这两条记录确认原生发送调用返回，不单独证明客户端在这两秒内禁止了移动。
随后短按潜行，打开背包，副手槽中可见盾牌。保存退出、重连后仍能看到副手盾。
两次出生均有加密记录，首次在线期间 23 次网络设置探测通过，两次退出后均为 0/2。

### 移动预测同步

322 号包仅处理已认证主玩家在出生通知之后的预测报告。预测对象可能是载具，
沿用报告中的有符号唯一 ID，不用玩家运行时 ID 覆盖。移动操作仍由原生服处理。

- [776](https://github.com/Mojang/bedrock-protocol-docs/blob/c773e12475cfe142d7be9b4ae3417425a10b2d32/dot/ClientMovementPredictionSyncPacket.dot)
  已有预测对象 ID。[786](https://github.com/Mojang/bedrock-protocol-docs/blob/a9ee55d8aabc0fa761d7f8546dc6af00ba42eb89/dot/ClientMovementPredictionSyncPacket.dot)
  起才有飞行字段。776 使用 2225 新建包的非飞行初值。766 及以前没有此包。
- 776 至 944 的包围盒和[移动属性](https://github.com/Mojang/bedrock-protocol-docs/blob/d0aae7282964be04e860995ccbc085123eafd357/dot/MovementAttributesComponent.dot)
  共 9 个浮点数。实测 2225 写入器在摩擦修正、弹性和空气阻力修正均未赋值时依次写出
  1、0、1，读回时三项都有值。转换器只在原始 ID 前插入这三个小端浮点数。
- [975 协议定义](https://github.com/Mojang/bedrock-protocol-docs/blob/436df94790d4ed1132a4db2985962c281f63eda3/json/ClientMovementPredictionSyncPacket.json)
  和 [Cloudburst 写入器](https://github.com/CloudburstMC/Protocol/blob/7163a6aedaefbc1d188431ef90ebc703b1138340/bedrock-codec/src/main/java/org/cloudburstmc/protocol/bedrock/codec/v975/serializer/MovementPredictionSyncSerializer_v975.java)
  均包含全部 12 个浮点数，校验通过后原样交给原生服。部分 Go 版本缺少结尾字段，
  不能用其短包判定零售端格式。

各版本限制标志位宽，拒绝非规范变长整数、非有限浮点数、非法布尔值和多余字节。
859、860 的标志位按 [Mojang 859](https://github.com/Mojang/bedrock-protocol-docs/blob/7d1acc3bc46deffd66e9723f1d84988606f522b0/dot/ActorDataFlagComponent.dot)
的 126 位处理，暂不接收额外的第 127 位。隔离构建启动时对照原生写入和回读，
记录 `legacy_prediction stage=native_defaults_verified`。该检查使用合成包体。

2026-12-18，用修正后的 DLL 在同一生存存档复测 Windows 1.21.93。
正面僵尸近身时可见画面受击和扣血，之后能打开背包、恢复生命并继续移动。
此前记录的 `packet_id=322 disposition=request_discarded` 变为
`packet_id=322 disposition=prediction_converted`，该轮无请求丢弃或出入站拒绝记录。
保存退出后列表和 BDS 均为 0/2，重新进入时副手盾牌仍在。代次 1 和 25 均记录了
加密启用、出生和正常退出，中间 23 次网络设置探测全部收到响应。未观测到成功格挡音效。

### 点击替代显示的方块

685 至 944 的独立交易（30 号）和玩家输入中的交易（144 号）采用同一检查。
旧版看到的石头有可能是它无法显示的原生方块。先按玩家所在世界和坐标读取已加载的方块，
再用该协议的地形映射检查客户端报告的编号。匹配时只向 BDS 提交实际读取的编号。
未加载、未知、编号不符或者仅替代为空气的情况继续拒绝。手持物和背包仍要求精确映射。

2026-12-18 的合成测试覆盖 18 个协议。逐字节检查包含潜行和方块交互的输入，
另用 944 的盾牌编号 387 核对转换后的原生编号 358 和八字节格挡计时。
该检查未验证 BDS 是否允许一次具体的方块操作。

### 旧版背包标签与布局

307 号包双向使用四个有符号 VarInt 和一个布尔值。以
[Mojang 1.21](https://github.com/Mojang/bedrock-protocol-docs/blob/11e5e7d2ac7bfe4cf5ed66cf291dc3fc73fd6bc3/dot/SetPlayerInventoryOptionsPacket.dot)、
[Mojang 1.21.90 系列](https://github.com/Mojang/bedrock-protocol-docs/blob/2a42b85946a308d830984f54ea20349aa2beaeed/dot/SetPlayerInventoryOptionsPacket.dot)、
[PMMP 819](https://github.com/pmmp/BedrockProtocol/blob/e9bc5fb691d18dab229a158462c13f0c6fea79c8/src/SetPlayerInventoryOptionsPacket.php)
和 [Cloudburst 双向读写](https://github.com/CloudburstMC/Protocol/blob/7163a6aedaefbc1d188431ef90ebc703b1138340/bedrock-codec/src/main/java/org/cloudburstmc/protocol/bedrock/codec/v630/serializer/SetPlayerInventoryOptionsSerializer_v630.java)
为依据。左标签 6、右标签 3、启用过滤、两种布局分别为 2 和 3 时，包体应为
`0c 06 01 04 06`。685 到 819 的旧 Go 写入器把枚举当作无符号字节。
`build_121_lab_client.py` 仅修正临时测试目录内对应包的读写，沿用其余版本的实现。
服务端统一校验字段范围，原样传递通过校验的包体。

隔离服设置 `MAGICSTAR_INVENTORY_OBSERVATION=isolated` 后，
1.21、924、944 入口的 307 号请求首次通过格式校验时记录 `request_validated`。
该观测点按包号限频，只说明格式校验结果，不能反映请求总数或服务端最终保存的选项。

修正后使用 Windows 1.21.93（819）进服，从全宽创造目录切回双栏并选择装备页，
关闭背包后再次打开，完整退出并重启客户端后再进同一世界。两次打开均显示双栏和装备页，
重连后快捷栏第七格仍选中盾牌，背包第一排第四格仍有 64 个脚手架。
这轮记录到 `request_validated`，未记录请求被丢弃或出入站拒绝。
两次进世界均启用加密，第一次在线期间逐一核验了 23 个协议的网络设置响应，
最后服务端和列表均回到 0/2。该测试只验证同一客户端观察到的布局，未区分本地和服务端存储。

### 辅助瞄准

按连接保存已下发的 320 号预设表。只有服务端提交成功、连接代次和物品表都未变化，
才记录这次覆盖或追加。无法转换的重定义会使旧表失效，避免随后的 316 号设置指令
选中旧版同名预设。清除指令不依赖预设表。

| 目标协议 | 316 和 320 的转换范围 |
| --- | --- |
| 729、748 | 仅发送角度、距离、模式和操作。具名设置只接受内置默认预设。 |
| 766 | 预设按组嵌套且没有追加操作，320 仅支持空表覆盖。 |
| 776 至 860 | 方块和实体共用排除列表。从 827 起保留 316 的调试开关。 |
| 898 | 分开发送方块和实体排除列表，保留空标签列表。 |
| 924、944、975 | 保留独立的标签和实体家族列表字段。 |

原版 1.21.93 的排除列表同时含有基岩和箭。目标物品表负责验证物品设置和
[液体目标](https://github.com/Mojang/bedrock-protocol-docs/blob/v1.26.60/json/CameraAimAssistPresetDefinition.json#L53-L60)。
实体按目标版本核对，方块限已核对的原版辅助瞄准标识。非空标签、实体家族、
未知标识和悬空类别引用会使整次预设更新被省略。

2026-12-18，用 2225 的原版清除指令和预设表做离线检查。16 个协议的清除指令
经独立 Go 解码、重编码后字节一致。13 个协议通过预设转换检查，其中 800 至 975
的 11 个协议也通过独立读写，分别保留 3 个类别、1 个预设、19 个液体目标和 1 个物品设置。
776 和 786 按 Mojang [1.21.60 的扁平类别表](https://github.com/Mojang/bedrock-protocol-docs/blob/r/21_u6/dot/CameraAimAssistPresetsPacket.dot#L19-L33)
处理。对应 Go 库仍按 [1.21.50 的嵌套结构](https://github.com/Mojang/bedrock-protocol-docs/blob/r/21_u5/dot/CameraAimAssistPresetsPacket.dot#L17-L29)
读取，这两版的预设仍需零售客户端确认。

同日，1.21.93 零售客户端通过 RakNet 两次加密进入同一生存世界，两次正常退出后均为
0/2。首次在线期间另一个位置依次完成 23 种协议的网络设置握手。首次出生前记录了
320 的 `aim_submitted`，出生后记录了 316 的 `aim_submitted`。每个包号只记一次，
记录的是原生发送提交，不验证客户端的瞄准效果。两次进世界都可见副手盾。

### 同服聊天和服务端通知

9 号包在玩家上行只接收普通聊天。1.21 的旧头部和过滤字段按原协议转换，
898 的分类常量按顺序匹配。924 至 2259 的普通聊天沿用原生布局，连接身份、
权限和实际广播仍由 BDS 判定。服务端下行保留 12 种文本，2259 的参数化通知
在参数列表末尾添加 `Queue=false`，普通聊天不带该字段。

下方 `--events` 检查用 24 个 Go 编码器分别生成中文发送者、超过 127 字节的正文、
合成身份字段和两种过滤状态。2026-12-18，576 组有序组合的 1,152 次聊天转发和
288 个服务端文本样本逐字节一致。对有适配器的上行还检查非聊天类型、截断及尾随字节。
原生 2225 仅作为对照编码。这不验证聊天权限、静音状态或两名玩家在客户端实际看到的文本。

### 方块音效与受击事件

123 号包的 `note` 事件用低八位表示音高，高位表示乐器，见
[音符编码](https://github.com/pmmp/PocketMine-MP/blob/5.16.0/src/world/sound/NoteSound.php#L37-L40)
和[音符盒音高范围](https://github.com/pmmp/PocketMine-MP/blob/stable/src/block/Note.php#L27-L29)。
服务端下发原版音高 0 至 24 时，乐器 0 至 15 继续使用原编号。
[26.10 加入小号](https://www.minecraft.net/en-us/article/minecraft-26-10-bedrock-changelog)
后，四种氧化程度分别占用 16 至 19，六种生物头使用 20 至 25，参见
[26.10 编号表](https://github.com/LiteLDev/LeviLamina/blob/v26.10.5/src/mc/world/level/block/NoteBlockInstrument.h#L19-L29)。
给 924 及更早版本发送时，跳过小号通知，将生物头恢复成
[旧编号 16 至 21](https://github.com/LiteLDev/LeviLamina/blob/v1.9.0/src/mc/world/level/block/NoteBlockInstrument.h#L19-L25)。
客户端上报声音的限制保持原样。

86 号包播放位置以八分之一格为单位。
[1.21 的 PlaySound](https://raw.githubusercontent.com/Mojang/bedrock-protocol-docs/11e5e7d2ac7bfe4cf5ed66cf291dc3fc73fd6bc3/dot/PlaySoundPacket.dot#L14-L15)
使用网络方块坐标，[1.21.110](https://raw.githubusercontent.com/Mojang/bedrock-protocol-docs/dde7580f247ead8734bdb94672654ef9016c946a/dot/PlaySoundPacket.dot#L19-L25)
明确列出无符号 Y。只修正 685、686 测试副本的 `SoundPos` 读写。原来两版会把
Y=8 读成 4，现在正、负高度均按公开格式回读。26 号箱子事件使用整格坐标，
与 86 号包一样，924 及以前的 Y 无符号，944 起三个轴都有符号。

2026-12-18，按下方 `--events` 命令，用各版 Go 写入器分别生成接收端的完整音符表。
原先 13,900 个能表示的音符中只有 1,322 个通过。修复后这 13,900 个包体逐字节一致，
17 个旧版各自跳过 100 个小号音符。另核对 432 个定位声音和 171 个箱子开合事件，
覆盖 9 个高度、声音句柄、循环次数、范围和播放偏移字段。该测试不验证扬声器输出。

同日 18:09，新构建在隔离生存服使用已授权的 898 Go 玩家进行两次 RakNet 登录。
两次均在出生后按玩家位置执行 `playsound random.pop`，收到 BDS 的播放回执，
玩家保持在线，直到测试端主动退出。两次均有原生加密和槽位回收。
`check_mixed_reconnect.py --sequential-raknet 898` 通过，停服前在线人数为 0/2，
停服退出码为 0。命令触发的是 86 号包，这轮没有实测音符盒、双人同服或客户端音频。

123 号包中的方块编号按接收者版本转换，覆盖物品使用、敲击、踩踏、破坏和放置。
975 及以前使用数字音效编号，1001 起使用名称。旧端发来的非默认方块编号只按
原值能精确对应的状态处理。1001、2168、2193 还要求这类请求没有绑定其他实体、
全局播放或可选坐标。2259 使用可逆编号表。仅用于地形显示的替代值不会反推为原方块。

以下命令对照各版 Go 写入器的可见和隐藏退出包、同一石头方块的五种声音和盾牌格挡音效。
每位发送者使用不同的坐标，先核对 2225 原生格式，再逐个核对接收版本。
2026-12-18 的离线对照通过了 48 个退出包和 576 个有序组合的 2,880 次方块音效更新。
另从 2225 向 24 个协议分别校验一次盾牌格挡音效。2193 仍拒绝客户端主动提交此音效。
测试使用合成包体，不衡量客户端播放效果。

```powershell
python -B tools/check_121_world.py $newOutput $mod898 --events $mod924 $mod944 $mod975 $mod1001 $mod2168 $mod2193 $mod2225 $mod2259
```

同一条命令还核对 685 至 975 的 19 个协议收到的服务端通知。每版对照四个 SimpleEvent
值、三个 MultiPlayerSettings 动作和三份 EmoteList，共 190 份包体。表情列表允许其他
玩家作为所属者，保留 UUID 的顺序和重复项。客户端上报仍须匹配自己的运行时编号。
2026-12-18 的逐字节对照通过。多人设置包用于教育版，本项没有验证普通客户端会显示该设置。

44 号挥动动画在 2225 和 2259 带有主副手标识。旧版只显示一种挥动动作。
旧实现对 898、924、944、975 和 2168 拒绝副手值 1，其中 2168 会进入连接关闭分支。
这些版本现在与 1001、2193 使用同一转换，保留挥动来源和运行时实体编号。
更早版本按各自格式保留动作和实体编号。非法手值、截断和尾随数据仍被拒绝。

2026-12-18 的离线对照使用 24 版 Go 写入器，主副手各覆盖缺省来源及 9 种显式来源，
共 480 份样本。BDS 原生包工厂逐字节回读并重写了 6 份主副手样本。
这一构建另通过 46 次 RakNet 网络设置重连，其中 23 次在同一端口丢弃首个握手回复。
无身份的 NetherNet 请求返回 37。上述检查不能确定实机举盾时是否发出了副手挥动包。

27 号实体事件依照各版本对应的 gophertunnel 事件表过滤。685 至 844 接收到 78，
859 和 860 接收到 79，898、924、944 接收到 80。975 支持 81。
普通受击数据按 [1.21](https://github.com/Mojang/bedrock-protocol-docs/blob/e8b16c2ada3de6946c2d09f76a477d37aa1c074b/html/enums.html#L6)
和 [26.60](https://github.com/Mojang/bedrock-protocol-docs/blob/v1.26.60/json/SharedTypes__Legacy__ActorDamageCause.json#L41-L44)
伤害原因表的共同范围 0 至 33 校验，包含普通营火和灵魂营火。34 在两表含义不同，
不按共同编号发送。这些边界无法证明盾牌格挡会触发哪种实体事件。

原生 Hurt 携带触发位置时，先验证三轴有限、完整的坐标和伤害原因，再按
[944 及以前的三字段布局](https://github.com/Sandertv/gophertunnel/blob/v1.55.0/minecraft/protocol/packet/actor_event.go#L93-L100)
保留实体运行时 ID、事件和原因，旧端在实体位置播放。
[975](https://github.com/Sandertv/gophertunnel/blob/v1.56.0/minecraft/protocol/packet/actor_event.go#L90-L105)
保留位置。19 个协议共 646 份带位置的 Hurt 样本均与目标 Go 编码吻合。
Feed 等其他事件没有扩大可接受的位置范围。

### 跨版本手持物与装备

在 Windows 上提供固定 SHA-256 的 2225 原生 ItemRegistry 包体和 924、944 对应的 Go
模块文件，可以同时检查 1.21 至 26.10 的 18 套物品表。

```powershell
python -B tools/check_121_world.py $newOutput $mod898 --equipment $registry2225 $mod924 $mod944
```

检查先从各版本实际转换出的物品表中查找苹果，再核对 AddPlayer 和 MobEquipment。
协议 776 之前读 StartGame 内嵌表。装备样本在无法显示的槽位旁放置已知物品，
用于验证相邻字段的编号和边界。它不验证该物品能否作为盔甲穿戴。

再提供六个版本的模块文件和同名 .sum，可同时验证全部 24 个协议。

```powershell
python -B tools/check_121_world.py $newOutput $mod898 --spawn --equipment $registry2225 $mod924 $mod944 `
  --modern-equipment $mod975 $mod1001 $mod2168 $mod2193 $mod2225 $mod2259
```

每个 Go 编码器使用对应的物品表独立构造 24 位发送者的快捷栏更新。每位发送者
选中苹果、改为空手、选中另一组苹果，在第七格持盾、更新同一面盾的格挡计时，
再切回苹果。按每版物品表选取盾牌 ID，计时高位随发送者变化，低位为 `0x1234`。
Go 编码器生成零计时，校验末尾八字节和三个槽位字段后，测试程序写入非零计时。
C++ 检查先将发送者版本的请求转为 2225，与 2225 编码器逐字节比对，然后将
该结果按每个接收者版本转换并与相应 Go 编码器比对。2026-12-17 这项检查
通过了包括同版本在内的 576 个有序组合，共 3,456 次更新。仅使用合成数据，
物品解析限定为苹果、盾牌和空手，未执行 BDS 背包操作或双人登录。

第一组苹果还用于检查同一物品的掉落、拾取和移除。测试使用发送者手持物转换后的
原生堆栈构造 15 号包，保留数量和堆栈编号。17 号包引用该物品的运行时编号和留服
玩家的运行时编号 129，14 号包引用物品的负数唯一编号。两个物品编号的绝对值都超过
32 位且随发送版本变化。接收版本的 Go 写入器独立生成三帧，按顺序逐字节核对。
685 至 975 对移除包只接受一个完整的带符号变长整数，拒绝截断、溢出和多余字段。
2026-12-18，全部 576 个有序组合的三帧序列通过，原有 3,456 次装备更新和出生手持物
检查也通过。这项检查不涉及原生拾取判定或拾取后的背包持久化。

另外逐协议检查玩家出生、手持物和盔甲。协议 1001 用不可映射的方块状态，
2225 和 2259 保留原生物品，其他版本用物品表中不存在的 frostbite_spawn_egg。
2259 另测仅有地形替代值的 `disc_press`。远端玩家出生、换手和换甲时，
接收端只清除无法显示的那一格，保留相邻装备。切回苹果后恢复原始内容。
自己的装备、未知收件人、背包和上行选槽均不能采用这种显示替换。
2026-12-18 的 24 版 Go 解码和 C++ 边界检查通过，截断或尾随数据不会改写已有输出。
另按每版的物品表检查 31 号主副手装备、50 号背包第七格和副手第零格的两种存储表示、
49 号单件副手快照。24 个协议分别检查初始、格挡、受损和破盾清空四种状态，共 672 份样本。
受损样本保留堆栈编号 -3、`Damage=335`、放置与破坏限制列表以及超过 32 位的格挡计时。
测试先核对原始的八字节计时。944 及以前的 Go 库
在回写时丢弃该值，975 的装备、单槽更新也有这一行为，仅这些情况会在回写结果的
指定位置填入已校验的计时后比对整包。975 的快照及 1001 起的各包直接核对回写结果。

30 号持盾交易使用负数 Y、大于 32 位的格挡计时和请求号 0、-1、-2、-3。
685 和 686 没有触发和预测字段，712 至 924 没有冷却字段。未点击方块面时，
975 及之前的 Go 解码器读到 -1，1001 起使用单字节 255。按原生物品表往返转换后，
再用各版 Go 解码器核对请求号、槽位列表、物品、手别、坐标和计时。

2026-12-18 的 24 版检查通过 96 份主手使用、12 份副手使用，以及对实体使用和
释放物品各 24 份样本。副手使用仅在 2193、2225、2259 保留。旧版另外 84 份
无法表示的副手使用样本均未改写输出。2225 作为原生格式对照。
测试没有执行玩家操作或验证服务端的实际格挡判定。

对于没有手别字段的 685 至 2168，发送 30 号包前会单独检查副手盾牌的对空使用通知。
收件人必须已有出生运行时编号，请求号为 0，没有旧槽位记录，也没有库存动作。
只在完整读完两组三维向量和预测字段、确认没有目标方块、当前原生物品表确认单件
盾牌后，才对该收件人省略这条通知，避免它进入背包队列或因无法转换而断开连接。
不会伪造主手动作。带请求号、含库存变更、点击方块或不完整的包仍走原有严格处理。
2193 及以后保留手别。24 版离线检查中，84 份旧版副手样本仅 21 份零请求号的通知
符合省略条件，其余 63 份均未命中。日志 `offhand_shield_feedback_omitted` 仅记录包号和协议等
诊断信息。尚未在实机举盾时观察到这条通知，不能据此判定先前断开的原因。

685 至 2168 的下行使用物品、与实体互动和释放物品三种交易都保留主手空槽值 -1。
只有物品恰好是原生的八字节空物品时才允许这个值。副手选择、其他负槽号和夹带
非空物品的 -1 均拒绝转换。1001、2168、2193 上行的独立交易与 144 号内嵌使用
同样检查完整空物品。数量、附加值、堆栈编号或用户数据非空都不能用作空手占位。

15 号掉落物不能用空手表示。2168 只在完整读完物品、坐标、速度、实体数据和钓鱼标志后，
对该收件人省略物品表确认无法显示的掉落物，或已知但没有精确映射的方块状态。
1001 同样会省略无法精确表示的已知方块状态。服务器仍持有原物品，其他收件人独立转换。
这不提供旧版对隐藏物品的拾取或背包支持。未知方块、截断和多余字节不会被当成可省略的更新。

2026-12-18 的 2168 测试逐项检查了 2,080 个来源物品编号，其中 1,976 个保留已发布的编号，
104 个仅在来源版本存在。该测试单独核对物品编号，方块编号另用有映射、无映射和未知样本检查。
再用 24 版 Go 解码器核对苹果和盾牌共 48 个掉落物，包含实体编号、物品数量、
坐标、速度、钓鱼标志、元数据和盾牌格挡计时。

对无法映射的手持物，远端观察者看到空手，仍接收玩家实体。更新包只在接收者的
StartGame 运行时 ID 已知、目标实体 ID 非零且不同于接收者时允许逐槽清空。
本人装备、背包、交易和掉落物不使用这种回退。实机还需验证两人互见时从可见物品
切到新版独有物品再切回，及退出重连之后的显示。

### 26.60 与 26.70 的唱片压制请求

2225 的原生枚举和 2259 使用相同的动作 18 和容器 67 至 70。gophertunnel v1.63.0将它们
标成保留项。独立请求和移动包内嵌请求都保留音轨事件名、次数、请求号和槽位。
交易槽位、背包内容、单槽更新、请求响应和容器清理采用同一上限。仅 2259 有的
虚拟容器 71 不能发给 2225。2168 和 2193 仍以 66 为上限，旧动作 18 仍转换为原生 19。

2026-12-18 使用 gophertunnel v1.63.0 和 v1.64.0 分别生成请求号 -3 的样本。
66 字节独立请求、158 字节内嵌输入和 17 字节响应逐字节一致。隔离服启动自检还用
原生包工厂读取两类请求，核对动作类型并逐字节回写，没有派发给玩家。
同帧松开潜行、提交压制请求并换手时，保留前两项，移除 2259 专有的换手标记。
这些检查只验证包转换。方块显示替代仍不能用作背包物品，实际配方和消耗由 BDS 判定。

## 双人留服重连

在上述 24 协议装备检查中，另对每种观察者版本回读七个有序包。先下发两人名单
和两个玩家实体。访客离开时，按有符号唯一编号 -99 删除实体，按 UUID 删除名单项。
访客重返时沿用原 UUID 和唯一编号，运行时编号从 128 换为 130，手中苹果换成盾牌。
检查旧实体已消失且常驻玩家 129 未被替换。该样本用同一份原生输入，2259 的 Go
写入器把皮肤信任字段 `false` 写为 `False`，只允许这个已核对的大小写差异。

访客的原生基础肤色取 `0x80112233`，常驻玩家保持零值。1001 及以前的基础肤色
使用 RGB，非零透明度统一保留 `#112233`，零值写作 `#0`。这会丢失基础肤色的
中间透明度，装扮部件的 ARGB 染色和皮肤信任标记不变。2168 起保留完整四字节。
2026-12-18 的 24 个版本均通过上述加入、移除和重加检查。独立换肤包在 975 和 1001
上各核对了 256 个透明度值。测试没有确认零售客户端的着色效果。
2026-12-18，24 个版本均通过独立解码和回写。该项不覆盖实际网络广播的发送时序。

另对 24 × 24 个有序组合检查重连后的首个手持物。每种选槽状态都独立构造一名
返回的访客，复用已核对的访客身份，运行时编号按发送版本区分。把发送端选槽包
转换为 2225 后，取出同一份物品数据，分别生成观察端的 AddPlayer 和 MobEquipment。
两包均与观察端的 Go 编码结果逐字节比较。975 的两包采用不同物品布局，不能直接
复制编码。旧版写入器缺少格挡计时字段时，仅在确认物品所在位置唯一且末尾八字节
为零后填入测试计时。

2026-12-18，六种状态共 3,456 组全部通过。另对 685 发往 2259 的合成样本分别引入
过期的格挡计时、错误的玩家编号、错误的装备、颠倒顺序、缺包和多余尾字节，
六次均被拒绝。该项只验证转换结果，实际出生包和装备包的到达顺序仍需双人验证。

访客 130 重返后，追加八个 SetActorData 包，依次模拟潜行、举盾、格挡、挡下一击、
恢复格挡、受损盾挡下一击、放下盾牌和起身。24 个 Go 解码器按各自标志定义核对
两组元数据、碰撞标志、运行时编号和超过 32 位的 tick。共 192 个合成包通过检查。
还需在实机上确认持续受击时 BDS 的判定、旁观者画面及连接稳定性。

运行 `python -B tools/check_pair_rejoins.py server.log` 检查完整停服日志。
脚本要求两个不同账号分别完成加密出生。每次重连前后都要有同一世界的双人采样，
留服者的连接代次必须不变。报告按首次出生顺序列出协议、传输和哪一方完成了重连。
采样时刻必须为递增的 64 位正整数，符合每 20 个游戏刻采样一次的规则。每次
RakNet 绑定都要有一次独立的槽位挂接，该槽位只能在连接关闭后回收。旧槽位延迟
回收时允许从另一槽重连。两槽同时挂接时，检查器保留所有可能的对应关系，要求
至少一种能解释整段日志。日志本身没有记录槽号与连接代次的直接映射。
账号比较同时要求 XUID 一致和十六进制 PlayFab ID 数值相等。
没有登录的网络设置探测不计入样本。该检查不能证明客户端画面、交互或长时间稳定性。

已有两组独立记录。2193 和 898 同走 RakNet 时，三组连接分别采到 22、20、23 次，
双方均在另一方留服时重连。2193 走 RakNet、2259 走 NetherNet 时，两组连接分别采到
61、442 次，仅验证了 2193 退出并重连。后一组还需要反方向的重连实测。

验证双向混合重连时，在同一个 BDS 进程、同一份日志里按以下顺序操作。

1. 让一个正版 RakNet 玩家和一个正版 NetherNet 玩家出生，等待同世界双人采样。
2. 保持其中一人在线，另一人正常离开后用原账号、原版本、原入口重新进世界。
3. 等新的双人采样出现再交换角色。两人全部退出后正常停服。
4. 运行 `python -B tools/check_pair_rejoins.py server.log --require-mixed-both`。

严格模式要求两个方向各有一次留服者连接代次不变的重连。缺少中间采样、只重连
同一端或两个玩家都走 RakNet 均不能通过。仅需记录服务端事件，不留存认证包或密钥。

若还要核对另一名玩家在场时的持续格挡，启动隔离服时同时开启双人采样和持盾采样。
等首次双人采样后再举盾。用同一只手连续格挡至少 20 刻，中途挡下一击，
受击后继续格挡至少一刻。放下盾牌，等到下一次空闲采样和双人采样再离开。
下例要求 NetherNet 玩家完成格挡。检查 RakNet 玩家时将末尾参数改成 `raknet`。

```powershell
python -B tools/check_pair_rejoins.py server.log --require-mixed-both --require-shield-hit nethernet
```

检查器只统计指定入口、协议和连接代次的持盾状态。每隔 20 刻须有相同两名玩家的
同世界采样。任一人离开都会结束当前观察，不能用重连后的空闲状态补上放盾动作。
单人和双人检查都要求从格挡达标到放盾之间，每个 20 的整数倍游戏刻都有目标玩家的
持盾状态。双人同世界采样不能补齐缺失的持盾记录。漏采后可以重新完成一次完整格挡。
通过时，目标玩家的 `shield_hold_ticks` 表示满足条件的最长连续格挡时长，单位为游戏刻。
该结果不说明客户端画面或伤害数值。未启用格挡检查时，原有重连报告保持不变。

离线的连接表测试还会刻意让两个不同的网络连接使用完全相同的所有者和连接标识。
当旧连接仍在时，新连接因标识冲突被拒绝。未获得会话的新连接只能结束自己的登录流程，
不能把已认证的旧会话标为关闭中。旧连接结束后，即使复用相同的连接对象和标识，
旧代次的延迟关闭也不能影响新玩家。测试覆盖 RakNet 和 NetherNet 两侧的冲突，
以及先后重连时另一侧的认证状态。它不能证明零售客户端实测中发生过这种冲突。

混合模式下，RakNet 和 NetherNet 的原生广播，以及单独发给一位玩家的
AddPlayer 和 PlayerList，都按收件人保存网络标识、连接对象和代次。
生成名单时可能发生重连，因此转换后会复查登记记录，再检查 BDS 当前连接。
NetherNet 端点变化时，只有同一原生 2225 连接可以沿用名单投影，2259 不能绕开转换。
如果另一条连接占用了变化后的端点，本次投影不能原样发给新连接。
这些检查不修改登录身份。BDS 最终仍按标识查找连接，检查与发送之间没有跨调用持锁。
离线测试覆盖端点冲突、同一对象重新登记和收件人替换，不代表已实测网络切换。

## 26.0 至 26.30 的数据驱动界面

924、944、975 和 1001 在主玩家已认证、完成出生并且运行时编号与 StartGame
相符时，接收数据存储（330）、显示和关闭界面（333、334）、重载（335）及材质过渡
（336）。924 的显示包只能携带屏幕名，无法表达绑定数据实例的显示请求，也不能定向关闭。
这两类请求会省略，避免关闭无关窗口。944 起接受有明确窗口编号和已知原因的关闭回执
（343），保留原生小写原因，或把旧枚举转换为对应的原因名。

数据存储的操作类型和控件类型按
[Cloudburst v924](https://github.com/CloudburstMC/Protocol/blob/94107b5640f878b8f37f8d6c4b8da7dc7615524f/bedrock-codec/src/main/java/org/cloudburstmc/protocol/bedrock/codec/v924/serializer/ClientboundDataStoreSerializer_v924.java#L16-L48)
与 [PocketMine](https://github.com/pmmp/BedrockProtocol/blob/b38ef7d8a87651d8b253645196fac97b6825cb98/src/types/DataStoreUpdate.php#L55-L80)
使用无符号变长整数。两个更新计数及动态属性的类型仍是小端 32 位整数。
入站更新（332）须通过原生格式检查，表单和数据修改的权限仍由 BDS 判断。
944、975 的旧 Go 库把控件类型写成固定四字节，测试专门验证这种不兼容输入会被拒绝。

运行 `python -B tools/check_legacy_ui.py <模块目录>`。目录包含 p924、p944、p975、
p1001、native2225 的 .mod 与 .sum。追加 `--cloudburst-classpath @<类路径文件> --jdk <JDK目录>`
可用实际 Cloudburst 编解码器再检查四版。类路径文件用 UTF-8，每行一个目录或依赖文件。
本轮 41 个 Go 回读和 53 个 Cloudburst 回读均通过。两组有重叠，不能据此推断实际界面显示。

## 物品破碎粒子

LevelEvent（25）的物品破碎效果由标准粒子标记和
[Mojang 的 IconCrack 枚举值 14](https://github.com/Mojang/bedrock-protocol-docs/blob/e8b16c2ada3de6946c2d09f76a477d37aa1c074b/html/enums.html#L184)
组成。按 [PocketMine 的编码](https://github.com/pmmp/PocketMine-MP/blob/stable/src/world/particle/ItemBreakParticle.php#L31-L34)
从高 16 位取有符号物品编号，低 16 位是附加值。需要转换物品的客户端只接收附加值为零、
物品编号非零且目标物品表能表示的效果。2193 对这类效果复查物品表是否已被替换。
普通方块粒子仍走独立的方块映射。

24 版 Go 解码器分别回读苹果和盾牌的合成效果，核对物品名称对应的编号、事件和坐标。
测试不推断原生服会在某次格挡或盾牌耗尽时发送该效果。

## 玩家依附方块时的可见性

原生 2225 的 AddPlayer 可以携带方块位置、偏移、旋转和姿势。1001 和 2193 没有
对应字段，转发时保留玩家实体并移除这段可选数据。2259 还需要方块类型和资源包 UUID，
2225 未提供这两项时发送无座位的玩家。三条路径均保留玩家世界坐标、手持物和设备尾部。
客户端可能看到站立的玩家。2259 的 AddActor 也会移除无法表示的方块座位，
保留生物和矿车实体，并继续转换方块显示数据。非法姿势和不完整的座位仍拒绝整包。
独立的方块乘坐更新不在此降级范围内。

合成样本覆盖站立、骑乘、躺卧三种姿势，以及非法姿势拒绝。26.0 至 26.70 的八个 Go
解码器均可读取并逐字节回写三个有效样本。924 和 944 的样本缺少物品绑定，验证的是
空手回退。2168 对照实际生成的物品表核对物品编号。仍需双人实机检查坐姿显示和解除依附。

## 跨版本移动同步

从工作树根目录运行 `python -B tools/check_legacy_movement.py $newOutput $modules $mod2193 $registry2225`。
第一项是上述旧版测试客户端目录。第二项包含 native2225.mod 和 898、924、944、975、
1001、2168、2259 的 p<协议号>.mod，每个模块配同名 .sum。第三项是 2193 客户端的
go.mod，最后一项是 113,566 字节、2,080 项的原生物品表包体，用于核对盾牌名称及连接物品绑定。
使用 SHA-256 `fe1db2e3fda96a46db4c29c5fb08b91f7744cdd2058b4a09545da9a16bc01fff`。
需要本机已缓存相应的 Go 依赖，检查过程不登录。

各版 Go 编码器独立生成移动输入、玩家移动和实体位置更新，对照插件转换结果与接收端的
预期字节。以 2225 为服务端，对 23 个其他协议分别验证普通移动、操作方块、骑乘、
操作方块并骑乘，以及按下、保持、松开和切换潜行四种输入。766 起还核对底层潜行按键标志。
每个协议另检查四种玩家移动模式和 1,024 种实体字段和标志组合。2259 的
手柄加鼠标输入按手柄提交，副手切换不会被解释成 2225 的内部更新标志。

对 23 个非原生协议分别测试潜行中持盾和持盾时单独停止挖掘的 PlayerAuthInput。
盾牌编号取自该连接对应的物品表。2193、2259 用副手，其他协议用主手。交易使用负数 Y、
请求号 -3 和超过 32 位的格挡计时。嵌入式交易的槽位列表仍按自己的请求号规则读取。
[1.21 的嵌入式物品交互](https://raw.githubusercontent.com/Mojang/bedrock-protocol-docs/11e5e7d2ac7bfe4cf5ed66cf291dc3fc73fd6bc3/dot/PackedItemUseLegacyInventoryTransaction.dot#L69-L75)
和[1.21.110 的相同字段](https://raw.githubusercontent.com/Mojang/bedrock-protocol-docs/dde7580f247ead8734bdb94672654ef9016c946a/dot/PackedItemUseLegacyInventoryTransaction.dot#L65-L73)
都与独立 30 号包共用网络方块坐标。924 及以前按无符号变长整数读取 Y，944 起使用带符号编码。
挖掘动作仍按自己的格式读取。16 个 1.21 协议各用 9 个高度核对实际查询位置，
修正前嵌入式交互有 104 组查错高度，修正后全部 144 组正确。
另生成独立的使用物品、实体交互、攻击、释放、消耗五种交易，
共 115 份，与 2225 Go 写入器的输出逐字节对照。手别只在对应变体有该字段时保留。
这些合成包用于检查字段转换，游戏中的持续格挡仍待验证。

另对 23 个非原生协议核对同帧开始、停止挖掘的动作。1001 及以前的 StopBreak
不带位置和朝向，仅在同帧先前的有效挖掘动作指向同一方块和面时补齐。取消或停止后
清空目标，不跨帧推断。如果该帧唯一的方块动作是无目标的 StopBreak，则移除动作和标志 35，
保留同帧的移动、持盾交易及载具信息。多动作中的歧义目标仍拒绝。2168 起保留自带坐标的停止动作。
旧版转换和 2225 读包检查统一限制为每帧最多 100 个动作。
2026-12-18，全部 253 个输入样本都与 2225 独立编码逐字节一致。

当同帧多个目标无法确定 StopBreak 的位置时，必须先读完剩余动作、载具和移动尾部。
完整但无法表示的 144 在 1001 上仅丢弃该帧，下一帧仍可移动。截断、超限、
未知动作和物品转换失败保留原处理。1001 及更早版本也会跳过完整的废弃体感和
游戏模式输入，不把旧版 Reality 视线当成新的交互角度。

2193 的普通移动及内嵌物品请求都按 2225 已验证的客户端模式检查。废弃输入在读取
请求编号前丢弃。原生包工厂的交互模式哨兵仅供自检。离线用例分别覆盖两条路径
的 180 种模式组合。另用真实的 1001 收包函数配合模拟会话做 40 项对照，修复前
9 项失败，修复后全部通过。该测试没有复现实机举盾断线。

MoveActorDelta 包含实体的绝对坐标。1001 及更早版本不支持先完成上一段插值的
ForceCompletion 请求和插值时长，因此仅保留可表示的位置、朝向和三个标志。
2168 保留完成请求，只去掉时长。2193 和 2259 沿用原生包体。仍需实机观察移动是否平滑。

## 双人表情动作

138 号 Emote 的时长字段从 729 开始出现。685、686、712 发来的动作补入 0 tick，
向这三个协议广播时去掉整个变长时长字段。原样保留动作 ID、平台字段和静音位。
1.21 至 26.20 的请求只在已认证世界连接上接收，核对玩家实体运行时 ID，
拒绝客户端设置服务端广播位。26.30 的下行也按游戏阶段和广播标志检查。

`tools/check_121_world.py` 用 16 个对应版本的 Go 编解码器读取并重新编码合成广播，
检查 300 tick 跨越变长整数边界后，后续字段仍然对齐。C++ 用例另检查错误实体、
错误方向、截断和尾随字节。0 tick 在 BDS 上的实际播放表现仍需双人进服确认。

## 双人定位栏

按接收者协议处理 341 号定位栏包。以 Mojang 的
[944](https://github.com/Mojang/bedrock-protocol-docs/blob/a20a93e6997cb415fe1e7d58ec183964408648ed/json/LocatorBarPacket.json)、
[975](https://github.com/Mojang/bedrock-protocol-docs/blob/c2ed9ad62f6dc9b8a307cf39e349aad79fb37a8e/json/LocatorBarPacket.json) 和
[1001](https://github.com/Mojang/bedrock-protocol-docs/blob/ba81d713aa983bb6bc26fe662a9934c5de1838a5/json/LocatorBarPacket.json)
定义为准。944 使用数字纹理 ID，975 和 1001 使用路径和尺寸。gophertunnel v1.56.0
仍按数字 ID 读取 975，不能用于验证该版本的非空定位栏。

944 将原版四个玩家图标映射到 2 至 5，删除图标尺寸位，并移动颜色和位置控制权更新位。
自定义纹理没有已知数字 ID 时跳过图标更新，保留该条记录的其他字段。924 和 1.21
不发送此包。测试包含四种操作和 128 种可选字段组合。对 512 条合成记录，
26.60 Go 编码经转换后与 26.10 独立编码逐字节相同，26.30 可直接读取原包。
还需在零售客户端验证玩家移动、切换维度、退出和重新加入时图标的实际显示。

## 相机样条与播放指令

26.0 至 26.70 的 [338 号定义表](https://github.com/Mojang/bedrock-protocol-docs/blob/0879ab5c4c70be1bd520e32a8c49ea4a155616d6/json/CameraSplineDefinition.json)
用带命名空间的名称、字符串曲线类型、控制点、进度帧和旋转帧描述路径。每帧的缓动可缺省。
26.0 至 26.30 的四份 Mojang 定义图逐字节一致。26.40 至 26.70 的六个属性及其顺序一致。
部分旧版 Go 库和 Cloudburst 对可选字段的编码有分歧，此处采用原生 2225 读写结果和
[Cloudburst 2225](https://github.com/CloudburstMC/Protocol/blob/3d772e045df868c860e9bd48dac7a2a91b03083b/bedrock-codec/src/main/java/org/cloudburstmc/protocol/bedrock/codec/v2225/serializer/CameraSplineSerializer_v2225.java#L17-L33) 的编码。
2168 遇到超过本地 64 KiB 检查预算的可选定义表时省略该包，保持连接。

300 号播放指令中的曲线类型占一字节，各帧带缓动名称。
[924](https://github.com/Mojang/bedrock-protocol-docs/blob/7573d1907adb7d5e724c88788245519b867a76c3/dot/CameraInstruction__SplineInstruction.dot)
缺少 [944 新增的路径标识和加载标志](https://github.com/Mojang/bedrock-protocol-docs/blob/a20a93e6997cb415fe1e7d58ec183964408648ed/dot/CameraInstruction__SplineInstruction.dot#L88-L91)。
发给 924 时保留内嵌路径并去掉这两个字段。若指令要求按名称加载，只删除路径操作，
保留前后的视野、淡入淡出和实体跟随等操作。

1.21 不接收 338。按接收者版本投影 300 号指令，完整检查源包后才发布可表示的操作。
685、686 支持清除和淡入淡出，712 起还可指定或移除跟随目标。
各版本都保留能读懂的预设选项，但 712 的
[Cloudburst](https://github.com/CloudburstMC/Protocol/blob/7163a6aedaefbc1d188431ef90ebc703b1138340/bedrock-codec/src/main/java/org/cloudburstmc/protocol/bedrock/codec/v712/serializer/CameraInstructionSerializer_v712.java#L39-L48)
和 [Go](https://github.com/Sandertv/gophertunnel/blob/v1.40.0/minecraft/protocol/camera.go#L80-L87)
对视角偏移标志有分歧，暂时只省略该版的 Set 操作。729 开始保留视角偏移，
748 开始保留实体偏移，818 开始保留忽略初始值的标志。

827 至 898 的视野缓动使用单字节编号。
[Cloudburst](https://github.com/CloudburstMC/Protocol/blob/7163a6aedaefbc1d188431ef90ebc703b1138340/bedrock-codec/src/main/java/org/cloudburstmc/protocol/bedrock/data/camera/CameraEase.java#L6-L38)
与 [Go](https://github.com/Sandertv/gophertunnel/blob/v1.53.0/minecraft/protocol/camera.go#L19-L51)
同序的编号是 0、1 和 17 至 22。其余缓动转为线性，保留视野、时长和清除操作。
[859 起](https://github.com/CloudburstMC/Protocol/blob/7163a6aedaefbc1d188431ef90ebc703b1138340/bedrock-codec/src/main/java/org/cloudburstmc/protocol/bedrock/codec/v859/serializer/CameraInstructionSerializer_v859.java#L21-L45)
保留内嵌曲线和实体附着操作。1.21 的内嵌曲线没有逐帧缓动，也不能按名称加载。

685 至 944 使用每条连接自己的 198 号预设表。更新前清空可用数量，保留原顺序，
原生发送调用成功返回并复核连接代次和目录版本后才记录新数量。缺少目录或索引越界
只省略 Set 操作。发送调用返回不能证明客户端已收到目录。

2026-12-18，隔离服原生 2225 逐字节回写 103 字节的定义和 120 字节的指令。
对照实验中，去掉名称的命名空间后原生读取失败。`tools/check_121_world.py --events`
用 gophertunnel v1.64.0 分别生成 32 种缓动的两类包，共 64 次往返，
再对照单独编码的 924 预期结果核对内嵌路径、按名称加载和后续实体字段。
另对 16 个 1.21 协议分别解码并回写预设有效与索引越界两种样本，核对淡入淡出、
目标和可用的曲线字段。827、844、859、860、898 共核对 160 次视野缓动转换。
实机画面、重新登录后的预设恢复和并发更新仍需验证。

同一次隔离打包复测完成 46 次 RakNet 设置协商，47 个连接全部关闭并回收，
无身份的 NetherNet 请求得到拒绝码 37，停服退出码 0。没有发送玩家 Login。

## 26.0 方块形状同步

协议 924 的 VoxelShapes（337）在名称映射后结束。先按源协议完整校验形状、坐标和名称表，
再去掉末尾两字节的自定义形状计数。形状 ID 是包内索引，保留原值。1.21 系列仍跳过此包。

用 gophertunnel v1.63.0 生成 300 个形状及对应名称，设置自定义形状计数为 257。
转换后共 12,494 字节，与 v1.54.0 独立编码一致，解码字段相同且没有剩余字节。
这项检查覆盖线格式。零售客户端的实际碰撞表现仍需进世界验证。

## 观察顺序

1. `awaiting_native_events` 表示钩子已安装。出现 `loopback_bound` 才说明 UDP 监听已打开。
2. `peer_attached` 表示已在同一原生连接链找到预期批处理 peer 和 RakNet 底层 peer。
   `first_native_read` 与 `first_raknet_write` 分别记录首次读取和异步写入完成，
   可能与挂接日志交错。二者均不能证明客户端已收到响应或登录成功。
3. 分别确认双方原版认证、出生、2/2 和 `mixed_players`，再验证互见、退出和重连。
   退出时若连接表延迟移除，先出现 `peer_draining`，最多等待 5 秒。
   只有 `peer_retired` 才允许复用槽位。出现 `cleanup_pending` 就停止该轮，保留脱敏阶段记录。
4. 记录第二入口绑定失败时主入口能否继续使用。检查原版踢出、超时和主动离开，
   尤其确认 RakNet 的关闭不会错误路由给 NetherNet。不要收集认证正文或密钥。

每条连接的异步写队列最多容纳 256 帧、16 MiB，包含正在写入的帧。
原生事件线程按写入完成序号执行 flush 回调，完成序号不代表远端已确认。
超限或写入失败会断开该代连接。旧连接的回调不能跨代执行。

已验证客户端保存退出及 2193、2259 的原生踢出后重连。BDS 内部握手完成通知、
尚未实测协议的加密启用状态和异常帧边界仍需验证。LL 的原生 RakPeer 地址表没有
登记 Go 连接，禁止将回退地址当作身份依据。
