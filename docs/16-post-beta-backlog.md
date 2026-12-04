# 16 Beta 之后 backlog

排序即建议实施顺序。每项注明进入条件、设计要点、依赖与体量（单人周数）。

> 第 3-6 项（地形、水、植被、HLOD/世界分区、场景流式）已进入规划，
> 模块边界、数据格式、LW0-LW6 阶段与验收见 `docs/23-large-world.md`；
> 渲染按 D031 在 ecs-graphics 与 hdrp-bgfx 双后端支持。
> 动画高级能力（IK/混合树/人形重定向/压缩流式/LOD）见
> `docs/24-animation-advanced.md`。
> AI 与导航（Recast/Detour、NavAgent、BehaviorTree.CPP 行为树）的规划见
> `docs/25-ai-navigation.md`；感知归应用层，不进引擎（D035）。
> 2D 光照已按 D047 落地（PlanarLight/ShadowCaster/Settings、双后端 run、cookie/
> normal/shadow/volume、Parcel/Scene/Prefab/Editor/C#/打包链路）；实现与剩余性能基线见
> `docs/34-planar-light.md`，cross-fork 改动见 `patches/0010-planar-light.md`。

## 1. VFX 运行时与编辑器（4-6 周）

分两阶段，避免在 gameplay/资产层绑定单一渲染器：

- **A（P1 完成，2026-12-01）**：`hbn_vfx` 公共模块 + renderer-neutral
  `VfxEmitter` / `VfxSystem`；CPU 粒子改为共享软边 billboard sprite 批处理，
  不再生成每粒子实体或每 emitter mesh/material；颜色/大小/alpha/发射/寿命曲线、
  camera-facing billboard、排序键和统一 unlit 规范已落地。`VfxSimulation`
  与 Timeline `CpuParticleTarget` 共用同一套模拟，避免两套粒子系统。
  VfxEmitter 已进入场景/Prefab 序列化、编辑器 Inspector 与 C# `Vfx` API
  （Add/Get/Set/Remove/Play/Pause/Restart/Step/PlayRate）；便携 `.vfx.json`
  effect asset 已支持从 asset root 加载，并可用 `gpuAsset` 指向同名 `.vfxb`
  作为 GPU companion（先按 JSON 目录、再按 asset root 解析；
  `hbn.vfx.ecs_gpu_json_d3d11` / `hdrp_gpu_json_d3d11`，
  以及两端 `hbn.integration.game_gpu_json` 覆盖）；便携路径
  `VfxCaps` 的 GPU/光照/阴影为 false，hdrp GPU 路径按后端能力上报。
  `hbn.vfx.*` 覆盖批处理、曲线/排序、回退与像素，已在 ecs-graphics/hdrp-bgfx
  两套构建验证。
- A 的软粒子已补真深度柔化：sprite pass 读取 read-only scene depth，按
  `hdrp-bgfx/vfx` 原始 `softParticleFunction` 计算 world/view depth fade；
  ecs-graphics 与 hdrp-bgfx 共用 softDistance 语义（默认 0.1，VfxEmitter/Inspector/C#/Timeline 可配），普通 SpriteRenderer 为 0。
  这是 D033 授权的最小 ecs-graphics fork 补丁，记录在
  `patches/0002-vfx-soft-sprite-depth.md`。
- 编辑器视口预览已接：`hobi_editor` 每帧运行一次 `VfxSystem`，通过新增的
  `VfxSystem::setCameraBasis` 对齐 `EditorViewportCamera`，按 preview image
  offset 合并 billboard sprites，并在 PIE 启停时 reset runtime；不依赖 GPU pass。
- **B1（P0 完成，2026-12-01）**：同一 `hbn_vfx` API，`VfxEmitter.assetPath`
  非空且后端为 hdrp 时调用 `ForwardRenderer::create/update/destroyVfxInstance`，
  复用 `hdrp-bgfx/vfx` graph/compiler/runtime；支持初始化后动态 spawn/despawn、
  play/pause/restart/step/setPlayRate、完整世界变换、`VfxProperty` 覆盖和
  `Tint`/`Size` 的 opt-in `VfxEffectDesc` 映射。`.vfxb` 缺失或运行时拒绝时回退到
  便携后端并记录警告；hdrp 资产按路径缓存，`reloadGpuAsset` 触发热重载。
  `hbn.vfx.hdrp_gpu_d3d11` 已用相对 `.vfxb` + asset root 验证像素、生命周期与
  打包路径解析。
  B2 已按 D036 落地：`hbn_vfx` 上层保持一份，GPU 提交走统一 `VfxGpuBackend`；
  hdrp 包装现有 VFX runtime，ecs-graphics 通过有界 `ExternalVfxPass` 接入同一
  runtime/adapter（patch 0003）。两个后端都跑 `.vfxb` 与游戏 GPU 截图/像素测试；
  `vfx_smoke` 在 ECS 后端也覆盖 spawn/reload/playRate/pause/restart/step/
  dynamic spawn/despawn 与缺失 `.vfxb` 回退生命周期。ECS 目前只接 unlit 输出，
  lit/shadow 上下文后置。
- 依赖：A 依赖 `hbn_asset` 程序化图像、`hbn_scene`/`hbn_render` sprite pass 与
  `hbn_world`；B 额外依赖 `hbg_gfx`、hdrp VFX adapter 和 entt 适配。
- 要点：便携 `.vfx.json` effect asset 已支持，hdrp GPU 仍用 `.vfxb`；
  Effect 的 create/destroy/transform/property 由 entt 组件驱动；编辑器
  Inspector/C# API 已接；独立 VFX Asset Editor（字段/曲线/CPU 预览/Save/Revert/Reload）
  已落地，后续只剩 GPU 光照/阴影与更细的曲线交互打磨。
- 进入条件：hdrp-bgfx 后端可运行、beta 稳定。
- 风险：hobi World/RenderScene 与 hdrp-bgfx 场景桥接；VFX 编辑器 UI 与 hdrp_app 耦合。

## 2. 视频播放（4-6 周）

- 内容：FFmpeg 动态库、VP9/Opus/WebM、YUV shader、音频时钟、字幕、Timeline 轨。
- 依赖：音频、UI、`RenderService` 纹理上传。
- 要点：自定义 AVIO 从 Parcel bundle 流式读取；worker 解码 + 三缓冲；全屏与场景内两种形态。
- 进入条件：beta 的 UI/音频稳定。
- 风险：专利（H.264/AAC）、软解 CPU、macOS 硬件解码差异。
- 规划（2026-12-01）：V1 直接双后端 GPU YUV，范围含全屏/场景内/音频/
  WebVTT/Timeline；FFmpeg 用 vcpkg 默认动态库，运行时只允许 VP9/Opus/WebM。
  模块边界、阶段、补丁、测试与验收见 `docs/27-video.md`；V0 骨架与 V1
  VP9 解码/AVIO/probe/帧队列/seek/loop/EOF 已落地，`HBN_ENABLE_VIDEO` 默认
  OFF。实际体量按完整视频功能约 4-6 周评估。

## 3. 地形（6-8 周）

- 内容：高度图/分块、clipmap LOD、splat 材质、流式、阴影/GBuffer、笔刷编辑、烘焙。
- 依赖：渲染 Capability、资产管线、编辑器。
- 要点：地形块作为 ECS 实体参与剔除/LOD；世界分区与 HLOD 先于地形或同时做。
- 进入条件：编辑器 v1 与资产导入稳定。
- 风险：接缝、LOD 跳变、显存/带宽、笔刷 undo 复杂度。

## 4. 水（3-4 周）

- 内容：体积定义、平面反射/折射、深度软边、泡沫、浅水散射、水下后处理。
- 依赖：地形（高度/深度）、渲染。
- 要点：优先 planar reflection；SSR 作为降级；性能预算单独统计。
- 风险：透明排序、与体积雾/后处理交互。

## 5. 植被（3-4 周）

- 内容：植被类型、密度图、实例化、风、LOD/交叉淡入、笔刷散布。
- 依赖：地形、ECS 实例化。
- 要点：复用 ECS 批次与实例存储；密度图分层；GPU 剔除。
- 风险：百万实例、阴影开销、风参数同步。

## 6. HLOD 与世界分区（4-6 周）

- 内容：单元格划分、HLOD 代理生成、流式加载/卸载、预算、编辑器可视化。
- 依赖：资产 bundle、场景流式、地形。
- 要点：优先与 1M 实体目标结合；HLOD 由离线烘焙产生。
- 风险：边界接缝、快速移动加载抖动、内存峰值。

## 7. Metal 与 macOS 运行时（3-4 周）

- 内容：metal shader pack、窗口/输入后端、Metal 后端验证、打包。
- 依赖：Capability 层、shader 构建。
- 要点：Apple Silicon 优先；Intel Mac 可选。
- 风险：Metal 特性差异、驱动 bug、CI 无 GPU。

## 8. Linux 运行时（2-3 周）

- 内容：Vulkan 验证、X11/Wayland 窗口、输入、音频、打包（AppImage/deb）。
- 依赖：平台后端、CI。
- 风险：发行版差异、驱动版本。

## 9. 动态插件热卸载（3-4 周）

- 内容：quiesce 流程、资产/回调清理、泄漏检测、编辑器插件面板。
- 依赖：beta 插件 ABI。
- 风险：悬挂回调、线程、第三方库静态状态。
- 详细规划见 `docs/28-plugin-lifecycle.md`：V1 热卸载与编辑器面板（2026-12-02
  Windows Debug/Release 链接与测试通过）；V2 已完成异常/SEH、主线程、配额、看门狗、
  100 次热重载、30 分钟 soak、detach 泄漏隔离与 hostRefs/stickyRef 报告；
  V3 进程外 Mod 沙箱（长期项，D042 规定需单独立项与安全评审；评审草案见
  `docs/30-mod-sandbox-security.md`，见第 17 项）。

## 10. 网络（6-8 周）

- 内容：kcp 传输、消息序列化、RPC、快照/插值、兴趣管理、预测/回滚（分阶段）。
- 依赖：ECS 组件同步、脚本 API。
- 要点：先做局域网同步 demo；权威服务器后置。
- 风险：确定性、作弊、带宽。

## 11. AI 与导航（规划 15-20 周）

- 内容：Recast 烘焙、Detour/DetourCrowd、NavAgent 组件、BehaviorTree.CPP
  行为树/黑板；感知不在引擎范围，由应用层用 NavMesh/物理查询实现（D035）。
- 依赖：地形/场景烘焙、物理（射线）、Parcel 组件 type 25+。
- 风险：动态障碍、流式导航网格、Parcel 修改与依赖接入。
- 详细规划见 `docs/25-ai-navigation.md`。

## 12. 渲染现代化（P2，按 `docs/50-rendering-modernization.md` 实施）

- 状态（2026-12-04）：D065-D070 已登记；W0 进行中（RM-000 文档已写；RM-010 本地冻结 `3d689b2`/`d7cdbb1`，origin 推送待做；RM-020/030 契约与双端 smoke 完成；RM-100/110/120 PSO 缓存、D3D11 warmup、CVar 与冷/热/坏文件测试完成）；双端同批、16 周压缩排期。
- PSO 缓存：Vulkan bgfx pipeline cache 落盘（`PsoCacheConfig` + `BgfxCallback`，40 字节头/checksum/原子替换）；D3D11 只做启动预热/统计（D066）。
- 纹理流送/VT：Parcel 标准材质接入 `.hbnvt` + RawFile 页 blob，磁盘页 + GPU
  page table/physical cache；不移植 ShaderGraph（D067）。
- HDR：HDR10（PQ/BT.2020）+ SDR 回退；UI/视频/截图按 SDR 内容映射（D068）。
- 超分：Vulkan FSR2 2.2.1；D3D11 TAAU；DLSS 仅接口、默认 OFF（D069）。
- 多相机：游戏 RenderTarget + 2 人分屏；UI/HUD 共用、单音频 listener（D070）。
- 详细任务、门禁、性能预算与砍线见 `docs/50-rendering-modernization.md`。

## 13. 完整资产编辑流水线（分阶段，规划）

需求、schema、任务清单与验收见 `docs/44-asset-pipeline.md`（D050/D051）。

- P1A：导入设置/规则/源码依赖图/重导入/贴图与材质热重载（AIP-000..130）。
- P1B：`.hbnmaterial` 材质源、parent/instance、编辑器编辑保存、DCC 提取与全局替换
  （AIP-200..250）。
- P1C：运行时 per-asset 变体 + group、on-demand 加载/释放、variant catalog
  （AIP-300..370）。
- P1D：per-entity 材质参数覆盖（ECS/HDRP 双后端，AIP-400..440）。
- P1E：静态/蒙皮/morph 自动 LOD（AIP-500..540）。
- 后置：材质节点图编辑器、场景多视口/Prefab 覆盖完善、变体 bundle 拆分、
  LOD 全属性 compaction、自定义 shader 参数覆盖。

## 14. GI 改进（4-6 周）

- 更快的离线烘焙；probe 自适应；可选 DDGI/RTGI 评估（不承诺）。
- 现状：dawnbake + lightmap/probe + SSGI 已满足 beta。

## 15. 音频进阶（2-3 周）

- FMOD/Wwise 适配器、动态混音、语音虚拟化优化。

## 16. 物理（基础已完成，进阶后置）

- 已接入 Jolt Physics 5.6：刚体/Box-Sphere-Capsule 碰撞、动态 Transform 写回、
  layer/mask、sensor、接触事件、射线/表面法线查询与施力/冲量/速度读写；C# `Physics` 已接 Raycast/force/impulse/velocity 与 joint 创建/查询/销毁，`Character` 已接 Create/Move/TryGetState；Jolt `CharacterVirtual` 角色控制器已提供原生/C# API、ECS `CharacterController` 自动同步、动画根运动驱动与场景/Prefab/编辑器接入；Jolt Fixed/Hinge/Distance 约束已提供原生 API、ECS `Joint` 自动同步、C# API，以及场景/Prefab/编辑器接入；`createRagdoll/destroyRagdoll` 已提供基于骨骼实体的原生/ECS 与 C# 构建/清理 API，`Ragdoll` ECS 组件已接入场景/Prefab、自动同步与编辑器层级生成；Jolt WheeledVehicle 已提供底盘约束创建/销毁、输入、统计与 C# API，并支持每轮转向/刹车/手刹/悬挂/轮胎及引擎 RPM/曲线、差速器分配、防倾杆调参；`hobi_new_game` FixedUpdate 与编辑器 PIE 已接线。
- 已补车辆场景/Prefab 组件、自动同步与编辑器检查器；`Mesh` 碰撞已通过运行时 `MeshCollision` 烘焙接入 Jolt `MeshShape`；`ConvexHull` 碰撞与退化 Box 回退已接入，离线 `hbn_convex_decomposer` 生成 `.hbnconvex` sidecar，运行时在加载阶段校验并写入 `CompoundCollider`。

## 17. 工具与社区

- 文档站、教程、示例合集、issue/PR 模板、贡献指南。
- 安装器、符号服务器、崩溃聚合、遥测（可选）。
- Mod 沙箱与插件市场（长期）。
- CLI 化第一批已落地：`hobi_cli` 的 `schema`/`project`/`scene`/`entity`/`component`/
  `batch`/`script`/`run`/`package`/`release`，以及 `project doctor` 工具诊断、
  `--audit-log` JSONL 审计与 `tools/hobi.ps1` 路径校验；编辑器 `--project` 与
  Console 命令/JSONL batch 已接入同一命令层。剩余 CLI-014..018 见 `docs/32`。

## 18. 次级运动/布料/软体/破坏（P2，16-20 周）

- 内容：SpringBone；Jolt SoftBody 旗帜/披风；可破坏掩体；角色 Ragdoll +
  独立非蒙皮可拆卸部件；运行时 Voronoi 仅预留接口。
- 依赖：Jolt 5.6 SoftBody、hbn_scene/hbn_physics、hbn_render 动态网格、
  `.hbncloth`/`.hbnfracture` sidecar、scene metadata v6。
- 要点：布料 v1 保留刚体碰撞、无自碰撞；破坏不存档；v1 不做 Editor/C#/Console；
  ecs-graphics 与 hdrp-bgfx 各跑 D3D11 + Vulkan。
- 模块：`hbn_secondary`、`hbn_destruction`，均不在 `hbn_min`。
- 进入条件：beta 发布硬化完成；SM0 双后端 softbody/dynamic mesh spike 通过。
- 当前状态：次级运动基础路径已落地（2026-12-04）——SpringBone、SoftBody、
  `.hbncloth`、场景/Prefab/deferred/cell、packager、session 插值、ECS/HDRP
  `DynamicMeshSink` 与真实 Jolt cloth golden 均通过；v1 不增加 Editor/C#/Console
  入口。`hbn_destruction` 已完成 DES-010..100 的模块骨架、组件、provider 接口、
  `.hbnfracture` 解析/校验/缓存、掩体流程/碎块刚体/冲量、角色 Ragdoll/可拆卸部件、
  Scene/Prefab/deferred/cell metadata 与 packager 校验；DES-110 的 CPU 单测和
  `hbn.destruction.bench_fracture` 已接入，4 组 destruction render golden 待外部
  渲染器恢复。session 已把 SoftBody 源 MeshRenderer 的材质 GUID 与
  cast/receive shadow 转发到 `DynamicMeshDesc`；材质着色绑定、dynamic shadow/
  motion vector 仍待渲染器实现。
- 风险：Jolt SoftBody 仍属 development、双后端动态顶点、Ragdoll 与 Animator 冲突。
- 规划与任务见 `docs/45-secondary-motion.md`、`docs/46-destruction.md`；
  决策 D052-D056。

## 19. 动画/过场编辑器（P1，3 人并行 30-38 周）

- 内容：多层动画图（每层独立状态机/时间/过渡/BlendTree）；bool/float/trigger 参数、
  any-state、exit time、任意过渡打断；Controller 资产热重载 + baked fallback；
  BoneLocal/Property/Morph/Humanoid Clip 编辑与事件；Humanoid Avatar + Bake；
  AvatarMask；原生 Timeline 全量（嵌套/Control/录制/波形/Match/插件）；
  C#/CLI 参数驱动；任意注册属性曲线。
- 依赖：AnimancerCpp encodeClip、scene metadata v7、hbn_scene TimelinePlayerConfig、
  TimelineCpp Host 补齐、Parcel JSON、属性注册表。
- 要点：旧 AnimationStateMachine/BlendTree/Layer 保持 legacy；Graph 模式取代旧 base 选择；
  TimelinePlayerConfig 放 hbn_scene，避免 scene→timeline 反向依赖；
  `.ab` 只写 markers，事件/属性名称走 sidecar；`.abh` 保存保留容器。
- 模块：`hbn_animation`、`hbn_scene`、`hbn_timeline`、`hbn_editor`、`hbn_script_csharp`；
  不新增第三方依赖。
- 进入条件：D061–D064 评审通过；W0–W2 契约冻结；现有 animator/timeline 测试基线通过。
- 风险：多层 Graph 重写 AnimatorSystem；Humanoid 长尾；原生 Timeline 全量 UI；
  任意属性注册表覆盖；C# ABI/序列化版本。
- 规划与任务见 `docs/47-animation-editor.md`、`docs/48-timeline-editor.md`、
  `docs/49-animation-timeline-workplan.md`；决策 D061-D064。
