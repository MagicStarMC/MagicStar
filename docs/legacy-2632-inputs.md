# 26.32.0 旧服输入核对

`tools/check_legacy_2632_inputs.py` 仅确认构建与测试所用的原始输入。它不安装或启动服务端，不验证插件能否加载、登录或进世界，也不替代 `check_backend_candidate.py` 的完整预检。

在 Windows 上使用 Python 3.11+ 和 PowerShell 7。从各自上游取得以下文件，不要把服务端、依赖包或协议素材放进发布包：

- [BDS 1.26.32.2 Windows ZIP](https://www.minecraft.net/bedrockdedicatedserver/bin-win/bedrock-server-1.26.32.2.zip) 和从中解出的原始 `bedrock_server.exe`（也可用未改动的 `.exe.bak`）。
- [LeviLamina 26.32.0 Windows x64 服务端](https://github.com/LiteLDev/LeviLamina/releases/tag/v26.32.0) 和 [运行时数据 26.32.2-server.4](https://github.com/LiteLDev/bedrock-runtime-data/releases/tag/v26.32.2-server.4) 的 ZIP。
- [Mojang 协议文档原始提交 ZIP](https://codeload.github.com/Mojang/bedrock-protocol-docs/zip/ba81d713aa983bb6bc26fe662a9934c5de1838a5)，下例保存为 `mojang-u3.zip`。

在仓库根目录执行，将示例路径替换为实际文件：

```powershell
python -B tools/check_legacy_2632_inputs.py `
  --bds bedrock-server-1.26.32.2.zip --image bedrock_server.exe `
  --levilamina levilamina-v26.32.0-server-release-windows-x64.zip `
  --runtime bedrock-runtime-data-v26.32.2-server.4-windows-x64.zip `
  --schemas mojang-u3.zip
```

成功时退出码为 0，输出 `legacy_inputs_verified_only`。工具核对三个发行 ZIP 的 SHA-256、原版 EXE 的 SHA-256、架构和微软签名，以及仓库内的版本依赖。此版 EXE 没有 FileVersion 和 ProductVersion 资源，报告保留原值，不从文件名推断版本。

Mojang 此时期未发布相应的 `metadata.zip`。工具验证原提交中整个 `json/` 目录的 Git 树，包括类型索引和 203 个协议 1001 的包定义；这些定义标记为 1.26.30，不是 1.26.32.2 专用数据。这里只证明输入来源与协议号，既不补填 `metadata_sha256`，也不把同协议号当作实机兼容证据。
