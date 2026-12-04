#include <hbn/app/frame_loop.hpp>
#include <hbn/core/frame_profiler.hpp>
#include <hbn/core/profile.hpp>

#include <tracy/Tracy.hpp>

#include <chrono>
#include <thread>
#include <utility>

namespace hbn::app {

FrameLoop::FrameLoop(World& world) : world_(&world), time_(1.0 / 60.0) {}

FrameLoop::~FrameLoop() { shutdown(); }

bool FrameLoop::initialize(const FrameLoopConfig& config, std::string* error) {
    shutdown();
    config_ = config;
    time_ = TimeService(config.fixedDeltaTime);

    platform::PlatformConfig platformConfig;
    platformConfig.headless = config.headless;
    platformConfig.window = config.window;
    const Result<void> platformResult = platform_.initialize(platformConfig);
    if (!platformResult) {
        if (error != nullptr) {
            *error = platformResult.error();
        }
        return false;
    }

    if (!config_.headless) {
        platform::IWindow* window = platform_.services().window;
        if (window == nullptr) {
            if (error != nullptr) {
                *error = "frame loop has no window";
            }
            platform_.shutdown();
            return false;
        }
        if (config_.enableInput &&
            !input_.initialize(config_.input, window->inputHandle(), error)) {
            if (config_.requireInput) {
                platform_.shutdown();
                return false;
            }
            if (error != nullptr) {
                error->clear();
            }
        }
    } else if (config_.enableInput && config_.input.enableInHeadless) {
        if (!input_.initialize(config_.input, nullptr, error)) {
            if (config_.requireInput) {
                platform_.shutdown();
                return false;
            }
            if (error != nullptr) {
                error->clear();
            }
        }
    }

#if defined(TRACY_ENABLE)
    if (hbn::profile::tracyEnabled()) {
        tracy::SetThreadName("Main");
    }
#endif
    frameCount_ = 0;
    profileFrameIndex_ = 0;
    profiler_.clear();
    initialized_ = true;
    running_ = true;
    return true;
}

void FrameLoop::shutdown() {
    input_.shutdown();
    platform_.shutdown();
    if (profile::activeFrameProfiler() == &profiler_) {
        profile::setActiveFrameProfiler(nullptr);
    }
    initialized_ = false;
    running_ = false;
    frameCount_ = 0;
}

void FrameLoop::setPresentCallback(std::function<void()> callback) {
    present_ = std::move(callback);
}

void FrameLoop::setPreFrameCallback(std::function<void()> callback) {
    preFrame_ = std::move(callback);
}

void FrameLoop::setPostFrameCallback(std::function<void()> callback) {
    postFrame_ = std::move(callback);
}

bool FrameLoop::step(double realDeltaSeconds) {
    ZoneNamedN(hbnStepZone, "FrameLoop::step", hbn::profile::tracyEnabled());
    if (!initialized_ || !running_) {
        return false;
    }

    hbn::profile::FrameProfiler* previousProfiler = hbn::profile::activeFrameProfiler();
    hbn::profile::setActiveFrameProfiler(&profiler_);
    profiler_.beginFrame(profileFrameIndex_++);
    struct FrameProfileGuard {
        hbn::profile::FrameProfiler& profiler;
        hbn::profile::FrameProfiler* previous;

        ~FrameProfileGuard() {
            profiler.endFrame();
            hbn::profile::setActiveFrameProfiler(previous);
        }
    } profileGuard{profiler_, previousProfiler};
    HBN_PROFILE_SCOPE("FrameLoop::step", hbn::profile::ProfileCategory::Frame);

    if (!config_.headless) {
        ZoneNamedN(hbnPollZone, "FrameLoop::poll", hbn::profile::tracyEnabled());
        HBN_PROFILE_SCOPE("FrameLoop::poll", hbn::profile::ProfileCategory::Frame);
        platform::IWindow* window = platform_.services().window;
        if (window == nullptr || !window->pollEvents() || window->shouldClose()) {
            running_ = false;
            return false;
        }
        if (window->minimized()) {
            return true;
        }
    }

    if (input_.initialized()) {
        ZoneNamedN(hbnInputZone, "FrameLoop::input", hbn::profile::tracyEnabled());
        HBN_PROFILE_SCOPE("FrameLoop::input", hbn::profile::ProfileCategory::Frame);
        input_.update(realDeltaSeconds);
    }

    time_.advance(realDeltaSeconds);
    {
        ZoneNamedN(hbnWorldZone, "FrameLoop::world", hbn::profile::tracyEnabled());
        HBN_PROFILE_SCOPE("FrameLoop::world", hbn::profile::ProfileCategory::Frame);
        if (preFrame_) {
            preFrame_();
        }
        world_->runFrame(static_cast<float>(time_.deltaTime()));
        if (postFrame_) {
            postFrame_();
        }
    }
    ++frameCount_;

    {
        ZoneNamedN(hbnPresentZone, "FrameLoop::present", hbn::profile::tracyEnabled());
        HBN_PROFILE_SCOPE("FrameLoop::present", hbn::profile::ProfileCategory::Frame);
        if (present_) {
            present_();
        }
    }

    if (hbn::profile::tracyEnabled()) {
        FrameMark;
    }
    if (config_.maxFrames > 0 && frameCount_ >= config_.maxFrames) {
        running_ = false;
    }
    return running_;
}

int FrameLoop::run() {
    if (!initialized_) {
        return 1;
    }

    const double frameTime = config_.fixedDeltaTime;
    auto nextFrame = std::chrono::steady_clock::now();
    while (running_) {
        if (!step(frameTime)) {
            break;
        }
        if (config_.realtime) {
            nextFrame += std::chrono::duration_cast<std::chrono::steady_clock::duration>(
                std::chrono::duration<double>(frameTime));
            const auto now = std::chrono::steady_clock::now();
            if (nextFrame > now) {
                std::this_thread::sleep_until(nextFrame);
            } else {
                nextFrame = now;
            }
        }
    }
    return 0;
}

bool FrameLoop::initialized() const noexcept { return initialized_; }

bool FrameLoop::running() const noexcept { return running_; }

void* FrameLoop::nativeWindowHandle() const noexcept {
    const platform::IWindow* window = platform_.services().window;
    return window != nullptr ? window->nativeHandle() : nullptr;
}

TimeService& FrameLoop::time() noexcept { return time_; }

const TimeService& FrameLoop::time() const noexcept { return time_; }

InputService& FrameLoop::input() noexcept { return input_; }

const InputService& FrameLoop::input() const noexcept { return input_; }

InputSnapshot FrameLoop::inputSnapshot() const noexcept { return input_.snapshot(); }

profile::FrameProfiler& FrameLoop::profiler() noexcept { return profiler_; }

const profile::FrameProfiler& FrameLoop::profiler() const noexcept { return profiler_; }

} // namespace hbn::app
