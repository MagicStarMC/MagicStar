# 构建与维护

## Windows x64 Release

需要 xmake 3.0 以上、LLVM（`clang-cl`）及 Visual Studio C++ 工具和 Windows SDK。使用无空格、纯 ASCII 的源码目录。构建从官方 xmake 配方取得 LeviLamina 和打包工具；BDS 和运行时数据在实际运行服务器时另外安装。

```powershell
xmake f -c -y -p windows -a x64 -m release --tests=n --p1001_login_canary=n --latest_p1001_login_canary=n
xmake build MagicStar
```

默认构建将 `MagicStar.dll` 和 `manifest.json` 放在 `bin/MagicStar/`。两份文件应来自同一次构建。`p1001_login_canary` 是旧 SDK 专用配置，固定后端不支持；`latest_p1001_login_canary` 编译隔离实验路径，对外发布的默认包保持关闭。

后端版本固定在 [Lua 构建配置](../config/backend-profile.lua) 和 [镜像配置](../config/backend-image.json)。修改后执行 `xmake sync-backend-profile` 同步原生常量和 Windows 安装依赖。镜像摘要、原生 ABI 和协议布局仍须单独验证。

## 离线测试

以下目标不需要 BDS 或 LeviLamina SDK。在源码目录执行：

```powershell
xmake f -P tests/pure -p windows -a x64 -m release
xmake build -P tests/pure magicstar_tests
xmake run -P tests/pure magicstar_tests
```

离线测试验证包体、路由和状态规则。Release 构建验证编译和打包。原生启动、玩家登录和跨版本玩法兼容性需要另外留证。常规实机测试关注 MagicStar 负责的交互，例如旧版客户端能否打开界面、提交操作、看到正确产物或状态；原版合成规则和耗材计数只在排查同步、拒绝或回滚异常时核对。

## 代码布局

`Common/` 放通用读写组件，`PacketAdapters/` 放包体编解码和投影，`Runtime/` 管理会话和运行状态，`Native/` 对接 BDS SDK。C++ 文件名采用 PascalCase；入口保留惯例 `main.cpp`。仅在职责确实绑定某个 wire 版本时使用 `P` 加协议号，例如 `P2193WorldEgress.h`。版本号描述格式，不能替代职责名称。
