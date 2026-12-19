# 双入口隔离服性能对照

2026-12-18 至 19 日，在同一台 Windows x64 主机、BDS 1.26.60.6、LeviLamina 26.60.9 上，按 A、B、B、A 顺序分别启动四次。A 使用 GitHub v0.3.1 的两个 DLL 和清单，B 使用 0.3.2-dev.1 的配套文件。每次创建相同种子的独立平坦世界，开启在线验证、允许名单和双入口。编译与计时分开。

## 结果

| 指标 | v0.3.1 | 0.3.2-dev.1 |
| --- | ---: | ---: |
| 游戏刻每秒，轮次均值 | 20.002 | 20.007 |
| BDS 进程 CPU，单核为 100%，轮次均值 | 12.67% | 13.14% |
| BDS 工作集中位数 | 492.52 MiB | 485.24 MiB |
| 填充命令耗时，中位数 / P95 | 44.88 / 76.21 ms | 43.43 / 75.40 ms |
| RakNet 拨号至收到 NetworkSettings，中位数 / P95 | 16.11 / 29.03 ms | 14.98 / 31.11 ms |
| NetherNet 加入信息 HTTP 请求，中位数 / P95 | 1.11 / 20.79 ms | 1.25 / 21.72 ms |
| 失败的填充、RakNet 协商、HTTP 请求 | 0 / 368 | 0 / 368 |

每轮先预加载 3 区块半径的常加载区域，预热后测量 5 秒空闲 CPU。随后 20 秒内每 250 ms 交替填充石头和玻璃，每次 4,096 个方块，同时测量 80 次 HTTP 请求和 12 对 2193/898 RakNet 重叠连接。每个版本合并 160 个填充样本、160 个 HTTP 样本及 48 个 RakNet 样本计算中位数和最近秩 P95。每轮 24 条连接都完成回收，停服连接数为零，进程退出码为零。

TPS 用两次 `time query gametime` 的游戏刻差除以实测墙钟秒数，短窗口内存在一刻左右的边界误差。命令耗时包含控制台调度和回显。两版都接近 20 TPS。开发版工作集较小，CPU 和部分尾延迟略高。每版只有两轮，不能据此判定整服性能改善或回退。未发送 Login，未覆盖加密后的玩家移动、区块发送、多人交互及真实公网链路。

## 接收队列单测

在同一逻辑 CPU 上各运行 6 轮 `BenchmarkReceiveBatch`，每轮 500,000 个内存批次。将同一基准源文件分别放入使用两版 endpoint.go 的固定依赖副本，设置 `GOMAXPROCS=1`，使用 Go 1.26.5，参数为 `-run=^$ -bench=^BenchmarkReceiveBatch$ -benchtime=500000x -count=3 -benchmem`，按 A、B、B、A 运行。批次中位耗时由 801.85 ns 降至 530.45 ns，计时期间每批次由 248 B、3 次分配降至 0 B、0 次分配。队列已满时单独创建计时器，仍在阻塞 5 秒后断开。此基准只测内存收包路径，未测网络或实际玩家吞吐量。

## 复现

仅在停服、无其他玩家和测试进程的独立副本执行。先按[构建说明](build.md)安装同一版本的两个 DLL 与清单，设置 `dualTransport.enabled=true`，保留跨版本组和允许名单。每轮更换从未使用的 `level-name`。工具拒绝已有世界。将以下设置逐项写入隔离服的 server.properties，避免重复键。

```properties
level-name=MagicStarPerf-A1
level-type=FLAT
level-seed=321984
online-mode=true
allow-list=true
allow-cheats=true
max-players=2
transport=nethernet
server-ip=127.0.0.1
server-port=19132
server-udp-ports=127.0.0.1:19264:19264
enable-lan-visibility=false
pause-when-empty-seconds=0
view-distance=8
tick-distance=4
difficulty=peaceful
```

从源码根目录运行，`$lab` 指向准备好的隔离服。检查工具共享固定的探针文件，同一时刻只运行一种检查。四轮均使用同一份探针。工具启动 BDS、执行负载、请求正常停服并输出 JSON，保留测试世界。

```powershell
$probe = Join-Path (Get-Location) 'build/local-probes/raknet/MagicStarRakNetCheck.exe'
New-Item -ItemType Directory -Force (Split-Path $probe) | Out-Null
go -C tools/managed_raknet test -c -mod=readonly -o $probe .
if ($LASTEXITCODE) { throw "探针构建失败" }
python -B tools/measure_dual_server.py $lab
```

公网来源回归另由 `tools/check_managed_raknet.py` 的联网测试执行。在本机 UDP 回环上将测试监听器看到的来源映射成文档地址 203.0.113.7，完整走握手、接收、认领和首包读取。旧版无法认领，新版成功。没有往该地址发包，未对外开放测试服。
