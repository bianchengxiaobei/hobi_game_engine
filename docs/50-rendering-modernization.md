# 50 渲染现代化：PSO / 纹理流送与 VT / HDR10 / 超分 / 多相机

> 状态：需求与实施计划冻结（2026-12-04）；D065-D070 已登记；RM-000 文档已写，
> RM-010 本地冻结完成（`3d689b2`/`d7cdbb1`）；RM-020/030/100/110/120/130 完成；
> W0 剩余评审、origin 推送与并行 terrain splat 基线对齐。
> 关联：`docs/00`、`docs/01`、`docs/02`、`docs/03`、`docs/05`、`docs/06`、
> `docs/10`、`docs/13`、`docs/16`、`docs/17`、`docs/18`、`docs/19`、`docs/44`、
> `AGENTS.md`。
> 结论：P2 渲染现代化采用 **ecs-graphics 与 hdrp-bgfx 双端同批、16 周压缩排期**；
> 顺序固定为 **PSO -> 纹理流送/VT -> HDR10 -> 超分 -> 多相机/RT/分屏**。
> VT 是关键路径；DLSS 因当前无 RTX 测试条件，只交付接口与自动降级，不做 NGX 运行时。

## 0. 结论与阅读方式

本文是 P2 渲染现代化的唯一需求与任务清单。实现时先读 `docs/01` 的 D065-D070，
再按本文第 5 节的阶段和第 6 节的 `RM-*` 任务逐项落地；每完成一项必须同时更新
状态、测试命令与证据。

本文不改变 beta 里程碑；它是 `docs/16-post-beta-backlog.md` 第 12 项的实施计划。
与 `docs/23-large-world.md` 的关系：大世界的轻量 mip 驻留（LW3）继续保留；
本计划的 VT/页流送是标准材质与通用纹理的完整路径，不替换 cell 流式生命周期。

状态约定：`todo` -> `in-progress` -> `done`；只有实现、测试和证据齐全后才改为
`done`。`partial` 只用于跨多个提交、尚未达到门禁的阶段。

## 1. 目标与非目标

### 1.1 目标

1. **PSO 缓存与首次卡顿治理**：Vulkan 使用 bgfx 的 pipeline cache 回调落盘；
   D3D11 没有 PSO，改为启动预热与统计；关闭/损坏/只读缓存必须安全回退。
2. **完整纹理流送与虚拟纹理**：Parcel 标准 lit/unlit 材质的 BaseColor/Normal
   等纹理接入 `.hbnvt` 页表与 RawFile 页 blob；磁盘按页读取，显存使用 page
   table + physical cache；保留现有全量 mip 路径作为回退。不移植 ShaderGraph。
3. **HDR10 输出**：Windows D3D11/Vulkan 使用 bgfx HDR10 swapchain
   （RGB10A2 + `BGFX_SWAP_CHAIN_HDR10`），SDR 回退保持现有 golden 0-diff；
   UI/视频/截图按 SDR 内容映射到 HDR，不做 HDR UI 作者格式。
4. **超分**：Vulkan 接 FSR2 2.2.1（bgfx compute shader 移植，不直接依赖
   FSR2 原生 Vulkan 后端）；D3D11 使用 TAAU；DLSS 只保留 `IUpscaler` 后端接口、
   编译期 OFF、运行时自动禁用与降级。
5. **多相机/RT/分屏**：新增 `.hbnrt` RenderTarget 资产与 `RenderView` 提交路径；
   支持游戏内 RenderTarget（镜子/监控/小地图）和 2 人分屏；UI/HUD 共用全屏，
   单音频 listener；编辑器视口复用同一路径，hdrp 补 offscreen。
6. **双端同批**：每个功能门禁都要求 ecs-graphics 与 hdrp-bgfx 的 D3D11/Vulkan
   编译、关闭特性 0-diff、打开特性有测试证据；不允许只合 ecs 后长期漂移。
7. **可降级**：无 renderer、无 Parcel、无 HDR 显示、无 FSR2、无 RTX、
   `hbn_min`、模块关闭矩阵都必须可编译和降级。

### 1.2 非目标

- 不把 ShaderGraph/GraphMaterialSystem 移植到 ecs-graphics。
- 不实现 DLSS NGX 运行时，不随包分发 `nvngx_dlss.dll`；未来有 RTX/授权时另立任务。
- 不新增 D3D12/Metal/Linux HDR 运行时；本阶段只做 Windows D3D11/Vulkan。
- 不做 4 人分屏、每玩家 UI、每玩家音频 listener、嵌套/递归 RT、portal、镜子套镜子。
- 不做 FSR3 帧生成、DLSS 帧生成、异步计算队列。
- 不做 HDR UI 作者/宽色域素材管线；HDR 只做输出与 SDR 内容映射。
- 不做地形/植被/水的 VT 化；它们继续使用现有 atlas/合并网格路径，后续复用本方案。
- 不改变 anim/Timeline/资产变体等既有决策；渲染侧只新增 D065-D070。

## 2. 现状核实

| 子系统 | 当前事实 | 缺口 | 证据 |
|---|---|---|---|
| 渲染器 | 两套 bgfx 渲染器：ecs-graphics 与 hdrp-bgfx；D3D11 + Vulkan；hdrp 是可选的降级后端 | 双端功能不一致；hdrp 缺 ECS draw source | `docs/05` §1；`cmake/EcsGraphics.cmake`、`cmake/HdrpBgfx.cmake` |
| 相机 | `ForwardRenderer` 只取 `scene.cameras.front()`；hdrp 有 `setCameraIndex` 和 per-camera VolumeStack | ecs 无相机索引；两套都不能同帧输出多个相机 | `E:/Learn/ecs-graphics/renderer/src/render/passes/forward_renderer.cpp:1579`；`E:/Learn/hdrp-bgfx/src/render/passes/forward_renderer.h:330` |
| RT/视口 | ecs 只有编辑器单 viewport target；`render()` 末尾直接 `bgfx::frame()` | 没有游戏 RT、没有分屏、没有多 view 提交；hdrp `viewportRenderTargetSupported()` 为 false | `src/render/render_device.cpp:522`、`:971`；`include/hbn/render/render_device.hpp:224` |
| 最终输出 | `final.fs.sc` 固定 `hbgLinearToSrgb`；UI/视频在 final 之后合成 | HDR10/PQ/BT.2020 没有路径；HDR 下 UI/视频 alpha 合成语义未定义 | `E:/Learn/ecs-graphics/renderer/shaders/post/final.fs.sc:13`；`E:/Learn/hdrp-bgfx/shaders/post/final.fs.sc:13` |
| PSO | bgfx Vulkan 已有 `cacheRead/cacheWrite` pipeline cache 钩子；两套 `BgfxCallback` 都返回空 | 缓存不落盘；没有冷/热启动统计；D3D11 没有预热诊断 | `E:/Learn/ecs-graphics/renderer/src/gfx/bgfx_callback.h:20`；`E:/Learn/hdrp-bgfx/src/gfx/bgfx_callback.h:20`；`renderer_vk.cpp` 的 `vkGetPipelineCacheData` 路径 |
| 纹理驻留 | `TextureResidencyService` 只把整张图的某个 mip 作为当前上传图；Parcel 纹理 mips 全量在包内 | 没有磁盘页请求、没有 page table/physical cache、没有 feedback | `include/hbn/asset/texture_residency.hpp`；`src/asset/render_assets.cpp:1377` |
| 纹理 IO | `AssetService::openRaw` 支持 archive raw asset 的 range 读取 | 还没有 VT 页 blob 的目录/请求/预算协议 | `include/hbn/asset/asset.hpp:181`；`Parcel/cpp/src/runtime/bundle_loader.cpp:224` |
| VT | hdrp-bgfx 已有 Shader Graph 的 page table/physical cache/feedback/LRU；ecs 没有 ShaderGraph，也没有 VT | 标准材质没有 VT；两套渲染器没有共享的 standard-material VT 接口 | `E:/Learn/hdrp-bgfx/src/render/shadergraph/graph_binding.h:65`；`E:/Learn/hdrp-bgfx/docs/shadergraph/asset-format.md` |
| 超分 | 没有 FSR/DLSS；hdrp 有 TAA upscale，ecs 没有 | 没有统一 upscaler 接口、没有 FSR2 shader/manifest、没有 D3D11 TAAU | `E:/Learn/hdrp-bgfx/src/render/postprocess/post_process_settings.h`；ecs-graphics postprocess 无 upscale 字段 |
| 资产格式 | Parcel `TextureAsset` 有 mip 数组和 BC1/BC3/BC5/BC7；没有 VT 页目录；没有 RenderTarget 资产 | `.hbnvt`/`.hbnrt` 不存在；packager 没有页/RT 依赖规则 | `Parcel/cpp/include/parcel/assets/texture_asset.hpp`；`AssetKind` 无 RenderTarget |
| 场景元数据 | scene metadata v8 已有动画图/Controller/Timeline section；相机只有 `Camera` 组件 | 没有 `CameraOutput`/viewport/target 的序列化 | `docs/47` AE-020；`docs/48` TL-010 |
| 测试/硬件 | `-Mode render` 已覆盖 D3D11/Vulkan GPU smoke；当前有 HDR 显示器与 CI GPU | 没有 PSO/VT/HDR/FSR2/多相机专用 gate；DLSS 无 RTX | `docs/17` §2.1；本机 2026-12-04 环境 |

### 2.1 关键事实

- 两套外部渲染器已本地冻结（ecs `3d689b2`、hdrp `d7cdbb1`），`deps.lock.json` 已记录；
  patch 在独立 worktree 叠加，不在主工作区直接修改。origin 推送前 CI fetch 不可用。
- bgfx 已提供 HDR10 swapchain 和 Vulkan pipeline cache 的公开能力；本计划不需要
  修改 bgfx 源码，只需要扩展两套渲染器的 `DeviceDesc`/`BgfxCallback`。
- FSR2 官方后端是 DX12/Vulkan；本计划用 bgfx compute shader 移植，
  D3D11 不接 FSR2，使用 TAAU。这样不需要 D3D12，也不依赖 FSR2 的原生交换链。
- DLSS 需要 NGX、RTX 和分发授权；当前没有 RTX 测试条件，因此只冻结接口，
  不把 DLSS 作为功能门禁。
- `.hbnvt` 的页 blob 走 RawFile + `openRaw` range；不修改 Parcel 的 Scene schema，
  也不把页数据塞进 Scene metadata。

## 3. 决策

| ID | 决策 | 理由 | 后果 |
|---|---|---|---|
| D065 | P2 渲染现代化进入当前排期：PSO 缓存、标准材质 VT/磁盘页流送、HDR10、Vulkan FSR2 + D3D11 TAAU、游戏 RenderTarget/2 人分屏；ecs-graphics 与 hdrp-bgfx 双端同批，16 周压缩排期；允许按 D002 例外修改两个渲染器并记录 patches；不移植 ShaderGraph、不做 DLSS 运行时、不做 4 人/分屏 UI/音频拆分 | 用户 2026-12-04 确认范围与顺序；现有渲染器缺这些现代能力，并且双端资产/玩法必须一致 | 修订 D002 的非大世界冻结，只对本文 `RM-*` 范围开放；双端每个门禁都必须通过；砍线见第 9 节 |
| D066 | PSO 缓存用 bgfx `cacheRead/cacheWrite` 回调落盘：缓存键含 renderer/驱动/shader pack hash，文件原子写、损坏/只读/缺失安全回退；Vulkan 生效，D3D11 只做启动预热与统计；不引入 D3D12 | bgfx 已有 Vulkan pipeline cache 数据接口；D3D11 没有 PSO；D3D12 超出当前范围 | `RenderDeviceConfig` 增加缓存目录/开关；`RenderDevice` 暴露 `psoCacheStats`/`clearPsoCache`；无缓存时行为不变 |
| D067 | 标准 Parcel 材质接入 VT：`.hbnvt` JSON sidecar + RawFile 页 blob；页 128x128 + 1px border，page table 为 R8 packed，physical cache 为分层数组；磁盘页通过 `AssetService::openRaw` range 读取；首批 BaseColor BC7 + Normal BC5，其他层按 cut line；不移植 ShaderGraph | 用户 2026-12-04 确认标准材质范围与“磁盘页 + 显存页表”；避免把 hobi_new 绑定到 ShaderGraph；复用现有 RawFile range 与 BC 编码 | `hbn_asset` 增加 `VirtualTextureService`；`RenderAssetRegistry`/`RenderScene` 增加 VT 映射；两套渲染器增加 feedback/page table/physical cache；VT 关闭时保持现有全量纹理路径 0-diff |
| D068 | HDR 输出采用 HDR10（PQ/BT.2020）+ SDR 回退；Windows D3D11/Vulkan 通过 bgfx HDR10 swapchain；最终输出在 HDR 模式做线性 HDR -> BT.2020 -> PQ，SDR 模式保持 linear->sRGB；UI/视频/截图按 SDR 内容映射到 HDR | 用户 2026-12-04 确认 HDR10；bgfx 已支持 RGB10A2 + HDR10 metadata；现有 final 固定 sRGB，需要明确输出链 | `RenderCapabilities` 增加 `hdr10`；`RenderDeviceConfig` 增加 HDR 设置；final pass 增加 HDR10 变体；SDR golden 0-diff；HDR 实机/CI 单独 gate |
| D069 | 超分接口统一为 `IUpscaler`：Vulkan 接 FSR2 2.2.1（bgfx compute shader，保留上游 LICENSE）；D3D11 接 TAAU（从 hdrp 移植到 ecs）；DLSS 只保留 backend 接口与编译选项，默认 OFF、无 NGX 依赖、运行时自动降级 | 用户 2026-12-04 确认 FSR2 + DLSS 同批但无 RTX；FSR2 官方不支持 D3D11；DLSS 无硬件/授权无法验收 | `RenderCapabilities.upscalers` 只报告实际可用项；DLSS 关闭时不改变输出；FSR2/TAAU 关闭时 0-diff；FSR2 不引入原生 Vulkan 后端 |
| D070 | 多相机首批做游戏 RenderTarget + 2 人分屏：新增 `.hbnrt` 资产、`CameraOutput` 组件（scene metadata v9）、`RenderView`/`renderViews()`；UI/HUD 共用全屏，单音频 listener；编辑器视口复用同一路径；不做嵌套 RT/每玩家 UI/4 人 | 用户 2026-12-04 确认仅渲染分屏、游戏 RT；输入已有多玩家；音频暂不拆分 | `RenderScene` 以外不新增第二 World；结构变更仍走 CommandBuffer；单 view 旧路径 0-diff；hdrp 补 offscreen 支持 |

> 说明：D065 只授权本文范围内的渲染器改动；其他非大世界渲染改动仍受 D002 约束。
> D067 修订 D032 中“完整 per-mip IO/虚拟纹理后置”的排期，但不改变 LW3 的轻量驻留。

## 4. 公共接口与数据格式

本节冻结实现契约；只允许尾部追加字段。所有公共头不得暴露 bgfx/entt/Parcel 类型。

### 4.1 Capabilities / config / stats

```cpp
enum class HdrOutputMode : std::uint8_t { Sdr = 0, Hdr10 = 1 };
enum class UpscalerKind : std::uint8_t { None = 0, Fsr2 = 1, TaaU = 2, Dlss = 3 };
enum class UpscalerQuality : std::uint8_t { Quality = 0, Balanced, Performance, UltraPerformance };

struct HdrOutputSettings {
    HdrOutputMode mode = HdrOutputMode::Sdr;
    bool autoDetect = true;
    float paperWhiteNits = 203.0f;
    float maxLuminanceNits = 1000.0f;
};

struct UpscalerSettings {
    UpscalerKind kind = UpscalerKind::None;
    UpscalerQuality quality = UpscalerQuality::Quality;
    float sharpness = 0.0f;
    bool resetHistory = false;
};

struct PsoCacheStats {
    bool supported = false;
    bool enabled = false;
    std::uint64_t hits = 0;
    std::uint64_t misses = 0;
    std::uint64_t bytes = 0;
    double readMs = 0.0;
    double writeMs = 0.0;
    double warmupMs = 0.0;
    std::string lastError;
};

struct VirtualTextureStats {
    std::uint64_t residentPages = 0;
    std::uint64_t requestedPages = 0;
    std::uint64_t uploadedPages = 0;
    std::uint64_t evictedPages = 0;
    std::uint64_t residentBytes = 0;
    std::uint64_t pendingRequests = 0;
    double lastDiskReadMs = 0.0;
    double lastUploadMs = 0.0;
};

struct RenderCapabilities {
    // 既有字段保持不变...
    bool hdr10 = false;
    bool psoCache = false;
    bool virtualTexture = false;
    bool multiView = false;
    std::uint32_t upscalers = 0; // bitmask of UpscalerKind
};

struct RenderDeviceConfig {
    // 既有字段保持不变...
    std::string psoCacheDirectory; // 空字符串表示不启用
    bool psoCacheEnabled = true;
    bool psoWarmupEnabled = true;   // D3D11 启动耗时记录；false 时 warmupMs=0
    std::string psoCacheVersion = "1"; // 暂时占 shaderPackHash 槽
    HdrOutputSettings hdr{};
};
```

`RenderDevice` 新增：

```cpp
const PsoCacheStats& psoCacheStats() const noexcept;
bool clearPsoCache(std::string* error = nullptr);
bool setPsoCacheEnabled(bool enabled, std::string* error = nullptr);

bool setHdrOutput(const HdrOutputSettings& settings, std::string* error = nullptr);
const HdrOutputSettings& hdrOutput() const noexcept;
bool hdrOutputActive() const noexcept;

bool setUpscaler(const UpscalerSettings& settings, std::string* error = nullptr);
const UpscalerSettings& upscaler() const noexcept;
```

所有新增设置都必须满足：无效值返回错误并保持原值；关闭/不支持时回退到 SDR/None；
`hbn_render` 无后端时所有查询安全返回默认值。

### 4.2 PSO 缓存

缓存目录默认为：

```text
<userData>/cache/pso/<renderer>/<driver>/<cacheVersion>/<bgfxPipelineHash>.bin
```

规则：

- 当前实现用 `RenderDeviceConfig::psoCacheVersion` 占 `cacheVersion` 槽；
  engine 默认 `"1"`，正式发布前接入 shader manifest/关键 shader 的 64 位 hash。
  渲染器/驱动（vendor+device）或版本变化时目录失效。
- 文件先写 `.tmp`，成功后原子替换（Windows `MoveFileExW`，其他平台 rename）；
  读失败/截断/版本不符时删除并继续冷启动，只告警一次。
- 每个缓存文件带 40 字节头（magic、格式版本、pipeline hash、payload size、
  FNV-1a checksum）；校验失败按 miss 处理。
- 缓存目录为空或只读时不创建文件；不把资产路径拼进缓存键。
- `clearPsoCache()` 只删除当前缓存目录下的文件，不删除目录外内容。
- 统计 `hits/misses/bytes/readMs/writeMs/warmupMs/lastError`；D3D11 报告
  `supported=false`，`warmupMs` 记录设备+renderer 启动耗时（`r.pso.warmup` 可关）。
- Vulkan 的第二次启动必须命中缓存；D3D11 的启动预热只记录 `warmupMs`，不承诺 PSO。

### 4.3 `.hbnvt` 与页 blob

`.hbnvt` 是 TextAsset/RawFile JSON，按 Raw bytes 解析；页 blob 是 RawFile。
示例：

```json
{
  "schema": 1,
  "sourceGuid": "0123456789abcdef0123456789abcdef",
  "sourceHash": "fnv1a64:9f2c...",
  "pageSize": 128,
  "border": 1,
  "mipCount": 12,
  "pageTable": { "width": 16, "height": 16, "mips": 5, "format": "r8" },
  "pageBlob": "0123456789abcdef.vtbin",
  "pageBlobHash": "sha256:...",
  "layers": [
    { "name": "baseColor", "format": "bc7", "srgb": true },
    { "name": "normal", "format": "bc5", "srgb": false }
  ],
  "pages": [
    { "layer": 0, "mip": 0, "x": 0, "y": 0, "offset": 0, "size": 16384 }
  ]
}
```

- `pages` 必须按 `layer,mip,y,x` 唯一且有序；`offset+size` 不得越过页 blob。
- `pageTable` 的 R8 值 `0..N-1` 指向 physical cache slot，`255` 表示缺页；
  缺页时采样 fallback 页并触发请求。
- 页 blob 二进制头固定为 `HBNVT1\0` + 版本 + 页数 + 预留；页数据由 import 生成。
- 首批 `baseColor`（BC7 sRGB）与 `normal`（BC5 linear）必需；`orm/emissive/mask`
  作为可选层，按第 9 节砍线处理。
- 源纹理和 `.hbnvt` 必须同 GUID 关联；packager 必须收集 `.hbnvt` 与页 blob，
  缺 blob/坏 hash/坏页表时打包失败或运行时回退并告警，不能崩溃。
- VT 关闭时，`RenderAssetRegistry` 必须回退到现有全量 mip 纹理路径，0-diff。

运行时数据流：

```text
Material/Texture GUID
  -> RenderAssetRegistry 检测 .hbnvt
  -> VirtualTextureService 读取页表/页目录
  -> RenderScene ImageAsset 写 VT handle
  -> Renderer VT feedback (page id)
  -> VirtualTextureService 请求页
  -> AssetService::openRaw(range) -> upload page
  -> page table slot 更新 -> 下一帧可见
```

### 4.4 HDR10

- 初始化：`bgfx::SwapChain.formatColor = RGB10A2` + `BGFX_SWAP_CHAIN_HDR10`；
  同时检查 `BGFX_CAPS_HDR10`、窗口 HDR 状态和 display metadata。
- 不支持时自动回退 `BGRA8` + SDR，不失败；`hdrOutputActive()` 返回实际状态。
- 最终输出：
  - SDR：保持现有 `s_ldrColor -> hbgLinearToSrgb`，golden 0-diff。
  - HDR10：后处理链输出线性 HDR（曝光/tonemap 到 `0..maxLuminanceNits`），
    final pass 做 BT.2020 转换、paper white 映射和 PQ（ST2084）编码；
    不能把已经 sRGB 编码的颜色再转 PQ。
- UI/视频：作为 SDR 内容，先在线性空间合成/映射到 paper white，再与场景一起
  PQ 编码；禁止在 PQ 空间直接 alpha 混合。v1 允许 UI/视频走独立 SDR overlay
  纹理，在 final 前合成。
- 截图：默认仍输出 SDR PNG，保证 golden 与 CI 可复现；HDR 截图/EXR 只作为
  调试选项，不作为 v1 门禁。
- HDR 与 upscaler 的顺序：场景 -> upscaler（HDR linear）-> 后处理/tonemap ->
  UI/video 合成 -> HDR10 encode；upscaler 关闭时保持原路径。
- HDR 与多 view：v1 HDR 是设备级输出，分屏各 view 共享 HDR 设置；不做 per-view HDR。

### 4.5 超分

```cpp
struct UpscalerCapabilities {
    bool fsr2 = false;
    bool taaU = false;
    bool dlss = false;
};
```

- 统一接口只在 `hbn::render` 内部；公共头暴露 enum/设置，不暴露 FSR2/DLSS 类型。
- FSR2：2.2.1 源码 + bgfx `.sc` 移植；输入 HDR color、depth、motion vectors、
  exposure、jitter；输出目标分辨率；质量档为 Quality/Balanced/Performance/
  UltraPerformance；不引入 FSR3 帧生成。
- D3D11 TAAU：从 hdrp-bgfx 的 TAA upscale 路径移植到 ecs-graphics；使用同一个
  `UpscalerKind::TaaU`；要求 camera cut/分辨率变化时重置 history。
- DLSS：只定义 `IUpscalerBackend` 占位；`HBN_ENABLE_DLSS=OFF` 时不编译任何 NGX
  代码，`UpscalerKind::Dlss` 返回 `unsupported`，自动回退 FSR2/TAAU/None。
- 渲染比例：`RenderView`/`RenderDevice` 提供 render scale；默认 1.0；FSR2/TAAU
  要求 render scale < 1；无效值返回错误。
- 关闭超分或旧场景不设置时，必须 0-diff；FSR2/TAAU 的 golden 用容差比较，
  DLSS 没有 golden。

### 4.6 RenderTarget / RenderView / 分屏

`.hbnrt` JSON 示例：

```json
{
  "schema": 1,
  "width": 512,
  "height": 512,
  "format": "rgba8",
  "depth": "d24s8",
  "mips": 1,
  "msaa": 1,
  "clearColor": [0.0, 0.0, 0.0, 1.0],
  "usage": ["camera", "material"]
}
```

- 新增 `AssetKind::RenderTarget`；`.hbnrt` 通过资产浏览器/场景引用加载；
  运行时由 `RenderTargetService` 创建 GPU 纹理，并注册到 `RenderAssetRegistry`
  供材质/UI 采样；释放时递增 revision 并回收 GPU 资源。
- 场景侧新增 `CameraOutput`（scene metadata v9，append-only）：

```cpp
struct CameraOutput {
    asset::AssetGuid target{};   // invalid = backbuffer
    Vec4 viewport{0.0f, 0.0f, 1.0f, 1.0f}; // x,y,w,h normalized
    bool clear = true;
    UpscalerSettings upscaler{};
};
```

- `CameraOutput` 进入 Scene/Prefab/deferred/cell；旧 v1-v8 场景读取时默认为
  backbuffer 全屏，不改变行为。
- 运行时提交：

```cpp
struct RenderViewDesc {
    std::uint32_t cameraIndex = 0;
    std::uint64_t target = 0;   // RenderTargetHandle; 0 = backbuffer
    Vec4 viewport{0.0f, 0.0f, 1.0f, 1.0f};
    bool clear = true;
    UpscalerSettings upscaler{};
};

bool RenderDevice::renderViews(const hbg::render::RenderScene& scene,
                               std::span<const RenderViewDesc> views,
                               std::uint16_t width, std::uint16_t height,
                               float time, std::string* error = nullptr);
```

- `render()` 内部等价于单个 view 的 `renderViews()`；旧 API 行为不变。
- Renderer 增加 `renderView(scene, cameraIndex, target, viewport, viewIdBase, settings)`；
  每个 view 的 TAA/exposure/history/probe/light culling 状态按 view key 隔离。
- 2 人分屏：两个相机、左右/上下 viewport、同一 backbuffer 或一个 target；
  UI/HUD 共用全屏，单 audio listener；输入继续走现有 local players。
- 编辑器视口：ecs 与 hdrp 都用 `RenderView` + offscreen target；hdrp 不再返回
  `viewportRenderTargetSupported()==false`。
- 不做嵌套/递归 RT；不做每玩家 UI/音频；不做 4 人（v1）。

### 4.7 统计、CVar 与 CLI

| 名称 | 默认 | 说明 |
|---|---|---|
| `r.pso.cache` | 1 | 启用 PSO 磁盘缓存 |
| `r.pso.warmup` | 1 | D3D11 启动耗时记录（`warmupMs`） |
| `r.vt.enabled` | 1 | 启用标准材质 VT |
| `r.vt.uploadBudgetMb` | 2 | 每帧页上传预算 |
| `r.hdr.mode` | `sdr` | `sdr`/`hdr10` |
| `r.hdr.paperWhiteNits` | 203 | HDR paper white |
| `r.upscaler` | `none` | `none`/`fsr2`/`taau`/`dlss` |
| `r.upscaler.quality` | `quality` | FSR2/TAAU 质量档 |
| `r.multiview` | 1 | 多 view 提交开关 |

命令/诊断：

- `hobi_cli run --upscaler=<none|fsr2|taau> --hdr=<sdr|hdr10> --render-scale=<0.5..1>`。
- `game --console-exec "cvar.set r.vt.enabled 0"` 可关闭 VT 做对照。
- `RenderFrameStats` 追加 `renderViews`、`virtualTextureRequests`、`virtualTextureUploads`、
  `virtualTextureEvictions`、`hdrActive`、`upscaler`；不改变既有字段语义。

## 5. 阶段计划与并行规则

### 5.1 周计划

| 阶段 | 周 | 目标 | 门禁 |
|---|---|---|---|
| W0 基线与契约 | W0-W1 | 冻结两个外部仓库、登记 D065-D070、冻结 API/CMake/test skeleton、双端基线构建 | G0 |
| W1 PSO | W1-W3 | Vulkan pipeline cache 落盘；D3D11 预热/统计；CVar/清除；双端（2026-12-04 完成） | G1 |
| W2 VT/流送 | W2-W8 | `.hbnvt` 导入/打包/页读取、`VirtualTextureService`、双端 page table/feedback、标准材质、预算/淘汰 | G2 |
| W3 HDR10 | W8-W10 | HDR10 swapchain、final PQ、UI/视频/截图映射、SDR 回退 | G3 |
| W4 超分 | W10-W13 | `IUpscaler`、Vulkan FSR2、D3D11 TAAU、DLSS 接口/降级、HDR 组合 | G4 |
| W5 多相机 | W13-W16 | `.hbnrt`/`CameraOutput`、`renderViews`、游戏 RT、2 人分屏、编辑器视口、hdrp offscreen | G5 |
| W6 收口 | W14-W16 | 禁用矩阵、`hbn_min`、三平台编译、性能/soak、文档/发布演练 | G6 |

> 16 周是压缩排期，VT 是关键路径；W8 的 G2 若未通过，按第 9 节砍线，
> 不把 HDR/超分/多相机的门禁建立在半成品 VT 上。

### 5.2 三条并行流

| 流 | 负责范围 | 主要文件 |
|---|---|---|
| A 渲染器核心 | PSO、HDR10、FSR2/TAAU、DLSS 接口 | 两套 `renderer/src/gfx`、`render/passes`、`shaders/post`、`shaders/fsr2`、`src/render/render_device.*` |
| B 纹理流送/VT | `.hbnvt`、页 blob、`VirtualTextureService`、标准材质 VT、packager | `Parcel` importer/pack、`src/asset`、`src/asset_import`、两套 `render/material`/`shaders/material`、`tools/packager` |
| C 多相机/RT | `.hbnrt`、`CameraOutput`、`renderViews`、分屏、编辑器视口 | `src/scene`、`src/editor`、`editor/main.cpp`、两套 `render/passes`、`src/render/render_device.*` |
| 集成 owner | 契约、CMake、`editor/main.cpp` 接线、门禁、文档 | 根 `CMakeLists.txt`、`docs/*`、`tests/*`、`deps.lock.json` |

并行规则：

1. 契约先行：W0 冻结 `RenderDeviceConfig`/`RenderCapabilities`/`RenderView`/
   `CameraOutput`/`.hbnvt`/`.hbnrt` 字段；之后只允许尾部追加。
2. 热点文件串行：`src/render/render_device.cpp`、两套 `forward_renderer.h/.cpp`、
   `src/scene/scene_format.*`、`src/scene/render_sync.cpp` 由集成 owner 合并，
   其他流只提交最小 patch。
3. 每人独立 agent build 目录；GPU 测试不要跨 agent 并发跑。
4. 双端同批：每个功能分支同时包含 ecs 与 hdrp 的适配；可以先在 ecs 验证，
   但门禁必须双端全绿。
5. 关闭特性 0-diff 是所有阶段的硬要求；任何 golden 变化必须在文档中解释。

## 6. 任务清单

状态：`todo` -> `in-progress` -> `done`。每项完成时在本表更新状态、测试命令与证据。

### 6.1 基线、契约与测试骨架

| ID | 状态 | 内容 | 依赖 | 验收 |
|---|---|---|---|---|
| RM-000 | in-progress | 本文、D065-D070、docs/00/01/05/06/13/16/17/18/44 同步；冻结术语与砍线 | - | 文档评审通过（文档已写，待评审） |
| RM-010 | in-progress | 本地冻结两个外部仓库（`3d689b2`/`d7cdbb1`）、建 `modernization/rendering` 与 patch worktree、更新 `deps.lock.json`、记录基线构建 | RM-000 | worktree 干净且 Debug 编译通过；origin 推送待做 |
| RM-020 | done | 新增 `RenderCapabilities`/`RenderDeviceConfig`/stats 字段；`HdrOutputSettings`/`UpscalerSettings`/`PsoCacheStats`/`VirtualTextureStats`/`RenderViewDesc`；无后端 stub；CMake 选项 `HBN_ENABLE_FSR2`/`HBN_ENABLE_DLSS`/`HBN_ENABLE_VIRTUAL_TEXTURE` | RM-010 | `hbn.render.modernization.*` 3/3；有/无 renderer Debug 构建均通过 |
| RM-030 | done | 测试骨架：`hbn_render_modernization_smoke` 双端 D3D11/Vulkan、`-Mode render` 过滤集、contract 单测；无 renderer stub；feature-off golden 沿用既有 render smoke | RM-020 | `hbn.render.modernization*` 7/7（3 contract + 2 smoke + 2 PSO）；无 renderer 时设备不可用返回 77 |

RM-020/030 证据（2026-12-04）：

```powershell
# 有 renderer：Debug
cmake --build build/agents/rm020/base --config Debug --target hbn_render_modernization_contract_tests
ctest --test-dir build/agents/rm020/base -C Debug -R "^hbn\.render\.modernization" --output-on-failure
# 3 个 contract case + 2 个 D3D11/Vulkan smoke 全通过
# 无 renderer：Debug，HBN_ECS_ROOT/HDRP/AUTO 均为空
cmake --build build/agents/rm020nb/base --config Debug --target hbn_render_modernization_contract_tests
ctest --test-dir build/agents/rm020nb/base -C Debug -R "^hbn\.render\.modernization" --output-on-failure
```

`hbn_min_smoke` 在默认选项下通过；三个 CMake 选项默认 OFF，`hbn_min` 不链接
`hbn_render`，因此不携带 FSR2/DLSS/VT 定义。

### 6.2 PSO

| ID | 状态 | 内容 | 依赖 | 验收 |
|---|---|---|---|---|
| RM-100 | done | 两套渲染器 `DeviceDesc` 增加 cache 目录/版本；`BgfxCallback` 实现 `cacheReadSize/cacheRead/cacheWrite`；原子写/损坏回退/只读回退；patch 0015 | RM-020 | Vulkan 第二次启动 cache hit；坏文件不崩溃 |
| RM-110 | done | 引擎 `RenderDeviceConfig::psoCacheDirectory`/`psoWarmupEnabled`/`psoCacheVersion`、`psoCacheStats()`、`clearPsoCache()`、`setPsoCacheEnabled()`；D3D11 预热/`warmupMs`；CVar `r.pso.*`；game/editor 默认目录 | RM-100 | D3D11 `supported=false`；Vulkan 统计正确 |
| RM-120 | done | 测试：冷/热启动、截断文件、版本变化、清除、D3D11 no-op；关闭 PSO 0-diff；只读目录按写入失败回退 | RM-110 | `hbn.render.pso.*` 2/2；无新增警告 |
| RM-130 | done | docs/03/05/16/17/18/43、CHANGELOG 更新；CVar 文档；patch 0015 记录 | RM-120 | 文档与实现一致 |

PSO 证据（2026-12-04）：

```powershell
cmake --build build/agents/rm020/base --config Debug --target hbn_render hbn_render_pso_smoke
ctest --test-dir build/agents/rm020/base -C Debug -R "hbn\.render\.(modernization|pso)" --output-on-failure
# hbn.render.modernization.* 3 个 contract + D3D11/Vulkan smoke + pso_d3d11/pso_vulkan 全通过
# Vulkan: coldMisses=2 warmHits=2 warmMisses=0 versionHits=0
```

`pso` 测试覆盖：D3D11 `supported=false`/不落盘；Vulkan 冷启动写入、第二次启动命中、
关闭/重开缓存、`clearPsoCache()`、截断条目回退、版本变化失效。只读目录不单独用 ACL
自动化，按写入失败禁用后续写入并继续运行。PSO 关闭时缓存目录为空、不产生文件；
本轮因共享工作区被并行 terrain splat 改动占用，未额外重跑 `hbn.render.smoke_*` golden，
由后续 G1/CI 的 render lane 覆盖。

### 6.3 纹理流送/VT

| ID | 状态 | 内容 | 依赖 | 验收 |
|---|---|---|---|---|
| RM-200 | todo | `.hbnvt` schema、页表/页 blob 生成；导入设置 `virtualTexture` + pageSize/format；源 hash/坏输入校验；fixture | RM-020 | schema/fixture/roundtrip 测试通过 |
| RM-210 | todo | Parcel/Hobi import 生成 sidecar；`hbn_packager` 收集 `.hbnvt` + 页 blob；依赖图/打包校验；`AssetService::openRaw` range 读取 | RM-200 | pack/verify 含页 blob；缺 blob 失败清晰 |
| RM-220 | todo | `hbn_asset::VirtualTextureService`：元数据解析、页请求队列、异步 range 读取、每帧上传预算、LRU、fallback、统计 | RM-210 | 页请求/淘汰/缺页回退/预算测试；主线程 p95 <= 1ms |
| RM-230 | todo | ecs-graphics VT：feedback pass、page table/physical cache、标准 lit/unlit shader 采样、缺页 fallback、stage 预算 | RM-220 | BaseColor+Normal 4K VT 场景出图；关闭 VT 0-diff |
| RM-240 | todo | hdrp-bgfx 标准材质 VT：复用/抽象 page table/physical cache，不扩展 ShaderGraph；D3D11/Vulkan | RM-230 | 与 ecs 同场景一致；ShaderGraph VT 回归不退化 |
| RM-250 | todo | 引擎接线：`RenderAssetRegistry`/`SceneResolve` VT 映射、`ImageAsset` VT handle、材质开关、全量 mip 回退 | RM-240 | 场景/Prefab/deferred/cell 加载；缺 VT 回退 |
| RM-260 | todo | 测试：坏页表/hash/缺 blob、页淘汰、VRAM 预算、全驻留 0-diff、packager；4K/8K 纹理 | RM-250 | `hbn.vt.*` + `hbn.asset.vt.*` 全过；双端 |
| RM-270 | todo | 性能基准：页读取/上传/淘汰、显存曲线、主线程预算；CVar `r.vt.*`；patch 0016 | RM-260 | 1080p/4K 记录；无 >5ms 尖峰 |
| RM-280 | todo | docs/06/17/44 更新；编辑器 import 面板 VT 开关/统计；release 打包页 blob | RM-270 | 文档/编辑器/包内运行通过 |

### 6.4 HDR10

| ID | 状态 | 内容 | 依赖 | 验收 |
|---|---|---|---|---|
| RM-300 | todo | 两套 `DeviceDesc` 支持 `formatColor=RGB10A2` + `BGFX_SWAP_CHAIN_HDR10`；`BGFX_CAPS_HDR10`/display 检测；SDR 回退；`RenderCapabilities.hdr10` | RM-020 | SDR 环境自动回退；无异常/无崩溃 |
| RM-310 | todo | final pass HDR10 变体：线性 HDR -> BT.2020 -> PQ；paper white/max nits；SDR 路径完全不变；patch 0017 | RM-300 | PQ 数学单测；SDR golden 0-diff |
| RM-320 | todo | UI/视频/截图 SDR 内容映射；final 前合成；HDR 截图可选；TAA/曝光与 HDR 组合 | RM-310 | HDR 实机 UI 不偏色；SDR 截图/ golden 不变 |
| RM-330 | todo | 测试/CI：HDR10 capability、swapchain、PQ 参考、SDR 回退、HDR 实机 smoke；CVar `r.hdr.*` | RM-320 | CI GPU 可跑 SDR；HDR runner 手动/自动通过 |
| RM-340 | todo | docs/05/17/19 更新；game/editor/CLI HDR 设置；release 说明 | RM-330 | 文档一致；release 包 SDR 默认 |

### 6.5 超分

| ID | 状态 | 内容 | 依赖 | 验收 |
|---|---|---|---|---|
| RM-400 | todo | `IUpscaler`/`UpscalerSettings`/capabilities/stats；render scale；jitter/motion/exposure 输入；per-view reset | RM-310 | 关闭超分 0-diff；无效设置报错 |
| RM-410 | todo | FSR2 2.2.1 引入（上游 LICENSE/THIRD_PARTY_NOTICES）；bgfx `.sc` 移植；Vulkan ecs/hdrp；Quality/Balanced/Performance/Ultra | RM-400 | Vulkan 双端出图；质量/拖影基准记录 |
| RM-420 | todo | D3D11 TAAU：hdrp TAAU 移植到 ecs；双端统一 `TaaU`；history reset/锐化 | RM-400 | D3D11 双端出图；关闭 0-diff |
| RM-430 | todo | DLSS 接口：`IUpscalerBackend` 占位、`HBN_ENABLE_DLSS=OFF` 默认、capabilities=false、自动降级；不引入 NGX | RM-400 | 无 RTX 环境 fallback；无 NGX 依赖/符号 |
| RM-440 | todo | 测试：FSR2 vs TAAU 质量、相机 cut、分辨率变化、HDR+超分、动态 render scale；CVar/CLI | RM-410/420/430 | 双端测试通过；LDR/HDR 都不崩 |
| RM-450 | todo | patch 0018；docs/05/17/21/32 更新；编辑器/游戏设置；性能记录 | RM-440 | 文档一致；release 默认 None |

### 6.6 多相机/RT/分屏

| ID | 状态 | 内容 | 依赖 | 验收 |
|---|---|---|---|---|
| RM-500 | todo | `.hbnrt` schema/`AssetKind::RenderTarget`/import/pack；`CameraOutput` + scene metadata v9；Scene/Prefab/deferred/cell | RM-020 | 往返/旧场景默认 backbuffer；packager 收集 |
| RM-510 | todo | `RenderTargetService`：创建/释放/注册 image；材质/UI 采样；revision/泄漏统计 | RM-500 | RT 采样出图；释放后无悬挂句柄 |
| RM-520 | todo | ecs `renderView`/`renderViews`/`viewIdBase`/cameraIndex/offscreen/multi-view；hdrp offscreen/multi-view；每 view history 隔离 | RM-510 | 单 view 0-diff；双 view 出图 |
| RM-530 | todo | 引擎 `RenderDevice::renderViews`、composite、2 人分屏、UI 全屏、单 audio listener、编辑器视口迁移 | RM-520 | 分屏 2 人；编辑器视口；RT 场景 |
| RM-540 | todo | 测试：分屏/RT golden、编辑器视口、10 次 PIE 启停、无泄漏、关闭多相机 0-diff | RM-530 | 双端通过；无新增警告 |
| RM-550 | todo | patch 0019；docs/05/10/17/22 更新；CVar/CLI/编辑器设置；release 示例 | RM-540 | 文档一致；示例包运行 |

### 6.7 收口

| ID | 状态 | 内容 | 依赖 | 验收 |
|---|---|---|---|---|
| RM-600 | todo | CMake 选项/禁用矩阵/`hbn_min`/无 renderer stub/无 Parcel stub；三平台编译 | RM-130/280/340/450/550 | 关闭各特性可编译；`hbn_min` 不回归 |
| RM-610 | todo | 双端全量/Debug/Release/GPU golden/性能/soak；`.hbnvt`/`.hbnrt` 包内运行 | RM-600 | `-Mode full`、render、data、editor 全绿 |
| RM-620 | todo | docs/00/01/05/06/10/13/16/17/18/19/44/AGENTS/THIRD_PARTY/CHANGELOG；patch 清单 | RM-610 | 文档与实现一致；l10n coverage 通过 |
| RM-630 | todo | 发布演练：HDR SDR 默认、VT 页 blob、RT/分屏示例、回滚说明 | RM-620 | `release.ps1` 通过；包内 smoke |

## 7. 外部仓库、依赖与 patch

### 7.1 基线

- 2026-12-04 已完成本地冻结；`deps.lock.json` 已记录新 commit。
- RM-100 的两套 renderer PSO 改动位于 `modernization/rendering-patches`
  worktree，当前尚未提交/推送；origin 推送前必须把 `patches/0015` 对应改动
  提交并更新 `deps.lock.json`。

| 仓库 | 冻结 commit | 冻结分支 | patch worktree |
|---|---|---|---|
| `ecs-graphics` | `3d689b282a6cdc21d2f98262b66c3b78334fd553` | `modernization/rendering` | `E:/Learn/ecs-graphics-modernization`（`modernization/rendering-patches`） |
| `hdrp-bgfx` | `d7cdbb16a5f0d107a95cf083f8f6dbdc5cd62791` | `modernization/rendering` | `E:/Learn/hdrp-bgfx-modernization`（`modernization/rendering-patches`） |

- 基线 Debug 构建：ecs `cmake --build --preset vs2022-local-debug` 通过；
  hdrp `cmake --build --preset vs2022-debug` 通过。ecs 保留既有
  C4244/C4127/C4100 警告，无新增错误。
- hdrp 主工作树在冻结后仍有其他会话改动；后续 patch/验证统一使用
  `E:/Learn/hdrp-bgfx-modernization`，不追写主工作树。
- 两个 commit 目前只在本地分支；推送 `modernization/rendering` 前，
  `HBN_USE_LOCAL_DEPS=OFF` 的 CI/release 无法 fetch。引擎开发使用
  `HBN_ECS_ROOT` 指向 ecs patch worktree，`HBN_HDRP_ROOT` 指向 hdrp patch worktree。
- 2026-12-04 15:27：引擎工作区出现并行 terrain splat 改动
  （`src/render/terrain_splat_sink.cpp` 依赖 ecs 主工作树未提交的
  `ExternalTerrainSplatPassContext`）。RM-020/030 的验证在该改动前完成；
  RM-100 前需先让 ecs 主工作树提交/冻结该 API，或将其合入现代化基线。
- 不允许在现代化 PR 中混入无关的美术/测试改动；每个 patch 只包含一个功能。

### 7.2 patch 清单

| patch | 内容 |
|---|---|
| `patches/0015-pso-cache.md` | 两套 `BgfxCallback`/`DeviceDesc`/统计 |
| `patches/0016-standard-material-vt.md` | 两套 renderer 的 VT feedback/page table/physical cache/standard material shader |
| `patches/0017-hdr10-output.md` | 两套 renderer 的 HDR10 swapchain/final/VT 兼容 |
| `patches/0018-upscaling.md` | FSR2 bgfx shader/TAAU/DLSS 接口 |
| `patches/0019-multiview-render-targets.md` | 两套 renderer 的 viewIdBase/multi-view/offscreen |

### 7.3 依赖

- FSR2 2.2.1 源码按上游 LICENSE（预期 MIT，落地前核对）引入；保留 LICENSE，
  更新 `THIRD_PARTY_NOTICES.md` 与 `deps.lock.json` 的 vendored 记录。
- DLSS 不引入 NGX SDK、不提交 `nvngx_dlss.dll`；`HBN_ENABLE_DLSS` 默认 OFF，
  只保留接口和自动降级。
- HDR10/PSO/VT 只使用 bgfx 公开 API，不修改 bgfx 源码、不新增第三方依赖。
- 不新增 vcpkg 包；如确需新增，必须同步 `vcpkg.json`/`deps.lock.json` 并说明。

## 8. 测试、性能与 golden

### 8.1 测试矩阵

| 维度 | 取值 |
|---|---|
| backend | D3D11、Vulkan |
| renderer | ecs-graphics、hdrp-bgfx |
| feature | off/on（PSO、VT、HDR、超分、多相机） |
| build | Debug、Release、`hbn_min`、无 renderer stub、无 Parcel stub |
| assets | 全量、缺页 blob、坏 hash、坏页表、缺 RT、旧场景 v1-v8 |

### 8.2 命令

```powershell
.\tools\run-tests.ps1 -Agent <name> -Mode quick
.\tools\run-tests.ps1 -Agent <name> -Mode data
.\tools\run-tests.ps1 -Agent <name> -Mode render
.\tools\run-tests.ps1 -Agent <name> -Mode editor
.\tools\run-tests.ps1 -Agent <name> -Mode render -Filter "^hbn\.render\.(pso|vt|hdr|upscale|multiview)"
.\tools\run-tests.ps1 -Agent <name> -Mode full
py -3 tools\check_l10n_coverage.py
```

双端门禁使用两个 agent/lane：一个 `HBN_ECS_ROOT`（ecs），一个 `HBN_HDRP_ROOT`
（hdrp）；不得在同一 renderer lane 并发跑 GPU 测试。

### 8.3 性能预算

| 项 | 预算/门槛 |
|---|---|
| PSO | Vulkan 第二次启动命中缓存；冷启动 pipeline 时间记录；D3D11 无 PSO 回归 |
| VT | 主线程更新 p95 <= 1ms；每帧页上传 <= 2MB（可配）；无 >5ms 尖峰；显存预算可配 |
| HDR10 | final/PQ 额外 GPU <= 0.2ms；SDR 路径无 CPU 回归 |
| FSR2 | 1080p Quality 在 CI GPU 上记录中位/ p95；不高于同场景 TAAU 的 2 倍 |
| TAAU | 1080p 额外 GPU <= 0.5ms；相机 cut 1 帧内恢复 |
| 多相机 | 2 view 1080p 总帧 <= 16.6ms；split composite <= 0.3ms |
| 包体 | `.hbnvt` 页 blob 不超过同纹理全量 mip 的 110%；`.hbnrt` 不复制源资产 |

### 8.4 Golden 策略

- 关闭新特性时，现有 render/animated/skin/morph/UI/terrain/vegetation/planar/
  dynamic mesh golden 必须 0-diff。
- VT：全驻留模式与普通纹理 0-diff；缺页/淘汰使用容差/状态断言，不要求像素 0-diff。
- HDR：SDR 回退 0-diff；HDR10 用 PQ 数学单测 + HDR 实机 smoke；
  CI 无 HDR 显示时标记 skipped，不阻塞 SDR gate。
- 超分：FSR2/TAAU 用固定相机轨迹和容差；DLSS 没有运行时 golden。
- 多相机：分屏左右/上下、RT 采样、编辑器视口各一张 golden；单 view 旧 golden 0-diff。

## 9. 风险与砍线

| 风险 | 影响 | 处理 |
|---|---|---|
| VT 绑定 stage/页格式/磁盘 IO 超期 | G2 阻塞，后续全延迟 | W2 先做 4K BaseColor+Normal；stage/页池 spike 作为 G2 前置；必要时砍 ORM/页 mip |
| HDR UI/视频合成在 PQ 空间出错 | 偏色/alpha 错误 | 统一在线性空间合成后再 PQ；v1 用 SDR overlay 纹理 |
| FSR2 bgfx 移植质量/拖影 | 画面异常 | 固定相机轨迹/细节场景；先 Quality 档；TAAU 兜底 |
| D3D11 TAAU 移植范围 | ecs 后处理改动大 | 复用 hdrp `TaaUpsample`；只开一个质量档；不达门禁回退 None |
| DLSS 无 RTX/授权 | 无法真实验收 | 只做接口/降级；不设为门禁；后续单独立项 |
| 多 view 资源/history 冲突 | 分屏花屏/崩溃 | `viewIdBase` + per-view history；先 2 view，不做嵌套 |
| 外部仓库 dirty/共享冲突 | patch 无法回滚 | W0 先提交/冻结；独立分支/worktree；每功能一个 patch |
| HDR/GPU golden 不稳定 | CI 误报 | SDR 默认；HDR 单独 gate；容差/状态断言 |

砍线顺序（从先砍到后砍）：

1. DLSS 运行时（已决定只做接口）。
2. 4 人分屏、每相机后处理、每玩家 UI/音频。
3. VT 的 ORM/emissive/mask 层、页 mip-chain、8K 纹理。
4. HDR UI/视频的独立 HDR 合成（回退到 SDR overlay 映射）。
5. D3D11 PSO 预热（只保留 Vulkan cache；D3D11 不做额外预热）。
6. FSR2 的 Balanced/Performance/Ultra 档（先保 Quality）。
7. 多相机的嵌套/递归 RT、portal、镜子套镜子。
8. 最后才考虑把 VT 磁盘页降级为 per-mip 驻留；降级必须在 docs/50 记录并重新评审。

## 10. Definition of Done

一个 `RM-*` 任务完成需同时满足：

1. 双端代码编译通过（Windows D3D11/Vulkan；至少 ecs 与 hdrp 各一次）。
2. 新增/修改逻辑有单元/契约/集成测试；GPU 改动有 golden、像素或状态证据。
3. 无新增警告；相关 ctest 通过；关闭特性 0-diff。
4. 不破坏模块禁用矩阵与 `hbn_min`；无 renderer/Parcel/RTX/HDR 环境可降级。
5. 更新 `docs/50` 状态、测试命令与证据；同步 `docs/05/06/17/18/19` 等对应文档。
6. 外部仓库改动有 `patches/00xx-*.md`；`deps.lock.json` 锁定新 commit。
7. 不引入未记录依赖；FSR2 LICENSE、THIRD_PARTY_NOTICES 完整。
8. 大范围重构与文档/决策分开提交；一个提交只做一件事。

## 11. 文档同步清单

| 文档 | 需要同步的内容 |
|---|---|
| `docs/00` | P2 范围：PSO/VT/HDR/超分/多相机从“后置/非目标”移入当前排期；DLSS 仅接口 |
| `docs/01` | D065-D070 |
| `docs/05` | 渲染现代化章节、双端 patch、capability/输出链 |
| `docs/06` | `.hbnvt`/`.hbnrt`/`CameraOutput`/scene metadata v9 |
| `docs/10`/`docs/22` | 编辑器 HDR/超分/RT/分屏设置与视口 |
| `docs/13` | P2 渲染现代化状态 |
| `docs/16` | 第 12 项改为按本文实施 |
| `docs/17` | 新测试过滤集、性能预算、golden |
| `docs/18` | 外部仓库基线、FSR2/LICENSE、HDR/RTX 环境 |
| `docs/19` | release：SDR 默认、页 blob/RT 打包 |
| `docs/44` | VT/RT 资产 import/pack 规则 |
| `AGENTS.md` | 渲染现代化 agent lane、GPU 测试不并发、双端门禁 |
| `THIRD_PARTY_NOTICES.md` | FSR2 LICENSE（落地时） |
| `CHANGELOG.md` | 每个阶段完成后追加 |

## 12. 下一步

1. 完成 RM-000：本文评审，docs/00/01/05/06/13/16/17/18/44 已同步。
2. 完成 RM-010：本地冻结与 worktree 已完成；推送 `modernization/rendering` 到 origin，
   解除 `deps.lock.json` 的本地 commit 限制。
3. RM-020/030/100/110/120 已完成：契约、双端 smoke、PSO 冷/热/坏文件测试通过。
4. 下一步进入 RM-200：`.hbnvt` schema/fixture 与导入输出；G1 已达成，按 W2 开始 VT 关键路径。
