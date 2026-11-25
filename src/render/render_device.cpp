#include <hbn/render/render_device.hpp>

#if defined(HBN_HAS_HBG)
#include <bgfx/bgfx.h>
#include <gfx/device.h>
#include <gfx/resource_manager.h>
#include <render/passes/forward_renderer.h>
#include <render/scene/render_scene.h>
#endif

namespace hbn::render {
namespace {

bool fail(std::string* error, const char* message) {
    if (error != nullptr) {
        *error = message;
    }
    return false;
}

#if defined(HBN_HAS_HBG)

bgfx::RendererType::Enum toBgfxBackend(const RenderBackend backend) {
    switch (backend) {
    case RenderBackend::Direct3D11:
        return bgfx::RendererType::Direct3D11;
    case RenderBackend::Vulkan:
        return bgfx::RendererType::Vulkan;
    case RenderBackend::Auto:
    case RenderBackend::Unknown:
        break;
    }
    return bgfx::RendererType::Count;
}

RenderBackend fromBgfxBackend(const bgfx::RendererType::Enum backend) {
    switch (backend) {
    case bgfx::RendererType::Direct3D11:
        return RenderBackend::Direct3D11;
    case bgfx::RendererType::Vulkan:
        return RenderBackend::Vulkan;
    default:
        return RenderBackend::Unknown;
    }
}

ShaderProfile shaderProfileForBackend(const RenderBackend backend) {
    switch (backend) {
    case RenderBackend::Direct3D11:
        return ShaderProfile::Dxbc;
    case RenderBackend::Vulkan:
        return ShaderProfile::Spirv;
    case RenderBackend::Auto:
    case RenderBackend::Unknown:
        break;
    }
    return ShaderProfile::Unknown;
}

RenderCapabilities makeCapabilities(const bgfx::Caps& caps) {
    RenderCapabilities result;
    result.backend = fromBgfxBackend(caps.rendererType);
    result.profile = shaderProfileForBackend(result.backend);
    result.compute = (caps.supported & BGFX_CAPS_COMPUTE) != 0;
    result.storageBuffer = result.compute;
    result.indirectDraw = (caps.supported & BGFX_CAPS_DRAW_INDIRECT) != 0;
    result.indirectDrawCount = (caps.supported & BGFX_CAPS_DRAW_INDIRECT_COUNT) != 0;
    result.occlusionQueries = caps.limits.maxOcclusionQueries != 0;
    result.texture3D =
        (caps.formats[bgfx::TextureFormat::RGBA8] & BGFX_CAPS_FORMAT_TEXTURE_3D) != 0;
    result.readback = true;
    result.maxTextureSize = caps.limits.maxTextureSize;
    result.maxDrawCalls = caps.limits.maxDrawCalls;
    return result;
}

#endif

} // namespace

struct RenderDevice::Impl {
#if defined(HBN_HAS_HBG)
    hbg::gfx::Device device;
    hbg::render::ForwardRenderer renderer;
#endif
    RenderFrameStats stats;
    RenderCapabilities capabilities;
    std::string pendingScreenshot;
    RenderInitStage initStage = RenderInitStage::None;
    std::uint16_t width = 0;
    std::uint16_t height = 0;
    std::uint64_t frameIndex = 0;
    bool gpuDeformationEnabled = true;
    bool initialized = false;
};

RenderDevice::RenderDevice() : impl_(std::make_unique<Impl>()) {}

RenderDevice::~RenderDevice() { shutdown(); }

bool RenderDevice::initialize(const RenderDeviceConfig& config,
                              const hbg::render::RenderScene& scene, std::string* error) {
#if !defined(HBN_HAS_HBG)
    (void)config;
    (void)scene;
    impl_->initStage = RenderInitStage::Device;
    return fail(error, "hbg renderer is unavailable");
#else
    shutdown();

    impl_->initStage = RenderInitStage::Configuration;
    if (config.nativeWindow == nullptr) {
        return fail(error, "render device requires a native window handle");
    }
    if (config.width == 0 || config.height == 0) {
        return fail(error, "render device requires a non-zero size");
    }
    if (config.backend == RenderBackend::Unknown) {
        return fail(error, "render device backend is invalid");
    }

    hbg::gfx::DeviceDesc desc;
    desc.backend = toBgfxBackend(config.backend);
    desc.nativeWindow = config.nativeWindow;
    desc.width = config.width;
    desc.height = config.height;
    desc.vsync = config.vsync;
    desc.debug = config.debug;
    desc.profile = config.profile;

    impl_->initStage = RenderInitStage::Device;
    if (!impl_->device.init(desc)) {
        return fail(error, "render device initialization failed");
    }

    impl_->initStage = RenderInitStage::Renderer;
    if (!impl_->renderer.init(impl_->device.resources(), scene, config.width, config.height)) {
        impl_->renderer.setDrawSource(nullptr);
        impl_->renderer.shutdown(impl_->device.resources());
        impl_->device.shutdown();
        return fail(error, "forward renderer initialization failed");
    }

    impl_->width = config.width;
    impl_->height = config.height;
    impl_->frameIndex = 0;
    impl_->stats = {};
    impl_->capabilities = makeCapabilities(*impl_->device.caps());
    impl_->gpuDeformationEnabled = config.gpuDeformation;
    impl_->renderer.setSkinComputeEnabled(impl_->gpuDeformationEnabled &&
                                          impl_->capabilities.compute);
    impl_->pendingScreenshot.clear();
    impl_->initialized = true;
    impl_->initStage = RenderInitStage::None;
    if (error != nullptr) {
        error->clear();
    }
    return true;
#endif
}

void RenderDevice::shutdown() {
    if (impl_ == nullptr) {
        return;
    }
#if defined(HBN_HAS_HBG)
    if (impl_->device.isValid()) {
        impl_->renderer.setDrawSource(nullptr);
        impl_->renderer.shutdown(impl_->device.resources());
        impl_->device.shutdown();
    }
#endif
    impl_->stats = {};
    impl_->capabilities = {};
    impl_->pendingScreenshot.clear();
    impl_->width = 0;
    impl_->height = 0;
    impl_->frameIndex = 0;
    impl_->gpuDeformationEnabled = true;
    impl_->initialized = false;
    impl_->initStage = RenderInitStage::None;
}

bool RenderDevice::initialized() const noexcept { return impl_->initialized; }

bool RenderDevice::resize(const std::uint16_t width, const std::uint16_t height) {
    if (!impl_->initialized || width == 0 || height == 0) {
        return false;
    }
#if defined(HBN_HAS_HBG)
    impl_->device.resize(width, height);
    impl_->renderer.resize(width, height);
    impl_->width = width;
    impl_->height = height;
    return true;
#else
    (void)width;
    (void)height;
    return false;
#endif
}

void RenderDevice::setDrawSource(const hbg::render::EcsDrawSource* source) noexcept {
#if defined(HBN_HAS_HBG)
    if (impl_->initialized) {
        impl_->renderer.setDrawSource(source);
    }
#else
    (void)source;
#endif
}

void RenderDevice::setShadowsEnabled(const bool enabled) noexcept {
#if defined(HBN_HAS_HBG)
    if (impl_->initialized) {
        impl_->renderer.setShadowsEnabled(enabled);
    }
#else
    (void)enabled;
#endif
}

void RenderDevice::setGpuDeformationEnabled(const bool enabled) noexcept {
#if defined(HBN_HAS_HBG)
    impl_->gpuDeformationEnabled = enabled;
    if (impl_->initialized) {
        impl_->renderer.setSkinComputeEnabled(enabled && impl_->capabilities.compute);
    }
#else
    (void)enabled;
#endif
}

bool RenderDevice::requestScreenshot(const std::string& path, std::string* error) {
#if !defined(HBN_HAS_HBG)
    (void)path;
    return fail(error, "render device is not initialized");
#else
    if (!impl_->initialized || !impl_->renderer.valid()) {
        return fail(error, "render device is not initialized");
    }
    if (path.empty()) {
        return fail(error, "screenshot path is empty");
    }
    impl_->pendingScreenshot = path;
    if (error != nullptr) {
        error->clear();
    }
    return true;
#endif
}

bool RenderDevice::render(const hbg::render::RenderScene& scene, const std::uint16_t width,
                          const std::uint16_t height, const float time, std::string* error) {
#if !defined(HBN_HAS_HBG)
    (void)scene;
    (void)width;
    (void)height;
    (void)time;
    return fail(error, "render device is not initialized");
#else
    if (!impl_->initialized || !impl_->renderer.valid()) {
        return fail(error, "render device is not initialized");
    }
    if (width == 0 || height == 0) {
        return fail(error, "render frame requires a non-zero size");
    }
    if (width != impl_->width || height != impl_->height) {
        impl_->device.resize(width, height);
        impl_->renderer.resize(width, height);
        impl_->width = width;
        impl_->height = height;
    }

    impl_->renderer.render(scene, width, height, time);
    if (!impl_->pendingScreenshot.empty()) {
        bgfx::requestScreenShot(BGFX_INVALID_HANDLE, impl_->pendingScreenshot.c_str());
        impl_->pendingScreenshot.clear();
    }
    bgfx::frame();
    impl_->device.resources().endFrame();
    ++impl_->frameIndex;

    const hbg::render::ForwardRenderer::FrameDiagnostics diagnostics =
        impl_->renderer.frameDiagnostics();
    impl_->stats.frameIndex = impl_->frameIndex;
    impl_->stats.passCount = diagnostics.passCount;
    impl_->stats.opaqueInstances = diagnostics.opaqueInstances;
    impl_->stats.ecsDrawCommands = diagnostics.ecsDrawCommands;
    impl_->stats.ecsDrawRanges = diagnostics.ecsDrawRanges;
    impl_->stats.ecsCompactedInstances = diagnostics.ecsCompactedInstances;
    impl_->stats.ecsGpuCompaction = diagnostics.ecsGpuCompaction;
    impl_->stats.ecsGpuCompactionInstances = diagnostics.ecsGpuCompactionInstances;
    impl_->stats.ecsTransparentItems = diagnostics.ecsTransparentItems;
    impl_->stats.deformationDispatches = diagnostics.skinComputeDispatches;
    impl_->stats.gpuDeformation = diagnostics.skinComputeActive;
    impl_->stats.ecsDrawSource = diagnostics.ecsDrawSource;
    impl_->stats.deferred = diagnostics.deferred;
    if (error != nullptr) {
        error->clear();
    }
    return true;
#endif
}

hbg::gfx::ResourceManager* RenderDevice::resources() noexcept {
#if defined(HBN_HAS_HBG)
    return impl_->device.isValid() ? &impl_->device.resources() : nullptr;
#else
    return nullptr;
#endif
}

RenderBackend RenderDevice::backend() const noexcept {
#if defined(HBN_HAS_HBG)
    const bgfx::Caps* caps = impl_->device.caps();
    return caps != nullptr ? fromBgfxBackend(caps->rendererType) : RenderBackend::Unknown;
#else
    return RenderBackend::Unknown;
#endif
}

const char* RenderDevice::backendName() const noexcept {
#if defined(HBN_HAS_HBG)
    const bgfx::Caps* caps = impl_->device.caps();
    if (caps == nullptr) {
        return "unavailable";
    }
    const char* name = bgfx::getRendererName(caps->rendererType);
    return name != nullptr ? name : "unknown";
#else
    return "unavailable";
#endif
}

const RenderCapabilities& RenderDevice::capabilities() const noexcept {
    return impl_->capabilities;
}

RenderInitStage RenderDevice::initializationStage() const noexcept { return impl_->initStage; }

const RenderFrameStats& RenderDevice::lastFrameStats() const noexcept { return impl_->stats; }

} // namespace hbn::render
