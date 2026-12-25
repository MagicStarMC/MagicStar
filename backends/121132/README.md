# 1.20 客户端独立测试后端

测试目标为 Windows x64 BDS 1.21.132.3（协议 898）和 LeviLamina 1.9.9。仅接受来自 127.0.0.1 的旧版连接。客户端按协议 622、630、649、662、671 选择独立编解码器。登录沿用原始签名链，认证决定、白名单、加密和背包交易校验由 BDS 执行。

## 安装与实测范围

1.20.40（622）已由玩家实测正常游玩，日志确认认证成功、出生和持续输入。其余四组仅完成离线测试。此包只适用于独立测试服，启用后整服将忽略非 127.0.0.1 的网络设置请求。请勿装到对外服务的实例或 26.60 服务器。

1. 停止独立测试服，将 ZIP 内的 `plugins/MagicStar/` 整个目录放到服务器的 `plugins/` 下，使两个 DLL 和清单位于同一目录。
2. 按下方「本机验证」设置测试世界和 server.properties。保持 `online-mode=true`、`allow-list=true`，将测试账号加入允许列表。
3. 在启动服务端的同一 PowerShell 中运行 `$env:MAGICSTAR_622_898_LAB = "isolated"`，然后照常启动 LeviLamina。检查日志出现 `Lab898 stage=enabled_rewrite`。客户端连接 `127.0.0.1:19142`。
4. 仅使用普通主世界，关闭实验玩法、极限模式和资源包。请勿进入下界或末地。回退时停服，移出整个插件目录并取消上述环境变量。

## 构建

使用 Python 3.10+、Go 1.25、Zig、LLVM、MSVC 和 Windows SDK。运行 `python -B backends/121132/build.py --help` 查看参数。

- `--sdk` 目录应包含 `LeviLamina-1.9.9/src`、`LeviLamina-1.9.9/src-server`、对应的 `LeviLamina.lib` 和 `runtime/bedrock_runtime_data`。
- `--manifest` 指向本机 xmake 包缓存内的 LeviLamina manifest.txt，`--recipe` 指向 levimc-repo 中的 1_9_9.lua。脚本核对通用依赖版本。传入匹配的 `--prelink` 可执行文件。
- `--llvm` 指向含 clang-cl.exe 和 lld-link.exe 的 bin 目录。提供 `--msvc` 工具集根目录、`--windows-sdk` 根目录和 `--sdk-version`。
- `--output` 使用独立的空构建目录。脚本导出静态目录、下载并校验协议代码及方块表、生成转换表、运行测试并编译两个 DLL。使用 `go -C <输出目录> test -count=1 -v .` 复测。

## 本机验证

把输出目录的 MagicStar.dll、MagicStarCodec.dll 和 manifest.json 一起放入独立测试服的 plugins/MagicStar。进程环境设置 `MAGICSTAR_622_898_LAB=isolated`。启用 online-mode、allow-list 和 block-network-ids-are-hashes，关闭局域网发现和客户端区块生成。使用临时主世界、空资源包及 UDP 19142，限制外部入站。

从 1.20.40 连接 127.0.0.1:19142。检查原生认证、出生、初始化回执、连续移动、跨区块渲染、挖放、背包同步以及三次重连。日志只需关注 Lab898 的路由、包号、计数及转换状态。0 表示已转换，1 表示不支持，2 表示格式异常，3 表示语义不适用，4 表示编解码异常，5 表示路由或参数无效，6 表示输出超限。

当前仅覆盖主世界，未映射的方块使用 unknown，缺少物品映射的配方会过滤。客户端缓存关闭，部分数据包及自定义资源仍受限。旧客户端无法映射的物品可能显示为空槽。26.60 同服兼容性仍待验证。

## 依赖

assemble.py 固定 Sandertv/gophertunnel 的五个旧版模块及 CloudburstMC/Data 的六个方块表版本和哈希。构建目录中的旧版源码只改写 import 路径，各目录保留上游 MIT 许可。原生协议使用 gophertunnel v1.53.0，见仓库 THIRD_PARTY_NOTICES.md。使用 df-mc/worldupgrader v1.0.22（MIT，Copyright 2023 Dragonfly）规范化方块状态。方块数据来自 CloudburstMC/Data contributors，版本和来源见 assemble.py。
