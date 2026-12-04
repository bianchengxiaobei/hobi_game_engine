#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <string_view>

#include <hbn/core/math.hpp>
#include <hbn/render/dynamic_mesh_sink.hpp>

namespace hbg::gfx {
class ResourceManager;
}

namespace hbg::render {
struct RenderScene;
class EcsDrawSource;
class ForwardRenderer;
} // namespace hbg::render

namespace hbg::shader {
class ShaderLibrary;
}

namespace hbn::render {

class UiRenderer;
class DebugDraw;

enum class RenderBackend : std::uint8_t {
    Auto,
    Direct3D11,
    Vulkan,
    Unknown,
};

enum class RenderInitStage : std::uint8_t {
    None,
    Configuration,
    Device,
    Renderer,
};

enum class ShaderProfile : std::uint8_t {
    Unknown,
    Dxbc,
    Spirv,
    Metal,
};

enum class HdrOutputMode : std::uint8_t { Sdr = 0, Hdr10 = 1 };
enum class UpscalerKind : std::uint8_t { None = 0, Fsr2 = 1, TaaU = 2, Dlss = 3 };
enum class UpscalerQuality : std::uint8_t {
    Quality = 0,
    Balanced,
    Performance,
    UltraPerformance,
};

constexpr std::uint32_t upscalerBit(const UpscalerKind kind) noexcept {
    return kind == UpscalerKind::None ? 0u : (1u << static_cast<std::uint32_t>(kind));
}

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
    bool hdr10 = false;
    bool psoCache = false;
    bool virtualTexture = false;
    bool multiView = false;
    std::uint32_t upscalers = 0;
};

struct RenderDeviceConfig {
    void* nativeWindow = nullptr;
    std::uint16_t width = 1280;
    std::uint16_t height = 720;
    RenderBackend backend = RenderBackend::Auto;
    bool vsync = true;
    bool debug = false;
    bool profile = true;
    bool gpuDeformation = true;
    std::string psoCacheDirectory;
    bool psoCacheEnabled = true;
    bool psoWarmupEnabled = true;
    std::string psoCacheVersion = "1";
    HdrOutputSettings hdr{};
};

struct RenderViewDesc {
    std::uint32_t cameraIndex = 0;
    std::uint64_t target = 0;
    Vec4 viewport{0.0f, 0.0f, 1.0f, 1.0f};
    bool clear = true;
    UpscalerSettings upscaler{};
};

struct RenderPickResult {
    bool ready = false;
    std::uint32_t slot = 0xffffffffu;
    std::uint64_t sequence = 0;
};

struct GpuCaptureStatus {
    bool available = false;
    bool capturing = false;
    std::uint32_t captureCount = 0;
    std::string lastError;
};

struct RenderFrameStats {
    std::uint64_t frameIndex = 0;
    double cpuSubmitMs = 0.0;
    double gpuFrameMs = 0.0;
    double waitRenderMs = 0.0;
    std::uint32_t drawCalls = 0;
    std::uint32_t computeCalls = 0;
    std::uint16_t textureCount = 0;
    std::uint16_t frameBufferCount = 0;
    std::uint16_t programCount = 0;
    std::uint16_t viewCount = 0;
    std::uint64_t textureMemoryBytes = 0;
    std::uint64_t renderTargetMemoryBytes = 0;
    std::uint32_t debugLineCount = 0;
    std::uint32_t debugDrawCalls = 0;
    std::uint32_t passCount = 0;
    std::uint64_t opaqueInstances = 0;
    std::uint32_t ecsDrawCommands = 0;
    std::uint32_t ecsDrawRanges = 0;
    std::uint32_t ecsCompactedInstances = 0;
    std::uint32_t ecsGpuCompactionInstances = 0;
    std::uint32_t ecsTransparentItems = 0;
    std::uint32_t deformationDispatches = 0;
    std::uint32_t videoUploads = 0;
    std::uint32_t videoFullscreen = 0;
    std::uint32_t videoSurfaces = 0;
    bool gpuDeformation = false;
    bool ecsGpuCompaction = false;
    bool ecsDrawSource = false;
    bool deferred = false;
    std::uint32_t renderViews = 0;
    std::uint32_t virtualTextureRequests = 0;
    std::uint32_t virtualTextureUploads = 0;
    std::uint32_t virtualTextureEvictions = 0;
    bool hdrActive = false;
    UpscalerKind upscaler = UpscalerKind::None;
};

enum class VideoOverlayFormat : std::uint8_t { I420, NV12 };
enum class VideoOverlayAspect : std::uint8_t { Fit, Cover, Stretch };
enum class VideoOverlayColorSpace : std::uint8_t { BT601, BT709 };
enum class VideoOverlayColorRange : std::uint8_t { Limited, Full };

struct VideoOverlayFrame {
    std::uint64_t sourceId = 0;
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    VideoOverlayFormat format = VideoOverlayFormat::I420;
    std::array<const std::uint8_t*, 3> planes{};
    std::array<std::uint32_t, 3> strides{};
    VideoOverlayAspect aspect = VideoOverlayAspect::Fit;
    VideoOverlayColorSpace colorSpace = VideoOverlayColorSpace::BT601;
    VideoOverlayColorRange colorRange = VideoOverlayColorRange::Limited;
    float contentAspect = 16.0f / 9.0f;
};

enum class VideoRenderStage : std::uint8_t { Surface, Fullscreen };

// One visible video quad. Surface instances are submitted by the external video
// pass before scene post-processing; fullscreen instances are submitted after it.
struct VideoRenderInstance {
    std::uint64_t sourceId = 0;
    VideoRenderStage stage = VideoRenderStage::Surface;
    Mat4 world = Mat4::identity();
    Vec2 surfaceSize{1.0f, 0.5625f};
    VideoOverlayAspect aspect = VideoOverlayAspect::Fit;
    std::int32_t sortingLayer = 0;
    std::int32_t sortingOrder = 0;
    std::int32_t rendererPriority = 0;
    bool doubleSided = false;
};

class RenderDevice {
  public:
    RenderDevice();
    ~RenderDevice();

    RenderDevice(const RenderDevice&) = delete;
    RenderDevice& operator=(const RenderDevice&) = delete;
    RenderDevice(RenderDevice&&) = delete;
    RenderDevice& operator=(RenderDevice&&) = delete;

    bool initialize(const RenderDeviceConfig& config, const hbg::render::RenderScene& scene,
                    std::string* error = nullptr);
    void shutdown();

    bool initialized() const noexcept;
    bool resize(std::uint16_t width, std::uint16_t height);

    void setDrawSource(const hbg::render::EcsDrawSource* source) noexcept;
    // Main thread only. The pointer is read during render() and must remain valid
    // until it is replaced or cleared.
    void setDebugDraw(const DebugDraw* debugDraw) noexcept;
    void setDebugDrawEnabled(bool enabled) noexcept;
    bool debugDrawEnabled() const noexcept;
    void setShadowsEnabled(bool enabled) noexcept;
    void setGpuDeformationEnabled(bool enabled) noexcept;
    // Accepts a DebugDisplayMode name (for example "depth" or "albedo") or an
    // index in [0, debug display mode count). Invalid values leave the current
    // view unchanged.
    bool setDebugView(std::string_view view, std::string* error = nullptr);
    std::string debugView() const;
    // Gates engine GPU markers for DebugDraw/UI/Present; renderer pass markers
    // follow the backend's debug-annotation build setting.
    void setGpuMarkersEnabled(bool enabled) noexcept;
    bool gpuMarkersEnabled() const noexcept;
    // RenderDoc capture. requestGpuCapture() starts and ends one capture around
    // the next render(); begin/endGpuCapture() keep a multi-frame capture open.
    bool gpuCaptureAvailable() const noexcept;
    const GpuCaptureStatus& gpuCaptureStatus() const noexcept;
    bool requestGpuCapture(std::string* error = nullptr);
    bool beginGpuCapture(std::string* error = nullptr);
    bool endGpuCapture(std::string* error = nullptr);
    void setOverlayCallback(std::function<void(std::uint16_t, std::uint16_t)> callback);
    void setDebugOverlayCallback(std::function<void(std::uint16_t, std::uint16_t)> callback);
    // Legacy fullscreen helper: uploads the frame and installs one fullscreen
    // instance. For surface/multiple sources use updateVideoSource() plus
    // setVideoRenderInstances().
    bool updateVideoOverlay(const VideoOverlayFrame& frame, std::string* error = nullptr);
    // Uploads one source frame. `VideoOverlayFrame::sourceId` selects the texture
    // set; the same source can feed multiple surface/fullscreen instances.
    bool updateVideoSource(const VideoOverlayFrame& frame, std::string* error = nullptr);
    // Replaces the visible instances for the current engine frame. The source
    // frames must have been uploaded with updateVideoSource first.
    void setVideoRenderInstances(std::span<const VideoRenderInstance> instances) noexcept;
    void clearVideoOverlay() noexcept;
    UiRenderer& uiRenderer() noexcept;
    hbg::shader::ShaderLibrary* shaderLibrary() noexcept;
    bool requestScreenshot(const std::string& path, std::string* error = nullptr);
    void requestPick(float normalizedX, float normalizedY, std::uint32_t objectLimit = 0xffffffffu);
    RenderPickResult pickResult() const;
    bool render(const hbg::render::RenderScene& scene, std::uint16_t width, std::uint16_t height,
                float time, std::string* error = nullptr);
    bool renderViews(const hbg::render::RenderScene& scene, std::span<const RenderViewDesc> views,
                     std::uint16_t width, std::uint16_t height, float time,
                     std::string* error = nullptr);

    // Optional offscreen target for editor viewports. While enabled, the scene is
    // rendered at the target size and `render()` still uses window width/height for
    // overlays. The texture id is an opaque ImGui-facing token; the handle packs
    // the backend resource identity and is only valid while the target exists.
    bool setViewportRenderTarget(std::uint16_t width, std::uint16_t height);
    void clearViewportRenderTarget();
    bool viewportRenderTargetEnabled() const noexcept;
    bool viewportRenderTargetSupported() const noexcept;
    std::uint64_t viewportTextureId() const noexcept;
    std::uint64_t viewportTextureHandle() const noexcept;

    hbg::gfx::ResourceManager* resources() noexcept;
    hbg::render::ForwardRenderer* forwardRenderer() noexcept;
    // Main thread only. The device owns the sink until shutdown().
    DynamicMeshSink* dynamicMeshSink() noexcept;
    RenderBackend backend() const noexcept;
    const char* backendName() const noexcept;
    const RenderCapabilities& capabilities() const noexcept;
    const PsoCacheStats& psoCacheStats() const noexcept;
    bool clearPsoCache(std::string* error = nullptr);
    bool setPsoCacheEnabled(bool enabled, std::string* error = nullptr);
    bool setHdrOutput(const HdrOutputSettings& settings, std::string* error = nullptr);
    const HdrOutputSettings& hdrOutput() const noexcept;
    bool hdrOutputActive() const noexcept;
    bool setUpscaler(const UpscalerSettings& settings, std::string* error = nullptr);
    const UpscalerSettings& upscaler() const noexcept;
    RenderInitStage initializationStage() const noexcept;
    const RenderFrameStats& lastFrameStats() const noexcept;

  private:
    friend class UiRenderer;
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace hbn::render
