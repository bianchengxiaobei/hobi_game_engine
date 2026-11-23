#include <hbn/platform/platform.hpp>

#include <cstdio>
#include <cstdlib>
#include <cstring>

int main(int argc, char** argv) {
    bool headless = false;
    int frames = 1;

    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--headless") == 0) {
            headless = true;
        } else if (std::strncmp(argv[i], "--frames=", 9) == 0) {
            frames = std::atoi(argv[i] + 9);
        }
    }

    hbn::platform::PlatformConfig config;
    config.headless = headless;
    config.window.width = 320;
    config.window.height = 180;
    config.window.title = "hobi_new platform smoke";

    hbn::platform::Platform platform;
    const hbn::Result<void> initialized = platform.initialize(config);
    if (!initialized) {
        std::fprintf(stderr, "platform init failed: %s\n", initialized.error().c_str());
        return 1;
    }

    if (headless) {
        if (platform.services().window != nullptr) {
            std::fprintf(stderr, "headless mode created a window\n");
            return 2;
        }
        if (platform.services().files == nullptr) {
            std::fprintf(stderr, "file system unavailable\n");
            return 3;
        }
        platform.shutdown();
        return 0;
    }

    hbn::platform::IWindow* window = platform.services().window;
    if (window == nullptr) {
        std::fprintf(stderr, "window unavailable\n");
        return 4;
    }

    for (int i = 0; i < frames; ++i) {
        if (!window->pollEvents()) {
            break;
        }
    }

    platform.shutdown();
    return 0;
}
