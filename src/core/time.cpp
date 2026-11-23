#include <hbn/core/time.hpp>

#include <algorithm>
#include <cmath>

#include <hbn/core/log.hpp>

namespace hbn {

TimeService::TimeService(double fixedDeltaTime) noexcept
    : fixedDeltaTime_(fixedDeltaTime > 0.0 && std::isfinite(fixedDeltaTime) ? fixedDeltaTime
                                                                            : 1.0 / 60.0) {}

void TimeService::reset() noexcept {
    timeScale_ = 1.0;
    paused_ = false;
    deltaTime_ = 0.0;
    unscaledDeltaTime_ = 0.0;
    time_ = 0.0;
    unscaledTime_ = 0.0;
    fixedAccumulator_ = 0.0;
    fixedStepCount_ = 0;
    frameIndex_ = 0;
}

std::uint32_t TimeService::advance(double realDeltaSeconds) noexcept {
    if (!std::isfinite(realDeltaSeconds) || realDeltaSeconds < 0.0) {
        realDeltaSeconds = 0.0;
    }

    unscaledDeltaTime_ = realDeltaSeconds;
    unscaledTime_ += realDeltaSeconds;
    ++frameIndex_;

    if (paused_) {
        deltaTime_ = 0.0;
        fixedStepCount_ = 0;
        return 0;
    }

    deltaTime_ = realDeltaSeconds * timeScale_;
    time_ += deltaTime_;
    fixedAccumulator_ += deltaTime_;

    std::uint32_t steps = 0;
    while (fixedAccumulator_ >= fixedDeltaTime_ && steps < kMaxFixedStepsPerFrame) {
        fixedAccumulator_ -= fixedDeltaTime_;
        ++steps;
    }

    if (fixedAccumulator_ >= fixedDeltaTime_) {
        HBN_LOG_WARN("time") << "fixed step budget exceeded; discarding " << fixedAccumulator_
                             << "s";
        fixedAccumulator_ = 0.0;
    }

    fixedStepCount_ = steps;
    return steps;
}

void TimeService::setTimeScale(double scale) noexcept {
    timeScale_ = (scale >= 0.0 && std::isfinite(scale)) ? scale : 0.0;
}

double TimeService::timeScale() const noexcept { return timeScale_; }

void TimeService::setPaused(bool paused) noexcept { paused_ = paused; }

bool TimeService::paused() const noexcept { return paused_; }

double TimeService::deltaTime() const noexcept { return deltaTime_; }

double TimeService::unscaledDeltaTime() const noexcept { return unscaledDeltaTime_; }

double TimeService::time() const noexcept { return time_; }

double TimeService::unscaledTime() const noexcept { return unscaledTime_; }

double TimeService::fixedDeltaTime() const noexcept { return fixedDeltaTime_; }

double TimeService::fixedAlpha() const noexcept {
    if (paused_ || fixedAccumulator_ <= 0.0) {
        return 0.0;
    }
    return std::clamp(fixedAccumulator_ / fixedDeltaTime_, 0.0, 1.0);
}

std::uint32_t TimeService::fixedStepCount() const noexcept { return fixedStepCount_; }

std::uint64_t TimeService::frameIndex() const noexcept { return frameIndex_; }

} // namespace hbn
