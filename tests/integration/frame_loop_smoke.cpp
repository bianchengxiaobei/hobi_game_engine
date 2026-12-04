#include <hbn/app/frame_loop.hpp>

#include <cmath>
#include <cstdio>
#include <string_view>
#include <vector>

int main() {
    hbn::World world;
    std::vector<hbn::FramePhase> phases;
    for (std::size_t index = 0; index < hbn::kFramePhaseCount; ++index) {
        const auto phase = static_cast<hbn::FramePhase>(index);
        world.scheduler().add(phase, hbn::framePhaseName(phase), {}, 0,
                              [&phases, phase](hbn::World&, float) { phases.push_back(phase); });
    }

    hbn::app::FrameLoop loop(world);
    hbn::app::FrameLoopConfig config;
    config.headless = true;
    config.maxFrames = 3;
    std::string error;
    if (!loop.initialize(config, &error)) {
        std::fprintf(stderr, "frame loop init failed: %s\n", error.c_str());
        return 1;
    }

    int presented = 0;
    int preFrameCount = 0;
    int postFrameCount = 0;
    std::vector<int> frameOrder;
    loop.setPresentCallback([&presented] { ++presented; });
    loop.setPreFrameCallback([&preFrameCount, &frameOrder] {
        ++preFrameCount;
        frameOrder.push_back(0);
    });
    loop.setPostFrameCallback([&postFrameCount, &frameOrder] {
        ++postFrameCount;
        frameOrder.push_back(1);
    });
    if (loop.run() != 0) {
        std::fprintf(stderr, "frame loop run failed\n");
        return 2;
    }

    if (presented != 3 || loop.time().frameIndex() != 3) {
        std::fprintf(stderr, "frame loop counters are wrong\n");
        return 3;
    }
    if (preFrameCount != 3 || postFrameCount != 3 || frameOrder.size() != 6) {
        std::fprintf(stderr, "frame callbacks did not run per frame\n");
        return 7;
    }
    for (std::size_t index = 0; index < frameOrder.size(); ++index) {
        if (frameOrder[index] != static_cast<int>(index % 2)) {
            std::fprintf(stderr, "frame callback order is wrong\n");
            return 8;
        }
    }
    if (phases.size() != static_cast<std::size_t>(hbn::kFramePhaseCount) * 3) {
        std::fprintf(stderr, "frame loop phase count is wrong\n");
        return 4;
    }
    for (std::size_t index = 0; index < phases.size(); ++index) {
        if (phases[index] != static_cast<hbn::FramePhase>(index % hbn::kFramePhaseCount)) {
            std::fprintf(stderr, "frame loop phase order is wrong\n");
            return 5;
        }
    }
    if (loop.inputSnapshot().available) {
        std::fprintf(stderr, "headless frame loop unexpectedly has input\n");
        return 6;
    }

    const hbn::profile::FrameProfiler::FrameRange frames = loop.profiler().frames();
    if (frames.size() != 3) {
        std::fprintf(stderr, "frame loop did not record three profiler frames\n");
        return 9;
    }
    for (std::size_t index = 0; index < frames.size(); ++index) {
        if (frames[index].frameIndex != index) {
            std::fprintf(stderr, "frame profiler frame index is wrong\n");
            return 10;
        }
        bool hasStep = false;
        bool hasWorld = false;
        bool hasPresent = false;
        for (std::size_t scopeIndex = 0; scopeIndex < frames[index].scopeCount; ++scopeIndex) {
            const std::string_view name(frames[index].scopes[scopeIndex].name);
            hasStep = hasStep || name == "FrameLoop::step";
            hasWorld = hasWorld || name == "FrameLoop::world";
            hasPresent = hasPresent || name == "FrameLoop::present";
        }
        if (!hasStep || !hasWorld || !hasPresent) {
            std::fprintf(stderr, "frame loop profiler scopes are missing\n");
            return 11;
        }
    }

    hbn::World inputWorld;
    hbn::app::FrameLoop inputLoop(inputWorld);
    hbn::app::FrameLoopConfig inputConfig;
    inputConfig.headless = true;
    inputConfig.requireInput = true;
    inputConfig.input.enableInHeadless = true;
    if (!inputLoop.initialize(inputConfig, &error)) {
        std::fprintf(stderr, "frame loop headless input init failed: %s\n", error.c_str());
        return 12;
    }
    if (!inputLoop.input().initialized() || !inputLoop.input().injectKey('w', true)) {
        std::fprintf(stderr, "frame loop headless input unavailable\n");
        return 13;
    }
    if (!inputLoop.step(1.0 / 60.0)) {
        std::fprintf(stderr, "frame loop headless input step failed\n");
        return 14;
    }
    if (!inputLoop.inputSnapshot().available ||
        std::fabs(inputLoop.inputSnapshot().move.y - 1.0f) > 0.01f ||
        !inputLoop.input().keyDown(hbn::InputKey::W)) {
        std::fprintf(stderr, "frame loop headless input was not sampled\n");
        return 15;
    }
    inputLoop.shutdown();

    std::puts("frame loop smoke: ok");
    return 0;
}
