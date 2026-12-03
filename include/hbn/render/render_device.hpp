#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <span>
#include <string>

#include <hbn/core/math.hpp>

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

struct RenderDeviceConfig {
    void* nativeWindow = nullptr;
    std::uint16_t width = 1280;
    std::uint16_t height = 720;
    RenderBackend backend = RenderBackend::Auto;
    bool vsync = true;
    bool debug = false;
    bool profile = true;
    bool gpuDeformation = true;
};

struct RenderPickResult {
    bool ready = false;
    std::uint32_t slot = 0xffffffffu;
    std::uint64_t sequence = 0;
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
    void setShadowsEnabled(bool enabled) noexcept;
    void setGpuDeformationEnabled(bool enabled) noexcept;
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
    RenderBackend backend() const noexcept;
    const char* backendName() const noexcept;
    const RenderCapabilities& capabilities() const noexcept;
    RenderInitStage initializationStage() const noexcept;
    const RenderFrameStats& lastFrameStats() const noexcept;

  private:
    friend class UiRenderer;
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace hbn::render
