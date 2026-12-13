# 构建与维护

## Windows x64 Release

默认目标为 LeviLamina 26.60.9。独立旧服版本使用不同的 SDK、数据和安装目录，请使用[后端构建与验证说明](backend-candidates.md)，不要重命名或混用 DLL。

需要 xmake 3.0 以上、LLVM（`clang-cl`）及 Visual Studio C++ 工具和 Windows SDK。使用无空格、纯 ASCII 的源码目录。构建从官方 xmake 配方取得 LeviLamina 和打包工具；BDS 和运行时数据在实际运行服务器时另外安装。

```powershell
xmake f -c -y -p windows -a x64 -m release
xmake build MagicStar
```

默认构建将 `MagicStar.dll` 和 `manifest.json` 放在 `bin/MagicStar/`。发布 ZIP 只包含这两份文件，路径分别为 `MagicStar/MagicStar.dll` 和 `MagicStar/manifest.json`。

打包后检查最终上传的文件：

```powershell
Compress-Archive -LiteralPath bin/MagicStar -DestinationPath MagicStar-server-windows-x64.zip
python tools/check_release_zip.py MagicStar-server-windows-x64.zip --dll bin/MagicStar/MagicStar.dll
```

检查需要 Python 3.11 或更新版本，会核对安装路径、清单版本和 DLL 架构，并确认包内 DLL 与刚构建的文件一致。只检查已下载的历史包时，可以指定 `--version 0.1.0`，省略没有的 `--dll`。

需要把校验结果留给 CI 或随发布归档时，加上 `--json`：

```powershell
python tools/check_release_zip.py MagicStar-server-windows-x64.zip --dll bin/MagicStar/MagicStar.dll --json > MagicStar-release-check.json
```

只有检查通过才向标准输出写报告。报告包含版本、ZIP 和 DLL 的大小及 SHA-256，以及是否比对过构建产物，不写入本机路径。检查失败时返回非零退出码。

### 安装自检

如果插件没加载，或者启动时提示 BDS 版本不对，先从源码目录运行：

```powershell
python tools/check_server_setup.py "你的 BDS 目录"
```

工具只读文件，不启动服务器，也不修改配置。它检查官方 BDS 文件是否与当前项目固定的小版本一致、LeviLamina 是否是所需版本，以及运行时数据和 MagicStar 是否放在正确的位置。它不检查运行时数据的小版本，也不测试客户端是否能进服。

标准构建包含六个 26.x 旧协议、[26.70 协议](p2259-compatibility.md) 和 16 个 [1.21 协议](bedrock-1.21-protocol-plan.md)。默认配置下，它们在启动自检通过后自动启用。`latest_p1001_login_canary` 仍可用于调用旧脚本，设置值不会改变本版的构建或启用行为。`p1001_login_canary` 对应另一套 SDK，当前后端不支持。

后端版本固定在 [Lua 构建配置](../config/backend-profile.lua) 和 [镜像配置](../config/backend-image.json)。修改后执行 `xmake sync-backend-profile` 同步原生常量和 `tooth.json`，同时在 `lip.toml` 核对精确的 LeviLamina 依赖。镜像摘要、原生 ABI 和协议布局仍须单独验证。

## 离线测试

以下目标不需要 BDS 或 LeviLamina SDK。在源码目录执行：

```powershell
xmake f -P tests/pure -p windows -a x64 -m release
xmake build -P tests/pure magicstar_tests
xmake run -P tests/pure magicstar_tests
python -B -m unittest discover -s tests -p 'test_*.py'
python -B -m unittest discover -s tools/protocol_codegen -p 'test_*.py'
```

离线测试验证包体、路由和状态规则。Release 构建验证编译和打包。原生启动、玩家登录和跨版本玩法兼容性需要另外留证。常规实机测试关注 MagicStar 负责的交互，例如旧版客户端能否打开界面、提交操作、看到正确产物或状态；原版合成规则和耗材计数只在排查同步、拒绝或回滚异常时核对。

## 代码布局

`Common/` 放通用读写组件，`Runtime/` 管理会话和运行状态，`Native/` 对接 BDS SDK。`PacketAdapters/` 下的 `Common/` 放跨协议包体工具，`P<协议号>/` 放各版本编解码和投影，生成表归入相应版本的 `Data/`。`P121/` 是共享 1.21 适配层，和 924/944 共用路由；预览适配单独放在 `Preview/`。C++ 文件名采用 PascalCase，入口保留惯例 `main.cpp`。
