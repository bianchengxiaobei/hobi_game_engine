# hobi_new

C++20、entt-first、模块化、MIT 开源的实时 3D 游戏引擎。

目标是单人 12 个月交付可用 beta：Windows 运行（D3D11 / Vulkan），Linux 与 macOS 保持编译与
headless 测试常绿，编辑器内嵌（ImGui），玩法脚本以 C# 为主并支持热重载。

## 当前状态

| 项 | 状态 |
|---|---|
| 规划文档 | 完成（v1.0，2026-11-23） |
| 依赖锁定 | `deps.lock.json`：6 个模块全部锁定；ecs_graphics `31483f1`（含 GPU pick/clear/docking + shader pack） |
| 构建依赖 | M0 完成：vcpkg baseline `3cd21e48`、CMake presets、Windows 全量链接 |
| 代码 | M3 完成；M4 验收已满足：RenderDevice/ForwardRenderer、多 submesh EcsDrawSource、相机/灯同步、Camera layer culling、Capability、D3D11/Vulkan 截图 golden、ecs-graphics reference 0-diff、1M forward 基准、skin/morph GPU deformation、GPU compaction 与 Light cookie/IES；M5 完成：Clip 解码/BoneLocal 采样、`AnimatorSystem` 驱动 joint `LocalTransform`、Raw `.ab` GUID 加载、动画事件派发、根运动、属性曲线驱动的动态 morph、glTF 默认 morph weights 导入、morph-only 播放、8 骨稀疏影响蒙皮、Clip 交叉淡化/FadeMode/曲线、Clip 序列 Once/Loop、骨遮罩 override/additive 多层、层权重淡化、End/Marker 状态机、跨 Clip/多层 morph 混合、animated D3D11 golden，以及 1000×8 骨动画基准（空闲中位约 0.5–0.7ms，预算 2.0ms）；M6 ecs-graphics 后端完成：`hbn_camera`/`CameraRig`、CineRig 优先级与混合、procedural body/aim、occlusion query 与 `SceneOcclusionQuery`、`CameraFrame` 输出及 CameraSyncSystem 接线，`hbn_timeline` 的 JSON/TimelinePlayer、Animation/Activation/Signal/Audio/Control 轨道、`PrefabAssetSource`、`CpuParticleTarget` 与 `HBN.CameraTrack`，以及 OpenAL `AudioService`、WAV/OGG 文件/内存/资产增量流式（后台解码）、HRTF、per-bus EFX reverb preset/crossfade、low-pass、逐 voice 遮挡 resolver、原生 Parcel `AudioSourceMixComponent`/`AudioReverbZoneComponent`（`HBN.Audio.*` legacy fallback）与 listener AABB environment zone 与 ECS `AudioReverbZone`、音频总线、ECS `AudioSystem` 与游戏主循环及 `SceneOcclusionQuery` 接线；GPU 粒子/VFX 按 D029 仅在 hdrp-bgfx 后端后置；M7 部分：`hbn_ui` UiService（RML 文档/字体 fallback/JSON 本地化/InputUiFrame 输入捕获、手柄虚拟导航、图片纹理、CSS transform 与字符串数据绑定）与 RmlUi UI pass（view 4095、字体纹理/scissor、D3D11 GPU smoke + PNG golden、离屏 layer、opacity/color-matrix/blur/drop-shadow filter、clip mask/mask-image/box-shadow，1080p 10 文档 GPU 中位约 0.75–0.79ms、预算 0.8ms）；M1 1 小时墙钟 soak 延后 |
| 当前版本 | `v0.0.1-m0`（M0 tag；M2/M3/M4/M5 验收完成，M6 ecs-graphics 后端完成，M7 进行中） |
| 物理 | `hbn_physics` 接入 Jolt Physics 5.6：RigidBody/Collider、Box/Sphere/Capsule、layer/mask、sensor 接触、射线查询（含表面法线）、施力/冲量/角冲量与线/角速度读写、Fixed/Hinge/Distance 原生与 ECS 约束、Jolt CharacterVirtual 角色移动/地面检测、ECS `CharacterController` 自动同步、动画根运动驱动、场景/Prefab/编辑器接入、C# `Physics`/`Character` API（含 joint 创建/查询/销毁与 ragdoll 创建/销毁）、`Joint` 场景/Prefab/编辑器接入、`Ragdoll` 场景/Prefab 持久化与节点引用重映射、`PhysicsWorld::step` 自动创建/更新/移除 ragdoll、`createRagdoll/destroyRagdoll` 原生/ECS 构建、编辑器 ragdoll 检查器与“从层级生成”、Jolt WheeledVehicle 创建/销毁/输入与每轮转向/刹车/悬挂/轮胎、引擎曲线/怠速/最高 RPM、差速器分配/防倾杆调参（原生/ECS 与 C# `Physics`）、`WheeledVehicle` 场景/Prefab 持久化、自动同步与编辑器检查器、Mesh Collider 资产烘焙、`MeshCollisionSettings` 双面碰撞/射线与编辑器 Double Sided、`CompoundCollider` 复合 Box/Sphere/Capsule/ConvexHull 单 body 与编辑器 parts 增删、`ColliderShape::ConvexHull`（退化回退 Box）、离线 `hbn_convex_decomposer` + `.hbnconvex` sidecar 与运行时 CompoundCollider 装载；game FixedUpdate 与编辑器 PIE 已接线 |
| M11 | 本机完成（干净机器与 1h soak 暂缓）：`tools/release.ps1` 已跑通全量 259 测试、sample 打包、包内冒烟、PDB 符号、发布 ZIP/SHA-256/发布清单，并纳入 hello-cube 示例包；`examples/hello-cube` 已接入 RenderScene/相机/灯光、managed SpinScript、Parcel Mesh/Material/WAV/RML 与 RmlUi HUD，并支持 headless 自检与 `package.ps1` 自包含打包 |
| 下一步 | M8 已完成：Tracy zone（`HBN_TRACY=1` 启用）、asset update 统计、ThreadPool 评估、8ms CI 加载门禁、1080p60 综合基准、5 分钟 soak 与 1000 次 load/release 均已接入；1 小时墙钟 soak 按用户要求跳过。M9 C# 脚本已接入 hostfxr/ALC、managed bootstrap、异常隔离、热重载、FlatBuffers PropertyBag 与 ECS Script/ScriptUpdateSystem；managed Entity transform/Exists/Destroy 与 Time/Input/Scene.Load/Assets/Audio/Ui/Physics/Character 已接入；ScriptService 类型 ID/字段元数据/热重载耗时统计已接入；game CLI 脚本运行时已接入；组件 Get/Set/Has 由 manifest 生成；ScriptCompiler 编译触发、watcher 热重载、hbn_editor 的 EditorConsole/ScriptBuildPanel/EditorHierarchy/EditorInspector/EditorCommandStack 与 hobi_editor RmlUi 脚本/可点击/过滤/上下排序/拖拽改父级/Shift/Ctrl 多选/Ctrl+A 全选/多选中心 gizmo/可编辑位置/旋转/缩放与元数据/Script 检查器/编辑 Undo/Redo、键盘文本输入、编辑器相机轨道/缩放/聚焦、示例立方体 RenderScene 预览、鼠标轨道/缩放、LocalTransform 实体立方体预览/地面网格/统计/选中高亮、GPU 场景点选（CPU 回退）/X/Y/Z 移动/旋转/缩放 gizmo/世界本地坐标/Shift 吸附、CommandBuffer 递归删除/浅拷贝、PIE 独立 World 快照与 play World 脚本 tick、`hbn_packager` 自包含打包 CLI（运行时 DLL/资产/脚本 + run.bat）、编辑器 Package 面板及 Parcel manifest 资产浏览器（列表/过滤/选择/递归依赖树/MeshAsset 按钮与拖拽插入场景）、编辑器内存 Prefab 创建/CommandBuffer 实例化、`.hbnprefab` 保存/加载、资产浏览器 PrefabAsset 扫描/拖拽实例化、独立 Prefab World 编辑、实例属性 Apply/Revert、组件增删同步、实例子实体增删 Apply、完整实例重建、嵌套 PrefabSource 保存/实例化保留、按 GUID 的嵌套模板刷新、场景内 PrefabSource 元数据保存、嵌套实例属性 Apply/Revert、Q 选择/框选、GPU 场景点选（CPU 回退）、Script 属性编辑/增删、组件增删、层级折叠/启用切换/New scene/View camera、MeshRenderer 材质覆盖与 Camera/Light/AudioSource/AudioListener/AudioReverbZone/Decal/ReflectionProbe/LocalFog/RigidBody/Collider/Animation/Morph 检查器与 manifest 资产网格预览已接入；GPU 场景点选、Camera per-view clear color 与 ImGui 调试停靠层已接入；hdrp-bgfx 后端与 VFX/entt 适配后置 |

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
.\tools\run-tests.ps1 -Mode ui     # 只跑 hbn.ui.*，不跑 render_smoke
.\tools\run-tests.ps1 -Mode video  # 需 HBN_ENABLE_VIDEO=ON
.\tools\run-tests.ps1 -Mode anim -Filter "animator loops a clip sequence"
.\tools\run-tests.ps1 -Mode full   # 跨模块/CMake/每日/CI
```

`auto` 按改动选择 `quick/anim/data/render/ui/video`，只构建必要 target；UI-only 改动
走 `ui`，不跑 `render_smoke`；`full` 不必每个
功能都跑。全量模块构建、`hobi_new_game` 和 CI 命令见
[docs/11-platform-build-deps.md](docs/11-platform-build-deps.md)。

## 文档索引

| 文档 | 内容 |
|---|---|
| [CHANGELOG.md](CHANGELOG.md) | 版本变更与 M0 已知限制 |
| [docs/00-vision-and-scope.md](docs/00-vision-and-scope.md) | 定位、beta 范围与砍线、非目标、成功标准 |
| [docs/01-decisions.md](docs/01-decisions.md) | 决策记录（D001-D064），实现时不得擅自推翻 |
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
| [docs/19-release-rehearsal.md](docs/19-release-rehearsal.md) | M11 发布演练、符号、干净机器与 soak |
| [docs/20-quick-start.md](docs/20-quick-start.md) | 构建、测试、示例、编辑器、打包快速开始 |
| [docs/21-script-api.md](docs/21-script-api.md) | C# 脚本生命周期、Entity/服务 API、热重载 |
| [docs/22-editor-manual.md](docs/22-editor-manual.md) | 编辑器面板、快捷键、PIE、资产/Prefab/打包 |
| [docs/23-large-world.md](docs/23-large-world.md) | 大世界规划：世界分区/流式、HLOD、地形、植被、水、cell 编辑与 LW 阶段 |
| [docs/26-sprite-pipeline.md](docs/26-sprite-pipeline.md) | `.spritesheet` v7 格式、Skin 控制网格、Sprite Mask、Sprite Editor 操作、draw mode、限制与双后端截图回归 |
| [docs/29-sprite-advanced-roadmap.md](docs/29-sprite-advanced-roadmap.md) | Sprite 深化：S1 Atlas、S2 secondary/`_AlphaTex`、S3 CPU 骨骼蒙皮、S4A Sprite Mask、S4B Box2D 2D 物理与 C# API 已落地 |
| [docs/30-mod-sandbox-security.md](docs/30-mod-sandbox-security.md) | V3 进程外 Mod 沙箱安全评审：威胁模型、IPC/Job Object/Windows 隔离、验收与待决 |
| [docs/31-physics2d.md](docs/31-physics2d.md) | S4B 独立 Box2D 2D 物理：组件、sprite 形状、层掩码、sensor、关节、C# API、数据格式与限制 |
| [docs/34-planar-light.md](docs/34-planar-light.md) | 2D 光照（PlanarLight）：4 blend style、cookie、法线、阴影、体积光、sorting/light layer、双后端与全数据链路 |
| [docs/35-ai-scripting.md](docs/35-ai-scripting.md) | AI 脚本快速开始：Nav/BehaviorTree C# API、ScriptAction 自定义节点、示例与打包 |
| [docs/42-input-system-v2.md](docs/42-input-system-v2.md) | Input 2.0 规划：动作资产、手柄/原始输入、重绑定、C#、编辑器与 CLI 输入计划 |
| [docs/27-video.md](docs/27-video.md) | 视频模块：FFmpeg/VP9/Opus 解码、AVIO/probe/帧队列/seek/loop、PCM/A-V 同步、fullscreen+surface GPU YUV；V5e 已落地，surface/fullscreen golden、字幕/overlay、HBN.VideoTrack、Scene/Prefab、编辑器 Inspector、C# Video API、raw 打包与 game/editor 接线已完成 |
| [docs/47-animation-editor.md](docs/47-animation-editor.md) | 动画图/Clip/Humanoid/AvatarMask 编辑器需求、数据契约与 AE-* 任务 |
| [docs/48-timeline-editor.md](docs/48-timeline-editor.md) | 原生 Timeline 编辑器、运行时补齐、属性曲线与 TL-* 任务 |
| [docs/49-animation-timeline-workplan.md](docs/49-animation-timeline-workplan.md) | 3 人并行执行计划、周计划、门禁与 DoD |
| [AGENTS.md](AGENTS.md) | 实现期编码代理规则与完成定义 |

## 关键约束

- 世界模型只有一个 `entt::registry`（每会话一个 `hbn::World`），结构变更只允许在 `CommandBuffer::flush()`。
- 渲染器唯一真源为 `E:\Learn\ecs-graphics\renderer`（hdrp-bgfx 的 fork，冻结）；`HBN_ECS_ROOT` 为空时可用 `HBN_HDRP_ROOT` 启用 hdrp-bgfx 降级后端（见 `docs/05`）。
- 所有模块可编译期裁剪；新增能力优先做成模块，不改核心。
- 平台差异只允许出现在 `src/platform/backends/<os>/`。
- 本阶段不改任何模块名（AnimancerCpp / TimelineCpp / CineRig / hdrp-bgfx 保持原名）。
- 单人、12 个月 beta：范围以 `docs/00-vision-and-scope.md` 的砍线为准。

## 实现方式

按 `docs/14-m0-workplan.md` 开始，逐里程碑推进；每个里程碑的验收门写在 `docs/13-roadmap.md`。
实现前先读 `docs/01-decisions.md`，实现中遵守 `AGENTS.md`。
