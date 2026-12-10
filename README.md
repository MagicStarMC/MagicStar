<p align="center">
  <img src="assets/readme/magicstar-cover.jpg" alt="MagicStar：体素星体与汇入同一座服务器的连接路线" width="900">
</p>

<h1 align="center">MagicStar</h1>
<p align="center"><strong>不同版本，同一个基岩版服务器。</strong></p>

<p align="center">
  <a href="#安装">安装</a> ·
  <a href="#哪些客户端可以用">版本兼容</a> ·
  <a href="docs/build.md">构建文档</a> ·
  <a href="https://github.com/MagicStarMC/MagicStar/releases">发布下载</a>
</p>

MagicStar 是一个面向 Windows 基岩版专用服务器（BDS）的 LeviLamina 插件。玩家使用原来的服务器地址，不用为每个客户端版本另开一个端口。

## 安装

需要 **Windows x64**、**BDS 1.26.60.6**、**LeviLamina 26.60.9** 和 **运行时数据 26.60.6-server.17**。升级前先停服并备份存档与配置。

- **用 lip 安装**（v0.40 或更新版）：`lip install github.com/MagicStarMC/MagicStar`
- **手动安装**：从 [GitHub Releases](https://github.com/MagicStarMC/MagicStar/releases) 下载 `MagicStar-server-windows-x64.zip`，把解压后的 `MagicStar/` 放进服务器的 `mods/`。最终应有 `mods/MagicStar/MagicStar.dll` 和 `mods/MagicStar/manifest.json`。

启动后，在日志中找目标协议的 `stage=ready`。适配器通过自检后会自动启用，玩家使用原来的服务器地址即可。保留现有的在线模式和传输配置。

## 哪些客户端可以用

| 客户端 | 进度 |
| --- | --- |
| 26.60 | BDS 原生版本。 |
| 26.00、26.10、26.20 / 26.21、26.30、26.40、26.50 / 26.51 | 正式版已内置适配器。26.00 已验证 Xbox 在线登录并进世界。 |
| 1.21.0 至 1.21.132 的 16 组稳定协议 | 离线验证覆盖进世界、地形、移动和基础交互。1.21.130 所用协议已验证在线进世界；较早版本的在线登录仍在验证。 |
| 1.20.x | 实验分支正在做地形适配，计划在实机进服验证后再发布。 |

具体小版本和协议号见 [1.21 版本表](docs/bedrock-1.21-protocol-plan.md)。建议先在原版生存世界试用；自定义方块和物品、编辑器和教育版世界、预览版客户端暂不在支持范围内。细节见 [玩法兼容记录](docs/legacy-gameplay-audit.md)。

## 一个端口，多个版本

<p align="center">
  <img src="assets/readme/magicstar-single-port.jpg" alt="多种客户端协议经过 MagicStar 汇入同一个 BDS 服务端" width="900">
</p>

MagicStar 为各版本客户端转换地形、物品、实体和动作等数据。账号验证、权限和世界状态继续由 BDS 管理。

## 从源码构建

准备 xmake 3.0+、LLVM（`clang-cl`）、Visual Studio C++ 工具与 Windows SDK。把源码放到纯英文、无空格的路径，在仓库根目录执行：

```powershell
xmake f -c -y -p windows -a x64 -m release
xmake build MagicStar
```

产物在 `bin/MagicStar/`。SDK 版本、回归测试和发布打包见 [构建与维护](docs/build.md)。

## 代码从哪看

- [Native](src/MagicStar/Native) 接入 BDS；[Runtime](src/MagicStar/Runtime) 保存连接、会话和转换缓存状态。
- [PacketAdapters](src/MagicStar/PacketAdapters) 放各版本的包转换和注册表。处理某个版本的地形、背包或动作时，从这里找对应协议。
- [config](config) 固定服务端版本和镜像；[tools](tools) 放兼容检查和数据生成工具；[tests](tests) 放离线测试。

转换缓存默认开启。需要调优时，在 `mods/MagicStar/config/config.json` 调整 `translationCache`（开关）和 `translationCacheMiB`（共用预算，默认 24 MiB，可设 1–48），然后重启。

遇到问题，可以到 [Issues](https://github.com/MagicStarMC/MagicStar/issues) 附上客户端、BDS、LeviLamina 和 MagicStar 的版本，说明卡在连接、进世界还是某个具体操作，并附脱敏日志。

[更新记录](CHANGELOG.md) · [MIT 许可证](LICENSE) · [第三方声明](THIRD_PARTY_NOTICES.md)
