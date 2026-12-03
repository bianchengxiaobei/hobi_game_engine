# 30 进程外 Mod 沙箱安全评审（V3 立项输入）

状态：评审草案，未批准实施。2026-12-02。V3.0 的 IPC、子进程 supervisor、
AppContainer/package SID ACL、shared-memory snapshot、正式 `hbn_plugin_host`、
host controller、资产命令桥、网络 capability allowlist 和显式 game/editor 接线
已落地；默认插件加载仍走 V1/V2，也不构成安全边界。

## 1. 结论

V3 面向不可信 Mod，不能把 V1/V2 进程内隔离包装成安全沙箱。推荐：

1. 不可信插件进入独立子进程，宿主绝不 `LoadLibrary` 不可信 DLL。
2. 默认一个不可信插件一个子进程；可信插件继续走 V1/V2。
3. 宿主是实体、组件、资产、渲染、文件和网络的唯一权威；子进程只返回有界命令/快照。
4. IPC 使用命名管道传命令/事件、共享内存传 POD snapshot；所有句柄、长度、类型和
   实体 ID 由宿主校验，禁止指针、STL/entt 类型跨边界。
5. Windows 首批；其他平台返回 unsupported，不承诺运行时沙箱。
6. 未完成隔离能力、越权 fixture 和评审前，不得在 UI/文档宣称“安全沙箱”。

建议阶段：

| 阶段 | 范围 | 当前状态 |
|---|---|---|
| V3.0 协议/子进程 | IPC 编解码、hello、Job Object、单插件一进程、宿主校验队列、World applier、双向 component snapshot、正式 host 与生命周期 | 已落地，见第 5 节 |
| V3.1 隔离加固 | AppContainer 文件 ACL（已测 dual-principal）、plugin host AppContainer 路径、无 capability 网络拒绝、网络 capability/白名单、DLL 搜索加固、越权 fixture | 文件 ACL、AppContainer host、网络拒绝/正向 capability、DLL 搜索限制、插件路径/插件根目录/资产根目录白名单、writable snapshot low label 和 deterministic protocol fuzz corpus 已测；restricting SID 和完整越权 fixture 未完成 |
| V3.2 集成 | 真实 plugin host、完整事件语义、编辑器/游戏接线 | 正式 `hbn_plugin_host` + host controller + `SandboxPluginRuntime` + 资产命令桥已落地；game/editor `--sandbox-plugin` smoke 已通过，PIE 和组件自动注册仍未接入 |

## 2. 威胁模型

- 信任边界：宿主可信；Mod 代码、Manifest、资产和共享内存内容不可信。
- 防护目标：宿主内存/实体/渲染/文件/网络不被越权访问；插件崩溃、卡死或异常不能
  拖垮宿主；协议不能因畸形长度/版本/序列导致越界或无限等待。
- 不承诺：Windows/内核/虚拟化 0-day、反作弊、完整市场审核后台、渲染 pass
  扩展、C# 脚本或资产管线整体进程化。

## 3. 架构与约束

- 实体增删/组件修改必须经宿主 `CommandBuffer`；插件不能直接持 entt 类型。
- 宿主为插件分配实体句柄；子进程只能引用已授权句柄。
- 控制/事件：命名管道；大块 POD：共享内存双缓冲、sequence、长度和校验。
- 管道/共享内存名字随机生成；ACL 只允许宿主、SYSTEM 和对应 AppContainer package
  SID；禁止全局可写。
- 共享内存只传 POD；不得出现 `std::string`、`std::vector`、entt 类型、函数指针或
  宿主堆指针。
- 子进程固定 DLL 搜索路径；插件路径 canonicalize，拒绝 `..`、UNC/设备路径和
  重解析点逃逸；配置 `--plugin-root` 时，插件文件必须落在至少一个 canonical
  root 内，runtime 在启动 host 前也会做同样的前缀校验。
- 子进程使用 Job Object kill-on-close/active-process-limit；宿主超时终止整个 Job。

## 4. Windows 隔离

- 受限 token：`CreateRestrictedToken(DISABLE_MAX_PRIVILEGE)` + low integrity token +
  `CreateProcessAsUserW`；低 IL 主要限制写，不作为机密性边界。
- AppContainer：`CreateAppContainerProfile` + `PROC_THREAD_ATTRIBUTE_SECURITY_CAPABILITIES`；
  package SID 只授予必要的 IPC 对象和文件对象，默认无网络 capability。AppContainer
  访问是 dual-principal：文件/对象 DACL 必须同时允许当前用户（或组）和 package SID。
- 管道：显式 DACL（当前用户、SYSTEM、package SID）+ low mandatory label；
  `PROC_THREAD_ATTRIBUTE_HANDLE_LIST` 只继承需要的句柄。
- 共享内存：input 映射只读 DACL + package SID；result 映射单独授予 child 读写，
  input 子进程只映射 `FILE_MAP_READ`。
- 文件 ACL 测试：AppContainer helper 创建低完整性 probe 文件；system-only DACL 拒绝
  读取，仅当前用户 ACL 仍拒绝（缺 package principal），追加 package SID 读后才允许
  读取、写入仍被拒绝。
- 网络测试：无网络 capability 的 AppContainer 对宿主 loopback listener 发起非阻塞
  connect，返回 access denied/不可达/超时；`internetClient` 白名单 capability 已注入
  profile/child token 并通过 token capability 查询验证。按主机名/IP 的细粒度白名单
  仍不存在。
- 当前未做：restricting SID、完整越权 fixture、libFuzzer/CI 长跑 fuzz。已加入
  deterministic protocol fuzz corpus（IPC frame/stream、command、component
  snapshot）。child host 已用 `SetDefaultDllDirectories` 去掉当前目录搜索，并通过
  `AddDllDirectory` 只加入插件目录；插件路径已拒绝 relative/UNC/traversal 并做
  canonical/regular-file/重解析点校验；runtime 和 host 均可用
  `--plugin-root`/allowed roots 限制插件目录。writable result snapshot 设置 low
  mandatory label，命名管道 `closeInput()` 仍没有半关闭语义。

## 5. 已落地实现

- IPC：frame 编解码、malformed header/长度/checksum/流式解码、hello
  ABI/hash/session/process/status 校验。
- `SandboxCommandQueue`：命令语法、实体/组件授权回调和命令/字节配额。
- `SandboxWorldApplier`：host 实体句柄、组件绑定、`CommandBuffer` 顺序。
- 平台：Win32 Job Object、挂起启动、绝对路径、匿名/命名管道、受限低完整性 token、
  AppContainer profile/package SID ACL、文件 dual-principal ACL、无 capability
  网络拒绝、超时/终止。
- 共享内存：`ISharedMemory` 命名只读映射；`SandboxSnapshot` 双缓冲、seqlock、
  长度和 FNV 校验；input snapshot 由宿主写、子进程读，result snapshot 由受限
  AppContainer 子进程写、宿主读；两侧均有端到端测试。`SandboxComponentSnapshot`
  在每帧编码有界 entity/type 组件状态，宿主写 input、子进程写 result，并校验
  entity/type 授权和组件大小。
- 命令/事件：宿主用 `SandboxCommandQueue` 校验命令后编码为 framed `Command`；子进程
  解码并返回 `Ack`、typed `Log`/`Heartbeat`/`Stop`/`Error`；`IpcFrameStreamDecoder`
  处理分片/多帧，`SandboxEventStreamDecoder` 校验事件帧类型和严格递增序号；
  `SandboxHostSession` 封装宿主侧启动、hello、command/ack 和 event 路由。
  正式 `hbn_plugin_host` 已加载 hello DLL，HostApi 实体/组件写操作经
  command/ack 交给宿主 `SandboxWorldApplier`，`Ack` 携带 entity handle；组件读取
  通过每帧 input snapshot 更新 child 本地镜像，system 运行后的 result snapshot
  由宿主校验并回写 World。同一 host 在 AppContainer 下加载真实 DLL、走
  command/ack 和双向 snapshot 的路径也已有端到端测试；child host 用
  `SetDefaultDllDirectories` 限制默认搜索目录，并通过 `AddDllDirectory` 只加入
  插件目录；插件路径先拒绝 relative/UNC/traversal，再 canonicalize 并校验
  regular file/重解析点（UTF-8 路径）。`SandboxPluginRuntimeConfig::allowedPluginRoots`
  和 host 的重复 `--plugin-root` 对 canonical root 做前缀校验；未配置 root 时保持
  兼容。`SandboxHostController` 覆盖 stop/timeout/terminate/restart 和 child
  崩溃检测；`SandboxPluginRuntime` 负责 attach、逐帧 snapshot/command 路由和
  stop；game/editor 通过显式 `--sandbox-plugin=`、`--sandbox-plugin-root=` 接线。
- 资产：`SandboxAssetBridge` 处理 load/release/register-type，校验 UTF-8 location、
  配额、重复类型、授权句柄和 backend resolved path 的 allowed roots。
- 协议 fuzz：deterministic corpus 对 IPC frame/stream、command、component snapshot
  做随机字节和有效帧变异，校验解码器返回的 consumed/payload 边界与条目配额。
- 测试：插件 50 个用例/1835 assertions；平台 35 个用例/533 assertions
  （Debug/Release）。sandbox CPU lane 已通过 88 个 CTest；game/editor 各有一个
  `hbn_slow_plugin` sandbox smoke。

## 6. 待决项

- V3 是否始终启用 AppContainer；与插件 DLL/VC 运行时不兼容时的降级策略。
- 按主机名的网络白名单、签名和哈希门槛、插件市场审核范围；插件根目录白名单已落地。
- 实体 ID 分配/回收、快照范围、事件版本/资产事件语义、child 组件注册自动绑定。
- 崩溃后 World 清理、自动重启策略、Sticky 状态恢复；UI 展示的隔离级别。
- libFuzzer/CI 长跑协议 fuzz、越权 fixture、ACL 审计和 CI 门禁；
  deterministic fuzz corpus 已加入单元测试。

## 7. 参考

- `docs/28-plugin-lifecycle.md`：V1/V2/V3 范围和 HostApi 语义。
- `docs/11-platform-build-deps.md`：Windows 运行时与平台层约束。
- `docs/17-testing-and-perf.md`：插件/平台测试和 CI。
- `docs/01-decisions.md` D009/D042：双轨插件与三期边界。
