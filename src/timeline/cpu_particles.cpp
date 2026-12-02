#include <hbn/timeline/cpu_particles.hpp>

#include <algorithm>
#include <utility>

namespace hbn::timeline {
namespace {

vfx::VfxEffectDesc effectFromSettings(const CpuParticleSettings& settings) {
    vfx::VfxEffectDesc effect;
    effect.name = "timeline.cpu-particles";
    effect.emissionRate = settings.emissionRate;
    effect.lifetime = settings.lifetime;
    effect.startSpeed = settings.startSpeed;
    effect.gravity = settings.gravity;
    effect.size = settings.size;
    effect.maxParticles = settings.maxParticles;
    effect.duration = static_cast<float>(std::max(0.0, settings.duration));
    effect.looping = settings.looping;
    effect.seed = settings.seed;
    effect.softParticles = true;
    effect.softDistance = settings.softDistance;
    return effect;
}

} // namespace

CpuParticleTarget::CpuParticleTarget() : CpuParticleTarget(CpuParticleSettings{}) {}

CpuParticleTarget::CpuParticleTarget(CpuParticleSettings settings)
    : settings_(std::move(settings)), simulation_(effectFromSettings(settings_)) {
    simulation_.reset(settings_.seed);
}

void CpuParticleTarget::reset() {
    simulation_.configure(effectFromSettings(settings_));
    simulation_.reset(settings_.seed);
    time_ = 0.0;
    active_ = true;
    emitting_ = settings_.duration > 0.0;
}

void CpuParticleTarget::simulate(const double seconds, const bool restart,
                                 const bool fixedTimeStep) {
    if (restart) {
        reset();
    } else if (!active_ && settings_.duration > 0.0) {
        reset();
    }

    float delta = static_cast<float>(std::max(0.0, seconds));
    if (fixedTimeStep) {
        delta = std::min(delta, static_cast<float>(maximumDeltaTime()));
    }
    if (delta <= 0.0f) {
        return;
    }

    if (!settings_.looping && settings_.duration > 0.0) {
        const double remaining = settings_.duration - time_;
        if (remaining <= 0.0) {
            active_ = false;
            emitting_ = false;
            return;
        }
        delta = std::min(delta, static_cast<float>(remaining));
    }

    simulation_.step(delta, emitting_);

    time_ += delta;
    if (settings_.duration > 0.0) {
        if (settings_.looping) {
            while (time_ >= settings_.duration) {
                time_ -= settings_.duration;
            }
        } else if (time_ >= settings_.duration) {
            time_ = settings_.duration;
            active_ = false;
            emitting_ = false;
        }
    }
}

void CpuParticleTarget::stop(const bool clear) {
    active_ = false;
    emitting_ = false;
    if (clear) {
        simulation_.clearParticles();
        time_ = 0.0;
    }
}

void CpuParticleTarget::setRandomSeed(const std::uint32_t seed) {
    settings_.seed = seed;
    simulation_.setRandomSeed(seed);
}

} // namespace hbn::timeline