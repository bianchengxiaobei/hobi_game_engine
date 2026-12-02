#include <hbn/camera/camera.hpp>

#include <hbn/world/components.hpp>
#include <hbn/world/world.hpp>

#if defined(HBN_HAS_CINERIG)
#include <cinerig/cinerig.hpp>
#include <cinerig/components/deoccluder.hpp>
#include <cinerig/components/follow.hpp>
#include <cinerig/components/hard_look_at.hpp>
#include <cinerig/components/third_person_aim.hpp>
#include <cinerig/components/third_person_follow.hpp>
#endif

#include <algorithm>
#include <cmath>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace hbn::camera {
namespace {

constexpr float kPi = 3.14159265358979323846f;

float sanitizeAspect(const float aspect) noexcept {
    return std::isfinite(aspect) && aspect > 0.0f ? aspect : 1.7777778f;
}

float sanitizeClip(const float value, const float fallback) noexcept {
    return std::isfinite(value) && value > 0.0f ? value : fallback;
}

Quat multiplyQuat(const Quat lhs, const Quat rhs) noexcept {
    return {lhs.w * rhs.x + lhs.x * rhs.w + lhs.y * rhs.z - lhs.z * rhs.y,
            lhs.w * rhs.y - lhs.x * rhs.z + lhs.y * rhs.w + lhs.z * rhs.x,
            lhs.w * rhs.z + lhs.x * rhs.y - lhs.y * rhs.x + lhs.z * rhs.w,
            lhs.w * rhs.w - lhs.x * rhs.x - lhs.y * rhs.y - lhs.z * rhs.z};
}

Quat applyDutch(const Quat rotation, const float degrees) noexcept {
    if (!std::isfinite(degrees) || std::abs(degrees) < 1.0e-6f) {
        return rotation;
    }
    const float half = degrees * (kPi / 180.0f) * 0.5f;
    return multiplyQuat(rotation, Quat{0.0f, 0.0f, -std::sin(half), std::cos(half)});
}

Quat normalizeQuat(Quat value) noexcept {
    const float lengthSquared =
        value.x * value.x + value.y * value.y + value.z * value.z + value.w * value.w;
    if (!std::isfinite(lengthSquared) || lengthSquared <= 1.0e-12f) {
        return Quat::identity();
    }
    const float inverseLength = 1.0f / std::sqrt(lengthSquared);
    value.x *= inverseLength;
    value.y *= inverseLength;
    value.z *= inverseLength;
    value.w *= inverseLength;
    return value;
}

Vec3 addVec(const Vec3 lhs, const Vec3 rhs) noexcept {
    return {lhs.x + rhs.x, lhs.y + rhs.y, lhs.z + rhs.z};
}

Vec3 scaleVec(const Vec3 value, const float scale) noexcept {
    return {value.x * scale, value.y * scale, value.z * scale};
}

float dotVec(const Vec3 lhs, const Vec3 rhs) noexcept {
    return lhs.x * rhs.x + lhs.y * rhs.y + lhs.z * rhs.z;
}

Vec3 crossVec(const Vec3 lhs, const Vec3 rhs) noexcept {
    return {lhs.y * rhs.z - lhs.z * rhs.y, lhs.z * rhs.x - lhs.x * rhs.z,
            lhs.x * rhs.y - lhs.y * rhs.x};
}

Vec3 normalizeVec(const Vec3 value) noexcept {
    const float lengthSquared = dotVec(value, value);
    if (!std::isfinite(lengthSquared) || lengthSquared <= 1.0e-12f) {
        return {};
    }
    return scaleVec(value, 1.0f / std::sqrt(lengthSquared));
}

Vec3 rotateVec(const Quat rotation, const Vec3 value) noexcept {
    const Quat q = normalizeQuat(rotation);
    const Vec3 axis{q.x, q.y, q.z};
    const Vec3 crossValue = crossVec(axis, value);
    return addVec(addVec(value, scaleVec(crossValue, 2.0f * q.w)),
                  scaleVec(crossVec(axis, crossValue), 2.0f));
}

Quat quatFromBasis(const Vec3 xAxis, const Vec3 yAxis, const Vec3 zAxis) noexcept {
    const float m00 = xAxis.x;
    const float m01 = yAxis.x;
    const float m02 = zAxis.x;
    const float m10 = xAxis.y;
    const float m11 = yAxis.y;
    const float m12 = zAxis.y;
    const float m20 = xAxis.z;
    const float m21 = yAxis.z;
    const float m22 = zAxis.z;
    const float trace = m00 + m11 + m22;
    Quat result;
    if (trace > 0.0f) {
        const float scale = std::sqrt(trace + 1.0f) * 2.0f;
        result.w = 0.25f * scale;
        result.x = (m21 - m12) / scale;
        result.y = (m02 - m20) / scale;
        result.z = (m10 - m01) / scale;
    } else if (m00 > m11 && m00 > m22) {
        const float scale = std::sqrt(1.0f + m00 - m11 - m22) * 2.0f;
        result.w = (m21 - m12) / scale;
        result.x = 0.25f * scale;
        result.y = (m01 + m10) / scale;
        result.z = (m02 + m20) / scale;
    } else if (m11 > m22) {
        const float scale = std::sqrt(1.0f + m11 - m00 - m22) * 2.0f;
        result.w = (m02 - m20) / scale;
        result.x = (m01 + m10) / scale;
        result.y = 0.25f * scale;
        result.z = (m12 + m21) / scale;
    } else {
        const float scale = std::sqrt(1.0f + m22 - m00 - m11) * 2.0f;
        result.w = (m10 - m01) / scale;
        result.x = (m02 + m20) / scale;
        result.y = (m12 + m21) / scale;
        result.z = 0.25f * scale;
    }
    return normalizeQuat(result);
}

Quat lookRotation(const Vec3 forward, const Vec3 up) noexcept {
    if (dotVec(forward, forward) <= 1.0e-12f) {
        return Quat::identity();
    }
    const Vec3 forwardDirection = normalizeVec(forward);
    const Vec3 zAxis = scaleVec(forwardDirection, -1.0f);
    Vec3 upDirection = normalizeVec(up);
    if (dotVec(upDirection, upDirection) <= 1.0e-12f) {
        upDirection = Vec3{0.0f, 1.0f, 0.0f};
    }
    Vec3 xAxis = crossVec(upDirection, zAxis);
    if (dotVec(xAxis, xAxis) <= 1.0e-12f) {
        const Vec3 fallback =
            std::abs(forwardDirection.y) < 0.999f ? Vec3{0.0f, 1.0f, 0.0f} : Vec3{1.0f, 0.0f, 0.0f};
        xAxis = crossVec(fallback, zAxis);
    }
    const Vec3 normalizedX = normalizeVec(xAxis);
    const Vec3 yAxis = crossVec(zAxis, normalizedX);
    return quatFromBasis(normalizedX, yAxis, zAxis);
}

const LocalTransform* targetTransform(World& world, const PersistentId target) {
    if (!target.valid()) {
        return nullptr;
    }
    const entt::entity entity = world.lookup(target);
    return entity == entt::null ? nullptr : world.registry().try_get<LocalTransform>(entity);
}

Vec3 thirdPersonFallbackPosition(const LocalTransform& target, const CameraRig& rig) {
    const float side = std::isfinite(rig.thirdPersonCameraSide)
                           ? std::clamp(rig.thirdPersonCameraSide, -1.0f, 1.0f)
                           : 0.0f;
    const float distance = std::isfinite(rig.thirdPersonCameraDistance)
                               ? std::max(0.0f, rig.thirdPersonCameraDistance)
                               : 0.0f;
    const float armLength =
        std::isfinite(rig.thirdPersonVerticalArmLength) ? rig.thirdPersonVerticalArmLength : 0.0f;
    Vec3 shoulderOffset = rig.thirdPersonShoulderOffset;
    shoulderOffset.x = -shoulderOffset.x + 2.0f * shoulderOffset.x * side;
    const Vec3 shoulder = addVec(target.position, rotateVec(target.rotation, shoulderOffset));
    const Vec3 hand = addVec(shoulder, rotateVec(target.rotation, Vec3{0.0f, armLength, 0.0f}));
    const Vec3 forward = rotateVec(target.rotation, Vec3{0.0f, 0.0f, -1.0f});
    return addVec(hand, scaleVec(forward, -distance));
}
bool sameTargetMembers(const std::vector<CameraTargetGroupMember>& lhs,
                       const std::vector<CameraTargetGroupMember>& rhs) {
    if (lhs.size() != rhs.size()) {
        return false;
    }
    for (std::size_t index = 0; index < lhs.size(); ++index) {
        if (lhs[index].target != rhs[index].target || lhs[index].weight != rhs[index].weight ||
            lhs[index].radius != rhs[index].radius) {
            return false;
        }
    }
    return true;
}

#if defined(HBN_HAS_CINERIG)

cinerig::math::Vec3 toCineRig(const Vec3 value) noexcept { return {value.x, value.y, value.z}; }

cinerig::math::Quat toCineRig(const Quat value) noexcept {
    return {value.x, value.y, value.z, value.w};
}

Vec3 fromCineRig(const cinerig::math::Vec3 value) noexcept { return {value.x, value.y, value.z}; }

Quat fromCineRig(const cinerig::math::Quat value) noexcept {
    return {value.x, value.y, value.z, value.w};
}

cinerig::LensSettings toCineRigLens(const CameraRig& rig) {
    cinerig::LensSettings lens;
    lens.fieldOfView = std::clamp(rig.fieldOfView * (180.0f / kPi), 0.01f, 179.0f);
    lens.orthographicSize = std::max(rig.orthographicSize, 0.001f);
    lens.nearClipPlane = std::max(rig.nearClip, 0.001f);
    lens.farClipPlane = std::max(rig.farClip, lens.nearClipPlane + 0.001f);
    lens.dutch = rig.dutchDegrees;
    lens.orthographic = rig.orthographic;
    lens.modeOverride = rig.orthographic ? cinerig::LensSettings::OverrideMode::Orthographic
                                         : cinerig::LensSettings::OverrideMode::Perspective;
    return lens;
}

class EntityWorldAdapter final : public cinerig::IEntityWorld {
  public:
    void bind(World* world) noexcept { world_ = world; }

    void setDeltaTime(const float value) noexcept { deltaTime_ = value; }
    void setTime(const float value) noexcept { time_ = value; }
    void setFrame(const std::uint64_t value) noexcept { frame_ = value; }
    void setWorldUp(const Vec3 value) noexcept { worldUp_ = value; }
    void setViewportSize(const float width, const float height) noexcept {
        viewportWidth_ = sanitizeClip(width, 1920.0f);
        viewportHeight_ = sanitizeClip(height, 1080.0f);
    }
    void reset() noexcept {
        world_ = nullptr;
        deltaTime_ = 0.0f;
        time_ = 0.0f;
        frame_ = 0;
        worldUp_ = Vec3{0.0f, 1.0f, 0.0f};
        viewportWidth_ = 1920.0f;
        viewportHeight_ = 1080.0f;
    }

    bool exists(const cinerig::EntityId id) const override {
        return world_ != nullptr && world_->lookup(PersistentId(id)) != entt::null;
    }

    cinerig::Transform transform(const cinerig::EntityId id) const override {
        cinerig::Transform result;
        if (world_ == nullptr) {
            return result;
        }
        const entt::entity entity = world_->lookup(PersistentId(id));
        if (entity == entt::null) {
            return result;
        }
        const LocalTransform* source = world_->registry().try_get<LocalTransform>(entity);
        if (source == nullptr) {
            return result;
        }
        result.position = toCineRig(source->position);
        result.rotation = toCineRig(source->rotation);
        result.scale = toCineRig(source->scale);
        return result;
    }

    bool trySetTransform(const cinerig::EntityId id, const cinerig::Transform& transform) override {
        if (world_ == nullptr) {
            return false;
        }
        const entt::entity entity = world_->lookup(PersistentId(id));
        if (entity == entt::null) {
            return false;
        }
        LocalTransform* target = world_->registry().try_get<LocalTransform>(entity);
        if (target == nullptr) {
            return false;
        }
        target->position = fromCineRig(transform.position);
        target->rotation = fromCineRig(transform.rotation);
        target->scale = fromCineRig(transform.scale);
        return true;
    }

    cinerig::UpdateClock lastChangeClock(cinerig::EntityId) const override {
        return cinerig::UpdateClock::Late;
    }

    float deltaTime(cinerig::UpdateClock) const override { return deltaTime_; }
    float fixedDeltaTime() const override { return 1.0f / 60.0f; }
    float time() const override { return time_; }
    float unscaledDeltaTime(cinerig::UpdateClock) const override { return deltaTime_; }
    float unscaledTime() const override { return time_; }
    std::uint64_t frame(cinerig::UpdateClock) const override { return frame_; }
    cinerig::math::Vec3 worldUp() const override { return toCineRig(worldUp_); }
    cinerig::math::Vec2 viewportSize() const override { return {viewportWidth_, viewportHeight_}; }

  private:
    World* world_ = nullptr;
    float deltaTime_ = 0.0f;
    float time_ = 0.0f;
    std::uint64_t frame_ = 0;
    Vec3 worldUp_{0.0f, 1.0f, 0.0f};
    float viewportWidth_ = 1920.0f;
    float viewportHeight_ = 1080.0f;
};

class CameraOutputAdapter final : public cinerig::ICameraOutput {
  public:
    void apply(const cinerig::AppliedCamera& camera) override {
        applied_ = camera;
        lens_ = camera.state.lens;
    }

    cinerig::LensSettings outputLens() const override { return lens_; }
    float aspect() const override { return aspect_; }

    void setAspect(const float value) noexcept { aspect_ = sanitizeAspect(value); }

    void reset() noexcept {
        applied_ = {};
        lens_ = cinerig::LensSettings::Default;
        aspect_ = 1.7777778f;
    }

    const cinerig::AppliedCamera& applied() const noexcept { return applied_; }

  private:
    cinerig::AppliedCamera applied_{};
    cinerig::LensSettings lens_ = cinerig::LensSettings::Default;
    float aspect_ = 1.7777778f;
};

class OcclusionAdapter final : public cinerig::IPhysicsWorld {
  public:
    void setQuery(std::shared_ptr<CameraOcclusionQuery> query) { query_ = std::move(query); }
    void reset() noexcept { query_.reset(); }

    std::optional<cinerig::RaycastHit> raycast(const cinerig::Ray& ray, const float maxDistance,
                                               const cinerig::QueryFilter& filter) const override {
        if (query_ == nullptr) {
            return std::nullopt;
        }
        CameraOcclusionHit hit;
        if (!query_->raycast(fromCineRig(ray.origin), fromCineRig(ray.direction), maxDistance,
                             filter.layers.bits, PersistentId(filter.ignoreEntity), &hit)) {
            return std::nullopt;
        }
        cinerig::RaycastHit result;
        result.entity = hit.target.value;
        result.point = toCineRig(hit.point);
        result.normal = toCineRig(hit.normal);
        result.distance = hit.distance;
        return result;
    }

    std::optional<cinerig::SphereCastHit>
    sphereCast(const cinerig::Ray& ray, const float radius, const float maxDistance,
               const cinerig::QueryFilter& filter) const override {
        if (query_ == nullptr) {
            return std::nullopt;
        }
        CameraOcclusionHit hit;
        if (!query_->sphereCast(fromCineRig(ray.origin), fromCineRig(ray.direction), radius,
                                maxDistance, filter.layers.bits, PersistentId(filter.ignoreEntity),
                                &hit)) {
            return std::nullopt;
        }
        cinerig::SphereCastHit result;
        result.entity = hit.target.value;
        result.point = toCineRig(hit.point);
        result.normal = toCineRig(hit.normal);
        result.distance = hit.distance;
        result.radius = radius;
        return result;
    }

    std::vector<cinerig::OverlapHit> overlapSphere(const cinerig::math::Vec3, const float,
                                                   const cinerig::QueryFilter&) const override {
        return {};
    }

    std::optional<cinerig::Bounds> bounds(const cinerig::EntityId id) const override {
        if (query_ == nullptr) {
            return std::nullopt;
        }
        Vec3 minimum{};
        Vec3 maximum{};
        if (!query_->bounds(PersistentId(id), &minimum, &maximum)) {
            return std::nullopt;
        }
        cinerig::Bounds result;
        result.center = {(minimum.x + maximum.x) * 0.5f, (minimum.y + maximum.y) * 0.5f,
                         (minimum.z + maximum.z) * 0.5f};
        result.extents = {(maximum.x - minimum.x) * 0.5f, (maximum.y - minimum.y) * 0.5f,
                          (maximum.z - minimum.z) * 0.5f};
        return result;
    }

  private:
    std::shared_ptr<CameraOcclusionQuery> query_;
};

#endif

} // namespace

class CameraService::Impl {
  public:
    Impl();
    ~Impl() = default;

    Impl(const Impl&) = delete;
    Impl& operator=(const Impl&) = delete;

    bool update(World& world, float dt, std::string* error);
    void setDefaultBlend(float seconds, CameraBlendStyle style);
    void setAspect(float aspect) noexcept;
    void setViewportSize(float width, float height) noexcept;
    void setWorldUp(Vec3 up) noexcept;
    void setOcclusionQuery(std::shared_ptr<CameraOcclusionQuery> query);

    const CameraFrame& frame() const noexcept { return frame_; }
    const CameraServiceStats& stats() const noexcept { return stats_; }
    std::size_t cameraCount() const noexcept { return rigs_.size(); }
    bool isBlending() const noexcept { return stats_.blending; }

    void reset() noexcept;

  private:
    struct RigEntry {
        PersistentId id{};
        CameraRig rig{};
#if defined(HBN_HAS_CINERIG)
        cinerig::CameraId camera = 0;
#endif
    };

#if defined(HBN_HAS_CINERIG)
    struct GroupEntry {
        cinerig::GroupId group = 0;
        std::vector<CameraTargetGroupMember> members;
    };
#endif

    bool syncRigs(World& world, std::string* error);
    void updateFallbackFrame(World& world);
    void clearFrame() noexcept;

#if defined(HBN_HAS_CINERIG)
    bool syncGroups(World& world, std::string* error);
    cinerig::TargetRef targetRef(World& world, PersistentId target, PersistentId self) const;
    void configureTargets(cinerig::VirtualCamera& camera, const CameraRig& rig, World& world);
#endif

    CameraFrame frame_{};
    CameraServiceStats stats_{};
    std::unordered_map<PersistentId, RigEntry, PersistentIdHash> rigs_;
#if defined(HBN_HAS_CINERIG)
    std::unordered_map<PersistentId, GroupEntry, PersistentIdHash> groups_;
#endif
    float aspect_ = 1.7777778f;
    float time_ = 0.0f;
    std::uint64_t frameIndex_ = 0;
    Vec3 worldUp_{0.0f, 1.0f, 0.0f};
    float viewportWidth_ = 1920.0f;
    float viewportHeight_ = 1080.0f;

#if defined(HBN_HAS_CINERIG)
    EntityWorldAdapter entityWorld_{};
    CameraOutputAdapter output_{};
    OcclusionAdapter occlusion_{};
    cinerig::CameraSystem system_{entityWorld_, &occlusion_};
    cinerig::BrainId brainId_ = 0;
    cinerig::CameraBrain* brain_ = nullptr;
    cinerig::BrainConfig brainConfig_{};
#endif
};

CameraService::Impl::Impl() {
#if defined(HBN_HAS_CINERIG)
    brainConfig_.updateMethod = cinerig::UpdateMethod::Late;
    brainConfig_.defaultBlend = {cinerig::BlendStyle::EaseInOut, 1.0f};
    brainId_ = system_.createBrain(output_, brainConfig_);
    brain_ = system_.brain(brainId_);
#endif
}

#if defined(HBN_HAS_CINERIG)
cinerig::TargetRef CameraService::Impl::targetRef(World& world, const PersistentId target,
                                                  const PersistentId self) const {
    if (!target.valid() || target == self) {
        return {};
    }
    const auto group = groups_.find(target);
    if (group != groups_.end()) {
        return cinerig::TargetRef::group(group->second.group);
    }
    if (targetTransform(world, target) != nullptr) {
        return cinerig::TargetRef::entity(target.value);
    }
    return {};
}

bool CameraService::Impl::syncGroups(World& world, std::string* error) {
    entt::registry& registry = world.registry();
    const auto view = registry.view<CameraTargetGroup>();
    std::unordered_set<PersistentId> seen;
    seen.reserve(view.size());

    for (const entt::entity entity : view) {
        const PersistentId id = world.persistentId(entity);
        if (!id.valid()) {
            continue;
        }
        const CameraTargetGroup* config = registry.try_get<CameraTargetGroup>(entity);
        if (config == nullptr) {
            continue;
        }

        seen.insert(id);
        auto [iterator, inserted] = groups_.try_emplace(id);
        GroupEntry& entry = iterator->second;
        if (inserted) {
            auto group = std::make_unique<cinerig::targets::TargetGroup>(entityWorld_);
            group->updateMethod = cinerig::targets::TargetGroup::GroupUpdateMethod::Late;
            group->groupEntity = id.value;
            entry.group = system_.createTargetGroup(std::move(group));
            if (entry.group == 0) {
                groups_.erase(iterator);
                if (error != nullptr) {
                    *error = "failed to create CineRig target group";
                }
                return false;
            }
        }

        auto* target =
            dynamic_cast<cinerig::targets::TargetGroup*>(system_.targetGroup(entry.group));
        if (target == nullptr) {
            if (error != nullptr) {
                *error = "CineRig target group is unavailable";
            }
            return false;
        }
        if (!sameTargetMembers(entry.members, config->members)) {
            target->clear();
            for (const CameraTargetGroupMember& member : config->members) {
                if (member.target.valid() && member.target != id) {
                    target->addMember(member.target.value, member.weight, member.radius);
                }
            }
            entry.members = config->members;
        }
        target->positionMode = config->positionMode == CameraTargetGroupPositionMode::Center
                                   ? cinerig::targets::TargetGroup::PositionMode::GroupCenter
                                   : cinerig::targets::TargetGroup::PositionMode::GroupAverage;
        target->rotationMode = config->rotationMode == CameraTargetGroupRotationMode::Manual
                                   ? cinerig::targets::TargetGroup::RotationMode::Manual
                                   : cinerig::targets::TargetGroup::RotationMode::GroupAverage;
        target->groupEntity = id.value;
    }

    for (auto iterator = groups_.begin(); iterator != groups_.end();) {
        if (seen.contains(iterator->first)) {
            ++iterator;
            continue;
        }
        system_.destroyTargetGroup(iterator->second.group);
        iterator = groups_.erase(iterator);
    }
    return true;
}

void CameraService::Impl::configureTargets(cinerig::VirtualCamera& camera, const CameraRig& rig,
                                           World& world) {
    const PersistentId self = PersistentId(camera.ownerEntity);
    const cinerig::TargetRef follow = targetRef(world, rig.followTarget, self);
    const cinerig::TargetRef lookAt = targetRef(world, rig.lookAtTarget, self);
    const bool wantsThirdPersonFollow =
        rig.bodyMode == CameraBodyMode::ThirdPersonFollow && follow.isValid();
    const bool wantsFollow = !wantsThirdPersonFollow && follow.isValid();
    const bool wantsThirdPersonAim = rig.aimMode == CameraAimMode::ThirdPersonAim;
    const bool wantsHardLookAt = !wantsThirdPersonAim && lookAt.isValid();

    cinerig::CameraComponent* body = camera.component(cinerig::Stage::Body);
    cinerig::CameraComponent* aim = camera.component(cinerig::Stage::Aim);
    const bool bodyMatches =
        wantsThirdPersonFollow
            ? dynamic_cast<cinerig::ThirdPersonFollow*>(body) != nullptr
            : (wantsFollow ? dynamic_cast<cinerig::Follow*>(body) != nullptr : body == nullptr);
    const bool aimMatches =
        wantsHardLookAt ? dynamic_cast<cinerig::HardLookAt*>(aim) != nullptr : aim == nullptr;
    if (!bodyMatches || !aimMatches) {
        camera.pipeline().clear();
        body = nullptr;
        aim = nullptr;
        if (wantsThirdPersonFollow) {
            body = camera.pipeline().set(cinerig::Stage::Body,
                                         std::make_unique<cinerig::ThirdPersonFollow>());
        } else if (wantsFollow) {
            body = camera.pipeline().set(cinerig::Stage::Body, std::make_unique<cinerig::Follow>());
        }
        if (wantsHardLookAt) {
            aim =
                camera.pipeline().set(cinerig::Stage::Aim, std::make_unique<cinerig::HardLookAt>());
        }
    }

    if (auto* followBody = dynamic_cast<cinerig::Follow*>(body)) {
        const float damping =
            std::isfinite(rig.followDamping) ? std::max(0.0f, rig.followDamping) : 0.0f;
        followBody->followOffset = toCineRig(rig.followOffset);
        followBody->trackerSettings.bindingMode = cinerig::BindingMode::WorldSpace;
        followBody->trackerSettings.positionDamping = {damping, damping, damping};
        followBody->trackerSettings.rotationDamping = {damping, damping, damping};
        followBody->trackerSettings.validate();
    } else if (auto* thirdPersonBody = dynamic_cast<cinerig::ThirdPersonFollow*>(body)) {
        thirdPersonBody->shoulderOffset = toCineRig(rig.thirdPersonShoulderOffset);
        thirdPersonBody->damping = toCineRig(rig.thirdPersonDamping);
        thirdPersonBody->verticalArmLength = rig.thirdPersonVerticalArmLength;
        thirdPersonBody->cameraSide = rig.thirdPersonCameraSide;
        thirdPersonBody->cameraDistance = std::max(0.0f, rig.thirdPersonCameraDistance);
        thirdPersonBody->avoidObstacles.enabled = false;
        thirdPersonBody->validate();
    }
    if (auto* hardLookAt = dynamic_cast<cinerig::HardLookAt*>(aim)) {
        hardLookAt->lookAtOffset = toCineRig(rig.lookAtOffset);
    }

    cinerig::ThirdPersonAim* proceduralAim = nullptr;
    for (std::size_t index = 0; index < camera.extensionCount(); ++index) {
        proceduralAim = dynamic_cast<cinerig::ThirdPersonAim*>(camera.extension(index));
        if (proceduralAim != nullptr) {
            break;
        }
    }
    if (wantsThirdPersonAim && proceduralAim == nullptr) {
        auto extension = std::make_unique<cinerig::ThirdPersonAim>();
        proceduralAim = extension.get();
        camera.addExtension(std::move(extension));
    } else if (!wantsThirdPersonAim && proceduralAim != nullptr) {
        camera.removeExtension(proceduralAim);
        proceduralAim = nullptr;
    }
    if (proceduralAim != nullptr) {
        proceduralAim->aimDistance = rig.thirdPersonAimDistance;
        proceduralAim->noiseCancellation = rig.thirdPersonNoiseCancellation;
        proceduralAim->validate();
    }

    cinerig::Deoccluder* deoccluder = nullptr;
    for (std::size_t index = 0; index < camera.extensionCount(); ++index) {
        deoccluder = dynamic_cast<cinerig::Deoccluder*>(camera.extension(index));
        if (deoccluder != nullptr) {
            break;
        }
    }
    if (rig.occlusionEnabled && deoccluder == nullptr) {
        auto extension = std::make_unique<cinerig::Deoccluder>();
        deoccluder = extension.get();
        camera.addExtension(std::move(extension));
    } else if (!rig.occlusionEnabled && deoccluder != nullptr) {
        camera.removeExtension(deoccluder);
        deoccluder = nullptr;
    }
    if (deoccluder != nullptr) {
        deoccluder->collideAgainst = cinerig::LayerMask{rig.occlusionMask};
        deoccluder->ignoreEntity = camera.ownerEntity;
        deoccluder->minimumDistanceFromTarget = std::isfinite(rig.occlusionMinimumDistance)
                                                    ? std::max(0.01f, rig.occlusionMinimumDistance)
                                                    : 0.3f;
        deoccluder->avoidObstacles.enabled = true;
        deoccluder->avoidObstacles.cameraRadius =
            std::isfinite(rig.occlusionRadius) ? std::max(0.0f, rig.occlusionRadius) : 0.0f;
        deoccluder->avoidObstacles.damping =
            std::isfinite(rig.occlusionDamping) ? std::max(0.0f, rig.occlusionDamping) : 0.0f;
        deoccluder->avoidObstacles.dampingWhenOccluded =
            std::isfinite(rig.occlusionDampingWhenOccluded)
                ? std::max(0.0f, rig.occlusionDampingWhenOccluded)
                : 0.0f;
        deoccluder->avoidObstacles.useFollowTarget.enabled = false;
        deoccluder->validate();
    }

    camera.targets.tracking = follow;
    camera.targets.lookAt = lookAt;
    camera.targets.customLookAt = lookAt.isValid();
}
#endif

bool CameraService::Impl::syncRigs(World& world, std::string* error) {
#if !defined(HBN_HAS_CINERIG)
    (void)error;
#endif
    entt::registry& registry = world.registry();
    const auto view = registry.view<CameraRig>();
    std::unordered_set<PersistentId> seen;
    seen.reserve(view.size());

    for (const entt::entity entity : view) {
        const PersistentId id = world.persistentId(entity);
        if (!id.valid()) {
            continue;
        }
        const CameraRig* rig = registry.try_get<CameraRig>(entity);
        if (rig == nullptr) {
            continue;
        }

        seen.insert(id);
        auto [iterator, inserted] = rigs_.try_emplace(id);
        RigEntry& entry = iterator->second;
        if (inserted) {
            entry.id = id;
            ++stats_.created;
#if defined(HBN_HAS_CINERIG)
            const std::string name = "CameraRig " + std::to_string(id.value);
            entry.camera = system_.createCamera<cinerig::VirtualCamera>(name);
            if (entry.camera == 0) {
                rigs_.erase(iterator);
                --stats_.created;
                if (error != nullptr) {
                    *error = "failed to create CineRig virtual camera";
                }
                return false;
            }
#endif
        }
        entry.rig = *rig;

#if defined(HBN_HAS_CINERIG)
        cinerig::VirtualCamera* camera = system_.camera(entry.camera);
        if (camera == nullptr) {
            if (error != nullptr) {
                *error = "CineRig virtual camera is unavailable";
            }
            return false;
        }
        camera->ownerEntity = id.value;
        camera->priority = cinerig::PrioritySettings(rig->priority);
        camera->lens = toCineRigLens(*rig);
        camera->lens.aspect = aspect_;
        configureTargets(*camera, *rig, world);
        system_.setCameraEnabled(entry.camera, rig->enabled);
#endif
    }

    for (auto iterator = rigs_.begin(); iterator != rigs_.end();) {
        if (seen.contains(iterator->first)) {
            ++iterator;
            continue;
        }
#if defined(HBN_HAS_CINERIG)
        system_.destroyCamera(iterator->second.camera);
#endif
        iterator = rigs_.erase(iterator);
        ++stats_.destroyed;
    }
    return true;
}

void CameraService::Impl::updateFallbackFrame(World& world) {
    RigEntry* best = nullptr;
    for (auto& [id, entry] : rigs_) {
        (void)id;
        if (!entry.rig.enabled) {
            continue;
        }
        if (best == nullptr || entry.rig.priority > best->rig.priority) {
            best = &entry;
        }
    }
    if (best == nullptr) {
        clearFrame();
        return;
    }

    const LocalTransform* rigTransform = targetTransform(world, best->id);
    const bool selfFollow = best->rig.followTarget == best->id;
    const bool selfLookAt = best->rig.lookAtTarget == best->id;
    const LocalTransform* followTransform =
        selfFollow ? nullptr : targetTransform(world, best->rig.followTarget);
    const LocalTransform* lookAtTransform =
        selfLookAt ? nullptr : targetTransform(world, best->rig.lookAtTarget);
    if (rigTransform == nullptr && followTransform == nullptr) {
        clearFrame();
        return;
    }

    Vec3 position{};
    Quat rotation = Quat::identity();
    const bool thirdPersonBody =
        followTransform != nullptr && best->rig.bodyMode == CameraBodyMode::ThirdPersonFollow;
    if (followTransform != nullptr) {
        position = thirdPersonBody
                       ? thirdPersonFallbackPosition(*followTransform, best->rig)
                       : addVec(followTransform->position,
                                rotateVec(followTransform->rotation, best->rig.followOffset));
        rotation = followTransform->rotation;
    } else {
        position = rigTransform->position;
        rotation = rigTransform->rotation;
    }
    const bool proceduralAim =
        thirdPersonBody && best->rig.aimMode == CameraAimMode::ThirdPersonAim;
    if (lookAtTransform != nullptr && !proceduralAim) {
        const Vec3 lookAtPosition =
            addVec(lookAtTransform->position,
                   rotateVec(lookAtTransform->rotation, best->rig.lookAtOffset));
        const Vec3 direction = {
            lookAtPosition.x - position.x,
            lookAtPosition.y - position.y,
            lookAtPosition.z - position.z,
        };
        if (dotVec(direction, direction) > 1.0e-12f) {
            rotation = lookRotation(direction, worldUp_);
        }
    }

    frame_.hasCamera = true;
    frame_.camera = best->id;
    frame_.priority = best->rig.priority;
    frame_.position = position;
    frame_.rotation = applyDutch(rotation, best->rig.dutchDegrees);
    frame_.fieldOfView = best->rig.fieldOfView;
    frame_.nearClip = best->rig.nearClip;
    frame_.farClip = best->rig.farClip;
    frame_.orthographic = best->rig.orthographic;
    frame_.orthographicSize = best->rig.orthographicSize;
    frame_.dutchDegrees = best->rig.dutchDegrees;
    frame_.aspect = aspect_;
    frame_.cullingMask = best->rig.cullingMask;
    frame_.clearColor = best->rig.clearColor;
    stats_.active = 1;
    stats_.blending = false;
}

bool CameraService::Impl::update(World& world, const float dt, std::string* error) {
    if (error != nullptr) {
        error->clear();
    }
    const float delta = std::isfinite(dt) && dt > 0.0f ? dt : 0.0f;
    time_ += delta;
    ++frameIndex_;
    frame_ = {};
    stats_.rigs = 0;
    stats_.targetGroups = 0;
    stats_.active = 0;
    stats_.blending = false;

#if defined(HBN_HAS_CINERIG)
    if (!syncGroups(world, error)) {
        return false;
    }
    stats_.targetGroups = groups_.size();
#endif
    if (!syncRigs(world, error)) {
        return false;
    }
    stats_.rigs = rigs_.size();

#if defined(HBN_HAS_CINERIG)
    entityWorld_.bind(&world);
    entityWorld_.setDeltaTime(delta);
    entityWorld_.setTime(time_);
    entityWorld_.setFrame(frameIndex_);
    entityWorld_.setWorldUp(worldUp_);
    entityWorld_.setViewportSize(viewportWidth_, viewportHeight_);
    if (brain_ == nullptr) {
        if (error != nullptr) {
            *error = "CineRig camera brain is unavailable";
        }
        return false;
    }
    brain_->manualUpdate(delta, frameIndex_);

    const cinerig::AppliedCamera& applied = output_.applied();
    frame_.hasCamera = applied.hasCamera;
    frame_.position = fromCineRig(applied.state.finalPosition());
    frame_.rotation = fromCineRig(applied.state.finalOrientation());
    frame_.fieldOfView = applied.state.lens.fieldOfView * (kPi / 180.0f);
    frame_.nearClip = applied.state.lens.nearClipPlane;
    frame_.farClip = applied.state.lens.farClipPlane;
    frame_.orthographic = applied.state.lens.orthographic;
    frame_.orthographicSize = applied.state.lens.orthographicSize;
    frame_.dutchDegrees = applied.state.lens.dutch;
    frame_.aspect = sanitizeAspect(applied.aspect);
    stats_.active = frame_.hasCamera ? 1 : 0;
    stats_.blending = frame_.hasCamera && brain_->isBlending();

    const cinerig::ICinemachineCamera* active = brain_->activeVirtualCamera();
    for (const auto& [id, entry] : rigs_) {
        if (active == system_.camera(entry.camera)) {
            frame_.camera = id;
            frame_.priority = entry.rig.priority;
            frame_.cullingMask = entry.rig.cullingMask;
            frame_.clearColor = entry.rig.clearColor;
            break;
        }
    }
#else
    updateFallbackFrame(world);
#endif
    return true;
}

void CameraService::Impl::setDefaultBlend(const float seconds, const CameraBlendStyle style) {
    const float duration = std::isfinite(seconds) && seconds > 0.0f ? seconds : 0.0f;
#if defined(HBN_HAS_CINERIG)
    cinerig::BlendStyle blendStyle = cinerig::BlendStyle::EaseInOut;
    switch (style) {
    case CameraBlendStyle::Cut:
        blendStyle = cinerig::BlendStyle::Cut;
        break;
    case CameraBlendStyle::Linear:
        blendStyle = cinerig::BlendStyle::Linear;
        break;
    case CameraBlendStyle::EaseInOut:
        blendStyle = cinerig::BlendStyle::EaseInOut;
        break;
    }
    brainConfig_.defaultBlend = {blendStyle, duration};
    if (brain_ != nullptr) {
        brain_->setConfig(brainConfig_);
    }
#else
    (void)style;
    (void)duration;
#endif
}

void CameraService::Impl::setAspect(const float aspect) noexcept {
    aspect_ = sanitizeAspect(aspect);
#if defined(HBN_HAS_CINERIG)
    output_.setAspect(aspect_);
#endif
}

void CameraService::Impl::setViewportSize(const float width, const float height) noexcept {
    viewportWidth_ = sanitizeClip(width, 1920.0f);
    viewportHeight_ = sanitizeClip(height, 1080.0f);
    setAspect(viewportWidth_ / viewportHeight_);
}

void CameraService::Impl::setWorldUp(const Vec3 up) noexcept {
    worldUp_ = up;
#if defined(HBN_HAS_CINERIG)
    system_.setWorldUp(toCineRig(worldUp_));
#endif
}

void CameraService::Impl::setOcclusionQuery(std::shared_ptr<CameraOcclusionQuery> query) {
#if defined(HBN_HAS_CINERIG)
    occlusion_.setQuery(std::move(query));
#else
    (void)query;
#endif
}

void CameraService::Impl::clearFrame() noexcept {
    frame_ = {};
    frame_.aspect = aspect_;
    stats_.active = 0;
    stats_.blending = false;
}

void CameraService::Impl::reset() noexcept {
#if defined(HBN_HAS_CINERIG)
    for (const auto& [id, entry] : rigs_) {
        (void)id;
        system_.destroyCamera(entry.camera);
    }
    if (brain_ != nullptr) {
        brain_->resetState();
    }
    for (const auto& [id, entry] : groups_) {
        (void)id;
        system_.destroyTargetGroup(entry.group);
    }
    groups_.clear();
    output_.reset();
    entityWorld_.reset();
    occlusion_.reset();
#endif
    rigs_.clear();
    frame_ = {};
    frame_.aspect = aspect_;
    stats_ = {};
    time_ = 0.0f;
    frameIndex_ = 0;
}

CameraService::CameraService() : impl_(std::make_unique<Impl>()) {}

CameraService::~CameraService() = default;

bool CameraService::update(World& world, const float dt, std::string* error) {
    return impl_->update(world, dt, error);
}

void CameraService::setDefaultBlend(const float seconds, const CameraBlendStyle style) {
    impl_->setDefaultBlend(seconds, style);
}

void CameraService::setAspect(const float aspect) noexcept { impl_->setAspect(aspect); }

void CameraService::setViewportSize(const float width, const float height) noexcept {
    impl_->setViewportSize(width, height);
}

void CameraService::setWorldUp(const Vec3 up) noexcept { impl_->setWorldUp(up); }

void CameraService::setOcclusionQuery(std::shared_ptr<CameraOcclusionQuery> query) {
    impl_->setOcclusionQuery(std::move(query));
}

const CameraFrame& CameraService::frame() const noexcept { return impl_->frame(); }

const CameraServiceStats& CameraService::stats() const noexcept { return impl_->stats(); }

std::size_t CameraService::cameraCount() const noexcept { return impl_->cameraCount(); }

bool CameraService::isBlending() const noexcept { return impl_->isBlending(); }

void CameraService::reset() noexcept { impl_->reset(); }

bool cinematicBlendingAvailable() noexcept {
#if defined(HBN_HAS_CINERIG)
    return true;
#else
    return false;
#endif
}

CameraRigSystem::CameraRigSystem(CameraService& service) noexcept : service_(&service) {}

bool CameraRigSystem::update(World& world, const float dt, std::string* error) {
    return service_ != nullptr && service_->update(world, dt, error);
}

const CameraFrame& CameraRigSystem::frame() const noexcept {
    static const CameraFrame kEmpty{};
    return service_ != nullptr ? service_->frame() : kEmpty;
}

const CameraServiceStats& CameraRigSystem::stats() const noexcept {
    static const CameraServiceStats kEmpty{};
    return service_ != nullptr ? service_->stats() : kEmpty;
}

} // namespace hbn::camera
