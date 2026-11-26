#include <hbn/camera/camera.hpp>

#include <hbn/world/components.hpp>
#include <hbn/world/world.hpp>

#if defined(HBN_HAS_CINERIG)
#include <cinerig/cinerig.hpp>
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

    bool syncRigs(World& world, std::string* error);
    void updateFallbackFrame(World& world);
    void clearFrame() noexcept;

    CameraFrame frame_{};
    CameraServiceStats stats_{};
    std::unordered_map<PersistentId, RigEntry, PersistentIdHash> rigs_;
    float aspect_ = 1.7777778f;
    float time_ = 0.0f;
    std::uint64_t frameIndex_ = 0;
    Vec3 worldUp_{0.0f, 1.0f, 0.0f};
    float viewportWidth_ = 1920.0f;
    float viewportHeight_ = 1080.0f;

#if defined(HBN_HAS_CINERIG)
    EntityWorldAdapter entityWorld_{};
    CameraOutputAdapter output_{};
    cinerig::CameraSystem system_{entityWorld_};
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

    const entt::entity entity = world.lookup(best->id);
    const LocalTransform* transform =
        entity == entt::null ? nullptr : world.registry().try_get<LocalTransform>(entity);
    if (transform == nullptr) {
        clearFrame();
        return;
    }

    frame_.hasCamera = true;
    frame_.camera = best->id;
    frame_.priority = best->rig.priority;
    frame_.position = transform->position;
    frame_.rotation = applyDutch(transform->rotation, best->rig.dutchDegrees);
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
    stats_.active = 0;
    stats_.blending = false;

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
    output_.reset();
    entityWorld_.reset();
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
