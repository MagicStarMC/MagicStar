# 基岩版 1.20.40 至 1.20.80 回环实验

本分支基于 v0.3.2，实验包为 `0.3.3-exp.p120.7`。仅用于 Windows x64、BDS 1.26.60.6、LeviLamina 26.60.9 和同一构建的托管 RakNet 传输库。正式版支持范围不变。

## 已验证的范围

五组协议均通过 BDS 启动自检、本机 NetworkSettings、首批压缩、空登录拒绝和空闲连接回收测试。空登录探针只发送固定的空证书链和占位字符。BDS 原生解码器返回失败并关闭连接，未进入登录处理器。**正版账号认证、加密后的资源包交互、进世界、出生、移动和玩家重连仍待实测。** 同协议的热修版未逐个验证。

| 客户端版本组 | 协议 | 主世界方块 ID | 区块坐标 | 移动处理 |
| --- | ---: | --- | --- | --- |
| 1.20.40 | 622 | 状态哈希 | X、Z | 已接入，待实测 |
| 1.20.50 | 630 | 状态哈希 | X、Z | 已接入，待实测 |
| 1.20.60 | 649 | 方块表序号 | X、Z、维度 | 关闭，移动校正包 #161 的字段布局仍有分歧 |
| 1.20.70 | 662 | 状态哈希 | X、Z、维度 | 已接入，待实测 |
| 1.20.80 | 671 | 状态哈希 | X、Z、维度 | 已接入，待实测 |

每组独立检查原生 StartGame、物品组件、空资源包、群系和主世界区块。自检失败的协议保持关闭。编号 50 的空名群系只能出现在服务端注册表里。实验仅处理受支持的原版世界、空资源包和只读背包。未支持背包写入、完整多人实体同步或所有地形。1.20.30 及更早版本不开放。

## 登录与首次加载

- `.4` 修正了 622 和 630 的首批压缩。两者直接使用 DEFLATE，649、662 和 671 带压缩算法字节。六种跨这两类格式的双连接组合均测过首批收包和关闭。
- `.5` 让五组旧版 Windows 登录复用 UWP 平台兼容处理，只改外层协议号，保留原始签名请求。BDS 负责身份、允许名单与加密。插件依次检查原生握手、客户端应答和原生登录成功，再处理空资源包。断开消息按旧版单字符串格式发送，优先使用过滤后的内容。
- `.6` 接入初始重生包 #45。普通模式只在已认证、已提交 StartGame 的主连接上处理。客户端必须发送状态 2 和同一玩家的非零运行时 ID。#113 仍需先有真实的 PlayerSpawn。两个确认可以按任意顺序到达，同一连接至多向 BDS 补一次 #312 加载结束。只有 #113 时也照常转交，玩家已在原生世界初始化后，不再用后续重生补首次加载。只读地形预览继续限制重生。该流程已做离线回归和原生包读写自检，零售客户端的实际时序待验证。
- `.7` 修复登录会话过期后仍占用连接名额的问题。此前 622 只发网络设置请求，15 秒后连接仍存活。修复后五组在约 10 至 11 秒内释放，随后同版本的新连接均收到网络设置，另一条 685 连接未断。已转交登录的超时、错误代次和已认证玩家保护另有模拟时钟测试。

包结构依据为 Cloudburst Protocol 固定提交 `7163a6aedaefbc1d188431ef90ebc703b1138340` 中的 `RespawnSerializer_v388`、`SetLocalPlayerAsInitializedSerializer_v291` 和 `ServerboundLoadingScreenSerializer_v712`。#312 从协议 712 开始注册。不能据此认定每个旧版客户端首次进服都会发送 #45。

## 本机复测

1. 按[构建说明](build.md)生成配套 DLL。使用停服的隔离副本、新建的平坦生存世界、原版空资源包和服务端生成的哈希方块 ID。保持在线认证、允许名单和加密。保留 NetherNet 主入口并启用托管 RakNet。
2. 不设置 `MAGICSTAR_RAKNET_IPV4`，让副入口只监听 `127.0.0.1`。仅在隔离子进程中设置 `MAGICSTAR_P120_LOOPBACK=isolated`。检查五组日志中的 `p622_bootstrap stage=verified` 等记录，以及 `loopback_bound`。
3. 在项目根目录执行下方探针。每次切换开关前正常停服，重新启动进程。

```powershell
foreach ($protocol in 2225, 685, 622, 630, 649, 662, 671) {
    & .\build\local-probes\raknet\MagicStarRakNetCheck.exe -test.v '-test.run=^TestLabSettings$' -probe-lab "-probe-protocol=$protocol"
    if ($LASTEXITCODE) { throw "协议 $protocol 设置探针失败" }
}
```

`--output` 只用于本轮新构建的传输库目录，目录必须尚不存在。检查脚本会在仓库的 `build/local-probes/raknet` 下重建探针；不要手动运行其他工作树生成的旧探针或混用旧 DLL。

全开时可在空服执行以下检查。超时测试独占两个名额，需同时启用 685。每次运行后核对服务端的连接序号。空登录应依次显示 `prepared`、`native_read status=failed` 和 `connection_closed reason=56`。提前发送 #129 的连接应被关闭。以下结果只证明分阶段探针行为，不证明正版客户端已完成认证或进世界。

```powershell
$probe = '.\build\local-probes\raknet\MagicStarRakNetCheck.exe'
foreach ($protocol in 622, 630, 649, 662, 671) {
    foreach ($action in '-probe-empty-login', '-probe-cache-batch') {
        & $probe -test.v '-test.run=^TestLabSettings$' -probe-lab "-probe-protocol=$protocol" $action
        if ($LASTEXITCODE) { throw "协议 $protocol 探针失败" }
    }
    & $probe -test.v '-test.run=^TestLab120SettingsTimeout$' -probe-lab -probe-idle "-probe-protocol=$protocol"
    if ($LASTEXITCODE) { throw "协议 $protocol 超时回收失败" }
}
```

2026 年 12 月 21 日在隔离 BDS 上用 `0.3.3-exp.p120.7` 复测了以下四种配置。2225 每轮均正常响应，启用 1.21 兼容时另测的 685 也正常响应。每轮都正常停服，剩余连接数为零，进程退出码为 0。启用的 1.20 协议均通过空登录拒绝测试。

| 子进程环境 | 协议数 | 收到网络设置的 1.20 协议 |
| --- | ---: | --- |
| 不设置两个实验变量 | 23 | 无 |
| 只设置 `MAGICSTAR_P671_LOOPBACK=isolated` | 24 | 671 |
| 设置 `MAGICSTAR_P120_LOOPBACK=isolated` | 28 | 622、630、649、662、671 |
| 同上，并将 `compatibility` 下的 `1.21` 设为 `false` | 12 | 622、630、649、662、671 |

真机验收从正版 1.20.40 主客户端开始。依次确认原生认证、加密、资源包确认、StartGame 与物品组件、目录、区块、原生出生、客户端初始化和同址重连。只保留阶段和错误类别，不保存认证内容。

## 0.3.3-exp.p671.1 验证记录

在同一个隔离 BDS 安装上分别使用全新世界。开启实验后，启动自检通过，24 个协议中抽测 2225、685、671 均收到 NetworkSettings。关闭实验后恢复 23 个协议，2225 和 685 正常响应，671 被拒绝。两轮均未发送 Login，停服时连接数为零，退出码为 0。纯 C++ 测试覆盖了资源包顺序、握手重复、出生归属、群系表和区块限制字段。
