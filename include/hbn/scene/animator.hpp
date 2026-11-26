#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <string>

#include <entt/entity/entity.hpp>

#include <hbn/animation/animation.hpp>
#include <hbn/asset/asset.hpp>

namespace hbn {

class World;
struct SkinBinding;

namespace asset {
class AssetService;
}

namespace scene {

enum class AnimationEventKind : std::uint8_t { Marker, End };

struct AnimationEvent {
    entt::entity entity = entt::null;
    asset::AssetGuid clip{};
    std::uint64_t name = 0;
    float normalizedTime = 0.0f;
    float time = 0.0f;
    AnimationEventKind kind = AnimationEventKind::Marker;
};

struct AnimatorStats {
    std::size_t animators = 0;
    std::size_t sampled = 0;
    std::size_t bonesWritten = 0;
    std::size_t morphChannelsApplied = 0;
    std::size_t morphWeightsUpdated = 0;
    std::size_t eventsFired = 0;
    std::size_t endEventsFired = 0;
    std::size_t transitionsStarted = 0;
    std::size_t transitionsCompleted = 0;
    std::size_t sequenceAdvances = 0;
    std::size_t stateTransitions = 0;
    std::size_t layersSampled = 0;
    std::size_t layerBonesBlended = 0;
    std::size_t layerWeightFades = 0;
    std::size_t layerClipsSkipped = 0;
    std::size_t rootMotionApplied = 0;
    std::size_t missingClips = 0;
    std::size_t pendingClips = 0;
    std::size_t missingSkeletons = 0;
    std::size_t failed = 0;
};

bool buildSkeleton(World& world, const SkinBinding& binding, animation::Skeleton& skeleton,
                   std::string* error = nullptr);

class AnimatorSystem {
  public:
    AnimatorSystem();
    ~AnimatorSystem();

    AnimatorSystem(const AnimatorSystem&) = delete;
    AnimatorSystem& operator=(const AnimatorSystem&) = delete;
    AnimatorSystem(AnimatorSystem&&) = delete;
    AnimatorSystem& operator=(AnimatorSystem&&) = delete;

    void setAssetService(asset::AssetService* assets) noexcept;
    bool setClip(asset::AssetGuid guid, std::unique_ptr<animation::AnimationClip> clip,
                 std::string* error = nullptr);
    bool decodeClip(asset::AssetGuid guid, std::span<const std::byte> bytes,
                    std::string* error = nullptr);
    void clearClips() noexcept;

    bool update(World& world, float dt, std::string* error = nullptr);

    const AnimatorStats& stats() const noexcept;
    void reset() noexcept;

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace scene
} // namespace hbn
