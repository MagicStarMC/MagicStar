# 文档导航

MagicStar 的文档按使用场景分组。先看目标，再看对应的验证记录，避免把离线测试当成正版客户端验收。

## 使用者

- [1.2 开发版接入指南](development-1.2.md) 查看 1.20 协议表、跨设备 NetherNet 和 1.4.4 的适配边界。
- [下载安装包](../README.md#安装) 按加载器版本选择一个 ZIP，解压到对应目录即可。
- [给新旧客户端共用一个地址](multi-backend.md#开启双入口) 查看本机端口、网卡选择和升级方法。
- [1.1 正式版实测](releases/1.1.0.md) 查看七个后端的入口类型和实测边界。
- [1.0 正式版实测](releases/1.0.0.md) 查看双入口与单入口的验证范围和限制。
- [连接排障](#连接排障) 根据日志定位加入失败的阶段。
- [26.65 与 26.70 兼容说明](p2259-compatibility.md) 了解原生协议和 26.70 入口条件。
- [1.20 实验记录](bedrock-1.20.80-lab.md) 了解 1.20.40 至 1.20.80 的回环实验边界。
- [像素图标](pixel-icons.md) 查看项目资源和图标设计约定。

## 开发者

- [多后端版本对照](multi-backend.md#版本对照) 列出七个加载器、BDS 与运行数据组合。另见[重构里程碑](releases/1.0.0-pre.1.md)和[历史 120 组合证据](evidence/multi-backend/README.md)。
- [构建与维护](build.md) 配置 SDK、构建插件、生成传输库并运行离线测试。
- [开发交接流程](agent-workflow.md) 接手工作树、记录证据和区分实验包与正式包。
- [托管 RakNet 实验](managed-raknet-lab.md) 了解双入口实验的隔离要求。
- [双入口世界归属](mixed-native-world.md) 了解连接代次、收件人和重连约束。
- [玩法审计](legacy-gameplay-audit.md) 了解旧版客户端交互和原生判定边界。
- [威胁模型](threat-model.md) 核对身份、连接隔离和停服要求。

## 协议资料

- [协议矩阵](protocol-matrix.md) 查看已登记协议和适配层。
- [1.21 协议计划](bedrock-1.21-protocol-plan.md) 查看 1.21 小版本范围。
- [数据生成架构](protocol-codegen-architecture.md) 了解协议表和生成工具。

## 连接排障

| 现象 | 先检查什么 |
| --- | --- |
| 插件加载失败 | 核对 [BDS、LeviLamina 和 DLL 版本](../README.md#安装)，再运行[安装自检](build.md#安装自检)。 |
| 适配器显示 `ready`，旧客户端仍无法加入 | 查看 `dual_transport`。若显示 `loopback_bound`，只有服务器本机可访问副入口。其他设备接入正式版时按[双入口说明](../README.md#开启双入口)设置网卡地址。 |
| 只有某个版本失败 | 对照[协议矩阵](protocol-matrix.md)检查传输方式。若出现 `disabled_by_config`，检查版本组和 `disabledProtocols`。若为 `contract_unavailable`，查找此前的自检错误。 |
| 1.20 实验缺少自检日志 | 核对[构建与环境变量](build.md#120-回环实验)。即使值为回环地址，显式设置 `MAGICSTAR_RAKNET_IPV4` 也会跳过自检。 |

反馈问题时附上服务端和客户端版本、实际入口、最后成功的阶段、复现步骤及脱敏日志。
