#pragma once

#include <cstddef>
#include <cstdint>
#include <future>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include <hbn/core/math.hpp>

namespace hbn::animation {

struct Bone {
    std::string name;
    std::int32_t parent = -1;
    Vec3 translation{};
    Quat rotation{};
    Vec3 scale{1.0f, 1.0f, 1.0f};
    Mat4 inverseBind = Mat4::identity();
};

struct Skeleton {
    std::vector<Bone> bones;

    bool validate(std::string* error = nullptr) const;
};

struct Pose {
    struct Local {
        Vec3 translation{};
        Quat rotation{};
        Vec3 scale{1.0f, 1.0f, 1.0f};
    };

    std::vector<Local> locals;

    bool matches(const Skeleton& skeleton) const noexcept;
};

struct Event {
    float normalizedTime = 0.0f;
    std::uint64_t name = 0;
};

struct PropertyChannel {
    std::uint64_t path = 0;
    std::uint64_t attribute = 0;
};

class HumanoidAvatar;

struct RootMotionDelta {
    Vec3 translation{};
    Quat rotation{};
    bool hasMotion = false;
};

bool extractRootMotion(const Skeleton& skeleton, const Pose& previous, const Pose& current,
                       RootMotionDelta& delta, std::int32_t rootBone = -1,
                       std::string* error = nullptr);

class AnimationClip {
  public:
    AnimationClip();
    ~AnimationClip();

    AnimationClip(const AnimationClip&) = delete;
    AnimationClip& operator=(const AnimationClip&) = delete;
    AnimationClip(AnimationClip&&) noexcept;
    AnimationClip& operator=(AnimationClip&&) noexcept;

    struct DecodeResult {
        std::unique_ptr<AnimationClip> clip;
        std::string error;
        double decodeMs = 0.0;
    };

    static std::unique_ptr<AnimationClip> decode(std::span<const std::byte> bytes,
                                                 std::string* error = nullptr);
    // Runs decode on a worker and owns the input bytes until completion.
    static std::future<DecodeResult> decodeAsync(std::vector<std::byte> bytes);

    bool valid() const noexcept;
    float duration() const noexcept;
    bool looping() const noexcept;
    std::span<const Event> events() const noexcept;
    std::span<const PropertyChannel> properties() const noexcept;
    // Approximate decoded residency including keyframe buffers.
    std::size_t memoryBytes() const noexcept;

    class Sampler {
      public:
        ~Sampler();

        Sampler(Sampler&&) noexcept;
        Sampler& operator=(Sampler&&) noexcept;

        Sampler(const Sampler&) = delete;
        Sampler& operator=(const Sampler&) = delete;

      private:
        friend class AnimationClip;

        struct Impl;
        explicit Sampler(std::unique_ptr<Impl> impl);

        std::unique_ptr<Impl> impl_;
    };

    std::unique_ptr<Sampler> makeSampler(const Skeleton& skeleton,
                                         std::string* error = nullptr) const;
    // The avatar must outlive the sampler. Humanoid clips require a non-null
    // avatar; BoneLocal clips ignore it.
    std::unique_ptr<Sampler> makeSampler(const Skeleton& skeleton, const HumanoidAvatar* avatar,
                                         std::string* error = nullptr) const;
    bool sample(Sampler& sampler, float time, Pose& pose, std::string* error = nullptr) const;
    bool sample(const Skeleton& skeleton, float time, Pose& pose,
                std::string* error = nullptr) const;
    bool sample(const Skeleton& skeleton, const HumanoidAvatar& avatar, float time, Pose& pose,
                std::string* error = nullptr) const;
    bool sampleProperty(std::size_t index, float time, float& value,
                        std::string* error = nullptr) const;

  private:
    struct Impl;
    explicit AnimationClip(std::unique_ptr<Impl> impl);

    std::unique_ptr<Impl> impl_;
};

} // namespace hbn::animation
