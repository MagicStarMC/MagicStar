# F012 同端口双入口验证

目标是同一台 1.26.60.6 BDS 用同一个地址与端口接入 RakNet 和 NetherNet。
第一轮用 2225 对照，再用 26.50.4（2193，RakNet）和 26.70.3（2259，NetherNet）。
截至本次验证，F012 **尚未通过**。没有接入第二个原生监听器。

## 复测

在 Windows x64 的开发环境中使用 clang-cl、llvm-nm、lld-link、xmake 已安装的两套
服务端 SDK 及其依赖、prelink v0.8.8 和两份对应的 bedrockdata。脚本不启动 BDS。
默认只检查导入。在隔离机确认端口空闲后，可加参数测试本机 Winsock。

```powershell
python -B tools/check_native_transport.py --factory-paths --loopback-port 19132 --webrtc-data-port 19134
```

脚本按服务端 manifest 选择头文件和依赖，从编译后的对象中取得实际导入名称。
对预链接生成的库逐项执行强制链接，并交叉核对库成员。发现 SDK 声明变化、
正对照失败或链接结果矛盾时停止。退出 0 只表示测量完成，需查看 unresolved。
直接构造与 SDK 生成的构造转发函数分别测量。测试不加载生成的 PE。

| 独立导入 | LL 26.60.9 / server.17 | LL 26.60.14 / server.21 |
|---|---|---|
| NetworkSystem 构造转发、入站和关闭回调、runEvents | 4/4 | 4/4 |
| ServerNetworkSystem 构造转发、host | 0/2 | 仅 host |
| NetworkSessionOwner 创建会话、NetherNetTransportFactory 创建传输 | 0/2 | 2/2 |
| ServerNetherNetConnector 直接构造、构造转发 | 0/2 | 0/2 |
| RakNetConnector 与 ServerNetherNetConnector 的 host、disconnect 转发 | 0/4 | 4/4 |
| RakNetConnector 与 NetherNetConnector 的 tick、runEvents 转发 | 0/4 | 0/4 |
| 合计 | 4/18 | 11/18 |

转发函数无法单独链接不代表现有实例的虚调用不可用。真正缺失的是服务端创建
第二个受引擎管理的连接器并加入同一个网络系统的能力。两版服务端编译均没有
客户端的 RakNet 构造接口和复合连接器的双初始化接口。26.60.14 的
`src/server/common/ll/api/service/TargetedBedrock.cpp` 在 NetworkSystem 构造时
转交已有 Dependencies，记录实例，析构时清空。Dependencies 提供单个
`unique_ptr<RemoteConnector>`。仅更改 LL 的头文件声明或转发已有回调不能提供
缺失的 BDS 工厂。独立创建第二个 NetworkSystem 也无法满足同一连接表要求。

本地 Winsock 在 127.0.0.1:19132 实测 TCP 与 UDP 同时收发、重复独占绑定失败后
原监听仍可用、连接重建、完整关闭后重绑。没有测试 BDS 握手、身份、WebRTC
数据端口、世界加入或客户端玩法。

## 第二阶段：创建器与生命周期

在相同的两组服务端运行时上加入 `--factory-paths`，另外检查 18 项实际导入。
这是编译和逐项强制链接，不执行任何生成的探针 DLL。

| 额外检查（仅同名的真实导入） | LL 26.60.9 / server.17 | LL 26.60.14 / server.21 |
|---|---|---|
| NetworkSystem 构造、析构、`_sendInternal` | 3/3 | 3/3 |
| NetworkSystem::Dependencies 析构、DedicatedServerInitializerImpl::initializeServer 转发 | 0/2 | 0/2 |
| ServerNetworkSystem::getLocalNetworkId | 0/1 | 1/1 |
| 底层 RakPeer 构造、启动、关闭、接收、释放、断开、完成握手 | 仅构造、关闭 | 仅构造、关闭 |
| 原生 RakNetNetworkPeer 收发转发 | 0/2 | 0/2 |
| NetherNetConnector 基类构造 | 0/1 | 0/1 |
| ServerNetherNetConnector 会话请求和打开回调 | 0/2 | 2/2 |
| 合计 | 5/18 | 8/18 |

两套服务端编译都证明 `NetherNetConnector::_getOrCreatePeer` 不可见；新版它只
在客户端头文件分支。它不是“见得到声明但没链接上”。新版新增的会话处理回调
和第一阶段能链接的 `NetherNetTransportFactory::$createTransport` 不是
带原始身份校验器和回调归属的 ServerNetherNetConnector 创建器。RakPeer 的
构造转发也不能替代 BDS 自己的 RakNetNetworkPeer、调度与回收。缺失的直接
转发不否定合法原生实例上的虚调用；两组结果均不证明可替现有服务端挂载第二实例。

在隔离环境确认空闲后加 `--webrtc-data-port 19134`。这个诊断精确使用
127.0.0.1 上的 TCP 19132、UDP 19132、UDP 19134。各入口实际接收各自的
标记；尝试重复独占绑定后三者仍可用；关闭后均可重绑。本次已复测。19134
用于单独验证 WebRTC 数据端口的 **操作系统** 拓扑，不是本项目的新连接地址；
没有运行 RakNet 或 WebRTC 协议，未验证 BDS、正版认证、加密或同服。
关于 BDS 独立 UDP 数据口的配置，参见
[LeviLamina 26.60.1 变更记录](https://github.com/LiteLDev/LeviLamina/blob/main/CHANGELOG.md#26601---2026-11-05)。

## 第三阶段：正常 C++ 构造与原生启动辅助器

额外加 `--owner-paths`，另测 18 个符号。与 `--factory-paths` 独立，
可同时运行。除了生成的 `$ctor` 等转发，这次用具体不可联网的 C++ 测量类型
实际让编译器引用普通构造和析构。仍只编译、逐项校验并强制链接，不加载生成的 PE。

| 额外检查 | LL 26.60.9 / server.17 | LL 26.60.14 / server.21 |
|---|---|---|
| NetworkSystem 构造转发、NetworkPeer 析构/更新/加密查询转发 | 4/4 | 4/4 |
| RakPeer 的普通 C++ 构造及原生 RakPeerHelper::peerStartup | 2/2 | 2/2 |
| RakPeerHelper 普通构造与内部 startup 转发 | 0/2 | 0/2 |
| RemoteConnector 普通构造、析构及这两项转发 | 0/4 | 0/4 |
| NetworkPeer、Connector、NetworkEnableDisableListener 的虚表查询 | 0/3 | 0/3 |
| RakNetConnector 完成应用握手/获取 IPv4 端口转发 | 0/2 | 仅获取 IPv4 端口 |
| DedicatedServerInitialization::initDedicatedServer | 0/1 | 0/1 |
| 合计 | 6/18 | 7/18 |

可链接的底层构造和 `peerStartup` 给出了继续验证的方向：后者可在真实初始化的
`RakPeerHelper` 上使用有类型的 ConnectionDefinition，不用编造 BDS SDK 中
不透明的 SocketDescriptor。但当前两版都不能正常构造该 helper。也不能用普通
C++ 新建一个真正继承原基类的 wrapper，因为基类的普通 ctor/dtor 均不可链接。
能调某个成员不代表能造出它需要的 owner。不得通过拷贝未知字段、猜测对象布局，
或预先宣布原生握手成功来替代。没有证据表明 NetherNet 启动路径有可重用的原生
RakNet helper，或两条原生入口已经同时归属同一连接表。

另有仅隔离启动的观察实验，和上述编译检查无关：Windows 临时 AppContainer
子进程查验网络能力为零，不使用玩家账号、凭据或现有存档。两种配置的挂载探针
没有取得原生构造或析构回执；看到加载器/世界目录不是通过。进程停止后临时容器
已删除。该结果描述这套离线试验的边界，不证明正常联网的 BDS 没有创建连接器，
也不能验证正版连接。

## 运行时名称查找复核

另运行了 `tools/NativeTransportRuntimePresence.cpp`，通过已安装 PreLoader 的
`pl_resolve_symbol_silent_n` 检查 20 个已知名称；只记录存在与否，**不读、不调**
查询返回的地址。探针要求专用启动标识和零能力的 AppContainer，只能用于一次性
隔离副本，不加入 MagicStar 构建或正式服务器。参与复核的 BDS 程序为固定
1.26.60.6，分别装载已验哈希的 server.17/server.21 运行时数据。

两套运行时的原生 NetworkSystem 和 RakPeer 构造正对照、虚设名称负对照都通过。
实际查到 RakPeerHelper::peerStartup，但两版都查不到 helper 的默认构造、任何
所测 RemoteConnector 基类构造/析构、原生 ServerNetherNetConnector 的两种
构造名称，或客户端 RakNet 连接器和复合连接器的相应构造与初始化。server.21
额外查到 NetworkSessionOwner::createNetworkSession 与
NetherNetTransportFactory::createTransport；它们不证明可以把第二条经过原验
证的连接器注册给同一个 Level 的主动网络系统。已查的名字与编译结果一致；
这不证明游戏里绝无未公开或内联的实现。

零网络权限的原版 BDS 对照在 `online-mode=true` 时不能访问 Minecraft 官方
服务，未能进入可接入状态。隔离探针仅证明符号，不证明监听、正版认证或进入世界。
最终真人验收仍需要**既能正常访问原版认证服务、又只向获授权测试端开放**的
隔离网络；不能关闭正版验证来代替。

## 上游接口请求草稿（未发送）

**Server-side ownership of a second native transport on one BDS NetworkSystem**

For BDS 1.26.60.6 on Windows x64, could the server expose a supported creation and
registration path for both native RakNet and ServerNetherNet connectors on the same
ServerNetworkSystem? The two transports must share one level, admission capacity,
connection callbacks and the engine's original verification and encryption services.
The server should retain its own keys and verification objects.

The preferred interface is an owner-side operation to prepare a secondary native
listener using the existing configured address and port, publish it only after
initialization succeeds, and return an opaque registration handle scoped to this
network system and world generation. It must leave the original listener untouched
on failure. The owner must drive event dispatch and per-peer disconnects for both
connectors, stop accepting on the secondary, drain pending callbacks, then confirm
detachment of that exact registration before unload. Please identify any existing
server API with these guarantees or the matching runtime-data exports and required
owner lifecycle changes. Exposing host() alone cannot create the second connector.

## 解阻后的首测

配置字段 `dualTransport.enabled` 默认为 `false`，旧配置无需迁移。
当前版本关闭时记录 `status=disabled`，请求开启时记录
`status=unavailable reason=no_native_owner primary=unchanged`。两种情况均保留
BDS 原主入口。不会由配置或编译选项推断监听已就绪。格式错误的双传输选项
只禁用该请求，保留已有版本限制和缓存策略。

配置回归使用 Windows C++20 和项目的 nlohmann_json 头文件，编译
`tests/DualTransportConfigTests.cpp` 并传入一个尚不存在的临时目录。

先验证同一进程的两个原生 2225 客户端均能在线认证、同时出生与独立断开，
再运行 2193/2259。交换先后顺序，模拟第二入口端口冲突，确认第一条仍能接入、
停服后双端口可重新独占绑定。使用隔离世界、在线验证和两名获授权玩家。
禁止通过两个服务端共享存档、绕过原生身份校验或复制真实认证材料替代此测试。
