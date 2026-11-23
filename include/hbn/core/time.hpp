#pragma once

#include <cstdint>

namespace hbn {

class TimeService {
  public:
    static constexpr std::uint32_t kMaxFixedStepsPerFrame = 8;

    explicit TimeService(double fixedDeltaTime = 1.0 / 60.0) noexcept;

    std::uint32_t advance(double realDeltaSeconds) noexcept;
    void reset() noexcept;

    void setTimeScale(double scale) noexcept;
    double timeScale() const noexcept;
    void setPaused(bool paused) noexcept;
    bool paused() const noexcept;

    double deltaTime() const noexcept;
    double unscaledDeltaTime() const noexcept;
    double time() const noexcept;
    double unscaledTime() const noexcept;
    double fixedDeltaTime() const noexcept;
    double fixedAlpha() const noexcept;
    std::uint32_t fixedStepCount() const noexcept;
    std::uint64_t frameIndex() const noexcept;

  private:
    double fixedDeltaTime_;
    double timeScale_ = 1.0;
    bool paused_ = false;
    double deltaTime_ = 0.0;
    double unscaledDeltaTime_ = 0.0;
    double time_ = 0.0;
    double unscaledTime_ = 0.0;
    double fixedAccumulator_ = 0.0;
    std::uint32_t fixedStepCount_ = 0;
    std::uint64_t frameIndex_ = 0;
};

} // namespace hbn
