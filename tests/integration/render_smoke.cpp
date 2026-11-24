#include "app/window.h"
#include "core/log.h"
#include "gfx/device.h"

#include <bgfx/bgfx.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string_view>

namespace {

constexpr int kDeviceUnavailable = 77;

struct Options {
    bgfx::RendererType::Enum backend = bgfx::RendererType::Count;
    int frames = 1;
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

bool parseOptions(int argc, char** argv, Options& options) {
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--require-device") == 0) {
            options.requireDevice = true;
        } else if (std::strncmp(argv[i], "--backend=", 10) == 0) {
            if (!parseBackend(std::string_view(argv[i] + 10), options.backend)) {
                std::fprintf(stderr, "unknown backend: %s\n", argv[i] + 10);
                return false;
            }
        } else if (std::strncmp(argv[i], "--frames=", 9) == 0) {
            options.frames = std::atoi(argv[i] + 9);
            if (options.frames < 1) {
                options.frames = 1;
            }
        } else {
            std::fprintf(stderr, "unknown argument: %s\n", argv[i]);
            return false;
        }
    }
    return true;
}

int deviceUnavailable(const char* reason) {
    std::fprintf(stderr, "render device unavailable: %s\n", reason);
    hbg::log::shutdown();
    return kDeviceUnavailable;
}

} // namespace

int main(int argc, char** argv) {
    hbg::log::init();

    Options options;
    if (!parseOptions(argc, argv, options)) {
        hbg::log::shutdown();
        return 1;
    }

    hbg::WindowDesc windowDesc;
    windowDesc.width = 640;
    windowDesc.height = 360;
    windowDesc.title = "hobi_new render smoke";
    windowDesc.resizable = false;

    hbg::Window window;
    if (!window.init(windowDesc)) {
        return deviceUnavailable("window initialization failed");
    }

#if defined(HBN_ECS_HAS_WINDOW_GLFW_HANDLE)
    if (window.glfwWindow() == nullptr) {
        window.shutdown();
        std::fprintf(stderr, "window GLFW handle is unavailable\n");
        return 1;
    }
#endif

    hbg::gfx::DeviceDesc deviceDesc;
    deviceDesc.backend = options.backend;
    deviceDesc.nativeWindow = window.nativeHandle();
    deviceDesc.width = static_cast<uint16_t>(window.width());
    deviceDesc.height = static_cast<uint16_t>(window.height());
    deviceDesc.vsync = false;

    hbg::gfx::Device device;
    if (!device.init(deviceDesc)) {
        window.shutdown();
        if (options.requireDevice) {
            std::fprintf(stderr, "render device initialization failed\n");
            return 1;
        }
        return deviceUnavailable("device initialization failed");
    }

    const bgfx::Caps* caps = device.caps();
    if (caps == nullptr) {
        device.shutdown();
        window.shutdown();
        std::fprintf(stderr, "render device returned no capabilities\n");
        return 1;
    }

    if (options.backend != bgfx::RendererType::Count && caps->rendererType != options.backend) {
        device.shutdown();
        window.shutdown();
        std::fprintf(stderr, "backend mismatch: requested %s, got %s\n",
                     bgfx::getRendererName(options.backend),
                     bgfx::getRendererName(caps->rendererType));
        return 1;
    }

    std::printf("render smoke: backend=%s %ux%u\n", bgfx::getRendererName(caps->rendererType),
                static_cast<unsigned>(window.width()), static_cast<unsigned>(window.height()));

    for (int frame = 0; frame < options.frames; ++frame) {
        bgfx::setViewRect(0, 0, 0, static_cast<uint16_t>(window.width()),
                          static_cast<uint16_t>(window.height()));
        bgfx::setViewClear(0, BGFX_CLEAR_COLOR | BGFX_CLEAR_DEPTH, 0x2a6f97ff, 1.0f, 0);
        bgfx::touch(0);
        bgfx::frame();
        window.pollEvents();
    }

    device.shutdown();
    window.shutdown();
    hbg::log::shutdown();
    return 0;
}
