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
  覆盖示例资产全量加载、场景计数与零泄漏。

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
  Script、AnimationPlayer、SkinBinding、MorphWeights；15 类标准组件全部映射。
- 场景实体沿用 Parcel `SceneEntityId` 作为 `PersistentId`；加载完成后推进 ID 分配器，
  层级按场景顺序构建，缺失父节点/重复 ID/环/组件解码失败均回滚已创建实体。
- `SceneData` 使用 pimpl 隔离 Parcel；`SceneLoader::decode` 解析 Parcel 二进制，
  `SceneLoader::load` 从 `AssetService` 的 `AssetKind::Scene` 句柄复制场景后实例化。
- 新增 `SceneSettingsLoader`：按场景内 5 个设置 GUID 异步加载 pipeline/frame/
  postprocess/shadow/volumetric fog，映射为引擎无关的 `hbn::scene::SceneSettings`；
  字段与校验对齐 Parcel `settings_bridge.cpp`，枚举值对齐 `hdrp-bgfx`；无引用时使用
  引擎默认 profile，缺失/类型错误/校验失败均走失败路径。
- 新增 `SceneWriter`：按 `PersistentId` 遍历 World，写回实体记录、名称/层级/变换/
  layer/flags 和 14 类场景组件；`SceneWriter::encode` 生成带 `HBNS` 版本头的引擎场景
  封装，`SceneLoader::decode` 同时兼容原始 Parcel 场景字节。
- 新增 `SceneWriter::save` 原子写：先写 `<path>.tmp`，成功后经
  `IFileSystem::replaceFile` 原子替换目标；写入/替换失败清理临时文件并保留旧档。
- 新增场景迁移框架：`registerSceneMigration(from, to, fn)` 注册字节迁移链；
  `kSceneFormatVersion` 当前为 1，旧版本封装在 Parcel 解码前逐级迁移，缺失迁移或
  版本过高会报错。
- 新增 `Prefab`：从 `SceneData` 提取根实体子树到独立 staging `World`，实例化时克隆
  全部实体/组件、重新分配 `PersistentId`、重映射 Skin 关节与层级，并写入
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
  截图与 ecs-graphics reference 0-diff；当前全量 141 个用例、常规 89 个。

待完成：Camera clear color 的 renderer 消费接口（当前 `ForwardRenderer` 场景 clear
硬编码，HBN 已同步 `CameraViewState`）；动态动画驱动的 skin/morph 权重已在 M5 接入。

## M5 动画（4 - 5 月）

交付：

- Animator 池、Clip 加载、调色板上传、动态 skin、morph 权重。
- 根运动、事件派发。

验收：

- 蒙皮/morph golden 通过；1000 实例在预算内；根运动开关正确。

当前进度（2026-11-26）：

- 新增 `hbn_animation` 模块：`AnimationClip::decode` 解码 AnimancerCpp `.ab`
  BoneLocal 数据，`Skeleton`/`Pose` 为引擎侧类型；`AnimationClip::Sampler`
  缓存 anim skeleton 并输出局部 TRS，`AnimatorSystem` 按实体/Clip 复用；
  Humanoid clip 暂返回明确错误。无 AnimancerCpp 时模块以 stub 编译，单测覆盖
  解码、采样、非法骨架与空数据。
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

## M6 相机与时间线（5 - 5.5 月）

交付：

- CineRig 适配器、CameraService、ViewState 输出。
- TimelinePlayer、基础轨道（Animation/Activation/Signal/Audio/Control）。

验收：

- 虚拟相机切换/混合正确；Timeline 轨道事件在指定帧触发；暂停/缩放正确。

当前进度（2026-11-26）：

- `hbn_camera` 模块已落地：`CameraRig` 定义优先级、焦距/裁剪/正交/Dutch、
  clear color 与 culling mask；`CameraService` 在 LateUpdate 同步 rig，使用
  CineRig brain 完成优先级选择与默认混合，输出 `CameraFrame`（世界位置/朝向、
  镜头、aspect、clear color、culling mask、active camera ID/priority）；单个
  `followTarget/lookAtTarget`（实体或 `CameraTargetGroup`）通过 `Follow` body
  与 `HardLookAt` aim 接入，目标组支持 Center/Average 与 Manual/Average。
- CineRig 缺失时降级为最高优先级 rig 直出，fallback 同样应用 Dutch，并在 HBN
  侧求解普通实体目标跟随与 lookAt（不做 damping，不计算目标组）；
  `hbn_camera_tests` 覆盖 Cut 切换、2 秒 EaseInOut 混合、镜头/视图输出、实体
  follow/lookAt、CineRig 目标组、rig/目标组销毁与 reset。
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
  通过 `registerPrefabInstance` 激活预实例化对象池，clip 退出时停用并归还；
  Particle Control 通过 `registerParticleTarget` 调用外部粒子运行时。
  `hbn_timeline_tests` 覆盖 marker 帧、seek 不触发通知、暂停/速度、Control
  子层级/嵌套 Director、prefab 池、particle 适配器与 Animation 轨道。
- 待完成：真实音频后端消费 `TimelineAudioEvent`（M7）、真实粒子后端消费
  particle 适配器、Prefab 运行时资产生成/实例化、专用相机轨；实体/目标组
  follow 已接入，CineRig procedural body/aim、physics deocclusion 后置。
  `render_smoke` 已接入 `CameraPipeline`，游戏与其他渲染会话仍需接入（或保持
  `CameraRigSystem -> CameraSyncSystem` 顺序）。

## M7 音频与 UI（5.5 - 6.5 月）

交付：

- openal 后端、AudioSource/Listener、总线、流式、语音上限。
- RmlUi 渲染接口、文档加载、输入路由、字体与本地化基础。

验收：

- 3D 定位/总线/静音正确；中英混排与 DPI 正确；UI pass < 0.8ms。

## M8 线程与性能（6.5 - 7 月）

交付：

- Parcel ThreadPool 升级评估；流式加载预算；Tracy 关键 zone。
- 1M 场景、动画、脚本、UI 的帧预算达标。

验收：

- 参考场景 1080p60；加载无 > 2ms 卡顿；内存无持续增长。

## M9 C# 脚本（7 - 8.5 月）

交付：

- hostfxr/ALC/FlatBuffers、托管 API、类型注册、PropertyBag。
- 热重载与失败回滚；编辑器脚本编译触发。

验收：

- 改脚本 < 3s 生效且状态保留；异常隔离；1000 实例 < 1.5ms。

## M10 编辑器与打包（8.5 - 10.5 月）

交付：

- 层级/检查器/视口/gizmo/资产浏览器/控制台/统计/设置。
- PIE（第二 World）、Undo/Redo、选择与拾取。
- 基础 Prefab 编辑；打包面板与 CLI 打包器。

验收：

- `docs/10-editor.md` 验收清单全部通过；PIE 10 次无泄漏；打包产物可独立运行。

## M11 Beta 硬化（10.5 - 11.5 月）

交付：

- 示例工程（场景/角色/脚本/音频/UI）。
- 文档：快速开始、构建、脚本 API、编辑器手册。
- 崩溃收集与符号；发布流程演练。

验收：

- 干净机器按文档构建成功；示例工程 1 小时稳定；release 包可运行。

## M12 缓冲（11.5 - 12 月）

- 修复、性能、文档、发布；不接新功能。

## 依赖关系

```
M0 -> M1 -> M2 -> M3 -> M4 -> M5 -> M6
                     \-> M7 (可与 M5/M6 并行)
M4+M9 -> M10
M8 横跨 M4-M7
```

## 砍线顺序（从先砍到后砍）

1. Timeline（保留 CineRig）。
2. 音频遮挡/HRTF（保留基础 3D）。
3. 编辑器 Prefab 编辑（保留实例化）。
4. 脚本热重载的 UI 提示（保留 CLI 触发）。
5. VFX（已后置）。
6. 多相机/RT（已后置）。
