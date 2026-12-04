# 05 渲染

## 1. 渲染器事实

唯一真源：`E:\Learn\ecs-graphics\renderer`（hdrp-bgfx 在 commit `5e74621` 的 fork 快照 +
ECS 改动）。相对上游的关键差异：

- `ForwardRenderer::setDrawSource(const EcsDrawSource*)`、ECS 命令路径、GPU compaction、间接绘制；
- ECS 遮挡（Hi-Z）与拾取（pick readback）；
- ecs-graphics fork 没有 hdrp-bgfx 的 `vfx/` 目录；D036 批准 B2 后，`hbn_vfx`
  的 GPU 提交改走统一 `VfxGpuBackend` 接口，ecs-graphics 侧通过有界
  `ExternalVfxPass` 接入共享 hdrp-bgfx VFX runtime/adapter，CPU 便携后端保持不变（D030）。

后端选择按 D029/D036：`HBN_ECS_ROOT` 非空时使用上述 ecs-graphics fork，并按
`VfxGpuBackend` 适配 GPU VFX；`HBN_ECS_ROOT` 为空时，`HBN_HDRP_AUTO`（默认 ON）自动探测 `E:\Learn\hdrp-bgfx`；
也可显式设 `HBN_HDRP_ROOT`，或以 `-DHBN_HDRP_AUTO=OFF` 关闭。启用后由
`cmake/HdrpBgfx.cmake` 以 `EXCLUDE_FROM_ALL` 引入该仓库，`hbn_render` 定义
`HBN_HAS_HDRP` 并链接 `hbg_app`。两者都为空才回落到 render stub。

hdrp-bgfx 适配当前是**降级路径**（2026-11-30 落地）：

- 已接通 `RenderDevice` 的设备/窗口/`ForwardRenderer`/截图/能力查询，`render()`
  直接消费 hdrp 原生 `hbg::render::RenderScene`；
- 已接通 `CameraSyncSystem`/`LightSyncSystem` 与 `hbn::render::updateLocalToWorld`
  的 hdrp 分支：世界矩阵写入引擎自有 `hbn::WorldTransform`，相机/灯光映射到
  hdrp `RenderScene`（clear color/culling mask/priority 已映射，priority 由排序后的
  相机列表首项生效）；
- 已接通 Parcel 资源到 hdrp asset 的映射：`RenderAssetRegistry` 在 hdrp 路径
  物化 texture/material/mesh（含 skin 顶点与影响、morph targets），
  `SceneResolveSystem` 按 `MeshRenderer` + `WorldTransform` 生成 `RenderObject`
  并写入 `scene.objects`（obj 重叠清除后重建，更新 `bounds`），把 `MorphWeights`
  写入 `RenderObject::morphWeights`（hdrp CPU morph）；对有 `SkinBinding` 的实体
  生成 `scene.skins`（joint 节点 + inverseBindMatrices）并设置
  `RenderObject::skinIndex`，joint 世界矩阵来自 `hbn::WorldTransform`；
- 已接通 camera clear color：`CameraSyncSystem` 写入 hdrp `Camera::clearColor`，
  `RenderDevice::render` 调 `ForwardRenderer::setClearColor`（hdrp 上游补丁）；
- 已接通 camera culling mask：`Camera::cullingMask` 传入 `DrawListDesc`，
  `DrawList::build` 按 `RenderObject::layer` 过滤；`SceneResolveSystem` 从引擎
  `Layer` 组件写入 `RenderObject::layer`（hdrp 上游补丁）；
- 已接通 MeshRenderer 阴影开关：`castShadows/receiveShadows` 写入
  `RenderObject::shadowCastingMode/receiveShadows`，`DrawList::build` 对
  `ShadowCastingMode::Off` 剔除 ShadowCaster pass；
- 已接通 Decal/ReflectionProbe/LocalFogVolume：`SceneResolveSystem` 的 hdrp 与
  ecs-graphics 分支都从引擎组件生成 `scene.decals/probes/localFogVolumes`，
  贴图 GUID 经 `RenderAssetRegistry::imageIndex` 映射为渲染器图像下标；
- hdrp 初始化时启用 `supportVolumetrics`/`supportLightLayers` 与 volumetric fog
  settings（全局 `meanFreePath=1e5` 以避免额外雾霾），local fog volume 会实际合成；
  decal 仍需 deferred 路径（当前 hdrp 使用 ForwardOnly，暂不渲染）；
- 新增 `hbn::scene::applySceneSettings(RenderDevice&, const SceneSettings&)`：
  将 pipeline/frame/postprocess/shadow/volumetric fog 设置映射到 hdrp
  `ForwardRenderer`（`RenderDevice::forwardRenderer()` 提供后端句柄）；frame 位全零时
  保留 hdrp Camera 默认值；
- 已接通场景拾取：hdrp 路径在 `RenderDevice::render` 内按相机反投影做 CPU raycast
  （AABB + 三角形），结果映射到 `RenderScene::objects` 下标并走 `RenderPickResult`；
- 已接通 RmlUi UI pass：`UiRenderer` 的 hbg 实现在 hdrp 路径同样启用，UI program
  取自 hdrp shader pack 的 `ui`（imgui 着色器），layer/filter 复用现有嵌入着色器，
  在 `RenderDevice::render` 的 `bgfx::frame` 前提交；
- 已接通 editor app：hdrp 分支补齐宿主所需的 `Window::glfwWindow`、
  `RenderScene::{meshIds,materialIds,imageIds,imageRevisions,assetRevision}`、
  `RenderObject::{shadowCastingMode,receiveShadows}` 与 `DebugUI` 的 docking/editor panel API，
  `hobi_editor` 在 hdrp 下可构建并跑 `hbn.editor.shell_smoke`；
- 已接通 hdrp GPU skinning：`RenderDeviceConfig::gpuDeformation` /
  `setGpuDeformationEnabled` 映射到 `ForwardRenderer::setGpuSkinningEnabled`，
  `RenderFrameStats::{gpuDeformation,deformationDispatches}` 反映 compute dispatch；
  hdrp 的 morph 仍走 CPU；
- ECS 绘制源是 ecs-graphics 专用加速路径，hdrp 降级路径按设计不移植：`EcsBridge`
  为空实现，`RenderSubmitSystem` 直接提交 `scene.objects`，由 hdrp `DrawList`
  批处理；`RenderFrameStats::ecsDrawSource` 在 hdrp 下恒为 false；
- `HBN_HAS_HBG` 只在 ecs-graphics 路径定义，因此 `hbn_scene`/`hbn_asset` 的
  Parcel 渲染解析在 hdrp 路径按既有 stub 分支降级；`HBN_HAS_HBG_MATH` 在 hdrp
  路径指向 hdrp 的 `core/math.h`，统一 `Vec3/Mat4` 类型；
- 为可嵌入宿主，hdrp-bgfx 上游做了最小改动：复用宿主 GLFW target、尊重预置的
  `HBG_IMGUI_DIR`、`vfx/CMakeLists.txt` 用相对路径定位 adapter 源码与 shader root；
  另加 `render::Camera::{clearColor,cullingMask}`、`ForwardRenderer::setClearColor`、
  `DrawListDesc::cullingMask`、`RenderObject::{layer,shadowCastingMode,receiveShadows}`、
  `Window::glfwWindow`、`RenderScene` 资源 id 字段及 `DebugUI` 的 docking/editor panel 接口；
  补全 hdrp VFX runtime 的 `prepareActiveIndirect` output-cache 参数/调用，修复该分支编译；
  增加 VFX 实例 handle（create/update/destroy/playback）、`VfxInstance` 世界矩阵与资产缓存；
  并修复 `RenderGraph::releasePool` 对已失效 framebuffer 的重复销毁警告及透明/颜色金字塔 pass 的
  未完成闭合。

### 1.1 GPU VFX 双后端（D036）

`hbn_vfx` 只保留一份 VFX 资产/仿真/生命周期/播放/实体绑定代码。GPU 提交抽象为
`VfxGpuBackend`：hdrp-bgfx backend 包装现有 `ForwardRenderer::createVfxInstance`
等接口；ecs-graphics backend 复用 hdrp-bgfx VFX runtime/adapter，并通过
`ForwardRenderer` 的 `ExternalVfxPass` 回调提供 scene color/depth 与相机数据。
`.vfxb` 资产、实例 world transform、播放控制和失败回退由上层统一处理；backend
只负责创建/更新/销毁 GPU 实例与重载资产。两个后端已落地并分别跑
`hbn.vfx.*_gpu_d3d11` 与游戏 GPU 截图测试；ECS 当前只接 unlit 输出，
需要 lighting/shadow 的 effect 仍应使用 HDRP。改动记录到
`patches/0003-ecs-gpu-vfx.md`。

### 1.2 动态网格（D054）

`hbn_render` 提供后端无关的 `DynamicMeshSink`/`DynamicMeshDesc`，以及
`RenderDevice::dynamicMeshSink()` 和 `makeDynamicMeshSink()`。两个 GPU 后端都使用
独立 `External Dynamic Mesh` pass 与 dynamic vertex/index buffer 提交软体/布料/
运行时碎块，不复用整帧 `frame.cpuSkinning` 全局开关。`DynamicMeshDesc` 使用 world-space
positions、可选 normals/previousPositions、triangle indices、bounds 与材质 GUID；
`create/update` 在返回前复制输入。

ECS 与 hdrp-bgfx 都已有独立的 `External Dynamic Mesh` pass，共享同一 sink 实现、
动态 VBO/IBO 生命周期、双面状态和 D3D11/Vulkan smoke。PBR 材质绑定、
shadow/motion-vector 提交与 golden 留 SEC-130。渲染器改动记录到
`patches/0013-ecs-dynamic-mesh-pass.md` 与
`patches/0014-hdrp-dynamic-mesh-pass.md`。

地形 Tier 2 通过同构的 `External Terrain Splat` pass 实现：`TerrainSplatSink`
提交四层 tiled albedo/normal + RGBA8 权重贴图，pass 使用场景 color/depth 覆盖 Tier 1
atlas 颜色；嵌入 DXBC/SPIR-V shader，D3D11/Vulkan 使用
`tests/golden/hbn_terrain_splat_d3d11.png`。渲染器改动记录到
`patches/0015-ecs-terrain-splat-pass.md` 与
`patches/0016-hdrp-terrain-splat-pass.md`。当前 shader 使用固定方向光近似并
混合四层法线贴图，场景光接入仍是后续 Tier 2 精细化项。

### 1.3 2D 光照（D047）

ecs-graphics 与 hdrp-bgfx 的 `RenderScene` 共用 PlanarLight 数据：Point/Freeform/
Sprite/Global 光、4 个 `PlanarLightStyle`、`_NormalMap`、cookie、投影/self/软阴影与
体积光/体积阴影。渲染器按排序后的 sprite 计算 lighting run；每个 run 依次执行
`PlanarNormal -> PlanarShadow -> PlanarLight(styles) -> SpritePlanarLit ->
PlanarShadowVolume -> PlanarLightVolume`，无 2D 光或无 lit sprite 时保持原 unlit
sprite pass。`PlanarLightSettings` 单例、shape path 256 点、target sorting layers 16
项、每 run 最多 64 个 run 与 8 盏 shadow light 是首版上限。

引擎侧 `SpriteResolveSystem` 写入 `lit`/`lightLayerMask`/`normalMapStrength` 和
`_NormalMap` 的 `normalImageIndex`；`PlanarLightResolveSystem` 在 sprite resolve 后
把 entt 组件烘焙到 `RenderScene::planar*`，以 `PersistentId + 组件 hash + 世界矩阵
hash` 缓存几何，并在实体销毁或 `reset()` 时清缓存。2D 光只调制 lit sprite，3D 光只
影响 3D 材质，同一相机可在 `planar_coexist` 场景共存。

任务、字段/limits、pass 细节、测试与性能目标见
`docs/34-planar-light.md`；双 fork 改动记录到 `patches/0010-planar-light.md`。
Parcel/Scene/Prefab/Editor/C#/打包链路见 `docs/34` 第 7-9 节；相关 golden 为
`hbn.render.planar_*`（ECS D3D11/Vulkan）与 `hbn.render.hdrp_planar_*`（HDRP
D3D11）。

### 1.1 大世界双后端（D031）

大世界渲染特性（地形/水/植被/HLOD）按 D031 在 ecs-graphics 与 hdrp-bgfx 双后端
一等公民，不沿用 D029 的跳过逻辑。分两层：

- **Tier 1（双端通用）**：地形 baked albedo/normal atlas、水面标准透明材质、
  植被合并 chunk 网格、HLOD 合并代理，全部走现有 mesh/material 路径；
  两套后端无需自定义 pass 即可一致工作。Tier 1 地形 atlas 的初始上传与
  `imageRevisions` 驱动的槽位重传已由 `hbn_terrain_render_smoke` 在 ECS
  D3D11/Vulkan 与 HDRP D3D11 验证；同一 smoke 还校验 chunk 移除后
  `meshReleases`/`textureReleases` 增加，确认双端 asset update 实际销毁旧 GPU
  buffer（HDRP `MaterialSystem::sync()` 按 `meshIds`/`materialIds` 同步并重建
  bindless 资源，`patches/0009`）。双端混合 LOD 接缝另由
  `hbn_terrain_lod_render_smoke` 覆盖：相邻 chunk 以 LOD0/LOD1 渲染并反转 LOD，
  沿接缝投影扫像素确认无 clear color 漏出，并以
  `tests/golden/hbn_terrain_lod.png` 做容差 golden 对比；
  `hbn_terrain_character_render_smoke` 再用 CharacterController 在
  `HeightFieldCollider` 上行走 180 帧，验证地形+角色碰撞的最终帧与后端 golden。
  D032 轻量 mip 驻留由 `hbn_asset::TextureResidencyService` 选择目标 mip，
  `RenderAssetRegistry` 将其写入 `ImageAsset` 并递增 revision；ECS/HDRP 都通过
  原有 image update 路径在主线程重建纹理，地形 atlas 按 chunk 距离与 cell 预算降 mip。
- **Tier 2（双端增强）**：地形四层 splat external pass 已完成（albedo/权重，
  固定方向光近似；场景光待补）、水面平面反射/折射/水下、
  植被风与 GPU instancing、HLOD impostor；必须两套后端同时实现并各跑 golden，
  缺失时按 `docs/23-large-world.md` §3.6 的能力矩阵降级（`RenderDevice::worldCapabilities()`
  为规划接口）。植被 Tier 2 已接 opt-in 逐实例 ECS 路径（`instancing`，按
  species `lodDistances` 逐实例距离选 LOD）与 `RenderLodFade`→`unity_LODFade`
  LOD dither；ECS D3D11/Vulkan instanced smoke 通过。
  `RenderLodFade` 由 `EcsBridge` 镜像为后端组件；HDRP 无对应组件时保持合并 chunk。
  instanced 风 v1 为确定性 CPU 变换摆动，并按 species `wind.strength`/`wind.speed`
  缩放；shader 风变体仍待双端自定义 shader 接口。

`EcsDrawSource` 仍不向 hdrp 移植；大世界基线用合并 chunk/代理控制对象数，
使两套后端在相同资产下可比。按 D032，大世界 LW1 提前自动 cell 分区
（`hbn_world_bake --partition`），LW3 提前轻量纹理驻留（mip 级上传 + 显存预算）；
完整 per-mip IO/虚拟纹理与 PSO/HDR/超分/多相机按 `docs/50-rendering-modernization.md`
实施（D065-D070）。为大世界特性修改 ecs-graphics fork 时，补丁记录到 `patches/`
并同步本文与 `docs/23-large-world.md` 的能力矩阵。

### 1.4 渲染现代化（P2，docs/50）

当前两套 bgfx 渲染器（ecs-graphics / hdrp-bgfx）只渲染 `scene.cameras.front()`，
ecs 的 offscreen target 只有编辑器单视口，`final.fs.sc` 固定 linear->sRGB；
bgfx Vulkan pipeline cache 回调和落盘已接通（RM-100/110），hdrp 已有 Shader Graph VT
与 TAA upscale，ecs 没有标准材质 VT/TAAU。P2 按 `docs/50-rendering-modernization.md`
分七阶段：

- PSO：Vulkan pipeline cache 落盘（`PsoCacheConfig`/`BgfxCallback` + 40 字节头/
  checksum/原子替换）；D3D11 预热/统计（D066）。引擎提供 `psoCacheStats()`/
  `clearPsoCache()`/`setPsoCacheEnabled()` 和 `r.pso.cache`/`r.pso.warmup`。
- 纹理流送/VT：`.hbnvt` + RawFile 页 blob，标准材质 page table/physical cache，
  磁盘 range 读取；不移植 ShaderGraph（D067）。
- HDR10：`RGB10A2` + `BGFX_SWAP_CHAIN_HDR10`，SDR 回退；UI/视频按 SDR 内容映射（D068）。
- 超分：Vulkan FSR2 2.2.1（bgfx compute）+ D3D11 TAAU；DLSS 仅接口（D069）。
- 多相机：`.hbnrt` + `CameraOutput`（metadata v9）+ `RenderView`/`renderViews()`；
  游戏 RT + 2 人分屏（D070）。
- 每个阶段要求双端 D3D11/Vulkan、关闭特性 0-diff；renderer patch 记录到
  `patches/0015..0019`，`deps.lock.json` 锁定两个外部仓库新 commit。

已有目标：`hbg_core`、`hbg_gfx`、`hbg_shader`、`hbg_imgui`、`hbg_asset`、`hbg_app`。
引擎只链接这些库，不复制渲染器源码。

M0-12 已接入冒烟：`cmake/EcsGraphics.cmake` 在 `HBN_ECS_ROOT` 非空时引入
`hbg_app`/`ecs_core`/`ecs_gpu`/`ecs_deform`。`tests/integration/render_smoke.cpp` 现通过
`RenderDevice` + `RenderSubmitSystem` 在 D3D11/Vulkan 正向渲染一个 ECS cube，相机与
灯光经 `CameraSyncSystem`/`LightSyncSystem` 写入场景，并校验 `opaqueInstances=1` 与
`ecsDrawSource=true`。

M2 已加入 `hbn::asset::RenderAssetRegistry`：Parcel Mesh/Texture/Material 可解析为
`hbg::asset::*` 并写入 `hbg::render::RenderScene`（含 stable id、材质纹理索引重映射、
submesh 材质、skin weights/morph、占位资源），并提供 GUID→Mesh/Material/Image
索引与单/多 submesh mesh view 查询；M4 已在其上接入 ECS 绘制源。

M4 当前进度（2026-11-25）：`hbn_render` 已落地基础 ECS 链路。`updateLocalToWorld`
按 `Parent` 根到叶组合 `LocalTransform` 的 TRS，写入 `hbn::components::LocalToWorld`，
并调用 `LODSystem` 刷新 `LODRange`/`LODGroupWorldReferencePoint`；
`EcsBridge` 持有 `RenderWorld`、`InstanceStore`、`BatchTable` 与 `EcsBatchBuilder`，
通过 `hbg::ecs_render::extractAll` 提取后重建 batch，并通过 `setRenderScene` 后暴露
`hbg::render::EcsDrawSource`。绘制源按 submesh 输出 opaque persistent DrawItem 与
transparent 逐实例 DrawItem，实例缓冲来自共享 `InstanceStore`；GPU 路径通过
`EcsBridge::initializeWithResources` 将实例缓冲绑定到 `hbg::gfx::ResourceManager`。
`hbn::components` 只做 `using hbg::ecs::*` 别名导出。`hbn_scene::SceneResolveSystem`
已通过 `RenderAssetRegistry` 的 GUID→索引查询把 `MeshRenderer` 解析为
`MaterialMeshInfo`、`RenderBounds` 和 `RenderFilterSettings`；每个 submesh 独立解析
材质，draw source 为多 submesh 网格逐项输出 DrawItem，opaque/transparent 可混合。

`RenderDevice` 封装 `hbg::gfx::Device` 生命周期、`ForwardRenderer::init/shutdown`、
draw source 绑定、resize 与 `bgfx::frame`/`ResourceManager::endFrame`；`RenderSubmitSystem`
按帧执行 `EcsBridge::update -> setDrawSource -> ForwardRenderer`，并暴露 pass、opaque
实例和 ECS draw source 统计。`CameraSyncSystem` 按 `priority` 降序把 `Camera` +
`LocalToWorld` 写入 `RenderScene::cameras`；若提供 `CameraFrame`，CineRig 输出
作为首相机覆盖 active view；`LightSyncSystem` 把 `Light` +
`LocalToWorld` 的基础、区域和阴影参数写入 `RenderScene::lights`。两者跳过缺少
`LocalToWorld` 的实体，并重建对应列表。`LightSyncSystem::setAssetRegistry` 连接
`RenderAssetRegistry`：cookie 纹理按 GUID 采样为 8x8 legacy 与
`kCookieAtlasMaxNativeSize` 上限的 native 数组，IES profile 按 vertical/horizontal
角度插值成 8 个 cutoff 采样，算法与 Parcel `SceneRenderBridge` 的
`LoadCookieSamples`/`ApplyIesProfile` 对齐；缺失资产清零 cookie/IES 状态并计入
`LightSyncStats::missingAssets`。D3D11 与 Vulkan 冒烟均已走通实际正向渲染。
`RenderDevice::capabilities()` 从 bgfx caps 暴露 compute、间接绘制、遮挡查询、3D 纹理、
readback、最大纹理/Draw 数与 shader profile；`--screenshot` 会在最后一帧提交前请求
bgfx 截图，冒烟随后校验 PNG 签名与 640x360 尺寸，并与内置
`tests/golden/hbn_render_smoke.png` 逐字节比较。`hbn.render.bench_static_*` 在
Release 60 帧测量 1M 实体/100k 可见、1000 批的首次提取/构建/上传与静态稳定帧；
场景与 `ecs-graphics --ecs-bench` 对齐（lit、太阳光、同相机、逐实例 world bounds）。
命令路径按视锥做 batch/instance 剔除并输出 99 条 `EcsDrawCommand`；部分落在视锥内
或 live 数不足 highWater 的 batch 经 GPU compaction 后提交，HBN 可见实例 98400、
225 draws、compacted 400，reference 逐实例剔除后为 99200、227 draws。D3D11 中位约
1.57–2.31ms、Vulkan 约 2.32–2.45ms，对齐同场景 forward reference 的 2.80/2.89ms，
均低于 16.6ms 预算。`--scene=reference` 复现 `ecs-graphics`
`ecs_render_smoke --mode=reference` 的 3-cube lit 场景，D3D11/Vulkan 输出与原工具
reference 截图逐字节一致；`RenderDevice::setShadowsEnabled(false)` 用于对齐 reference
关闭阴影。`SkinBinding`（joints + inverseBindMatrices）在 `EcsBridge` 内按实体解析
joint 的 `LocalToWorld`，生成 mesh-local palette。skinned 与 morph mesh 以
per-entity/per-submesh `DrawItem` 提交；`EcsBridge` 复用 `hbg::ecs_deform::DeformationFrame`
打包源顶点、palette、morph ranges/deltas/weights，并实现
`updateDeformation/deformationFrame/resetDeformationHistory`。`RenderDeviceConfig::gpuDeformation`
默认开启：compute 可用时 `ForwardRenderer` 走 GPU dense1/dense2/dense4/sparse skinning
与 morph compute pass，并把 deformed vertex 直接绑定到前向、阴影与运动矢量 pass；
compute 不可用时 skin 保留 vertex LBS fallback；morph-only 需要 compute。上一帧
deformed positions 与 palette 保留
给运动矢量；缺失 joint 实体或 `LocalToWorld` 的绑定跳过该实体。存在 deformation
item 时关闭命令路径，避免逐实例骨骼数据被 batch compaction 绕过。D3D11/Vulkan 的
skin 截图分别以 `tests/golden/hbn_render_skin_d3d11.png`、`_vulkan.png` 为基线；morph
截图以 `tests/golden/hbn_render_morph_d3d11.png`、`_vulkan.png` 为基线，两后端因
浮点舍入存在少量像素差异。`RenderFrameStats` 暴露 `gpuDeformation` 与
`deformationDispatches`。cookie/IES 截图以 `hbn_render_cookie_d3d11.png`、
`_vulkan.png` 为基线。`CameraSyncSystem` 同时按排序保存 `CameraViewState`
（clear color/culling mask/priority）；`RenderSubmitSystem::setCameraCullingMask`
把 active camera mask 交给 `EcsBridge`，后者在生成 opaque/transparent/deform
DrawItem 前按 `RenderFilterSettings.layer` 过滤，默认全 1 mask 走快速路径，部分
mask 下 layer >=32 视为不可见。`hbn::Camera::clearColor` 经 `CameraSyncSystem` 写入
`hbg::render::Camera`，`RenderDevice` 每帧把 active camera clear 交给
`ForwardRenderer::setClearColor`，场景 clear pass 使用该值；`hbn.render.scene_pick_d3d11`
同时覆盖这条路径。GPU 模式下必须先清除
draw source 并 `EcsBridge::shutdown`，再 `RenderDevice::shutdown` 释放
`ResourceManager`。

## 2. 接入点

| 能力 | 接口 | 引擎侧封装 |
|---|---|---|
| 设备 | `hbg::gfx::Device` + `DeviceDesc{nativeWindow}` | `hbn::render::RenderDevice` |
| 窗口 | `hbg::Window`（补 `glfwWindow()`） | `hbn::platform::IWindow` |
| 场景描述 | `hbg::render::RenderScene`（网格/材质/纹理/灯/相机/decal/probe/fog） | `RenderService::scene()` |
| 帧渲染 | `hbg::render::ForwardRenderer::render(scene, w, h, time)` | `RenderSubmitSystem` |
| 阴影开关 | `hbg::render::ForwardRenderer::setShadowsEnabled` | `RenderDevice::setShadowsEnabled` |
| GPU deformation | ecs: `setSkinComputeEnabled` + `EcsDrawSource`；hdrp: `setGpuSkinningEnabled` + `scene.skins` | `RenderDeviceConfig::gpuDeformation` / `setGpuDeformationEnabled` |
| Light cookie/IES | `RenderAssetRegistry::lightCookie/lightIes` + `LightSyncSystem::setAssetRegistry` | `hbn::Light.cookie/ies` -> baked `hbg::render::Light` samples |
| Decal / Probe / LocalFog | `SceneResolveSystem`（两个后端）+ `RenderAssetRegistry::imageIndex` | `hbn::Decal/ReflectionProbe/LocalFogVolume` -> `scene.{decals,probes,localFogVolumes}` |
| Sprite | 两个后端 `RenderScene::sprites` + 专用 `Sprites` pass（opaque 后、transparent 前）；共享 9-slice/tiled quad builder；每 sprite 最多 8 个 secondary image slot，`_AlphaTex` 固定 slot 0；可选 CPU 蒙皮四角 world-space 顶点；S4A mask source/stencil interaction | `SpriteResolveSystem` / 编辑器 preview -> `buildSpriteGeometry` + `sprite_skin` -> `hbg::render::Sprite` |
| 2D PlanarLight | 两个后端 `RenderScene::planarLights/planarLightStyles/planarLightVertices/planarLightIndices` + lighting-run pass；Point/Freeform/Sprite/Global、cookie、normal、shadow、volume | `PlanarLightResolveSystem` -> `hbn::PlanarLight`/`PlanarShadowCaster`/`PlanarLightSettings`；`SpriteResolveSystem` 填 lit/normal |
| Camera layer culling | ecs: `CameraSyncSystem::activeCamera` + `RenderSubmitSystem::setCameraCullingMask`；hdrp: `Camera::cullingMask` + `RenderObject::layer` | `EcsBridge` filters `RenderFilterSettings.layer`; hdrp `DrawList::build` filters by layer |
| ECS 绘制源 | ecs-graphics: `hbg::ecs_render::EcsBatchBuilder` / `EcsDrawSource`；hdrp: 不移植，直接提交 `scene.objects` | `hbn::render::EcsBridge` |
| 动态网格 | ecs-graphics/hdrp-bgfx: `External Dynamic Mesh` pass + dynamic VBO/IBO | `hbn::render::DynamicMeshSink` / `RenderDevice::dynamicMeshSink()` |
| 调试 UI | `hbg::DebugUI`（ImGui） | 编辑器/调试面板 |
| 截图/回读 | `bgfx::requestScreenShot`/`bgfx::readTexture` | `RenderDevice::requestScreenshot` |
| Shader | `hbg::shader::ShaderLibrary` + manifest | `hbn::render::ShaderPacks` |

## 3. 数据流

```
SceneAsset -> 组件桥 -> registry
                         |
                 SceneResolveSystem
                         |
                 extractDirty()
                         v
                    RenderWorld (SoA)
                         |
                 EcsBatchBuilder
                         v
                   EcsDrawSource
                         |
   RenderScene(灯/材质/相机) + ViewState -> ForwardRenderer -> bgfx
```

- `RenderWorld` 是派生缓存，不是第二份真相；退役批次在 EndFrame 回收。
- 灯/相机/环境由 `RenderScene` 持有；M4 由 `LightSync/CameraSync` 全量重建列表，
  后续再按 `PersistentId` 脏标记做增量更新。
- 材质与纹理通过 `hbg_asset` 注册，`SceneResolveSystem` 按 GUID 查询索引后写入
  `MaterialMeshInfo`；未注册资产跳过并等待后续帧重试。
- `MaterialPropertyBlock` 在 ECS 路径写 `HDRPMaterialProperty*` 并经
  `MaterialPropertyRegistry` 打包；HDRP 路径生成有界 variant material，由
  `RenderObject::materialIndices` 在 forward/prepass/shadow/motion-vector 共用。
  无 override 时既有 golden 0-diff。

## 4. Capability 层

渲染器现有 20+ 处 `RendererType` 分支（`backend.cpp` 26 处、`forward_renderer.cpp` 12 处、
`material_system.cpp` 10 处）。引擎侧新增：

```cpp
enum class ShaderProfile : std::uint8_t { Unknown, Dxbc, Spirv, Metal };

struct RenderCapabilities {
    bool compute = false;
    bool storageBuffer = false;
    bool indirectDraw = false;
    bool indirectDrawCount = false;
    bool occlusionQueries = false;
    bool texture3D = false;
    bool readback = false;
    std::uint32_t maxTextureSize = 0;
    std::uint32_t maxDrawCalls = 0;
    RenderBackend backend = RenderBackend::Unknown;
    ShaderProfile profile = ShaderProfile::Unknown;
};
```

映射与访问：

- 实现位于 `RenderDevice::capabilities()`；设备初始化成功后从 `bgfx::Caps` 填充，
  shutdown 后清零。
- `compute`、`indirectDraw`、`indirectDrawCount` 来自 bgfx caps；`occlusionQueries`
  使用 `limits.maxOcclusionQueries`，`texture3D` 检查 RGBA8 的 3D 格式位。
- bgfx 无独立 SSBO cap，`storageBuffer` 暂以 `compute` 为上界；`readback` 表示当前
  受支持的 D3D11/Vulkan 设备可执行截图/纹理回读。
- D3D11 -> `dxbc`，Vulkan -> `spirv`；未知后端返回 `Unknown`，业务侧必须降级。
- `maxTextureSize`/`maxDrawCalls` 直接取 bgfx limits，供资源分级与诊断使用。

规则：

- 任何后端分支先在 Capability 层判断，不在业务代码里写 `if (d3d11)`。
- 缺失能力时明确降级（关闭 SSGI/GPU compaction/间接绘制）并记录一次日志。
- 后续由 `RenderService::capabilities()` 暴露给其它模块；当前由 `RenderDevice` 持有。

## 5. Shader pack

现状（`renderer/tools/shader_build.py`）：只产 `dxbc`（windows, s_5_0）与 `spirv`（linux）。

- 清单：`renderer/shaders/manifest.json`；产物：`renderer/shaders/build/{dxbc,spirv}/`。
- 可设 `HBG_BUILD_SHADERS=OFF` 复用已提交产物；`HBG_SHADERC` 指向现成 shaderc
  （本机已在 `hdrp-bgfx/build/vs2022/_deps/bgfx.cmake-build/cmake/bgfx/*/shaderc.exe`）。
- 运行时可直接用磁盘 shader pack；Parcel `ShaderLibraryAsset` 由 `hbn::asset` 的
  适配层落盘（D025），不再依赖 `parcel_hbg`。

目标：

| 平台 | Profile | 状态 |
|---|---|---|
| Windows | dxbc / spirv | 已有 |
| Linux | spirv | 已有 |
| macOS | metal | 后置（M9 产 pack，M15 运行时验证） |

- 每种 profile 输出独立目录 + `manifest.json`；运行时按 Capability 选择。
- 变体收集：构建期记录实际使用的变体；缺失变体在启动自检中报错。
- PSO 预热与缓存后置。

## 6. 提交顺序（beta）

1. 阴影（方向光级联 + 点/聚光 atlas）
2. 深度预pass（forward）/ GBuffer（deferred）
3. 不透明（ECS batch + 间接绘制）
4. 透明（按深度排序）
5. 后处理链（SSAO/SSR/SSGI -> 体积雾 -> 曝光/色调映射/调色/Bloom/TAA/DOF/MB/FXAA）
6. UI 合成（RmlUi）
7. Debug overlay（ImGui）

VFX 后置插入在不透明之后、透明之前（hdrp-bgfx 使用原生 VFX pass；ecs-graphics
通过 `ExternalVfxPass` 复用共享 VFX runtime，当前 unlit 输出）。`hbn_vfx` 的
A/P1 便携后端不依赖该 pass：`VfxSimulation`
驱动共享软边 billboard sprite 批处理（所有 emitter 共用程序化图像，按图像与
排序键批量提交；不再为每粒子建实体，也不再为每 emitter 建 mesh/material）。
颜色/大小/alpha/发射/寿命曲线、camera-facing billboard、`sortingLayer/order/
rendererPriority` 和统一 unlit 规范已生效。便携 sprite pass 现在显式读取
read-only scene depth，按原 `hdrp-bgfx/vfx` 的 `softParticleFunction` 公式做
world/view depth fade；ecs-graphics 与 hdrp-bgfx 共用同一 softDistance
语义（默认 0.1，Inspector/C#/Timeline 可配；0 关闭深度 fade），普通
Sprite Mask（S4A）使用 `hbg::render::Sprite::maskSource` 与
`maskMode/maskDepth`。存在 mask source 时，Sprites pass 将 depth/stencil attachment
从只读改为可写，并在 pass 起始清 stencil；source 经 alpha clip 后 `INCRSAT`，
普通 sprite 用 `LEQUAL/GREATER` 测试累计覆盖数（最多 4 层）。多个匹配 mask 为交集；
无 mask 的 scene 保持只读 depth/stencil，普通 sprite golden 0-diff。Mask scene
不绑定 soft-depth sampler，避免同一 depth 同时作为写 attachment 与 SRV。

Sprite CPU 蒙皮由 Hobi 在提交前完成；`Sprite.customGeometry=true` 时
`vertices[4]` 直接作为 world-space 四角，`world/pivot/size` 只参与排序和常规
fallback，因此没有新增 shader 分支。无 skin sprite 的 `customGeometry=false`，
输出与旧路径/旧 golden 一致。

SpriteRenderer 的 `softDistance=0` 保持原 shader 路径。ecs-graphics
侧的 read-only depth attachment 是 D033 授权的最小 fork 补丁，见
`patches/0002-vfx-soft-sprite-depth.md`。`VfxEmitter` 已随场景/Prefab 序列化（VFX metadata v2，仍读取 v1；
新增 softDistance），进入编辑器 Inspector、C#
`Vfx` API，并与 Timeline `CpuParticleTarget` 共用 `VfxSimulation`。
`hbn.vfx.ecs_d3d11` / `hbn.vfx.hdrp_d3d11` 已做截图颜色校验。便携模拟尊重
`playOnAwake`；一次性 `duration` 结束后只停止发射，存活粒子继续老化。B1 阶段 hdrp 后端在
`VfxEmitter.assetPath` 非空时通过 `ForwardRenderer` 的实例 handle 动态创建/更新/销毁
effect，由上述 pass 执行 `.vfxb` GPU 效果；支持运行时 spawn/despawn、播放控制、
完整世界矩阵、`VfxProperty` 覆盖和缺失资产回退。`hbn.vfx.hdrp_gpu_d3d11` 已用
`minimal_unlit.vfxb` 验证像素、暂停/恢复/重播/单步和动态实例数量。相对
`.vfxb` 路径会按 `VfxSystem::setAssetRoot` 指定的包资产根解析，打包运行不必
依赖进程当前目录。

便携 effect asset 使用 `.vfx.json`（D034）：顶层字段与 `VfxEffectDesc` 对齐，
曲线字段为 `{time,value}` 数组或 `{"keys":[...]}`，颜色曲线为 `{time,color}`；
每类最多 8 个 key 且时间升序。`VfxSystem` 从 asset root 解析 `.vfx.json`，覆盖
内联 effect；文件缺失或非法时回退内联 effect 并只警告一次。`.vfxb` 仍只用于
hdrp GPU 路径，不会被当作便携资产加载。

编辑器预览也复用同一便携路径：`hobi_editor` 每帧对 preview registry 调用一次
`VfxSystem`，用 `setCameraBasis` 对齐视口相机，然后把 `RenderScene::sprites`
按 preview image offset 合入编辑器场景；无需 ECS `Camera` 组件。HDRP 编辑器
会把 `RenderDevice` 传入 `VfxSystem::update`，assetPath 为 `.vfxb` 时可创建
GPU 实例；ECS 后端走便携 sprite。PIE 启停会重置 VFX runtime，避免编辑 World 与 play World 之间
残留粒子状态。

## 7. 相机与视图

- beta 只支持一个主视图（CineRig 输出）+ 阴影视图 + probe 视图。
- CineRig 帧由 `CameraSyncSystem` 置为 `scene.cameras.front()`，其
  `CameraViewState` 为 active view；渲染阶段只读。
- 多相机/RT/分屏后置；接口先保留 `ViewRequest` 列表。

## 8. 资源与内存

- 纹理格式跟随 hdrp：RGBA8/BGRA8/RGBA16F/RGBA32F/BC1/BC3/BC5/BC7；ASTC 后置。
- 纹理/缓冲分配统一走 `hbg::gfx::ResourceManager` 与 `ecs_render::GpuAllocator`。
- GPU 内存预算与纹理流送后置；beta 记录峰值到诊断面板。
- 热重载：shader pack 支持重建；hdrp VFX 资产可经 `reloadGpuAsset` 重载，CPU
  emitter 参数随组件/场景重载生效；独立 VFX Asset Editor 已支持 `.vfx.json` 字段/曲线编辑、校验、保存与 CPU 预览，GPU 热重载仍走 `reloadGpuAsset`。

## 9. 调试与验证

- 内置 DebugUI 视图：light cluster、shadow atlas、GBuffer、depth、motion vectors、Hi-Z、pick。
- GPU 调试：`RenderDevice` 动态加载 `renderdoc.dll` 提供单帧/多帧 capture；`gpu.markers`
  控制引擎 `DebugDraw`/`UI`/`Present` marker，RenderGraph pass 名由两个 renderer 后端输出。
  无 RenderDoc 时 capture 明确不可用；marker 视觉检查需支持 debug annotation 的捕获构建。
- 截图：`--backend=d3d11|vulkan --screenshot=<path> --frames N`；`RenderDevice` 在
  最后一帧提交前调用 `bgfx::requestScreenShot`，冒烟校验 PNG 签名、尺寸与非空输出。
- 冒烟 golden：D3D11/Vulkan 输出与 checked-in `tests/golden/hbn_render_smoke.png`
  逐字节比较；失败时实际图保留在构建目录，便于查看。
- ECS reference：`--scene=reference --backend=d3d11|vulkan --frames=5
  --screenshot=<path> --golden=<path>` 使用与 `ecs-graphics` reference 相同的 3-cube
  lit 场景、相机和灯，640x360 输出与
  `tests/golden/ecs_graphics_reference_d3d11.png`、
  `tests/golden/ecs_graphics_reference_vulkan.png` 0 字节差异；基线由原
  `ecs_render_smoke --mode=reference` 生成。
  跨驱动容差 runner 仍后置，当前同机同驱动要求逐字节一致。
- hdrp 后端冒烟：`hbn_hdrp_render_smoke`（仅在 `HBN_HAS_HDRP` 且无 `ecs_core`
  时构建）用 hdrp 原生 `RenderScene` 提交一个立方体 + Sliced/Tiled sprite +
  相机 + 方向光，渲染 2 帧并校验 320x180 PNG 截图、pick、skin 与
  `tests/golden/hbn_hdrp_sprite_d3d11.png`。单跑：
  `ctest --test-dir build\hdrp-adapter -C Release -R hbn.render.hdrp_smoke_d3d11`
  （CTest 注入 `HBN_INPUT_ROOT`；直接运行 exe 时需手动设置）。
- hdrp 场景同步冒烟：`hbn.scene.hdrp_sync` 覆盖 `hbn::WorldTransform` 写入与
  `CameraSyncSystem`/`LightSyncSystem` 的 hdrp 映射，不依赖 GPU。
- hdrp 资产映射用例：在 `HBN_PARCEL_ROOT` 的 hdrp 构建中运行
  `hbn_asset_tests --test-case="render asset registry materializes a packaged scene"`，
  覆盖 Parcel mesh/material/texture → hdrp asset、`resolveMeshView` 与
  hdrp `SceneResolveSystem` 的 `RenderObject` 生成。
- 性能：Tracy zone `render/*`；每帧统计 draw call、批次数、实例数、剔除数。

## 10. 验收

1. D3D11 与 Vulkan 在同一场景下截图与 reference 一致（reference 3-cube lit 场景已逐字节达成）。
2. 1M 静态实体基准达到 `ecs-graphics` 基线。
3. 灯/相机从 ECS 同步后，编辑器中移动灯/相机即时生效。
4. 关闭 SSGI/SSR 等能力后仍可渲染（Capability 降级路径）。
5. 后端切换只改配置，不改业务代码。
