# MagicStar 开发交接流程

适用于新会话、不同模型与人工维护者。只需仓库和常规终端。没有聊天历史、专用插件或本机实验环境时，也能从源码和离线测试开始。

## 先用一分钟定位

在看到这份文档的仓库根目录执行。PowerShell 脚本只读本机信息，不启动游戏、服务或监听器。

```powershell
./tools/Show-ProjectStatus.ps1 -Json
git status -sb
git diff --stat
git diff --cached --stat
git worktree list
```

1. 比对用户目标、实际根目录、分支和提交。常规双入口实验分支为 `work/mixed-world-egress`。1.20 回环实验使用单独的 P120 工作树和[1.20 实验记录](bedrock-1.20.80-lab.md)，不要把它误切回常规双入口工作树。找不到时检查其他工作树和分支，确认包含目标代码后再做改动。不要自动切换或重置当前检出。源码归档没有 Git 信息时，记录来源版本，跳过 Git 命令。
2. 查看未提交文件，包括未跟踪文件。只读清自己要改的代码和调用点。若有冲突，保留现场，说明具体冲突并继续独立工作。日志、聊天摘要和旧构建都可能过期。
3. 报告本轮目标、依据、尚缺的验证和下一步。脚本中的 `BuiltManifest` 只表示磁盘上的构建清单。进程号只反映采样时刻，不能据此认定某个进程属于实验服。没有 PowerShell 时用 Git 命令和系统进程列表手动核对。

## 选择工作入口

| 要解决的问题 | 先看哪里 | 验证方式 |
| --- | --- | --- |
| 版本号、路由或包缺失 | [协议表](bedrock-1.21-protocol-plan.md)、[版本说明](../README.md)、`src/MagicStar/PacketAdapters` | 分清协议、方向和阶段，核对对应版本写入器与读取器，再测相邻版本 |
| 无法发现或建立连接 | [双入口实验](managed-raknet-lab.md)、`tools/managed_raknet`、`src/MagicStar/Native` | 分开记录信令、首包、绑定、原生登录、加密和出生 |
| 出生、重连或玩家串线 | [世界归属](mixed-native-world.md)、`Runtime/IngressConnections.h`、`Native/InitialWorldPublication.cpp` | 以连接代次、真实收件人、协议和传输核对，覆盖退出、同址重连、重入和失败 |
| 背包、装备、举盾、交互 | [玩法审计](legacy-gameplay-audit.md)、对应协议的收发文件和 `tests` | 分开验证操作、BDS 判定、本人画面和另一端同步。保留原生物品消耗和权限判断 |
| 交付 | [构建与维护](build.md)、[后端约束](backend-candidates.md)、`tools/check_release_zip.py` | 核对目标版本、包内容、哈希、安装与回滚，区分实验包和正式包 |

表中 `Runtime`、`Native` 均相对 `src/MagicStar`。优先使用仓库固定的 Mojang、Cloudburst 与各版 Go 编解码器资料。先复现一个失败样本，写回归测试，再改实现。不要从相同包号推断布局相同。修改连接状态时测试失败路径，原生调用期间不要持有入口锁。

## 分层验证

**离线起点**。先运行改动涉及的单测，再跑完整相关套件。Windows x64 要准备 Python、xmake、LLVM、Visual Studio C++ 工具及 Windows SDK。首次配置可能需要取得依赖。每条命令检查退出码，缺工具或缺依赖时记为未执行。

```powershell
python -B -m unittest discover -s tests -p 'test_*.py'
python -B -m unittest discover -s tools/protocol_codegen -p 'test_*.py'
xmake f -P tests/pure -p windows -a x64 -m release
xmake build -P tests/pure -j 1 magicstar_tests
xmake run -P tests/pure magicstar_tests
git diff --check
```

更改托管 RakNet 时，可用 `python -B tools/check_managed_raknet.py --offline` 检查缓存依赖和 SDK 链接。需要 Go 与匹配的工具链。该检查跳过真实套接字。普通构建见[构建文档](build.md)，双入口实验必须按[隔离构建和启用条件](managed-raknet-lab.md#构建)单独配置，P120 实验必须按[1.20 实验记录](bedrock-1.20.80-lab.md)使用专用回环门控。不要在唯一已配置的实验工作树里执行清理式重新配置。带监听的 Go 检查先编译到固定路径，避免反复触发防火墙提示。不要关闭防火墙。

**实机前**。只使用已确认的隔离副本。先核对进程完整路径、端口归属、插件哈希、匹配的传输库、白名单和世界备份。保留原生在线认证及加密。全机同时最多运行一个 Minecraft，启动前重新检查。第二位玩家使用已获授权的独立账号和测试程序，或另一设备。不得复制、记录或重放真实登录材料。遇到必须手动确认的安全或账号请求，保留现场并通知用户。

**实机顺序**。以一个 BDS 进程和同一世界为单位保存独立记录。先确认两个入口就绪，再通过已保存的地址加入。记录首次进入、交互、正常离开和重连。A 留服时 B 重连，等双人采样后再交换。每次出生前都要核对当次连接的 `world_encryption` 和 `bedrock=active`。观察持盾时先等双人采样，连续格挡至少 20 刻，中途挡下一击，继续至少一刻，放盾并等空闲及双人采样。两人退出后执行原生 `list` 和 `stop`，核对人数、剩余连接与进程退出码。禁止热卸载传输 DLL。

使用同一轮完整日志。下面的变量由操作者指向本轮实际文件。`--require-mixed-protocols` 同时检查双向留服重连和指定协议，参数固定按 RakNet、NetherNet 排列，与加入顺序无关。`--require-mixed-both` 只要求双入口双向重连，不限定具体版本。

```powershell
python -B tools/check_pair_rejoins.py $log
python -B tools/check_pair_rejoins.py $log --require-mixed-protocols 2193 2259
python -B tools/check_pair_rejoins.py $log --require-mixed-protocols 2193 2259 --require-shield-hit nethernet
```

持盾者走 RakNet 时改用 `raknet`。同传输组合只用第一条并检查双方的 `rejoined_with_survivor`。单账号重连见 `tools/check_mixed_reconnect.py --help`。按[长期稳定性方案](mixed-native-world.md)分别保存不同加入顺序的回执，检查 20 次轮流重连与连续 30 分钟同服。每个组合单列协议、传输、客户端类型和证据。首包响应、离线矩阵、加密出生、双人交互与长时间稳定性分别计入，不能相互替代。

## 结束和移交

核对最后一次修改后的测试、暂存差异和未跟踪文件。只提交本轮确认归属的文件。按下表更新项目的当前交接记录，旧结论附提交或日期。没有持久化记录权限时，把同样内容写在最终答复中。

```text
日期 / 工作树 / 分支 / 基线与最新代码提交
目标与用户约束 / 仍未满足的条件
改了什么 / 未提交文件和归属 / 回滚点
实际执行的命令、结果与证据位置 / 未执行项和原因
运行中的作业、服务和客户端 / 下次先检查什么
下一步具体动作 / 所需输入 / 通过标准 / 发布状态
```

不要把账号标识、凭证、原始日志或截图放进仓库或发布包。实机验收未满足时保留实验状态。验收通过后再更新兼容表、变更记录和版本元数据，复核正式构建是否真的包含已验收功能，检查发布包和目标仓库，按用户授权发布并回读标签、资产及校验值。后端重构另开任务。
