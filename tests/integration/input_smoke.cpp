#include <hbn/input/input.hpp>
#include <hbn/platform/platform.hpp>

#include <cstdio>

namespace {
constexpr int kUnavailable = 77;
}

int main() {
    hbn::platform::PlatformConfig config;
    config.window.width = 320;
    config.window.height = 180;
    config.window.title = "hobi_new input smoke";
    config.window.visible = false;

    hbn::platform::Platform platform;
    const hbn::Result<void> initialized = platform.initialize(config);
    if (!initialized) {
        std::fprintf(stderr, "input smoke: platform unavailable: %s\n",
                     initialized.error().c_str());
        return kUnavailable;
    }

    hbn::platform::IWindow* window = platform.services().window;
    if (window == nullptr) {
        std::fprintf(stderr, "input smoke: window unavailable\n");
        return kUnavailable;
    }

    hbn::InputService input;
    std::string error;
    if (!input.initialize(window->inputHandle(), &error)) {
        std::fprintf(stderr, "input smoke: input unavailable: %s\n", error.c_str());
        return kUnavailable;
    }

    input.update(0.0);
    const hbn::InputSnapshot snapshot = input.snapshot();
    if (!snapshot.available) {
        std::fprintf(stderr, "input smoke: snapshot unavailable\n");
        return 1;
    }

    input.shutdown();
    platform.shutdown();
    std::puts("input smoke: ok");
    return 0;
}
