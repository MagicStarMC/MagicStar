# 构建与维护

## Windows x64 Release

构建 1.0.0-pre.1 多后端预发布版请按[目标清单与安装说明](multi-backend.md)选择五个精确的 SDK、BDS 与运行数据组合。每个目标都有独立构建目录和候选包。所有 xmake 构建串行执行，单次最多使用四个任务。

发布包从隔离工程生成，包含配套的 `LegacyLogin.dll` 和 `backend.json`。请用[多后端校验命令](multi-backend.md#核验下载)检查下载文件。下面的根目录工程与旧打包器只用于回归对照，不生成五后端预发布包。历史版本见[后端记录](backend-candidates.md)。

需要 xmake 3.0 以上、LLVM（含 `clang-cl`、`llvm-readobj` 和 `llvm-dlltool`）、Visual Studio C++ 工具、Windows SDK、Python 3.11+、Go 和 Zig。使用无空格、纯 ASCII 的源码目录。首次配置取得 SDK 后，生成经过回环测试的传输库，再配置双入口。`tools/check_managed_raknet.py --output` 的目录必须尚不存在，避免复用旧 DLL。P120 还需要显式回环门控，不能把它当作正式版默认能力。每次使用新的输出目录和 ZIP 名称。任何一步失败均须停止。

```powershell
xmake f -y -p windows -a x64 -m release
if ($LASTEXITCODE) { throw "SDK 配置失败" }
$transport = Join-Path (Get-Location) "build/msrak-031"
python -B tools/check_managed_raknet.py --output $transport
if ($LASTEXITCODE) { throw "传输校验失败" }
xmake f -y -p windows -a x64 -m release --mixed_native_lanes=y "--managed_raknet_lab=$transport"
if ($LASTEXITCODE) { throw "双入口配置失败" }
xmake build -j 4 MagicStar
if ($LASTEXITCODE) { throw "构建失败" }
```

以上命令在本分支构建 `1.0.0-pre.1`。单入口构建的清单版本为 `1.0.0-dev.single`。要复现正式版，请使用 [v0.3.2 对应源码](https://github.com/MagicStarMC/MagicStar/tree/v0.3.2)。打包工具从 `bin/MagicStar/` 取得插件和清单，从传输目录取得配套 `msrak.dll`，并检查 DLL 配对摘要、架构和导出表。

### 1.20 回环实验

注册表可以识别 622、630、649、662 和 671。要启用它们，请使用上述双入口构建，按[双入口配置](../README.md#开启双入口)启用 `dualTransport.enabled`，并让隔离 BDS 进程使用默认回环地址。**启动环境中必须没有 `MAGICSTAR_RAKNET_IPV4`**，显式填写 `127.0.0.1` 也会跳过实验自检。

在隔离进程中设置 `MAGICSTAR_P120_LOOPBACK=isolated` 可请求全部五组。只测 671 时仅设置 `MAGICSTAR_P671_LOOPBACK=isolated`。逐个核对 `p<协议号>_bootstrap stage=verified`，再确认 `loopback_bound` 和对应协议的网络设置响应。

实验记录和探针命令见[1.20 实验记录](bedrock-1.20.80-lab.md)。NetworkSettings、首批包处理、空登录拒绝和空闲连接回收不能替代正版客户端认证、进世界、移动、重连和完整玩法验收。

### 根目录对照构建的打包与校验

在同一个 PowerShell 会话中使用前面生成的 `$transport` 目录。

```powershell
$dll = Join-Path $transport "msrak.dll"
python -B tools/stage_mixed_lab.py MagicStar-server-windows-x64.zip --transport $dll
if ($LASTEXITCODE) { throw "打包失败" }
python -B tools/stage_mixed_lab.py MagicStar-server-windows-x64.zip --transport $dll --verify
if ($LASTEXITCODE) { throw "配套文件验证失败" }
python tools/check_release_zip.py MagicStar-server-windows-x64.zip --dll bin/MagicStar/MagicStar.dll
```

检查需要 Python 3.11 或更新版本，会核对安装路径、清单版本和 DLL 架构，并确认包内 DLL 与刚构建的文件一致。只检查已下载的历史包时，可以指定 `--version 0.1.0`，省略没有的 `--dll`。

需要把校验结果留给 CI 或随发布归档时，加上 `--json`：

```powershell
python tools/check_release_zip.py MagicStar-server-windows-x64.zip --dll bin/MagicStar/MagicStar.dll --json > MagicStar-release-check.json
```

只有检查通过才向标准输出写报告。报告包含版本、ZIP 和 DLL 的大小及 SHA-256，以及是否比对过构建产物，不写入本机路径。检查失败时返回非零退出码。

### 双入口实服性能对照

使用[隔离 BDS 负载说明](dual-server-performance.md)准备全新的平坦世界。该测试仅连接回环地址，会执行方块填充并正常停服。开发版的实际测试结果和限制也见该页。

### 安装自检

如果插件没加载，或者启动时提示 BDS 版本不对，先从源码目录运行：

```powershell
python tools/check_server_setup.py "你的 BDS 目录"
```

工具只读文件，不启动服务器、不加载 DLL，也不修改配置。它检查官方 BDS 文件是否与当前项目固定的小版本一致、LeviLamina 是否是所需版本，以及运行时数据和 MagicStar 是否放在正确的位置。它不检查运行时数据的小版本，也不测试客户端是否能进服。显式启用双入口时，同一模组目录缺失 `msrak.dll`、文件为空或不是普通文件会令检查返回非零。关闭双入口或旧配置未请求副入口时不要求该库。遇到配置损坏或错误类型，先修复警告再核对实际启动日志。

0.3.2 正式包编译时的 `mixed_native_lanes` 约束传输路由，运行时的 `dualTransport.enabled` 默认关闭，只控制托管副入口。单 RakNet 无法服务 2259。单 NetherNet 无法服务已登记的 1.21 和 26.00 至 26.51，包括 898、2193。2225 由 BDS 处理。混服须保留 NetherNet 主入口和可达的 RakNet 副入口。副入口默认绑定回环地址，最多两个托管连接。`ready` 只表示适配器自检通过，库是否加载、监听是否成功请按[入口配置](../README.md#开启双入口)核对日志。

标准构建包含六个 26.x 旧协议、[26.70 协议](p2259-compatibility.md) 和 16 个 [1.21 协议](bedrock-1.21-protocol-plan.md)。默认配置下，它们在启动自检通过后自动启用。`latest_p1001_login_canary` 仍可用于调用旧脚本，设置值不会改变本版的构建或启用行为。`p1001_login_canary` 对应另一套 SDK，当前后端不支持。

后端版本固定在 [Lua 构建配置](../config/backend-profile.lua) 和 [镜像配置](../config/backend-image.json)。修改后执行 `xmake sync-backend-profile` 同步原生常量和 `tooth.json`，同时在 `lip.toml` 核对精确的 LeviLamina 依赖。镜像摘要、原生 ABI 和协议布局仍须单独验证。

## 离线测试

以下目标不需要 BDS 或 LeviLamina SDK。在源码目录执行：

```powershell
xmake f -P tests/pure -p windows -a x64 -m release
xmake build -P tests/pure -j 4 magicstar_tests
./build/windows/x64/release/magicstar_tests.exe
python -B -m unittest discover -s tests -p 'test_*.py'
python -B -m unittest discover -s tools/protocol_codegen -p 'test_*.py'
```

离线测试验证包体、路由和状态规则。Release 构建验证编译和打包。原生启动、玩家登录和跨版本玩法兼容性需要另外留证。多后端验收还要核对交易前后的消耗、产物、次数和重连后余额。参见[实服工具](../tools/host_lab/README.md)和[组合报告](evidence/multi-backend/README.md)。

## 代码布局

多后端工程的 [Translation](../src/MagicStar/Translation) 管理协议布局、交易和会话状态，[Registries](../src/MagicStar/Registries) 管理标识符映射。[原生接入](../backends/host)供前四个目标共用，26.60 通过 [SharedWorld](../src/MagicStar/Native/SharedWorld.cpp) 接入相同核心。

`Common/` 放通用读写组件，`Runtime/` 管理会话和运行状态，`Native/` 对接 BDS SDK。`PacketAdapters/` 下的 `Common/` 放跨协议包体工具，`P<协议号>/` 放各版本编解码和投影，生成表归入相应版本的 `Data/`。`P121/` 是共享 1.21 适配层，和 924/944 共用路由；预览适配单独放在 `Preview/`。C++ 文件名采用 PascalCase，入口保留惯例 `main.cpp`。
