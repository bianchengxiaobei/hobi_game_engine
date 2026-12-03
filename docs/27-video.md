# 27 视频播放（规划）

状态：V0 骨架、V1 VP9 解码、V2 Opus/PCM/A-V、V3a fullscreen GPU YUV、
V3b surface/fullscreen video pass、V4a WebVTT/SRT 字幕与 UI overlay、
V4b `HBN.VideoTrack` Timeline 驱动、V5a Scene/Prefab 往返、V5b 编辑器 Inspector、V5c C# Video API、V5d raw 打包、V5e game/editor 状态接线已落地（2026-12-02）。
`HBN_ENABLE_VIDEO` 默认 `OFF`；打开后链接 FFmpeg 并构建解码与契约测试。

V0 落地（2026-12-01）：

- 新增 `include/hbn/scene/video_components.hpp`、`include/hbn/video/video.hpp`、
  `src/video/video.cpp`、`src/video/CMakeLists.txt`、`tests/unit/video/`。
- `VideoSystem::caps()` 全部能力为 false；空 World 合法 dt 为 no-op。
- `hbn_video` 按 `HBN_ENABLE_VIDEO` 开关构建；打开时 `hbn_full` 链接它并定义
  `HBN_HAS_VIDEO=1`。
- `hbn.contract.video_matrix` 在 ON/OFF 两种配置下检查 `modules.json` 与 target。

V1 落地（2026-12-01）：

- `VideoDecoder`/`VideoClipProbe`/`VideoFrame`/`VideoDecodeStatus`：本地文件与
  `RawAssetReader` 自定义 AVIO，只接受 WebM/Matroska + VP9，音频流若非 Opus
  直接报错；输出 owned I420/NV12 平面帧与 PTS。
- `VideoSystem`：每个 `VideoPlayer` 一个解码线程、4 帧有界队列、generation
  丢弃旧帧、seek/restart/loop/EOF；主线程推进时钟并通过 `playerStatus()` /
  `playerFrame()` 暴露状态与当前帧。
- FFmpeg 9.0.2#1 已加入 vcpkg manifest；`HBN_ENABLE_VIDEO=ON` 配置需完成安装，
  `HBN_FFMPEG_ROOT` 可指向本地预编译包做离线验证。`VideoSystem::caps().decode=true`、
  `audio=true`；GPU 构建下 `gpuYuv=true`、`fullscreen=true`，V3b 起 `surface=true`。
- 测试：10 个 `hbn.video.*`；fixture 为 FFmpeg FATE 的
  `vp90-2-02-size-64x64.webm`、`vp90-2-2pass-akiyo.webm` 与本地生成的
  `vp8_not_allowed.webm`。

V2 落地（2026-12-02）：

- `VideoDecoder` 新增 `VideoAudioFrame` 与带音频输出的 `decodeNext` 重载：
  Opus 解码后经 `swresample` 统一为 48kHz 立体声 float32 interleaved，
  PTS 与视频同时间轴；seek 时清空音频队列并重置 resampler。
- `VideoSystem` 新增 `setAudioService()`，主线程创建/复用 `AudioService` PCM
  voice、推送 PCM、暂停/恢复/seek/loop/EOF 时同步 voice；有音频时以音频时钟
  为主、无数据时回退系统时钟。
- `AudioService` 新增 `playPcmStream`、`pushPcm`、`setPcmStreamPaused`、
  `setPcmStreamTime`、`pcmStreamTime`；`AudioStreamKind::Pcm`；无设备时保留
  逻辑 voice 与时钟；`AudioDeviceConfig::openDevice` 可强制 headless。
- `VideoPlayer` 新增 `paused`/`muteEmbeddedAudio`；`VideoPlayerStatus` 新增
  `audioAvailable`/`audioActive`/`audioTime`；`VideoCaps::audio=true`。
- 测试：V2 为 12 个 `hbn.video.*`（含 VP9+Opus probe、音频帧、异步 A/V、暂停/seek、
  EOF）与 15 个 `hbn.audio.*`；新增 fixture `vp9_opus.webm`（本地生成）。V3a 增加
  render-device 生命周期测试，共 13 个。
- `hbn_video` 私有依赖 `hbn_audio`；`hbn_audio` 经 timeline 依赖触发的最小
  renderer-stub 构建补齐了 fallback `Vec2/Vec3` 标量乘法。

V3a 落地（2026-12-02，fullscreen）：

- `hbn_render` 新增 fullscreen video overlay：`RenderDevice::updateVideoOverlay()` /
  `clearVideoOverlay()`，直接创建 `R8`/`RG8` 平面纹理并通过 bgfx 提交
  `src/render/shaders/video_yuv.*`；支持 I420/NV12、BT.601/BT.709、
  limited/full range 与 Fit/Cover/Stretch，统计 `RenderFrameStats::videoUploads`。
- `VideoSystem::setRenderDevice()` 在 `VideoSystem::update()` 中上传最新 fullscreen
  帧；GPU 构建下 `VideoCaps::gpuYuv/fullscreen=true`。
- shader 由 `tools/compile-video-shaders.py` 生成 DXBC/SPIR-V 嵌入头
  `src/render/video_shaders.hpp`；Vulkan/D3D11 在同一个 overlay 路径下复用。
- V3a 只走 `RenderDevice` 的全屏 overlay，未修改外部 renderer；surface 在 V3b
  通过 `patches/0004-video-pass-ecs.md` / `patches/0005-video-pass-hdrp.md` 接入。
- 验证：`build/render-smoke` 的 ecs-graphics/Release 配置可编译 `hbn_render`、
  `hbn_video` 与 `hbn_video_tests`；13 个视频测试通过。尚无 GPU golden。

V3b 落地（2026-12-02，surface）：

- `RenderDevice` 新增多 source 上传与 `VideoRenderInstance`：每个 source 独立
  YUV 纹理集，instance 携带 `sourceId`、surface/fullscreen stage、world、
  `surfaceSize`、排序字段和 `doubleSided`。
- `VideoSystem` 用 `LocalToWorld`（ECS）或 `WorldTransform`（HDRP）取实体世界矩阵，
  surface 单位 quad 按 `surfaceSize` 缩放；每帧只上传新帧，fullscreen/surface
  可共享同一 source。
- `src/render/video_overlay.*` 增加 `u_videoMvp` surface shader，surface pass
  开启 depth test、不写深度、透明混合、可选背面剔除；排序按
  `sortingLayer/sortingOrder/rendererPriority` 后按相机距离。
- ecs-graphics/hdrp-bgfx 各增加独立 `External Video Surface` pass：
  ecs 在 `addExternalVfxPass()` 之后、Hi-Z/后处理之前；HDRP 在 scene pass 之后、
  volumetric fog/后处理之前。两个 pass 共用 `ExternalVideoPassContext` 字段。
- `RenderFrameStats::videoSurfaces` 为实际提交的 surface draw 数；
  `videoFullscreen` 为实际 fullscreen draw 数。
- 验证：`hbn.render.video_surface_smoke` / `hbn.render.video_surface_vulkan`
  在 ecs-graphics 与 hdrp-bgfx 均通过（surface `videoSurfaces=1`，legacy
  fullscreen `videoFullscreen=1`）；`hbn.video.*` 20/20。ecs surface golden
  `tests/golden/hbn_video_surface.png` 与 hdrp golden
  `tests/golden/hbn_video_surface_hdrp.png` 在 D3D11/Vulkan 通过；
  fullscreen golden `tests/golden/hbn_video_fullscreen.png` /
  `hbn_video_fullscreen_hdrp.png` 也在双后端、双 API 通过。

上位文档：`docs/01` D008/D038、`docs/16` 第 2 项、`docs/03`、`docs/05`、`docs/08`。

2026-12-01 用户决策：

- V1 直接做 **双后端 GPU YUV**，不先用 CPU RGBA 回退作为主路径。
- V1 范围：**全屏 + 场景内 + 音频 + 字幕 + Timeline 视频轨**。
- FFmpeg 使用 **vcpkg 默认动态库**；引擎运行时只允许 VP9/Opus/WebM，
  H.264/AAC 输入直接报错；发布前法务复核默认二进制包含的多余 codec。
- 场景/Prefab 沿用 VFX 的 scene metadata 方案，不新增 Parcel Video 资产类型。

## 1. 现状与复用点

当前 `hbn_video` 为 V5e fullscreen/surface GPU YUV、音频、字幕、Timeline 视频轨、编辑器 Inspector、C# API、raw 打包与 game/editor 接线：

- `CMakeLists.txt` 有 `HBN_ENABLE_VIDEO=OFF`；`src/CMakeLists.txt` 只在开关打开时
  `add_subdirectory(video)`；`hbn_full` 在 target 存在时链接并定义
  `HBN_HAS_VIDEO=1`。
- `include/hbn/video/video.hpp`、`src/video/video.cpp`、`src/video/video_decoder.cpp`
  与组件/契约测试已存在；V1 已接通 FFmpeg、AVIO、probe、owned 帧、解码线程、
  seek/restart/loop/EOF；V2 已接通 Opus/PCM/A-V 同步；V3a 已接通 fullscreen
  GPU YUV overlay；V3b 已接通 ecs-graphics/hdrp-bgfx 的 surface pass；
  V4a 已接通 WebVTT/SRT 解析、`VideoPlayerStatus` 字幕与 `hbn_ui` overlay；
  V4b 已接通 `HBN.VideoTrack` 事件与 `VideoPlayer` 组件驱动。
- `docs/16` 第 2 项仍是规划来源；`docs/01` D008/D038 已定 FFmpeg + VP9/Opus。

可直接复用：

- `AssetService::openRaw` / `RawAssetReader`（`include/hbn/asset/asset.hpp`）：
  提供包内 raw range 读取与 size，用作 FFmpeg 自定义 AVIO。
- `AudioService` 的 PCM/3-buffer streaming（`include/hbn/audio/audio.hpp`）：
  V2 已新增 PCM push 接口与无设备逻辑时钟。
- Timeline 的 `HBN.CameraTrack` 事件模式（`include/hbn/timeline/timeline.hpp`）：
  增加 `HBN.VideoTrack` 与 `TimelineVideoEvent`。
- VFX 的 scene metadata 往返（`include/hbn/scene/scene_loader.hpp`）：
  增加 `SceneVideoPlayerRecord`，不改 Parcel 组件表。
- 引擎已有嵌入式 shader 生成方式（`tools/compile-ui-filter-shaders.py` +
  `src/render/ui_filter_shaders.hpp`）：视频 YUV shader 同样编译为 dxbc/spirv
  后嵌入，不依赖渲染器 shader pack 清单。

当前缺口：

- 两个渲染器都没有视频/YUV pass；ecs-graphics 只有 `ExternalVfxPassCallback`，
  hdrp-bgfx 没有通用外部 pass。
- sprite/UI 只接受 RGBA 纹理，不能直接承载 YUV 平面。
- AudioService 没有“推送已解码 PCM”的公开接口，也没有流式 voice 时间查询。
- Parcel 没有 Video 资产类型；`.webm` 只作为 `RawFileAsset`。

## 2. 目标与非目标

目标：

- 解码 VP9 视频 + Opus 音频的 WebM，支持包内 raw range 流式读取。
- 全屏播放与场景内视频面片两种形态；全屏覆盖黑边按 Fit/Cover/Stretch。
- 音频为主时钟，Timeline 播放时以 Timeline 时间为准；支持暂停、恢复、seek、loop。
- WebVTT 字幕（SRT 作为可选扩展），UI 叠加显示。
- Timeline `HBN.VideoTrack` 驱动 `VideoPlayer`。
- D3D11/Vulkan、ecs-graphics/hdrp-bgfx 双后端出图；有 golden 与 smoke。
- `HBN_ENABLE_VIDEO=OFF` 时引擎照常构建，`hbn_min` 不受影响。

非目标（v1 不做）：

- H.264/AAC/MP4；需要单独授权评估后再加。
- 硬件解码（D3D11VA/VideoToolbox）；先软解，接口保留能力位。
- 视频编码、剪辑、滤镜、转码、直播流。
- 世界空间 UI 视频纹理、视频编辑器时间线可视化。
- macOS/Linux 运行时验证；先 Windows，其他平台只保证编译路径。
- 超分、HDR、Alpha 视频、10-bit 4:4:4。

## 3. 模块边界与 entt

`hbn_video` 是静态模块，不是 DLL 插件；插件仍只能用 POD 与 HostApi。

依赖：

```cmake
find_package(FFMPEG QUIET)  # 找不到时允许用 HBN_FFMPEG_ROOT 的预编译包
hbn_module_add(hbn_video
    MODULE_NAME video
    SOURCES
        "${CMAKE_CURRENT_SOURCE_DIR}/video.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/video_decoder.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/video_subtitle.cpp"
    PUBLIC_INCLUDE "${PROJECT_SOURCE_DIR}/include"
    DEPS hbn_core hbn_world hbn_asset hbn_scene hbn_timeline
    PRIVATE_DEPS hbn_audio hbn_render hbn_ffmpeg)
# V4a 已补 subtitle 源文件；V4b 已在 hbn_timeline 接入 VideoTrack。
```

`src/CMakeLists.txt` 只在 `HBN_ENABLE_VIDEO` 时 `add_subdirectory(video)`；
`CMakeLists.txt` 在 `TARGET hbn_video` 时链接进 `hbn_full`，并定义
`HBN_HAS_VIDEO=1`。缺 FFmpeg 或关闭视频时引擎构建不受影响。

entt 使用边界：

- `VideoPlayer` 是 `hbn::World` 的普通组件，放在
  `include/hbn/scene/video_components.hpp`（与 `vfx_components.hpp` 同层），
  由 `hbn_scene` 拥有，避免 `hbn_scene` 反向依赖 `hbn_video`。
- `VideoSystem` 只在主线程 `Update`/`PostTransform`/`Render` 阶段遍历
  `registry.view<VideoPlayer>()`；不创建/销毁实体，结构变更只走
  `CommandBuffer`。
- `VideoService`/`VideoRuntime` 放 `registry.ctx()`；运行时状态按
  `PersistentId` 索引，不写进可序列化组件。
- worker 解码线程只拿到 `std::shared_ptr<VideoFrameQueue>` 与
  `VideoDecodeJob`（路径/句柄/POD 参数），不出现 `entt`、`World`、`bgfx`。
- 组件与公共头不暴露 FFmpeg 类型；FFmpeg context 只在 `src/video` 私有实现。
- 编辑器 PIE 的编辑 World 与 play World 各自持有独立 `VideoService`，
  不跨 World 共享解码器/纹理。

## 4. 组件与运行时状态

V0 组件已落在 `include/hbn/scene/video_components.hpp`：

```cpp
namespace hbn {

enum class VideoRenderMode : std::uint8_t { Fullscreen, Surface };
enum class VideoAspectMode : std::uint8_t { Fit, Cover, Stretch };

struct VideoPlayer {
    asset::AssetGuid clip{};
    std::string assetPath;
    bool playOnAwake = true;
    bool paused = false;
    bool loop = false;
    bool muted = false;
    bool muteEmbeddedAudio = false;
    float volume = 1.0f;
    float playbackSpeed = 1.0f;

    VideoRenderMode renderMode = VideoRenderMode::Surface;
    VideoAspectMode aspectMode = VideoAspectMode::Fit;
    Vec2 surfaceSize{1.0f, 0.5625f};
    bool doubleSided = false;
    bool receiveScenePostProcess = true;

    std::string subtitlePath;
    bool subtitlesEnabled = true;

    std::int32_t sortingLayer = 0;
    std::int32_t sortingOrder = 0;
    std::int32_t rendererPriority = 0;

    bool restartRequested = false;
    bool seekRequested = false;
    double seekTime = 0.0;
};

}
```

运行时状态不进组件，放 `VideoService`：

```cpp
struct VideoPlayerState {
    PersistentId entity{};
    std::uint32_t decoderId = 0;
    VideoDecodeState decode{};
    double time = 0.0;
    double duration = 0.0;
    bool playing = false;
    bool paused = false;
    bool ready = false;
    bool finished = false;
    bool audioAvailable = false;
    AudioVoiceId audioVoice = 0;
    std::uint64_t frameSerial = 0;
    std::uint32_t droppedFrames = 0;
    VideoGpuSurface gpu{};
};
```

V1/V2 已提供只读查询：`VideoPlayerStatus`、`playerStatus(PersistentId)`、
`playerFrame(PersistentId)`；状态含 `paused`、`audioAvailable`、`audioActive`、
`audioTime`。V2 运行时不把 `AudioVoiceId` 暴露到公共头。

## 5. 线程、时钟与生命周期

线程：

- 每个活动 `VideoPlayer` 一个解码线程（v1 上限 4 个；超过时返回错误）。
- 解码线程负责 demux/decode/音频 PCM 转换；视频帧写入 4 帧环形缓冲，
  音频 PCM 写入有界 PCM 队列。
- 主线程 `VideoSystem` 每帧：
  1. 消费 Timeline 视频事件与组件请求；
  2. 推进/校正时钟；
  3. 取最新可显示帧；
  4. 主线程把 PCM 推入 `AudioService`；
  5. 更新字幕 cue；
  6. 上传 YUV 纹理并提交 surface/fullscreen 实例。
- 销毁/移除组件：主线程发停止请求，置 `stopped`，join 解码线程；
  worker 不访问 registry。`VideoService::reset()` 在 World 销毁前调用。

时钟：

- 独立播放：有音轨时音频时钟为主，视频按 PTS 选帧；无音轨时用系统时钟。
- Timeline 播放：Timeline 时间为唯一主时钟；视频 seek/丢帧跟随，
  内嵌音轨按 Timeline 时间校正，避免与 Timeline Audio 轨重复播放。
- A/V 漂移超过阈值（建议 50ms）时跳帧/等待；seek 后清空队列并递增
  `generation` 丢弃旧帧。
- `playbackSpeed` 同时作用于视频时钟与音频重采样/播放速率；Timeline 的
  Control/Speed 事件优先。
- V2 实现：视频时间取 `max(上一帧时间 + dt * speed, pcmStreamTime)`，音频
  时钟领先时跟音频、音频数据耗尽时回退系统时钟；暂停时同时暂停 PCM voice。

## 6. 解码与 AVIO

- 只接受 WebM/Matroska 容器，视频 codec `AV_CODEC_ID_VP9`，音频
  `AV_CODEC_ID_OPUS`；其他 codec 返回明确错误，不静默回退。
- `VideoClipProbe` 读取：宽高、像素格式、帧率、时长、音频采样率/声道、
  是否有 alpha、色彩空间/range。
- 包内路径：`AssetService::openRaw` 得到 `RawAssetReader`，构造
  `AVIOContext` 的 read/seek 回调；offset 越界/短读返回 `AVERROR_EOF`。
  非 archive raw 可能整段物化，需在日志/统计中记录峰值。
- 本地文件：允许直接打开路径，便于工具与测试。
- 解码到 `VideoFrame`：I420/NV12/YV12 平面 + stride + PTS；不做 CPU
  YUV→RGBA 主路径。保留 `VideoFrameCpu` 仅用于单元测试/降级诊断。
- V2 同一 demux 解码 Opus，`decodeNext(frame, audio)` 重载返回
  `VideoAudioFrame`（48kHz/2ch float interleaved）；旧二参重载保留兼容。
- 帧队列有界；生产者等待、消费者取最新帧并丢弃过期帧；统计
  `droppedFrames`、`queueDepth`、`decodeMs`、`uploadMs`。

## 7. 音频

V2 已落地 `AudioService` PCM 流接口（队列加锁；OpenAL 调用仍在主线程
`update()`）：

```cpp
struct AudioPcmStreamDesc {
    std::uint32_t sampleRate = 48000;
    std::uint16_t channels = 2;
    AudioBus bus = AudioBus::Music;
    Vec3 position{};
    bool spatial = false;
    float volume = 1.0f;
    bool loop = false;
};

AudioVoiceId playPcmStream(const AudioPcmStreamDesc& desc, std::string* error = nullptr);
bool pushPcm(AudioVoiceId voice, std::span<const float> interleaved, std::string* error = nullptr);
bool setPcmStreamPaused(AudioVoiceId voice, bool paused);
bool setPcmStreamTime(AudioVoiceId voice, double seconds);
double pcmStreamTime(AudioVoiceId voice) const noexcept;
```

- FFmpeg Opus 解码后经 `swresample` 统一为 48kHz 立体声 float32
  interleaved；视频 PTS 与音频时间轴一致。
- 全屏视频默认 `Music`/非空间；场景内视频默认 `Sfx`/空间，V2 取实体
  `LocalTransform.position`，层级世界变换在 V3 接入。
- 无音频设备时保留逻辑 voice 与时钟，便于 headless 测试；
  `AudioDeviceConfig::openDevice=false` 可强制该模式。
- 视频内嵌音轨与 Timeline Audio 轨同时存在时，`VideoPlayer` 提供
  `muteEmbeddedAudio` 避免双声；V2 默认 false（独立播放启用内嵌音轨）。

## 8. 渲染（双后端 GPU YUV）

### 8.1 决策与补丁

按 D038，视频 pass 是 D002 渲染器冻结的有界例外：

- 只允许修改 video pass、YUV shader、纹理/YUV 资源接线与外部回调；
  不扩散到其他渲染功能。
- ecs-graphics 补丁记录到 `patches/0004-video-pass-ecs.md`；
  hdrp-bgfx 补丁记录到 `patches/0005-video-pass-hdrp.md`。
- 两套后端共用 `src/render/video_overlay.*` 的 YUV 纹理/program/quad 与
  `VideoRenderInstance`；`RenderDevice` 负责回调注册和 source 生命周期。

### 8.2 外部 pass 与插入点

两个 `ForwardRenderer` 增加 `setExternalVideoPassCallback`，上下文至少包含：

```cpp
struct ExternalVideoPassContext {
    hbg::gfx::Encoder& encoder;
    uint16_t viewId;
    hbg::gfx::FrameBufferHandle frameBuffer;
    hbg::gfx::TextureHandle color;
    hbg::gfx::TextureHandle depth;
    Mat4 viewProjection;
    Vec3 cameraPosition;
    Vec2 screenSize;
};
```

插入点：

- **Surface**：透明/不透明场景之后、后处理之前，使视频面片接受场景后处理；
  depth test 开启，默认不写深度，不投射/接收阴影。
- **Fullscreen**：后处理/tonemap 之后、UI 之前；UI 字幕与普通 UI 覆盖其上。
- ECS 在 `addExternalVfxPass()` 之后、Hi-Z/postprocess 之前；HDRP 在
  `recordForwardFrame()/recordDeferredFrame()` 之后、fog/postprocess 之前。
  具体顺序以 `patches/0004`/`0005` 为准；VFX/透明/后处理既有语义不变。

### 8.3 YUV 纹理与 shader

- 支持 I420/NV12（YV12 待补）；Y 平面 `R8`，UV 平面 `RG8`（I420）或交错
  `RG8`（NV12）；纹理创建/更新走 bgfx `createTexture2D`/`updateTexture2D`。
- 每个 `sourceId` 独立纹理集；每帧只上传新帧，同一帧不重复上传；尺寸/格式
  变化时重建。
- shader：`src/render/shaders/video_yuv.*.vs.sc` / `.fs.sc`，由
  `tools/compile-video-shaders.py` 生成 dxbc/spirv 嵌入头
  `src/render/video_shaders.hpp`；fullscreen 用 clip-space vertex，surface 用
  `u_videoMvp` + `u_surfaceSize`；fragment 共用 YUV 矩阵（BT.601/709）与
  limited/full range uniform。
- 全屏：V3a 已由 `RenderDevice` 的 YUV overlay 实现，按 Fit/Cover/Stretch
  计算 UV/黑边；不写深度，使用 view 4094（renderer backbuffer presentation 之后），
  在 UI view 4095 之前提交。
- Surface（V3b）：单位 quad 按 `LocalToWorld` 变换，`surfaceSize` 缩放；
  透明混合；可选双面；按 sorting 字段与相机距离排序。pass 在场景
  transparent 之后，尚未合并进 transparent draw-list。
- 统计：`videoSurfaces`/`videoFullscreen`（实际 draw）、`videoUploads`；
  `videoUploadMs`/`videoDecodeMs` 待补。

### 8.4 能力与降级

- 当前只保留 GPU YUV 正式路径；没有 video pass 时 surface 计数为 0，
  尚未实现 CPU YUV→RGBA 回退。
- 若设备不支持所需纹理格式或 shader 初始化失败，`RenderDevice` 记录
  `video overlay unavailable` 并禁用 video pass；`VideoCaps` 仍按编译能力报告，
  运行时应结合 `lastFrameStats()` 判断实际提交。
- 缺失 FFmpeg/解码器：`VideoPlayer` 保持 stopped，`VideoSystem` 返回明确
  错误，不使系统崩溃。

## 9. 字幕

- 已实现 `include/hbn/video/subtitle.hpp` 的 `VideoSubtitleTrack`：
  WebVTT（`WEBVTT` 头、UTF-8 BOM、CRLF、NOTE/STYLE/REGION 跳过、
  `HH:MM:SS.mmm --> ...` + cue settings）与 SRT（`HH:MM:SS,mmm`、序号块）。
  支持 cue 标识行、多行文本、重叠 cue、`activeText(time)`；cue HTML 标签
  会被剥离，常用实体（`&amp;`/`&lt;`/`&gt;`/`&nbsp;`）解码。
- 加载：`VideoPlayer.subtitlePath` 为空时尝试视频同名 `.vtt`；显式路径/路径
  变化时重载。解析失败不使视频播放失败，错误写入
  `VideoPlayerStatus.subtitleError`。
- `VideoSystem` 每帧按当前时间计算 active cue，写入
  `VideoPlayerStatus.subtitleActive/subtitleText`；`subtitlesEnabled=false` 时清空。
- UI：`include/hbn/ui/video_subtitle_overlay.hpp` 的
  `VideoSubtitleOverlay` 使用内嵌 RmlUi 文档，底部居中、白字 + 半透明背景，
  左右各 10%、底部 8% 安全区；`setText()` 非空自动显示、空串隐藏。
  调用方每帧把 `VideoSystem::playerStatus(id).subtitleText` 传给 overlay；
  不把字幕逻辑耦合进 `hbn_video`，`hbn_ui` 关闭时调用方可直接查询 cue。
- 字体走现有 RmlUi fallback；中文/多语言不做额外排版保证，v1 以现有字体链为准。

## 10. Timeline 视频轨

V4b 已实现：

```cpp
inline constexpr std::string_view kTimelineVideoTrackType = "HBN.VideoTrack";

struct TimelineVideoEvent {
    enum class Action : std::uint8_t {
        Start, SetTime, Pause, Resume, Stop, Speed, Volume, Loop, Mute
    };
    Action action = Action::Stop;
    PersistentId player{};
    PersistentId target{};
    std::string clip;
    double time = 0.0;
    double duration = 0.0;
    float value = 0.0f;
    bool loop = false;
    bool missing = false;
};
```

- `TimelineService` 已增加 `videoEvents()` 与 `stats().videoEvents`；事件同时
  enqueue 到 `World::events()`。
- 已注册 `VideoTrackStubFactory`，避免 TimelineCpp 对自定义轨告警。
- clip 参数：`clip`/`path`（WebM 路径）、`loop`、`speed`、`volume`、
  `mute`；绑定槽 target 为带 `VideoPlayer` 的实体。
- `VideoCaps::timeline` 为 true；`applyVideoTracks()` 以 Timeline 时间为主时钟，直接写 `VideoPlayer`：
  Start 设置 assetPath/loop/volume/speed 并 seek 到 clip 本地时间；每帧
  `SetTime` 检测漂移后补 seek；Pause/Resume/Stop 映射 paused；Speed/Volume/
  Loop/Mute 变更即时同步。字幕由 `VideoSystem` 按视频时间继续查询。
- 不修改 TimelineCpp 的公开 ABI；字段沿用 `params`/`clip` 通用格式。

## 11. 资产与打包

- 视频资产：Parcel `RawFileAsset`，扩展名 `.webm`；可选 sidecar
  `<name>.videoclip.json`（loop/volume/subtitle/bus/renderMode 默认值）。
- 字幕：`.vtt`（可选 `.srt`）作为 raw 资产；路径可由组件显式指定，
  默认尝试视频同名 `.vtt`。
- 不新增 Parcel Video 资产类型；打包器把 `.webm`/`.vtt` 作为 raw 文件纳入
  bundle，运行时经 `AssetService::openRaw` 读取。
- FFmpeg：`vcpkg.json` 声明 `ffmpeg` 9.0.2#1；开发/离线验证也可用
  `HBN_FFMPEG_ROOT` 指向预编译动态库。部署 `avcodec/avformat/avutil/`
  `swresample/swscale` DLL；`THIRD_PARTY_NOTICES.md` 与 `docs/18` 已记录。
- 许可：D008 + 运行时白名单只允许 VP9/Opus/WebM。本地已验证
  `build/ffmpeg-lgpl`（vcpkg FFmpeg 9.0.2 源码，LGPL、无 GPL/nonfree）可编译，
  并通过 `hbn.video.*`、game/editor smoke 与 release rehearsal；旧的
  `E:/GameVideoPlay/third_party/ffmpeg` 是 GPL 构建，禁止用于发布。
  `tools/verify-ffmpeg-license.ps1` 已接入 `tools/release.ps1`，会拒绝
  GPL/nonfree 的 `HBN_FFMPEG_ROOT`。vcpkg 默认二进制仍含 H.264/AAC 解码器，
  发布前需法务确认专利/LGPL；若要求彻底移除，切换 vcpkg overlay
  （`--disable-everything` 后只开 VP9/Opus/WebM）。

## 12. 场景、Prefab、编辑器与 C#

- V5a 已实现 `SceneVideoPlayerRecord { PersistentId entity; VideoPlayer player; }`，
  HBNS metadata 升级到 v4；v1/v2/v3 继续可读，旧场景字节不变。
- `SceneWriter` 收集 `VideoPlayer`（清除 restart/seek 瞬态字段）；
  `SceneLoader` 的 eager/deferred instantiate 与 applyMetadata 写回组件；
  `Prefab` 的 create/copy/count/encode/decode/instance overrides 覆盖
  `VideoPlayer`。新增 scene+prefab 往返测试。
- V5b 编辑器 Inspector 已实现：`EditorVideoPlayerSettings` / `readVideoPlayer` /
  `applyVideoPlayer` 覆盖 clip、assetPath、subtitlePath、播放/暂停/循环/静音、
  volume/speed、render/aspect/surfaceSize、双面/后处理、字幕与 sorting；
  Add/Remove `VideoPlayer`、Inspector 面板、asset/subtitle path 选择、
  scene document 组件摘要与 clip GUID 校验已接通。
- 资产浏览器已扫描 `.webm`/`.vtt`（大小写不敏感，分别标记为
  `VideoAsset`/`SubtitleAsset`）；Inspector 的 “Use selected” 按钮写入相对路径。
- C# `Video` API 已实现 `Add/Remove/Has/TryGet/Set` 与
  `Play/Pause/Stop/Restart/Seek`，经 `HbnVideoPlayerV1`（结构版本 1）桥接；
  Host ABI 升到 v7；`TryGetStatus`/`Time`/`Duration` 通过
  `ScriptVideoStatusCallback` 读取运行时状态（time/duration/playing/paused/ended）。
- V5d 打包已验证：cooked `RawFileAsset` 使用独立 collector +
  `AddressRule::Address`（每个 raw bundle 只含一个 asset），生成
  `video/intro.webm`/`video/intro.vtt` 地址；`AssetService::openRaw` 可逐字节读回。
- V5e 运行时接线：`VideoSystem::setAssetService` 用 `AssetService` 打开打包
  `.webm`/`.vtt`（视频走 `openAsset`，字幕走 `openRaw` + `VideoSubtitleTrack::parse`）；
  game 在音频/资产/渲染初始化后创建 `VideoSystem`，以 `Update` priority 20
  更新，并把 `ScriptVideoStatusCallback` 映射到 `playerStatus`；editor PIE
  为每个 play World 创建独立 `VideoSystem`，逐帧更新并在停止 PIE 时重置。
- 待办：法务签署 H.264/AAC 专利/LGPL 条款（LGPL FFmpeg 构建与发布 guard 已完成）。
- 编辑器预览：优先复用运行时 `VideoSystem` + 视口 camera basis；全屏预览
  需要独立 viewport 时按现有 `RenderDevice` 视口接口处理。

## 13. 文件与目标（计划）

```text
include/hbn/scene/video_components.hpp
include/hbn/scene/video_c_api.hpp
include/hbn/video/video.hpp
include/hbn/video/subtitle.hpp
include/hbn/ui/video_subtitle_overlay.hpp
include/hbn/timeline/timeline.hpp
include/hbn/scene/scene_loader.hpp
include/hbn/editor/editor_inspector.hpp
include/hbn/editor/editor_asset_browser.hpp
src/editor/editor_inspector.cpp
src/editor/editor_asset_browser.cpp
src/editor/editor_scene_document.cpp
editor/main.cpp
game/main.cpp
src/scene/scene_format.cpp
src/scene/scene_format.hpp
src/scene/scene_writer.cpp
src/scene/scene_loader.cpp
src/scene/prefab.cpp
src/video/CMakeLists.txt
src/video/video.cpp
src/video/video_decoder.cpp
src/video/video_audio.cpp
src/video/video_subtitle.cpp
src/ui/video_subtitle_overlay.cpp
src/video/video_render.cpp
src/video/video_gpu_backend.hpp
src/video/video_gpu_backend.cpp
src/timeline/timeline.cpp
src/render/video_overlay.cpp
src/render/video_overlay.hpp
src/render/video_shaders.hpp
src/render/shaders/video_yuv.vs.sc
src/render/shaders/video_yuv.fs.sc
src/render/shaders/video_yuv_surface.vs.sc
src/render/shaders/video_yuv_varying.def.sc
tests/unit/video/CMakeLists.txt
tests/unit/video/test_video.cpp
tests/unit/timeline/test_timeline.cpp
tests/unit/scene/test_scene.cpp
tests/unit/editor/test_editor.cpp
tests/unit/script/test_script.cpp
tests/unit/asset/test_asset.cpp
managed/Hobi.Scripting/Video.cs
src/script_csharp/script_host.hpp
src/platform/backends/dotnet_win32/script_host_win32.cpp
tests/integration/video_surface_smoke.cpp
tests/fixtures/video/vp90-2-02-size-64x64.webm
tests/fixtures/video/vp90-2-2pass-akiyo.webm
tests/fixtures/video/vp8_not_allowed.webm
tests/fixtures/video/vp9_opus.webm
tests/fixtures/video/SOURCE.md
tests/fixtures/video/tiny_vp9_opus.vtt
tests/golden/hbn_video_fullscreen.png
tests/golden/hbn_video_fullscreen_hdrp.png
tests/golden/hbn_video_surface.png
tests/golden/hbn_video_surface_hdrp.png
patches/0004-video-pass-ecs.md
patches/0005-video-pass-hdrp.md
```

CMake/工具改动：`CMakeLists.txt`、`src/CMakeLists.txt`、`tests/CMakeLists.txt`、
`tools/run-tests.ps1`、`tools/compile-video-shaders.py`、`vcpkg.json`、
`THIRD_PARTY_NOTICES.md`。

V0-V5e 已创建：`include/hbn/scene/video_components.hpp`、`include/hbn/video/video.hpp`、
`src/video/video.cpp`、`src/video/video_decoder.cpp`、`src/video/video_subtitle.cpp`、
`include/hbn/video/subtitle.hpp`、`include/hbn/ui/video_subtitle_overlay.hpp`、
`src/ui/video_subtitle_overlay.cpp`、`src/video/CMakeLists.txt`、
`src/render/video_overlay.cpp`、`src/render/video_overlay.hpp`、
`src/render/shaders/video_yuv.*`、`src/render/video_shaders.hpp`、
`tools/compile-video-shaders.py`、`tests/unit/video/`、`tests/fixtures/video/`、
`tests/integration/video_surface_smoke.cpp`、`cmake/VerifyVideoMatrix.cmake`；
`hbn_video` 私有链接 `hbn_audio`/`hbn_render`。surface pass 同时修改
`ecs-graphics` 与 `hdrp-bgfx`，记录在 `patches/0004`/`0005`；其余工具后续加入。

## 14. 测试

单元（`hbn.video.*`，doctest，无 GPU）：

- 组件默认值、metadata 往返、Prefab 复制、Timeline 事件映射。
- WebVTT/SRT 解析（BOM、毫秒、跨行、空 cue、坏时间戳）。
- AVIO 读/seek 边界、短读、EOF、generation 丢弃旧帧。
- codec allowlist 拒绝 H.264/AAC/非 WebM；错误信息可诊断。
- 时钟：音频主时钟、无音轨回退、pause/seek/loop、漂移阈值。
- 音频 PCM 队列：容量、暂停、停止、无设备逻辑时钟。

V1 已覆盖：组件默认值、caps、dt 校验、VP9 probe/首帧/EOF/seek、坏文件、
非 VP9 codec、异步解码/当前帧/restart/loop、不可读路径。
V2 新增：VP9+Opus probe、Opus 48k 立体声帧、A/V 异步播放、暂停/恢复、
seek 后音频重启、音频设备关闭时的逻辑时钟、PCM 队列容量/暂停/重置。
V3a 新增：GPU 构建 caps、`RenderDevice::updateVideoOverlay` 生命周期与
`VideoSystem::setRenderDevice`；D3D11/Vulkan shader 编译由构建/工具检查。
V4a 新增：WebVTT（BOM/CRLF/NOTE/重叠 cue/cue settings/HTML 标签）与 SRT
解析、坏时间戳/缺失文件、`VideoSystem` active subtitle/禁用开关，以及
`hbn_ui` overlay 显示/隐藏；`hbn.video.*` 共 20 个，UI 覆盖 1 个。
V4b 新增：Timeline `HBN.VideoTrack` JSON、Start/SetTime/Pause/Stop 事件、
绑定 `VideoPlayer` 的 asset/seek/speed/volume/loop/mute 同步；`hbn.timeline.*`
共 14 个。
V5a 新增：HBNS metadata v4 `VideoPlayer` 记录，eager/deferred instantiate、
Prefab create/encode/decode/override 往返；`hbn.scene.*` 共 38 个。
V5b 新增：editor inspector `VideoPlayer` 读写/校验、Add/Remove 与 scene document
摘要/校验；`hbn.editor.*` 共 96 个（含 smoke）。
V5c 新增：C# `Video` Add/Remove/Has/TryGet/Set 与 Play/Pause/Stop/Restart/Seek、
`HbnVideoPlayerV1` ABI 桥；`hbn.script.*` 34 个单测通过（2 个进程级 smoke
需 game 可执行文件）。
V5d 新增：packaged raw `.webm`/`.vtt` 地址与 range 读取测试。
V5e 新增：packaged VP9 WebM 经 `VideoSystem::setAssetService` 异步播放、
duration/ready 与打包 VTT 字幕文本校验；game/editor 的状态回调接线；新增 10 次 VideoSystem 生命周期重启、30 分钟模拟播放 soak（`HBN_VIDEO_SOAK=1`）与用户 WebM 解码测试（`HBN_VIDEO_PLAY_FILE`）。
`hbn.asset` 18 个单测 + `hbn.scene` 38 个，共 56 个。

集成/GPU：

- `hbn.render.video_surface_smoke`：合成 I420 帧经 `RenderDevice` 上传，
  surface instance 在世界空间绘制；D3D11/Vulkan、ecs-graphics/hdrp-bgfx
  校验 surface `videoSurfaces=1` 与 legacy fullscreen `videoFullscreen=1`。
- 包内 raw range、缺失 FFmpeg/损坏 WebM、30 分钟 soak 仍待补。

本地测试模式：

```powershell
.\tools\run-tests.ps1 -Mode video
.\tools\run-tests.ps1 -Mode video -Filter "video decodes"
```

`-Mode video` 构建 `hbn_video_tests` 并跑 `^hbn\.video\.`（需要配置
`HBN_ENABLE_VIDEO=ON` 的 `build/win-debug|win-release`）。
`hbn.render.video_surface_smoke` / `hbn.render.video_surface_vulkan` 在
`-Mode render` 中构建并运行（需要 GPU；设备不可用返回 77）；校验
surface draw/upload 计数，并逐字节比较 surface/fullscreen golden；
ECS 用 `hbn_video_surface.png` / `hbn_video_fullscreen.png`，HDRP 用
`hbn_video_surface_hdrp.png` / `hbn_video_fullscreen_hdrp.png`。
`auto` 将 `src/video`、`include/hbn/video`、`include/hbn/scene/video_components.hpp`、
`tests/unit/video`、`tests/fixtures/video`、视频 shader/工具改动
识别为 `video`；涉及 `src/render` 或外部 renderer 时回退 `full`/`render`。

### 用自有 MP4 验证

运行时只接受 WebM/Matroska + VP9/Opus，MP4/H.264/AAC 会明确报错。用本机
GPL 开发版 FFmpeg 转码（仅供测试，不随游戏发布）：

```powershell
$ffmpeg = "E:\GameVideoPlay\third_party\ffmpeg\bin\ffmpeg.exe"
& $ffmpeg -i .\input.mp4 `
  -vf "scale=trunc(iw/2)*2:trunc(ih/2)*2:out_color_matrix=bt709,format=yuv420p" `
  -c:v libvpx-vp9 -b:v 0 -crf 32 -row-mt 1 `
  -c:a libopus -b:a 128k -ar 48000 -ac 2 `
  -color_range tv -colorspace bt709 -color_primaries bt709 -color_trc bt709 `
  .\clip.webm
```

无音轨时把音频参数换成 `-an`。若画面偏黄，优先确认 `VideoPlayer` 的
`render mode` 为 `0`（fullscreen），并保留上面的 BT.709 色彩标签；
`Surface` 模式会进入场景光照/后处理链。然后 probe 并用环境变量跑真实文件：

```powershell
& "E:\GameVideoPlay\third_party\ffmpeg\bin\ffprobe.exe" -v error `
  -select_streams v:0 -show_entries stream=codec_name,pix_fmt,width,height `
  -of default=nw=1 .\clip.webm
$env:HBN_VIDEO_PLAY_FILE = (Resolve-Path .\clip.webm).Path
.\build\render-smoke\tests\unit\video\Release\hbn_video_tests.exe `
  --test-case="video system plays a user-provided webm file"
```

该用例会打开文件、等待首帧、检查 duration 并连续解码 120 帧；失败时看
`only VP9 is allowed` / `only Opus is allowed`，说明转码参数不对。

## 15. 里程碑与体量

| 阶段 | 内容 | 估计 |
|---|---|---|
| V0（已完成） | 模块骨架、组件、空实现、CMake/契约测试、docs | 1 天 |
| V1（已完成） | FFmpeg 解码、AVIO、probe、帧队列、seek/loop/EOF | 4-6 天 |
| V2（已完成） | AudioService PCM 流、Opus、A/V 同步、暂停/seek | 3-4 天 |
| V3a（已完成） | fullscreen GPU YUV overlay、shader、资源上传 | 2-3 天 |
| V3b（已完成） | surface 外部 video pass、双后端 smoke/golden | 4-7 天 |
| V4（已完成） | WebVTT/SRT、UI overlay、Timeline 视频轨 | 4-6 天 |
| V5（完成，法务待签） | 场景/Prefab、编辑器 Inspector、C#/Time-Duration、raw 打包、game/editor 状态接线、LGPL FFmpeg 与 release smoke 已完成；H.264/AAC 法务确认待办 | 3-5 天 |

合计约 4-6 周（含 buffer）。V1 选择双后端 GPU YUV，V3 是主要风险项；
如需压缩，先保留全屏 + 音频 + 字幕 + Timeline，把 surface/editor/C# 放到后续。

## 16. 风险与待决

| 风险 | 影响 | 缓解 |
|---|---|---|
| D002 渲染器冻结 | 双后端 pass 需要 fork 修改 | D038 限定范围；两份 patch；两后端 golden |
| FFmpeg 默认二进制含 H.264/AAC | 与 D008/专利冲突 | 运行时 allowlist 拒绝；发布前法务复核；必要时切 overlay |
| 本地 `HBN_FFMPEG_ROOT` 为 GPL | 发布污染 | `verify-ffmpeg-license.ps1` 阻断 release；CMake configure 警告 |
| FFmpeg LGPL 动态分发 | 发布合规 | DLL 可替换、NOTICE、源码获取说明 |
| 软解 CPU | 1080p/4K 掉帧 | worker 解码、丢帧、预算统计；硬件解码后置 |
| YUV 纹理上传带宽 | 高分辨率卡顿 | 只传新帧、限制活动数、必要时降分辨率 |
| A/V 时钟漂移 | 口型不同步 | 音频主时钟/Timeline 主时钟；50ms 阈值校正 |
| 双后端 pass 顺序差异 | 画面/后处理不一致 | patch 记录插入点；surface 在 post 前、fullscreen 在 post 后 |
| 编辑器多 World | 解码器/纹理串 World | 每 World 独立 VideoService；PIE 重建 |
| 线程退出/实体销毁 | 悬挂回调/崩溃 | 主线程 stop + join；worker 不碰 entt |
| 包内 raw 非 archive | 大视频整段物化 | 记录统计；打包建议 archive；后续流式优化 |

待决（默认值见括号）：

- SRT 是否进入 v1（默认 WebVTT 必做，SRT 可选）。
- 硬件解码是否单列（默认后置）。
- 同时播放视频上限（默认 4；超过拒绝并告警）。
- 编辑器 Inspector/C# API 是否与 V5 同批（默认同批，可砍）。
- 视频内嵌音轨与 Timeline Audio 轨冲突策略（默认视频内嵌音轨默认静音，
  由 Timeline Audio 轨负责；独立播放时启用内嵌音轨）。

## 17. 验收

1. `HBN_ENABLE_VIDEO=OFF` 构建不受影响；`HBN_ENABLE_VIDEO=ON` 在 Windows
   Debug/Release 编译通过，`hbn_min` 不链接视频库。
2. 解码 VP9+Opus WebM：probe、首帧、seek、loop、EOF、损坏文件错误路径通过。
3. 全屏与场景内各出图；D3D11/Vulkan、ecs-graphics/hdrp-bgfx 均有 golden 或
   smoke 证据。
4. 音频与视频同步误差 <= 50ms；暂停/恢复/seek 后不累积漂移。
5. WebVTT 字幕按时间显示；Timeline `HBN.VideoTrack` 能驱动播放/暂停/seek/loop。
6. 场景/Prefab 往返保留 `VideoPlayer`；编辑器 Inspector 可编辑。
7. 30 分钟模拟播放 soak（`HBN_VIDEO_SOAK=1`）与 10 次 VideoSystem 生命周期
   已通过；真实墙钟 30 分钟与带视频的 PIE 10 次线程/纹理/voice/句柄泄漏检查仍待补。
8. 文档更新：`docs/01` D038、`docs/03`、`docs/05`、`docs/07`、`docs/08`、
   `docs/13`、`docs/15`、`docs/16`、`docs/17`、`docs/18`、`docs/27`、
   `THIRD_PARTY_NOTICES.md`。
