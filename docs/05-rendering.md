# 05 渲染

## 1. 渲染器事实

唯一真源：`E:\Learn\ecs-graphics\renderer`（hdrp-bgfx 在 commit `5e74621` 的 fork 快照 +
ECS 改动）。相对上游的关键差异：

- `ForwardRenderer::setDrawSource(const EcsDrawSource*)`、ECS 命令路径、GPU compaction、间接绘制；
- ECS 遮挡（Hi-Z）与拾取（pick readback）；
- 没有 `vfx/` 目录（VFX 后置从 hdrp-bgfx 移植）。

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
按 `Parent` 根到叶组合 `LocalTransform` 的 TRS，写入 `hbn::components::LocalToWorld`；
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
mask 下 layer >=32 视为不可见。Camera clear color 仅完成 ECS 到 view state 的同步；
当前固定 commit 的 `ForwardRenderer` 场景 clear 仍硬编码为 `0x101018ff`，实际换色
需要 renderer 提供 clear API，HBN 不以假数据标记为已完成。GPU 模式下必须先清除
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
| GPU deformation | `ForwardRenderer::setSkinComputeEnabled` + `EcsDrawSource` deformation | `RenderDeviceConfig::gpuDeformation` / `setGpuDeformationEnabled` |
| Light cookie/IES | `RenderAssetRegistry::lightCookie/lightIes` + `LightSyncSystem::setAssetRegistry` | `hbn::Light.cookie/ies` -> baked `hbg::render::Light` samples |
| Camera layer culling | `CameraSyncSystem::activeCamera` + `RenderSubmitSystem::setCameraCullingMask` | `EcsBridge` filters `RenderFilterSettings.layer` into DrawItems |
| ECS 绘制源 | `hbg::ecs_render::EcsBatchBuilder` / `EcsDrawSource` | `hbn::render::EcsBridge` |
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

VFX 后置插入在不透明之后、透明之前。

## 7. 相机与视图

- beta 只支持一个主视图（CineRig 输出）+ 阴影视图 + probe 视图。
- CineRig 帧由 `CameraSyncSystem` 置为 `scene.cameras.front()`，其
  `CameraViewState` 为 active view；渲染阶段只读。
- 多相机/RT/分屏后置；接口先保留 `ViewRequest` 列表。

## 8. 资源与内存

- 纹理格式跟随 hdrp：RGBA8/BGRA8/RGBA16F/RGBA32F/BC1/BC3/BC5/BC7；ASTC 后置。
- 纹理/缓冲分配统一走 `hbg::gfx::ResourceManager` 与 `ecs_render::GpuAllocator`。
- GPU 内存预算与纹理流送后置；beta 记录峰值到诊断面板。
- 热重载：shader pack 支持重建；VFX 热重载后置。

## 9. 调试与验证

- 内置 DebugUI 视图：light cluster、shadow atlas、GBuffer、depth、motion vectors、Hi-Z、pick。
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
- 性能：Tracy zone `render/*`；每帧统计 draw call、批次数、实例数、剔除数。

## 10. 验收

1. D3D11 与 Vulkan 在同一场景下截图与 reference 一致（reference 3-cube lit 场景已逐字节达成）。
2. 1M 静态实体基准达到 `ecs-graphics` 基线。
3. 灯/相机从 ECS 同步后，编辑器中移动灯/相机即时生效。
4. 关闭 SSGI/SSR 等能力后仍可渲染（Capability 降级路径）。
5. 后端切换只改配置，不改业务代码。
