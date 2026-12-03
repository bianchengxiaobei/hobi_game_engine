# 43 性能与调试工具链（P0）：Profiler、Debug Draw、CVar/Console、帧调试

> 状态：需求与实施规划（2026-12-03）；D049 已登记；DBG-001..004 已实现，其余任务未实现。
> 后续按本文 `DBG-*` 任务逐项落地，每完成一项更新状态、实现证据与测试记录。
> 关联：`docs/01-decisions.md`、`docs/02-architecture.md`、`docs/03-modules-and-plugins.md`、
> `docs/05-rendering.md`、`docs/10-editor.md`、`docs/17-testing-and-perf.md`、
> `docs/21-script-api.md`、`docs/22-editor-manual.md`。
> 上游/下游：`ecs-graphics`、`hdrp-bgfx`（仅允许 D049 记录的有界修改）。

## 0. 结论与阅读方式

本阶段的 P0 工具链不是重做 Tracy，而是在现有 Tracy zone 之上补一条**引擎内可查询、可在编辑器与游戏内直接使用**的调试链：

1. 引擎自己的 `FrameProfiler` 环形缓冲，支撑编辑器 Profiler 窗口与多帧连续时间线；
2. 世界空间 `DebugDraw`，原生 C++ 与 C# 都可调用，双渲染后端输出；
3. 运行时 `CvarRegistry` + `ConsoleService`，编辑器 Console 可输入命令，游戏内可用 `~` 打开 ImGui 控制台；
4. RenderDoc 帧捕获入口与两种后端的 pass marker，PIX 通过 marker 暴露，捕获由外部工具触发；
5. 以上能力均可在关闭/缺失依赖时显式降级，不影响 `hbn_min`、模块关闭矩阵和现有 golden。

本文是后续实现的唯一任务清单。执行顺序以第 8 节的里程碑与依赖为准；任何接口/行为变更必须同步更新本文与 `docs/01-decisions.md`。

## 1. 现状核实（2026-12-03）

| 能力 | 当前实现 | 缺口 |
|---|---|---|
| Tracy zone | `FrameLoop::step`、`World::runFrame`、`SystemScheduler::run`、`AssetService`、`RenderDevice`、UI 已有 zone；`hbn::profile::tracyEnabled()` 控制开关 | 进程内无法查询历史；没有自己的帧历史与 scope 时间线 |
| 帧统计 | 编辑器 `refreshStats()` 拼一行文本；`RenderFrameStats` 只有实例/批次等字段 | 缺 CPU/GPU 时间、draw call、显存/RT 内存、历史曲线 |
| 编辑器 Console | `EditorConsole` 有界日志；Console tab 只显示文本；编译/打包输出会写入 | 无命令输入、历史、补全、CVar、Undo 桥接 |
| 运行时命令 | `EditorCommandService` 已支持 entity/component 命令；`hobi_cli` 有独立命令层 | 无运行时命令注册、无游戏内控制台、无 CVar |
| Debug Draw | 只有 ImGui 2D gizmo（2D 物理/AI 路径）与 renderer wireframe 开关 | 无世界空间 line/sphere/box；无深度测试选项；无 C# API |
| 帧调试 | renderer DebugUI 只检测 `renderdoc.dll` 并打印 F11 日志；RenderGraph 设置 view name | 无引擎级 capture；无 pass marker；无统一入口 |
| 可复用基础 | renderer 已有 `ExternalVfxPass`/`ExternalVideoPass`；`UiRenderer` 已有内嵌 shader 产物模式 | 可沿用外部 pass 与内嵌 shader 模式实现 Debug Draw |

关键代码位置：

- `src/app/frame_loop.cpp:84`：帧循环与 Tracy zone。
- `src/world/world.cpp:44`：`World::runFrame/endFrame`。
- `src/world/system_scheduler.cpp:162`：系统遍历；当前快照只存 id/function，未存名称。
- `src/render/render_device.cpp:660`：`RenderDevice::render`；`:730` 的 `bgfx::frame()` 与 `:734` 的诊断采集。
- `include/hbn/render/render_device.hpp:83`：`RenderFrameStats`。
- `editor/main.cpp:5017`：编辑器统计文本；`:10994`：Console tab；`:10437`：主菜单/停靠布局。
- `include/hbn/editor/editor_command_service.hpp` 与 `src/editor/editor_command_service.cpp:3229`：现有场景命令层。
- `include/hbn/editor/editor_scene_snapshot.hpp`：命令前后快照与 Undo 基础。
- `src/core/log.cpp:181`：当前单 sink 日志路径。
- ecs-graphics `renderer/src/render/passes/forward_renderer.cpp:9002`：External VFX pass 参考实现。

## 2. 目标、非目标与成功标准

### 2.1 目标

1. 编辑器打开 Profiler 窗口即可看到最近帧的 CPU/GPU/内存曲线、选中帧的连续多帧 scope 时间线、热点表。
2. 任意原生系统/模块可调用 `DebugDraw::line/sphere/ray/box`，编辑器与游戏都可显示；C# 脚本可调用 `Debug.Line/Sphere`。
3. 引擎提供 CVar 与命令注册；编辑器 Console 可执行运行时命令和场景命令；游戏窗口模式可用 `~` 打开 ImGui 控制台。
4. 编辑器/游戏可通过统一入口触发 RenderDoc 捕获；两个渲染后端的 RenderGraph pass 都有 marker，PIX/RenderDoc 捕获可读。
5. 所有采集/绘制能力在关闭、无渲染器、无 RenderDoc、无输入后端时明确降级，不破坏现有构建与 golden。

### 2.2 非目标

- 不做 Tracy 替代品；不实现远程 Profiler、网络 console、多机采集。
- P0 不做 worker 线程分道时间线；`FrameProfiler` 只记录主线程，结构上为后续 thread lane 留字段但不验收。
- P0 不做逐 pass GPU 硬件计时；GPU 只有整帧耗时与 capture marker。逐 pass GPU 时间仍由 RenderDoc/Tracy GPU 侧查看。
- 不做完整 draw call 检查器/帧回放器；帧调试入口以 RenderDoc 捕获为主。
- 不做 PIX 程序化 capture；PIX 只保证 marker 可见，capture 由 PIX/WinPixEventRuntime 外部触发。
- 不把游戏控制台做成发布版默认功能；发布版默认关闭，需 `--console` 或 CVar 显式开启。
- 不改 Parcel 组件 schema；Debug Draw 是运行时绘制命令，不进入场景/Prefab 序列化。
- 不改变 D001（单 World）、D020（CommandBuffer）、D021（顺序调度）。

### 2.3 成功标准

| 编号 | 标准 | 证据 |
|---|---|---|
| S1 | 编辑器 Profiler 显示 300 帧 CPU/GPU/内存历史 | `hbn.editor.shell_smoke` + 单测 + 手工截图 |
| S2 | 多帧连续时间线可缩放/平移/过滤，选中帧有热点表 | `hbn.editor.profiler_model` 单测 + 手工验证 |
| S3 | 原生 Debug Draw 在 ecs-graphics 与 hdrp-bgfx 的 D3D11（及 ecs Vulkan）出图 | 新增 debug draw golden |
| S4 | C# `Debug.Line/Sphere` 能进入当前 World 的 DebugDraw | managed 集成测试 + `HostApiV1` 版本测试 |
| S5 | 编辑器 Console 能执行 CVar/运行时命令和 entity/component 命令，写命令进 Undo | `hbn.editor.console_commands` |
| S6 | 游戏窗口模式 `~` 打开控制台，输入不穿透玩法 | 游戏控制台 smoke + `--console-exec` |
| S7 | RenderDoc 存在时可捕获下一帧；不存在时按钮禁用/返回错误 | capture 单测 + 手工 RenderDoc |
| S8 | 两个 renderer 的 pass marker 在捕获中可读；关闭时现有 golden 0-diff | patch 验证 + render 回归 |
| S9 | Profiler/Console/Debug Draw 关闭时开销低于预算；`hbn_min` 不受影响 | 性能记录 + 构建矩阵 |

## 3. 架构与模块边界

```text
editor / game
  ├─ EditorCommandService ──┐
  ├─ hbn::diagnostics::ConsoleService + CvarRegistry
  ├─ hbn::profile::FrameProfiler（core；主线程环形缓冲）
  └─ hbn::render::DebugDraw（World ctx 中的逐帧命令队列）
            │
            ▼
      hbn_render::RenderDevice
        ├─ 从 bgfx::getStats() 采样 GPU ms/draw call/texture+RT 内存
        ├─ 采样 process working set
        ├─ DebugDraw → 内嵌 line shader → External Debug Pass
        └─ RenderDoc capture / GPU marker
            │
            ▼
ecs-graphics / hdrp-bgfx ForwardRenderer
  ├─ External Debug Pass（postprocess 之后、present 之前）
  └─ RenderGraph 逐 pass marker
```

模块与依赖：

| 归属 | 内容 | 依赖约束 |
|---|---|---|
| `hbn_core` | `FrameProfiler`、scope 宏、log 多 sink | 不依赖 renderer/platform 具体类型 |
| `hbn_platform` | `ProcessMemoryStats` | Win32 实现；cocoa/x11 先返回 0 |
| `hbn_diagnostics` | `CvarRegistry`、`ConsoleService` | 公共头不暴露 ImGui/bgfx/entt |
| `hbn_render` | `DebugDraw` 队列、GPU 渲染、`RenderFrameStats` 扩展、RenderDoc capture | 公共头只含 `hbn` 数学/POD；bgfx/RenderDoc 只进 `.cpp` |
| `hbn_editor` | Profiler 窗口、Console 命令输入、EditorCommandService 桥接 | 通过 `hbn_diagnostics` 使用模型；ImGui 只在 editor 可执行/私有实现 |
| `game` | 游戏内控制台、CVar 注册、输入桥接、`--console-exec` | 控制台 UI 使用 `hbg::DebugUI`，无 renderer 时不编译该路径 |
| renderer fork | External Debug Pass、pass marker | 仅这两个有界改动；记录 patch，不改其他渲染行为 |

生命周期与线程：

- `FrameProfiler` 只在主线程写入；`beginFrame/endFrame` 由编辑器/游戏主循环调用。
- `DebugDraw` 命令只在主线程入队；`RenderDevice::render` 在主线程消费；过期时间使用 `steady_clock`，不依赖游戏 TimeService。
- `ConsoleService` 命令执行只在主线程；日志 sink 可从 worker 线程进入，输出缓冲必须线程安全。
- `CvarRegistry` 只允许主线程读写；监听器在主线程触发。
- `RenderDevice` 与 RenderDoc capture 只在渲染主线程调用；编辑器/游戏按钮只设置请求标志。

## 4. FrameProfiler 设计

### 4.1 数据模型

新增 `include/hbn/core/frame_profiler.hpp` 与 `src/core/frame_profiler.cpp`：

```cpp
namespace hbn::profile {

enum class ProfileCategory : std::uint8_t {
    Frame, World, Render, Asset, Script, Physics, Audio, UI, Editor, Debug
};

struct ProfileScopeSample {
    char name[48] = {};
    float startMs = 0.0f;
    float endMs = -1.0f;
    ProfileCategory category = ProfileCategory::Frame;
    std::uint8_t depth = 0;
    bool incomplete = false;
};

struct FrameExternalStats {
    double gpuFrameMs = 0.0;
    std::uint32_t drawCalls = 0;
    std::uint32_t computeCalls = 0;
    std::uint64_t textureBytes = 0;
    std::uint64_t renderTargetBytes = 0;
    std::uint64_t processWorkingSetBytes = 0;
    std::uint64_t assetHandles = 0;
    std::uint64_t entityCount = 0;
};

struct ProfileFrame {
    std::uint64_t frameIndex = 0;
    double absoluteStartMs = 0.0;
    float cpuTotalMs = 0.0f;
    double gpuMs = 0.0;
    FrameExternalStats external;
    std::array<ProfileScopeSample, 192> scopes{};
    std::uint16_t scopeCount = 0;
    std::uint16_t droppedScopes = 0;
};

class FrameProfiler {
  public:
    class FrameRange {
      public:
        std::size_t size() const noexcept;
        bool empty() const noexcept;
        const ProfileFrame& operator[](std::size_t index) const noexcept;
        // 支持 range-for；迭代顺序为从旧到新。
    };

    void beginFrame(std::uint64_t frameIndex) noexcept;
    void endFrame(const FrameExternalStats& stats = {}) noexcept;
    ScopeToken beginScope(std::string_view name, ProfileCategory category) noexcept;
    void endScope(ScopeToken token) noexcept;
    void setEnabled(bool enabled) noexcept;
    bool enabled() const noexcept;
    void clear() noexcept;
    FrameRange frames() const noexcept;
};

void setActiveFrameProfiler(FrameProfiler* profiler) noexcept;
FrameProfiler* activeFrameProfiler() noexcept;

} // namespace hbn::profile
```

- 默认环形容量 300 帧，每帧最多 192 个 scope；名称截断到 47 字节并保证 NUL 结尾。
- scope 只记录开始/结束，深度由 RAII token 维护；未结束的 scope 在 `endFrame` 以帧结束时间收尾并置 `incomplete=true`。
- 禁用时 `beginScope/endScope` 只做一次指针与开关检查，不分配内存；`clear()` 不清空活动 profiler。
- `absoluteStartMs` 以 profiler 构造时的 `steady_clock` 为基准，用于多帧 timeline。
- `frames()` 返回按时间顺序的只读 `FrameRange`（支持 `size()`、`operator[]` 和 range-for）；环形内部可以覆盖，UI 必须持有 `FrameProfiler&` 并在同帧读取。

宏：

```cpp
#define HBN_PROFILE_SCOPE(name, category) \
    ::hbn::profile::ScopedProfile HBN_PROFILE_CONCAT(hbnProfileScope_, __LINE__)( \
        (name), (category))
```

宏只在编译进目标时使用；不允许在 worker 线程写 `FrameProfiler`。

### 4.2 埋点范围

| 位置 | scope |
|---|---|
| `FrameLoop::step` | `FrameLoop::poll`、`FrameLoop::input`、`FrameLoop::world`、`FrameLoop::present`、整帧 |
| `World::runFrame` | 每个 `FramePhase` 名称 |
| `SystemScheduler::run` | 每个 system 名称（需要把名称加入 `runSnapshot_`） |
| `RenderDevice::render` | `RenderDevice::render`、`RenderSubmit`、`Present` |
| `AssetService::update/load` | `AssetService::update`、`AssetService::load` |
| `UiService` | UI update/render 关键段 |
| 编辑器主循环 | `syncEditorScene`、`editor.ui`、PIE step、`device.render` |
| 游戏主循环 | 框架、输入、世界、控制台、渲染 |

`FrameLoop` 持有自己的 `FrameProfiler`，每个 `step()` 调用 `beginFrame/endFrame` 并暴露 `profiler()`；编辑器主循环的 profiler 与窗口在 DBG-004 接入。

同时保留现有 Tracy zone；新增 `TracyPlot`：`Render/GPU ms`、`Render/CPU ms`、`Memory/WorkingSet`、`Memory/Texture`、`Memory/RenderTarget`、`Render/DrawCalls`。

### 4.3 RenderFrameStats 与内存

扩展 `include/hbn/render/render_device.hpp` 的 `RenderFrameStats`：

```cpp
double cpuSubmitMs = 0.0;
double gpuFrameMs = 0.0;
double waitRenderMs = 0.0;
std::uint32_t drawCalls = 0;
std::uint32_t computeCalls = 0;
std::uint16_t textureCount = 0;
std::uint16_t frameBufferCount = 0;
std::uint16_t programCount = 0;
std::uint16_t viewCount = 0;
std::uint64_t textureMemoryBytes = 0;
std::uint64_t renderTargetMemoryBytes = 0;
std::uint32_t debugLineCount = 0;
std::uint32_t debugDrawCalls = 0;
```

`RenderDevice::render` 在 `bgfx::frame()` 后从 `bgfx::getStats()` 取值；无后端时保持 0。GPU 计时源：

- 优先 `gpuTimeEnd - gpuTimeBegin`；
- 为 0 且 `latencyGpu > 0` 时用 `latencyGpu / 1e6` 作为估算；
- UI 标注为 `GPU (est.)` 或 `GPU (n/a)`，不伪造逐 pass 数据。

新增 `include/hbn/platform/process_memory.hpp`：

```cpp
struct ProcessMemoryStats {
    std::uint64_t workingSetBytes = 0;
    std::uint64_t privateBytes = 0;
};
ProcessMemoryStats processMemoryStats() noexcept;
```

Win32 backend 使用 `GetProcessMemoryInfo`；cocoa/x11 stub 返回 0。平台实现只放 `src/platform/backends/*`。

## 5. 编辑器 Profiler 窗口

### 5.1 入口与布局

- 主菜单 `View -> Profiler`，翻译键 `Profiler`。
- 默认与 `Inspector` 在同一右下区域，新增 `Profiler` dock window；加入 `Reset layout`。
- 窗口关闭后可通过菜单重新打开；窗口显隐状态由 ImGui ini 持久化。
- 工具栏：`Enable`/`Pause`、`Clear`、帧预算输入、`Capture GPU frame`、`Open Tracy`（仅提示/启动说明）。

### 5.2 多帧连续时间线

时间线是本任务的重点，不采用“每帧独立小图”：

- x 轴为绝对时间：`frame.absoluteStartMs + scope.startMs`；相邻帧连续排列。
- 每个 frame 画帧边界竖线、CPU/GPU 帧条；scope 按 depth 分行绘制矩形，颜色按 category。
- 支持滚轮缩放、鼠标拖动平移、`Fit`、`Latest`、按名称/类别/最小耗时过滤。
- 缩放到很远时只画顶层 scope 与帧条；可见范围外不提交矩形，避免 UI 卡顿。
- hover 显示 frame、name、start/end、total/self、category；点击选中帧。
- 选中帧详情表按 total/self 排序；显示 scope 数、丢弃数、GPU/内存/Draw call。
- 暂停语义：`Pause` 冻结视图与选中帧，但采集继续；`Disable` 停止记录以降低开销；`Clear` 清空历史。

### 5.3 曲线与内存

- CPU frame、GPU frame 历史曲线，画 16.6ms 预算线（无绘制库，使用 ImGui draw list/PlotLines）。
- 内存曲线：process working set、texture memory、render target memory。
- 其他曲线：draw call、实体数、asset handle 数。
- 摘要显示当前值、峰值与选中帧值。

### 5.4 编辑器实现边界

- 纯 UI 逻辑放 `editor/profiler_window.*`；可测试的帧选择/时间线范围/过滤逻辑放 `hbn_editor::EditorProfilerModel`（不依赖 ImGui）。
- UI 文案全部使用 `tr()/trId()`；新增 `editor/l10n/zh-Hans.json` 条目。
- 不把 ImGui 类型放进 `include/hbn/editor` 公共头。
- `hbn_editor` 增加 `hbn_diagnostics` 依赖；Profiler 模型只依赖 `hbn_core` 的 `FrameProfiler`。

## 6. Debug Draw 设计

### 6.1 公共 API

新增 `include/hbn/render/debug_draw.hpp`：

```cpp
namespace hbn::render {

class DebugDraw {
  public:
    void line(const Vec3& from, const Vec3& to, const Vec4& color,
              float durationSeconds = 0.0f, bool depthTest = true);
    void ray(const Vec3& origin, const Vec3& direction, float length,
             const Vec4& color, float durationSeconds = 0.0f, bool depthTest = true);
    void box(const Mat4& transform, const Vec3& halfExtent, const Vec4& color,
             float durationSeconds = 0.0f, bool depthTest = true);
    void sphere(const Vec3& center, float radius, const Vec4& color,
                std::uint32_t segments = 16, float durationSeconds = 0.0f,
                bool depthTest = true);
    void clear();
};

void installDebugDraw(World& world);
DebugDraw* debugDraw(World& world) noexcept;

} // namespace hbn::render
```

- `durationSeconds == 0` 表示只存活当前帧；正数按 `steady_clock` 过期。
- 每帧最多 65536 条线段；超出丢弃并只告警一次。
- 颜色使用 `Vec4`（0..1），渲染器转换为顶点色，不暴露 bgfx 打包格式。
- `depthTest=false` 的线在 always-on-top 批次绘制；`depthTest=true` 使用场景 depth 只读测试。
- 公共头不暴露 entt/bgfx/ImGui；`World` 只 forward declare。
- 世界安装：`installDebugDraw` 写入 `registry.ctx()`；PIE/编辑/游戏各自世界独立。

### 6.2 GPU 渲染

- 新增 `src/render/shaders/debug_line.vs.sc`、`debug_line.fs.sc`、`debug_line_varying.def.sc`。
- 新增 `tools/compile-debug-shaders.py`，生成 `src/render/debug_shaders.hpp`（DXBC + SPIR-V 内嵌数组，沿用 `video_shaders.hpp` 方式）。
- 顶点布局：Position 3×float + Color0 4×unorm8；uniform `u_debugViewProj`（Mat4）。
- 批次：
  - depth-test 组：`BGFX_STATE_PT_LINES | WRITE_RGB | WRITE_A | DEPTH_TEST_LEQUAL | ALPHA_BLEND`；
  - always-on-top 组：`BGFX_STATE_PT_LINES | WRITE_RGB | WRITE_A | DEPTH_TEST_NONE | ALPHA_BLEND`；
  - 两组分别 submit，避免逐线切换 state。
- `RenderDevice::setDebugDraw(const DebugDraw*)`；每次 `render()` 开头快照可见线段并生成 transient vertex buffer。
- 没有线段时不记录 debug pass，不上传缓冲，不增加 GPU draw。

### 6.3 renderer External Debug Pass

两个后端都必须实现，接口保持一致：

```cpp
struct ExternalDebugPassContext {
    gfx::Encoder& encoder;
    std::uint16_t viewId = 0;
    gfx::FrameBufferHandle frameBuffer;
    gfx::TextureHandle color;
    gfx::TextureHandle depth;
    Mat4 viewProjection = Mat4::identity();
    Vec2 screenSize{};
};

using ExternalDebugPassCallback = std::function<void(const ExternalDebugPassContext&)>;
```

- `ForwardRenderer::setExternalDebugPassCallback()`。
- `addExternalDebugPass()` 插在 postprocess 之后、present 之前：
  - color 使用 `presentationColor`；
  - depth 使用场景 depth，read-only；
  - 只有存在 debug 线时才记录 pass。
- ecs-graphics 与 hdrp-bgfx 各自实现同样的 context 与插入点；不改变现有场景 pass 顺序。
- 记录 `patches/0011-debug-draw-and-markers.md`，包含两边文件、插入位置、验证命令与风险。
- 任何现有场景 golden 必须 0-diff；debug draw golden 单独新增。

### 6.4 编辑器与游戏接入

- 编辑器 edit/PIE 世界都 `installDebugDraw`；渲染前把当前活动世界的 `DebugDraw*` 交给 `RenderDevice`。
- 视口默认绘制：世界坐标轴、选中实体 AABB、相机视锥；CVar 控制开关。
- 游戏 World 在创建后安装；`RenderDevice` 创建后设置指针。
- `DebugDraw` 不进入场景序列化；PIE 重启时清空。

### 6.5 C# API

- `HostApiV1` 尾部追加：
  - `DebugLine(float ax..az, float bx..bz, float r,g,b,a, int depthTest, float duration)`
  - `DebugSphere(float cx,cy,cz, float radius, float r,g,b,a, int depthTest, int segments, float duration)`
- `kScriptHostAbiVersion` 从 7 升到 8；旧 managed assembly 必须被明确拒绝，不能静默错位。
- `ScriptService::setDebugDrawCallback` 由 game/editor 接入当前 World 的 `DebugDraw`。
- `managed/Hobi.Scripting/Debug.cs`（或现有 `Debug` 静态类）新增：
  ```csharp
  public static void Line(Vector3 from, Vector3 to, Vector4 color,
                          float duration = 0.0f, bool depthTest = true);
  public static void Sphere(Vector3 center, float radius, Vector4 color,
                            int segments = 16, float duration = 0.0f,
                            bool depthTest = true);
  ```
- 更新 C# API 文档、`managed/Hobi.Scripting.TestScripts` 用例与脚本集成测试。

## 7. CVar、Console 与帧调试

### 7.1 CvarRegistry

新增 `include/hbn/diagnostics/cvar.hpp`：

```cpp
enum class CvarType : std::uint8_t { Bool, Int, Float, String };

struct CvarDesc {
    std::string name;
    CvarType type = CvarType::Bool;
    std::string defaultValue;
    std::string description;
    bool readOnly = false;
    bool archive = false;
};

struct CvarInfo {
    std::string name;
    CvarType type;
    std::string value;
    std::string defaultValue;
    std::string description;
    bool readOnly = false;
    bool archive = false;
};

class CvarRegistry {
  public:
    bool define(const CvarDesc& desc, std::string* error = nullptr);
    bool set(std::string_view name, std::string_view value, std::string* error = nullptr);
    bool reset(std::string_view name);
    std::optional<CvarInfo> find(std::string_view name) const;
    std::vector<CvarInfo> list(std::string_view prefix = {}) const;
    ListenerId addListener(std::string_view name, std::function<void(const CvarInfo&)> fn);
    void removeListener(ListenerId id);
};
```

- 类型解析失败、未知名称、越界值返回明确错误；不抛异常。
- 监听器只在值实际变化时触发；`reset` 也触发。
- `archive` 仅作为后续持久化标记；P0 可先不写文件。
- 首批 CVar：`r.shadows`、`r.gpu_deformation`、`r.debug_view`、`time.scale`、`time.paused`、`profile.enabled`、`debugdraw.enabled`、`debugdraw.depth_test`、`gpu.markers`、`console.enabled`。

### 7.2 ConsoleService

新增 `include/hbn/diagnostics/console.hpp`：

```cpp
struct ConsoleCommandDesc {
    std::string name;
    std::string usage;
    std::string help;
    std::string category;
    bool writes = false;
};

struct ConsoleResult {
    bool ok = false;
    std::string text;
    std::string error;
};

using ConsoleHandler =
    std::function<ConsoleResult(std::span<const std::string_view> args)>;

class ConsoleService {
  public:
    void registerCommand(ConsoleCommandDesc desc, ConsoleHandler handler);
    void unregisterCommand(std::string_view name);
    ConsoleResult execute(std::string_view line); // main thread
    std::vector<ConsoleCommandDesc> commands(std::string_view prefix = {}) const;
    std::vector<std::string> history() const;
    void clearHistory();
    std::vector<ConsoleEntry> entriesSince(std::uint64_t sequence) const; // thread-safe
    void clearEntries();
};
```

- 命令解析：第一个 token 为命令名；剩余 token 支持双引号；场景命令的 JSON 参数保留为原始字符串。
- 命令注册冲突返回失败并保留旧 handler。
- 输出缓冲建议 2000 条；超过丢弃最旧；每个条目含 sequence，UI 按 sequence 拉取。
- 日志：扩展 `hbn::log` 为 `addSink/removeSink`（保留 `setSink` 旧语义）；ConsoleService 注册 sink，worker 日志可安全入队。
- 命令：
  - `help [command]`
  - `cvar.list [prefix]` / `cvar.get <name>` / `cvar.set <name> <value>` / `cvar.reset <name>`
  - `profile.enable|disable|clear`
  - `stat fps|frame|memory|render|all`
  - `debugdraw.line <ax> <ay> <az> <bx> <by> <bz> <r> <g> <b> <a> [depth] [duration]`
  - `debugdraw.sphere <cx> <cy> <cz> <radius> <r> <g> <b> <a> [segments] [depth] [duration]`
  - `debugdraw.clear`
  - `gpu.capture`
  - `time.scale <value>` / `time.paused <0|1>`
- 不在 ConsoleService 内直接依赖 World/RenderDevice；由应用在注册命令时捕获上下文。

### 7.3 编辑器 Console

- Console tab 增加输入行、历史（上下键）、`Run`、`Dry run`、过滤、清空、补全。
- 启动时把 `EditorCommandService::commands()` 注册为 Console 命令；需要给 `EditorCommandService` 增加：
  - `std::vector<EditorCommandInfo> commands() const;`
  - `EditorCommandInfo { std::string name; std::string summary; bool writes; }`。
- 写命令流程：
  1. 捕获 `EditorSceneSnapshot`（仅 `writes == true`）；
  2. 调 `EditorCommandService::execute`；
  3. 成功后捕获 after 快照并 `EditorCommandStack::push`；
  4. 失败输出错误，不改变 Undo。
- PIE 激活时写命令拒绝并提示先停止 PIE；读命令允许。
- 输出着色：Info/Warning/Error；JSON 结果可选择展开/复制。
- Console 继续显示编译/打包日志；通过 `EditorConsole` 与 ConsoleService 的 entry 合并，按 sequence 去重。

### 7.4 游戏内控制台

- 窗口模式初始化 `hbg::DebugUI`（与编辑器一致），仅在 render 成功初始化后执行。
- `FrameLoop` 暴露 `InputService& input()` 或 `InputUiFrame uiFrame()`；新增 `InputUiFrame -> ImGui` 桥接：
  - 鼠标位置/按钮/滚轮、键按下/释放、文本字符；
  - 使用 `InputService::setUiCapture(true,true,true)` 在控制台聚焦时阻断玩法输入。
- `~`（Grave）切换控制台；窗口内 `Esc` 关闭；输入行 Enter 执行。
- 控制台只注册运行时命令（cvar/stat/profile/debugdraw/gpu.capture）；不注册编辑器场景命令。
- 发布版默认关闭；`--console` 或 `console.enabled=1` 启用。Debug 构建可默认开启，需在文档写明。
- `hobi_new_game --console-exec=<command>` 可重复，按顺序在主线程执行，用于 CI/无输入验证；headless 下也支持并输出结果。

### 7.5 RenderDoc / marker / 帧调试入口

`RenderDevice` 新增：

```cpp
struct GpuCaptureStatus {
    bool available = false;
    bool capturing = false;
    std::uint32_t captureCount = 0;
    std::string lastError;
};

bool gpuCaptureAvailable() const noexcept;
const GpuCaptureStatus& gpuCaptureStatus() const noexcept;
bool requestGpuCapture(std::string* error = nullptr);
bool beginGpuCapture(std::string* error = nullptr);
bool endGpuCapture(std::string* error = nullptr);
void setGpuMarkersEnabled(bool enabled) noexcept;
```

- Windows 动态加载 `renderdoc.dll`，`RENDERDOC_GetAPI` 取 API；RenderDoc 头文件只放 `third_party`/`.cpp`，不进入公共头，更新 `THIRD_PARTY_NOTICES.md`。
- `requestGpuCapture` 请求下一次 `render()` 触发捕获；无 RenderDoc 返回 false 并给出原因。
- `begin/endGpuCapture` 用于多帧捕获；析构时若仍在捕获则强制结束。
- marker：
  - RenderGraph 执行每个 pass 前 `encoder.setMarker(pass.name.c_str())`；
  - 引擎在 `DebugDraw`、`UI`、`Present` 外围加 marker；
  - 两个后端都加；`gpu.markers` CVar 控制引擎侧开关。
- 编辑器 Profiler 工具栏与 `Tools -> Capture GPU frame` 提供入口；建议 `Ctrl+F11`。`F11` 仍属于 renderer DebugUI 日志，避免冲突。
- PIX：marker 走 bgfx，D3D11 下在 PIX/RenderDoc 可见；PIX capture 由外部 PIX 触发，文档明确。

## 8. 任务分解与里程碑

### 8.1 任务清单

| ID | 交付 | 主要文件 | 依赖 | 验收 |
|---|---|---|---|---|
| DBG-001 | `FrameProfiler` 数据、RAII scope、宏、环形缓冲、单测 | `include/hbn/core/frame_profiler.hpp`、`src/core/frame_profiler.cpp`、`tests/unit/core` | - | 已完成（2026-12-03）：嵌套、溢出、禁用、clear、环形顺序、未闭合 scope、外部统计、名称截断；`hbn.core.frame profiler.*` 7 用例通过 |
| DBG-002 | 主循环/World/Scheduler/Render/Asset/UI 埋点 | `src/app/frame_loop.cpp`、`src/world/*`、`src/render/render_device.cpp`、`src/asset/asset.cpp` | DBG-001 | 已完成（2026-12-03）：`FrameLoop` 每帧 begin/end 并记录 step/poll/input/world/present；`World` 记录 9 个 phase，`SystemScheduler` 记录命名 system；`RenderDevice` 记录 render/RenderSubmit/Present，`AssetService` 记录 update/load，`UiService` 记录 update/render；`hbn.world.*`、`hbn.ui.*` 与 `hbn.integration.frame_loop` 相关 3 用例通过；编辑器主循环随 DBG-004 接窗口 |
| DBG-003 | `RenderFrameStats` 扩展、bgfx stats、process memory、TracyPlot | `include/hbn/render/render_device.hpp`、`src/render/render_device.cpp`、`include/hbn/platform/process_memory.hpp`、Win32 backend | DBG-001 | 已完成（2026-12-03）：CPU/GPU/wait/draw/compute/texture/fb/program/view/memory 字段与 bgfx fallback；`processMemoryStats` Win32 + cocoa/x11 stub；TracyPlot 已接；CPU 无后端、process memory、stats 默认值 3 用例通过；bgfx 分支已用 render-smoke flags 通过 /W4 /WX 编译；Tracy/render lane 回归待跑 |
| DBG-004 | 编辑器 Profiler 窗口、多帧时间线、过滤/热点表、l10n | `editor/profiler_window.*`、`src/editor/editor_profiler.*`、`editor/main.cpp`、`editor/l10n/zh-Hans.json` | DBG-001/002/003 | 已完成（2026-12-03）：`EditorProfilerModel` 覆盖帧选择、时间线范围/缩放平移、远缩放顶层裁剪、名称/类别/最短耗时过滤与 total/self 热点；`ProfilerWindow` 接入多帧连续时间线、CPU/GPU/内存/Draw call 曲线、预算线、选中帧详情与 l10n；编辑器主循环接入 `FrameProfiler`、`editor.ui`/`syncEditorScene`/`PIE step`/`device.render` scope 和 RenderFrameStats/process memory 外部统计；`hbn.editor.profiler_model` 1 用例 29 断言通过；主程序与窗口已通过 `/W4 /WX` 编译；render lane shell smoke 待跑 |
| DBG-005 | `DebugDraw` 队列、生命周期、上限、单测 | `include/hbn/render/debug_draw.hpp`、`src/render/debug_draw.cpp` | - | line/sphere/box 顶点数、TTL、丢弃 |
| DBG-006 | debug line shader 与内嵌产物脚本 | `src/render/shaders/debug_line*`、`tools/compile-debug-shaders.py`、`src/render/debug_shaders.hpp` | DBG-005 | DXBC/SPIR-V 非空；可创建 program |
| DBG-007 | ecs-graphics External Debug Pass + RenderGraph marker | `patches/0011-debug-draw-and-markers.md`、ecs-graphics `forward_renderer.*`、`render_graph.cpp` | DBG-006 | D3D11/Vulkan debug golden；旧 golden 0-diff |
| DBG-008 | hdrp-bgfx External Debug Pass + RenderGraph marker | 同 patch、hdrp-bgfx 对应文件 | DBG-006 | HDRP D3D11 debug golden；旧 golden 0-diff |
| DBG-009 | `RenderDevice` 接线、编辑器视口 Debug Draw、golden 测试 | `src/render/render_device.*`、`editor/main.cpp`、`tests/integration/render_smoke.cpp` | DBG-005/007/008 | 两后端截图；CVar 可关闭 |
| DBG-010 | C# HostApi v8、managed Debug API、脚本测试 | `src/script_csharp/script_host.hpp`、`src/script_csharp/*`、`managed/Hobi.Scripting/*`、`tests/unit/script` | DBG-005/009 | 回调计数；ABI 从 v7 兼容检查 |
| DBG-011 | log 多 sink、`CvarRegistry`、单测 | `include/hbn/core/log.hpp`、`src/core/log.cpp`、`include/hbn/diagnostics/cvar.hpp`、`src/diagnostics/cvar.cpp` | - | 多 sink；类型/监听器/非法值 |
| DBG-012 | `ConsoleService`、命令注册/历史/输出/日志 sink | `include/hbn/diagnostics/console.hpp`、`src/diagnostics/console.cpp` | DBG-011 | 解析、补全、未知命令、输出上限 |
| DBG-013 | 编辑器 Console 输入、EditorCommandService 桥接、Undo、l10n | `editor/main.cpp`、`editor/console_window.*`、`src/editor/editor_command_service.cpp`、`include/hbn/editor/editor_command_service.hpp` | DBG-012 | 写命令进 Undo；PIE 写拒绝；`hbn.editor.console_commands` |
| DBG-014 | 游戏 ImGui 控制台、输入桥接、`--console-exec` | `game/main.cpp`、`src/app/frame_loop.*`、`tests/integration` | DBG-012 | 窗口 `~`；输入不穿透；headless 命令测试 |
| DBG-015 | 首批 CVar 注册与生效（render/time/profile/debugdraw/console） | `editor/main.cpp`、`game/main.cpp`、`src/render`、`src/app` | DBG-011/013/014 | 改 CVar 行为可见；监听器生效 |
| DBG-016 | RenderDoc 动态 capture、状态、编辑器/游戏入口 | `src/render/frame_capture.*`、`render_device.cpp`、`editor/main.cpp`、`game/main.cpp` | DBG-003 | 有/无 RenderDoc 两路径；多帧 capture |
| DBG-017 | 引擎 GPU marker 助手、两 renderer pass marker 验证 | `src/render/gpu_marker.*`、patch 文档、两个 renderer | DBG-007/008/016 | RenderDoc 捕获中可见 pass 名；关闭时无额外行为 |
| DBG-018 | 双后端回归、模块关闭矩阵、性能预算、CI 接线 | `tools/run-tests.ps1`、`tests/*`、`CMakeLists.txt` | DBG-001..017 | `full`/`editor`/`render`/`cli` 相关用例通过 |
| DBG-019 | 文档、l10n、CHANGELOG、决策/patch 同步 | `docs/01/02/03/05/10/17/21/22/43`、`patches/0011`、`CHANGELOG.md` | 全部 | 文档与实现一致；文案覆盖检查通过 |

### 8.2 里程碑

| 里程碑 | 任务 | 目标 |
|---|---|---|
| M1 Profiler 基础 | DBG-001..004 | 编辑器能看 CPU/GPU/内存与多帧 scope 时间线 |
| M2 Debug Draw 原生 | DBG-005..009 | 双后端可画线/球/盒，编辑器可见，golden 通过 |
| M3 C# 接入 | DBG-010 | 脚本可画 debug draw，ABI v8 |
| M4 Console/CVar | DBG-011..015 | 编辑器命令输入、游戏内控制台、CVar 生效 |
| M5 帧调试 | DBG-016..017 | RenderDoc capture 与 pass marker |
| M6 硬化与文档 | DBG-018..019 | 回归、矩阵、性能、文档收尾 |

估算（单人）：M1 5–7 天，M2 7–9 天，M3 2–3 天，M4 6–8 天，M5 3–4 天，M6 4–5 天，总计约 27–36 个开发日。只做编辑器 + ecs-graphics + 原生 C++ 可压缩到约 2 周；当前范围包含双后端、游戏内控制台、C# 和多帧时间线。

## 9. 测试与验收

### 9.1 单元/契约

- `hbn.core.frame profiler.*`：环形覆盖、嵌套、scope 溢出、禁用、`clear`、绝对时间顺序、未闭合 scope 与名称截断。
- `hbn.world.world records phase and named system profiler scopes`：World phase 与命名 system scope 的层级、收尾和类别。
- `hbn.ui.ui service update records a profiler scope`：`UiService::update` 埋点。
- `hbn.integration.frame_loop`：FrameLoop 每帧 profiler 帧与 step/world/present scope。
- `hbn.platform.process memory reports the current process usage`：Win32 工作集/私有内存非零；其他平台 stub 为 0。
- `hbn.render.render frame stats default to zero`、`hbn.render.render device without a backend reports zero frame stats`：无后端统计值归零。
- `hbn.core.log.multiple_sinks`：旧 `setSink` 行为不变，新增 sink 可移除。
- `hbn.diagnostics.cvar.*`：bool/int/float/string、非法值、监听器、reset、只读。
- `hbn.diagnostics.console.*`：命令解析、补全、历史、未知命令、输出上限、日志 sink 线程安全。
- `hbn.render.debug_draw_geometry`：line/sphere/ray/box 生成数量、TTL、上限。
- `hbn.editor.profiler_model`：frame 选择、可见范围、过滤、top/self 计算。
- `hbn.editor.console_commands`：运行时命令、编辑器命令桥接、写命令 Undo、PIE 写拒绝。
- `hbn.script.debug_draw`：C# 回调、ABI v7/v8 兼容。

### 9.2 GPU/golden

- 新增 `--scene=debug_draw`：
  - D3D11/Vulkan（ecs-graphics）golden；
  - HDRP D3D11 golden；
  - 覆盖 depth test 与 always-on-top 两种线。
- 现有 `hbn_render_smoke`、UI、sprite、HDRP golden 必须保持 0 像素差异（关闭 debug draw 时）。
- marker 无法自动断言像素，使用 RenderDoc 手工验证并记录截图/说明。

### 9.3 集成/编辑器/游戏

- `hbn.editor.shell_smoke` 仍通过；新增 profiler window 初始化路径。
- `hbn.editor.console_commands` 覆盖命令执行与 Undo。
- `hobi_new_game --headless --console-exec="cvar.set time.scale 0.5" --frames=2`；`--console-exec="gpu.capture"` 在无 RenderDoc 时返回明确错误。
- 窗口模式控制台 smoke：启动、`~`、输入 `help`、关闭，确认无输入穿透（可先做手工验证 + `--console-exec` 自动化）。

### 9.4 建议命令

```powershell
.\tools\run-tests.ps1 -Mode quick  -Agent debugtools -Ninja
.\tools\run-tests.ps1 -Mode editor -Agent debugtools -Ninja
.\tools\run-tests.ps1 -Mode render -Agent debugtools -Ninja -Filter "^hbn\.render\.debug_draw"
.\tools\run-tests.ps1 -Mode cli    -Agent debugtools -Ninja
.\tools\run-tests.ps1 -Mode full   -Agent debugtools -Ninja
py -3 tools\check_l10n_coverage.py
```

渲染改动涉及共享 `E:/Learn/ecs-graphics` 时不要与其他 agent 并发跑 GPU 测试；按 `AGENTS.md` 的 agent lane 使用独立 build 目录。

### 9.5 完成定义（DoD）

每项任务完成必须同时满足：

1. Windows 编译通过且无新增警告；必要时验证 hdrp 构建路径。
2. 新增逻辑有单测/契约测试；GPU 改动有 golden 或截图证据。
3. 关闭功能时现有 golden 与行为不变。
4. 更新本文状态、对应 `docs/`、`CHANGELOG.md` 与 l10n 文案。
5. 不引入未记录依赖；RenderDoc 头文件/许可证按第三方规则登记。

## 10. 降级矩阵

| 条件 | 行为 |
|---|---|
| `HBN_ENABLE_EDITOR=OFF` | core/diagnostics/render 能力仍编译；无编辑器 UI |
| 无 `HBN_HAS_HBG`/`HBN_HAS_HDRP` | `hbn_render` stub 构建；DebugDraw 入队但无 GPU 输出；capture 返回不可用 |
| 无 RenderDoc | `gpuCaptureAvailable()==false`；按钮禁用；`requestGpuCapture` 返回错误 |
| 无输入后端/headless | 游戏控制台不创建；`--console-exec` 仍可执行 |
| `profile.enabled=0` | scope 宏近似空操作；窗口可显示历史但不再增长 |
| `debugdraw.enabled=0` | 不生成顶点、不记录 pass |
| 关闭 `HBN_ENABLE_SCRIPT_CSHARP` | C# Debug API 不存在；原生 API 不受影响 |
| `HBN_ENABLE_VFX=OFF` | 无影响 |
| `hbn_min` | 不链接 render/editor；不引入 ImGui/bgfx/RenderDoc |

## 11. 风险与待确认

| 风险 | 缓解 |
|---|---|
| 两个 renderer 的 External Debug Pass 插入点/后处理差异 | 以 External VFX pass 为模板；只允许 postprocess 后、present 前；旧 golden 0-diff |
| 游戏控制台依赖 `hbg::DebugUI`，渲染器 app 变化会影响 game | 控制台 UI 隔离在 game/editor 可执行；后续可抽成 hbn UI 面板 |
| InputUiFrame -> ImGui 键位映射不完整 | 先覆盖常用编辑键+文本，补单测；控制台打开时 UI capture 阻断玩法 |
| 多帧时间线绘制量过大 | 可见范围裁剪、缩小时只画顶层、限制每帧 scope；性能验收 |
| C# HostApi ABI v8 与旧 managed DLL 不匹配 | 尾部追加字段；启动检查 ABI；旧 DLL 明确拒绝；集成测试 |
| RenderDoc 头文件许可证/二进制兼容 | 仅 `.cpp` 使用 vendored 官方头；更新 `THIRD_PARTY_NOTICES.md`；API 版本检查 |
| GPU 时间在 Vulkan/部分驱动不可用 | 显示 n/a/估算；不阻塞 Profiler；RenderDoc 提供逐 pass 信息 |
| PIX 无法程序化 capture | 只承诺 marker；文档说明外部 PIX/WinPixEventRuntime 流程 |
| D002 渲染器冻结 | D049 记录有界例外；patch 文档限定改动范围并逐项验证 |

## 12. 实现顺序建议

1. 先做 DBG-001..004：Profiler 不依赖 renderer 改动，能最快产生可用价值，并暴露各阶段真实耗时。
2. 再做 DBG-005..009：Debug Draw 复用外部 pass 模式；先 ecs-graphics，再 hdrp，最后补 golden。
3. 接着 DBG-010：C# API 在原生路径稳定后接入，避免 ABI 返工。
4. 然后 DBG-011..015：Console/CVar 独立于渲染，可与 Debug Draw 并行；游戏控制台最后接输入。
5. DBG-016..017：RenderDoc 与 marker 在双后端 pass 稳定后接入。
6. DBG-018..019：全量回归、矩阵、文档收尾。

每完成一个 DBG 任务，更新第 8 节状态列或在本文件末尾追加“实现证据”，并记录实际测试命令与结果。
