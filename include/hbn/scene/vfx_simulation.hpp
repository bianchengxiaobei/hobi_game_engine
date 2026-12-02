#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <utility>
#include <vector>

#include <hbn/core/jobs.hpp>
#include <hbn/core/math.hpp>
#include <hbn/scene/vfx_components.hpp>

namespace hbn::vfx {

struct VfxParticle {
    Vec3 position{};
    Vec3 velocity{};
    float age = 0.0f;
    float lifetime = 1.0f;
    float size = 0.1f;
    Vec4 color{1.0f, 1.0f, 1.0f, 1.0f};
};

namespace detail {

inline float vfxRandomUnit(std::uint32_t& state) noexcept {
    state = state * 1664525u + 1013904223u;
    return static_cast<float>(state >> 8u) / 16777216.0f;
}

inline Vec3 vfxRandomDirection(std::uint32_t& state) noexcept {
    constexpr float kTwoPi = 6.28318530718f;
    const float z = vfxRandomUnit(state) * 2.0f - 1.0f;
    const float angle = vfxRandomUnit(state) * kTwoPi;
    const float radius = std::sqrt(std::max(0.0f, 1.0f - z * z));
    return Vec3{radius * std::cos(angle), z, radius * std::sin(angle)};
}

inline constexpr std::size_t kParallelParticleThreshold = 16384;

} // namespace detail

// Deterministic CPU particle simulation shared by VfxSystem and Timeline's
// CpuParticleTarget. Particles are emitted at the local origin and advanced by
// step(); renderers decide how to transform and draw them.
class VfxSimulation {
  public:
    VfxSimulation() = default;
    explicit VfxSimulation(VfxEffectDesc effect) { configure(std::move(effect)); }

    VfxSimulation(const VfxSimulation&) = delete;
    VfxSimulation& operator=(const VfxSimulation&) = delete;
    VfxSimulation(VfxSimulation&&) noexcept = default;
    VfxSimulation& operator=(VfxSimulation&&) noexcept = default;

    void configure(VfxEffectDesc effect) {
        effect_ = std::move(effect);
        reset();
    }

    const VfxEffectDesc& effect() const noexcept { return effect_; }

    void reset() { reset(effect_.seed); }

    void reset(const std::uint32_t seed) {
        particles_.clear();
        emissionAccumulator_ = 0.0f;
        elapsed_ = 0.0f;
        random_ = seed != 0 ? seed : 0x9e3779b9u;
        active_ = true;
        particles_.reserve(std::min<std::size_t>(effect_.maxParticles, 4096));
    }

    void setRandomSeed(const std::uint32_t seed) noexcept {
        random_ = seed != 0 ? seed : 0x9e3779b9u;
    }

    void clearParticles() noexcept { particles_.clear(); }

    void step(const float deltaSeconds, const bool emit, const float emissionScale = 1.0f) {
        if (!(deltaSeconds > 0.0f)) {
            return;
        }
        const bool emitParticles = emit && active_;
        const float duration = effect_.duration;
        const float normalizedTime =
            duration > 0.0f ? std::clamp(elapsed_ / duration, 0.0f, 1.0f) : 0.0f;

        if (emitParticles) {
            const float rate =
                std::max(0.0f, effect_.emissionRate) * std::max(0.0f, emissionScale) *
                (effect_.emissionOverLife.empty()
                     ? 1.0f
                     : std::max(0.0f, effect_.emissionOverLife.evaluate(normalizedTime)));
            if (rate > 0.0f) {
                emissionAccumulator_ += rate * deltaSeconds;
                while (emissionAccumulator_ >= 1.0f && particles_.size() < effect_.maxParticles) {
                    emissionAccumulator_ -= 1.0f;
                    VfxParticle particle;
                    particle.velocity = detail::vfxRandomDirection(random_) * effect_.startSpeed;
                    particle.lifetime =
                        std::max(0.01f, effect_.lifetime *
                                            (effect_.lifetimeOverLife.empty()
                                                 ? 1.0f
                                                 : std::max(0.0f, effect_.lifetimeOverLife.evaluate(
                                                                      normalizedTime))));
                    particle.size = std::max(0.0f, effect_.size);
                    particle.color = effect_.colorOverLife.empty()
                                         ? effect_.color
                                         : effect_.colorOverLife.evaluate(0.0f);
                    if (!effect_.alphaOverLife.empty()) {
                        particle.color.w *= effect_.alphaOverLife.evaluate(0.0f);
                    }
                    particles_.push_back(particle);
                }
            }
        }

        const Vec3 gravity = effect_.gravity;
        const auto advanceParticles = [this, deltaSeconds, gravity](const std::size_t begin,
                                                                    const std::size_t end) {
            for (std::size_t index = begin; index < end; ++index) {
                VfxParticle& particle = particles_[index];
                particle.age += deltaSeconds;
                particle.velocity.x += gravity.x * deltaSeconds;
                particle.velocity.y += gravity.y * deltaSeconds;
                particle.velocity.z += gravity.z * deltaSeconds;
                particle.position.x += particle.velocity.x * deltaSeconds;
                particle.position.y += particle.velocity.y * deltaSeconds;
                particle.position.z += particle.velocity.z * deltaSeconds;

                const float life = particle.lifetime > 0.0f ? particle.lifetime : 1.0f;
                const float normalizedLife = std::clamp(particle.age / life, 0.0f, 1.0f);
                const float sizeScale = effect_.sizeOverLife.empty()
                                            ? 1.0f
                                            : effect_.sizeOverLife.evaluate(normalizedLife);
                particle.size = std::max(0.0f, effect_.size * sizeScale);
                particle.color = effect_.colorOverLife.empty()
                                     ? effect_.color
                                     : effect_.colorOverLife.evaluate(normalizedLife);
                if (!effect_.alphaOverLife.empty()) {
                    particle.color.w *= effect_.alphaOverLife.evaluate(normalizedLife);
                }
                particle.color.w = std::clamp(particle.color.w, 0.0f, 1.0f);
            }
        };
        if (particles_.size() >= detail::kParallelParticleThreshold) {
            hbn::jobs::parallelFor(particles_.size(), 0, advanceParticles);
        } else {
            advanceParticles(0, particles_.size());
        }

        particles_.erase(std::remove_if(particles_.begin(), particles_.end(),
                                        [](const VfxParticle& particle) {
                                            return particle.age >= particle.lifetime;
                                        }),
                         particles_.end());

        elapsed_ += deltaSeconds;
        if (duration > 0.0f) {
            if (effect_.looping) {
                while (elapsed_ >= duration) {
                    elapsed_ -= duration;
                }
            } else if (elapsed_ >= duration) {
                elapsed_ = duration;
                active_ = false;
            }
        }
    }

    const std::vector<VfxParticle>& particles() const noexcept { return particles_; }
    float time() const noexcept { return elapsed_; }
    bool active() const noexcept { return active_; }

  private:
    VfxEffectDesc effect_;
    std::vector<VfxParticle> particles_;
    std::uint32_t random_ = 0x9e3779b9u;
    float emissionAccumulator_ = 0.0f;
    float elapsed_ = 0.0f;
    bool active_ = true;
};

} // namespace hbn::vfx