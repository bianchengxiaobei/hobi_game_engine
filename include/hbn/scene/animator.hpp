#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include <entt/entity/entity.hpp>

#include <hbn/animation/animation.hpp>
#include <hbn/asset/asset.hpp>
#include <hbn/core/ids.hpp>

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

struct AnimationGroundHit {
    bool hit = false;
    Vec3 position{};
    Vec3 normal{0.0f, 1.0f, 0.0f};
};

class AnimationGroundQuery {
  public:
    virtual ~AnimationGroundQuery() = default;
    virtual bool raycast(Vec3 origin, Vec3 direction, float maxDistance, std::uint32_t layerMask,
                         PersistentId ignore, AnimationGroundHit* hit) const = 0;
};

enum class AnimationIKIssue : std::uint8_t {
    None,
    GroundQueryMissing,
    GroundMiss,
    TargetMissing,
    InvalidSkeletonPose,
    InvalidTargetRotation,
    SolverFailure,
    BudgetExceeded,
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
    std::size_t blendTreeSamples = 0;
    std::size_t blendTreeDominantSwitches = 0;
    std::size_t ikChains = 0;
    std::size_t ikFailures = 0;
    std::size_t ikGroundQueries = 0;
    std::size_t ikGroundHits = 0;
    std::size_t ikGroundMisses = 0;
    std::size_t ikMissingGroundQueries = 0;
    std::size_t ikTargetMisses = 0;
    std::size_t ikChainBudgetSkipped = 0;
    AnimationIKIssue lastIKIssue = AnimationIKIssue::None;
    std::size_t rootMotionApplied = 0;
    std::size_t missingClips = 0;
    std::size_t pendingClips = 0;
    std::size_t residentClips = 0;
    std::size_t streamingBytes = 0;
    std::size_t evictedClips = 0;
    std::size_t decodeBudgetSkipped = 0;
    double decodeMs = 0.0;
    std::size_t lodFull = 0;
    std::size_t lodReduced = 0;
    std::size_t lodSkipped = 0;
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
    // The query is borrowed and must outlive the AnimatorSystem or be cleared first.
    void setGroundQuery(AnimationGroundQuery* query) noexcept;
    // 0 disables the cap; a nonzero cap limits solved IK chains per update.
    void setIKChainBudget(std::size_t maxChains) noexcept;
    std::size_t ikChainBudget() const noexcept;
    // 0 on both disables residency limits. Clips used in the current update are
    // never evicted; least-recently-used idle clips are trimmed after sampling.
    void setClipCacheBudget(std::size_t maxBytes, std::size_t maxClips = 0) noexcept;
    bool setClip(asset::AssetGuid guid, std::unique_ptr<animation::AnimationClip> clip,
                 std::string* error = nullptr);
    bool decodeClip(asset::AssetGuid guid, std::span<const std::byte> bytes,
                    std::string* error = nullptr);
    // Queues a worker decode; update() polls it and installs the clip when ready.
    bool decodeClipAsync(asset::AssetGuid guid, std::vector<std::byte> bytes,
                         std::string* error = nullptr);
    // 0 is clamped to 1. Changing the count drains queued decode jobs first.
    void setDecodeWorkerCount(std::size_t workers) noexcept;
    std::size_t decodeWorkerCount() const noexcept;
    // Caps worker results installed by one update; 0 disables the cap.
    // Ready results stay queued in their ClipRecord until a later update.
    void setDecodeBudget(std::size_t maxClipsPerUpdate) noexcept;
    std::size_t decodeBudget() const noexcept;
    // View origin for AnimationLOD distance checks. Without it LOD stays at full rate.
    void setViewPosition(Vec3 position) noexcept;
    void clearViewPosition() noexcept;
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
