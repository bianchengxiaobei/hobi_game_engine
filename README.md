# hobi_new

C++20、entt-first、模块化、MIT 开源的实时 3D 游戏引擎。

目标是单人 12 个月交付可用 beta：Windows 运行（D3D11 / Vulkan），Linux 与 macOS 保持编译与
headless 测试常绿，编辑器内嵌（ImGui），玩法脚本以 C# 为主并支持热重载。

## 当前状态

| 项 | 状态 |
|---|---|
| 规划文档 | 完成（v1.0，2026-11-23） |
| 依赖锁定 | `deps.lock.json`：6 个模块全部锁定（timeline `92a68e2`） |
| 构建依赖 | M0 完成：vcpkg baseline `3cd21e48`、CMake presets、Windows 全量链接 |
| 代码 | M3 完成；M4 验收已满足：RenderDevice/ForwardRenderer、多 submesh EcsDrawSource、相机/灯同步、Camera layer culling、Capability、D3D11/Vulkan 截图 golden、ecs-graphics reference 0-diff、1M forward 基准、skin/morph GPU deformation、GPU compaction 与 Light cookie/IES；M5 完成：Clip 解码/BoneLocal 采样、`AnimatorSystem` 驱动 joint `LocalTransform`、Raw `.ab` GUID 加载、动画事件派发、根运动、属性曲线驱动的动态 morph、glTF 默认 morph weights 导入、morph-only 播放、8 骨稀疏影响蒙皮、Clip 交叉淡化/FadeMode/曲线、Clip 序列 Once/Loop、骨遮罩 override/additive 多层、层权重淡化、End/Marker 状态机、跨 Clip/多层 morph 混合、animated D3D11 golden，以及 1000×8 骨动画基准（空闲中位约 0.5–0.7ms，预算 2.0ms）；M6 进行中：`hbn_camera`/`CameraRig`、CineRig 优先级与混合、`CameraFrame` 输出及 CameraSyncSystem 接线，`hbn_timeline` 的 JSON/TimelinePlayer、Animation/Activation/Signal/Audio/Control 轨道；M1 1 小时墙钟 soak 延后 |
| 当前版本 | `v0.0.1-m0`（M0 tag；M2/M3/M4/M5 验收完成，M6 进行中） |
| 下一步 | M6：Timeline 音频/Control/相机轨接线；M4 Camera clear color 等待 renderer 接口 |

## 快速开始

设置 `VCPKG_ROOT` 后执行：

```powershell
cmake --preset win-debug
cmake --build --preset win-debug
ctest --preset win-debug
.\build\win-debug\tests\integration\Debug\hbn_min.exe --smoke
```

Release 使用同名 `win-release` preset 与 `Release` 配置。日常只跑相关测试组：

```powershell
.\tools\run-tests.ps1 -Mode auto
.\tools\run-tests.ps1 -Mode anim -Filter "animator loops a clip sequence"
.\tools\run-tests.ps1 -Mode full   # 跨模块/CMake/每日/CI
```

`auto` 按改动选择 `quick/anim/data/render`，只构建必要 target；`full` 不必每个
功能都跑。全量模块构建、`hobi_new_game` 和 CI 命令见
[docs/11-platform-build-deps.md](docs/11-platform-build-deps.md)。

## 文档索引

| 文档 | 内容 |
|---|---|
| [CHANGELOG.md](CHANGELOG.md) | 版本变更与 M0 已知限制 |
| [docs/00-vision-and-scope.md](docs/00-vision-and-scope.md) | 定位、beta 范围与砍线、非目标、成功标准 |
| [docs/01-decisions.md](docs/01-decisions.md) | 决策记录（D001-D028），实现时不得擅自推翻 |
| [docs/02-architecture.md](docs/02-architecture.md) | 分层、World 模型、阶段、线程、目录、依赖规则 |
| [docs/03-modules-and-plugins.md](docs/03-modules-and-plugins.md) | 模块契约、服务、静态模块与 DLL 插件 ABI |
| [docs/04-ecs-world.md](docs/04-ecs-world.md) | 组件分层、系统表、实体标识、命令缓冲、存档 |
| [docs/05-rendering.md](docs/05-rendering.md) | 渲染器接入、Capability 层、shader pack、提交顺序 |
| [docs/06-assets-and-scene.md](docs/06-assets-and-scene.md) | Parcel 运行时、场景桥、Prefab、资产句柄 |
| [docs/07-animation-camera-timeline.md](docs/07-animation-camera-timeline.md) | 动画桥、CineRig 适配、Timeline 集成 |
| [docs/08-audio-and-ui.md](docs/08-audio-and-ui.md) | openal-soft、音频系统、RmlUi 与文本 |
| [docs/09-scripting.md](docs/09-scripting.md) | C# 宿主、反射绑定、PropertyBag 热重载、Lua/Python 接口 |
| [docs/10-editor.md](docs/10-editor.md) | ImGui 编辑器、PIE、undo、Prefab 模式、验收 |
| [docs/11-platform-build-deps.md](docs/11-platform-build-deps.md) | PAL、vcpkg、CRT、三平台构建与 CI |
| [docs/12-repo-release.md](docs/12-repo-release.md) | 仓库现状、远端迁移、许可证、改名 backlog |
| [docs/13-roadmap.md](docs/13-roadmap.md) | 12 个月里程碑与验收门 |
| [docs/14-m0-workplan.md](docs/14-m0-workplan.md) | M0 逐任务清单（可直接执行） |
| [docs/15-risks.md](docs/15-risks.md) | 风险登记与砍线触发器 |
| [docs/16-post-beta-backlog.md](docs/16-post-beta-backlog.md) | 地形/水/植被/视频/VFX/网络/AI 等后置项 |
| [docs/17-testing-and-perf.md](docs/17-testing-and-perf.md) | 测试金字塔、golden、基准、CI 门禁 |
| [docs/18-preflight-checklist.md](docs/18-preflight-checklist.md) | 开工前核查：已验证事实、必须决策项、待核实项 |
| [AGENTS.md](AGENTS.md) | 实现期编码代理规则与完成定义 |

## 关键约束

- 世界模型只有一个 `entt::registry`（每会话一个 `hbn::World`），结构变更只允许在 `CommandBuffer::flush()`。
- 渲染器唯一真源为 `E:\Learn\ecs-graphics\renderer`（hdrp-bgfx 的 fork，冻结），上游只取 VFX。
- 所有模块可编译期裁剪；新增能力优先做成模块，不改核心。
- 平台差异只允许出现在 `src/platform/backends/<os>/`。
- 本阶段不改任何模块名（AnimancerCpp / TimelineCpp / CineRig / hdrp-bgfx 保持原名）。
- 单人、12 个月 beta：范围以 `docs/00-vision-and-scope.md` 的砍线为准。

## 实现方式

按 `docs/14-m0-workplan.md` 开始，逐里程碑推进；每个里程碑的验收门写在 `docs/13-roadmap.md`。
实现前先读 `docs/01-decisions.md`，实现中遵守 `AGENTS.md`。
