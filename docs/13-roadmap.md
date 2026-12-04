# 13 路线图（单人，12 个月 beta）

月份按 4 周计；每月末有验收门。任何里程碑超期 2 周触发 `docs/15-risks.md` 的砍线规则。

## M0 基础设施（0 - 0.5 月，2026-11-24 完成，tag `v0.0.1-m0`）

交付：

- 仓库止血：ecs-graphics 配 remote 并分批提交；Parcel 克隆合并；hdrp 分批提交；
  input/anim/camera 对接已有远端；timeline 已首次推送；本仓库初始化。
- 各仓库补 MIT LICENSE 与 THIRD_PARTY_NOTICES 占位。
- 模块库化：引擎以 `EXCLUDE_FROM_ALL` 引入模块并关闭 test/demo/tool；补齐无开关的模块可执行目标。
- 完成 `docs/18` 的前置验证；确定 ImGui/GLFW 单份方案。
- `vcpkg.json`、`CMakePresets.json`、`cmake/{Modules,Platform,Dependencies,Crt}.cmake`。
- 模块契约、`hbn_min`、`plugins/hello`、诊断（日志/崩溃/Tracy）。
- CRT 统一；`deps.lock.json` 双模式。

验收：

- Windows Debug/Release 全链接；Linux/macOS 编译脚本可执行（本地先验 Windows）。
- `hbn_min --smoke` 通过；示例插件加载/卸载通过；无 LNK2038。

## M1 World 与帧循环（0.5 - 1 月，功能完成；1 小时墙钟 soak 延后）

交付：

- `World`、`SystemScheduler`、`CommandBuffer`、`PersistentId`、事件。
- 平台窗口（Win32 后端）+ insys 输入挂接 + 时间服务。
- 空场景循环：BeginFrame -> ... -> EndFrame -> Present。
- CI 三平台编译 + headless ctest。

当前进度（2026-11-24）：

- `hbn_input` 以 insys `GlfwBackend` 建立 Move/Jump/Fire action 快照；无 insys 时降级为 stub。
- `hbn_app::FrameLoop` 连接平台窗口、TimeService、InputService、World::runFrame 与 present 回调；
  `hobi_new_game` 使用 headless frame loop。
- `hbn_frame_loop_smoke`、`hbn_app_window_smoke`、`hbn_input_smoke` 与
  `hbn.platform.window_state` 覆盖阶段顺序、输入 action、窗口 resize/minimize。
- `hbn.input.smoke` 通过确定性按键事件注入验证 Move 对角归一化、Jump 按下/释放。
- `tools/soak.ps1` 记录 realtime 空场景循环的进程内存曲线；216000 帧加速冒烟通过。
- 按用户要求，连续 1 小时墙钟 soak 延后，不阻塞 M2；M1 完成时测试为
  Debug/Release 54/54、全量 56/56。

验收：

- 阶段顺序正确；结构变更只在 EndFrame 生效；连续运行 1 小时无泄漏。
- 输入 action 快照可读；窗口 resize/最小化正常。

## M2 资产运行时（1 - 2 月，功能完成）

交付：

- `AssetService`（Parcel AssetSystem/ResourcePackage/AssetHandle）。
- 异步加载、优先级、帧预算、泄漏报告。
- 网格/纹理/材质/Skin 注册到 RenderScene；占位资源。
- 资产浏览器所需 manifest 查询接口。

当前进度（2026-11-24）：

- 新增 `hbn_asset` 与 `AssetService`：Parcel `AssetSystem`/`ResourcePackage`/
  `AssetHandle` 封装、异步加载、优先级、帧预算、句柄 generation/slot、manifest 查询、
  `Leaks()` 报告；无 Parcel 时降级为 stub。
- 新增 `RenderAssetRegistry`：Mesh/Texture/Material 解析到 `hbg::render::RenderScene`，
  保留 Parcel GUID→scene index/stable id 映射；材质纹理引用重映射，Mesh 子材质映射，
  skin weights 转为 hbg boneWeight/skinInfluence，morph target 转换。
- 占位 image/material/mesh；无 hbg 时 API 返回明确错误。
- 资产测试覆盖空 manifest、缺失资产、RawFile、损坏 bundle、packed Mesh/Texture/
  Material、材质纹理重映射、Skin/Morph、占位资源、clear、材质纹理依赖自动加载；
  常规 58/58、全量 62/62。
- 打包示例场景的异步纹理依赖帧实测主线程更新 `0.435ms`，测试门槛 `< 2ms`。
- `hobi_new_game` 已接入 `AssetScene`：加载打包的示例 Mesh/Material/Texture，注册到
  RenderScene，BeginFrame 流式更新，退出释放句柄；`hbn.integration.game_assets`
  覆盖示例资产全量加载、场景计数与零泄漏。包内 `.vfx.json` 可通过
  `--vfx-effect` 创建便携 `VfxSystem` runtime，在 Update 阶段模拟并将 billboard
  sprites 追加到同一 RenderScene；`--scene` 解码包内 `.hbnscene`，经
  `SceneLoader` 实例化 Camera/MeshRenderer/VfxEmitter，再由 `SceneResolveSystem`
  生成 RenderObject 并走同一 runtime；`--vfx-expect-particles` 用于包内冒烟断言。
  `--window --render` 复用 FrameLoop 原生窗口初始化 `RenderDevice`，AssetScene
  内部相机同步到 RenderScene，并在 present 后渲染/`--screenshot` 输出；场景
  Mesh 经 `SceneResolveSystem` 注册为 `RenderObject`，与便携 VFX billboard 同帧
  出图。`hbn.integration.game_render_pixels` 解码截图并校验 mesh/VFX 像素覆盖，
  ECS/D3D12 与 HDRP/D3D12 均已验证。HDRP 游戏侧也会把 `RenderDevice` 传给
  `VfxSystem`，场景/CLI 的 `.vfxb` 走 GPU 实例路径，`--vfx-expect-gpu` 断言。

验收：

- 示例资产全部加载；主线程单帧阻塞 < 2ms；退出无泄漏；损坏 bundle 有错误路径测试。

## M3 场景与存档（2 - 3 月）

交付：

- `SceneLoader`（SceneData -> 引擎组件）与全部映射。
- 场景设置（pipeline/frame/postprocess/shadow/fog）加载。
- 存档写回与版本迁移框架。
- Prefab 基础实例化（独立 World）。

当前进度（2026-11-24）：

- 新增 `hbn_scene` 与 `SceneLoader`：Parcel `SceneEntityRecord`/`ComponentChunk` 映射为
  `Name`/`Parent`/`Children`/`LocalTransform`/`Layer`/`Disabled` 及 Camera、Light、
  MeshRenderer、Decal、ReflectionProbe、LocalFogVolume、Audio、RigidBody、Collider、
  Script、AnimationPlayer、SkinBinding、MorphWeights、CharacterController、Joint、
  WheeledVehicle、Ragdoll、MeshCollisionSettings、CompoundCollider；24 类标准组件全部映射。
- 场景实体沿用 Parcel `SceneEntityId` 作为 `PersistentId`；加载完成后推进 ID 分配器，
  层级按场景顺序构建，缺失父节点/重复 ID/环/组件解码失败均回滚已创建实体。
- `SceneData` 使用 pimpl 隔离 Parcel；`SceneLoader::decode` 解析 Parcel 二进制，
  `SceneLoader::load` 从 `AssetService` 的 `AssetKind::Scene` 句柄复制场景后实例化。
- 新增 `SceneSettingsLoader`：按场景内 5 个设置 GUID 异步加载 pipeline/frame/
  postprocess/shadow/volumetric fog，映射为引擎无关的 `hbn::scene::SceneSettings`；
  字段与校验对齐 Parcel `settings_bridge.cpp`，枚举值对齐 `hdrp-bgfx`；无引用时使用
  引擎默认 profile，缺失/类型错误/校验失败均走失败路径。
- 新增 `SceneWriter`：按 `PersistentId` 遍历 World，写回实体记录、名称/层级/变换/
  layer/flags 和全部场景组件；`SceneWriter::encode` 生成带 `HBNS` 版本头的引擎场景
  封装，`SceneLoader::decode` 同时兼容原始 Parcel 场景字节。
- 新增 `SceneWriter::save` 原子写：先写 `<path>.tmp`，成功后经
  `IFileSystem::replaceFile` 原子替换目标；写入/替换失败清理临时文件并保留旧档。
- 新增场景迁移框架：`registerSceneMigration(from, to, fn)` 注册字节迁移链；
  `kSceneFormatVersion` 当前为 1，旧版本封装在 Parcel 解码前逐级迁移，缺失迁移或
  版本过高会报错。
- 新增 `Prefab`：从 `SceneData` 提取根实体子树到独立 staging `World`，实例化时克隆
  全部实体/组件、重新分配 `PersistentId`、重映射 Skin 关节/Joint connected/
  WheeledVehicle chassis/Ragdoll bones 与层级，并写入
  `PrefabSource{guid, sourceId, root}`；支持指定目标父节点与根局部变换。
- 测试覆盖完整组件映射、层级/变换、ID 预留、损坏组件回滚、损坏场景字节、Parcel
  打包 SceneAsset 的异步加载、5 类场景设置资产加载与映射、World 往返保存/重新加载、
  0→1 迁移、原子 save 的写入/替换失败保留旧档，以及 100 个 Prefab 实例的实体/ID/来源
  稳定性；M3 阶段验收时全量 73/73、常规 61/61。

M3 验收已满足；Prefab 属性覆盖与嵌套后置到编辑器阶段。

验收：

- 场景往返一致；层级/名称/变换正确；失败回滚；Prefab 实例 100 个稳定。

## M4 渲染闭环（3 - 4 月）

交付：

- RenderWorld 提取、EcsBatchBuilder、EcsDrawSource、ForwardRenderer 提交。
- 灯/相机从 ECS 同步；Capability 层。
- D3D11 + Vulkan 截图回归；1M 静态基准。

验收：

- 截图与 reference 0 差异；1M forward 基准达到 ecs-graphics 基线（D3D11
  2.03–2.27ms / Vulkan 约 2.0–3.7ms vs reference 2.80/2.89ms）；后端切换不改业务代码。

当前进度（2026-11-25）：

- 新增 `hbn_render` 模块与 `hbn::components` 别名层（只 `using` 导出 `hbg::ecs` 渲染组件）。
- `updateLocalToWorld` 按 `Parent` 根到叶组合 `LocalTransform` 的 TRS，输出
  `hbn::components::LocalToWorld`；检测层级环并拒绝部分写入。
- `EcsBridge` 持有独立 `RenderWorld`、`InstanceStore`、`BatchTable` 与
  `EcsBatchBuilder`，通过 `extractAll` 提取可渲染实体并重建 batch；CPU 模式可测试。
- `EcsBridge::setRenderScene` 后暴露 `EcsDrawSource`：opaque submesh 输出 persistent
  DrawItem，transparent submesh 展开为逐实例 DrawItem，实例缓冲来自共享 InstanceStore。
- `hbn_scene::SceneResolveSystem` 将 `MeshRenderer` 的 Mesh/Material GUID 经
  `RenderAssetRegistry` 解析为 `MaterialMeshInfo`、`RenderBounds` 与
  `RenderFilterSettings`；全部 submesh 独立解析材质，opaque/transparent 绘制项按
  submesh 拆分。
- `EcsBridge::initializeWithResources` 将 `InstanceStore` 绑定到 GPU
  `ResourceManager`；`RenderDevice` 封装 bgfx 设备与 `ForwardRenderer` 生命周期、
  draw source、resize 和帧提交，`RenderSubmitSystem` 串联 ECS 更新与
  `ForwardRenderer::render`。
- `CameraSyncSystem`/`LightSyncSystem` 从 ECS `Camera`/`Light` + `LocalToWorld`
  重建 `RenderScene` 相机与灯光；相机按 priority 降序，缺少变换的实体跳过。
  `CameraSyncSystem` 同步保存 `CameraViewState`（clearColor/cullingMask/priority），
  `RenderSubmitSystem::setCameraCullingMask` 将 active mask 传给 `EcsBridge`；
  `EcsBridge` 在 opaque/transparent/deform DrawItem 生成前按
  `RenderFilterSettings.layer` 过滤。新增 `hbn.render.layers_d3d11/_vulkan` 验证
  两个同 batch cube 中仅 layer 0 可见。
- `RenderDevice::capabilities()` 暴露 compute、间接绘制、遮挡查询、3D 纹理、readback、
  纹理/Draw 上限与 D3D11/Vulkan shader profile；未初始化时保持 Unknown/零。
- D3D11/Vulkan 冒烟实际正向渲染一个 ECS cube，相机与灯光来自 ECS 同步，校验
  `opaqueInstances=1`、`ecsDrawSource=true`、能力字段与 PNG 截图（640x360）；截图
  与 `tests/golden/hbn_render_smoke.png` 逐字节一致，两后端共用同一基线。
- 新增 `hbn.render.reference_*`：按 `ecs-graphics` 原工具 `--mode=reference` 的
  3-cube lit 场景、相机和灯复现 640x360/5 帧 reference；D3D11/Vulkan 输出与原工具
  截图逐字节一致（3339B，SHA256
  `8ADE6E1F86955E9A93F135B35D127F1D9D8E3610BC69B605485F68455AEB5A39`）。`RenderDevice` 新增
  `setShadowsEnabled` 以对齐 reference 关闭阴影。
- 新增 `hbn.render.bench_static_*`：Release 60 帧 / Debug 20 帧，Release 1M 实体 /
  100k 可见，Debug 200k / 100k；首次全量提取、batch 构建与 128,000,000B 上传后，
  静态帧不再调用 bridge update。场景已对齐 `ecs_render_smoke --ecs-bench`：lit default
  材质、太阳光、相机 `(0,1.5,6)`、400x250 静态网格、逐实例 world bounds，关闭阴影。
  命令路径按视锥输出 99 条 `EcsDrawCommand`，partial/live 不足的 batch 走 GPU
  compaction；HBN 提交 98400 实例、225 draws、400 compacted，reference 逐实例剔除后
  为 99200、227 draws。Release 1280x720 60 帧本机中位：D3D11 1.57–2.31ms、Vulkan
  2.32–2.45ms（宿主负载敏感）；同场景 forward reference 中位 D3D11 2.803ms、Vulkan
  2.888ms（原记录的 D3D11 1.996ms 是 deferred 路径，不可跨路径比较）。中位预算
  16.6ms、Debug 40ms（宿主余量）；初始化 update 约 2.2–2.7s，`gpu_memory` D3D11 约
  1.09GB、Vulkan 约 572MB。D3D11 仍有偶发 p95 尖峰（约 13–33ms，宿主相关），中位
  与平均均不高于 reference。
- 新增 skin draw source：`hbn::SkinBinding` 移到 `hbn/world/skin.hpp`，`EcsBridge`
  按 joint `PersistentId` 查 `LocalToWorld`，用
  `inverse(meshWorld) * jointWorld * inverseBind` 生成 mesh-local palette；skinned
  mesh 展开为 per-entity/per-submesh `DrawItem`，设置 `skin`、`forceSeparateBatch`。
  D3D11/Vulkan skin 截图分别以
  `hbn_render_skin_d3d11.png`（2026B）、`_vulkan.png`（2025B）为基线；单测校验
  2-bone palette 的平移与逐实例 draw。
- `EcsDrawSource::prepare` 接入命令路径：视锥 batch/instance 剔除、透明实例命令展开、
  compacted instance ranges；Renderer 在 compute shader 可用时自动启用 GPU
  compaction，否则 CPU 拷贝 fallback；存在 skin item 时关闭命令路径。新增
  `hbn.render.culling_*`：两个同 batch cube 一个在视锥内、一个完全在外，校验
  `opaqueInstances=1`、`commands=1`、`compacted=1` 与截图（共享 D3D11/Vulkan 基线）。
- 新增 GPU deformation 通路：`hbn_render` 链接 `ecs_deform`，`EcsBridge` 为 skin/morph
  实体维护 `DeformationFrame`，实现 `updateDeformation/deformationFrame/resetDeformationHistory`；
  `RenderDeviceConfig::gpuDeformation` 默认开启，compute 可用时启用 renderer 的
  GPU dense1/dense2/dense4/sparse skinning 与 morph compute pass，并保留上一帧
  deformed positions 供运动矢量。`RenderFrameStats` 新增 `gpuDeformation`、
  `deformationDispatches`。新增 `hbn.render.morph_d3d11/_vulkan`：morph-only cube
  通过   `BlendShapeWeights` 位移并由 compute shader 输出，D3D11/Vulkan 分后端基线；
  skin 测试也校验 GPU deformation 已激活。
- 新增 Light cookie/IES：`RenderAssetRegistry` 增加 `AssetKind::IesProfile`、
  cookie 像素视图与 IES profile 缓存；`LightSyncSystem::setAssetRegistry` 从 ECS
  `Light` 的 cookie/IES GUID 采样出 legacy/native cookie 与 8 段 IES cutoff，缺失
  资产关闭效果并计入 `missingAssets`。新增 `hbn.render.cookie_d3d11/_vulkan`
  检查斑点 cookie 截图与 GPU cookie atlas 绑定。
- 测试覆盖变换层级/旋转/缩放、层级环拒绝、RenderWorld 提取、batch 重建、资产解析、
  多 submesh draw source、skin palette、GPU skin/morph deformation、视锥/compaction、
  相机/灯同步、Camera view state 与 layer culling mask、cookie/IES 资产采样、
  Capability 默认状态、1M 静态基准、正向渲染提交、skin/morph/cookie/culling/layer
  截图与 ecs-graphics reference 0-diff；当前全量 259 个用例、常规 170 个。

Camera clear color 的 renderer 消费接口已接入（active camera → `ForwardRenderer::setClearColor`）；
GPU 场景点选已接入；动态动画驱动的 skin/morph 权重已在 M5 接入。

## M5 动画（4 - 5 月）

交付：

- Animator 池、Clip 加载、调色板上传、动态 skin、morph 权重。
- 根运动、事件派发。

验收：

- 蒙皮/morph golden 通过；1000 实例在预算内；根运动开关正确。

当前进度（2026-11-27）：

- 新增 `hbn_animation` 模块：`AnimationClip::decode` 解码 AnimancerCpp `.ab`
  BoneLocal 数据，`Skeleton`/`Pose` 为引擎侧类型；`AnimationClip::Sampler`
  缓存 anim skeleton 并输出局部 TRS，`AnimatorSystem` 按实体/Clip 复用；
  Humanoid clip 暂返回明确错误。无 AnimancerCpp 时模块以 stub 编译，单测覆盖
  解码、采样、非法骨架与空数据。高级能力（IK/混合树/动画图/人形重定向/压缩流式/LOD）
  规划见 `docs/24-animation-advanced.md`。
- `hbn_scene::AnimatorSystem` 已接入：从 `SkinBinding` + joint 层级构造 Skeleton，
  按 GUID 加载 RawFile `.ab`（或 `decodeClip` 注入），推进播放时间并把 Pose 写回
  joint `LocalTransform`；渲染前调用 `updateLocalToWorld` 后现有 `EcsBridge`
  自动生成 skin palette。
- 新增 `hbn.animator.*` 单测与 `hbn.render.animated_d3d11`：运行时编码 Clip、
  驱动单骨 skin，校验 GPU deformation 与 5 帧提交；animated 场景现含属性曲线驱动
  的 morph target，并匹配 `hbn_render_animated_d3d11.png` golden。
- Morph-only：`AnimatorSystem` 不再要求 `SkinBinding`，仅有 `AnimationPlayer +
  MorphWeights` 的实体也会推进 Clip、派发事件并写权重；新增
  `hbn.render.animated_morph_d3d11` 与 `hbn_render_animated_morph_d3d11.png` golden。
- 多骨/稀疏 skin：新增 8 骨条带场景，每顶点 8 个线性混合影响（>4），走
  hbg sparse skin compute path；`hbn.render.animated_sparse_d3d11` 校验 8 骨写入、
  deformation dispatch 与 `hbn_render_animated_sparse_d3d11.png` golden。
- 过渡、序列与 End：`AnimationPlayer.fadeDuration` 在 `clipIndex` 变化时做 Pose
  交叉淡化（TRS 混合）；`fadeMode` 对齐 Animancer 的六种模式，`fadeCurve` 可
  重映射进度曲线；`sequenceMode=Once/Loop` 按 `clips` 顺序自动推进并在边界
  派发 End；`layers` 支持按骨遮罩的 override/additive 层与权重淡入淡出；
  `AnimationStateMachine` 支持 End/Marker 转移并优先于 sequence。单测覆盖 50% 混合、
  NormalizedFromStart、二次曲线、序列推进/循环、层叠加/权重淡化、状态机转移与 End 去重。
- 动画事件：`AnimationClip::events` 暴露 marker；`AnimatorSystem` 跨帧/循环检测
  并 `enqueue` `AnimationEvent` 到 dispatcher，含首帧/循环边界去重。
- 根运动：`animation::extractRootMotion` 计算根骨世界 delta；`applyRootMotion`
  开关把 delta 累加到 owner `LocalTransform`，并将顶层根骨局部姿势还原为 bind pose。
  循环 Clip 回绕按分段累计，跳过端点/起点跳变，覆盖正向、反向与一帧多循环；
  关闭 `applyRootMotion` 时 owner 不再位移。
- 动态 morph：`AnimationClip::properties/sampleProperty` 暴露 `.ab`
  `PropertyChannel`；`AnimatorSystem` 按 morph target 名或 `morph.<index>` 绑定，
  更新 `MorphWeights` 并同步 `hbg::ecs::BlendShapeWeights`；SceneResolve 导入 glTF
  默认 morph weights 并自动创建缺失的 `MorphWeights/BlendShapeWeights`。
- 多 Clip/多层 morph：crossfade 对源/目标属性通道按 `fadeWeight` 插值，target-only
  从 0 进入、source-only 淡出到 0；`layers` 的 morph 按层序 override/additive，
  层权重归零或移除时恢复基础值。绑定按 Clip GUID 缓存，在 `targetNames`/权重数量
  变化时重建，覆盖多 target 动态改名；单测覆盖跨 Clip、双 morph 层和 target 重绑定。
- 1000 实例预算：新增 `hbn.animator.bench_1000`，1000 个 8 骨蒙皮实例在 Release
  60 帧下仅计时 `AnimatorSystem::update`；本机空闲时中位 0.48–0.65ms，
  低于 2.0ms 上限。`AnimationClip::Sampler` 与逐实体/逐 Clip sampler 缓存消除了
  每帧重建 anim skeleton，Clip 表改用 16 字节 GUID 哈希避免字符串键分配；M5
  验收项完成。
- Animator ECS/热路径：Clip 指针按 generation 缓存（`setClip`/`clearClips` 失效）、
  layer/event scratch 复用、skeleton cache reserve；新增缓存失效单测。
- 1D/2D 混合树核心：新增 `AnimationBlendTree`（Linear1D、Directional/Cartesian
  2D、相位同步、端点/未排序阈值、dominant 事件、冲突校验）；已接 layers、
  dominant root motion、morph、scene metadata v3、Prefab/deferred 与编辑器
  Inspector；8 条混合树单测。
- IK 核心：新增两骨 IK 求解器、`AnimationRig`/手/脚/头部 look-at IK 组件、
  ground query 注入与 hand/foot/look-at animator 接线；IK 组件已接入 scene
  metadata v3、Prefab/deferred 与编辑器 Inspector；look-at 已接 body/eyes 权重与
  clampWeight，脚部已接 ground normal/target rotation 与 hipOffset；IK 增加
  `AnimationIKIssue`、ground query/miss 统计与 `setIKChainBudget()`；root-motion
  回归覆盖 IK 不污染 raw previous pose；animator 组 44、scene 39 个用例通过。
- 离线人形重定向第一批：新增 `hbn_anim_retarget`（`.ab`/`.anim` → 目标
  BoneLocal `.ab`），支持 1.35x 自动缩放、缺失目标骨回退、固定帧解码验证、
  目标 skeleton/manifest sidecar、`--validate` 复核与 CLI；`HBN_BUILD_ANIM_RETARGET`
  默认开启，`anim_retarget` 组 5 个用例通过。
- 离线动画压缩第一批：新增 `hbn_anim_compress`（`.abh` v1 + keyframe reduction、
  FNV-1a hash、epsilon 验证、decompress/info、可选 chunk 表），并接入
  `AnimationClip::decode` 自动识别/拼接；流式 LRU、异步 worker 与每帧安装预算
  已接入；verify 超差默认 0.9 倍 epsilon 重试（最多 4 次，`--no-adaptive-epsilon`
  关闭），原始 Take001 默认 `--epsilon 0.001` 第 2 次成功。时间/TRS 量化仍待做。
- 人形正式资产路径：`hobi_new_game` `AssetScene` 通过 `AssetService` 加载 Parcel
  MeshAsset/MaterialAsset/TextureAsset，SceneAsset 走 `SceneLoader`，RawFile `.ab`
  由 `AnimatorSystem` 按 GUID 驱动 `SkinBinding`，resolver 结果经 `EcsBridge` 绘制；
  `--scene` 读 `.hbnscene`，`--scene-asset` 读 Parcel SceneAsset。新增
  `hbn_sample_pack --humanoid` fixture 与 `hbn.integration.game_humanoid_assets`、
  `game_humanoid_render/pixels`。Parcel `AnimationClipAsset` 在场景激活时按
  `SkinBinding` 顺序转为 BoneLocal Clip，实际 GLB headless 已验证 13 个
  animator/采样和 `motion=12.7853`，D3D12 screenshot 也已验证；离线 `.ab`
  烘焙工具仍待做。render_smoke 的 `--humanoid-mesh` 仅保留为开发兜底。
- Animator LRU 第一批：`setClipCacheBudget` 按 decoded memory/clip 数淘汰空闲
  Clip，`AnimationPlayer.clips` 引用会 pinning 驻留，新增
  `residentClips/streamingBytes/evictedClips/decodeMs` 统计；
  `AnimationClip::decodeAsync()` 与 `AnimatorSystem::decodeClipAsync()` 已接入
  decode worker future 队列与 update 轮询，AssetService RawFile ready 路径复用该
  队列，`setDecodeWorkerCount()` 可调整 worker 数，`setDecodeBudget()` 限制每次
  update 安装的完成结果数；跨系统引用计数仍待做。
- 动画 LOD 第一批：新增 `AnimationLOD`（full/half/low/cull 距离、最大 stride）、
  `AnimatorSystem::setViewPosition`，按距离节流采样并累计 `dt`，事件/根运动/morph
  按累计区间推进，跳过帧保留上一帧 joint 姿态；reduced/skipped 不执行 IK，
  统计 `lodFull/lodReduced/lodSkipped`。组件已接入 scene metadata v5、Prefab、
  deferred 与实例化；原生编辑器 Inspector 与 C# Tools 面板已接，采样按实体相位错峰。

## M6 相机与时间线（5 - 5.5 月）

交付：

- CineRig 适配器、CameraService、ViewState 输出。
- TimelinePlayer、基础轨道（Animation/Activation/Signal/Audio/Control）。

验收：

- 虚拟相机切换/混合正确；Timeline 轨道事件在指定帧触发；暂停/缩放正确。

当前进度（2026-11-27）：

- `hbn_camera` 模块已落地：`CameraRig` 定义优先级、焦距/裁剪/正交/Dutch、
  clear color 与 culling mask；`CameraService` 在 LateUpdate 同步 rig，使用
  CineRig brain 完成优先级选择与默认混合，输出 `CameraFrame`（世界位置/朝向、
  镜头、aspect、clear color、culling mask、active camera ID/priority）；单个
  `followTarget/lookAtTarget`（实体或 `CameraTargetGroup`）通过 `Follow` body
  与 `HardLookAt` aim 接入，也可切换 `ThirdPersonFollow` body 与
  `ThirdPersonAim` procedural aim，目标组支持 Center/Average 与 Manual/Average；
  `occlusionEnabled` 等参数通过 `CameraOcclusionQuery` 驱动 CineRig `Deoccluder`；
  `scene::SceneOcclusionQuery` 提供基于 `Collider` AABB 的物理 provider，
  `CameraPipeline` 默认接线。
- CineRig 缺失时降级为最高优先级 rig 直出，fallback 同样应用 Dutch，并在 HBN
  侧求解普通实体目标跟随与 lookAt，且近似处理 third-person body/procedural
  aim（不做 damping、碰撞与目标组计算）；`hbn_camera_tests` 覆盖 Cut 切换、
  2 秒 EaseInOut 混合、镜头/视图输出、实体 follow/lookAt、CineRig 目标组、
  third-person body/procedural aim、occlusion query deocclusion、rig/目标组销毁与 reset。
- `CameraSyncSystem::setCameraFrame()` 已接线：CineRig 帧成为
  `scene.cameras.front()`/`cameraStates()[0]`，ForwardRenderer 使用其实际 view，
  ECS `Camera` 保留为次级视图；`hbn.asset.camera sync` 覆盖覆盖帧、镜头矩阵与
  clear/culling 输出。`scene::CameraPipeline` 固定 rig → frame → scene 顺序，
  `hbn.asset.camera pipeline` 覆盖 rig 驱动与销毁回退；`render_smoke` 每帧经
  pipeline 同步相机，无 rig 时回退 ECS 相机。
- `hbn_timeline` 模块已落地：`TimelinePlayer` 组件（资产 GUID、state/time/speed/
  loop/bindings）、`TimelineService` JSON 资产加载与按 `PersistentId` 绑定；
  Animation 轨道从 `SkinBinding` 建骨架并把解码 `.ab` 的 Pose 写回 joint
  `LocalTransform`；Activation 通过 `CommandBuffer` 增删 `Disabled`；Signal/
  Audio/Control 产生事件并进入 `entt::dispatcher`；Control 轨经
  `timeControlsInHierarchy()` 驱动绑定 target 的 Start/SetTime/Stop，
  `searchHierarchy` 会递归 `Children`；`updateDirector` 驱动子层级嵌套
  `TimelinePlayer`，父 player 先更新、被控 player 同帧只 evaluate。Prefab Control
  通过 `registerPrefabInstance` 激活预实例化对象池，池为空时可用
  `registerPrefabSource` 在运行时创建实例；clip 退出时停用并归还/销毁；
  Particle Control 通过 `registerParticleTarget` 调用外部粒子运行时，内置
  `CpuParticleTarget` 提供确定性 CPU 模拟；`PrefabAssetSource` 从 Parcel 场景
  资产加载 prefab；`HBN.CameraTrack` 驱动绑定 CameraRig 并在 clip 退出时恢复。
  `hbn_timeline_tests` 覆盖 marker 帧、seek 不触发通知、暂停/速度、Control
  子层级/嵌套 Director、prefab 池与运行时 source、`PrefabAssetSource`、CPU 粒子、
  camera track 与 Animation 轨道。
- `hbn_audio` 模块已落地：OpenAL 后端、内存/文件/资产增量 WAV/OGG 解码（后台 `StreamDecoder`）、clip/voice
  生命周期、3D listener、总线增益、HRTF 请求、per-bus EFX reverb
  preset/crossfade、per-bus low-pass、逐 voice occlusion resolver
  （`AudioSource` occlusion 字段与 `AudioSystem::setOcclusionResolver`）、
  listener AABB environment zone、`AudioReverbZone` ECS 发布、原生 Parcel
  `AudioSourceMixComponent`/`AudioReverbZoneComponent`（`HBN.Audio.*` Script
  仅作 legacy fallback）、`AudioSystem`（`AudioSource`/`AudioListener`、层级位置同步、
  优先级/距离虚拟队列与低优先级 voice 抢占）与 `TimelineAudioEvent` 消费；
  游戏主循环已接入 `SceneOcclusionQuery` 遮挡 resolver，无设备时保留逻辑 voice。
- M6 在 ecs-graphics 后端完成：Parcel 包级 range streaming、实体/目标组 follow、
  CineRig procedural body/aim、`CameraOcclusionQuery` deocclusion、物理 provider、
  prefab 资产加载器、专用相机轨与 CPU 粒子已接入。D030 的 A/P1 阶段已落地共享
  billboard sprite 批处理、曲线/排序/unlit、场景/Prefab/编辑器/C# 与 Timeline
  共用 CPU 模拟；B1 已接 hdrp `.vfxb` GPU 路径；B2 按 D036 落地：
  ecs/hdrp GPU 提交共用 `VfxGpuBackend`，上层 VFX 逻辑只维护一份，ECS 通过
  `ExternalVfxPass` 接入共享 VFX runtime（当前 unlit 输出）；ECS `vfx_smoke`
  已覆盖 GPU reload、playback、动态 spawn/despawn 与缺失资产回退。
  编辑器视口已接一次/帧的 `VfxSystem` 预览与 `setCameraBasis` 视口相机对齐；
  便携 sprite pass 已在 ecs/hdrp 双后端接入 scene-depth 软粒子（D033）。
  `render_smoke` 与 `hobi_new_game` 场景/VFX 会话已接入 `CameraPipeline`，固定
  `CameraRigSystem -> CameraFrame -> RenderScene` 顺序；游戏 VFX world 每帧同步，
  无 rig 时回退场景 `Camera`。

## M7 音频与 UI（5.5 - 6.5 月）

交付：

- openal 后端、WAV/OGG/Timeline 音频事件、AudioSource/Listener `AudioSystem` 与
  总线、优先级/距离队列、低优先级 voice 抢占、clip/file/memory/asset 增量
  streaming、OGG、HRTF 请求、per-bus EFX reverb preset/crossfade、low-pass、
  逐 voice 遮挡 resolver、服务级 environment zone、ECS `AudioReverbZone`、原生
  Parcel `AudioSourceMixComponent`/`AudioReverbZoneComponent` 与包级 raw range
  streaming 已落地。
- RmlUi 渲染接口、文档加载、输入路由、字体与本地化基础：已落地 `hbn_ui`
  `UiService`、RmlUi geometry/texture/scissor pass（view 4095）、主/fallback 字体、
  平铺 JSON 本地化与 `data-l10n`；`InputService::uiFrame` 已接 insys 鼠标/键盘
  文本与手柄虚拟导航，UI 捕获会阻断游戏输入；PNG/JPEG 等编码图片经 bimg 解码
  后上传为 RGBA8；CSS transform 已通过 `SetTransform` 矩阵应用到顶点；`hbn`
  数据模型字符串绑定已接入。CSS layer 使用全屏 RGBA8 离屏 target 与预乘 alpha
  合成；opacity/brightness/color-matrix/blur/drop-shadow filter、clip mask、
  `mask-image` 与 box-shadow 的 `SaveLayerAsTexture` 已接入；layer target 共享
  D24S8 stencil，内容写入全尺寸 layer 后在 composite 阶段应用 scissor。1080p 10 文档 GPU 中位约
  `0.75–0.79ms`，已提供 `--warmup/--budget-ms` 验证入口。基础与 effects 截图
  分别与 `hbn_ui_smoke_d3d11.png`/`hbn_ui_effects_d3d11.png` 按单通道 <=2、
  差异像素 <=0.1% 的容差比较；容差 runner 支持显式关闭以回到字节比较。

验收：

- 3D 定位/总线/静音正确；中英混排与 DPI 正确；1080p 10 文档 UI pass
  GPU 中位 < 0.8ms（p95 仅诊断）。

## M8 线程与性能（6.5 - 7 月，完成；1 小时 soak 按用户跳过）

交付：

- Parcel ThreadPool 升级评估；流式加载预算（cell 内实体/时间切片、驻留 cell
  上限、bake 每 cell 上限、`StreamingStats` 与 Tracy plot）；Tracy 关键 zone（已接入
  `hbn_profile`、主线程名/`FrameMark` 与帧、World、Asset、UI、Render device
  zone；`AssetService::updateStats()` 已输出 last/max update 毫秒；
  `--asset-budget-ms`/`--max-scene-update-ms` 已接入 game asset scene，CI
  以 8ms 防退化、参考机目标 2ms）。TracyClient 在 Windows 使用 delay-load，
  `HBN_TRACY` 未设置时 zone 关闭且不加载 DLL；需要采集时显式设 `HBN_TRACY=1`。
- ThreadPool 评估：Parcel 当前 `ThreadPool` 已支持硬件并发度（默认 0 自动、上限
  64）、延迟任务、取消与 OS 线程命名，暂不 fork 升级；游戏 asset scene 保持
  1 worker 以限制流式内存/卡顿，后续用采样包和多 worker 压测决定。
- 通用 fork-join Job 系统（`hbn::jobs`，core）：POD/SoA 数组的 `parallelFor`，
  调用线程参与并 join；未初始化即内联，`HBN_ENABLE_JOBS=OFF` 编译为内联，
  `initializeFromEnvironment()` 读取 `HBN_JOBS=off` 关闭。首个消费者为地形 chunk
  网格生成（结果与串行逐字节一致，
  `hbn.terrain.terrain chunk mesh is identical with parallel jobs`）；第二个消费者为
  VFX/Timeline 的 `VfxSimulation` 粒子积分：粒子数达到 16384 才进入 `parallelFor`，
  发射、删除和 GPU 提交仍串行，串行/并行逐粒子结果一致；基准
  `hbn_jobs_bench` 与 `hbn_vfx_particles_bench` 只校验结果一致与粗预算，不作为
  加速比门槛。ECS 仍单线程，不引入 Job 图。游戏与编辑器入口已通过
  `initializeFromEnvironment()` 接线，`HBN_JOBS=off` 可在运行期关闭。

- 资产稳定性：1000 次 load/release 循环已纳入 asset 测试，检查零 active handle
  与空 `LeakReport`；同时修复 Parcel `OperationScheduler` 完成操作未从
  `scheduled_` 移除导致复用地址的新操作被跳过的问题。
- 进程级 soak：`tools/soak.ps1` 支持资产包与 `--no-audio` 参数；默认 Tracy gate
  下 5 分钟资产场景 PrivateMemory 增长约 0.1MB（<1MB）。按用户 2026-11-28 要求，
  1 小时墙钟 soak 先跳过；以 5 分钟资产场景与 1000 次 load/release 作为当前证据。
- 1080p60 综合基准：`hbn.render.bench_composite_d3d11` 组合 1M 静态实体与 10 个
  RmlUi 文档，CPU/GPU 中位约 2.88/2.82ms（预算 16.6ms）；动画 1000x8 骨与
  独立 UI 预算由现有基准覆盖。脚本预算归入 M9。

验收：

- 参考场景 1080p60；加载无 > 2ms 卡顿；内存无持续增长。

## M9 C# 脚本（7 - 8.5 月，完成）

交付：

- hostfxr/ALC/FlatBuffers、托管 API、类型注册、PropertyBag。
- 热重载与失败回滚；编辑器脚本编译触发。

已接入：原生 FlatBuffers `PropertyBag`、ECS `Script`/`ScriptState` 与
`ScriptUpdateSystem`、managed Entity transform/Exists/Destroy、managed `Time`
（DeltaTime/UnscaledDeltaTime/Elapsed/Frame）、`Input` snapshot、`Scene.Load`
与 `Assets.Exists`/`Audio.Play`/`Ui.SetText/SetVisible` 回调、
`ScriptService::types()/typeId()` 稳定 FNV1a 类型元数据、场景 ScriptProperty
初始化 State、State 快照到 `ScriptState.blob` 并从 blob 恢复、game CLI 脚本运行时、
manifest 生成的组件 Get/Set/Has（LocalTransform/Layer/Camera）、`ScriptCompiler`
dotnet build 触发与错误采集、轮询 watcher + `ScriptHotReloadController` 及
build/reload/total 毫秒统计、`hobi_editor` ImGui 编辑器壳 + 可点击层级/可编辑变换
检查器/变换 Undo-Redo/相机轨道缩放聚焦/PIE 独立 World 快照与 play World 脚本 tick
ImGui 壳；MeshRenderer 资产网格桥接、GPU 场景点选与 ImGui 编辑器面板已接。`[ScriptField]`/`[ScriptState]`
字段元数据已接入，M9 功能完成。

验收：

- 改脚本 < 3s 生效且状态保留；异常隔离；1000 实例 < 1.5ms。

## M10 编辑器与打包（8.5 - 10.5 月）

交付：

- 层级/检查器/视口/gizmo/资产浏览器/控制台/统计/设置。
- PIE（第二 World）、Undo/Redo、选择与拾取。
- 基础 Prefab 编辑；打包面板与 CLI 打包器。

已接入编辑器内存 Prefab 创建与 CommandBuffer 实例化（Create/Instantiate prefab，纳入 Undo）；Prefab `.hbnprefab` 保存/加载、资产浏览器 PrefabAsset 扫描/拖拽实例化与独立 Prefab World 编辑（Edit/Exit prefab）已接；实例属性 Apply/Revert、组件增删同步、实例子实体增删 Apply、完整实例重建、嵌套 PrefabSource 保存/实例化保留、按 GUID 的嵌套模板刷新、场景内 HBNS `PrefabSource` 元数据、嵌套实例属性 Apply/Revert、Q 选择工具、MeshRenderer/Camera/Light/AudioSource/AudioListener/AudioReverbZone/Decal/ReflectionProbe/LocalFog/RigidBody/Collider/Joint/WheeledVehicle/Ragdoll/Animation/Morph 检查器、基于 manifest 资产的 MeshRenderer 真实网格/材质与 submesh 覆盖预览、GPU 场景点选（CPU 回退）、Q 框选、Script 属性编辑/增删、组件增删、层级折叠、启用切换、New scene、View camera、Camera per-view clear color、ImGui 主菜单与 Viewport/Panels/Inspector 停靠、多选 AABB 线框、C# Tools 声明式 UI 原型（nethost + JSON + collectible ALC 热重载 + 实体列表选择 + Name/Disabled/Transform/MeshRenderer/SpriteRenderer/Camera/Light/AudioSource/RigidBody/Collider/RigidBody2D/Collider2D/Joint2D/Joint/CharacterController/WheeledVehicle/Ragdoll/AudioListener/AudioReverbZone/Decal/ReflectionProbe/LocalFog/Morph/Animation/BlendTree/IK/CompoundCollider/VideoPlayer/Script/SpriteMask/NavAgent/NavMeshVolume/BehaviorTree/VfxEmitter 编辑 + Components 增删）已接。

已接入 `hbn_packager` CLI：复制运行时 DLL、Parcel 资产和可选 managed 脚本，
生成自包含 `package.json`/`run.bat`；编辑器 Package 面板已接入并调用该 CLI；
Parcel manifest 资产浏览器（列表/过滤/选择/递归依赖树、MeshAsset/PrefabAsset 按钮与拖拽插入场景）已接。

验收：

- `docs/10-editor.md` 验收清单全部通过；PIE 10 次无泄漏；打包产物可独立运行。

## M11 Beta 硬化（10.5 - 11.5 月）

交付：

- 示例工程（场景/角色/脚本/音频/UI）。
- 文档：快速开始、构建、脚本 API、编辑器手册。
- 崩溃收集与符号；发布流程演练。

本机完成：`tools/release.ps1` 完成构建/全量测试/示例资产打包/包内冒烟/PDB
符号/发布 ZIP/SHA-256/发布清单的发布演练，并把构建出的 hello-cube 示例包并入清单；MSVC 优化构建默认生成 PDB，
`hobi_new_game` 使用 `/DEBUG:FULL`；干净机器与 1 小时 soak 的执行手册在
`docs/19-release-rehearsal.md`。`examples/hello-cube` 已提供 RenderScene/相机/灯光、
managed SpinScript、Parcel WAV 音频与 RmlUi HUD，并支持窗口与 GPU-free headless 自检；
示例已通过 `AssetService`/`RenderAssetRegistry` 加载 `hello_cube` Parcel Mesh/Material，
并通过 `openRaw` 加载 WAV/RML；可用 `examples/hello-cube/package.ps1` 打成自包含 zip；
用户文档已补 `docs/20-quick-start.md`、`docs/21-script-api.md`、`docs/22-editor-manual.md`；
`HBN_USE_LOCAL_DEPS=OFF` 的全 fetch 干净构建已完成 259/259；按用户要求，干净机器验证与 1 小时 soak 本轮暂缓。

验收：

- 干净机器按文档构建成功；示例工程 1 小时稳定；release 包可运行。

## M12 缓冲（11.5 - 12 月）

- 修复、性能、文档、发布；不接新功能。

## P2 次级运动/布料/软体/破坏（当前排期，2026-12-03 起）

按 D052-D056 与 `docs/45-secondary-motion.md`、`docs/46-destruction.md` 实施；
不改变已发布的 beta 门禁，排在 M11/M12 后的当前开发窗口，预计 16-20 人周。

交付：

- `hbn_secondary`：SpringBone（发饰/尾巴/饰品链）；Jolt SoftBody 旗帜/披风，
  固定点与骨骼跟随，保留刚体碰撞、v1 无自碰撞；`.hbncloth` sidecar。
- `hbn_destruction`：预碎片可破坏掩体；角色 Ragdoll + 独立非蒙皮可拆卸部件；
  `FractureProvider` 预留运行时 Voronoi；破坏不存档。DES-010..100 已落地模块
  skeleton、`Destructible`/`DestructibleState`、provider POD 接口、
  `.hbnfracture` 解析/校验/缓存、`DestructionSystem` 掩体流程/碎块生成、碎块刚体/凸包回退/冲量、
  角色 Ragdoll/可拆卸部件、Scene/Prefab/deferred/cell metadata 与 packager 校验。
- `hbn_render`：后端无关 `DynamicMeshSink`；SEC-080/090 已落地 ECS 与
  hdrp-bgfx dynamic pass、dynamic VBO/IBO 和两后端 D3D11/Vulkan smoke；
  SEC-130 已加 flag/cape × 两后端 × D3D11/Vulkan 的 8 个 golden、
  真实 Jolt SoftBody 固定点/落地碰撞的 ECS D3D11 与 HDRP D3D11/Vulkan golden，
  以及 SpringBone 性能门禁；材质/shadow/MV 待后续。SEC-100 已接 session 的
  SoftBodyState → DynamicMeshSink、fixedAlpha 插值与 RuntimeStats。
- Scene metadata v6 + Prefab/`instantiateDeferred`/packager；SEC-110 已落地
  SpringBone/SoftBody 场景与 Prefab 往返，SEC-120 已落地 `.hbncloth` 基础校验；
  v1 不改 Parcel schema。
- v1 不做 Editor/C#/Console 调试入口；SEC-140 已收尾文档与发布说明，
  Editor/C# 后置到量产工具链阶段。

阶段：

| 阶段 | 内容 | 周期 | 门禁 |
|---|---|---|---|
| SM0 | Jolt SoftBody + DynamicMeshSink 双后端双 API spike | 3 周 | 4 组出图；混合蒙皮角色+布料；go/no-go |
| SM1 | SpringBone 组件/求解/碰撞/LOD/场景/Prefab | 2-3 周 | 100 角色 × 4 链 × 8 骨预算；动画 golden 0-diff |
| SM2 | `.hbncloth`、SoftBody、骨骼跟随、动态网格 | 5-6 周 | 8 旗 + 4 披风；4 组 golden |
| SM3 | 掩体破坏 + 角色 Ragdoll/可拆卸部件 | 4-5 周 | 32 碎块；角色 4 部件；场景/Prefab |
| SM4 | 集成、打包、模块矩阵、性能、文档 | 2-3 周 | `-Mode secondary` 全绿；`hbn_min` 不回归 |

砍线顺序：披风骨骼跟随 → HDRP 布料 → 角色可拆卸部件 → 软体/碎块规模；
D3D11/Vulkan 双后端四组覆盖不砍。详见 `docs/45`/`docs/46` 的风险与任务表。

## P2 渲染现代化（当前排期，2026-12-04 起）

按 D065-D070 与 `docs/50-rendering-modernization.md` 实施；不改变已发布的
beta 门禁，双端同批、16 周压缩排期。顺序固定为 PSO → 纹理流送/VT → HDR10 →
超分 → 多相机/RT/分屏；VT 是关键路径。

交付：

- PSO：Vulkan bgfx pipeline cache 落盘；D3D11 启动预热/统计；关闭/损坏缓存安全回退。
- 纹理流送/VT：Parcel 标准材质 `.hbnvt` + RawFile 页 blob，磁盘页 + GPU page
  table/physical cache；关闭时回退现有全量 mip 路径；不移植 ShaderGraph。
- HDR10：Windows D3D11/Vulkan HDR10 swapchain + SDR 回退；UI/视频/截图按 SDR
  内容映射；SDR golden 0-diff。
- 超分：Vulkan FSR2 2.2.1（bgfx compute 移植）；D3D11 TAAU；DLSS 仅接口，
  默认 OFF、无 NGX 依赖。
- 多相机：`.hbnrt` RenderTarget + `CameraOutput`（scene metadata v9）+
  `RenderView`/`renderViews()`；游戏 RT + 2 人分屏；UI/HUD 共用、单音频 listener；
  编辑器视口复用同一路径。

门禁：G0 基线/契约、G1 PSO、G2 VT、G3 HDR、G4 超分、G5 多相机、G6 收口；
每个门禁要求 ecs-graphics 与 hdrp-bgfx 双端 D3D11/Vulkan 通过、关闭特性 0-diff。
任务、性能预算、patch 与砍线见 `docs/50-rendering-modernization.md`。

## P0 性能与调试工具链（规划）

按 D049 与 `docs/43-debug-tools.md` 规划 Profiler 窗口、Debug Draw、运行时
CVar/Console、RenderDoc/PIX marker 与帧调试入口；任务按 `DBG-*` 分阶段落地，
DBG-001..016 已完成；DBG-017 代码完成，RenderDoc 手工验证待；DBG-018 已完成（定向回归：双后端 debug/smoke 与 console/profiler；全量矩阵交 CI）；DBG-019 已完成（docs/l10n/CHANGELOG/patch 同步）。

## 后 Beta：大世界（规划）

`docs/16` 第 3-6 项（地形、水、植被、HLOD/世界分区、场景流式）已开始规划，不改变
beta 里程碑。大世界渲染按 D031 在 ecs-graphics 与 hdrp-bgfx 双后端一等公民；
按 D032，自动 cell 分区提前到 LW1、轻量纹理驻留提前到 LW3。
模块、数据格式、LW0-LW6 阶段、验收与待决项见 `docs/23-large-world.md`。

## 后 Beta：AI 与导航（规划）

`docs/16` 第 11 项（Recast/Detour、NavAgent、BehaviorTree.CPP 行为树）已开始
规划，不改变 beta 里程碑。按 D035：导航用 `recastnavigation`，行为树用
`BehaviorTree.CPP` 4.10，AI 组件扩展 Parcel type 25+，感知归应用层、不进引擎。
模块、数据格式、AI0-AI5 阶段、验收与待决项见 `docs/25-ai-navigation.md`。
导航 tile 复用 `docs/23` 的 cell/slot 流式生命周期。

当前进度（2026-12-04）：AI0 spike 完成（Recast/Detour、BehaviorTree.CPP、
Parcel 探针、CharacterController）；AI1 已落地 Parcel type 25-27、引擎
`NavAgent`/`NavMeshVolume`/`BehaviorTreeAgent` 与 SceneLoader/SceneWriter/
Prefab 往返；AI2/AI3 已落地 `hbn_nav` 构建/查询/多 tile、`NavMeshService`、
`NavAgentSystem`（26 用例/4306 断言通过）、DetourCrowd/Steering、路径预算/
取消、area mask/区域代价、off-mesh link、alwaysLoaded pin 与直接移动回退；
独立 `hbn_nav_bake` CLI 已构建并通过 `--demo`/grid 集成，支持
`--source=render|collision|both` 与 `--report` JSON。AI4 `hbn_ai` 已实现
BehaviorTree.CPP XML/JSON、内置节点、黑板与输出队列（8 用例/49 断言通过）。
AI5 已生成 C# `NavAgent`/`NavMeshVolume` 组件与 `Nav` helper，编辑器支持 AI
组件 Add/Remove、字段/资产 GUID/黑板编辑、`--navmesh` navmesh 边线/tile overlay
与路径折线，以及 AI 页签后台 Bake/Cancel、参数/进度/结果/source hash、
render/collision/heightfield 几何来源、按 `NavMeshVolume.center/extents` 范围裁剪和缺失 tile 热力图；Door off-mesh 已接入
`NavTraversalEvent`/动画事件。三平台 AI CI matrix、应用层感知示例与 30 分钟
soak 手册已补充。`hbn_packager` 已校验
`.hbnnav`/`.hbnbt` 并新增 AI 资产集成测试；C# AI 黑板、ScriptAction 自定义节点
与 Nav.SamplePosition/IsPathPending/Warp 已接入（host ABI v7）；200/1000 agent、
路径查询、600 帧 soak、1 km² 烘焙与峰值 working set 基准已通过；NAV/AI 关闭矩阵
contract 与 `hbn_min` smoke 通过。

## 后 Beta：视频（V1-V3b 解码/音频/全屏+surface GPU）

`docs/16` 第 2 项（FFmpeg/VP9/Opus、YUV shader、字幕、Timeline 视频轨）按
D008/D038 规划，不改变 beta 里程碑。V1 直接做 ecs-graphics 与 hdrp-bgfx
双后端 GPU YUV，范围含全屏、场景内、音频、WebVTT 与 Timeline；FFmpeg 用
vcpkg 默认动态库，运行时只允许 VP9/Opus/WebM。模块边界、阶段、补丁与验收
见 `docs/27-video.md`；V0 骨架、V1 VP9 解码/AVIO/probe/帧队列/seek/loop/EOF、
V2 Opus/PCM/A-V 同步、V3a fullscreen GPU YUV 与 V3b ecs/hdrp surface pass
已落地，`HBN_ENABLE_VIDEO` 默认 OFF，surface/fullscreen golden、WebVTT/SRT 字幕/UI overlay、HBN.VideoTrack、Scene/Prefab 往返、编辑器 Inspector、C# Video API、raw 打包与 game/editor 状态接线已落地。

## 后 Beta：Sprite 深化（S1-S4B 核心已落地）

当前 S1/S2/S3/S4A 已落地（v7 skin、v6 atlas、Parcel v5 page/skin cook、
secondary image slots、`_AlphaTex` 内置 alpha mask、CPU 控制网格蒙皮、
Sprite Mask stencil interaction）；S4B 的独立 Box2D 2D 物理已落地：
`RigidBody2D`/`Collider2D`/`Joint2D`、场景/Prefab 往返、sprite physicsShape
烘焙、层掩码、sensor、raycast 和 joint。2D Inspector 与 C# `Physics2D`
API 已接入。数据格式、跨仓库边界、验收和待决项见
`docs/29-sprite-advanced-roadmap.md`，实现细节见 `docs/31-physics2d.md`。

## 后 Beta：2D 光照（PlanarLight，已落地）

按 D047 在 ecs-graphics 与 hdrp-bgfx 双后端实现 Sprite 2D 光照：Freeform/Sprite/
Point/Global、4 个 blend style、Sprite/Point cookie、2D 法线贴图、投影/self/软阴影、
体积光/体积阴影、精确 sorting layer 与 light layer，以及 Parcel/Scene/Prefab/Editor/C#
全链路。代码使用 `PlanarLight`/`PlanarShadowCaster`/`PlanarLightStyle` 等独立命名，
不复制参考实现源码或资源。渲染 run 管线、entt 缓存、数据/作者链路与测试状态见
`docs/34-planar-light.md`；双 fork 改动记录在 `patches/0010-planar-light.md`。
当前实现已通过 ECS D3D11/Vulkan 与 HDRP D3D11 的 planar/cookie/normal/shadow/
volume/coexist golden，性能基线仍按 `docs/34` PL-T03 跟踪。

## 后 Beta：CLI 化与 AI 开发接入（P0-P3 已落地）

按 D046，新增 `hobi_cli`（JSON/JSONL、`schema --json`）、`hbn_editor::SceneDocument`/
`EditorCommandService` 与 `hbn_session` 运行时组合层；`hobi_new_game`、编辑器 PIE、
`hobi_cli run` 共用完整场景运行时，并接入完整 Parcel import/pack 与 `package`/
`release` 流水线。规划、任务清单与验收见 `docs/32-cli-and-ai.md`。

P0/P1 已交付 2 周纵切（项目创建、批量场景编辑、脚本构建、运行截图与 CLI demo）；
P2 的 SESSION-004 可选运行时服务（audio/timeline/UI/VFX/nav/AI/streaming）、SESSION-005
`hobi_new_game --scene-runtime`（源码/包内场景、场景脚本、`--report-json`）、SESSION-006
编辑器 PIE RuntimeSystems 迁移（复用脚本服务、2D 物理、10 次启停回归）与 P2c 默认入口
切换（普通 `--scene` 走 session，高级技术演示参数保留 legacy）已接入。P3 的
CLI-011 `package build/run/verify`、CLI-012 `release`、EDITOR-001 `--project`、
EDITOR-002 Console 命令/Undo/JSONL batch 与 CLI-013 doctor/audit/toolchain 硬化已落地；
编辑器 Console 复用 `EditorCommandService`，写命令进入 Undo。P4 的 CLI-014（组件 codec）
已完成；CLI-015..018（确定性输入/trace、性能/规模、AI templates/recipes、CI 接入）
已在 `docs/32` 标记完成，证据见 `hbn.cli.input.replay`、`hbn.cli.scale`、
`hbn.cli.package` 与每日 CI 的 `-Mode cli` 步骤。

## 后 Beta：资产管线（规划）

按 D050/D051 实施导入设置、源码依赖图、重导入/热重载、`.hbnmaterial` 材质源与实例、
运行时 per-asset 变体 + group、per-entity 材质参数覆盖，以及静态/蒙皮/morph 自动 LOD。
范围包括 Parcel `.parcelmeta` v2、`ImportDB` variant、variant-aware pack、MeshAsset v3
LOD 和双后端 material override；`hbn_asset_import` 为可选模块，不进入 `hbn_min`。
分期、任务 ID、schema、验收与砍线顺序见 `docs/44-asset-pipeline.md`；AIP-000/010/020/030/035/040/050/060/080/090
已完成（模块骨架、ProjectConfig 资产字段、source 扫描/meta 状态、ImportDB 合并、导入规则、
源码依赖图、后台 import/pack job、EditorSimulate/reloadManifest、registry reload），AIP-070 的
`asset import/sync`、ASSET-002 的 `asset pack/verify` 与 ASSET-003 的模板 glTF
源资产 import+pack 也已完成；AIP-100 的项目模式、
EditorAssetImport 数据层、Import 面板与 typed controls，以及 AIP-110 watcher/debounce/
manifest reload 与 AIP-120 的 image/material/sprite 覆盖同步已落地（UI smoke 待补）；
AIP-300..AIP-410 的 catalog、variant registry、编辑器 UI、C# HostApi v17、打包运行时验证、材质覆盖元数据与 ECS 映射已完成；
AIP-420 已完成：ECS `MaterialPropertyRegistry` 接线通过 `hbn_render_tests` 11/11（167 assertions），HDRP variant material + D3D11 golden 通过；
后续按 AIP-430..AIP-670 逐项推进。

## 后 Beta：输入系统 2.0（规划）

当前 `hbn_input` 只使用 insys 的三个硬编码动作（`Move/Jump/Fire`），并关闭
Raw Input/XInput/HID；insys 本身已具备动作资产、重绑定、控制方案、原始输入与
输入资产编辑器。按 `docs/42-input-system-v2.md` 分阶段落地动作资产、手柄/原始输入、
重绑定与覆盖持久化、C# API、编辑器 Input 面板，以及 `hobi_cli input *` 和
`run --input-plan` 确定性输入计划。不改变 beta 里程碑；实现前按该文档
`IN2-*` 任务逐项验收。

## 物理基础（已完成，进阶后置）

`hbn_physics` 已接入 Jolt Physics 5.6：RigidBody/Collider 同步、动态 Transform
写回、Box/Sphere/Capsule 碰撞、layer/mask、sensor 接触事件、射线/表面法线查询、施力/冲量/角冲量与线/角速度读写、Fixed/Hinge/Distance 原生约束；C# `Physics.Raycast`/force/impulse/velocity、joint 创建/查询/销毁与 `Character` API 已接入；Jolt `CharacterVirtual` 角色控制器已提供原生 API、C# API、ECS `CharacterController`
自动同步、动画根运动驱动与场景/Prefab/编辑器接入；游戏 FixedUpdate 与编辑器 PIE
已接线；约束场景/Prefab/编辑器接入完成；`Ragdoll` ECS 组件已接入场景/Prefab（type 21）、自动创建/更新/移除、骨骼引用重映射与编辑器检查器/层级生成，底层 `createRagdoll/destroyRagdoll` 仍提供原生/ECS 构建 API 与 C# API；Jolt WheeledVehicle 已提供底盘约束创建/销毁、油门/转向/刹车输入、统计与 C# API，并支持每轮最大转向角/刹车/手刹/悬挂频率/阻尼/轮胎摩擦及引擎曲线/怠速/最高 RPM、差速器分配、防倾杆调参；`WheeledVehicle` ECS 组件已接入场景/Prefab、自动同步 Jolt 约束与编辑器检查器；`Mesh` 碰撞由 SceneResolve 从 MeshRenderer 资产烘焙到 `MeshCollision`，物理侧使用 Jolt `MeshShape`（无烘焙数据时回退 Box）；`MeshCollisionSettings`（type 22）支持双面碰撞、双面射线与预留 `convex`/`walkable`，双面通过复制反向绕序三角形实现；`CompoundCollider`（type 24）支持 Box/Sphere/Capsule/ConvexHull 局部 part，物理侧生成单个 Jolt `StaticCompoundShape` 并为每个 part 使用 `RotatedTranslatedShape`，场景/Prefab/编辑器 parts 文本与增删已接入；`ColliderShape::ConvexHull` 从 `MeshCollision` 顶点构建 Jolt `ConvexHullShape`，退化输入回退 Box 并累计 `convexHullFallbacks`；离线 `hbn_convex_decomposer` 生成 `.hbnconvex` sidecar，运行时校验 source hash/settings 后写入 `CompoundCollider`，step 内不做分解。

## 后 Beta：动画/过场编辑器（P1，规划）

按 D061–D064 实施完整动画与过场编辑：多层动画图、bool/float/trigger 参数、每状态
BlendTree、any-state/exit time/可打断过渡、Controller 资产热重载与 baked fallback、
Clip 全类型（Bone TRS/Property/Morph/Humanoid）编辑、Humanoid Avatar + Bake、AvatarMask、
原生 Timeline 全量（嵌套/Control/录制/波形/Match/插件）、C#/CLI 参数驱动与任意注册属性曲线。

需求与任务清单见 `docs/47-animation-editor.md`、`docs/48-timeline-editor.md`；
3 人并行执行计划、周计划与门禁见 `docs/49-animation-timeline-workplan.md`。
该范围不改变 beta 里程碑；实现前按 `AE-*`/`TL-*` 任务逐项验收。

## 依赖关系

```
M0 -> M1 -> M2 -> M3 -> M4 -> M5 -> M6
                     \-> M7 (可与 M5/M6 并行)
M4+M9 -> M10
M8 横跨 M4-M7
```

## 砍线顺序（从先砍到后砍）

1. Timeline（保留 CineRig）。
2. 原生 Parcel audio zone/occlusion 组件已落地（`AudioSourceMixComponent`/
   `AudioReverbZoneComponent`；保留基础 3D、HRTF、reverb preset、low-pass、
   服务级 AABB zone 与 ECS `AudioReverbZone`）。
3. 编辑器 Prefab 编辑（保留实例化）。
4. 脚本热重载的 UI 提示（保留 CLI 触发）。
5. VFX（已后置）。
6. 多相机/RT（已后置）。
