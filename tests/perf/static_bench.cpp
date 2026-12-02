#include "app/window.h"
#include "core/log.h"

#include <hbn/components/render.hpp>
#include <hbn/render/ecs_bridge.hpp>
#include <hbn/render/render_device.hpp>
#include <hbn/world/world.hpp>

#if defined(HBN_STATIC_BENCH_HAS_UI)
#include <hbn/render/ui_renderer.hpp>
#include <hbn/ui/ui_service.hpp>

#include <filesystem>
#endif

#include <asset/material.h>
#include <asset/mesh.h>
#include <core/bounds.h>
#include <render/scene/render_scene.h>

#include <bgfx/bgfx.h>

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <climits>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

constexpr int kDeviceUnavailable = 77;

struct Options {
    bgfx::RendererType::Enum backend = bgfx::RendererType::Count;
    std::uint32_t count = 1000000;
    std::uint32_t visible = 100000;
    std::uint32_t batch = 1000;
    std::uint32_t frames = 20;
    std::uint32_t warmup = 10;
    std::uint16_t width = 1280;
    std::uint16_t height = 720;
    double budgetMs = 0.0;
    std::uint32_t uiDocuments = 0;
    bool requireDevice = false;
};

bool parseBackend(std::string_view name, bgfx::RendererType::Enum& backend) {
    if (name == "d3d11") {
        backend = bgfx::RendererType::Direct3D11;
        return true;
    }
    if (name == "vulkan") {
        backend = bgfx::RendererType::Vulkan;
        return true;
    }
    if (name == "auto") {
        backend = bgfx::RendererType::Count;
        return true;
    }
    return false;
}

bool parseU32(const char* text, std::uint32_t& value) {
    char* end = nullptr;
    errno = 0;
    const unsigned long parsed = std::strtoul(text, &end, 10);
    if (errno != 0 || end == text || *end != '\0' || parsed > UINT32_MAX) {
        return false;
    }
    value = static_cast<std::uint32_t>(parsed);
    return true;
}

bool parseOptions(int argc, char** argv, Options& options) {
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--require-device") == 0) {
            options.requireDevice = true;
        } else if (std::strncmp(argv[i], "--backend=", 10) == 0) {
            if (!parseBackend(std::string_view(argv[i] + 10), options.backend)) {
                std::fprintf(stderr, "unknown backend: %s\n", argv[i] + 10);
                return false;
            }
        } else if (std::strncmp(argv[i], "--count=", 8) == 0) {
            if (!parseU32(argv[i] + 8, options.count) || options.count == 0) {
                std::fprintf(stderr, "invalid count: %s\n", argv[i] + 8);
                return false;
            }
        } else if (std::strncmp(argv[i], "--visible=", 10) == 0) {
            if (!parseU32(argv[i] + 10, options.visible)) {
                std::fprintf(stderr, "invalid visible count: %s\n", argv[i] + 10);
                return false;
            }
        } else if (std::strncmp(argv[i], "--batch=", 8) == 0) {
            if (!parseU32(argv[i] + 8, options.batch) || options.batch == 0) {
                std::fprintf(stderr, "invalid batch size: %s\n", argv[i] + 8);
                return false;
            }
        } else if (std::strncmp(argv[i], "--frames=", 9) == 0) {
            if (!parseU32(argv[i] + 9, options.frames) || options.frames == 0) {
                std::fprintf(stderr, "invalid frame count: %s\n", argv[i] + 9);
                return false;
            }
        } else if (std::strncmp(argv[i], "--warmup=", 9) == 0) {
            if (!parseU32(argv[i] + 9, options.warmup)) {
                std::fprintf(stderr, "invalid warmup count: %s\n", argv[i] + 9);
                return false;
            }
        } else if (std::strncmp(argv[i], "--width=", 8) == 0) {
            std::uint32_t value = 0;
            if (!parseU32(argv[i] + 8, value) || value == 0 || value > UINT16_MAX) {
                std::fprintf(stderr, "invalid width: %s\n", argv[i] + 8);
                return false;
            }
            options.width = static_cast<std::uint16_t>(value);
        } else if (std::strncmp(argv[i], "--height=", 9) == 0) {
            std::uint32_t value = 0;
            if (!parseU32(argv[i] + 9, value) || value == 0 || value > UINT16_MAX) {
                std::fprintf(stderr, "invalid height: %s\n", argv[i] + 9);
                return false;
            }
            options.height = static_cast<std::uint16_t>(value);
        } else if (std::strncmp(argv[i], "--budget-ms=", 12) == 0) {
            char* end = nullptr;
            const double value = std::strtod(argv[i] + 12, &end);
            if (end == argv[i] + 12 || *end != '\0' || value < 0.0) {
                std::fprintf(stderr, "invalid budget: %s\n", argv[i] + 12);
                return false;
            }
            options.budgetMs = value;
        } else if (std::strncmp(argv[i], "--ui-documents=", 15) == 0) {
            if (!parseU32(argv[i] + 15, options.uiDocuments)) {
                std::fprintf(stderr, "invalid UI document count: %s\n", argv[i] + 15);
                return false;
            }
        } else {
            std::fprintf(stderr, "unknown argument: %s\n", argv[i]);
            return false;
        }
    }

    options.visible = std::min(options.visible, options.count);
    if (options.visible == 0) {
        std::fprintf(stderr, "visible count must be non-zero\n");
        return false;
    }
    return true;
}

hbn::render::RenderBackend renderBackend(const bgfx::RendererType::Enum backend) {
    switch (backend) {
    case bgfx::RendererType::Direct3D11:
        return hbn::render::RenderBackend::Direct3D11;
    case bgfx::RendererType::Vulkan:
        return hbn::render::RenderBackend::Vulkan;
    case bgfx::RendererType::Count:
        return hbn::render::RenderBackend::Auto;
    default:
        return hbn::render::RenderBackend::Unknown;
    }
}

hbg::asset::Mesh makeCubeMesh() {
    hbg::asset::Mesh mesh;
    mesh.name = "bench_cube";
    mesh.vertices.resize(8);
    mesh.vertices[0].position = hbg::Vec3(-0.5f, -0.5f, -0.5f);
    mesh.vertices[1].position = hbg::Vec3(0.5f, -0.5f, -0.5f);
    mesh.vertices[2].position = hbg::Vec3(0.5f, 0.5f, -0.5f);
    mesh.vertices[3].position = hbg::Vec3(-0.5f, 0.5f, -0.5f);
    mesh.vertices[4].position = hbg::Vec3(-0.5f, -0.5f, 0.5f);
    mesh.vertices[5].position = hbg::Vec3(0.5f, -0.5f, 0.5f);
    mesh.vertices[6].position = hbg::Vec3(0.5f, 0.5f, 0.5f);
    mesh.vertices[7].position = hbg::Vec3(-0.5f, 0.5f, 0.5f);
    mesh.indices = {0, 1, 2, 0, 2, 3, 4, 6, 5, 4, 7, 6, 0, 4, 5, 0, 5, 1,
                    3, 2, 6, 3, 6, 7, 0, 3, 7, 0, 7, 4, 1, 5, 6, 1, 6, 2};
    for (hbg::asset::MeshVertex& vertex : mesh.vertices) {
        vertex.tangent = hbg::Vec4(1.0f, 0.0f, 0.0f, 1.0f);
        vertex.texcoord0 = hbg::Vec2(0.5f, 0.5f);
        vertex.texcoord1 = hbg::Vec2(vertex.position.x + 0.5f, vertex.position.y + 0.5f);
    }
    mesh.hasTangents = true;
    mesh.hasUv0 = true;
    mesh.hasUv1 = true;
    mesh.bounds.min = hbg::Vec3(-0.5f, -0.5f, -0.5f);
    mesh.bounds.max = hbg::Vec3(0.5f, 0.5f, 0.5f);

    hbg::asset::SubMesh submesh;
    submesh.indexCount = static_cast<std::uint32_t>(mesh.indices.size());
    submesh.bounds = mesh.bounds;
    mesh.submeshes.push_back(submesh);
    return mesh;
}

void buildScene(hbg::render::RenderScene& scene, const std::uint16_t width,
                const std::uint16_t height) {
    scene.meshes.push_back(makeCubeMesh());
    scene.meshIds.push_back(1);

    hbg::asset::Material material;
    material.name = "default";
    scene.materials.push_back(std::move(material));
    scene.materialIds.push_back(1);
    scene.bounds = scene.meshes.front().bounds;

    hbg::render::Camera camera;
    camera.world = hbg::inverse(hbg::lookAtRH(
        hbg::Vec3(0.0f, 1.5f, 6.0f), hbg::Vec3(0.0f, 0.0f, 0.0f), hbg::Vec3(0.0f, 1.0f, 0.0f)));
    camera.yfov = 1.0f;
    camera.aspect = static_cast<float>(width) / static_cast<float>(height);
    camera.nearClip = 0.1f;
    camera.farClip = 100.0f;
    scene.cameras.push_back(camera);

    hbg::render::Light sun;
    sun.name = "sun";
    sun.type = hbg::render::LightType::Directional;
    sun.color = hbg::Vec3(1.0f, 0.95f, 0.9f);
    sun.intensity = 4.0f;
    sun.castShadows = true;
    sun.shadowConfigured = true;
    sun.world = hbg::Mat4::identity();
    scene.lights.push_back(sun);
}

hbg::Mat4 staticBenchTransform(const std::uint32_t index, const std::uint32_t visible) {
    hbg::Mat4 matrix = hbg::Mat4::identity();
    matrix.values[0] = 0.03f;
    matrix.values[5] = 0.03f;
    matrix.values[10] = 0.03f;
    if (index >= visible) {
        matrix.values[14] = 500.0f;
        return matrix;
    }

    constexpr std::uint32_t kColumns = 400;
    const std::uint32_t rows = (visible + kColumns - 1u) / kColumns;
    const std::uint32_t column = index % kColumns;
    const std::uint32_t row = index / kColumns;
    matrix.values[12] =
        (static_cast<float>(column) - static_cast<float>(kColumns - 1u) * 0.5f) * 0.05f;
    matrix.values[13] =
        (static_cast<float>(row) - static_cast<float>(rows - 1u) * 0.5f) * 0.05f - 1.5f;
    matrix.values[14] = -6.0f;
    return matrix;
}

bool buildWorld(hbn::World& world, const std::uint32_t count, const std::uint32_t visible,
                std::string* error) {
    try {
        entt::registry& registry = world.registry();
        registry.storage<hbn::components::LocalToWorld>().reserve(count);
        registry.storage<hbn::components::RenderBounds>().reserve(count);
        registry.storage<hbn::components::MaterialMeshInfo>().reserve(count);
        registry.storage<hbn::components::RenderFilterSettings>().reserve(count);

        hbn::components::RenderFilterSettings filter;
        filter.motionMode = hbn::components::MotionVectorGenerationMode::Camera;

        hbg::Bounds localBounds;
        localBounds.min = hbg::Vec3(-0.5f, -0.5f, -0.5f);
        localBounds.max = hbg::Vec3(0.5f, 0.5f, 0.5f);

        for (std::uint32_t index = 0; index < count; ++index) {
            const entt::entity entity = registry.create();
            hbn::components::LocalToWorld transform;
            transform.value = staticBenchTransform(index, visible);
            registry.emplace<hbn::components::LocalToWorld>(entity, transform);

            hbn::components::RenderBounds bounds;
            bounds.value = hbg::transformBounds(transform.value, localBounds);
            registry.emplace<hbn::components::RenderBounds>(entity, bounds);
            registry.emplace<hbn::components::MaterialMeshInfo>(
                entity, hbn::components::MaterialMeshInfo::fromArrayIndices(0, 0));
            registry.emplace<hbn::components::RenderFilterSettings>(entity, filter);
        }
    } catch (const std::exception& exception) {
        if (error != nullptr) {
            *error = std::string("static benchmark world allocation failed: ") + exception.what();
        }
        return false;
    }
    return true;
}

double milliseconds(std::chrono::steady_clock::time_point begin,
                    std::chrono::steady_clock::time_point end) {
    return std::chrono::duration<double, std::milli>(end - begin).count();
}

#if defined(HBN_STATIC_BENCH_HAS_UI)
constexpr std::string_view kCompositeUiDocument = R"(
<rml>
<head>
    <style>
        body { font-family: SegoeUI; font-size: 24px; color: #202020; background: transparent; }
        #panel { display: block; width: 560px; height: 280px; margin: 40px; padding: 24px; background: #ffffff; border: 2px #305080; transform: translate(8px, 6px); filter: opacity(0.6); }
        #title { display: block; font-size: 32px; margin-bottom: 16px; }
    </style>
</head>
<body>
    <div id="panel">
        <div id="title">Hobi composite 1080p</div>
        <div>1M static scene plus RmlUi overlay.</div>
        <img id="pixel" src="ui_pixel.png" width="32px" height="32px"/>
    </div>
</body>
</rml>)";

std::string compositeFont() {
    if (std::filesystem::exists("C:/Windows/Fonts/segoeui.ttf")) {
        return "C:/Windows/Fonts/segoeui.ttf";
    }
    if (std::filesystem::exists("C:/Windows/Fonts/arial.ttf")) {
        return "C:/Windows/Fonts/arial.ttf";
    }
    return {};
}
#endif

int shutdownFailure(hbn::render::RenderDevice& device, hbn::render::EcsBridge& bridge,
                    hbg::Window& window, const char* message) {
    std::fprintf(stderr, "%s\n", message);
    device.setDrawSource(nullptr);
    bridge.shutdown();
    device.shutdown();
    window.shutdown();
    hbg::log::shutdown();
    return 1;
}

} // namespace

int main(int argc, char** argv) {
    hbg::log::init();

    Options options;
    if (!parseOptions(argc, argv, options)) {
        hbg::log::shutdown();
        return 2;
    }

    hbg::WindowDesc windowDesc;
    windowDesc.width = options.width;
    windowDesc.height = options.height;
    windowDesc.title = "hobi_new static benchmark";
    windowDesc.resizable = false;

    hbg::Window window;
    if (!window.init(windowDesc)) {
        hbg::log::shutdown();
        std::fprintf(stderr, "window initialization failed\n");
        return kDeviceUnavailable;
    }

#if defined(HBN_ECS_HAS_WINDOW_GLFW_HANDLE)
    if (window.glfwWindow() == nullptr) {
        window.shutdown();
        hbg::log::shutdown();
        std::fprintf(stderr, "window GLFW handle is unavailable\n");
        return 1;
    }
#endif

    const std::uint16_t width = static_cast<std::uint16_t>(window.width());
    const std::uint16_t height = static_cast<std::uint16_t>(window.height());
    hbg::render::RenderScene scene;
    buildScene(scene, width, height);

    hbn::render::RenderDeviceConfig deviceConfig;
    deviceConfig.nativeWindow = window.nativeHandle();
    deviceConfig.width = width;
    deviceConfig.height = height;
    deviceConfig.backend = renderBackend(options.backend);
    deviceConfig.vsync = false;

    hbn::render::RenderDevice device;
    std::string error;
    if (!device.initialize(deviceConfig, scene, &error)) {
        const hbn::render::RenderInitStage stage = device.initializationStage();
        device.shutdown();
        window.shutdown();
        hbg::log::shutdown();
        if (stage == hbn::render::RenderInitStage::Device && !options.requireDevice) {
            std::fprintf(stderr, "render device unavailable: %s\n", error.c_str());
            return kDeviceUnavailable;
        }
        std::fprintf(stderr, "render initialization failed: %s\n", error.c_str());
        return 1;
    }
    device.setShadowsEnabled(false);

    hbn::World world;
    hbn::render::EcsBridge bridge;

    const auto worldBegin = std::chrono::steady_clock::now();
    if (!buildWorld(world, options.count, options.visible, &error)) {
        return shutdownFailure(device, bridge, window, error.c_str());
    }
    const auto worldEnd = std::chrono::steady_clock::now();

    hbn::render::EcsBridgeConfig bridgeConfig;
    bridgeConfig.maxEntitiesPerBatch = options.batch;
    bridgeConfig.allocatorBytes = 512ull << 20;
    bridgeConfig.initialInstanceBytes = 128ull << 20;
    bridgeConfig.maxInstanceBytes = 512ull << 20;
    bridgeConfig.copyChunkBytes = 8u << 20;

    const auto bridgeBegin = std::chrono::steady_clock::now();
    if (!bridge.initializeWithResources(device.resources(), bridgeConfig, &error)) {
        return shutdownFailure(device, bridge, window, error.c_str());
    }
    bridge.setRenderScene(&scene);
    const auto bridgeEnd = std::chrono::steady_clock::now();

    const auto updateBegin = std::chrono::steady_clock::now();
    if (!bridge.update(world, &error)) {
        return shutdownFailure(device, bridge, window, error.c_str());
    }
    const auto updateEnd = std::chrono::steady_clock::now();

    const hbg::render::EcsDrawSource* source = bridge.drawSource();
    if (source == nullptr) {
        return shutdownFailure(device, bridge, window, "benchmark did not expose a draw source");
    }
    device.setDrawSource(source);

    const hbn::render::EcsBridgeStats bridgeStats = bridge.stats();
    if (bridgeStats.liveEntities != options.count) {
        return shutdownFailure(device, bridge, window,
                               "benchmark extraction did not expose every entity");
    }
    if (bridgeStats.batches == 0) {
        return shutdownFailure(device, bridge, window, "benchmark produced no batches");
    }

#if defined(HBN_STATIC_BENCH_HAS_UI)
    hbn::ui::UiService ui;
    bool uiReady = false;
    if (options.uiDocuments > 0) {
        const std::filesystem::path fixtureRoot(HBN_STATIC_BENCH_UI_FIXTURE_DIR);
        hbn::ui::UiConfig uiConfig;
        uiConfig.root = fixtureRoot.string();
        uiConfig.width = width;
        uiConfig.height = height;
        uiConfig.font = compositeFont();
        if (!ui.initialize(uiConfig, &error)) {
            return shutdownFailure(device, bridge, window, error.c_str());
        }
        if (!ui.attachRenderDevice(device, &error)) {
            ui.shutdown();
            return shutdownFailure(device, bridge, window, error.c_str());
        }
        for (std::uint32_t document = 0; document < options.uiDocuments; ++document) {
            if (ui.loadDocumentFromMemory(kCompositeUiDocument, "composite_ui.rml", true, &error) ==
                0) {
                ui.detachRenderDevice();
                ui.shutdown();
                return shutdownFailure(device, bridge, window, error.c_str());
            }
        }
        uiReady = true;
    }
#else
    if (options.uiDocuments > 0) {
        std::fprintf(stderr, "--ui-documents requires a build with HBN_ENABLE_UI\n");
        return shutdownFailure(device, bridge, window, "UI is unavailable");
    }
#endif

    const auto shutdownAfterUi = [&](const char* message) {
#if defined(HBN_STATIC_BENCH_HAS_UI)
        if (uiReady) {
            ui.detachRenderDevice();
            ui.shutdown();
        }
#endif
        return shutdownFailure(device, bridge, window, message);
    };

    for (std::uint32_t frame = 0; frame < options.warmup; ++frame) {
#if defined(HBN_STATIC_BENCH_HAS_UI)
        if (uiReady) {
            ui.update(1.0 / 60.0);
        }
#endif
        if (!device.render(scene, options.width, options.height, static_cast<float>(frame) / 60.0f,
                           &error)) {
            return shutdownAfterUi(error.c_str());
        }
        window.pollEvents();
    }

    std::vector<double> frameTimes;
    frameTimes.reserve(options.frames);
    std::vector<double> gpuSamples;
    gpuSamples.reserve(options.frames);
    for (std::uint32_t frame = 0; frame < options.frames; ++frame) {
        const auto begin = std::chrono::steady_clock::now();
#if defined(HBN_STATIC_BENCH_HAS_UI)
        if (uiReady) {
            ui.update(1.0 / 60.0);
        }
#endif
        if (!device.render(scene, options.width, options.height,
                           static_cast<float>(options.warmup + frame) / 60.0f, &error)) {
            return shutdownAfterUi(error.c_str());
        }
        const auto end = std::chrono::steady_clock::now();
        frameTimes.push_back(milliseconds(begin, end));
        const bgfx::Stats* frameStats = bgfx::getStats();
        if (frameStats != nullptr && frameStats->gpuTimerFreq > 0 &&
            frameStats->gpuTimeEnd > frameStats->gpuTimeBegin) {
            const double frameGpuMs =
                static_cast<double>(frameStats->gpuTimeEnd - frameStats->gpuTimeBegin) * 1000.0 /
                static_cast<double>(frameStats->gpuTimerFreq);
            if (frameGpuMs > 0.0) {
                gpuSamples.push_back(frameGpuMs);
            }
        }
        window.pollEvents();
    }

#if defined(HBN_STATIC_BENCH_HAS_UI)
    if (uiReady) {
        const hbn::render::UiFrameStats& uiStats = device.uiRenderer().lastFrameStats();
        const std::uint32_t expectedLayers = options.uiDocuments;
        if (uiStats.drawCalls == 0 || uiStats.vertices == 0 ||
            uiStats.layerPushes < expectedLayers || uiStats.layerComposites < expectedLayers) {
            return shutdownAfterUi("UI overlay was not rendered by the composite benchmark");
        }
    }
#endif

    const hbn::render::RenderFrameStats& stats = device.lastFrameStats();
    const bgfx::Stats* bgfxStats = bgfx::getStats();
    if (bgfxStats == nullptr || bgfxStats->numDraw == 0) {
        return shutdownAfterUi("benchmark produced no draw calls");
    }
    const std::uint64_t minimumVisible =
        static_cast<std::uint64_t>(options.visible) - options.visible * 2u / 100u;
    if (!stats.ecsDrawSource || stats.ecsDrawCommands == 0 || stats.ecsCompactedInstances == 0 ||
        stats.opaqueInstances < minimumVisible ||
        (options.count > options.visible && stats.opaqueInstances >= options.count)) {
        std::fprintf(stderr,
                     "benchmark culling: opaque=%llu minimum=%llu count=%u source=%d "
                     "commands=%u ranges=%u\n",
                     static_cast<unsigned long long>(stats.opaqueInstances),
                     static_cast<unsigned long long>(minimumVisible), options.count,
                     stats.ecsDrawSource ? 1 : 0, stats.ecsDrawCommands, stats.ecsDrawRanges);
        return shutdownAfterUi("benchmark did not cull far static instances");
    }

    std::sort(frameTimes.begin(), frameTimes.end());
    const double medianMs = frameTimes[frameTimes.size() / 2];
    std::sort(gpuSamples.begin(), gpuSamples.end());
    double medianGpuMs = 0.0;
    double p95GpuMs = 0.0;
    if (!gpuSamples.empty()) {
        medianGpuMs = gpuSamples[gpuSamples.size() / 2];
        const std::size_t gpuP95Index =
            std::min(gpuSamples.size() - 1,
                     static_cast<std::size_t>((gpuSamples.size() * 95u + 99u) / 100u - 1u));
        p95GpuMs = gpuSamples[gpuP95Index];
    }
#if defined(HBN_STATIC_BENCH_HAS_UI)
    if (uiReady && gpuSamples.empty()) {
        return shutdownAfterUi("composite GPU timing produced no samples");
    }
#endif
    const double p95Index = static_cast<double>(frameTimes.size() * 95u + 99u) / 100.0 - 1.0;
    const std::size_t p95 =
        std::min(frameTimes.size() - 1, static_cast<std::size_t>(std::max(0.0, p95Index)));
    double totalMs = 0.0;
    for (const double value : frameTimes) {
        totalMs += value;
    }
    const double averageMs = totalMs / static_cast<double>(frameTimes.size());
    const double cpuSubmitMs = bgfxStats->cpuTimerFreq > 0
                                   ? static_cast<double>(bgfxStats->cpuTimeFrame) * 1000.0 /
                                         static_cast<double>(bgfxStats->cpuTimerFreq)
                                   : 0.0;
    double gpuMs = bgfxStats->gpuTimerFreq > 0
                       ? static_cast<double>(bgfxStats->gpuTimeEnd - bgfxStats->gpuTimeBegin) *
                             1000.0 / static_cast<double>(bgfxStats->gpuTimerFreq)
                       : 0.0;
    if (gpuMs <= 0.0 && bgfxStats->latencyGpu > 0) {
        gpuMs = static_cast<double>(bgfxStats->latencyGpu) / 1000000.0;
    }

    std::uint32_t uiDrawCalls = 0;
    std::uint32_t uiLayers = 0;
#if defined(HBN_STATIC_BENCH_HAS_UI)
    if (uiReady) {
        const hbn::render::UiFrameStats& uiStats = device.uiRenderer().lastFrameStats();
        uiDrawCalls = uiStats.drawCalls;
        uiLayers = uiStats.layerComposites;
    }
#endif

    std::printf("static bench: backend=%s resolution=%ux%u count=%u visible=%u batch=%u "
                "frames=%u world_ms=%.3f bridge_ms=%.3f update_ms=%.3f live=%zu batches=%zu "
                "slots_written=%zu bytes_written=%zu opaque=%llu draws=%u commands=%u ranges=%u "
                "compacted=%u gpu_compaction=%d gpu_compaction_instances=%u cpu_submit_ms=%.3f "
                "gpu_ms=%.3f gpu_median_ms=%.3f gpu_p95_ms=%.3f gpu_samples=%zu avg_ms=%.3f "
                "median_ms=%.3f p95_ms=%.3f fps=%.1f ui_documents=%u ui_draws=%u ui_layers=%u "
                "gpu_mem=%llu\n",
                device.backendName(), options.width, options.height, options.count, options.visible,
                options.batch, options.frames, milliseconds(worldBegin, worldEnd),
                milliseconds(bridgeBegin, bridgeEnd), milliseconds(updateBegin, updateEnd),
                bridgeStats.liveEntities, bridgeStats.batches, bridgeStats.slotsWritten,
                bridgeStats.bytesWritten, static_cast<unsigned long long>(stats.opaqueInstances),
                bgfxStats->numDraw, stats.ecsDrawCommands, stats.ecsDrawRanges,
                stats.ecsCompactedInstances, stats.ecsGpuCompaction ? 1 : 0,
                stats.ecsGpuCompactionInstances, cpuSubmitMs, gpuMs, medianGpuMs, p95GpuMs,
                gpuSamples.size(), averageMs, medianMs, frameTimes[p95],
                averageMs > 0.0 ? 1000.0 / averageMs : 0.0, options.uiDocuments, uiDrawCalls,
                uiLayers, static_cast<unsigned long long>(bgfxStats->gpuMemoryUsed));

    const bool overBudget =
        options.budgetMs > 0.0 &&
        (medianMs > options.budgetMs || (medianGpuMs > 0.0 && medianGpuMs > options.budgetMs));
#if defined(HBN_STATIC_BENCH_HAS_UI)
    if (uiReady) {
        ui.detachRenderDevice();
        ui.shutdown();
    }
#endif
    device.setDrawSource(nullptr);
    bridge.shutdown();
    device.shutdown();
    window.shutdown();
    hbg::log::shutdown();
    if (overBudget) {
        std::fprintf(stderr, "benchmark median cpu %.3f ms / gpu %.3f ms exceeds budget %.3f ms\n",
                     medianMs, medianGpuMs, options.budgetMs);
        return 1;
    }
    return 0;
}
