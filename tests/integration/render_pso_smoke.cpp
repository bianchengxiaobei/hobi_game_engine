#include <hbn/render/render_device.hpp>

#include "app/window.h"
#include "core/log.h"
#include "render/scene/render_scene.h"

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

namespace {

constexpr int kDeviceUnavailable = 77;

bool parseBackend(const std::string_view value, hbn::render::RenderBackend& backend) {
    if (value == "d3d11") {
        backend = hbn::render::RenderBackend::Direct3D11;
        return true;
    }
    if (value == "vulkan") {
        backend = hbn::render::RenderBackend::Vulkan;
        return true;
    }
    return false;
}

int fail(const char* message) {
    std::fprintf(stderr, "%s\n", message);
    return 1;
}

std::filesystem::path cacheRoot(const hbn::render::RenderBackend backend) {
    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    const char* name = backend == hbn::render::RenderBackend::Vulkan ? "vulkan" : "d3d11";
    return std::filesystem::temp_directory_path() /
           (std::string("hbn_pso_smoke_") + name + "_" + std::to_string(stamp));
}

std::size_t cacheFileCount(const std::filesystem::path& root) {
    std::error_code error;
    if (!std::filesystem::exists(root, error) || error) {
        return 0;
    }
    std::size_t count = 0;
    for (std::filesystem::recursive_directory_iterator iterator(root, error), end;
         !error && iterator != end; iterator.increment(error)) {
        std::error_code typeError;
        if (iterator->is_regular_file(typeError) && !typeError &&
            iterator->path().extension() == ".bin") {
            ++count;
        }
    }
    return count;
}

std::filesystem::path firstCacheFile(const std::filesystem::path& root) {
    std::error_code error;
    if (!std::filesystem::exists(root, error) || error) {
        return {};
    }
    for (std::filesystem::recursive_directory_iterator iterator(root, error), end;
         !error && iterator != end; iterator.increment(error)) {
        std::error_code typeError;
        if (iterator->is_regular_file(typeError) && !typeError &&
            iterator->path().extension() == ".bin") {
            return iterator->path();
        }
    }
    return {};
}

hbn::render::RenderDeviceConfig makeConfig(const hbg::Window& window,
                                           const hbn::render::RenderBackend backend,
                                           const std::filesystem::path& directory,
                                           const std::string_view version = "1") {
    hbn::render::RenderDeviceConfig config;
    config.nativeWindow = window.nativeHandle();
    config.width = static_cast<std::uint16_t>(window.width());
    config.height = static_cast<std::uint16_t>(window.height());
    config.backend = backend;
    config.vsync = false;
    config.psoCacheDirectory = directory.string();
    config.psoCacheVersion = version;
    return config;
}

int renderFrames(hbn::render::RenderDevice& device, const hbg::render::RenderScene& scene,
                 const hbg::Window& window) {
    std::string error;
    for (int frame = 0; frame < 3; ++frame) {
        if (!device.render(scene, static_cast<std::uint16_t>(window.width()),
                           static_cast<std::uint16_t>(window.height()),
                           static_cast<float>(frame) / 60.0f, &error)) {
            std::fprintf(stderr, "render failed: %s\n", error.c_str());
            return 1;
        }
    }
    return 0;
}

int runD3d11(const hbg::Window& window, const hbg::render::RenderScene& scene,
             const std::filesystem::path& root) {
    hbn::render::RenderDevice device;
    std::string error;
    if (!device.initialize(makeConfig(window, hbn::render::RenderBackend::Direct3D11, root), scene,
                           &error)) {
        if (device.initializationStage() == hbn::render::RenderInitStage::Device) {
            return kDeviceUnavailable;
        }
        std::fprintf(stderr, "D3D11 initialization failed: %s\n", error.c_str());
        return 1;
    }

    if (renderFrames(device, scene, window) != 0) {
        device.shutdown();
        return 1;
    }

    const hbn::render::PsoCacheStats& stats = device.psoCacheStats();
    if (stats.supported || stats.enabled) {
        device.shutdown();
        return fail("D3D11 reported PSO cache support");
    }
    if (!device.clearPsoCache(&error)) {
        if (error != "PSO cache is not supported by this backend") {
            device.shutdown();
            return fail("D3D11 clear PSO cache returned an unexpected error");
        }
    } else {
        device.shutdown();
        return fail("D3D11 clear PSO cache unexpectedly succeeded");
    }
    if (cacheFileCount(root) != 0) {
        device.shutdown();
        return fail("D3D11 created PSO cache files");
    }

    std::printf("pso d3d11: supported=0 warmupMs=%.3f\n", stats.warmupMs);
    device.shutdown();
    return 0;
}

int runVulkan(const hbg::Window& window, const hbg::render::RenderScene& scene,
              const std::filesystem::path& root) {
    std::string error;
    {
        hbn::render::RenderDevice device;
        if (!device.initialize(makeConfig(window, hbn::render::RenderBackend::Vulkan, root), scene,
                               &error)) {
            if (device.initializationStage() == hbn::render::RenderInitStage::Device) {
                return kDeviceUnavailable;
            }
            std::fprintf(stderr, "Vulkan initialization failed: %s\n", error.c_str());
            return 1;
        }
        if (renderFrames(device, scene, window) != 0) {
            device.shutdown();
            return 1;
        }

        const hbn::render::PsoCacheStats& stats = device.psoCacheStats();
        if (!stats.supported || !stats.enabled) {
            device.shutdown();
            return fail("Vulkan did not enable PSO cache");
        }
        if (!device.setPsoCacheEnabled(false, &error) || device.psoCacheStats().enabled) {
            device.shutdown();
            return fail("Vulkan did not disable PSO cache");
        }
        if (!device.setPsoCacheEnabled(true, &error) || !device.psoCacheStats().enabled) {
            device.shutdown();
            return fail("Vulkan did not re-enable PSO cache");
        }
        if (!device.clearPsoCache(&error)) {
            std::fprintf(stderr, "clear PSO cache failed: %s\n", error.c_str());
            device.shutdown();
            return 1;
        }
        if (cacheFileCount(root) != 0) {
            device.shutdown();
            return fail("clearPsoCache left PSO cache files behind");
        }
        device.shutdown();
    }

    hbn::render::PsoCacheStats coldStats;
    {
        hbn::render::RenderDevice device;
        if (!device.initialize(makeConfig(window, hbn::render::RenderBackend::Vulkan, root), scene,
                               &error)) {
            std::fprintf(stderr, "Vulkan cold initialization failed: %s\n", error.c_str());
            return 1;
        }
        if (renderFrames(device, scene, window) != 0) {
            device.shutdown();
            return 1;
        }
        coldStats = device.psoCacheStats();
        if (cacheFileCount(root) == 0) {
            device.shutdown();
            return fail("Vulkan did not write PSO cache files");
        }
        device.shutdown();
    }

    hbn::render::PsoCacheStats warmStats;
    {
        hbn::render::RenderDevice device;
        if (!device.initialize(makeConfig(window, hbn::render::RenderBackend::Vulkan, root), scene,
                               &error)) {
            std::fprintf(stderr, "Vulkan warm initialization failed: %s\n", error.c_str());
            return 1;
        }
        if (renderFrames(device, scene, window) != 0) {
            device.shutdown();
            return 1;
        }
        warmStats = device.psoCacheStats();
        if (warmStats.hits == 0) {
            device.shutdown();
            return fail("Vulkan did not read PSO cache entries on the second run");
        }
        device.shutdown();
    }

    const std::filesystem::path corrupt = firstCacheFile(root);
    if (corrupt.empty()) {
        return fail("Vulkan PSO cache file disappeared before corruption test");
    }
    {
        std::error_code truncateError;
        std::filesystem::resize_file(corrupt, 3, truncateError);
        if (truncateError) {
            return fail("failed to truncate PSO cache entry");
        }
    }

    {
        hbn::render::RenderDevice device;
        if (!device.initialize(makeConfig(window, hbn::render::RenderBackend::Vulkan, root), scene,
                               &error)) {
            std::fprintf(stderr, "Vulkan corrupt-cache initialization failed: %s\n", error.c_str());
            return 1;
        }
        if (renderFrames(device, scene, window) != 0) {
            device.shutdown();
            return 1;
        }
        if (device.psoCacheStats().misses == 0) {
            device.shutdown();
            return fail("corrupt PSO cache did not report a miss");
        }
        if (!device.clearPsoCache(&error)) {
            device.shutdown();
            return fail("clear after corrupt cache failed");
        }
        device.shutdown();
    }

    hbn::render::PsoCacheStats versionStats;
    {
        hbn::render::RenderDevice device;
        if (!device.initialize(
                makeConfig(window, hbn::render::RenderBackend::Vulkan, root, "2"), scene, &error)) {
            std::fprintf(stderr, "Vulkan versioned-cache initialization failed: %s\n",
                         error.c_str());
            return 1;
        }
        if (renderFrames(device, scene, window) != 0) {
            device.shutdown();
            return 1;
        }
        versionStats = device.psoCacheStats();
        if (versionStats.hits != 0 || cacheFileCount(root) == 0) {
            device.shutdown();
            return fail("PSO cache version change did not invalidate old entries");
        }
        device.shutdown();
    }

    std::printf("pso vulkan: coldMisses=%llu warmHits=%llu warmMisses=%llu versionHits=%llu\n",
                static_cast<unsigned long long>(coldStats.misses),
                static_cast<unsigned long long>(warmStats.hits),
                static_cast<unsigned long long>(warmStats.misses),
                static_cast<unsigned long long>(versionStats.hits));
    return 0;
}

} // namespace

int main(int argc, char** argv) {
    hbn::render::RenderBackend backend = hbn::render::RenderBackend::Direct3D11;
    for (int index = 1; index < argc; ++index) {
        const std::string_view argument(argv[index]);
        if (argument.starts_with("--backend=")) {
            if (!parseBackend(argument.substr(10), backend)) {
                return fail("unknown backend");
            }
        }
    }

    hbg::log::init();
    hbg::Window window;
    hbg::WindowDesc windowDesc;
    windowDesc.width = 320;
    windowDesc.height = 240;
    windowDesc.title = "hobi_new render PSO smoke";
    windowDesc.resizable = false;
    if (!window.init(windowDesc)) {
        hbg::log::shutdown();
        std::fprintf(stderr, "window initialization failed\n");
        return kDeviceUnavailable;
    }

    hbg::render::RenderScene scene;
    hbg::render::Camera camera;
    camera.name = "pso-camera";
    camera.world = hbg::inverse(hbg::lookAtRH(hbg::Vec3{0.0f, 0.0f, 3.0f},
                                              hbg::Vec3{0.0f, 0.0f, 0.0f},
                                              hbg::Vec3{0.0f, 1.0f, 0.0f}));
    camera.aspect = static_cast<float>(window.width()) / static_cast<float>(window.height());
    camera.clearColor = {0.1f, 0.2f, 0.3f, 1.0f};
    scene.cameras.push_back(camera);
    scene.recomputeBounds();

    const std::filesystem::path root = cacheRoot(backend);
    std::error_code removeError;
    std::filesystem::remove_all(root, removeError);

    const int result = backend == hbn::render::RenderBackend::Vulkan
                           ? runVulkan(window, scene, root)
                           : runD3d11(window, scene, root);

    std::filesystem::remove_all(root, removeError);
    window.shutdown();
    hbg::log::shutdown();
    return result;
}
