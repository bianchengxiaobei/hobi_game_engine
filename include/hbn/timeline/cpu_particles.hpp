#pragma once

#include <cstdint>
#include <vector>

#include <hbn/core/math.hpp>
#include <hbn/scene/vfx_simulation.hpp>
#include <hbn/timeline/timeline.hpp>

namespace hbn::timeline {

struct CpuParticleSettings {
    float emissionRate = 64.0f;
    float lifetime = 1.0f;
    float startSpeed = 1.0f;
    Vec3 gravity{0.0f, -9.81f, 0.0f};
    float size = 0.1f;
    std::uint32_t maxParticles = 1024;
    double duration = 1.0;
    bool looping = false;
    std::uint32_t seed = 0;
    float softDistance = 0.1f;
};

using CpuParticle = vfx::VfxParticle;

// Timeline particle target built on the shared hbn_vfx CPU simulation. This
// keeps timeline clips and scene emitters on one particle implementation.
class CpuParticleTarget final : public TimelineParticleTarget {
  public:
    CpuParticleTarget();
    explicit CpuParticleTarget(CpuParticleSettings settings);

    void simulate(double seconds, bool restart, bool fixedTimeStep) override;
    void stop(bool clear) override;
    void setRandomSeed(std::uint32_t seed) override;

    double duration() const override { return settings_.duration; }
    bool looping() const override { return settings_.looping; }
    double time() const override { return time_; }
    double maximumDeltaTime() const override { return 1.0 / 30.0; }
    bool isActiveInHierarchy() const override { return active_; }

    const CpuParticleSettings& settings() const noexcept { return settings_; }
    const std::vector<CpuParticle>& particles() const noexcept { return simulation_.particles(); }
    bool active() const noexcept { return active_; }

  private:
    void reset();

    CpuParticleSettings settings_{};
    vfx::VfxSimulation simulation_;
    double time_ = 0.0;
    bool active_ = false;
    bool emitting_ = false;
};

} // namespace hbn::timeline