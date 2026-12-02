# 34 2D 光照（PlanarLight）

本文是 2D 光照功能的权威需求与实施规划。实现、测试、数据格式和跨仓库边界以本文为准；
代码命名不复用原参考实现的类名、shader 变量或资源名，按行为和数学独立重写。

## 1. 状态与目标

| 项 | 内容 |
|---|---|
| 状态 | 实现中（PL-R01/R02/R03/R04/R05 代码完成；D3D11 golden 待 ecs-graphics 修复；2026-12-02） |
| 目标 | 为 Sprite 管线提供完整的 2D 光照：点光、Freeform、Sprite cookie、全局光、4 个 blend style、法线贴图、点光 cookie、2D 阴影、体积光、精确 sorting layer/light layer |
| 后端 | `ecs-graphics` 与 `hdrp-bgfx` 双后端一等公民 |
| 数据链路 | ECS 组件 → Parcel 场景/Prefab → Scene 读写 → 编辑器 Inspector → C# |
| 命名策略 | 行为对齐参考实现，代码/接口/shader 使用本项目命名；不复制 Unity 源码、shader 或资源 |
| 决策 | D047；修订 D002 的 fork 冻结范围和 D029 的后端跳过逻辑 |

### 1.1 成功标准

- 普通场景（无 2D 光）的现有 Sprite 截图与旧 golden 0-diff。
- 2D 光只影响 `PlanarLight` 标记的 lit sprite，不影响 3D mesh；3D 光不影响 sprite。
- 同一相机、同一场景可同时渲染 3D 光照与 2D 光照。
- 4 个 blend style、Sprite/Point cookie、法线、阴影、体积光都有双后端截图证据。
- sorting layer 与 light layer 过滤在截图和单测中可验证。
- PlanarLight 数据可经 Parcel Scene/Prefab 保存、加载、编辑和 C# 读写。
- `hbn_min`、模块禁用矩阵和现有测试不被破坏。

## 2. 范围

### 2.1 本阶段包含

- `PlanarLight` 组件：Freeform、Sprite、Point、Global 四种形状。
- 4 个 `PlanarLightStyle`：Additive、Multiply、Subtract，带 channel mask。
- Sprite cookie 与点光 cookie。
- 2D 法线贴图。
- 2D 投影阴影、self-shadow、软阴影。
- 2D 体积光与体积阴影。
- 精确 sorting layer / light layer 过滤。
- ECS 解析、缓存、统计、双后端渲染。
- Parcel 组件、Scene/Prefab 往返、Editor Inspector、C# 组件。
- 编辑器 gizmo、组件增删、Undo/Redo。

### 2.2 本阶段不包含

- `Provider` 型光源。
- 用 2D 光照射 3D mesh，或用 3D 光照射 sprite 的通用材质系统。
- 2D 光的 ray-traced/SSGI 等高级全局光照。
- Skinned ShadowCaster 的动画后阴影轮廓（首版使用 rest pose 或静态轮廓）。
- 自定义 2D 光材质（shader graph/自定义 light material）。
- Tilemap 专用光照（当前引擎无 tilemap）。

## 3. 命名与版权边界

参考实现只用于行为、参数语义和验收对照；实现必须独立编写。

| 参考侧概念 | 本项目命名 |
|---|---|
| Light2D | `PlanarLight` |
| ShadowCaster2D | `PlanarShadowCaster` |
| Light2DBlendStyle | `PlanarLightStyle` |
| LightType | `PlanarLightShape` |
| Light2DManager | `PlanarLightRuntime`（registry.ctx 服务） |
| Light2DLookupTexture | `PlanarFalloffLut`（运行时自生成） |
| RendererLighting | `PlanarLightRenderer` |
| ShadowRendering | `PlanarShadowRenderer` |
| Sprite-Lit-Default | `sprite_planar_lit` |
| Shadow2D | `planar_shadow` |
| `_ShapeLightTexture0..3` | `_planarStyle0..3` |
| `_L2D_*` | `u_planar*` |

禁止：

- 直接复制 Unity C#/HLSL 文件、注释、类名、shader property 名、纹理资源。
- 在仓库中提交 Unity 的版权头或派生资源。
- 用“移植”作为代码复制理由；文档只写行为对齐。

## 4. 总体数据流

```
PlanarLight/PlanarShadowCaster 组件
        |
        | PlanarLightResolveSystem（entt view + 缓存）
        v
RenderScene:
  planarLights / planarLightVertices / planarLightIndices
  planarShadowCasters / planarShadowPoints
  planarLightStyles (from PlanarLightSettings)
        |
        | PlanarLightRenderer：排序 sprite -> 计算 lighting run
        v
for each run:
  PlanarNormal -> PlanarShadow -> PlanarLight(styles)
  -> SpritePlanarLit -> PlanarShadowVolume -> PlanarLightVolume
        |
        v
ForwardRenderer 颜色目标 -> 现有 3D transparent -> post -> UI
```

2D 光与 3D 光使用不同的 `RenderScene` 列表和不同的 pass；2D 光 pass 只调制
`SpritePlanarLit` 的 sprite 颜色，不改 3D 光照数据。

## 5. 渲染器设计

### 5.1 数据结构

两个 fork 新增 `src/render/scene/planar_light.h`：

```cpp
inline constexpr std::size_t kMaxPlanarLightStyles = 4;
inline constexpr std::size_t kMaxPlanarTargetSortingLayers = 16;
inline constexpr std::size_t kMaxPlanarLightRuns = 64;
inline constexpr std::size_t kMaxPlanarShapePoints = 256;
inline constexpr std::size_t kMaxPlanarShadowLightsPerRun = 8;

enum class PlanarLightShape : std::uint8_t {
    Freeform = 1,
    Sprite = 2,
    Point = 3,
    Global = 4,
};

enum class PlanarLightBlendMode : std::uint8_t {
    Additive,
    Multiply,
    Subtractive,
};

enum class PlanarLightMaskChannel : std::uint8_t {
    None,
    R,
    G,
    B,
    A,
    OneMinusR,
    OneMinusG,
    OneMinusB,
    OneMinusA,
};

enum class PlanarLightOverlapOperation : std::uint8_t {
    Additive,
    AlphaBlend,
};

struct PlanarLightStyle {
    bool enabled = false;
    PlanarLightBlendMode blendMode = PlanarLightBlendMode::Additive;
    PlanarLightMaskChannel maskChannel = PlanarLightMaskChannel::None;
};

struct PlanarLightVertex {
    Vec3 position;
    Vec4 color;
    Vec2 uv;
};

struct PlanarLight {
    PlanarLightShape shape = PlanarLightShape::Point;
    Mat4 world = Mat4::identity();
    Vec4 color{1.0f, 1.0f, 1.0f, 1.0f};
    float intensity = 1.0f;
    float falloffIntensity = 0.5f;
    float falloffDistance = 0.5f;
    float pointInnerRadius = 0.0f;
    float pointOuterRadius = 1.0f;
    float pointInnerAngleRadians = 6.2831853f;
    float pointOuterAngleRadians = 6.2831853f;
    int blendStyle = 0;
    int lightOrder = 0;
    PlanarLightOverlapOperation overlapOperation = PlanarLightOverlapOperation::Additive;
    bool useNormalMap = false;
    float normalMapDistance = 3.0f;
    int cookieImageIndex = -1;
    Vec4 cookieUvRect{0.0f, 0.0f, 1.0f, 1.0f};
    bool shadowsEnabled = true;
    float shadowIntensity = 0.75f;
    float shadowSoftness = 0.3f;
    float shadowSoftnessFalloff = 0.5f;
    bool volumetricEnabled = false;
    float volumeIntensity = 1.0f;
    bool volumetricShadowsEnabled = false;
    float shadowVolumeIntensity = 0.75f;
    std::array<std::int32_t, kMaxPlanarTargetSortingLayers> targetSortingLayers{};
    std::uint8_t targetSortingLayerCount = 0;
    std::uint16_t lightLayerMask = 0xffffu;
    std::uint32_t vertexOffset = 0;
    std::uint32_t vertexCount = 0;
    std::uint32_t indexOffset = 0;
    std::uint32_t indexCount = 0;
};

struct PlanarShadowCaster {
    std::uint32_t pointOffset = 0;
    std::uint32_t pointCount = 0;
    int imageIndex = -1;
    Vec4 uvRect{0.0f, 0.0f, 1.0f, 1.0f};
    Mat4 world = Mat4::identity();
    Vec2 size{1.0f, 1.0f};
    Vec2 pivot{0.5f, 0.5f};
    float alphaCutoff = 0.1f;
    bool castsShadows = true;
    bool selfShadows = false;
    std::array<std::int32_t, kMaxPlanarTargetSortingLayers> targetSortingLayers{};
    std::uint8_t targetSortingLayerCount = 0;
    std::uint16_t lightLayerMask = 0xffffu;
};
```

`RenderScene` 追加：

```cpp
std::array<PlanarLightStyle, kMaxPlanarLightStyles> planarLightStyles{};
std::vector<PlanarLight> planarLights;
std::vector<PlanarLightVertex> planarLightVertices;
std::vector<std::uint32_t> planarLightIndices;
std::vector<PlanarShadowCaster> planarShadowCasters;
std::vector<Vec2> planarShadowPoints;
```

限制：

- `kMaxPlanarLightStyles = 4`
- `kMaxPlanarTargetSortingLayers = 16`
- `kMaxPlanarLightRuns = 64`
- `kMaxPlanarShapePoints = 256`
- `kMaxPlanarShadowLightsPerRun = 8`

超过上限时记录一次统计并降级：shape 点截断、run 合并、shadow light 跳过；不得崩溃。

### 5.2 LightingRun 分组

渲染器先按现有规则排序 sprite：

```
sortingLayer -> sortingOrder -> rendererPriority -> 距离
```

然后为每个 sprite 计算有效光照签名：

- `PlanarLight.targetSortingLayers` 包含 sprite 的 `sortingLayer`；
- `(PlanarLight.lightLayerMask & SpriteRenderer.lightLayerMask) != 0`；
- `SpriteRenderer.lit == true`；
- shadow caster 的 `targetSortingLayers` 与 `lightLayerMask` 命中该 sprite。

连续、签名相同的 sprite 归为一个 `PlanarLightRun`：

```cpp
struct PlanarLightRun {
    std::uint32_t spriteBegin;
    std::uint32_t spriteEnd;
    std::vector<std::uint32_t> lightIndices;   // 按 lightOrder 稳定排序
    std::vector<std::uint32_t> shadowIndices;
    std::uint32_t activeStyleMask = 0;
    bool needsNormals = false;
    bool hasVolume = false;
    bool hasVolumetricShadows = false;
};
```

规则：

- 无 2D 光或无 lit sprite 时退回现有 unlit sprite pass，保持旧路径和 golden。
- 同一 run 内只绑定该 run 的 light/shadow texture；不同 run 可以使用不同光照。
- 签名按“实际命中的 light 索引 + shadow caster 索引 + style mask + normal/volume 标志”计算；
  不同 sorting layer 只要有效光照完全相同就合并到同一 run，对齐参考实现的 LayerBatch 行为。
- `targetSortingLayers` 为空视为命中所有 sorting layer；light/shadow 的 `lightLayerMask`
  必须与 sprite 的 `lightLayerMask` 相交。
- `lit=false` 或无任何命中光的 sprite 不进入 run，作为 unlit 边界切断相邻 run。
- Run 数量超过 64 时保留全部 run 并输出一次警告/统计，后续 pass 可据此降级。
- `SortingLayer/order` 的绘制顺序保持不变；run 内 sprite 顺序沿用排序结果。

### 5.3 每个 Run 的渲染顺序

```
1. PlanarNormal pass         （run 内存在启用法线的光时）
2. PlanarShadow pass         （存在投影光时）
3. PlanarLight pass x N      （N = active style 数，最多 4）
4. SpritePlanarLit pass      （该 run 的 sprite）
5. PlanarShadowVolume pass   （存在体积阴影时）
6. PlanarLightVolume pass    （存在体积光时）
```

这与参考实现的 batch 内顺序一致；light/shadow texture 只在该 run 存活，run 结束由
render graph 回收。普通 sprite 无 2D 光时不创建 normal/light/shadow texture。

### 5.4 Blend Style

每个 run 最多 4 张 screen-size `RGBA8` light texture：

- 每张对应一个 `PlanarLightStyle`；
- 无 global light 时清为黑色；有 global light 时清为该光颜色；
- local light 按 `lightOrder` 稳定排序后绘制；
- `additiveOverlap=true` 使用 one/one，否则用 src alpha/one-minus-src-alpha；
- `SpritePlanarLit` 采样 `_planarStyle0..3`：
  ```hlsl
  finalRGB = albedo.rgb * (style0 * mod0 + style1 * mod1 + ...)
           + (style0 * add0 + style1 * add1 + ...);
  finalA = albedo.a;
  ```
- `Multiply` 的 factor 为 `(1,0)`，`Additive` 为 `(0,1)`，`Subtract` 为 `(0,-1)`；
- channel mask 暂不改变 sprite albedo；它作用于 light texture 与 sprite mask 的组合，首版按
  `_AlphaTex`/sprite mask 可用通道实现；无对应 mask 时按 1 处理。

实现约定：

- 光 mesh 存在 light-local 空间；`PlanarLight.world` 在 style pass 中作为 model 矩阵应用。
- Point 光的 mesh 是半边长等于 `pointOuterRadius` 的本地 quad；`world` 不再额外烘焙半径缩放。
- Freeform 的内部多边形使用 ear clipping 三角化，falloff 环写入 alpha 1→0；
  `Sprite` 使用 cookie quad，`Global` 不生成 mesh。
- `planarLightIndices` 存的是 `planarLightVertices` 的绝对索引；`appendPlanarLightMesh`
  追加时自动加 `vertexOffset`，渲染时再重基到单次 draw 的本地索引。
- Style texture 由 `SpritePlanarLit` 按 screen UV 采样；inactive style 绑定同一 run 的有效
  fallback texture，并把 blend factors 置零，避免 unbound sampler。
- sprite pass 与 unlit 共用同一个 pass/排序，按 run 边界切批：run 内 lit sprite 用
  `sprite_planar_lit`，run 外或 style 全禁用时继续用 `sprite`，保持原有绘制顺序。
- blend factors：Additive `(0,1)`、Multiply `(1,0)`、Subtractive `(0,-1)`；
  style mask channel 从 sprite 的 secondary slot 0（`_AlphaTex`/mask）读取，无 mask 时按 1。
- 当前 PL-R05 已完成 lit/unlit 保序与无光 fallback；normal/shadow/volume 仍由后续任务接入。

### 5.5 2D 法线贴图

数据结构：

- `Sprite` 增加：
  ```cpp
  std::int32_t normalImageIndex = -1;
  float normalMapStrength = 1.0f;
  ```
- `SpriteRenderer` 增加 `normalMapStrength = 1.0f`；
- `SpriteResolveSystem` 从 secondary textures 中按名称 `_NormalMap` 填
  `normalImageIndex`。`_AlphaTex` 仍是 alpha slot；`_NormalMap` 不改变 alpha 语义。

Normal pass：

- 仅在 run 内存在 `useNormalMap=true` 的光时执行；
- 清 normal RT 为 `(0.5, 0.5, 1, 1)`；
- 绘制该 run 的 sprite，采样 `_NormalMap`，按 `normalMapStrength` 缩放，
  应用 sprite 世界矩阵的旋转基，编码写入 `RGBA8` normal RT；
- 复用 alphaClip、`_AlphaTex`、sprite mask stencil 规则；
- 无 normal map 的 sprite 写默认 `+Z` 法线。

Light pass：

- 采样 screen-space normal RT，解码到 `[-1,1]`；
- 点光/形状光使用 `float3(u_planarPosition.xy, u_planarNormalDistance)` 作为光源点；
- `color *= saturate(dot(normal, normalize(lightPos - worldPos)))`；
- Global light 不做方向性法线，直接贡献；
- 首版只实现 Accurate 语义（逐像素）；不暴露 Fast 质量档。

### 5.6 Cookie

- Sprite cookie：Sprite 类型光使用 cookie sprite 的 UV/矩形；shader 采样 cookie 后乘到
  light color；Additive overlap 下同时乘 alpha。
- Point cookie：Point 类型光使用 `world` 的逆矩阵把世界位置变到光局部空间：
  ```hlsl
  float2 local = mul(u_worldToLight, float4(worldPos, 1.0)).xy;
  float2 uv = cookieUv.xy + cookieUv.zw * (local / (2.0 * u_outerRadius) + 0.5);
  color *= tex2D(_planarCookie, uv);
  ```
  光源旋转由 `world` 承担，不额外存 cookie 旋转/缩放字段。
- 缺失 cookie：回退普通点光/形状光，累计 `missingAssets`，只告警一次。
- Cookie 只影响 light color，不影响 normal/shadow 的几何。

### 5.7 2D 阴影

- `PlanarShadowCaster` 由 engine 生成世界空间 polygon；sprite 优先使用资产
  `outline`，其次 `physicsShape`，最后回退整张 rect。
- `PlanarLight.shadowsEnabled` 控制该光是否参与阴影 pass。
- 每个 run / 每盏投影光：
  - 生成 shadow volume；
  - 四阶段 stencil：Self/UnshadowMark -> ProjectedSelf -> ProjectedUnshadow ->
    UnshadowUnmark；
  - `selfShadows` 决定 caster 使用 Self 还是 Unshadow；
  - alpha cutoff 用于 sprite caster 的自遮挡/覆盖；
  - `shadowSoftness` / `shadowSoftnessFalloff` 做软边采样；
  - shadow texture 为 screen-size，light shader 用屏幕 UV 采样。
- 体积阴影在 sprite pass 之后重写 shadow texture（`shadowVolumeIntensity`），
  供体积光 pass 使用。
- Shadow caster 不参与 CPU skin；skinned sprite 使用 rest pose/outline。

### 5.8 体积光

- `PlanarLight.volumetricEnabled` 为 true 且 `volumeIntensity > 0` 时执行。
- `volumeIntensity` 与参考实现一致，直接作为体积光的 alpha/不透明度，不再拆出第二个
  `volumeOpacity` 字段；光色中的 `intensity` 仍控制亮度。
- 在对应 run 的 sprite pass 之后：
  - `PlanarShadowVolume`：按 `shadowVolumeIntensity` 生成体积阴影；
  - `PlanarLightVolume`：直接把光网格绘制到当前颜色目标：
    ```hlsl
    color.rgb = lightColor.rgb;
    color.a   = falloff * volumeIntensity;
    ```
  - 体积光不使用 style light texture，不做 normal lighting。
- 混合使用 alpha blending；不写深度；与 sprite 的绘制顺序按 run 内顺序保持。

### 5.9 与 3D 光照共存

- 3D：`Light` -> `LightSyncSystem` -> `scene.lights` -> 现有 3D 光照 pass。
- 2D：`PlanarLight` -> `PlanarLightResolveSystem` -> `scene.planarLights` -> 新 2D pass。
- 2D pass 插在 3D opaque 与 3D transparent 之间，占用原 sprite pass 的位置。
- 2D 光不写 3D light list，不采 3D shadow atlas；3D 光不进入 2D light texture。
- 同一实体同时有 `Light` 和 `PlanarLight` 技术可行，但编辑器给出警告，推荐分实体。
- 同一相机可以渲染 3D mesh + sprite；2D/3D 光照互不影响。

### 5.10 渲染器文件与 Pass

两个 fork 同步修改：

- `src/render/scene/planar_light.h`
- `src/render/scene/planar_light_mesh.h/.cpp`
- `src/render/scene/planar_light_style.h/.cpp`
- `src/render/scene/planar_light_run.h/.cpp`
- `src/render/scene/sprite_sort.h/.cpp`
- `src/render/scene/render_scene.h/.cpp`
- `src/render/passes/forward_renderer.h/.cpp`
- `src/shader/shader_key.h`
- `src/shader/shader_library.h/.cpp`
- `shaders/passes/planar_light.vs/fs.sc`
- `shaders/passes/planar_light_volume.vs/fs.sc`
- `shaders/passes/planar_shadow.vs/fs.sc`
- `shaders/passes/sprite_planar_normal.vs/fs.sc`
- `shaders/passes/sprite_planar_lit.vs/fs.sc`
- `shaders/manifest.json`
- `PlanarShadowVolume` 复用 `planar_shadow.vs/fs`，`PlanarShadow` 与它共享二进制
- 重新生成 dxbc/spirv 并提交 bin

PassId：

```cpp
SpritePlanarNormal,
SpritePlanarLit,
PlanarLight,
PlanarLightVolume,
PlanarShadow,
PlanarShadowVolume,
```

`ForwardRenderer` 新增：

- `addPlanarSpritePasses(...)`
- `renderPlanarNormalPass(...)`
- `renderPlanarShadowPass(...)`
- `renderPlanarLightPass(...)`
- `renderSpritePlanarLitPass(...)`
- `renderPlanarShadowVolumePass(...)`
- `renderPlanarLightVolumePass(...)`

原 `addSpritePass` 保留为无 2D 光/无 lit sprite 的 fallback。

## 6. 引擎侧 ECS 设计

### 6.1 组件

`include/hbn/scene/components.hpp` 新增：

```cpp
enum class PlanarLightShape : std::uint8_t { Freeform, Sprite, Point, Global };

struct PlanarLight {
    PlanarLightShape shape = PlanarLightShape::Point;
    Vec4 color{1,1,1,1};
    float intensity = 1.0f;
    float falloffIntensity = 0.5f;
    float falloffDistance = 1.0f;
    float pointInnerRadius = 0.0f;
    float pointOuterRadius = 5.0f;
    float pointInnerAngle = 0.0f;
    float pointOuterAngle = 360.0f;
    std::vector<Vec2> shapePath;
    asset::AssetGuid cookie{};
    int blendStyle = 0;
    int lightOrder = 0;
    bool additiveOverlap = true;

    bool useNormalMap = false;
    float normalMapDistance = 3.0f;

    bool castShadows = false;
    float shadowIntensity = 0.75f;
    float shadowSoftness = 0.3f;
    float shadowSoftnessFalloff = 0.5f;

    bool volumetricEnabled = false;
    float volumeIntensity = 1.0f;
    float volumeOpacity = 0.75f;
    bool volumetricShadows = false;
    float shadowVolumeIntensity = 0.75f;

    std::array<std::int32_t, 16> targetSortingLayers{};
    std::uint8_t targetSortingLayerCount = 0;
    std::uint16_t lightLayerMask = 0xffff;
    bool enabled = true;
};

struct PlanarShadowCaster {
    asset::AssetGuid sprite{};
    std::vector<Vec2> shapePath;
    float alphaCutoff = 0.5f;
    bool castsShadows = true;
    bool selfShadows = false;
    std::array<std::int32_t, 16> targetSortingLayers{};
    std::uint8_t targetSortingLayerCount = 0;
    std::uint16_t lightLayerMask = 0xffff;
    bool enabled = true;
};

struct PlanarLightSettings {
    std::array<PlanarLightStyle, 4> styles;
};
```

`SpriteRenderer` 追加：

```cpp
bool lit = true;
float normalMapStrength = 1.0f;
```

### 6.2 PlanarLightSettings

- 单例组件；场景内第一个 enabled 的实体生效，多个时只告警。
- 4 个 style 的默认值：
  - style 0 Additive（常用）；
  - style 1 Multiply；
  - style 2 Subtract；
  - style 3 Additive（备用）。
- 通过 `PlanarLightResolveSystem` 写入 `RenderScene::planarLightStyles`。

### 6.3 PlanarLightResolveSystem

新增：

- `include/hbn/scene/planar_light_geometry.hpp`
- `src/scene/planar_light_geometry.cpp`
- `include/hbn/scene/planar_light_resolve.hpp`
- `src/scene/planar_light_resolve.cpp`

职责：

- 清空并重建 `RenderScene` 的 planar 光照数组；
- 遍历 `registry.view<PlanarLight, LocalToWorld>(entt::exclude<Disabled>)`；
- 遍历 `registry.view<PlanarShadowCaster, LocalToWorld>(entt::exclude<Disabled>)`；
- 生成 Point/Spot 扇形、Freeform 三角化 + falloff 环、Sprite cookie quad、
  ShadowCaster polygon；
- 解析 cookie sprite、shadow caster sprite 到 `imageIndex`；
- 填 style、统计、缓存命中/缺失资产；
- 只在 main thread 访问 registry。

### 6.4 entt 缓存与性能

`PlanarLightRuntime` 放 `registry.ctx()`：

```cpp
struct CachedPlanarGeometry {
    std::uint64_t hash = 0;
    std::vector<PlanarLightVertex> vertices;
    std::vector<std::uint32_t> indices;
    std::vector<Vec2> shadowPoints;
};

struct PlanarLightRuntime {
    std::array<PlanarLightStyle, 4> styles;
    std::unordered_map<PersistentId, CachedPlanarGeometry> cache;
    PlanarLightStats stats;
};
```

规则：

- 缓存 key：`PersistentId` + 组件内容 hash + 世界矩阵 hash；
- `registry.on_destroy<PlanarLight>()` / `on_destroy<PlanarShadowCaster>()` 清理缓存；
- 每帧只把缓存内容复制到 `RenderScene` 扁平数组；命中缓存不重新三角化；
- `view.size_hint()` 预留数组；
- 排序/分组只排索引，不复制组件；
- 结构变更走 `CommandBuffer`，`entt::registry` 只在主线程；
- worker 线程只读扁平数组，不出现 entt 类型。

### 6.5 Sprite 侧

- `SpriteResolveSystem`：
  - `sprite.lit = renderer.lit`；
  - 从 secondary texture 找 `_NormalMap`，写 `normalImageIndex`；
  - `normalMapStrength` 从 `SpriteRenderer` 写入；
  - 其余 sprite 字段不变。
- 编辑器预览的 sprite 构建路径同步设置 `lit`/`normalImageIndex`。
- 无 2D 光时，renderer 不创建 planar texture，旧 sprite pass 继续工作。

### 6.6 系统接线

- `PlanarLightResolveSystem` 在 `SpriteResolveSystem` 之后、`RenderSubmitSystem` 之前运行。
- game / editor PIE / 预览 World 各自调用同一个系统；PIE 启停时 reset 缓存。
- `PlanarLightSettings` 在场景加载后再解析；未找到时使用默认 4 style。
- 2D/3D 共存 smoke 必须同时创建 `Light` 与 `PlanarLight`，并验证互不影响。

## 7. 数据格式与资源

### 7.1 Parcel 场景组件

新增：

- `PlanarLightComponent`：type 32；
- `PlanarShadowCasterComponent`：type 33；
- `PlanarLightSettingsComponent`：type 34。

字段上限：

- `shape_path`：256 点；
- `target_sorting_layers`：16；
- cookie GUID、shadow caster sprite GUID；
- 其余字段与 ECS 组件对齐。

`SpriteRendererComponent` 升 v3，尾部追加：

- `normal_map_strength`（默认 1.0）。

需要修改：

- `parcel/scene/components.hpp`
- `component_codec.hpp/.cpp`
- `StandardComponentRegistry`
- `parcel.scene.schema.json`
- `CollectReferences`：`PlanarLight.cookie`、`PlanarShadowCaster.sprite`
- Parcel codec 单测与旧版本兼容测试。

### 7.2 Hobi 场景/Prefab

- `scene_writer.cpp` / `scene_loader.cpp`
- `prefab.cpp`
- `world_bake.cpp`
- `SceneDocument`
- `EditorCommandService`
- `EditorInspector`
- Scene/Prefab 往返测试

约束：

- `PlanarLightSettings` 单例；保存时保留。
- shapePath/targetSortingLayers 超过上限时拒绝写入并报错。
- cookie/sprite 引用进入依赖收集，打包时不会丢失。

### 7.3 资源与资产

- Sprite cookie、normal map、shadow caster sprite 都走现有 `AssetGuid` + `RenderAssetRegistry`。
- `_NormalMap` secondary texture 已存在的注册路径直接复用。
- 缺失资产只告警一次，不阻塞主 sprite/场景加载。
- 打包器按引用收集 cookie/normal/shadow caster sprite。

## 8. 编辑器与 C#

### 8.1 编辑器

- 组件菜单：`2D/Planar Light`、`2D/Planar Shadow Caster`、`2D/Planar Light Settings`。
- Inspector：
  - shape/type、color、intensity、falloff、radius/angle；
  - blendStyle、lightOrder、additiveOverlap；
  - target sorting layers、light layer mask；
  - cookie 拖拽；
  - normal map 开关/距离；
  - shadow 开关/强度/softness/softnessFalloff/selfShadows；
  - volumetric 开关/强度/opacity/volumetricShadows/shadowVolumeIntensity。
- Gizmo：光源范围、扇形、Freeform 轮廓、ShadowCaster 轮廓。
- Undo/Redo 走现有快照；组件增删/Apply/Revert 与 SpriteRenderer 同规则。
- `PlanarLightSettings` 单例面板：4 个 style 的 mode/channel mask/enabled。

### 8.2 C#

- `tools/scripting_components.json` 增加：
  - `PlanarLight`；
  - `PlanarShadowCaster`；
  - `PlanarLightSettings`。
- 固定数组字段使用现有 bridge 组件模式（参考 `Collider2D.points`）。
- 运行 `py -3 tools/gen_csharp.py` 生成 C#。
- 至少覆盖 `Entity.Get/TryGet/Set/Has` 与场景往返。
- 不新增 Unity 风格 API 名称；C# 类型使用 `PlanarLight`。

## 9. 实施任务清单

每完成一项，更新状态和对应验证结果。状态：`待开始` / `进行中` / `完成` / `阻塞`。

### 9.1 ecs-graphics 渲染器

| ID | 任务 | 验收 | 状态 |
|---|---|---|---|
| PL-R01 | 新增 `planar_light.h`、`PlanarLightStyle`、`RenderScene` 字段 | 编译通过；结构体稳定 | 完成 |
| PL-R02 | PassId/manifest/shader library 接入新 pass | 缺失 pass 有明确日志 | 完成（当前为占位 shader，视觉实现见 PL-R05/R06/R08/R09） |
| PL-R03 | 实现 sprite 排序 helper 与 `PlanarLightRun` 分组 | run 单测/日志可诊断 | 完成（排序 helper + 有效光照签名分组 + 单测） |
| PL-R04 | 实现 Point/Global/Freeform/Sprite 光 mesh 与 style light pass | D3D11 截图 | 代码完成（mesh/style pass + 单测；可见截图随 PL-R05 构建验证） |
| PL-R05 | 实现 `SpritePlanarLit` 与按 run 的 sprite pass | 无光旧 golden 0-diff | 代码完成（lit/unlit 同 pass 保序；构建/golden 待 ecs 修复） |
| PL-R06 | 实现 normal pass + normal-lit light shader | normal golden | 待开始 |
| PL-R07 | 实现 Sprite/Point cookie | cookie golden | 待开始 |
| PL-R08 | 实现四阶段 2D shadow + soft shadow | shadow golden | 待开始 |
| PL-R09 | 实现体积光/体积阴影 | volume golden | 待开始 |
| PL-R10 | 重建 dxbc/spirv 并提交 shader pack | hobi prebuilt 路径可加载 | 待开始 |
| PL-R11 | ecs D3D11/Vulkan smoke 与 golden | 通过 | 待开始 |

### 9.2 hdrp-bgfx

| ID | 任务 | 验收 | 状态 |
|---|---|---|---|
| PL-H01 | 镜像 `planar_light.h`/pass/shader | 与 ecs API 一致 | 待开始 |
| PL-H02 | HDRP shader pack 重建 | 新 pass 可加载 | 待开始 |
| PL-H03 | HDRP D3D11 smoke/golden | 通过 | 待开始 |

### 9.3 hobi 引擎

| ID | 任务 | 验收 | 状态 |
|---|---|---|---|
| PL-E01 | 组件 `PlanarLight`/`PlanarShadowCaster`/`PlanarLightSettings` | 编译；默认值单测 | 待开始 |
| PL-E02 | `SpriteRenderer.lit/normalMapStrength` | 旧场景默认行为不变 | 待开始 |
| PL-E03 | `planar_light_geometry` 几何与单测 | Point/Freeform 面积/边界 | 待开始 |
| PL-E04 | `PlanarLightResolveSystem` + entt 缓存 + 统计 | 缓存命中/失效单测 | 待开始 |
| PL-E05 | `SpriteResolveSystem` 填 lit/normal | 单测 | 待开始 |
| PL-E06 | game/editor/PIE/预览接线 | 2D+3D coexist smoke | 待开始 |

### 9.4 数据与作者链路

| ID | 任务 | 验收 | 状态 |
|---|---|---|---|
| PL-D01 | Parcel 组件 32/33/34 + SpriteRenderer v3 | codec/schema 测试 | 待开始 |
| PL-D02 | Scene/Prefab/WorldBake 往返 | roundtrip 测试 | 待开始 |
| PL-D03 | EditorCommandService + Inspector + Gizmo | 编辑器 smoke | 待开始 |
| PL-D04 | C# manifest + 生成 + 组件读写 | C# smoke | 待开始 |
| PL-D05 | 打包依赖收集 | 包内 cookie/normal 可用 | 待开始 |

### 9.5 验收与文档

| ID | 任务 | 验收 | 状态 |
|---|---|---|---|
| PL-T01 | 单元测试：几何/缓存/layer/序列化 | ctest 通过 | 待开始 |
| PL-T02 | ECS/HDRP GPU golden 矩阵 | 截图通过 | 待开始 |
| PL-T03 | 性能基线：1000 lit sprite + 8 光 | 记录并达标 | 待开始 |
| PL-DOC01 | 更新 docs/05/13/16/17/26/29/README | 链接有效 | 待开始 |
| PL-DOC02 | `patches/0010-planar-light.md` | 记录两 fork 改动 | 待开始 |

## 10. 测试与性能

### 10.1 单元测试

- `renderer/tests/render/test_planar_light.cpp`（ecs-graphics）
  - sprite 排序：layer/order/priority/距离/mask source/非法 sprite；
  - run 分组：有效光照签名、跨 sorting layer 合并、light layer mask、
    unlit 边界、lightOrder、shadow caster、normal/volume 标志。
- `renderer/tests/render/test_planar_light_mesh.cpp`（ecs-graphics）
  - Point/Sprite quad、Freeform 三角化/falloff 环/凹多边形/退化路径/追加偏移。
- `renderer/tests/render/test_planar_light_style.cpp`（ecs-graphics）
  - per-style global clear、local light 顺序、禁用/未激活 style、重复 global。
- `tests/unit/scene/test_planar_light.cpp`（hobi_new）
  - Point/Freeform 几何与 falloff；
  - geometry cache hash；
  - light/dark layer mask；
  - shadow caster polygon。
- `tests/unit/asset/`：
  - `_NormalMap` secondary 到 `normalImageIndex`；
  - cookie/shadow caster 资产解析。
- Parcel：
  - 组件 codec/默认值/引用收集/旧版本兼容。
- Scene/Prefab：
  - PlanarLight/ShadowCaster/Settings 往返。
- Editor/C#：
  - 组件增删、字段编辑、Undo、C# Get/Set/Has。

### 10.2 GPU 截图

> 当前 `E:/Learn/ecs-graphics` 正由其他 agent 修改，render lane 构建/golden 暂缓；
> 恢复后先跑 `test_planar_light*` 与 `hbn.render.planar_light_*`。

ECS D3D11/Vulkan：

- `hbn.render.planar_light_basic_{d3d11,vulkan}`：Point + Global；
- `hbn.render.planar_light_styles_{d3d11,vulkan}`：4 style 叠加；
- `hbn.render.planar_light_layers_{d3d11,vulkan}`：sorting layer + light layer 隔离；
- `hbn.render.planar_cookie_{d3d11,vulkan}`：Sprite + Point cookie；
- `hbn.render.planar_normal_{d3d11,vulkan}`：`_NormalMap` 光照变化；
- `hbn.render.planar_shadow_{d3d11,vulkan}`：self/non-self/soft shadow；
- `hbn.render.planar_volume_{d3d11,vulkan}`：体积光/体积阴影；
- `hbn.render.planar_coexist_{d3d11,vulkan}`：3D cube + 3D 光 + sprite + 2D 光。

HDRP D3D11：

- 同名场景 `hbn.render.hdrp_planar_*_d3d11`，使用独立 golden。

容差：

- 普通场景优先逐字节；含软阴影/体积光使用
  `--golden-tolerance=4 --golden-max-diff-percent=0.5`。
- 失败时保留实际截图、diff 和参数。

### 10.3 性能

- 场景：1000 个 lit sprite、8 个 PlanarLight、2 个 style、1 个 run。
- 记录：
  - `PlanarLightResolveSystem` CPU 时间；
  - run 数、light draw 数、normal/shadow/volume pass 数；
  - GPU 帧时间。
- 目标：缓存稳定后 CPU resolve < 0.5 ms；GPU 2D 光部分 < 2 ms（1080p，本机 D3D11）。
- 数据写入 `docs/17-testing-and-perf.md` 或本文回填。

## 11. 验收

1. 无 2D 光时现有 sprite golden 0-diff。
2. ECS D3D11/Vulkan 与 HDRP D3D11 的 planar light/cookie/normal/shadow/volume golden 全部通过。
3. sorting layer 与 light layer 的隔离截图通过。
4. 2D + 3D 共存 smoke 通过，互不影响。
5. Parcel Scene/Prefab roundtrip、Editor、C#、打包测试通过。
6. `hbn_min` 与模块禁用矩阵通过；无新增警告。
7. `ctest` 相关组通过；性能基线记录完成。
8. 文档、D047、patches 和 README 索引更新完成。

## 12. 风险与限制

- Run 分组 + normal/shadow/volume 的组合增加 render graph 复杂度；先 ecs 单后端跑通，再镜像 hdrp。
- 四阶段阴影依赖 stencil/depth-stencil，D3D11/Vulkan 驱动差异需要分别验证。
- 法线 pass 增加一次 sprite 绘制；只在需要 normal 的 run 启用。
- 体积光混合/排序可能与参考实现存在细微差异，以 golden 和文档为准。
- Skinned shadow caster 首版使用 rest pose；动画后阴影后置。
- `PlanarLightSettings` 单例、shapePath/targetSortingLayers 上限和 run 上限都是首版约束。
- Parcel 新组件类型和 SpriteRenderer v3 会使旧 Parcel/旧引擎无法读取新场景；需要版本说明与迁移提示。
- 代码命名和实现独立，禁止复制参考实现源码/资源。

## 13. 文档与补丁清单

- `docs/34-planar-light.md`：本文。
- `docs/01-decisions.md`：D047。
- `docs/05-rendering.md`：2D 光照数据流、pass 顺序、双后端。
- `docs/13-roadmap.md`：后 Beta 能力状态。
- `docs/16-post-beta-backlog.md`：2D 光照条目/依赖。
- `docs/17-testing-and-perf.md`：测试与性能门禁。
- `docs/26-sprite-pipeline.md`：`_NormalMap` 与 planar lit sprite。
- `docs/29-sprite-advanced-roadmap.md`：S5 2D 光照引用。
- `README.md`：文档索引。
- `patches/0010-planar-light.md`：ecs-graphics 与 hdrp-bgfx 的实际改动记录。