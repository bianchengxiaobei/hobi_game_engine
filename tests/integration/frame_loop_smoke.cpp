#include <hbn/app/frame_loop.hpp>

#include <cstdio>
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
    loop.setPresentCallback([&presented] { ++presented; });
    if (loop.run() != 0) {
        std::fprintf(stderr, "frame loop run failed\n");
        return 2;
    }

    if (presented != 3 || loop.time().frameIndex() != 3) {
        std::fprintf(stderr, "frame loop counters are wrong\n");
        return 3;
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

    std::puts("frame loop smoke: ok");
    return 0;
}
