#include <hbn/app/frame_loop.hpp>

#include <cstdio>
#include <string>

namespace {
constexpr int kUnavailable = 77;
}

int main() {
    hbn::World world;
    hbn::app::FrameLoop loop(world);
    hbn::app::FrameLoopConfig config;
    config.headless = false;
    config.maxFrames = 2;
    config.window.width = 320;
    config.window.height = 180;
    config.window.title = "hobi_new app smoke";
    config.window.visible = false;

    std::string error;
    if (!loop.initialize(config, &error)) {
        std::fprintf(stderr, "app smoke: unavailable: %s\n", error.c_str());
        return kUnavailable;
    }
    if (!loop.inputSnapshot().available) {
        std::fprintf(stderr, "app smoke: input snapshot unavailable\n");
        return 1;
    }

    if (loop.run() != 0) {
        std::fprintf(stderr, "app smoke: loop failed\n");
        return 2;
    }
    if (loop.time().frameIndex() != 2) {
        std::fprintf(stderr, "app smoke: frame count is wrong\n");
        return 3;
    }
    if (!loop.inputSnapshot().available) {
        std::fprintf(stderr, "app smoke: input snapshot disappeared\n");
        return 4;
    }

    std::puts("app window smoke: ok");
    return 0;
}
