# 28 插件生命周期与沙箱（三期规划）

状态：V1/V2 已完成；V3 为长期项，未排期。V3.0 的 IPC、子进程 supervisor、
AppContainer/package SID ACL 和 shared-memory snapshot 已作为**测试性 spike**落地，
未接默认插件加载，也不构成安全边界。安全评审草案见 `docs/30`。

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

V3.0 spike 已实现：

- `include/hbn/plugin/sandbox_ipc.hpp`：32 字节 frame header、16 MiB payload 上限、
  FNV-1a checksum、hello schema（ABI/session/hash/pid/status）。
- `include/hbn/plugin/sandbox_event_wire.hpp`：有界 typed Log/Heartbeat/Stop/Error
  事件、frame 类型映射和严格递增的 event stream 解码。
- `SandboxCommandQueue`：语法、实体/组件授权回调和命令/字节配额。
- `SandboxWorldApplier`：host 实体句柄映射、组件绑定、`CommandBuffer` 应用。
- `IChildProcess`：Win32 Job Object、挂起启动、绝对路径校验、匿名/命名管道、
  `PROC_THREAD_ATTRIBUTE_HANDLE_LIST`、超时/终止、受限低完整性 token、
  AppContainer profile 和 package SID ACL。
- `ISharedMemory` + `SandboxSnapshot`：命名只读映射、双缓冲、sequence、长度和
  FNV 校验；受限/AppContainer 子进程读取 snapshot 有端到端测试。
- AppContainer 文件 ACL：低完整性 probe 文件在 system-only DACL 下拒绝读取，仅授予
  当前用户仍拒绝（缺 package principal），追加 package SID 读后才允许读取、写入仍
  被拒绝；验证 dual-principal 语义。
- AppContainer 网络：无网络 capability 的 profile 连接宿主 loopback listener 返回
  拒绝或超时；正向 capability/白名单尚未接入。
- 双向 snapshot：宿主写 input snapshot、子进程读取；子进程通过第二块 writable
  shared memory 写 result snapshot，宿主读取并校验哈希/序列。
- Command/event：`SandboxCommandQueue` 校验后的命令编码为 `Command` 帧，子进程解码
  并返回 `Ack`、`Log`、`Heartbeat` 流；`IpcFrameStreamDecoder` 处理分片/多帧。
  `sandbox_event_wire.hpp` 提供带长度上限的 typed `Log`/`Heartbeat`/`Stop`/`Error`
  事件、帧类型映射和严格递增的 `SandboxEventStreamDecoder`；sequence/status/
  payload round-trip 已覆盖，真实 host 生命周期仍未接入。
- 测试：插件 41 个用例/1100 assertions；平台 23 个用例/263 assertions
  （Debug/Release）。sandbox CPU lane 已通过 67 个 CTest。

## 4. 边界与后续

- 默认游戏/编辑器仍走 V1/V2 进程内路径，未加载 V3 子进程。
- 没有真实 `hbn_plugin_host.exe`、完整 host 生命周期、AppContainer 正向网络
  capability、DLL 搜索加固、协议 fuzz 或完整越权 fixture；input/result snapshot、
  queued command/ack + typed event stream 与文件 ACL、无 capability 网络拒绝已有测试。
- 受限 token 仅 `DISABLE_MAX_PRIVILEGE` + low IL；未加 restricting SID，管理员组
  SID 清理和 AppContainer 网络 capability/完整文件权限仍需硬化。
- 命名管道 `closeInput()` 不提供半关闭；真实 host 仍需命令回执、错误通道和
  Sticky 状态同步。
- D009 仍保持 V1/V2 兼容；D042 规定 V3 必须单独安全评审和验收，不能把 V1/V2
  包装成安全沙箱。
