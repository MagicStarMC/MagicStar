# 0.3.0 后端构建与验证

> 复现本文的实验后端、旧脚本与会话测试时请使用 Git 提交 `207a733`。当前五个目标使用[共享转换核心与隔离构建](multi-backend.md)。

> 以下为 0.3.0 的历史版本矩阵。0.3.1 双入口包只适用于 26.60.9，需同时安装 `MagicStar.dll`、`msrak.dll` 和清单，详见[安装说明](../README.md#安装)。

默认版为正式发布，其他目标的状态见表。请先停服并备份存档和配置。每个服务端只安装一份 MagicStar；
四个 DLL 不能互换。下表中的“原生协议”指服务端自身的协议，不是客户端支持列表。

| LeviLamina | 原版 BDS | 原生协议 | 运行时数据 | 安装位置 | 发布范围 |
| --- | --- | ---: | --- | --- | --- |
| 26.60.9 | 1.26.60.6 | 2225 | 26.60.6-server.17 | `mods/MagicStar/` | 默认包，完整镜像预检通过 |
| 26.51.9 | 1.26.51.1 | 2193 | 26.51.1-server.12 | `plugins/MagicStar/` | 独立实验包，完整镜像预检通过 |
| 26.40.6 | 1.26.40.8 | 2168 | 26.40.8-server.9 | `plugins/MagicStar/` | 源码目标，仅本地验证，不提供公开安装包 |
| 26.32.0 | 1.26.32.2 | 1001 | 26.32.2-server.4 | `plugins/MagicStar/` | 源码目标，仅本地验证，不提供公开安装包 |

## 安装和限制

- 26.60 的文件名为 `MagicStar-server-windows-x64.zip`。解压至 `mods`，确认文件是
  `mods/MagicStar/MagicStar.dll` 和 `mods/MagicStar/manifest.json`。
- 26.51 的文件名为 `MagicStar-0.3.0-LL-26.51.9-windows-x64.zip`。
  解压至 `plugins`。不要对这个旧服使用默认 lip 安装命令。
- 实验包不要直接覆盖生产服。核对发布页提供的 SHA-256。先在独立测试世界验证自己的
  客户端，保留正版验证；回退时停服，恢复原插件、配置及备份。
- 默认版的 26.70 正式客户端需要 [NetherNet](p2259-compatibility.md)，底层是 WebRTC。
  MagicStar 不会替服主切换传输协议，也不会关闭 BDS 在线验证。
- 三个旧版目标仅适配 **RakNet 主玩家、协议 2225**，不是默认版兼容矩阵的移植。
  BDS 1.26.51.1 和 1.26.60.6 会明确提示正式客户端应使用 NetherNet；RakNet 探针通过
  不能证明正式客户端可以连入。需要新版正式客户端的服主应使用默认版和 NetherNet。
- 26.32 目前仅验证原版可选空资源包、无自定义方块、哈希方块 ID、受限区块请求与无缓存路径。
  不支持编辑器、教育世界和未经映射的注册内容。26.40、26.51 也依赖预期的原版注册表与校验值。

## 本轮实测（Windows x64）

四份 ZIP 两次打包的结果逐字节一致。解压后核对 DLL、清单、运行数据、插件导入符号和原版
BDS 镜像。0.3.0 四个目标在各自的隔离服启动时保持 `online-mode=true`、空允许名单、关闭局域网发现；
插件逐一加载、启用、响应下列本机 RakNet 请求并正常关服。所有 BDS 原始镜像的微软签名均有效。

| 目标 | 返回 NetworkSettings（包 143）的请求协议 |
| --- | --- |
| 26.60 | 2225、2193、2168、1001、819、898 |
| 26.51 | 2193、2225 |
| 26.40 | 2168、2225 |
| 26.32 | 1001、2225 |

以上 12 次探针只到网络设置，未发送登录凭据，不代表 Xbox 登录、进世界或持续游玩成功。
26.60 在探针之外另用 26.70 正式客户端完成了正版登录和进世界，详见[连接说明](p2259-compatibility.md)。

`tools/check_backend_candidate.py` 对 26.60 和 26.51 各通过 18 项检查。26.40 和 26.32 的
微软签名 EXE 没有 FileVersion/ProductVersion，不能通过该完整预检。26.32 还缺少该原版对应的
官方协议元数据压缩包；[单独的原版来源检查](legacy-2632-inputs.md)不替代完整预检。
26.40 另行核对了[微软原始分发包](https://www.minecraft.net/bedrockdedicatedserver/bin-win/bedrock-server-1.26.40.8.zip)、[Mojang 元数据](https://github.com/Mojang/bedrock-protocol-docs/releases/tag/v1.26.40)、LeviLamina DLL 和运行时数据。原版镜像摘要与项目固定值一致；协议 2168 对应 971 份 schema、229 个包号。这些来源证据不修改严格预检结果。

## 复查 0.3.0 构建和离线回归

以下命令仅适用于保留旧构建脚本的历史提交 `207a733`。当前开发版请使用[多后端构建与验证](multi-backend.md)，
避免把 0.3.0 的运行数据和目录结构用于新插件。历史环境需要 Python 3.11 或以上，默认构建只生成 26.60 插件。

```powershell
python -B backends/package.py --version 26.51.9
# 只对已有的 Release 构建打包并逐项校验：
python -B backends/package.py --version 26.51.9 --package-only
```

脚本只打包允许的文件，不复制本机调试符号、用户配置或整个服务器目录。26.40 额外要求
`backends/2640/runtime/config/p2168-start-game.definitions`。26.32 额外要求
`backends/2632/runtime/config/` 下的 `p1001-start-game.definitions`、
`p1001-client-items.bin` 和 `p1001-client-actors.bin`。两份定义段的 SHA-256 相同。
原始目录和定义输入不随公开源码分发。只能使用自行合法取得、与 `backends/package.py`
中的长度和 SHA-256 完全相符的原版输入。缺少任一文件时不要创建空文件、放宽校验或只安装 DLL。

以下会话测试不依赖 SDK。26.32 与物品表测试需要上述本地输入：

```powershell
foreach ($id in '2640','2651') {
  clang++ -std=c++20 -O1 -Wall -Wextra -Werror "-Ibackends/$id/src" -Ibackends/common/src backends/tests/legacy_packs.cpp -o "legacy-$id.exe"
  if ($LASTEXITCODE) { throw "build $id" }
  & "./legacy-$id.exe"
  if ($LASTEXITCODE) { throw "test $id" }
}
clang++ -std=c++20 -O1 -Wall -Wextra -Werror -Ibackends/2632/src -Ibackends/common/src backends/tests/legacy_session.cpp -o legacy-session.exe
./legacy-session.exe backends/2632/runtime/config
clang++ -std=c++20 -O1 -Wall -Wextra -Werror -Ibackends/2640/src -Ibackends/common/src backends/tests/registries.cpp -o registries.exe
./registries.exe backends/2632/runtime/config/p1001-client-items.bin
```

测试覆盖登录阶段、过期会话、错误或重放的资源包确认以及双向物品 ID 的往返匹配。
旧服 2168 的 1,976 项、2193 的 2,076 项均通过离线还原和摘要比对。

## 性能对照

```powershell
clang++ -std=c++20 -O2 -DNDEBUG -Isrc tests/bench/BlockProjection.cpp -o projection-bench.exe
./projection-bench.exe
```

单个程序的两列只比较查表方式。对照完整解析路径时，应分别用原版提交
`fc9b6a3` 和 0.3.0 的头文件构建此程序，再比较右列。下表为 Windows x64、Clang 22.1.8、
`-O2` 的五轮交错对照，中位耗时。每轮各取九个样本。

| 协议 2168 局部操作 | 0.2.5 | 0.3.0 |
| --- | ---: | ---: |
| 随机方块 ID 查表 | 69.92 ns | 15.92 ns |
| 16 个热点 ID 查表 | 24.23 ns | 10.19 ns |
| 9 项调色板子区块 | 4,337 ns | 744 ns |
| 16 项调色板子区块 | 1,864 ns | 945 ns |
| 纯空气子区块 | 149 ns | 154 ns |

四张索引表共增加 32 KiB 静态数据。纯空气路径未加速，测得约慢 5 ns。
这些数值只代表该机器上的局部 CPU 工作，不代表整服 TPS、延迟或并发能力。
