# 构建与维护

[下载安装包](../README.md#安装)即可使用插件。下面的命令面向从源码生成发布包的维护者。

## Windows x64 Release

[目标清单](../config/backends/targets.json)保留 [1.1.0 的七个后端](multi-backend.md#版本对照)。当前构建命令采用 [1.2 开发版](development-1.2.md)，另含目标 `12193`。复现正式版请使用其对应标签。使用 Windows x64、xmake 3.0 以上、LLVM、Visual Studio C++ 工具、Windows SDK、Python 3.11 以上、Go、Zig 和 Git。所有 xmake 构建串行运行，单次不超过四个任务。每条命令出错时先停止，修复原因后再继续。

### 生成发布包

在无空格的 ASCII 路径中操作。为目标准备匹配的 SDK、LeviBuildScript 和 prelink。离线环境可给 `build_backend.py` 传入 `--offline --repo <本地仓库>` 并设置对应的 xmake 包目录和 PATH。历史 SDK 在全新机器上的可获取性未逐一验证。

### 构建 1.21.93.1

目标 `12193` 使用 LeviLamina 1.4.4、LeviBuildScript 0.4.1 和 `1.21.93-server.6`。这个后端使用原生登录和世界目录，省去运行数据、`LegacyLogin.dll` 和 `msrak.dll`。用实际的隔离服务端目录替换示例中的 `./lab/12193`。

```powershell
python -B tools/build_backend.py 12193 -j 2
python -B tools/package_backend.py 12193 build/MagicStar-LL-1.4.4-windows-x64.zip --server ./lab/12193
python -B tools/package_backend.py 12193 build/MagicStar-LL-1.4.4-windows-x64.zip --verify --server ./lab/12193
```

### 构建其余七个后端

一次生成七个后端共用的协议表。已有带历史记录的 CloudburstMC/Data 时跳过克隆，直接传入仓库路径。输出必须是新目录。1.20 的物品和方块表已随源码提供，检查或重新生成见[验证工具](../tools/host_lab/README.md)。

```powershell
git clone --mirror https://github.com/CloudburstMC/Data.git ./lab/CloudburstData.git
python -B tools/protocol_codegen/runtime_data.py ./lab/CloudburstData.git build/runtime-data
```

生成器核对六个固定提交及其输入摘要。输出的 98 项方块定义共 72,860 字节，早期物品组件共 180,529 字节。工具和运行时分别核对完整摘要。生成过程不需要访问玩家流量或存档。

以 26.40.6 为例，目标 2632、2640、2651、2660 使用同一份经过测试的传输库和头文件。生成传输库的命令还使用 26.60 SDK 做独立链接检查。执行时需要在 PATH 中提供 `llvm-readobj`、`llvm-dlltool` 和 `clang-cl`。重复构建请选择新的输出目录。

```powershell
python -B tools/check_managed_raknet.py --output build/msrak-1
python -B tools/build_backend.py 2640 -j 2 --transport build/msrak-1
./tools/legacy_login/build.ps1 -HostBuild build/hosts/2640
python -B tools/package_backend.py 2640 build/MagicStar-LL-26.40.6-windows-x64.zip --transport build/msrak-1 --server ./lab/2640
python -B tools/package_backend.py 2640 build/MagicStar-LL-26.40.6-windows-x64.zip --verify --server ./lab/2640
```

目标 `121132`、`2610` 和 `2620` 编译与打包时省去 `--transport`。分别用 `./tools/legacy_login/build.ps1 -HostBuild build/hosts/<目标>` 构建配套库。脚本读取目标工程，自动为这三个旧后端启用 `nethernet2620` 构建标签。其他四个目标使用普通配套库。两类 `LegacyLogin.dll` 不可混用。不要把服务器工作目录直接压缩发布。

检查内容包括 BDS 原始文件与备份的摘要、加载器版本、包内文件白名单、清单、PE 架构与导出、运行数据摘要以及 `msrak.dll` 和编译头文件的配对标记。离线生成的测试库不含完整测试标记，不能用于发布。探针专用工程使用不同目录和版本，正式打包器会拒绝带探针标记的插件。

### 根目录对照构建

根目录工程保留用于 26.60 的历史对照。打包任一开发版后端时使用上面的独立构建命令。下方对照构建没有启用独立工程的共享世界宏。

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

根目录对照构建的单入口清单版本为 `1.1.0-dev.single`。复现历史版本可从 [v0.3.2 对应源码](https://github.com/MagicStarMC/MagicStar/tree/v0.3.2) 开始。

### 根目录历史工程的 1.20 回环实验

下面的环境开关限于历史对照。1.2 独立构建使用 `compatibility.1.20` 控制八组客户端，详见[接入指南](development-1.2.md)。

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

多后端包请按[安装排障](multi-backend.md#连接排障)核对日志，或使用本页的 `package_backend.py --verify --server` 命令。仅针对根目录 26.60 对照工程，可额外运行下方工具。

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

多后端工程的 [Translation](../src/MagicStar/Translation) 管理协议布局、交易和会话状态，[Registries](../src/MagicStar/Registries) 管理标识符映射。[原生接入](../backends/host)供 1.21.93.1 至 26.51 的七个目标共用，26.60 通过 [SharedWorld](../src/MagicStar/Native/SharedWorld.cpp) 接入相同核心。

`Common/` 放通用读写组件，`Runtime/` 管理会话和运行状态，`Native/` 对接 BDS SDK。`PacketAdapters/` 下的 `Common/` 放跨协议包体工具，`P<协议号>/` 放各版本编解码和投影，生成表归入相应版本的 `Data/`。`P121/` 是共享 1.21 适配层，和 924/944 共用路由；预览适配单独放在 `Preview/`。C++ 文件名采用 PascalCase，入口保留惯例 `main.cpp`。
