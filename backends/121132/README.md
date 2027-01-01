# 1.21.132.3 服务端

当前版本使用共享后端，构建目标为 `121132`。服主请按[多版本安装指南](../../docs/multi-backend.md)选择 LeviLamina 1.9.9 的包。移除旧实验插件后再安装，避免两个版本同时接管连接。

## 1.20.40 回环实验已归档

[v0.3.3-exp.p120.8](https://github.com/MagicStarMC/MagicStar/releases/tag/v0.3.3-exp.p120.8) 的独立编解码器仅供复现历史结果。旧版依赖说明中的 `backends/121132/assemble.py` 及配套构建文件在开发仓库中已移到 `archive/121132/`，不随当前版本分发。

当时只验证了回环地址上的 1.20.40 正版客户端和普通主世界。旧实验的 `MAGICSTAR_622_898_LAB`、`MagicStarCodec.dll` 和端口设置均不适用于当前包。
