# 28 插件生命周期与沙箱（三期规划）

状态：V1/V2 已完成；V3 为长期项，未排期。V3.0 的 IPC、子进程 supervisor、
AppContainer/package SID ACL、shared-memory snapshot、正式 `hbn_plugin_host`、
host controller 生命周期、资产命令桥、网络 capability allowlist，以及游戏/编辑器
显式 sandbox 加载接线已落地；默认插件加载仍走 V1/V2，不构成安全边界。安全评审
草案见 `docs/30`。

## 1. V1 生命周期

- `PluginLibraryCache` 管理进程级 DLL 缓存；`PluginManager` 管理每个 World 的多插件、
  依赖拓扑、状态和统计。
- `PluginHost` 提供 `HbnHostApiV1`、组件/资产类型注册、实体创建和系统查询。
- 帧边界 `beginFrame/endFrame`、quiesce、卸载/热重载、PIE suspend/resume 和
  `shutdown(keepLibraries)`。
- 游戏支持 `--plugin=`/`--plugin-manifest=`/`--no-plugins`；编辑器 Plugins 面板可查看
  状态、错误、配额、hostRefs/stickyRef 和泄漏报告。
- V1 面向可信插件；插件仍在宿主进程内运行，不是安全沙箱。

## 2. V2 硬化

- 主线程校验；C++ 异常和 SEH 包裹；失败插件停止系统。
- 实体/组件类型/组件字节/资产类型配额；系统看门狗与超预算计数。
- 泄漏统计、detach 后 quarantine、hostRefs/stickyRef 报告。
- 共享 DLL 的 reload busy 语义：仍有 World 引用时禁用插件，不静默复用旧 DLL。
- 30 分钟 soak、按类型分配快照和 100 次热重载已覆盖。
- `hbn.plugin.*` 24 个 V1/V2 用例通过；插件不能在 worker 线程访问 entt/HostApi。

## 3. V3 进程外 Mod 沙箱

目标：一个不可信插件一个子进程；宿主是实体、组件、资产、文件和网络的唯一权威；
子进程只执行插件并返回有界命令/快照。Windows 首批，Linux/macOS 先显式
unsupported。

V3.0 已实现：

- `include/hbn/plugin/sandbox_ipc.hpp`：32 字节 frame header、16 MiB payload 上限、
  FNV-1a checksum、hello schema（ABI/session/hash/pid/status）。
- `include/hbn/plugin/sandbox_event_wire.hpp`：有界 typed Log/Heartbeat/Stop/Error
  事件、frame 类型映射和严格递增的 event stream 解码。
- `include/hbn/plugin/sandbox_host_session.hpp`：宿主侧子进程启动、hello 握手、
  command/ack 发送、typed event 路由和退出等待。
- `include/hbn/plugin/sandbox_path.hpp`：拒绝 relative/UNC/traversal，canonicalize
  并校验 regular file 与 Windows 重解析点（UTF-8 路径）；插件 DLL 和 root 目录
  均按 canonical path 做前缀校验。
- `include/hbn/plugin/sandbox_host_process.hpp` + `src/plugin/sandbox_host_process.cpp`：
  正式 `hbn_plugin_host.exe` 的 child 入口，加载 hello/真实插件 DLL；支持
  `--plugin-root` 重复参数，插件路径必须落在至少一个 canonical root 内，且这些
  root 会加入 `AddDllDirectory` 供插件依赖 DLL 搜索；host 校验组件描述的
  struct_size、size 上限、alignment 和类型数量，并校验资产类型/system 描述的
  struct_size 与 system 数量，拒绝畸形注册；HostApi 的
  create/destroy/add/set/remove 经 command/ack 交给父进程 `SandboxWorldApplier`，
  每帧用 input/result component snapshot 同步子进程本地镜像。
- `include/hbn/plugin/sandbox_host_controller.hpp` + `src/plugin/sandbox_host_controller.cpp`：
  宿主侧生命周期状态机，封装 start/stop/timeout/terminate/restart、stop 期间命令
  回执、崩溃检测和退出码。
- `SandboxCommandQueue`：语法、实体/组件授权回调和命令/字节配额。
- `SandboxWorldApplier`：host 实体句柄映射、组件绑定、`CommandBuffer` 应用。
- `IChildProcess`：Win32 Job Object、挂起启动、绝对路径校验、匿名/命名管道、
  `PROC_THREAD_ATTRIBUTE_HANDLE_LIST`、超时/终止、受限低完整性 token、
  AppContainer profile 和 package SID ACL。
- `ISharedMemory` + `SandboxSnapshot`：命名只读映射、双缓冲、sequence、长度和
  FNV 校验；受限/AppContainer 子进程读取 snapshot 有端到端测试。
- `SandboxComponentSnapshot`：有界 entity/type POD 状态编码；宿主每帧写 input，
  子进程在 system 前应用、system 后写 result，宿主校验授权和大小后回写 World。
- AppContainer 文件 ACL：低完整性 probe 文件在 system-only DACL 下拒绝读取，仅授予
  当前用户仍拒绝（缺 package principal），追加 package SID 读后才允许读取、写入仍
  被拒绝；验证 dual-principal 语义。
- AppContainer 网络：`ChildProcessDesc::networkCapabilities` 只接受
  `internetClient`/`internetClientServer`/`privateNetworkClientServer` 三个白名单值，
  通过 `DeriveCapabilitySidsFromName` 注入 profile 和 child token；无网络 capability
  的 profile 连接宿主 loopback listener 返回拒绝或超时，正向 capability 已在 child
  token 上验证。任意自由字符串 capability 不进入平台层。
- 双向 snapshot：宿主写 input snapshot、子进程读取；子进程通过第二块 writable
  shared memory 写 result snapshot，宿主读取并校验哈希/序列。writable result
  mapping 设置 low mandatory label，使 restricted low-IL child 也能写回。
- Command/event：`SandboxCommandQueue` 校验后的命令编码为 `Command` 帧，子进程解码
  并返回 `Ack`、`Log`、`Heartbeat` 流；`IpcFrameStreamDecoder` 处理分片/多帧。
  `sandbox_event_wire.hpp` 提供带长度上限的 typed `Log`/`Heartbeat`/`Stop`/`Error`
  事件、帧类型映射和严格递增的 `SandboxEventStreamDecoder`。
  `SandboxHostSession` 已封装启动、hello、command/ack、event 路由和退出等待；
  正式 `hbn_plugin_host` 已把 hello 插件的实体/组件 HostApi 调用经
  `SandboxCommand`/`Ack` 交给宿主 `SandboxWorldApplier`；`Ack` 现携带宿主分配的
  entity handle；`SandboxComponentSnapshot` 在每帧同步宿主 input 与子进程 result
  组件状态；AppContainer 下加载真实 hello DLL、command/ack 和双向 snapshot 也有
  端到端测试。child host 通过 `SetDefaultDllDirectories` 去掉 cwd 搜索并只加入
  插件目录，插件路径拒绝 relative/UNC/traversal 并校验 canonical/regular-file/
  重解析点。`SandboxHostController` 已覆盖正常 stop、超时强制 terminate、重启和
  child 崩溃检测。
- 资产命令桥：`SandboxAssetBridge` 处理 `LoadAsset`/`ReleaseAsset`/
  `RegisterAssetType`，校验 UTF-8 location、数量配额、重复类型和授权句柄；
  `SandboxAssetBackend` 由宿主注入，load 返回的 resolved path 必须落在
  allowed roots 内。game/editor 的资产 backend 通过 `AssetService::find` 解析
  地址并拒绝空/越界路径。
- 加载接线：`SandboxPluginRuntime` 组合 controller、World applier、asset bridge、
  input/result snapshot，负责 attach、逐帧 tick、stop 和 component binding；
  game/editor 新增 `--sandbox-plugin=`、`--sandbox-plugin-root=`、
  `--sandbox-asset-root=`、`--sandbox-appcontainer`、`--sandbox-network=`、
  `--sandbox-host=`，并在构建时把 `hbn_plugin_host.exe` 复制到应用目录。默认
  `--plugin=` 仍走 V1/V2；sandbox 路径只显式启用，editor PIE 仍使用进程内插件。
  editor 插件面板的 load/unload/reload/setEnabled 对 sandbox 条目按名称或路径路由到
  `stop()`/`restart()`。
- 越权 fixture：`hbn_unauthorized_plugin` 在真实 child host 中尝试向未授权 entity
  写/读/移除组件、销毁非法 entity、释放非法 asset 和加载 allowed roots 之外的资产；
  同时走通授权 entity 的 create/add/get/remove/destroy 生命周期，所有越权操作被拒绝
  后 attach 才成功。
- 生命周期清理：`SandboxHostSession` 把 child 管道 EOF 视为读取结束，避免崩溃的
  host 让 stop 无限等待；`SandboxPluginRuntime` 在 stop/terminate/attach 失败时
  通过 `SandboxWorldApplier::releaseOwnedEntities()` 销毁插件拥有的实体并 flush
  World，detach 抛异常的 fixture 也覆盖该路径。
- 日志转发：`SandboxPluginRuntimeConfig::logSink` 在 attach 和每帧 tick 期间转发
  `SandboxLogEvent`；error/fatal 日志同时写入 `lastError()`。game 已接入 `HBN_LOG_*`，
  editor 已接入 `stderr` 的 `[sandbox:<level>]` 输出。
- 内容校验：`expectedPluginSha256` 非空时，runtime 在启动前计算插件文件 SHA-256；
  格式非法或摘要不匹配直接拒绝启动，摘要比较大小写不敏感。
- 测试：插件 50 个用例/1835 assertions；平台 42 个用例/574 assertions
  （Debug/Release）。sandbox CPU lane 已通过 95 个 CTest；游戏/编辑器各有一个
  `hbn_slow_plugin` sandbox smoke。

## 4. 边界与后续

- 默认插件路径仍是 V1/V2 进程内；只有显式 `--sandbox-plugin=` 才启动 V3 child。
- 尚无 libFuzzer/CI 长跑 fuzz、完整越权矩阵、Sticky 状态同步和持久化插件状态；
  已加入 deterministic protocol fuzz corpus（IPC/command/snapshot）和 unauthorized
  entity/asset fixture，组件需要在宿主侧提供 `SandboxComponentBinding`，目前未从
  child 的组件注册自动生成。
- 受限 token 仅 `DISABLE_MAX_PRIVILEGE` + low IL；未加 restricting SID，管理员组
  SID 清理和完整文件权限仍需硬化。AppContainer 网络 capability 白名单已接入，
  但按主机名/IP 的细粒度网络白名单仍不存在。
- 插件 DLL 允许根目录白名单已由 runtime/host 双重校验；未配置 root 时保持兼容
  （不限制插件目录），部署时应显式传入 `--sandbox-plugin-root=`。
- 命名管道 `closeInput()` 不提供半关闭；正式 host 已支持 Stop/Ack 和错误事件；
  child 管道 EOF 现在会结束读取。崩溃后的插件实体已在 stop/terminate 路径清理，
  `SandboxPluginRuntime::restart()` 可在 child 崩溃后重新启动；
  `autoRestartAttempts` 可在 `beginFrame` 检测到 crash 后透明重启并返回成功，
  超过预算后返回失败；退避、跨会话恢复和 Sticky 状态仍未实现。
- editor PIE 仍使用进程内 `PluginManager`；sandbox 仅接 editorWorld。
- D009 仍保持 V1/V2 兼容；D042 规定 V3 必须单独安全评审和验收，不能把 V1/V2
  包装成安全沙箱。
