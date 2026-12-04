#pragma once

#include <cstdint>
#include <functional>
#include <string>

#include <hbn/core/frame_profiler.hpp>
#include <hbn/core/time.hpp>
#include <hbn/input/input.hpp>
#include <hbn/platform/platform.hpp>
#include <hbn/world/world.hpp>

namespace hbn::app {

struct FrameLoopConfig {
    bool headless = true;
    bool realtime = false;
    bool requireInput = true;
    bool enableInput = true;
    int maxFrames = 0;
    double fixedDeltaTime = 1.0 / 60.0;
    platform::WindowDesc window;
    InputConfig input;
};

class FrameLoop {
  public:
    explicit FrameLoop(World& world);
    ~FrameLoop();

    FrameLoop(const FrameLoop&) = delete;
    FrameLoop& operator=(const FrameLoop&) = delete;
    FrameLoop(FrameLoop&&) = delete;
    FrameLoop& operator=(FrameLoop&&) = delete;

    bool initialize(const FrameLoopConfig& config, std::string* error = nullptr);
    void shutdown();

    void setPresentCallback(std::function<void()> callback);
    void setPreFrameCallback(std::function<void()> callback);
    void setPostFrameCallback(std::function<void()> callback);
    bool step(double realDeltaSeconds);
    int run();

    bool initialized() const noexcept;
    bool running() const noexcept;
    // Native window handle for render backends; null in headless mode.
    void* nativeWindowHandle() const noexcept;
    TimeService& time() noexcept;
    const TimeService& time() const noexcept;
    InputService& input() noexcept;
    const InputService& input() const noexcept;
    InputSnapshot inputSnapshot() const noexcept;
    profile::FrameProfiler& profiler() noexcept;
    const profile::FrameProfiler& profiler() const noexcept;

  private:
    World* world_ = nullptr;
    platform::Platform platform_;
    InputService input_;
    TimeService time_;
    FrameLoopConfig config_;
    std::function<void()> present_;
    std::function<void()> preFrame_;
    std::function<void()> postFrame_;
    int frameCount_ = 0;
    bool initialized_ = false;
    bool running_ = false;
    profile::FrameProfiler profiler_;
    std::uint64_t profileFrameIndex_ = 0;
};

} // namespace hbn::app
