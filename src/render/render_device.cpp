#include <hbn/core/frame_profiler.hpp>
#include <hbn/core/profile.hpp>
#include <hbn/platform/process_memory.hpp>
#include <hbn/render/render_device.hpp>

#include <hbn/render/ui_renderer.hpp>

#include "render_device_impl.hpp"

#include <tracy/Tracy.hpp>

#include <algorithm>
#include <cctype>
#include <charconv>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <limits>
#include <string>
#include <utility>

#if defined(HBN_HAS_HBG) || defined(HBN_HAS_HDRP)
#include <bgfx/bgfx.h>
#include <gfx/device.h>
#include <gfx/resource_manager.h>
#include <render/debug/debug_display.h>
#include <render/passes/forward_renderer.h>
#include <render/scene/render_scene.h>
#endif

#if !defined(HBN_RENDER_HAS_PSO_CACHE)
#if defined(HBN_HAS_HBG) || defined(HBN_HAS_HDRP)
#if defined(__has_include)
#if __has_include("gfx/pso_cache.h")
#define HBN_RENDER_HAS_PSO_CACHE 1
#endif
#endif
#endif
#ifndef HBN_RENDER_HAS_PSO_CACHE
#define HBN_RENDER_HAS_PSO_CACHE 0
#endif
#endif

namespace hbn::render {
namespace {

bool fail(std::string* error, const char* message) {
    if (error != nullptr) {
        *error = message;
    }
    return false;
}

bool fail(std::string* error, std::string message) {
    if (error != nullptr) {
        *error = std::move(message);
    }
    return false;
}

bool validHdrSettings(const HdrOutputSettings& settings) {
    if (settings.mode != HdrOutputMode::Sdr && settings.mode != HdrOutputMode::Hdr10) {
        return false;
    }
    if (!std::isfinite(settings.paperWhiteNits) || settings.paperWhiteNits <= 0.0f ||
        !std::isfinite(settings.maxLuminanceNits) ||
        settings.maxLuminanceNits < settings.paperWhiteNits) {
        return false;
    }
    return true;
}

bool validUpscalerSettings(const UpscalerSettings& settings) {
    const auto kind = static_cast<std::uint32_t>(settings.kind);
    if (kind > static_cast<std::uint32_t>(UpscalerKind::Dlss)) {
        return false;
    }
    const auto quality = static_cast<std::uint32_t>(settings.quality);
    if (quality > static_cast<std::uint32_t>(UpscalerQuality::UltraPerformance)) {
        return false;
    }
    return std::isfinite(settings.sharpness) && settings.sharpness >= 0.0f &&
           settings.sharpness <= 1.0f;
}

bool isFullViewport(const Vec4& viewport) {
    return viewport.x == 0.0f && viewport.y == 0.0f && viewport.z == 1.0f && viewport.w == 1.0f;
}

std::string normalizeDebugViewName(std::string_view value) {
    std::string normalized;
    normalized.reserve(value.size());
    for (const char character : value) {
        const unsigned char byte = static_cast<unsigned char>(character);
        if (std::isalnum(byte) != 0) {
            normalized.push_back(static_cast<char>(std::tolower(byte)));
        }
    }
    return normalized;
}

std::string debugViewAliasTarget(const std::string& value) {
    if (value == "none") {
        return "off";
    }
    if (value == "lightdata") {
        return "lightdatatexture";
    }
    if (value == "normal") {
        return "normalbuffer";
    }
    if (value == "hiz") {
        return "hizmaxdepth";
    }
    if (value == "lightcluster") {
        return "lightclustertiles";
    }
    if (value == "shadowatlasdirectional") {
        return "directionalshadowatlas";
    }
    if (value == "shadowatlaspunctual") {
        return "punctualshadowatlas";
    }
    if (value == "ao") {
        return "ambientocclusion";
    }
    if (value == "ssao") {
        return "screenspaceambientocclusiondenoised";
    }
    if (value == "ssr") {
        return "screenspacereflectionsdenoised";
    }
    if (value == "ssgi") {
        return "screenspaceglobalilluminationdenoised";
    }
    if (value == "dof") {
        return "depthoffieldcoc";
    }
    if (value == "fxaa") {
        return "fxaaedges";
    }
    return {};
}

#if defined(HBN_HAS_HBG) || defined(HBN_HAS_HDRP)

double ticksToMilliseconds(const std::int64_t ticks, const std::int64_t frequency) noexcept {
    if (frequency <= 0) {
        return 0.0;
    }
    return static_cast<double>(ticks) * 1000.0 / static_cast<double>(frequency);
}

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
    result.hdr10 = (caps.supported & BGFX_CAPS_HDR10) != 0;
    result.psoCache = HBN_RENDER_HAS_PSO_CACHE && result.backend == RenderBackend::Vulkan;
    return result;
}

#if HBN_RENDER_HAS_PSO_CACHE
PsoCacheStats mapPsoCacheStats(const hbg::gfx::PsoCacheStats& source) {
    PsoCacheStats result;
    result.supported = source.supported;
    result.enabled = source.enabled;
    result.hits = source.hits;
    result.misses = source.misses;
    result.bytes = source.bytes;
    result.readMs = source.readMs;
    result.writeMs = source.writeMs;
    result.warmupMs = source.warmupMs;
    result.lastError = source.lastError;
    return result;
}
#endif

#if defined(HBN_HAS_HDRP)
hbg::Vec3 unprojectPoint(const hbg::Mat4& inverseViewProjection, const float x, const float y,
                         const float z) {
    const auto& m = inverseViewProjection.values;
    const float w = m[3] * x + m[7] * y + m[11] * z + m[15];
    const float inverseW = std::abs(w) > 1.0e-8f ? 1.0f / w : 0.0f;
    return hbg::Vec3((m[0] * x + m[4] * y + m[8] * z + m[12]) * inverseW,
                     (m[1] * x + m[5] * y + m[9] * z + m[13]) * inverseW,
                     (m[2] * x + m[6] * y + m[10] * z + m[14]) * inverseW);
}

bool rayIntersectsAabb(const hbg::Vec3& origin, const hbg::Vec3& direction,
                       const hbg::Vec3& minimum, const hbg::Vec3& maximum, float& distance) {
    const float o[3] = {origin.x, origin.y, origin.z};
    const float d[3] = {direction.x, direction.y, direction.z};
    const float mn[3] = {minimum.x, minimum.y, minimum.z};
    const float mx[3] = {maximum.x, maximum.y, maximum.z};
    float nearDistance = 0.0f;
    float farDistance = std::numeric_limits<float>::max();
    for (int axis = 0; axis < 3; ++axis) {
        if (std::abs(d[axis]) < 1.0e-8f) {
            if (o[axis] < mn[axis] || o[axis] > mx[axis]) {
                return false;
            }
            continue;
        }
        const float inverse = 1.0f / d[axis];
        float t0 = (mn[axis] - o[axis]) * inverse;
        float t1 = (mx[axis] - o[axis]) * inverse;
        if (t0 > t1) {
            std::swap(t0, t1);
        }
        nearDistance = std::max(nearDistance, t0);
        farDistance = std::min(farDistance, t1);
        if (nearDistance > farDistance) {
            return false;
        }
    }
    distance = nearDistance;
    return farDistance >= 0.0f;
}

bool rayIntersectsTriangle(const hbg::Vec3& origin, const hbg::Vec3& direction, const hbg::Vec3& a,
                           const hbg::Vec3& b, const hbg::Vec3& c, float& distance) {
    const hbg::Vec3 edge1 = b - a;
    const hbg::Vec3 edge2 = c - a;
    const hbg::Vec3 p = hbg::cross(direction, edge2);
    const float determinant = hbg::dot(edge1, p);
    if (std::abs(determinant) < 1.0e-8f) {
        return false;
    }
    const float inverseDeterminant = 1.0f / determinant;
    const hbg::Vec3 t = origin - a;
    const float u = hbg::dot(t, p) * inverseDeterminant;
    if (u < 0.0f || u > 1.0f) {
        return false;
    }
    const hbg::Vec3 q = hbg::cross(t, edge1);
    const float v = hbg::dot(direction, q) * inverseDeterminant;
    if (v < 0.0f || u + v > 1.0f) {
        return false;
    }
    distance = hbg::dot(edge2, q) * inverseDeterminant;
    return distance > 0.0f;
}

std::uint32_t pickHdrpScene(const hbg::render::RenderScene& scene, const float normalizedX,
                            const float normalizedY, const std::uint32_t objectLimit,
                            const std::uint16_t width, const std::uint16_t height) {
    if (scene.cameras.empty() || scene.objects.empty() || width == 0 || height == 0) {
        return 0xffffffffu;
    }
    const hbg::render::Camera& camera = scene.cameras.front();
    const float aspect = static_cast<float>(width) / static_cast<float>(height);
    const bool homogeneousDepth = bgfx::getCaps() != nullptr && bgfx::getCaps()->homogeneousDepth;
    const hbg::Mat4 projection =
        camera.projection == hbg::render::Camera::Projection::Orthographic
            ? hbg::orthographicRH(-camera.xmag, camera.xmag, -camera.ymag, camera.ymag,
                                  camera.nearClip, camera.farClip, homogeneousDepth)
            : hbg::perspectiveRH(camera.yfov, aspect, camera.nearClip, camera.farClip,
                                 homogeneousDepth);
    const hbg::Mat4 inverseViewProjection = hbg::inverse(projection * hbg::inverse(camera.world));

    const float ndcX = std::clamp(normalizedX, 0.0f, 1.0f) * 2.0f - 1.0f;
    const float ndcY = 1.0f - std::clamp(normalizedY, 0.0f, 1.0f) * 2.0f;
    const float nearZ = homogeneousDepth ? 0.0f : -1.0f;
    const hbg::Vec3 nearPoint = unprojectPoint(inverseViewProjection, ndcX, ndcY, nearZ);
    const hbg::Vec3 farPoint = unprojectPoint(inverseViewProjection, ndcX, ndcY, 1.0f);
    const hbg::Vec3 rayDirection = hbg::normalize(farPoint - nearPoint);
    if (!std::isfinite(rayDirection.x) || !std::isfinite(rayDirection.y) ||
        !std::isfinite(rayDirection.z)) {
        return 0xffffffffu;
    }

    const std::size_t limit =
        std::min<std::size_t>(scene.objects.size(), static_cast<std::size_t>(objectLimit));
    std::uint32_t bestSlot = 0xffffffffu;
    float bestDistance = std::numeric_limits<float>::max();
    for (std::size_t index = 0; index < limit; ++index) {
        const hbg::render::RenderObject& object = scene.objects[index];
        if (!object.worldBounds.valid()) {
            continue;
        }
        float aabbDistance = 0.0f;
        if (!rayIntersectsAabb(nearPoint, rayDirection, object.worldBounds.min,
                               object.worldBounds.max, aabbDistance)) {
            continue;
        }
        bool hit = true;
        float hitDistance = aabbDistance;
        if (object.meshIndex < scene.meshes.size()) {
            const hbg::asset::Mesh& mesh = scene.meshes[object.meshIndex];
            if (!mesh.vertices.empty() && mesh.indices.size() >= 3) {
                const hbg::Mat4 inverseWorld = hbg::inverse(object.world);
                const hbg::Vec3 localOrigin = hbg::transformPoint(inverseWorld, nearPoint);
                const hbg::Vec3 localDirection =
                    hbg::transformDirection(inverseWorld, rayDirection);
                hit = false;
                hitDistance = std::numeric_limits<float>::max();
                for (std::size_t triangle = 0; triangle + 2 < mesh.indices.size(); triangle += 3) {
                    const std::uint32_t i0 = mesh.indices[triangle];
                    const std::uint32_t i1 = mesh.indices[triangle + 1];
                    const std::uint32_t i2 = mesh.indices[triangle + 2];
                    if (i0 >= mesh.vertices.size() || i1 >= mesh.vertices.size() ||
                        i2 >= mesh.vertices.size()) {
                        continue;
                    }
                    float triangleDistance = 0.0f;
                    if (rayIntersectsTriangle(localOrigin, localDirection,
                                              mesh.vertices[i0].position,
                                              mesh.vertices[i1].position,
                                              mesh.vertices[i2].position, triangleDistance) &&
                        triangleDistance < hitDistance) {
                        hit = true;
                        hitDistance = triangleDistance;
                    }
                }
            }
        }
        if (hit && hitDistance < bestDistance) {
            bestDistance = hitDistance;
            bestSlot = static_cast<std::uint32_t>(index);
        }
    }
    return bestSlot;
}
#endif

#endif

} // namespace

RenderDevice::RenderDevice() : impl_(std::make_unique<Impl>()) {
    impl_->uiRenderer = std::make_unique<UiRenderer>();
    impl_->frameCapture = std::make_unique<FrameCapture>();
}

RenderDevice::~RenderDevice() { shutdown(); }

bool RenderDevice::initialize(const RenderDeviceConfig& config,
                              const hbg::render::RenderScene& scene, std::string* error) {
#if !(defined(HBN_HAS_HBG) || defined(HBN_HAS_HDRP))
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
    if (!validHdrSettings(config.hdr)) {
        return fail(error, "invalid HDR output settings");
    }

    hbg::gfx::DeviceDesc desc;
    desc.backend = toBgfxBackend(config.backend);
    desc.nativeWindow = config.nativeWindow;
    desc.width = config.width;
    desc.height = config.height;
    desc.vsync = config.vsync;
    desc.debug = config.debug;
    desc.profile = config.profile;
#if HBN_RENDER_HAS_PSO_CACHE
    desc.psoCache.directory = config.psoCacheDirectory;
    desc.psoCache.version = config.psoCacheVersion;
    desc.psoCache.enabled = config.psoCacheEnabled;
#endif

    impl_->initStage = RenderInitStage::Device;
    const auto startupStart = std::chrono::steady_clock::now();
    if (!impl_->device.init(desc)) {
        return fail(error, "render device initialization failed");
    }

    impl_->initStage = RenderInitStage::Renderer;
#if defined(HBN_HAS_HDRP) && !defined(HBN_HAS_HBG)
    const bool rendererReady = impl_->renderer.init(impl_->device.resources(),
                                                    const_cast<hbg::render::RenderScene&>(scene),
                                                    config.width, config.height);
#else
    const bool rendererReady =
        impl_->renderer.init(impl_->device.resources(), scene, config.width, config.height);
#endif
    if (!rendererReady) {
#if defined(HBN_HAS_HBG)
        impl_->renderer.setDrawSource(nullptr);
#endif
        impl_->renderer.shutdown(impl_->device.resources());
        impl_->device.shutdown();
        return fail(error, "forward renderer initialization failed");
    }

    const double startupMs = std::chrono::duration<double, std::milli>(
                                 std::chrono::steady_clock::now() - startupStart)
                                 .count();

#if defined(HBN_HAS_HDRP) && !defined(HBN_HAS_HBG)
    hbg::render::PipelineSettings pipelineSettings = hbg::render::PipelineSettings::defaults();
    pipelineSettings.supportVolumetrics = true;
    pipelineSettings.supportLightLayers = true;
    pipelineSettings.supportVFX = true;
    pipelineSettings.supportVFXInstancing = true;
    pipelineSettings.supportVFXTransparentSort = true;
    pipelineSettings.vfxInstanceBatchSize = 64;
    impl_->renderer.setSettings(
        pipelineSettings,
        hbg::render::FrameSettings::defaults(hbg::render::FrameSettingsRenderType::Camera));
    hbg::render::VolumetricFogSettings fogSettings;
    fogSettings.enabled = true;
    fogSettings.localVolumes = true;
    fogSettings.meanFreePath = 1.0e5f;
    fogSettings.directionalShadows = false;
    fogSettings.punctualLights = false;
    fogSettings.temporal = false;
    impl_->renderer.setVolumetricFogSettings(fogSettings);
#endif

    impl_->width = config.width;
    impl_->height = config.height;
    impl_->frameIndex = 0;
    impl_->stats = {};
    impl_->capabilities = makeCapabilities(*impl_->device.caps());
    impl_->psoCacheDirectory = config.psoCacheDirectory;
    impl_->psoCacheStats = {};
    impl_->psoCacheStats.supported = impl_->capabilities.psoCache;
#if HBN_RENDER_HAS_PSO_CACHE
    impl_->psoCacheStats = mapPsoCacheStats(impl_->device.psoCacheStats());
    impl_->psoCacheStats.supported = impl_->capabilities.psoCache;
    impl_->psoCacheStats.enabled =
        impl_->psoCacheStats.supported && impl_->psoCacheStats.enabled;
    if (impl_->capabilities.backend == RenderBackend::Direct3D11) {
        impl_->psoCacheStats.warmupMs = config.psoWarmupEnabled ? startupMs : 0.0;
    }
#else
    (void)startupMs;
#endif
    impl_->hdrSettings = config.hdr;
    if (impl_->hdrSettings.mode == HdrOutputMode::Hdr10 && !impl_->capabilities.hdr10) {
        impl_->hdrSettings.mode = HdrOutputMode::Sdr;
    }
    impl_->hdrActive = impl_->hdrSettings.mode == HdrOutputMode::Hdr10;
    impl_->upscalerSettings = {};
    impl_->gpuDeformationEnabled = config.gpuDeformation;
#if defined(HBN_HAS_HBG)
    impl_->renderer.setSkinComputeEnabled(impl_->gpuDeformationEnabled &&
                                          impl_->capabilities.compute);
#elif defined(HBN_HAS_HDRP)
    impl_->renderer.setGpuSkinningEnabled(impl_->gpuDeformationEnabled &&
                                          impl_->capabilities.compute);
#endif
    impl_->pendingScreenshot.clear();
    impl_->initialized = true;
    impl_->debugDrawPass = std::make_unique<DebugDrawPass>();
    std::string debugDrawError;
    if (!impl_->debugDrawPass->initialize(&debugDrawError)) {
        std::fprintf(stderr, "debug draw unavailable: %s\n", debugDrawError.c_str());
        impl_->debugDrawPass.reset();
    } else {
        impl_->debugDrawPass->setGpuMarker(&impl_->gpuMarker);
    }
    impl_->videoOverlay = std::make_unique<VideoOverlay>();
    std::string videoError;
    if (!impl_->videoOverlay->initialize(&videoError)) {
        std::fprintf(stderr, "video overlay unavailable: %s\n", videoError.c_str());
        impl_->videoOverlay.reset();
    } else {
        impl_->renderer.setExternalVideoPassCallback(
            [this](const hbg::render::ExternalVideoPassContext& context) {
                impl_->videoOverlay->renderSurfaces(context);
            });
    }
    std::string uiError;
    if (!impl_->uiRenderer->initialize(*this, &uiError)) {
        impl_->uiRenderer->shutdown();
    }
#if defined(HBN_HAS_HBG) || defined(HBN_HAS_HDRP)
    std::string dynamicMeshError;
    impl_->dynamicMeshSink = makeDynamicMeshSink(*this, &dynamicMeshError);
    if (impl_->dynamicMeshSink == nullptr && !dynamicMeshError.empty()) {
        std::fprintf(stderr, "dynamic mesh unavailable: %s\n", dynamicMeshError.c_str());
    }
#endif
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
    if (impl_->frameCapture) {
        impl_->frameCapture->shutdown();
    }
#if defined(HBN_HAS_HBG) || defined(HBN_HAS_HDRP)
    impl_->dynamicMeshSink.reset();
    if (impl_->videoOverlay) {
        impl_->renderer.setExternalVideoPassCallback({});
        impl_->videoOverlay->shutdown();
        impl_->videoOverlay.reset();
    }
    if (impl_->debugPassRegistered) {
        impl_->renderer.setExternalDebugPassCallback({});
        impl_->debugPassRegistered = false;
    }
    if (impl_->debugDrawPass) {
        impl_->debugDrawPass->setGpuMarker(nullptr);
        impl_->debugDrawPass->shutdown();
        impl_->debugDrawPass.reset();
    }
    impl_->debugDraw = nullptr;
    if (impl_->device.isValid()) {
        if (impl_->uiRenderer) {
            impl_->uiRenderer->shutdown();
        }
#if defined(HBN_HAS_HBG)
        impl_->renderer.setDrawSource(nullptr);
#endif
        impl_->renderer.shutdown(impl_->device.resources());
#if defined(HBN_HAS_HBG)
        clearViewportRenderTarget();
#endif
        impl_->device.shutdown();
    }
#endif
    impl_->overlay = {};
    impl_->debugOverlay = {};
    impl_->stats = {};
    impl_->capabilities = {};
    impl_->psoCacheStats = {};
    impl_->psoCacheDirectory.clear();
    impl_->hdrSettings = {};
    impl_->upscalerSettings = {};
    impl_->hdrActive = false;
    impl_->pendingScreenshot.clear();
    impl_->width = 0;
    impl_->height = 0;
    impl_->frameIndex = 0;
    impl_->gpuDeformationEnabled = true;
    impl_->debugDrawEnabled = true;
    impl_->debugPassRegistered = false;
    impl_->initialized = false;
    impl_->initStage = RenderInitStage::None;
}

bool RenderDevice::initialized() const noexcept { return impl_->initialized; }

bool RenderDevice::resize(const std::uint16_t width, const std::uint16_t height) {
    if (!impl_->initialized || width == 0 || height == 0) {
        return false;
    }
#if defined(HBN_HAS_HBG) || defined(HBN_HAS_HDRP)
    impl_->device.resize(width, height);
    if (!impl_->viewportTarget.valid()) {
        impl_->renderer.resize(width, height);
    }
    impl_->width = width;
    impl_->height = height;
    return true;
#else
    (void)width;
    (void)height;
    return false;
#endif
}

bool RenderDevice::setViewportRenderTarget(const std::uint16_t width, const std::uint16_t height) {
#if defined(HBN_HAS_HBG)
    if (!impl_->initialized || !impl_->renderer.valid() || width == 0 || height == 0) {
        return false;
    }
    if (impl_->viewportTarget.valid() && impl_->viewportWidth == width &&
        impl_->viewportHeight == height) {
        return true;
    }
    clearViewportRenderTarget();

    hbg::gfx::TextureDesc desc;
    desc.width = width;
    desc.height = height;
    desc.format = hbg::gfx::TextureFormat::RGBA8;
    desc.renderTarget = true;
    desc.flags = BGFX_SAMPLER_UVW_CLAMP;
    desc.name = "editor.viewport";
    impl_->viewportTarget = impl_->device.resources().createTexture(desc);
    if (!impl_->viewportTarget.valid()) {
        impl_->viewportWidth = 0;
        impl_->viewportHeight = 0;
        return false;
    }
    impl_->viewportWidth = width;
    impl_->viewportHeight = height;
    impl_->renderer.setBackbufferTarget(impl_->viewportTarget);
    return true;
#else
    (void)width;
    (void)height;
    return false;
#endif
}

void RenderDevice::clearViewportRenderTarget() {
#if defined(HBN_HAS_HBG)
    if (impl_->viewportTarget.valid()) {
        impl_->renderer.setBackbufferTarget({});
        impl_->device.resources().destroyTexture(impl_->viewportTarget);
        impl_->viewportTarget = {};
    }
#endif
    impl_->viewportWidth = 0;
    impl_->viewportHeight = 0;
}

bool RenderDevice::viewportRenderTargetEnabled() const noexcept {
#if defined(HBN_HAS_HBG) || defined(HBN_HAS_HDRP)
    return impl_->viewportTarget.valid();
#else
    return false;
#endif
}

bool RenderDevice::viewportRenderTargetSupported() const noexcept {
#if defined(HBN_HAS_HBG)
    return impl_->initialized && impl_->renderer.valid();
#else
    return false;
#endif
}

std::uint64_t RenderDevice::viewportTextureId() const noexcept {
#if defined(HBN_HAS_HBG)
    if (impl_->viewportTarget.valid()) {
        const std::uint64_t handle =
            (static_cast<std::uint64_t>(impl_->viewportTarget.generation) << 32) |
            static_cast<std::uint64_t>(impl_->viewportTarget.index);
        return (1ull << 63) | handle;
    }
#endif
    return 0;
}

std::uint64_t RenderDevice::viewportTextureHandle() const noexcept {
#if defined(HBN_HAS_HBG)
    if (impl_->viewportTarget.valid()) {
        return (static_cast<std::uint64_t>(impl_->viewportTarget.generation) << 32) |
               static_cast<std::uint64_t>(impl_->viewportTarget.index);
    }
#endif
    return 0;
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

void RenderDevice::setDebugDraw(const DebugDraw* debugDraw) noexcept {
    impl_->debugDraw = debugDraw;
}

void RenderDevice::setDebugDrawEnabled(const bool enabled) noexcept {
    impl_->debugDrawEnabled = enabled;
}

bool RenderDevice::debugDrawEnabled() const noexcept { return impl_->debugDrawEnabled; }

bool RenderDevice::setDebugView(const std::string_view view, std::string* error) {
#if defined(HBN_HAS_HBG) || defined(HBN_HAS_HDRP)
    const std::string normalized = normalizeDebugViewName(view);
    if (normalized.empty()) {
        return fail(error, "debug view is empty");
    }

    std::size_t index = hbg::render::debugDisplayModeCount();
    const char* const first = normalized.data();
    const char* const last = first + normalized.size();
    std::size_t numericIndex = 0;
    const auto numeric = std::from_chars(first, last, numericIndex);
    if (numeric.ec == std::errc{} && numeric.ptr == last) {
        if (numericIndex < hbg::render::debugDisplayModeCount()) {
            index = numericIndex;
        }
    } else {
        const std::string aliasTarget = debugViewAliasTarget(normalized);
        for (std::size_t modeIndex = 0; modeIndex < hbg::render::debugDisplayModeCount();
             ++modeIndex) {
            const std::string modeName =
                normalizeDebugViewName(hbg::render::debugDisplayModeNameAt(modeIndex));
            if (normalized == modeName || (!aliasTarget.empty() && aliasTarget == modeName)) {
                index = modeIndex;
                break;
            }
        }
    }
    if (index >= hbg::render::debugDisplayModeCount()) {
        return fail(error, "unknown debug view: " + std::string(view));
    }

    const hbg::render::DebugDisplayMode mode = hbg::render::debugDisplayModeAt(index);
    if (impl_->initialized) {
        impl_->renderer.setDebugDisplayMode(mode);
    }
    impl_->debugView = normalizeDebugViewName(hbg::render::debugDisplayModeNameAt(index));
    if (error != nullptr) {
        error->clear();
    }
    return true;
#else
    (void)view;
    return fail(error, "debug view requires a render backend");
#endif
}

std::string RenderDevice::debugView() const { return impl_->debugView; }

void RenderDevice::setGpuMarkersEnabled(const bool enabled) noexcept {
    impl_->gpuMarker.setEnabled(enabled);
}

bool RenderDevice::gpuMarkersEnabled() const noexcept { return impl_->gpuMarker.enabled(); }

bool RenderDevice::gpuCaptureAvailable() const noexcept {
    return impl_->frameCapture != nullptr && impl_->frameCapture->available();
}

const GpuCaptureStatus& RenderDevice::gpuCaptureStatus() const noexcept {
    static const GpuCaptureStatus unavailable;
    return impl_->frameCapture != nullptr ? impl_->frameCapture->status() : unavailable;
}

bool RenderDevice::requestGpuCapture(std::string* error) {
    if (!impl_->initialized) {
        return fail(error, "render device is not initialized");
    }
    if (impl_->frameCapture == nullptr) {
        return fail(error, "GPU capture is unavailable");
    }
    return impl_->frameCapture->request(error);
}

bool RenderDevice::beginGpuCapture(std::string* error) {
    if (!impl_->initialized) {
        return fail(error, "render device is not initialized");
    }
    if (impl_->frameCapture == nullptr) {
        return fail(error, "GPU capture is unavailable");
    }
    return impl_->frameCapture->begin(error);
}

bool RenderDevice::endGpuCapture(std::string* error) {
    if (!impl_->initialized) {
        return fail(error, "render device is not initialized");
    }
    if (impl_->frameCapture == nullptr) {
        return fail(error, "GPU capture is unavailable");
    }
    return impl_->frameCapture->end(error);
}

void RenderDevice::setShadowsEnabled(const bool enabled) noexcept {
#if defined(HBN_HAS_HBG) || defined(HBN_HAS_HDRP)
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
#elif defined(HBN_HAS_HDRP)
    impl_->gpuDeformationEnabled = enabled;
    if (impl_->initialized) {
        impl_->renderer.setGpuSkinningEnabled(enabled && impl_->capabilities.compute);
    }
#else
    (void)enabled;
#endif
}

void RenderDevice::setOverlayCallback(std::function<void(std::uint16_t, std::uint16_t)> callback) {
    impl_->overlay = std::move(callback);
}

void RenderDevice::setDebugOverlayCallback(
    std::function<void(std::uint16_t, std::uint16_t)> callback) {
    impl_->debugOverlay = std::move(callback);
}

bool RenderDevice::updateVideoSource(const VideoOverlayFrame& frame, std::string* error) {
    if (!impl_->initialized || !impl_->videoOverlay) {
        return fail(error, "video overlay requires an initialized render device");
    }
    return impl_->videoOverlay->update(frame, error);
}

bool RenderDevice::updateVideoOverlay(const VideoOverlayFrame& frame, std::string* error) {
    if (!updateVideoSource(frame, error)) {
        return false;
    }
    const VideoRenderInstance instance{
        frame.sourceId,
        VideoRenderStage::Fullscreen,
        Mat4::identity(),
        Vec2{1.0f, 1.0f},
        frame.aspect,
        0,
        0,
        0,
        false,
    };
    impl_->videoOverlay->setInstances(std::span<const VideoRenderInstance>(&instance, 1));
    return true;
}

void RenderDevice::setVideoRenderInstances(
    const std::span<const VideoRenderInstance> instances) noexcept {
    if (impl_->videoOverlay) {
        impl_->videoOverlay->setInstances(instances);
    }
}

void RenderDevice::clearVideoOverlay() noexcept {
    if (impl_->videoOverlay) {
        impl_->videoOverlay->clear();
    }
}

hbg::shader::ShaderLibrary* RenderDevice::shaderLibrary() noexcept {
#if defined(HBN_HAS_HBG) || defined(HBN_HAS_HDRP)
    return impl_->initialized ? &impl_->renderer.shaderLibrary() : nullptr;
#else
    return nullptr;
#endif
}

UiRenderer& RenderDevice::uiRenderer() noexcept { return *impl_->uiRenderer; }

hbg::render::ForwardRenderer* RenderDevice::forwardRenderer() noexcept {
#if defined(HBN_HAS_HBG) || defined(HBN_HAS_HDRP)
    return &impl_->renderer;
#else
    return nullptr;
#endif
}

bool RenderDevice::requestScreenshot(const std::string& path, std::string* error) {
#if !(defined(HBN_HAS_HBG) || defined(HBN_HAS_HDRP))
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

void RenderDevice::requestPick(const float normalizedX, const float normalizedY,
                               const std::uint32_t objectLimit) {
#if defined(HBN_HAS_HDRP)
    if (impl_->initialized) {
        impl_->hdrpPickX = std::clamp(normalizedX, 0.0f, 1.0f);
        impl_->hdrpPickY = std::clamp(normalizedY, 0.0f, 1.0f);
        impl_->hdrpPickLimit = objectLimit;
        impl_->hdrpPickPending = true;
        impl_->hdrpPick.ready = false;
    }
#elif defined(HBN_HAS_HBG)
    if (impl_->initialized) {
        impl_->renderer.requestScenePick(normalizedX, normalizedY, objectLimit);
    }
#else
    (void)normalizedX;
    (void)normalizedY;
    (void)objectLimit;
#endif
}

RenderPickResult RenderDevice::pickResult() const {
#if defined(HBN_HAS_HDRP)
    return impl_->hdrpPick;
#elif defined(HBN_HAS_HBG)
    const hbg::render::ForwardRenderer::PickResult& source = impl_->renderer.pickResult();
    RenderPickResult result;
    result.ready = source.ready;
    result.slot = source.slot;
    result.sequence = source.sequence;
    return result;
#else
    return {};
#endif
}

const PsoCacheStats& RenderDevice::psoCacheStats() const noexcept { return impl_->psoCacheStats; }

bool RenderDevice::clearPsoCache(std::string* error) {
#if !HBN_RENDER_HAS_PSO_CACHE || !(defined(HBN_HAS_HBG) || defined(HBN_HAS_HDRP))
    return fail(error, "PSO cache is not supported by this backend");
#else
    if (!impl_->psoCacheStats.supported) {
        return fail(error, "PSO cache is not supported by this backend");
    }
    if (!impl_->psoCacheStats.enabled || impl_->psoCacheDirectory.empty()) {
        return fail(error, "PSO cache is not enabled");
    }
    if (!impl_->device.clearPsoCache(error)) {
        impl_->psoCacheStats = mapPsoCacheStats(impl_->device.psoCacheStats());
        return false;
    }
    impl_->psoCacheStats = mapPsoCacheStats(impl_->device.psoCacheStats());
    return true;
#endif
}

bool RenderDevice::setPsoCacheEnabled(bool enabled, std::string* error) {
#if !HBN_RENDER_HAS_PSO_CACHE || !(defined(HBN_HAS_HBG) || defined(HBN_HAS_HDRP))
    (void)enabled;
    return fail(error, "PSO cache is not supported by this backend");
#else
    if (!impl_->psoCacheStats.supported) {
        return fail(error, "PSO cache is not supported by this backend");
    }
    if (enabled && impl_->psoCacheDirectory.empty()) {
        return fail(error, "PSO cache directory is empty");
    }
    impl_->device.setPsoCacheEnabled(enabled);
    impl_->psoCacheStats = mapPsoCacheStats(impl_->device.psoCacheStats());
    if (error != nullptr) {
        error->clear();
    }
    return true;
#endif
}

bool RenderDevice::setHdrOutput(const HdrOutputSettings& settings, std::string* error) {
    if (!validHdrSettings(settings)) {
        return fail(error, "invalid HDR output settings");
    }

    HdrOutputSettings applied = settings;
    if (applied.mode == HdrOutputMode::Hdr10 && !impl_->capabilities.hdr10) {
        applied.mode = HdrOutputMode::Sdr;
    }
    impl_->hdrSettings = applied;
    impl_->hdrActive = applied.mode == HdrOutputMode::Hdr10;
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

const HdrOutputSettings& RenderDevice::hdrOutput() const noexcept { return impl_->hdrSettings; }

bool RenderDevice::hdrOutputActive() const noexcept { return impl_->hdrActive; }

bool RenderDevice::setUpscaler(const UpscalerSettings& settings, std::string* error) {
    if (!validUpscalerSettings(settings)) {
        return fail(error, "invalid upscaler settings");
    }

    const auto available = [this](const UpscalerKind kind) {
        return (impl_->capabilities.upscalers & upscalerBit(kind)) != 0;
    };
    UpscalerKind kind = settings.kind;
    if (kind != UpscalerKind::None && !available(kind)) {
        if (kind == UpscalerKind::Dlss) {
            kind = available(UpscalerKind::Fsr2)
                       ? UpscalerKind::Fsr2
                       : (available(UpscalerKind::TaaU) ? UpscalerKind::TaaU : UpscalerKind::None);
        } else {
            kind = available(UpscalerKind::TaaU)
                       ? UpscalerKind::TaaU
                       : (available(UpscalerKind::Fsr2) ? UpscalerKind::Fsr2 : UpscalerKind::None);
        }
    }
    impl_->upscalerSettings = settings;
    impl_->upscalerSettings.kind = kind;
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

const UpscalerSettings& RenderDevice::upscaler() const noexcept { return impl_->upscalerSettings; }

bool RenderDevice::renderViews(const hbg::render::RenderScene& scene,
                               const std::span<const RenderViewDesc> views,
                               const std::uint16_t width, const std::uint16_t height,
                               const float time, std::string* error) {
    if (views.empty()) {
        return fail(error, "render view list is empty");
    }
    if (views.size() != 1) {
        return fail(error, "multiple render views are not supported");
    }
    const RenderViewDesc& view = views.front();
    if (view.cameraIndex != 0) {
        return fail(error, "multi-camera render views are not supported");
    }
    if (view.target != 0) {
        return fail(error, "render target views are not supported");
    }
    if (!isFullViewport(view.viewport)) {
        return fail(error, "viewport render views are not supported");
    }
    if (view.upscaler.kind != UpscalerKind::None) {
        return fail(error, "per-view upscaling is not supported");
    }
    if (!render(scene, width, height, time, error)) {
        return false;
    }
    impl_->stats.renderViews = 1;
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool RenderDevice::render(const hbg::render::RenderScene& scene, const std::uint16_t width,
                          const std::uint16_t height, const float time, std::string* error) {
    ZoneNamedN(hbnRenderZone, "RenderDevice::render", hbn::profile::tracyEnabled());
    HBN_PROFILE_SCOPE("RenderDevice::render", hbn::profile::ProfileCategory::Render);
#if !(defined(HBN_HAS_HBG) || defined(HBN_HAS_HDRP))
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
        impl_->width = width;
        impl_->height = height;
    }

    const std::uint16_t renderWidth = impl_->viewportTarget.valid() ? impl_->viewportWidth : width;
    const std::uint16_t renderHeight =
        impl_->viewportTarget.valid() ? impl_->viewportHeight : height;

    if (impl_->frameCapture) {
        impl_->frameCapture->beginFrame();
    }

    if (impl_->videoOverlay) {
        impl_->videoOverlay->beginFrame();
    }

#if defined(HBN_HAS_HBG) || defined(HBN_HAS_HDRP)
    if (impl_->debugDrawPass) {
        impl_->debugDrawPass->prepare(impl_->debugDraw, impl_->debugDrawEnabled);
        if (impl_->debugDrawPass->hasLines()) {
            if (!impl_->debugPassRegistered) {
                impl_->renderer.setExternalDebugPassCallback(
                    [this](const hbg::render::ExternalDebugPassContext& context) {
                        impl_->debugDrawPass->render(context);
                    });
                impl_->debugPassRegistered = true;
            }
        } else if (impl_->debugPassRegistered) {
            impl_->renderer.setExternalDebugPassCallback({});
            impl_->debugPassRegistered = false;
        }
    }
#endif

#if defined(HBN_HAS_HBG)
    {
        HBN_PROFILE_SCOPE("RenderSubmit", hbn::profile::ProfileCategory::Render);
        if (!scene.cameras.empty()) {
            impl_->renderer.setClearColor(scene.cameras.front().clearColor);
        }
        impl_->renderer.render(scene, renderWidth, renderHeight, time);
    }
#else
    {
        HBN_PROFILE_SCOPE("RenderSubmit", hbn::profile::ProfileCategory::Render);
        if (!scene.cameras.empty()) {
            impl_->renderer.setClearColor(scene.cameras.front().clearColor);
        }
        impl_->renderer.render(const_cast<hbg::render::RenderScene&>(scene), renderWidth,
                               renderHeight, time);
    }
    if (impl_->hdrpPickPending) {
        impl_->hdrpPick.slot = pickHdrpScene(scene, impl_->hdrpPickX, impl_->hdrpPickY,
                                             impl_->hdrpPickLimit, width, height);
        impl_->hdrpPick.ready = true;
        impl_->hdrpPick.sequence = ++impl_->hdrpPickSequence;
        impl_->hdrpPickPending = false;
    }
#endif
    if (impl_->viewportTarget.valid()) {
        constexpr bgfx::ViewId kEditorBackgroundView = 4094;
        bgfx::setViewName(kEditorBackgroundView, "Editor Background");
        bgfx::setViewRect(kEditorBackgroundView, 0, 0, width, height);
        bgfx::setViewClear(kEditorBackgroundView, BGFX_CLEAR_COLOR | BGFX_CLEAR_DEPTH, 0x11141aff,
                           1.0f, 0);
        bgfx::touch(kEditorBackgroundView);
    }
    if (impl_->videoOverlay && !impl_->viewportTarget.valid()) {
        impl_->videoOverlay->render(width, height);
    }
    if (impl_->overlay) {
        impl_->overlay(width, height);
    }
    if (impl_->debugOverlay) {
        impl_->debugOverlay(width, height);
    }
    if (!impl_->pendingScreenshot.empty()) {
        bgfx::requestScreenShot(BGFX_INVALID_HANDLE, impl_->pendingScreenshot.c_str());
        impl_->pendingScreenshot.clear();
    }
    {
        HBN_PROFILE_SCOPE("Present", hbn::profile::ProfileCategory::Render);
        bgfx::frame();
    }
    impl_->device.resources().endFrame();
    if (impl_->frameCapture) {
        impl_->frameCapture->endFrame();
    }
    ++impl_->frameIndex;

    RenderFrameStats& stats = impl_->stats;
    const bgfx::Stats* bgfxStats = bgfx::getStats();
    stats.cpuSubmitMs = 0.0;
    stats.gpuFrameMs = 0.0;
    stats.waitRenderMs = 0.0;
    stats.drawCalls = 0;
    stats.computeCalls = 0;
    stats.textureCount = 0;
    stats.frameBufferCount = 0;
    stats.programCount = 0;
    stats.viewCount = 0;
    stats.textureMemoryBytes = 0;
    stats.renderTargetMemoryBytes = 0;
    stats.debugLineCount = 0;
    stats.debugDrawCalls = 0;
    if (bgfxStats != nullptr) {
        stats.cpuSubmitMs = ticksToMilliseconds(bgfxStats->cpuTimeEnd - bgfxStats->cpuTimeBegin,
                                                bgfxStats->cpuTimerFreq);
        stats.gpuFrameMs = ticksToMilliseconds(bgfxStats->gpuTimeEnd - bgfxStats->gpuTimeBegin,
                                               bgfxStats->gpuTimerFreq);
        if (stats.gpuFrameMs <= 0.0 && bgfxStats->latencyGpu > 0) {
            stats.gpuFrameMs = static_cast<double>(bgfxStats->latencyGpu) / 1000000.0;
        }
        stats.waitRenderMs = ticksToMilliseconds(bgfxStats->waitRender, bgfxStats->cpuTimerFreq);
        stats.drawCalls = bgfxStats->numDraw;
        stats.computeCalls = bgfxStats->numCompute;
        stats.textureCount = bgfxStats->numTextures;
        stats.frameBufferCount = bgfxStats->numFrameBuffers;
        stats.programCount = bgfxStats->numPrograms;
        stats.viewCount = bgfxStats->numViews;
        stats.textureMemoryBytes =
            static_cast<std::uint64_t>(std::max<std::int64_t>(0, bgfxStats->textureMemoryUsed));
        stats.renderTargetMemoryBytes =
            static_cast<std::uint64_t>(std::max<std::int64_t>(0, bgfxStats->rtMemoryUsed));
    }
    if (hbn::profile::tracyEnabled()) {
        const hbn::platform::ProcessMemoryStats memory = hbn::platform::processMemoryStats();
        TracyPlot("Render/GPU ms", stats.gpuFrameMs);
        TracyPlot("Render/CPU ms", stats.cpuSubmitMs);
        TracyPlot("Memory/WorkingSet", static_cast<std::int64_t>(memory.workingSetBytes));
        TracyPlot("Memory/Texture", static_cast<std::int64_t>(stats.textureMemoryBytes));
        TracyPlot("Memory/RenderTarget", static_cast<std::int64_t>(stats.renderTargetMemoryBytes));
        TracyPlot("Render/DrawCalls", static_cast<std::int64_t>(stats.drawCalls));
    }

    const hbg::render::ForwardRenderer::FrameDiagnostics diagnostics =
        impl_->renderer.frameDiagnostics();
    stats.frameIndex = impl_->frameIndex;
    stats.renderViews = 1;
    stats.hdrActive = impl_->hdrActive;
    stats.upscaler = impl_->upscalerSettings.kind;
    stats.passCount = diagnostics.passCount;
    stats.videoUploads = impl_->videoOverlay ? impl_->videoOverlay->uploads() : 0;
    stats.videoSurfaces = impl_->videoOverlay ? impl_->videoOverlay->renderedSurfaces() : 0;
    stats.videoFullscreen = impl_->videoOverlay ? impl_->videoOverlay->renderedFullscreen() : 0;
#if defined(HBN_HAS_HBG) || defined(HBN_HAS_HDRP)
    stats.debugLineCount = impl_->debugDrawPass ? impl_->debugDrawPass->lineCount() : 0;
    stats.debugDrawCalls = impl_->debugDrawPass ? impl_->debugDrawPass->drawCalls() : 0;
#endif
    stats.deferred = diagnostics.deferred;
#if defined(HBN_HAS_HBG)
    stats.opaqueInstances = diagnostics.opaqueInstances;
    stats.ecsDrawCommands = diagnostics.ecsDrawCommands;
    stats.ecsDrawRanges = diagnostics.ecsDrawRanges;
    stats.ecsCompactedInstances = diagnostics.ecsCompactedInstances;
    stats.ecsGpuCompaction = diagnostics.ecsGpuCompaction;
    stats.ecsGpuCompactionInstances = diagnostics.ecsGpuCompactionInstances;
    stats.ecsTransparentItems = diagnostics.ecsTransparentItems;
    stats.deformationDispatches = diagnostics.skinComputeDispatches;
    stats.gpuDeformation = diagnostics.skinComputeActive;
    stats.ecsDrawSource = diagnostics.ecsDrawSource;
#elif defined(HBN_HAS_HDRP)
    stats.deformationDispatches = diagnostics.gpuSkinningDispatches;
    stats.gpuDeformation = diagnostics.gpuSkinningActive;
#endif
#if HBN_RENDER_HAS_PSO_CACHE
    if (impl_->psoCacheStats.supported) {
        const PsoCacheStats latest = mapPsoCacheStats(impl_->device.psoCacheStats());
        impl_->psoCacheStats.hits = latest.hits;
        impl_->psoCacheStats.misses = latest.misses;
        impl_->psoCacheStats.bytes = latest.bytes;
        impl_->psoCacheStats.readMs = latest.readMs;
        impl_->psoCacheStats.writeMs = latest.writeMs;
        impl_->psoCacheStats.enabled = latest.enabled;
        impl_->psoCacheStats.lastError = latest.lastError;
    }
#endif
    if (error != nullptr) {
        error->clear();
    }
    return true;
#endif
}

hbg::gfx::ResourceManager* RenderDevice::resources() noexcept {
#if defined(HBN_HAS_HBG) || defined(HBN_HAS_HDRP)
    return impl_->device.isValid() ? &impl_->device.resources() : nullptr;
#else
    return nullptr;
#endif
}

DynamicMeshSink* RenderDevice::dynamicMeshSink() noexcept { return impl_->dynamicMeshSink.get(); }

RenderBackend RenderDevice::backend() const noexcept {
#if defined(HBN_HAS_HBG) || defined(HBN_HAS_HDRP)
    const bgfx::Caps* caps = impl_->device.caps();
    return caps != nullptr ? fromBgfxBackend(caps->rendererType) : RenderBackend::Unknown;
#else
    return RenderBackend::Unknown;
#endif
}

const char* RenderDevice::backendName() const noexcept {
#if defined(HBN_HAS_HBG) || defined(HBN_HAS_HDRP)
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
