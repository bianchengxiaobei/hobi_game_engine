# 49 动画/过场编辑器执行计划（3 人并行）

> 状态：执行计划冻结（2026-12-03）；需求见 `docs/47-animation-editor.md`、`docs/48-timeline-editor.md`。
> 决策：D061–D064。后续按本文的执行顺序和门禁推进；任务状态在 `docs/47`/`docs/48` 的任务表中更新。
> 结论：3 条工作流并行 + 轮值集成 owner；P1a 约 16–18 周，P1b 约 10–12 周，P1c 约 10–14 周，P1d 约 16–24 周；到 P1d 约 30–38 周。

## 0. 角色与职责

| 角色 | 负责范围 | 主要文件 |
|---|---|---|
| A：动画运行时/数据 | Graph 运行时、参数/过渡/打断、Controller 资产、Clip authoring、Humanoid 运行时、序列化、C#/CLI native 侧 | `include/hbn/scene/components.hpp`、`src/scene/animator.cpp`、`include/hbn/animation/authoring.hpp`、`src/animation/*`、`src/scene/scene_format.*`、`src/scene/scene_loader.cpp`、`src/scene/scene_writer.cpp`、`src/scene/prefab.cpp`、`tests/unit/{animator,animation,scene}` |
| B：动画编辑器 | Animator/Clip/Mask 窗口、通用曲线控件、Apply/Bake、预览、编辑器 Undo | `editor/animator_editor_window.*`、`editor/animation_clip_editor_window.*`、`editor/avatar_mask_window.*`、`src/editor/editor_animator_asset.cpp`、`src/editor/editor_animation_clip.cpp`、`src/editor/editor_inspector.*`、`editor/l10n/zh-Hans.json`、`tests/unit/editor` |
| C：Timeline 运行时/编辑器 | TimelinePlayerConfig、自动加载、Host 补齐、属性注册表、原生 Timeline 编辑器、预览、录制/波形/Match | `src/timeline/timeline.cpp`、`include/hbn/timeline/*`、`editor/timeline_editor_window.*`、`editor/timeline_preview.*`、`include/hbn/editor/editor_timeline_document.hpp`、`src/editor/editor_timeline_document.cpp`、`tests/unit/timeline` |
| 集成 owner（轮值） | 热点文件合并、CMake、`editor/main.cpp` 接线、门禁、文档 | 根 `CMakeLists.txt`、`editor/CMakeLists.txt`、`editor/main.cpp`、`docs/07`、`docs/10`、`docs/22`、`docs/24`、`docs/40`、`docs/47`、`docs/48` |

轮值顺序：A → B → C，每周五切换。轮值周负责合并热点文件并跑门禁，不写自己主线的大功能。

## 1. 并行规则

1. **契约先行**：W0–W2 冻结 header/JSON schema/过渡语义，之后只允许尾部追加字段。
2. **热点文件串行**：
   - `include/hbn/scene/components.hpp`：A 先加动画结构，C 只提交 `TimelinePlayerConfig` patch；
   - `scene_format.*` / `scene_loader/writer` / `prefab.cpp`：A 搭 v7 骨架，C 提交 Timeline section；
   - `editor/main.cpp`：B/C 只提供窗口类，轮值集成 owner 统一接线；
   - `src/editor/editor_command_service.cpp`：A 加动画组件，C 加 Timeline config。
3. **每人独立构建目录**：
   - A：`.\tools\run-tests.ps1 -Agent alice ...`
   - B：`.\tools\run-tests.ps1 -Agent bob ...`
   - C：`.\tools\run-tests.ps1 -Agent carol ...`
   - 不共用 `build/win-*`，不跨 agent 并发跑 GPU 测试。
4. **提交粒度**：一个提交只做一件事；序列化/UI/运行时分开；每周至少一次门禁构建。
5. **文档先行/同步**：任何接口/行为变更先改 `docs/47`/`docs/48`，实现后更新任务状态与证据。
6. **构建降级**：无 AnimancerCpp、无 TimelineCpp、`hbn_min` 必须可编译；新代码用 `#if defined(...)` 和 optional target 保护。

## 2. 交付阶段

| 阶段 | 目标 | 3 人并行工期 | 门禁 |
|---|---|---|---|
| P1a | 多层动画图运行时 + Animator Editor + Controller 资产 + C#/CLI + BoneLocal Clip 编辑 + AvatarMask | 16–18 周 | G0–G5 |
| P1b | Property/Morph/Humanoid Clip 全量 + Avatar + Clip Editor 完整版 | 10–12 周 | G6 |
| P1c | Timeline 运行时补齐 + 原生 Timeline 核心编辑器 | 10–14 周 | G7 |
| P1d | Timeline 全量：嵌套/Control/录制/波形/Match/插件/高级编辑 | 16–24 周 | G8/G9 |

> 阶段周次允许重叠：P1b 从 W14 起与 P1a 收口并行，P1c 从 W20 起与 P1b 并行；门禁按功能冻结，不按日历。到 P1d 总计约 30–38 周。

## 3. P1a 周计划（W0–W17）

### W0–W2：契约与脚手架

| 流 | 任务 | 产出 |
|---|---|---|
| A | 冻结 `AnimationGraph`/Layer/Parameter/Transition/Controller；authoring header 骨架 | 头文件 + 空 roundtrip 测试 |
| B | 提取通用 `EditorCurveWidget`；Animator/Clip/Mask 窗口空壳；资产浏览器扫描设计 | 可编译空窗口 + demo 参数 |
| C | `EditorTimelineDocument` JSON DOM 骨架；`TimelinePlayerConfig` 草案；Timeline 窗口空壳 | 解析/序列化/未知字段保留测试 |
| 集成 | CMake、dock、菜单、测试 target、l10n 骨架 | 全量编译通过 |

门禁 G0：头文件冻结、示例 `.animator.json/.hbnmask/.timeline.json`、构建通过。

进度（2026-12-03）：A 流 AE-000 的动画示例/失败 fixture、AE-010 类型/契约测试、
AE-020 场景/Prefab/deferred/cell 序列化、AE-030–090 runtime/Controller/authoring/
Humanoid/Bake、AE-100 AnimatablePropertyRegistry、AE-110 Animator Editor 文档/窗口、
AE-120 Clip Editor 文档/窗口、AE-130 AvatarMask Editor 已完成；AE-140 原生参数
API、C# ABI/managed API 与 CLI `animator` 命令已接入（CLI 完整链接待并发 VFX
编译问题解除）；Dock/资产浏览器与 AE-150 已开始：Animator/Clip/AvatarMask 窗口接入编辑器菜单与默认 Dock，选中实体同步到
Animator 预览目标；View 菜单可切换三个编辑器；资产浏览器已支持按扩展名双击/
右键打开并显示 `.animator.json` 摘要；Clip Editor
已支持 SkinBinding 临时预览并在关闭/切实体时恢复；Humanoid 预览通过
`buildEntityAvatar` 使用实体 AnimationRig；窗口标题、工具栏/标签/主要按钮已本地化。
资产缩略图待补。AE-160 已开始，`docs/40` ABI/API 状态已同步；`hbn_animator_tests`
55/55 通过。1000 实体性能基线与全量回归待跑。B/C 流未开始。

### W3–W5：数据与序列化

| 流 | 任务 | 产出 |
|---|---|---|
| A | metadata v8：Graph/Layer/Controller；scene writer/loader/prefab/deferred/cell；Inspector 读写 | 场景/Prefab 往返测试 |
| B | `.animator.json` / `.hbnmask` 文档读写、校验；资产浏览器扫描；Inspector UI 行 | 资产打开/保存/Undo |
| C | TimelinePlayerConfig metadata；TimelineService 同步/自动加载；`.timeline.json` 校验 | config 往返 + 自动加载测试 |
| 集成 | 合并 serialization 热点；v1–v6 兼容测试 | G1 |

门禁 G1：Graph/Controller/TimelineConfig 在场景、Prefab、deferred、cell 中保存重开一致。

### W6–W8：多层 Graph 运行时 + 图编辑器

| 流 | 任务 | 产出 |
|---|---|---|
| A | 抽每层 evaluator；参数/条件/any-state/exit time/sync；每状态 BlendTree；层 mask/weight/additive；事件 layer | `hbn.animator.graph_*` 单测 |
| B | Graph 画布：节点/边/拖动/缩放/框选；参数/过渡/BlendTree/层面板；Apply/Bake | 编辑器可画图并保存重开 |
| C | Timeline DOM Undo；轨道/Clip/Marker 基础 UI | Timeline 核心 UI 骨架 |
| 集成 | 每周合并 `animator.cpp` 与 B 的窗口；跑回归 | G2 |

门禁 G2：3 层 Graph，每层独立状态；参数驱动；每状态 BlendTree；编辑器保存后运行时一致。

### W9–W11：打断、Controller、Mask、Clip 起步

| 流 | 任务 | 产出 |
|---|---|---|
| A | 可打断过渡（sourcePose 快照）；根运动/事件/morph 去重；Controller 加载/编译缓存/热重载 | 打断链测试、热重载测试 |
| B | AvatarMask 窗口/骨骼树/权重；Clip Editor BoneLocal 曲线/事件；预览 | mask Apply、Clip 保存回放 |
| C | `Host::avatarMask/propertyTarget` 起步；Timeline 绑定/预览接口；属性注册表草案 | Timeline 预览雏形 |
| 集成 | C# ABI 评审；序列化 v7 合并 | G3 |

门禁 G3：任意过渡可打断；Controller 资产热重载保留状态；Mask 影响指定层；BoneLocal Clip 可编辑并保存。

### W12–W14：C#/CLI、属性、Clip 完整化

| 流 | 任务 | 产出 |
|---|---|---|
| A | C#/CLI 参数 API native 侧；`AnimationEvent.layerIndex`；`.abh` 保存；property/morph authoring；属性名 sidecar | `SetFloat/Bool/Trigger`、CLI、ABI 测试 |
| B | Clip Editor Property/Morph 通道；曲线切线/多选；AvatarMask 预设；Animator 预览参数 | Clip 全量 UI（BoneLocal+Property+Morph） |
| C | Timeline 核心 UI：轨道树/Clip/Marker/Bindings/BlendCurve；源资产预览 | Timeline 核心可编辑 |
| 集成 | managed 绑定、C# 文档、l10n | G4 |

门禁 G4：C#/CLI 能驱动参数；Clip 可编辑 BoneLocal/Property/Morph；Timeline 核心可保存并预览。

### W15–W17：P1a 收口

| 流 | 任务 | 产出 |
|---|---|---|
| A | Humanoid 设计 spike；性能基准；P1a bugfix | 1000 实体 ×3 层基准 |
| B | UI 截图 smoke、Undo/Redo 边界、文档 | Animator/Clip/Mask 窗口稳定 |
| C | Timeline 核心收口；P1c 嵌套/Control 设计 | Timeline 核心可交付 |
| 集成 | P1a 全量回归、docs/47、发布说明 | G5 = P1a 验收 |

### P1a 验收场景

一个角色：

- 3 层：base locomotion BlendTree、upper-body override、additive breathing；
- 每层独立状态图；
- 参数：float speed、bool grounded、trigger jump；
- jump 任意过渡可打断；
- Controller 资产热重载；
- C#/CLI 设置参数；
- Animator Editor 画图/保存/重开；
- AvatarMask 只影响上半身；
- BoneLocal Clip 改关键帧 + 事件，PIE 回放一致。

## 4. P1b：Clip 全量（W14–W26）

| 流 | 任务 | 验收 |
|---|---|---|
| A | Humanoid `.avatar.json`/`AnimationAvatar`/sampler 缓存；Property/Morph authoring 完整；Bake 复用 `hbn_anim_retarget` | `hbn.animation.humanoid` |
| B | Humanoid Muscle 分组 UI、Avatar 选择/校验、Bake 按钮；Clip 多选/切线/复制粘贴 | `hbn.editor.clip_*` |
| C | Timeline 核心继续；属性注册表完整；Timeline 源资产预览 | `hbn.timeline.property_curves` |
| 集成 | Humanoid 实际夹具（18 骨/95 muscle）、视觉/数值回归、docs | G6 |

门禁 G6：所有 Clip 类型可编辑/回放；Humanoid 有 Avatar 可运行时采样，也可 Bake；Track Curves 可驱动已注册属性。

## 5. P1c：Timeline 核心（W20–W32）

| 流 | 任务 | 验收 |
|---|---|---|
| C | TimelinePlayerConfig 自动加载；`.ab`/音频/mask/嵌套/Prefab 自动加载；Host nested/property/mask；核心编辑器；源预览 | `hbn.timeline.config/autoload/nested/property_curves` |
| A | 属性注册表扩展；动画事件/参数联动 | `hbn.scene.animatable_properties` |
| B | 通用 Curve/资产选择器复用；Timeline UI 曲线/绑定 | `hbn.editor.timeline_core` |
| 集成 | Timeline smoke/截图；游戏场景 Timeline 集成测试 | G7 |

门禁 G7：原生 Timeline 打开/保存/Undo；基础轨、Clip/Marker/Bindings；Blend/Track Curves；源预览；游戏/PIE 自动播放。

## 6. P1d：Timeline 全量（W28–W44）

| 流 | 任务 | 验收 |
|---|---|---|
| C | 嵌套/Control/Override/Infinite/Ripple/Replace/Match/波形/外插；录制；插件 | `hbn.timeline.nested_control/waveform_match/recording`、`hbn.editor.timeline_plugins` |
| A | 属性注册表/动画接口支持；录制 Clip 写回 authoring API | `hbn.timeline.property_curves` |
| B | Timeline 高级 UI/键盘/多选/批量；l10n | `hbn.editor.timeline_advanced` |
| 集成 | 大文档压力、性能、全量回归、发布演练 | G8/G9 |

门禁 G8（功能冻结）：Timeline 全量清单逐项验收。  
门禁 G9（发布门禁）：全量 ctest、UI smoke、游戏/PIE、文档、l10n。

## 7. 门禁测试

```powershell
# A
.\tools\run-tests.ps1 -Agent alice -Mode anim
.\tools\run-tests.ps1 -Agent alice -Mode data

# B
.\tools\run-tests.ps1 -Agent bob -Mode editor

# C
.\tools\run-tests.ps1 -Agent carol -Mode timeline
.\tools\run-tests.ps1 -Agent carol -Mode data

# 集成周
.\tools\run-tests.ps1 -Agent integrator -Mode quick
# 发布/跨模块周
.\tools\run-tests.ps1 -Agent integrator -Mode full
```

额外门禁：

- `hbn_min` 构建；
- 关闭 `HBN_ENABLE_TIMELINE` / 无 AnimancerCpp 时降级；
- C# ABI 兼容（尾部追加、managed 契约测试）；
- `py -3 tools\check_l10n_coverage.py`；
- 1000 实体 ×3 层性能基准；
- Timeline 大文档/大曲线压力测试；
- UI 截图 smoke：Animator/Clip/Mask/Timeline。

## 8. 风险与处理

| 风险 | 处理 |
|---|---|
| 多层 Graph 重写 AnimatorSystem | W6 先抽 evaluator；W8 门禁必须有 3 层回归；不通过不进入 Controller |
| 打断语义不可测 | W0 冻结规范；W9 打断链测试；事件/根运动去重 |
| Humanoid 长尾 | P1b 单独 Gate；Avatar 缺失时降级 Bake |
| Controller 热重载 | W11 门禁；结构变化/状态保留测试 |
| 属性注册表遗漏 | W0 冻结内置组件字段清单；模块注册 API；编辑器列表同源 |
| Timeline 全量膨胀 | P1c 先冻结核心；P1d 录制/插件/波形单独 Gate，可延期 |
| 热点文件冲突 | 契约先行、文件归属、轮值集成、每周合并 |
| C# ABI 破坏 | HostApi 尾部追加；版本号；契约测试 |

## 9. Definition of Done

一个任务完成需同时满足：

1. 代码编译通过（Windows 至少）；
2. 新增/修改逻辑有单测或契约测试；
3. 无新增警告；相关 ctest 通过；
4. 不破坏模块禁用矩阵与 `hbn_min`；
5. 更新 `docs/47`/`docs/48` 对应任务状态、测试命令与证据；
6. 不引入未记录的新依赖；ABI/序列化变更同步 `docs/01-decisions.md`；
7. UI 改动提供 smoke/截图；Timeline/动画预览提供实际资产或 fixture；
8. 大范围重构与文档决策分开提交。
