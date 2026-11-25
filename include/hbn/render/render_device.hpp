#pragma once

#include <cstdint>
#include <memory>
#include <string>

namespace hbg::gfx {
class ResourceManager;
}

namespace hbg::render {
struct RenderScene;
class EcsDrawSource;
} // namespace hbg::render

namespace hbn::render {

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

struct RenderFrameStats {
    std::uint64_t frameIndex = 0;
    std::uint32_t passCount = 0;
    std::uint64_t opaqueInstances = 0;
    std::uint32_t ecsDrawCommands = 0;
    std::uint32_t ecsDrawRanges = 0;
    std::uint32_t ecsCompactedInstances = 0;
    std::uint32_t ecsGpuCompactionInstances = 0;
    std::uint32_t ecsTransparentItems = 0;
    std::uint32_t deformationDispatches = 0;
    bool gpuDeformation = false;
    bool ecsGpuCompaction = false;
    bool ecsDrawSource = false;
    bool deferred = false;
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
    bool requestScreenshot(const std::string& path, std::string* error = nullptr);
    bool render(const hbg::render::RenderScene& scene, std::uint16_t width, std::uint16_t height,
                float time, std::string* error = nullptr);

    hbg::gfx::ResourceManager* resources() noexcept;
    RenderBackend backend() const noexcept;
    const char* backendName() const noexcept;
    const RenderCapabilities& capabilities() const noexcept;
    RenderInitStage initializationStage() const noexcept;
    const RenderFrameStats& lastFrameStats() const noexcept;

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace hbn::render
