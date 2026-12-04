#include <hbn/editor/editor_inspector.hpp>

#include <hbn/scene/components.hpp>
#include <hbn/world/components.hpp>
#include <hbn/world/world.hpp>

#include <algorithm>
#include <cmath>
#include <unordered_set>
#include <utility>

namespace hbn::editor {
namespace {

void setError(std::string* error, std::string message) {
    if (error != nullptr) {
        *error = std::move(message);
    }
}

bool finite(const hbn::Vec3& value) {
    return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z);
}

bool finite(const hbn::Quat& value) {
    return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z) &&
           std::isfinite(value.w);
}

bool finite(const hbn::Vec4& value) {
    return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z) &&
           std::isfinite(value.w);
}

bool finite(const hbn::Vec2& value) { return std::isfinite(value.x) && std::isfinite(value.y); }

constexpr float kPi = 3.14159265358979323846F;
constexpr float kRadiansPerDegree = kPi / 180.0F;

hbn::Quat normalized(const hbn::Quat& rotation) {
    const float lengthSquared = rotation.x * rotation.x + rotation.y * rotation.y +
                                rotation.z * rotation.z + rotation.w * rotation.w;
    if (!(lengthSquared > 1.0e-12F)) {
        return hbn::Quat::identity();
    }
    const float inverseLength = 1.0F / std::sqrt(lengthSquared);
    return hbn::Quat{rotation.x * inverseLength, rotation.y * inverseLength,
                     rotation.z * inverseLength, rotation.w * inverseLength};
}

struct EditorPose {
    hbn::Vec3 position{};
    hbn::Quat rotation{};
    hbn::Vec3 scale{1.0F, 1.0F, 1.0F};
};

EditorPose worldPose(const hbn::World& world, const entt::entity entity, const int depth = 0) {
    const auto* transform = world.registry().try_get<hbn::LocalTransform>(entity);
    if (transform == nullptr) {
        return {};
    }
    const auto* parent = world.registry().try_get<hbn::Parent>(entity);
    if (depth >= 64 || parent == nullptr || parent->value == entt::null ||
        !world.registry().valid(parent->value) || parent->value == entity) {
        return {transform->position, transform->rotation, transform->scale};
    }
    const EditorPose parentPose = worldPose(world, parent->value, depth + 1);
    const hbn::Vec3 scaled{transform->position.x * parentPose.scale.x,
                           transform->position.y * parentPose.scale.y,
                           transform->position.z * parentPose.scale.z};
    const hbn::Vec3 offset = rotateVector(parentPose.rotation, scaled);
    return {hbn::Vec3{parentPose.position.x + offset.x, parentPose.position.y + offset.y,
                      parentPose.position.z + offset.z},
            normalized(hbn::Quat{parentPose.rotation.w * transform->rotation.x +
                                     parentPose.rotation.x * transform->rotation.w +
                                     parentPose.rotation.y * transform->rotation.z -
                                     parentPose.rotation.z * transform->rotation.y,
                                 parentPose.rotation.w * transform->rotation.y -
                                     parentPose.rotation.x * transform->rotation.z +
                                     parentPose.rotation.y * transform->rotation.w +
                                     parentPose.rotation.z * transform->rotation.x,
                                 parentPose.rotation.w * transform->rotation.z +
                                     parentPose.rotation.x * transform->rotation.y -
                                     parentPose.rotation.y * transform->rotation.x +
                                     parentPose.rotation.z * transform->rotation.w,
                                 parentPose.rotation.w * transform->rotation.w -
                                     parentPose.rotation.x * transform->rotation.x -
                                     parentPose.rotation.y * transform->rotation.y -
                                     parentPose.rotation.z * transform->rotation.z}),
            hbn::Vec3{parentPose.scale.x * transform->scale.x,
                      parentPose.scale.y * transform->scale.y,
                      parentPose.scale.z * transform->scale.z}};
}

template <typename T>
bool addComponentIfMissing(hbn::World& world, const entt::entity entity,
                           const std::string_view name, std::string* error) {
    if (world.registry().try_get<T>(entity) != nullptr) {
        setError(error, "entity already has " + std::string(name));
        return false;
    }
    world.commands().addComponent<T>(entity, T{});
    return true;
}

template <typename T>
bool removeComponentIfPresent(hbn::World& world, const entt::entity entity,
                              const std::string_view name, std::string* error) {
    if (world.registry().try_get<T>(entity) == nullptr) {
        setError(error, "entity has no " + std::string(name));
        return false;
    }
    world.commands().removeComponent<T>(entity);
    return true;
}

} // namespace

hbn::Vec3 quaternionToEulerDegrees(const hbn::Quat& rotation) {
    const hbn::Quat q = normalized(rotation);
    const float sinPitch = std::clamp(2.0F * (q.w * q.y - q.z * q.x), -1.0F, 1.0F);
    const float pitch = std::asin(sinPitch);
    const float roll =
        std::atan2(2.0F * (q.w * q.x + q.y * q.z), 1.0F - 2.0F * (q.x * q.x + q.y * q.y));
    const float yaw =
        std::atan2(2.0F * (q.w * q.z + q.x * q.y), 1.0F - 2.0F * (q.y * q.y + q.z * q.z));
    return {roll / kRadiansPerDegree, pitch / kRadiansPerDegree, yaw / kRadiansPerDegree};
}

hbn::Quat eulerDegreesToQuaternion(const hbn::Vec3& degrees) {
    const float halfRoll = degrees.x * kRadiansPerDegree * 0.5F;
    const float halfPitch = degrees.y * kRadiansPerDegree * 0.5F;
    const float halfYaw = degrees.z * kRadiansPerDegree * 0.5F;
    const float cr = std::cos(halfRoll);
    const float sr = std::sin(halfRoll);
    const float cp = std::cos(halfPitch);
    const float sp = std::sin(halfPitch);
    const float cy = std::cos(halfYaw);
    const float sy = std::sin(halfYaw);
    return {sr * cp * cy - cr * sp * sy, cr * sp * cy + sr * cp * sy, cr * cp * sy - sr * sp * cy,
            cr * cp * cy + sr * sp * sy};
}

hbn::Quat rotateQuaternionAroundAxis(const hbn::Quat& rotation, const hbn::Vec3& axis,
                                     const float radians) {
    const float axisLengthSquared = axis.x * axis.x + axis.y * axis.y + axis.z * axis.z;
    if (!(axisLengthSquared > 1.0e-12F)) {
        return normalized(rotation);
    }
    const float inverseAxisLength = 1.0F / std::sqrt(axisLengthSquared);
    const float halfAngle = radians * 0.5F;
    const float sine = std::sin(halfAngle);
    const hbn::Quat delta{axis.x * inverseAxisLength * sine, axis.y * inverseAxisLength * sine,
                          axis.z * inverseAxisLength * sine, std::cos(halfAngle)};
    const hbn::Quat value = normalized(rotation);
    return normalized(
        hbn::Quat{delta.w * value.x + delta.x * value.w + delta.y * value.z - delta.z * value.y,
                  delta.w * value.y - delta.x * value.z + delta.y * value.w + delta.z * value.x,
                  delta.w * value.z + delta.x * value.y - delta.y * value.x + delta.z * value.w,
                  delta.w * value.w - delta.x * value.x - delta.y * value.y - delta.z * value.z});
}
hbn::Vec3 rotateVector(const hbn::Quat& rotation, const hbn::Vec3& value) {
    const hbn::Quat q = normalized(rotation);
    const hbn::Vec3 qv{q.x, q.y, q.z};
    const hbn::Vec3 t{2.0F * (qv.y * value.z - qv.z * value.y),
                      2.0F * (qv.z * value.x - qv.x * value.z),
                      2.0F * (qv.x * value.y - qv.y * value.x)};
    return {value.x + q.w * t.x + qv.y * t.z - qv.z * t.y,
            value.y + q.w * t.y + qv.z * t.x - qv.x * t.z,
            value.z + q.w * t.z + qv.x * t.y - qv.y * t.x};
}
EditorInspector::EditorInspector(hbn::World& world) : world_(&world) {}

void EditorInspector::setWorld(hbn::World& world) { world_ = &world; }

bool EditorInspector::read(const hbn::PersistentId id, EditorTransform& transform) const {
    if (world_ == nullptr || !id.valid()) {
        return false;
    }
    const entt::entity entity = world_->lookup(id);
    if (entity == entt::null) {
        return false;
    }
    const auto* local = world_->registry().try_get<hbn::LocalTransform>(entity);
    if (local == nullptr) {
        return false;
    }
    transform.position = local->position;
    transform.rotation = local->rotation;
    transform.scale = local->scale;
    return true;
}

bool EditorInspector::apply(const hbn::PersistentId id, const EditorTransform& transform,
                            std::string* error) {
    if (world_ == nullptr || !id.valid()) {
        setError(error, "no selection");
        return false;
    }
    if (!finite(transform.position) || !finite(transform.rotation) || !finite(transform.scale)) {
        setError(error, "transform contains a non-finite value");
        return false;
    }
    const entt::entity entity = world_->lookup(id);
    if (entity == entt::null) {
        setError(error, "entity is not in the editor world");
        return false;
    }
    auto* local = world_->registry().try_get<hbn::LocalTransform>(entity);
    if (local == nullptr) {
        setError(error, "entity has no LocalTransform");
        return false;
    }
    const float rotationLengthSquared =
        transform.rotation.x * transform.rotation.x + transform.rotation.y * transform.rotation.y +
        transform.rotation.z * transform.rotation.z + transform.rotation.w * transform.rotation.w;
    if (!(rotationLengthSquared > 1.0e-12F)) {
        setError(error, "rotation quaternion has zero length");
        return false;
    }
    const float inverseRotationLength = 1.0F / std::sqrt(rotationLengthSquared);
    local->position = transform.position;
    local->rotation = hbn::Quat{
        transform.rotation.x * inverseRotationLength, transform.rotation.y * inverseRotationLength,
        transform.rotation.z * inverseRotationLength, transform.rotation.w * inverseRotationLength};
    local->scale = transform.scale;
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool EditorInspector::addTransform(const hbn::PersistentId id, const EditorTransform& transform,
                                   std::string* error) {
    if (world_ == nullptr || !id.valid()) {
        setError(error, "no selection");
        return false;
    }
    if (!finite(transform.position) || !finite(transform.rotation) || !finite(transform.scale)) {
        setError(error, "transform contains a non-finite value");
        return false;
    }
    const float rotationLengthSquared =
        transform.rotation.x * transform.rotation.x + transform.rotation.y * transform.rotation.y +
        transform.rotation.z * transform.rotation.z + transform.rotation.w * transform.rotation.w;
    if (!(rotationLengthSquared > 1.0e-12F)) {
        setError(error, "rotation quaternion has zero length");
        return false;
    }
    const entt::entity entity = world_->lookup(id);
    if (entity == entt::null) {
        setError(error, "entity is not in the editor world");
        return false;
    }
    if (world_->registry().try_get<hbn::LocalTransform>(entity) != nullptr) {
        setError(error, "entity already has a LocalTransform");
        return false;
    }
    const float inverseRotationLength = 1.0F / std::sqrt(rotationLengthSquared);
    hbn::World* world = world_;
    world_->commands().withComponent(
        entity, [world, transform, inverseRotationLength](const entt::entity target) {
            world->registry().emplace<hbn::LocalTransform>(
                target, hbn::LocalTransform{transform.position,
                                            hbn::Quat{transform.rotation.x * inverseRotationLength,
                                                      transform.rotation.y * inverseRotationLength,
                                                      transform.rotation.z * inverseRotationLength,
                                                      transform.rotation.w * inverseRotationLength},
                                            transform.scale});
        });
    world_->endFrame(0.0F);
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool EditorInspector::removeTransform(const hbn::PersistentId id, std::string* error) {
    if (world_ == nullptr || !id.valid()) {
        setError(error, "no selection");
        return false;
    }
    const entt::entity entity = world_->lookup(id);
    if (entity == entt::null) {
        setError(error, "entity is not in the editor world");
        return false;
    }
    if (world_->registry().try_get<hbn::LocalTransform>(entity) == nullptr) {
        setError(error, "entity has no LocalTransform");
        return false;
    }
    hbn::World* world = world_;
    world_->commands().withComponent(entity, [world](const entt::entity target) {
        world->registry().remove<hbn::LocalTransform>(target);
    });
    world_->endFrame(0.0F);
    if (error != nullptr) {
        error->clear();
    }
    return true;
}
bool EditorInspector::addComponent(const hbn::PersistentId id, const std::string_view type,
                                   std::string* error) {
    if (world_ == nullptr || !id.valid()) {
        setError(error, "no selection");
        return false;
    }
    const entt::entity entity = world_->lookup(id);
    if (entity == entt::null) {
        setError(error, "entity is not in the editor world");
        return false;
    }
    if (type == "Ragdoll" && world_->registry().try_get<hbn::LocalTransform>(entity) == nullptr) {
        setError(error, "ragdoll requires a LocalTransform");
        return false;
    }
    if (type == "Collider" &&
        world_->registry().try_get<hbn::CompoundCollider>(entity) != nullptr) {
        setError(error, "entity already has a CompoundCollider");
        return false;
    }
    if ((type == "CompoundCollider" || type == "Compound") &&
        world_->registry().try_get<hbn::Collider>(entity) != nullptr) {
        setError(error, "entity already has a Collider");
        return false;
    }
    bool known = true;
    bool added = false;
    if (type == "Camera") {
        added = addComponentIfMissing<hbn::Camera>(*world_, entity, type, error);
    } else if (type == "Light") {
        added = addComponentIfMissing<hbn::Light>(*world_, entity, type, error);
    } else if (type == "MeshRenderer") {
        added = addComponentIfMissing<hbn::MeshRenderer>(*world_, entity, type, error);
    } else if (type == "SpriteRenderer" || type == "Sprite") {
        added =
            addComponentIfMissing<hbn::SpriteRenderer>(*world_, entity, "SpriteRenderer", error);
    } else if (type == "SpriteMask" || type == "Sprite Mask") {
        added = addComponentIfMissing<hbn::SpriteMask>(*world_, entity, "SpriteMask", error);
    } else if (type == "PlanarLight" || type == "Planar Light" ||
               type == "2D/Planar Light") {
        added = addComponentIfMissing<hbn::PlanarLight>(*world_, entity, "PlanarLight", error);
    } else if (type == "PlanarShadowCaster" || type == "Planar Shadow Caster" ||
               type == "2D/Planar Shadow Caster") {
        added = addComponentIfMissing<hbn::PlanarShadowCaster>(*world_, entity,
                                                               "PlanarShadowCaster", error);
    } else if (type == "PlanarLightSettings" || type == "Planar Light Settings" ||
               type == "2D/Planar Light Settings") {
        added = addComponentIfMissing<hbn::PlanarLightSettings>(*world_, entity,
                                                                "PlanarLightSettings", error);
    } else if (type == "Script") {
        added = addComponentIfMissing<hbn::Script>(*world_, entity, type, error);
    } else if (type == "AudioSource") {
        added = addComponentIfMissing<hbn::AudioSource>(*world_, entity, type, error);
    } else if (type == "VideoPlayer" || type == "Video") {
        added = addComponentIfMissing<hbn::VideoPlayer>(*world_, entity, "VideoPlayer", error);
    } else if (type == "AudioListener") {
        added = addComponentIfMissing<hbn::AudioListener>(*world_, entity, type, error);
    } else if (type == "AudioReverbZone") {
        added = addComponentIfMissing<hbn::AudioReverbZone>(*world_, entity, type, error);
    } else if (type == "Decal") {
        added = addComponentIfMissing<hbn::Decal>(*world_, entity, type, error);
    } else if (type == "ReflectionProbe") {
        added = addComponentIfMissing<hbn::ReflectionProbe>(*world_, entity, type, error);
    } else if (type == "LocalFogVolume") {
        added = addComponentIfMissing<hbn::LocalFogVolume>(*world_, entity, type, error);
    } else if (type == "RigidBody") {
        added = addComponentIfMissing<hbn::RigidBody>(*world_, entity, type, error);
    } else if (type == "Collider") {
        added = addComponentIfMissing<hbn::Collider>(*world_, entity, type, error);
    } else if (type == "CompoundCollider" || type == "Compound") {
        added = addComponentIfMissing<hbn::CompoundCollider>(*world_, entity, "CompoundCollider",
                                                             error);
    } else if (type == "CharacterController") {
        added = addComponentIfMissing<hbn::CharacterController>(*world_, entity, type, error);
    } else if (type == "Joint") {
        added = addComponentIfMissing<hbn::Joint>(*world_, entity, type, error);
    } else if (type == "RigidBody2D") {
        added = addComponentIfMissing<hbn::RigidBody2D>(*world_, entity, type, error);
    } else if (type == "Collider2D") {
        added = addComponentIfMissing<hbn::Collider2D>(*world_, entity, type, error);
    } else if (type == "Joint2D") {
        added = addComponentIfMissing<hbn::Joint2D>(*world_, entity, type, error);
    } else if (type == "WheeledVehicle" || type == "Vehicle") {
        added =
            addComponentIfMissing<hbn::WheeledVehicle>(*world_, entity, "WheeledVehicle", error);
    } else if (type == "WheeledVehicle2D" || type == "Vehicle2D") {
        added = addComponentIfMissing<hbn::WheeledVehicle2D>(*world_, entity, "WheeledVehicle2D",
                                                             error);
    } else if (type == "Ragdoll") {
        added = addComponentIfMissing<hbn::Ragdoll>(*world_, entity, "Ragdoll", error);
    } else if (type == "AnimationPlayer" || type == "Animation") {
        added =
            addComponentIfMissing<hbn::AnimationPlayer>(*world_, entity, "AnimationPlayer", error);
    } else if (type == "AnimationBlendTree" || type == "BlendTree") {
        added = addComponentIfMissing<hbn::AnimationBlendTree>(*world_, entity,
                                                               "AnimationBlendTree", error);
    } else if (type == "AnimationLOD" || type == "AnimatorLOD") {
        added = addComponentIfMissing<hbn::AnimationLOD>(*world_, entity, "AnimationLOD", error);
    } else if (type == "AnimationRig") {
        added = addComponentIfMissing<hbn::AnimationRig>(*world_, entity, type, error);
    } else if (type == "AnimationFootIK") {
        added = addComponentIfMissing<hbn::AnimationFootIK>(*world_, entity, type, error);
    } else if (type == "AnimationHandIK") {
        added = addComponentIfMissing<hbn::AnimationHandIK>(*world_, entity, type, error);
    } else if (type == "AnimationLookAtIK") {
        added = addComponentIfMissing<hbn::AnimationLookAtIK>(*world_, entity, type, error);
    } else if (type == "MorphWeights" || type == "Morph") {
        added = addComponentIfMissing<hbn::MorphWeights>(*world_, entity, "MorphWeights", error);
    } else if (type == "VfxEmitter" || type == "Vfx") {
        added = addComponentIfMissing<hbn::vfx::VfxEmitter>(*world_, entity, "VfxEmitter", error);
    } else if (type == "NavAgent") {
        added = addComponentIfMissing<hbn::NavAgent>(*world_, entity, type, error);
    } else if (type == "NavMeshVolume") {
        added = addComponentIfMissing<hbn::NavMeshVolume>(*world_, entity, type, error);
    } else if (type == "BehaviorTreeAgent" || type == "BehaviorTree") {
        added = addComponentIfMissing<hbn::BehaviorTreeAgent>(*world_, entity, "BehaviorTreeAgent",
                                                              error);
    } else {
        known = false;
    }
    if (!known) {
        setError(error, "unknown component type");
        return false;
    }
    if (!added) {
        return false;
    }
    world_->endFrame(0.0F);
    if (type == "WheeledVehicle" || type == "Vehicle") {
        hbn::WheeledVehicle* vehicle = world_->registry().try_get<hbn::WheeledVehicle>(entity);
        if (vehicle != nullptr && vehicle->wheels.empty()) {
            for (int index = 0; index < 4; ++index) {
                hbn::WheeledVehicleWheel wheel;
                wheel.position = {index % 2 == 0 ? -0.75F : 0.75F, -0.15F,
                                  index < 2 ? -1.0F : 1.0F};
                wheel.radius = 0.3F;
                wheel.width = 0.2F;
                wheel.suspensionMinLength = 0.15F;
                wheel.suspensionMaxLength = 0.45F;
                wheel.steerable = index < 2;
                vehicle->wheels.push_back(wheel);
            }
        }
    }
    if (type == "Ragdoll") {
        hbn::Ragdoll* ragdoll = world_->registry().try_get<hbn::Ragdoll>(entity);
        const auto* transform = world_->registry().try_get<hbn::LocalTransform>(entity);
        if (ragdoll != nullptr && ragdoll->bones.empty() && transform != nullptr) {
            hbn::RagdollBone bone;
            bone.entity = world_->persistentId(entity);
            bone.anchor = worldPose(*world_, entity).position;
            bone.radius = 0.08F;
            bone.halfHeight = std::max(0.0F, std::abs(transform->scale.y) * 0.5F - bone.radius);
            bone.mass = 5.0F;
            ragdoll->bones.push_back(bone);
        }
    }
    if (type == "CompoundCollider" || type == "Compound") {
        hbn::CompoundCollider* compound = world_->registry().try_get<hbn::CompoundCollider>(entity);
        if (compound != nullptr && compound->parts.empty()) {
            compound->parts.push_back(hbn::CompoundPart{});
        }
    }
    world_->endFrame(0.0F);
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool EditorInspector::removeComponent(const hbn::PersistentId id, const std::string_view type,
                                      std::string* error) {
    if (world_ == nullptr || !id.valid()) {
        setError(error, "no selection");
        return false;
    }
    const entt::entity entity = world_->lookup(id);
    if (entity == entt::null) {
        setError(error, "entity is not in the editor world");
        return false;
    }
    bool known = true;
    bool removed = false;
    if (type == "Camera") {
        removed = removeComponentIfPresent<hbn::Camera>(*world_, entity, type, error);
    } else if (type == "Light") {
        removed = removeComponentIfPresent<hbn::Light>(*world_, entity, type, error);
    } else if (type == "MeshRenderer") {
        removed = removeComponentIfPresent<hbn::MeshRenderer>(*world_, entity, type, error);
    } else if (type == "SpriteRenderer" || type == "Sprite") {
        removed =
            removeComponentIfPresent<hbn::SpriteRenderer>(*world_, entity, "SpriteRenderer", error);
    } else if (type == "SpriteMask" || type == "Sprite Mask") {
        removed = removeComponentIfPresent<hbn::SpriteMask>(*world_, entity, "SpriteMask", error);
    } else if (type == "PlanarLight" || type == "Planar Light" ||
               type == "2D/Planar Light") {
        removed = removeComponentIfPresent<hbn::PlanarLight>(*world_, entity, "PlanarLight", error);
    } else if (type == "PlanarShadowCaster" || type == "Planar Shadow Caster" ||
               type == "2D/Planar Shadow Caster") {
        removed = removeComponentIfPresent<hbn::PlanarShadowCaster>(*world_, entity,
                                                                    "PlanarShadowCaster", error);
    } else if (type == "PlanarLightSettings" || type == "Planar Light Settings" ||
               type == "2D/Planar Light Settings") {
        removed = removeComponentIfPresent<hbn::PlanarLightSettings>(*world_, entity,
                                                                     "PlanarLightSettings", error);
    } else if (type == "Script") {
        removed = removeComponentIfPresent<hbn::Script>(*world_, entity, type, error);
    } else if (type == "AudioSource") {
        removed = removeComponentIfPresent<hbn::AudioSource>(*world_, entity, type, error);
    } else if (type == "VideoPlayer" || type == "Video") {
        removed = removeComponentIfPresent<hbn::VideoPlayer>(*world_, entity, "VideoPlayer", error);
    } else if (type == "AudioListener") {
        removed = removeComponentIfPresent<hbn::AudioListener>(*world_, entity, type, error);
    } else if (type == "AudioReverbZone") {
        removed = removeComponentIfPresent<hbn::AudioReverbZone>(*world_, entity, type, error);
    } else if (type == "Decal") {
        removed = removeComponentIfPresent<hbn::Decal>(*world_, entity, type, error);
    } else if (type == "ReflectionProbe") {
        removed = removeComponentIfPresent<hbn::ReflectionProbe>(*world_, entity, type, error);
    } else if (type == "LocalFogVolume") {
        removed = removeComponentIfPresent<hbn::LocalFogVolume>(*world_, entity, type, error);
    } else if (type == "RigidBody") {
        removed = removeComponentIfPresent<hbn::RigidBody>(*world_, entity, type, error);
    } else if (type == "Collider") {
        removed = removeComponentIfPresent<hbn::Collider>(*world_, entity, type, error);
        if (removed && world_->registry().try_get<hbn::MeshCollisionSettings>(entity) != nullptr) {
            world_->commands().removeComponent<hbn::MeshCollisionSettings>(entity);
        }
    } else if (type == "CompoundCollider" || type == "Compound") {
        removed = removeComponentIfPresent<hbn::CompoundCollider>(*world_, entity,
                                                                  "CompoundCollider", error);
    } else if (type == "CharacterController") {
        removed = removeComponentIfPresent<hbn::CharacterController>(*world_, entity, type, error);
    } else if (type == "Joint") {
        removed = removeComponentIfPresent<hbn::Joint>(*world_, entity, type, error);
    } else if (type == "RigidBody2D") {
        removed = removeComponentIfPresent<hbn::RigidBody2D>(*world_, entity, type, error);
    } else if (type == "Collider2D") {
        removed = removeComponentIfPresent<hbn::Collider2D>(*world_, entity, type, error);
    } else if (type == "Joint2D") {
        removed = removeComponentIfPresent<hbn::Joint2D>(*world_, entity, type, error);
    } else if (type == "WheeledVehicle" || type == "Vehicle") {
        removed =
            removeComponentIfPresent<hbn::WheeledVehicle>(*world_, entity, "WheeledVehicle", error);
    } else if (type == "WheeledVehicle2D" || type == "Vehicle2D") {
        removed = removeComponentIfPresent<hbn::WheeledVehicle2D>(*world_, entity,
                                                                  "WheeledVehicle2D", error);
    } else if (type == "Ragdoll") {
        removed = removeComponentIfPresent<hbn::Ragdoll>(*world_, entity, "Ragdoll", error);
    } else if (type == "AnimationPlayer" || type == "Animation") {
        removed = removeComponentIfPresent<hbn::AnimationPlayer>(*world_, entity, "AnimationPlayer",
                                                                 error);
    } else if (type == "AnimationBlendTree" || type == "BlendTree") {
        removed = removeComponentIfPresent<hbn::AnimationBlendTree>(*world_, entity,
                                                                    "AnimationBlendTree", error);
    } else if (type == "AnimationLOD" || type == "AnimatorLOD") {
        removed =
            removeComponentIfPresent<hbn::AnimationLOD>(*world_, entity, "AnimationLOD", error);
    } else if (type == "AnimationRig") {
        removed = removeComponentIfPresent<hbn::AnimationRig>(*world_, entity, type, error);
    } else if (type == "AnimationFootIK") {
        removed = removeComponentIfPresent<hbn::AnimationFootIK>(*world_, entity, type, error);
    } else if (type == "AnimationHandIK") {
        removed = removeComponentIfPresent<hbn::AnimationHandIK>(*world_, entity, type, error);
    } else if (type == "AnimationLookAtIK") {
        removed = removeComponentIfPresent<hbn::AnimationLookAtIK>(*world_, entity, type, error);
    } else if (type == "VfxEmitter" || type == "Vfx") {
        removed =
            removeComponentIfPresent<hbn::vfx::VfxEmitter>(*world_, entity, "VfxEmitter", error);
    } else if (type == "NavAgent") {
        removed = removeComponentIfPresent<hbn::NavAgent>(*world_, entity, type, error);
    } else if (type == "NavMeshVolume") {
        removed = removeComponentIfPresent<hbn::NavMeshVolume>(*world_, entity, type, error);
    } else if (type == "BehaviorTreeAgent" || type == "BehaviorTree") {
        removed = removeComponentIfPresent<hbn::BehaviorTreeAgent>(*world_, entity,
                                                                   "BehaviorTreeAgent", error);
    } else if (type == "MorphWeights" || type == "Morph") {
        removed =
            removeComponentIfPresent<hbn::MorphWeights>(*world_, entity, "MorphWeights", error);
    } else {
        known = false;
    }
    if (!known) {
        setError(error, "unknown component type");
        return false;
    }
    if (!removed) {
        return false;
    }
    world_->endFrame(0.0F);
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool EditorInspector::readMetadata(const hbn::PersistentId id, EditorMetadata& metadata) const {
    if (world_ == nullptr || !id.valid()) {
        return false;
    }
    const entt::entity entity = world_->lookup(id);
    if (entity == entt::null) {
        return false;
    }
    const auto* name = world_->registry().try_get<hbn::Name>(entity);
    const auto* layer = world_->registry().try_get<hbn::Layer>(entity);
    const auto* disabled = world_->registry().try_get<hbn::Disabled>(entity);
    metadata.name = name != nullptr ? name->value : std::string{};
    metadata.layer = layer != nullptr ? layer->value : 0;
    metadata.disabled = disabled != nullptr && disabled->disabled();
    return true;
}

bool EditorInspector::applyMetadata(const hbn::PersistentId id, const EditorMetadata& metadata,
                                    std::string* error) {
    if (world_ == nullptr || !id.valid()) {
        setError(error, "no selection");
        return false;
    }
    if (metadata.name.empty()) {
        setError(error, "entity name must not be empty");
        return false;
    }
    const entt::entity entity = world_->lookup(id);
    if (entity == entt::null) {
        setError(error, "entity is not in the editor world");
        return false;
    }
    hbn::World* world = world_;
    world_->commands().withComponent(
        entity, [world, name = metadata.name, layer = metadata.layer,
                 disabled = metadata.disabled](const entt::entity target) {
            auto& registry = world->registry();
            registry.emplace_or_replace<hbn::Name>(target, hbn::Name{name});
            registry.emplace_or_replace<hbn::Layer>(target, hbn::Layer{layer});
            if (disabled) {
                registry.emplace_or_replace<hbn::Disabled>(target, hbn::Disabled{1});
            } else {
                registry.remove<hbn::Disabled>(target);
            }
        });
    world_->endFrame(0.0F);
    if (error != nullptr) {
        error->clear();
    }
    return true;
}
bool EditorInspector::readScript(const hbn::PersistentId id, EditorScriptSettings& script) const {
    if (world_ == nullptr || !id.valid()) {
        return false;
    }
    const entt::entity entity = world_->lookup(id);
    if (entity == entt::null) {
        return false;
    }
    const auto* component = world_->registry().try_get<hbn::Script>(entity);
    script = {};
    if (component != nullptr) {
        script.present = true;
        script.className = component->className;
        script.enabled = component->enabled;
    }
    return true;
}

bool EditorInspector::applyScript(const hbn::PersistentId id, const EditorScriptSettings& script,
                                  std::string* error) {
    if (world_ == nullptr || !id.valid()) {
        setError(error, "no selection");
        return false;
    }
    const entt::entity entity = world_->lookup(id);
    if (entity == entt::null) {
        setError(error, "entity is not in the editor world");
        return false;
    }
    hbn::World* world = world_;
    world_->commands().withComponent(entity, [world, className = script.className,
                                              enabled = script.enabled](const entt::entity target) {
        auto& registry = world->registry();
        if (className.empty()) {
            registry.remove<hbn::Script>(target);
            return;
        }
        if (auto* existing = registry.try_get<hbn::Script>(target)) {
            existing->className = className;
            existing->enabled = enabled;
            return;
        }
        hbn::Script component;
        component.className = className;
        component.enabled = enabled;
        registry.emplace<hbn::Script>(target, std::move(component));
    });
    world_->endFrame(0.0F);
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool EditorInspector::readScriptProperties(const hbn::PersistentId id,
                                           std::vector<hbn::ScriptProperty>& properties) const {
    if (world_ == nullptr || !id.valid()) {
        return false;
    }
    const entt::entity entity = world_->lookup(id);
    if (entity == entt::null) {
        return false;
    }
    properties.clear();
    const auto* script = world_->registry().try_get<hbn::Script>(entity);
    if (script != nullptr) {
        properties = script->properties;
    }
    return true;
}

bool EditorInspector::applyScriptProperties(const hbn::PersistentId id,
                                            const std::vector<hbn::ScriptProperty>& properties,
                                            std::string* error) {
    if (world_ == nullptr || !id.valid()) {
        setError(error, "no selection");
        return false;
    }
    const entt::entity entity = world_->lookup(id);
    if (entity == entt::null) {
        setError(error, "entity is not in the editor world");
        return false;
    }
    if (world_->registry().try_get<hbn::Script>(entity) == nullptr) {
        setError(error, "entity has no Script component");
        return false;
    }
    hbn::World* world = world_;
    world_->commands().withComponent(entity, [world, properties](const entt::entity target) {
        if (auto* script = world->registry().try_get<hbn::Script>(target)) {
            script->properties = properties;
        }
    });
    world_->endFrame(0.0F);
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool EditorInspector::addScriptProperty(const hbn::PersistentId id, const std::string_view name,
                                        const hbn::ScriptPropertyType type, std::string* error) {
    if (world_ == nullptr || !id.valid()) {
        setError(error, "no selection");
        return false;
    }
    if (name.empty()) {
        setError(error, "property name must not be empty");
        return false;
    }
    const entt::entity entity = world_->lookup(id);
    if (entity == entt::null) {
        setError(error, "entity is not in the editor world");
        return false;
    }
    const auto* script = world_->registry().try_get<hbn::Script>(entity);
    if (script == nullptr) {
        setError(error, "entity has no Script component");
        return false;
    }
    for (const hbn::ScriptProperty& property : script->properties) {
        if (property.name == name) {
            setError(error, "script property already exists");
            return false;
        }
    }
    hbn::World* world = world_;
    const std::string propertyName(name);
    world_->commands().withComponent(
        entity, [world, propertyName, type](const entt::entity target) {
            if (auto* component = world->registry().try_get<hbn::Script>(target)) {
                hbn::ScriptProperty property;
                property.name = propertyName;
                property.type = type;
                component->properties.push_back(std::move(property));
            }
        });
    world_->endFrame(0.0F);
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool EditorInspector::removeScriptProperty(const hbn::PersistentId id, const std::string_view name,
                                           std::string* error) {
    if (world_ == nullptr || !id.valid()) {
        setError(error, "no selection");
        return false;
    }
    const entt::entity entity = world_->lookup(id);
    if (entity == entt::null) {
        setError(error, "entity is not in the editor world");
        return false;
    }
    const auto* script = world_->registry().try_get<hbn::Script>(entity);
    if (script == nullptr) {
        setError(error, "entity has no Script component");
        return false;
    }
    const auto found =
        std::find_if(script->properties.begin(), script->properties.end(),
                     [name](const hbn::ScriptProperty& property) { return property.name == name; });
    if (found == script->properties.end()) {
        setError(error, "script property not found");
        return false;
    }
    hbn::World* world = world_;
    const std::string propertyName(name);
    world_->commands().withComponent(entity, [world, propertyName](const entt::entity target) {
        if (auto* component = world->registry().try_get<hbn::Script>(target)) {
            std::erase_if(component->properties,
                          [&propertyName](const hbn::ScriptProperty& property) {
                              return property.name == propertyName;
                          });
        }
    });
    world_->endFrame(0.0F);
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool EditorInspector::readMeshRenderer(const hbn::PersistentId id,
                                       EditorMeshRendererSettings& renderer) const {
    if (world_ == nullptr || !id.valid()) {
        return false;
    }
    const entt::entity entity = world_->lookup(id);
    if (entity == entt::null) {
        return false;
    }
    renderer = {};
    const auto* component = world_->registry().try_get<hbn::MeshRenderer>(entity);
    if (component == nullptr) {
        return true;
    }
    renderer.present = true;
    renderer.mesh = component->mesh;
    renderer.materials = component->materials;
    renderer.submeshMaterials = component->submeshMaterials;
    renderer.castShadows = component->castShadows;
    renderer.receiveShadows = component->receiveShadows;
    renderer.sortingLayer = component->sortingLayer;
    renderer.sortingOrder = component->sortingOrder;
    renderer.lightLayerMask = component->lightLayerMask;
    return true;
}

bool EditorInspector::applyMeshRenderer(const hbn::PersistentId id,
                                        const EditorMeshRendererSettings& renderer,
                                        std::string* error) {
    if (world_ == nullptr || !id.valid()) {
        setError(error, "no selection");
        return false;
    }
    const entt::entity entity = world_->lookup(id);
    if (entity == entt::null) {
        setError(error, "entity is not in the editor world");
        return false;
    }
    hbn::World* world = world_;
    world_->commands().withComponent(entity, [world, renderer](const entt::entity target) {
        auto& registry = world->registry();
        if (!renderer.mesh.valid()) {
            registry.remove<hbn::MeshRenderer>(target);
            return;
        }
        if (auto* existing = registry.try_get<hbn::MeshRenderer>(target)) {
            existing->mesh = renderer.mesh;
            existing->materials = renderer.materials;
            existing->submeshMaterials = renderer.submeshMaterials;
            existing->castShadows = renderer.castShadows;
            existing->receiveShadows = renderer.receiveShadows;
            existing->sortingLayer = renderer.sortingLayer;
            existing->sortingOrder = renderer.sortingOrder;
            existing->lightLayerMask = renderer.lightLayerMask;
            return;
        }
        hbn::MeshRenderer component;
        component.mesh = renderer.mesh;
        component.materials = renderer.materials;
        component.submeshMaterials = renderer.submeshMaterials;
        component.castShadows = renderer.castShadows;
        component.receiveShadows = renderer.receiveShadows;
        component.sortingLayer = renderer.sortingLayer;
        component.sortingOrder = renderer.sortingOrder;
        component.lightLayerMask = renderer.lightLayerMask;
        registry.emplace<hbn::MeshRenderer>(target, std::move(component));
    });
    world_->endFrame(0.0F);
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool EditorInspector::readSpriteRenderer(const hbn::PersistentId id,
                                         EditorSpriteRendererSettings& renderer) const {
    if (world_ == nullptr || !id.valid()) {
        return false;
    }
    const entt::entity entity = world_->lookup(id);
    if (entity == entt::null) {
        return false;
    }
    renderer = {};
    const auto* component = world_->registry().try_get<hbn::SpriteRenderer>(entity);
    if (component == nullptr) {
        return true;
    }
    renderer.present = true;
    renderer.sprite = component->sprite;
    renderer.color = component->color;
    renderer.flipX = component->flipX;
    renderer.flipY = component->flipY;
    renderer.alphaClip = component->alphaClip;
    renderer.alphaCutoff = component->alphaCutoff;
    renderer.sortingLayer = component->sortingLayer;
    renderer.sortingOrder = component->sortingOrder;
    renderer.rendererPriority = component->rendererPriority;
    renderer.lightLayerMask = component->lightLayerMask;
    renderer.castShadows = component->castShadows;
    renderer.receiveShadows = component->receiveShadows;
    renderer.size = component->size;
    renderer.drawMode = component->drawMode;
    renderer.tileMode = component->tileMode;
    renderer.sortPoint = component->sortPoint;
    renderer.maskInteraction = component->maskInteraction;
    return true;
}

bool EditorInspector::applySpriteRenderer(const hbn::PersistentId id,
                                          const EditorSpriteRendererSettings& renderer,
                                          std::string* error) {
    if (world_ == nullptr || !id.valid()) {
        setError(error, "no selection");
        return false;
    }
    const entt::entity entity = world_->lookup(id);
    if (entity == entt::null) {
        setError(error, "entity is not in the editor world");
        return false;
    }
    hbn::World* world = world_;
    world_->commands().withComponent(entity, [world, renderer](const entt::entity target) {
        auto& registry = world->registry();
        if (!renderer.sprite.valid()) {
            registry.remove<hbn::SpriteRenderer>(target);
            return;
        }
        if (auto* existing = registry.try_get<hbn::SpriteRenderer>(target)) {
            existing->sprite = renderer.sprite;
            existing->color = renderer.color;
            existing->flipX = renderer.flipX;
            existing->flipY = renderer.flipY;
            existing->alphaClip = renderer.alphaClip;
            existing->alphaCutoff = renderer.alphaCutoff;
            existing->sortingLayer = renderer.sortingLayer;
            existing->sortingOrder = renderer.sortingOrder;
            existing->rendererPriority = renderer.rendererPriority;
            existing->lightLayerMask = renderer.lightLayerMask;
            existing->castShadows = renderer.castShadows;
            existing->receiveShadows = renderer.receiveShadows;
            existing->size = renderer.size;
            existing->drawMode = renderer.drawMode;
            existing->tileMode = renderer.tileMode;
            existing->sortPoint = renderer.sortPoint;
            existing->maskInteraction = renderer.maskInteraction;
            return;
        }
        hbn::SpriteRenderer component;
        component.sprite = renderer.sprite;
        component.color = renderer.color;
        component.flipX = renderer.flipX;
        component.flipY = renderer.flipY;
        component.alphaClip = renderer.alphaClip;
        component.alphaCutoff = renderer.alphaCutoff;
        component.sortingLayer = renderer.sortingLayer;
        component.sortingOrder = renderer.sortingOrder;
        component.rendererPriority = renderer.rendererPriority;
        component.lightLayerMask = renderer.lightLayerMask;
        component.castShadows = renderer.castShadows;
        component.receiveShadows = renderer.receiveShadows;
        component.size = renderer.size;
        component.drawMode = renderer.drawMode;
        component.tileMode = renderer.tileMode;
        component.sortPoint = renderer.sortPoint;
        component.maskInteraction = renderer.maskInteraction;
        registry.emplace<hbn::SpriteRenderer>(target, std::move(component));
    });
    world_->endFrame(0.0F);
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool EditorInspector::readSpriteMask(const hbn::PersistentId id,
                                     EditorSpriteMaskSettings& mask) const {
    if (world_ == nullptr || !id.valid()) {
        return false;
    }
    const entt::entity entity = world_->lookup(id);
    if (entity == entt::null) {
        return false;
    }
    mask = {};
    const auto* component = world_->registry().try_get<hbn::SpriteMask>(entity);
    if (component == nullptr) {
        return true;
    }
    mask.present = true;
    mask.sprite = component->sprite;
    mask.alphaCutoff = component->alphaCutoff;
    mask.frontRange = component->frontRange;
    mask.backRange = component->backRange;
    mask.enabled = component->enabled;
    return true;
}

bool EditorInspector::applySpriteMask(const hbn::PersistentId id,
                                      const EditorSpriteMaskSettings& mask, std::string* error) {
    if (world_ == nullptr || !id.valid()) {
        setError(error, "no selection");
        return false;
    }
    const entt::entity entity = world_->lookup(id);
    if (entity == entt::null) {
        setError(error, "entity is not in the editor world");
        return false;
    }
    if (mask.alphaCutoff < 0.0F || mask.alphaCutoff > 1.0F || mask.frontRange < 0 ||
        mask.backRange < 0) {
        setError(error, "sprite mask cutoff/range is invalid");
        return false;
    }
    hbn::World* world = world_;
    world_->commands().withComponent(entity, [world, mask](const entt::entity target) {
        auto& registry = world->registry();
        if (!mask.present) {
            registry.remove<hbn::SpriteMask>(target);
            return;
        }
        hbn::SpriteMask component;
        component.sprite = mask.sprite;
        component.alphaCutoff = mask.alphaCutoff;
        component.frontRange = mask.frontRange;
        component.backRange = mask.backRange;
        component.enabled = mask.enabled;
        if (auto* existing = registry.try_get<hbn::SpriteMask>(target)) {
            *existing = component;
        } else {
            registry.emplace<hbn::SpriteMask>(target, component);
        }
    });
    world_->endFrame(0.0F);
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool EditorInspector::readPlanarLight(const hbn::PersistentId id,
                                      EditorPlanarLightSettings& light) const {
    if (world_ == nullptr || !id.valid()) {
        return false;
    }
    const entt::entity entity = world_->lookup(id);
    if (entity == entt::null) {
        return false;
    }
    light = {};
    const auto* component = world_->registry().try_get<hbn::PlanarLight>(entity);
    if (component == nullptr) {
        return true;
    }
    light.present = true;
    light.shape = component->shape;
    light.color = component->color;
    light.intensity = component->intensity;
    light.falloffIntensity = component->falloffIntensity;
    light.falloffDistance = component->falloffDistance;
    light.pointInnerRadius = component->pointInnerRadius;
    light.pointOuterRadius = component->pointOuterRadius;
    light.pointInnerAngle = component->pointInnerAngle;
    light.pointOuterAngle = component->pointOuterAngle;
    light.shapePath = component->shapePath;
    light.cookie = component->cookie;
    light.blendStyle = component->blendStyle;
    light.lightOrder = component->lightOrder;
    light.overlapOperation = component->overlapOperation;
    light.useNormalMap = component->useNormalMap;
    light.normalMapDistance = component->normalMapDistance;
    light.shadowsEnabled = component->shadowsEnabled;
    light.shadowIntensity = component->shadowIntensity;
    light.shadowSoftness = component->shadowSoftness;
    light.shadowSoftnessFalloff = component->shadowSoftnessFalloff;
    light.volumetricEnabled = component->volumetricEnabled;
    light.volumeIntensity = component->volumeIntensity;
    light.volumetricShadows = component->volumetricShadows;
    light.shadowVolumeIntensity = component->shadowVolumeIntensity;
    const std::size_t layerCount = std::min<std::size_t>(
        component->targetSortingLayerCount, component->targetSortingLayers.size());
    light.targetSortingLayers.assign(component->targetSortingLayers.begin(),
                                     component->targetSortingLayers.begin() + layerCount);
    light.lightLayerMask = component->lightLayerMask;
    light.enabled = component->enabled;
    return true;
}

bool EditorInspector::applyPlanarLight(const hbn::PersistentId id,
                                       const EditorPlanarLightSettings& light,
                                       std::string* error) {
    if (world_ == nullptr || !id.valid()) {
        setError(error, "no selection");
        return false;
    }
    const entt::entity entity = world_->lookup(id);
    if (entity == entt::null) {
        setError(error, "entity is not in the editor world");
        return false;
    }
    const auto validPath = [](const std::vector<hbn::Vec2>& path) {
        return std::all_of(path.begin(), path.end(), [](const hbn::Vec2& point) {
            return std::isfinite(point.x) && std::isfinite(point.y);
        });
    };
    if (light.shapePath.size() > hbn::kMaxPlanarShapePoints ||
        light.targetSortingLayers.size() > hbn::kMaxPlanarTargetSortingLayers ||
        !finite(light.color) || !validPath(light.shapePath) ||
        !std::isfinite(light.intensity) || light.intensity < 0.0F ||
        !std::isfinite(light.falloffIntensity) || light.falloffIntensity < 0.0F ||
        light.falloffIntensity > 1.0F || !std::isfinite(light.falloffDistance) ||
        light.falloffDistance < 0.0F || !std::isfinite(light.pointInnerRadius) ||
        light.pointInnerRadius < 0.0F || !std::isfinite(light.pointOuterRadius) ||
        light.pointOuterRadius < light.pointInnerRadius ||
        !std::isfinite(light.pointInnerAngle) || !std::isfinite(light.pointOuterAngle) ||
        light.pointInnerAngle < 0.0F || light.pointOuterAngle < light.pointInnerAngle ||
        light.pointOuterAngle > 360.0F || light.blendStyle < 0 ||
        light.blendStyle >= static_cast<std::int32_t>(hbn::kMaxPlanarLightStyles) ||
        !std::isfinite(light.normalMapDistance) || light.normalMapDistance < 0.0F ||
        !std::isfinite(light.shadowIntensity) || light.shadowIntensity < 0.0F ||
        light.shadowIntensity > 1.0F || !std::isfinite(light.shadowSoftness) ||
        light.shadowSoftness < 0.0F || light.shadowSoftness > 1.0F ||
        !std::isfinite(light.shadowSoftnessFalloff) || light.shadowSoftnessFalloff < 0.0F ||
        light.shadowSoftnessFalloff > 1.0F || !std::isfinite(light.volumeIntensity) ||
        light.volumeIntensity < 0.0F || !std::isfinite(light.shadowVolumeIntensity) ||
        light.shadowVolumeIntensity < 0.0F || light.shadowVolumeIntensity > 1.0F) {
        setError(error, "planar light contains an invalid value");
        return false;
    }
    hbn::World* world = world_;
    world_->commands().withComponent(entity, [world, light](const entt::entity target) {
        auto& registry = world->registry();
        if (!light.present) {
            registry.remove<hbn::PlanarLight>(target);
            return;
        }
        hbn::PlanarLight component = registry.try_get<hbn::PlanarLight>(target) != nullptr
                                         ? registry.get<hbn::PlanarLight>(target)
                                         : hbn::PlanarLight{};
        component.shape = light.shape;
        component.color = light.color;
        component.intensity = light.intensity;
        component.falloffIntensity = light.falloffIntensity;
        component.falloffDistance = light.falloffDistance;
        component.pointInnerRadius = light.pointInnerRadius;
        component.pointOuterRadius = light.pointOuterRadius;
        component.pointInnerAngle = light.pointInnerAngle;
        component.pointOuterAngle = light.pointOuterAngle;
        component.shapePath = light.shapePath;
        component.cookie = light.cookie;
        component.blendStyle = light.blendStyle;
        component.lightOrder = light.lightOrder;
        component.overlapOperation = light.overlapOperation;
        component.useNormalMap = light.useNormalMap;
        component.normalMapDistance = light.normalMapDistance;
        component.shadowsEnabled = light.shadowsEnabled;
        component.shadowIntensity = light.shadowIntensity;
        component.shadowSoftness = light.shadowSoftness;
        component.shadowSoftnessFalloff = light.shadowSoftnessFalloff;
        component.volumetricEnabled = light.volumetricEnabled;
        component.volumeIntensity = light.volumeIntensity;
        component.volumetricShadows = light.volumetricShadows;
        component.shadowVolumeIntensity = light.shadowVolumeIntensity;
        component.targetSortingLayers.fill(0);
        std::copy(light.targetSortingLayers.begin(), light.targetSortingLayers.end(),
                  component.targetSortingLayers.begin());
        component.targetSortingLayerCount =
            static_cast<std::uint8_t>(light.targetSortingLayers.size());
        component.lightLayerMask = light.lightLayerMask;
        component.enabled = light.enabled;
        registry.emplace_or_replace<hbn::PlanarLight>(target, component);
    });
    world_->endFrame(0.0F);
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool EditorInspector::readPlanarShadowCaster(const hbn::PersistentId id,
                                             EditorPlanarShadowCasterSettings& caster) const {
    if (world_ == nullptr || !id.valid()) {
        return false;
    }
    const entt::entity entity = world_->lookup(id);
    if (entity == entt::null) {
        return false;
    }
    caster = {};
    const auto* component = world_->registry().try_get<hbn::PlanarShadowCaster>(entity);
    if (component == nullptr) {
        return true;
    }
    caster.present = true;
    caster.sprite = component->sprite;
    caster.shapePath = component->shapePath;
    caster.alphaCutoff = component->alphaCutoff;
    caster.castsShadows = component->castsShadows;
    caster.selfShadows = component->selfShadows;
    const std::size_t layerCount = std::min<std::size_t>(
        component->targetSortingLayerCount, component->targetSortingLayers.size());
    caster.targetSortingLayers.assign(component->targetSortingLayers.begin(),
                                      component->targetSortingLayers.begin() + layerCount);
    caster.lightLayerMask = component->lightLayerMask;
    caster.enabled = component->enabled;
    return true;
}

bool EditorInspector::applyPlanarShadowCaster(const hbn::PersistentId id,
                                              const EditorPlanarShadowCasterSettings& caster,
                                              std::string* error) {
    if (world_ == nullptr || !id.valid()) {
        setError(error, "no selection");
        return false;
    }
    const entt::entity entity = world_->lookup(id);
    if (entity == entt::null) {
        setError(error, "entity is not in the editor world");
        return false;
    }
    const auto validPath = [](const std::vector<hbn::Vec2>& path) {
        return std::all_of(path.begin(), path.end(), [](const hbn::Vec2& point) {
            return std::isfinite(point.x) && std::isfinite(point.y);
        });
    };
    if (caster.shapePath.size() > hbn::kMaxPlanarShapePoints ||
        caster.targetSortingLayers.size() > hbn::kMaxPlanarTargetSortingLayers ||
        !std::isfinite(caster.alphaCutoff) || caster.alphaCutoff < 0.0F ||
        caster.alphaCutoff > 1.0F || !validPath(caster.shapePath)) {
        setError(error, "planar shadow caster contains an invalid value");
        return false;
    }
    hbn::World* world = world_;
    world_->commands().withComponent(entity, [world, caster](const entt::entity target) {
        auto& registry = world->registry();
        if (!caster.present) {
            registry.remove<hbn::PlanarShadowCaster>(target);
            return;
        }
        hbn::PlanarShadowCaster component =
            registry.try_get<hbn::PlanarShadowCaster>(target) != nullptr
                ? registry.get<hbn::PlanarShadowCaster>(target)
                : hbn::PlanarShadowCaster{};
        component.sprite = caster.sprite;
        component.shapePath = caster.shapePath;
        component.alphaCutoff = caster.alphaCutoff;
        component.castsShadows = caster.castsShadows;
        component.selfShadows = caster.selfShadows;
        component.targetSortingLayers.fill(0);
        std::copy(caster.targetSortingLayers.begin(), caster.targetSortingLayers.end(),
                  component.targetSortingLayers.begin());
        component.targetSortingLayerCount =
            static_cast<std::uint8_t>(caster.targetSortingLayers.size());
        component.lightLayerMask = caster.lightLayerMask;
        component.enabled = caster.enabled;
        registry.emplace_or_replace<hbn::PlanarShadowCaster>(target, component);
    });
    world_->endFrame(0.0F);
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool EditorInspector::readPlanarStyles(const hbn::PersistentId id,
                                       EditorPlanarStylesSettings& styles) const {
    if (world_ == nullptr || !id.valid()) {
        return false;
    }
    const entt::entity entity = world_->lookup(id);
    if (entity == entt::null) {
        return false;
    }
    styles = {};
    const auto* component = world_->registry().try_get<hbn::PlanarLightSettings>(entity);
    if (component == nullptr) {
        return true;
    }
    styles.present = true;
    for (std::size_t index = 0; index < styles.styles.size(); ++index) {
        styles.styles[index].enabled = component->styles[index].enabled;
        styles.styles[index].blendMode = component->styles[index].blendMode;
        styles.styles[index].maskChannel = component->styles[index].maskChannel;
    }
    return true;
}

bool EditorInspector::applyPlanarStyles(const hbn::PersistentId id,
                                        const EditorPlanarStylesSettings& styles,
                                        std::string* error) {
    if (world_ == nullptr || !id.valid()) {
        setError(error, "no selection");
        return false;
    }
    const entt::entity entity = world_->lookup(id);
    if (entity == entt::null) {
        setError(error, "entity is not in the editor world");
        return false;
    }
    hbn::World* world = world_;
    world_->commands().withComponent(entity, [world, styles](const entt::entity target) {
        auto& registry = world->registry();
        if (!styles.present) {
            registry.remove<hbn::PlanarLightSettings>(target);
            return;
        }
        hbn::PlanarLightSettings component =
            registry.try_get<hbn::PlanarLightSettings>(target) != nullptr
                ? registry.get<hbn::PlanarLightSettings>(target)
                : hbn::PlanarLightSettings{};
        for (std::size_t index = 0; index < component.styles.size(); ++index) {
            component.styles[index].enabled = styles.styles[index].enabled;
            component.styles[index].blendMode = styles.styles[index].blendMode;
            component.styles[index].maskChannel = styles.styles[index].maskChannel;
        }
        registry.emplace_or_replace<hbn::PlanarLightSettings>(target, component);
    });
    world_->endFrame(0.0F);
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool EditorInspector::readCamera(const hbn::PersistentId id, EditorCameraSettings& camera) const {
    if (world_ == nullptr || !id.valid()) {
        return false;
    }
    const entt::entity entity = world_->lookup(id);
    if (entity == entt::null) {
        return false;
    }
    camera = {};
    const auto* component = world_->registry().try_get<hbn::Camera>(entity);
    if (component == nullptr) {
        return true;
    }
    camera.present = true;
    camera.projection = component->projection;
    camera.yfovDegrees = component->yfov / kRadiansPerDegree;
    camera.nearClip = component->nearClip;
    camera.farClip = component->farClip;
    camera.xmag = component->xmag;
    camera.ymag = component->ymag;
    camera.clearColor = component->clearColor;
    camera.cullingMask = component->cullingMask;
    camera.priority = component->priority;
    return true;
}

bool EditorInspector::applyCamera(const hbn::PersistentId id, const EditorCameraSettings& camera,
                                  std::string* error) {
    if (world_ == nullptr || !id.valid()) {
        setError(error, "no selection");
        return false;
    }
    if (!std::isfinite(camera.yfovDegrees) || !std::isfinite(camera.nearClip) ||
        !std::isfinite(camera.farClip) || !std::isfinite(camera.xmag) ||
        !std::isfinite(camera.ymag) || !finite(camera.clearColor)) {
        setError(error, "camera contains a non-finite value");
        return false;
    }
    if (!(camera.yfovDegrees > 0.0F) || camera.yfovDegrees >= 180.0F) {
        setError(error, "camera yfov must be between 0 and 180 degrees");
        return false;
    }
    if (!(camera.nearClip > 0.0F) || !(camera.farClip > camera.nearClip)) {
        setError(error, "camera clip planes are invalid");
        return false;
    }
    if (!(camera.xmag > 0.0F) || !(camera.ymag > 0.0F)) {
        setError(error, "camera orthographic magnification must be positive");
        return false;
    }
    const entt::entity entity = world_->lookup(id);
    if (entity == entt::null) {
        setError(error, "entity is not in the editor world");
        return false;
    }
    hbn::World* world = world_;
    world_->commands().withComponent(entity, [world, camera](const entt::entity target) {
        auto& registry = world->registry();
        if (!camera.present) {
            registry.remove<hbn::Camera>(target);
            return;
        }
        hbn::Camera component = registry.try_get<hbn::Camera>(target) != nullptr
                                    ? registry.get<hbn::Camera>(target)
                                    : hbn::Camera{};
        component.projection = camera.projection;
        component.yfov = camera.yfovDegrees * kRadiansPerDegree;
        component.nearClip = camera.nearClip;
        component.farClip = camera.farClip;
        component.xmag = camera.xmag;
        component.ymag = camera.ymag;
        component.clearColor = camera.clearColor;
        component.cullingMask = camera.cullingMask;
        component.priority = camera.priority;
        registry.emplace_or_replace<hbn::Camera>(target, component);
    });
    world_->endFrame(0.0F);
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool EditorInspector::readLight(const hbn::PersistentId id, EditorLightSettings& light) const {
    if (world_ == nullptr || !id.valid()) {
        return false;
    }
    const entt::entity entity = world_->lookup(id);
    if (entity == entt::null) {
        return false;
    }
    light = {};
    const auto* component = world_->registry().try_get<hbn::Light>(entity);
    if (component == nullptr) {
        return true;
    }
    light.present = true;
    light.type = component->type;
    light.color = component->color;
    light.intensity = component->intensity;
    light.range = component->range;
    light.innerConeDegrees = component->innerConeAngle / kRadiansPerDegree;
    light.outerConeDegrees = component->outerConeAngle / kRadiansPerDegree;
    light.castShadows = component->castShadows;
    light.lightLayerMask = component->lightLayerMask;
    return true;
}

bool EditorInspector::applyLight(const hbn::PersistentId id, const EditorLightSettings& light,
                                 std::string* error) {
    if (world_ == nullptr || !id.valid()) {
        setError(error, "no selection");
        return false;
    }
    if (!finite(light.color) || !std::isfinite(light.intensity) || !std::isfinite(light.range) ||
        !std::isfinite(light.innerConeDegrees) || !std::isfinite(light.outerConeDegrees)) {
        setError(error, "light contains a non-finite value");
        return false;
    }
    if (light.intensity < 0.0F || !(light.range > 0.0F)) {
        setError(error, "light intensity/range are invalid");
        return false;
    }
    if (light.innerConeDegrees < 0.0F || light.outerConeDegrees < 0.0F ||
        light.outerConeDegrees > 180.0F || light.innerConeDegrees > light.outerConeDegrees) {
        setError(error, "light cone angles are invalid");
        return false;
    }
    const entt::entity entity = world_->lookup(id);
    if (entity == entt::null) {
        setError(error, "entity is not in the editor world");
        return false;
    }
    hbn::World* world = world_;
    world_->commands().withComponent(entity, [world, light](const entt::entity target) {
        auto& registry = world->registry();
        if (!light.present) {
            registry.remove<hbn::Light>(target);
            return;
        }
        hbn::Light component = registry.try_get<hbn::Light>(target) != nullptr
                                   ? registry.get<hbn::Light>(target)
                                   : hbn::Light{};
        component.type = light.type;
        component.color = light.color;
        component.intensity = light.intensity;
        component.range = light.range;
        component.innerConeAngle = light.innerConeDegrees * kRadiansPerDegree;
        component.outerConeAngle = light.outerConeDegrees * kRadiansPerDegree;
        component.castShadows = light.castShadows;
        component.lightLayerMask = light.lightLayerMask;
        registry.emplace_or_replace<hbn::Light>(target, component);
    });
    world_->endFrame(0.0F);
    if (error != nullptr) {
        error->clear();
    }
    return true;
}
bool EditorInspector::readAudioSource(const hbn::PersistentId id,
                                      EditorAudioSourceSettings& source) const {
    if (world_ == nullptr || !id.valid()) {
        return false;
    }
    const entt::entity entity = world_->lookup(id);
    if (entity == entt::null) {
        return false;
    }
    source = {};
    const auto* component = world_->registry().try_get<hbn::AudioSource>(entity);
    if (component == nullptr) {
        return true;
    }
    source.present = true;
    source.clip = component->clip;
    source.bus = component->bus;
    source.priority = component->priority;
    source.volume = component->volume;
    source.pitch = component->pitch;
    source.loop = component->loop;
    source.playOnAwake = component->playOnAwake;
    source.spatial = component->spatial;
    source.minDistance = component->minDistance;
    source.maxDistance = component->maxDistance;
    source.rolloff = component->rolloff;
    return true;
}

bool EditorInspector::applyAudioSource(const hbn::PersistentId id,
                                       const EditorAudioSourceSettings& source,
                                       std::string* error) {
    if (world_ == nullptr || !id.valid()) {
        setError(error, "no selection");
        return false;
    }
    if (!std::isfinite(source.volume) || !std::isfinite(source.pitch) ||
        !std::isfinite(source.minDistance) || !std::isfinite(source.maxDistance)) {
        setError(error, "audio source contains a non-finite value");
        return false;
    }
    if (source.volume < 0.0F || !(source.pitch > 0.0F) || source.minDistance < 0.0F ||
        !(source.maxDistance > source.minDistance)) {
        setError(error, "audio source volume/pitch/distance is invalid");
        return false;
    }
    const entt::entity entity = world_->lookup(id);
    if (entity == entt::null) {
        setError(error, "entity is not in the editor world");
        return false;
    }
    hbn::World* world = world_;
    world_->commands().withComponent(entity, [world, source](const entt::entity target) {
        auto& registry = world->registry();
        if (!source.present) {
            registry.remove<hbn::AudioSource>(target);
            return;
        }
        hbn::AudioSource component = registry.try_get<hbn::AudioSource>(target) != nullptr
                                         ? registry.get<hbn::AudioSource>(target)
                                         : hbn::AudioSource{};
        component.clip = source.clip;
        component.bus = source.bus;
        component.priority = source.priority;
        component.volume = source.volume;
        component.pitch = source.pitch;
        component.loop = source.loop;
        component.playOnAwake = source.playOnAwake;
        component.spatial = source.spatial;
        component.minDistance = source.minDistance;
        component.maxDistance = source.maxDistance;
        component.rolloff = source.rolloff;
        registry.emplace_or_replace<hbn::AudioSource>(target, component);
    });
    world_->endFrame(0.0F);
    if (error != nullptr) {
        error->clear();
    }
    return true;
}
bool EditorInspector::readVideoPlayer(const hbn::PersistentId id,
                                      EditorVideoPlayerSettings& player) const {
    if (world_ == nullptr || !id.valid()) {
        return false;
    }
    const entt::entity entity = world_->lookup(id);
    if (entity == entt::null) {
        return false;
    }
    player = {};
    const auto* component = world_->registry().try_get<hbn::VideoPlayer>(entity);
    if (component == nullptr) {
        return true;
    }
    player.present = true;
    player.clip = component->clip;
    player.assetPath = component->assetPath;
    player.subtitlePath = component->subtitlePath;
    player.playOnAwake = component->playOnAwake;
    player.paused = component->paused;
    player.loop = component->loop;
    player.muted = component->muted;
    player.muteEmbeddedAudio = component->muteEmbeddedAudio;
    player.volume = component->volume;
    player.playbackSpeed = component->playbackSpeed;
    player.renderMode = component->renderMode;
    player.aspectMode = component->aspectMode;
    player.surfaceSize = component->surfaceSize;
    player.doubleSided = component->doubleSided;
    player.receiveScenePostProcess = component->receiveScenePostProcess;
    player.subtitlesEnabled = component->subtitlesEnabled;
    player.sortingLayer = component->sortingLayer;
    player.sortingOrder = component->sortingOrder;
    player.rendererPriority = component->rendererPriority;
    return true;
}

bool EditorInspector::applyVideoPlayer(const hbn::PersistentId id,
                                       const EditorVideoPlayerSettings& player,
                                       std::string* error) {
    if (world_ == nullptr || !id.valid()) {
        setError(error, "no selection");
        return false;
    }
    if (!std::isfinite(player.volume) || !std::isfinite(player.playbackSpeed) ||
        !std::isfinite(player.surfaceSize.x) || !std::isfinite(player.surfaceSize.y)) {
        setError(error, "video player contains a non-finite value");
        return false;
    }
    if (player.volume < 0.0F || !(player.playbackSpeed > 0.0F) || !(player.surfaceSize.x > 0.0F) ||
        !(player.surfaceSize.y > 0.0F)) {
        setError(error, "video player volume/speed/surface size is invalid");
        return false;
    }
    if ((player.renderMode != hbn::VideoRenderMode::Fullscreen &&
         player.renderMode != hbn::VideoRenderMode::Surface) ||
        (player.aspectMode != hbn::VideoAspectMode::Fit &&
         player.aspectMode != hbn::VideoAspectMode::Cover &&
         player.aspectMode != hbn::VideoAspectMode::Stretch)) {
        setError(error, "video player render/aspect mode is invalid");
        return false;
    }
    const entt::entity entity = world_->lookup(id);
    if (entity == entt::null) {
        setError(error, "entity is not in the editor world");
        return false;
    }
    hbn::World* world = world_;
    world_->commands().withComponent(entity, [world, player](const entt::entity target) {
        auto& registry = world->registry();
        if (!player.present) {
            registry.remove<hbn::VideoPlayer>(target);
            return;
        }
        hbn::VideoPlayer component = registry.try_get<hbn::VideoPlayer>(target) != nullptr
                                         ? registry.get<hbn::VideoPlayer>(target)
                                         : hbn::VideoPlayer{};
        component.clip = player.clip;
        component.assetPath = player.assetPath;
        component.subtitlePath = player.subtitlePath;
        component.playOnAwake = player.playOnAwake;
        component.paused = player.paused;
        component.loop = player.loop;
        component.muted = player.muted;
        component.muteEmbeddedAudio = player.muteEmbeddedAudio;
        component.volume = player.volume;
        component.playbackSpeed = player.playbackSpeed;
        component.renderMode = player.renderMode;
        component.aspectMode = player.aspectMode;
        component.surfaceSize = player.surfaceSize;
        component.doubleSided = player.doubleSided;
        component.receiveScenePostProcess = player.receiveScenePostProcess;
        component.subtitlesEnabled = player.subtitlesEnabled;
        component.sortingLayer = player.sortingLayer;
        component.sortingOrder = player.sortingOrder;
        component.rendererPriority = player.rendererPriority;
        registry.emplace_or_replace<hbn::VideoPlayer>(target, component);
    });
    world_->endFrame(0.0F);
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool EditorInspector::readTimelinePlayer(const hbn::PersistentId id,
                                         EditorTimelinePlayerSettings& player) const {
    if (world_ == nullptr || !id.valid()) {
        return false;
    }
    const entt::entity entity = world_->lookup(id);
    if (entity == entt::null) {
        return false;
    }
    player = {};
    const auto* component = world_->registry().try_get<hbn::TimelinePlayerConfig>(entity);
    if (component == nullptr) {
        return true;
    }
    player.present = true;
    player.asset = component->asset;
    player.loop = component->loop;
    player.speed = component->speed;
    player.bindings = component->bindings;
    player.startTime = component->startTime;
    return true;
}

bool EditorInspector::applyTimelinePlayer(const hbn::PersistentId id,
                                          const EditorTimelinePlayerSettings& player,
                                          std::string* error) {
    if (world_ == nullptr || !id.valid()) {
        setError(error, "no selection");
        return false;
    }
    if (!std::isfinite(player.speed) || player.speed <= 0.0F ||
        !std::isfinite(player.startTime) || player.startTime < 0.0) {
        setError(error, "timeline player speed/start time is invalid");
        return false;
    }
    const entt::entity entity = world_->lookup(id);
    if (entity == entt::null) {
        setError(error, "entity is not in the editor world");
        return false;
    }
    hbn::World* world = world_;
    world_->commands().withComponent(entity, [world, player](const entt::entity target) {
        auto& registry = world->registry();
        if (!player.present) {
            registry.remove<hbn::TimelinePlayerConfig>(target);
            return;
        }
        hbn::TimelinePlayerConfig component;
        if (const auto* existing = registry.try_get<hbn::TimelinePlayerConfig>(target)) {
            component = *existing;
        }
        component.asset = player.asset;
        component.loop = player.loop;
        component.speed = player.speed;
        component.bindings = player.bindings;
        component.startTime = player.startTime;
        registry.emplace_or_replace<hbn::TimelinePlayerConfig>(target, std::move(component));
    });
    world_->endFrame(0.0F);
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool EditorInspector::readDecal(const hbn::PersistentId id, EditorDecalSettings& decal) const {
    if (world_ == nullptr || !id.valid()) {
        return false;
    }
    const entt::entity entity = world_->lookup(id);
    if (entity == entt::null) {
        return false;
    }
    decal = {};
    const auto* component = world_->registry().try_get<hbn::Decal>(entity);
    if (component == nullptr) {
        return true;
    }
    decal.present = true;
    decal.albedo = component->albedo;
    decal.position = component->position;
    decal.rotation = component->rotation;
    decal.size = component->size;
    decal.baseColor = component->baseColor;
    decal.opacity = component->opacity;
    decal.layerMask = component->layerMask;
    decal.channelMask = component->channelMask;
    decal.enabled = component->enabled;
    return true;
}

bool EditorInspector::applyDecal(const hbn::PersistentId id, const EditorDecalSettings& decal,
                                 std::string* error) {
    if (world_ == nullptr || !id.valid()) {
        setError(error, "no selection");
        return false;
    }
    if (!finite(decal.position) || !finite(decal.rotation) || !finite(decal.size) ||
        !finite(decal.baseColor) || !std::isfinite(decal.opacity)) {
        setError(error, "decal contains a non-finite value");
        return false;
    }
    if (!(decal.size.x > 0.0F) || !(decal.size.y > 0.0F) || !(decal.size.z > 0.0F)) {
        setError(error, "decal size must be positive");
        return false;
    }
    if (decal.opacity < 0.0F || decal.opacity > 1.0F) {
        setError(error, "decal opacity must be between 0 and 1");
        return false;
    }
    const entt::entity entity = world_->lookup(id);
    if (entity == entt::null) {
        setError(error, "entity is not in the editor world");
        return false;
    }
    hbn::World* world = world_;
    world_->commands().withComponent(entity, [world, decal](const entt::entity target) {
        auto& registry = world->registry();
        if (!decal.present) {
            registry.remove<hbn::Decal>(target);
            return;
        }
        hbn::Decal component = registry.try_get<hbn::Decal>(target) != nullptr
                                   ? registry.get<hbn::Decal>(target)
                                   : hbn::Decal{};
        component.albedo = decal.albedo;
        component.position = decal.position;
        component.rotation = decal.rotation;
        component.size = decal.size;
        component.baseColor = decal.baseColor;
        component.opacity = decal.opacity;
        component.layerMask = decal.layerMask;
        component.channelMask = decal.channelMask;
        component.enabled = decal.enabled;
        registry.emplace_or_replace<hbn::Decal>(target, component);
    });
    world_->endFrame(0.0F);
    if (error != nullptr) {
        error->clear();
    }
    return true;
}
bool EditorInspector::readReflectionProbe(const hbn::PersistentId id,
                                          EditorReflectionProbeSettings& probe) const {
    if (world_ == nullptr || !id.valid()) {
        return false;
    }
    const entt::entity entity = world_->lookup(id);
    if (entity == entt::null) {
        return false;
    }
    probe = {};
    const auto* component = world_->registry().try_get<hbn::ReflectionProbe>(entity);
    if (component == nullptr) {
        return true;
    }
    probe.present = true;
    probe.image = component->image;
    probe.position = component->position;
    probe.rotation = component->rotation;
    probe.boxExtents = component->boxExtents;
    probe.blendDistance = component->blendDistance;
    probe.intensity = component->intensity;
    probe.enabled = component->enabled;
    return true;
}

bool EditorInspector::applyReflectionProbe(const hbn::PersistentId id,
                                           const EditorReflectionProbeSettings& probe,
                                           std::string* error) {
    if (world_ == nullptr || !id.valid()) {
        setError(error, "no selection");
        return false;
    }
    if (!finite(probe.position) || !finite(probe.rotation) || !finite(probe.boxExtents) ||
        !std::isfinite(probe.blendDistance) || !std::isfinite(probe.intensity)) {
        setError(error, "reflection probe contains a non-finite value");
        return false;
    }
    if (!(probe.boxExtents.x > 0.0F) || !(probe.boxExtents.y > 0.0F) ||
        !(probe.boxExtents.z > 0.0F) || probe.blendDistance < 0.0F || probe.intensity < 0.0F) {
        setError(error, "reflection probe extents/blend/intensity are invalid");
        return false;
    }
    const entt::entity entity = world_->lookup(id);
    if (entity == entt::null) {
        setError(error, "entity is not in the editor world");
        return false;
    }
    hbn::World* world = world_;
    world_->commands().withComponent(entity, [world, probe](const entt::entity target) {
        auto& registry = world->registry();
        if (!probe.present) {
            registry.remove<hbn::ReflectionProbe>(target);
            return;
        }
        hbn::ReflectionProbe component = registry.try_get<hbn::ReflectionProbe>(target) != nullptr
                                             ? registry.get<hbn::ReflectionProbe>(target)
                                             : hbn::ReflectionProbe{};
        component.image = probe.image;
        component.position = probe.position;
        component.rotation = probe.rotation;
        component.boxExtents = probe.boxExtents;
        component.blendDistance = probe.blendDistance;
        component.intensity = probe.intensity;
        component.enabled = probe.enabled;
        registry.emplace_or_replace<hbn::ReflectionProbe>(target, component);
    });
    world_->endFrame(0.0F);
    if (error != nullptr) {
        error->clear();
    }
    return true;
}
bool EditorInspector::readLocalFog(const hbn::PersistentId id, EditorLocalFogSettings& fog) const {
    if (world_ == nullptr || !id.valid()) {
        return false;
    }
    const entt::entity entity = world_->lookup(id);
    if (entity == entt::null) {
        return false;
    }
    fog = {};
    const auto* component = world_->registry().try_get<hbn::LocalFogVolume>(entity);
    if (component == nullptr) {
        return true;
    }
    fog.present = true;
    fog.shape = component->shape;
    fog.falloff = component->falloff;
    fog.center = component->center;
    fog.rotation = component->rotation;
    fog.size = component->size;
    fog.albedo = component->albedo;
    fog.meanFreePath = component->meanFreePath;
    fog.anisotropy = component->anisotropy;
    fog.distanceFadeStart = component->distanceFadeStart;
    fog.distanceFadeEnd = component->distanceFadeEnd;
    fog.mask = component->mask;
    fog.maskIntensity = component->maskIntensity;
    fog.enabled = component->enabled;
    return true;
}

bool EditorInspector::applyLocalFog(const hbn::PersistentId id, const EditorLocalFogSettings& fog,
                                    std::string* error) {
    if (world_ == nullptr || !id.valid()) {
        setError(error, "no selection");
        return false;
    }
    if (!finite(fog.center) || !finite(fog.rotation) || !finite(fog.size) || !finite(fog.albedo) ||
        !std::isfinite(fog.meanFreePath) || !std::isfinite(fog.anisotropy) ||
        !std::isfinite(fog.distanceFadeStart) || !std::isfinite(fog.distanceFadeEnd) ||
        !std::isfinite(fog.maskIntensity)) {
        setError(error, "local fog contains a non-finite value");
        return false;
    }
    if (!(fog.size.x > 0.0F) || !(fog.size.y > 0.0F) || !(fog.size.z > 0.0F) ||
        !(fog.meanFreePath > 0.0F) || fog.anisotropy < -1.0F || fog.anisotropy > 1.0F ||
        fog.distanceFadeStart < 0.0F || fog.distanceFadeEnd < fog.distanceFadeStart ||
        fog.maskIntensity < 0.0F) {
        setError(error, "local fog size/path/anisotropy/fade is invalid");
        return false;
    }
    const entt::entity entity = world_->lookup(id);
    if (entity == entt::null) {
        setError(error, "entity is not in the editor world");
        return false;
    }
    hbn::World* world = world_;
    world_->commands().withComponent(entity, [world, fog](const entt::entity target) {
        auto& registry = world->registry();
        if (!fog.present) {
            registry.remove<hbn::LocalFogVolume>(target);
            return;
        }
        hbn::LocalFogVolume component = registry.try_get<hbn::LocalFogVolume>(target) != nullptr
                                            ? registry.get<hbn::LocalFogVolume>(target)
                                            : hbn::LocalFogVolume{};
        component.shape = fog.shape;
        component.falloff = fog.falloff;
        component.center = fog.center;
        component.rotation = fog.rotation;
        component.size = fog.size;
        component.albedo = fog.albedo;
        component.meanFreePath = fog.meanFreePath;
        component.anisotropy = fog.anisotropy;
        component.distanceFadeStart = fog.distanceFadeStart;
        component.distanceFadeEnd = fog.distanceFadeEnd;
        component.mask = fog.mask;
        component.maskIntensity = fog.maskIntensity;
        component.enabled = fog.enabled;
        registry.emplace_or_replace<hbn::LocalFogVolume>(target, component);
    });
    world_->endFrame(0.0F);
    if (error != nullptr) {
        error->clear();
    }
    return true;
}
bool EditorInspector::readRigidBody(const hbn::PersistentId id,
                                    EditorRigidBodySettings& body) const {
    if (world_ == nullptr || !id.valid()) {
        return false;
    }
    const entt::entity entity = world_->lookup(id);
    if (entity == entt::null) {
        return false;
    }
    body = {};
    const auto* component = world_->registry().try_get<hbn::RigidBody>(entity);
    if (component == nullptr) {
        return true;
    }
    body.present = true;
    body.motionType = component->motionType;
    body.mass = component->mass;
    body.drag = component->drag;
    body.angularDrag = component->angularDrag;
    body.useGravity = component->useGravity;
    body.constraints = component->constraints;
    body.interpolation = component->interpolation;
    return true;
}

bool EditorInspector::applyRigidBody(const hbn::PersistentId id,
                                     const EditorRigidBodySettings& body, std::string* error) {
    if (world_ == nullptr || !id.valid()) {
        setError(error, "no selection");
        return false;
    }
    if (!std::isfinite(body.mass) || !std::isfinite(body.drag) ||
        !std::isfinite(body.angularDrag)) {
        setError(error, "rigid body contains a non-finite value");
        return false;
    }
    if (body.mass < 0.0F || body.drag < 0.0F || body.angularDrag < 0.0F) {
        setError(error, "rigid body mass/drag is invalid");
        return false;
    }
    const entt::entity entity = world_->lookup(id);
    if (entity == entt::null) {
        setError(error, "entity is not in the editor world");
        return false;
    }
    hbn::World* world = world_;
    world_->commands().withComponent(entity, [world, body](const entt::entity target) {
        auto& registry = world->registry();
        if (!body.present) {
            registry.remove<hbn::RigidBody>(target);
            return;
        }
        hbn::RigidBody component = registry.try_get<hbn::RigidBody>(target) != nullptr
                                       ? registry.get<hbn::RigidBody>(target)
                                       : hbn::RigidBody{};
        component.motionType = body.motionType;
        component.mass = body.mass;
        component.drag = body.drag;
        component.angularDrag = body.angularDrag;
        component.useGravity = body.useGravity;
        component.constraints = body.constraints;
        component.interpolation = body.interpolation;
        registry.emplace_or_replace<hbn::RigidBody>(target, component);
    });
    world_->endFrame(0.0F);
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool EditorInspector::readCollider(const hbn::PersistentId id,
                                   EditorColliderSettings& collider) const {
    if (world_ == nullptr || !id.valid()) {
        return false;
    }
    const entt::entity entity = world_->lookup(id);
    if (entity == entt::null) {
        return false;
    }
    collider = {};
    const auto* component = world_->registry().try_get<hbn::Collider>(entity);
    if (component == nullptr) {
        return true;
    }
    collider.present = true;
    collider.shape = component->shape;
    collider.size = component->size;
    collider.center = component->center;
    collider.trigger = component->trigger;
    collider.friction = component->friction;
    collider.restitution = component->restitution;
    collider.layer = component->layer;
    collider.mask = component->mask;
    if (const auto* settings = world_->registry().try_get<hbn::MeshCollisionSettings>(entity)) {
        collider.doubleSided = settings->doubleSided;
    }
    return true;
}

bool EditorInspector::applyCollider(const hbn::PersistentId id,
                                    const EditorColliderSettings& collider, std::string* error) {
    if (world_ == nullptr || !id.valid()) {
        setError(error, "no selection");
        return false;
    }
    if (!finite(collider.size) || !finite(collider.center) || !std::isfinite(collider.friction) ||
        !std::isfinite(collider.restitution)) {
        setError(error, "collider contains a non-finite value");
        return false;
    }
    if (!(collider.size.x > 0.0F) || !(collider.size.y > 0.0F) || !(collider.size.z > 0.0F) ||
        collider.friction < 0.0F || collider.restitution < 0.0F || collider.restitution > 1.0F) {
        setError(error, "collider size/friction/restitution is invalid");
        return false;
    }
    const entt::entity entity = world_->lookup(id);
    if (entity == entt::null) {
        setError(error, "entity is not in the editor world");
        return false;
    }
    hbn::World* world = world_;
    world_->commands().withComponent(entity, [world, collider](const entt::entity target) {
        auto& registry = world->registry();
        if (!collider.present) {
            registry.remove<hbn::Collider>(target);
            registry.remove<hbn::MeshCollisionSettings>(target);
            return;
        }
        registry.remove<hbn::CompoundCollider>(target);
        hbn::Collider component = registry.try_get<hbn::Collider>(target) != nullptr
                                      ? registry.get<hbn::Collider>(target)
                                      : hbn::Collider{};
        component.shape = collider.shape;
        component.size = collider.size;
        component.center = collider.center;
        component.trigger = collider.trigger;
        component.friction = collider.friction;
        component.restitution = collider.restitution;
        component.layer = collider.layer;
        component.mask = collider.mask;
        registry.emplace_or_replace<hbn::Collider>(target, component);
        if (component.shape == hbn::ColliderShape::Mesh) {
            hbn::MeshCollisionSettings settings =
                registry.try_get<hbn::MeshCollisionSettings>(target) != nullptr
                    ? registry.get<hbn::MeshCollisionSettings>(target)
                    : hbn::MeshCollisionSettings{};
            settings.doubleSided = collider.doubleSided;
            registry.emplace_or_replace<hbn::MeshCollisionSettings>(target, settings);
        } else {
            registry.remove<hbn::MeshCollisionSettings>(target);
        }
    });
    world_->endFrame(0.0F);
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool EditorInspector::readCompoundCollider(const hbn::PersistentId id,
                                           EditorCompoundColliderSettings& collider) const {
    if (world_ == nullptr || !id.valid()) {
        return false;
    }
    const entt::entity entity = world_->lookup(id);
    if (entity == entt::null) {
        return false;
    }
    collider = {};
    const auto* component = world_->registry().try_get<hbn::CompoundCollider>(entity);
    if (component == nullptr) {
        return true;
    }
    collider.present = true;
    collider.trigger = component->trigger;
    collider.friction = component->friction;
    collider.restitution = component->restitution;
    collider.layer = component->layer;
    collider.mask = component->mask;
    collider.parts.reserve(component->parts.size());
    for (const hbn::CompoundPart& part : component->parts) {
        EditorCompoundPartSettings target;
        target.shape = part.shape;
        target.center = part.center;
        target.rotationDegrees = quaternionToEulerDegrees(part.rotation);
        target.size = part.size;
        collider.parts.push_back(target);
    }
    return true;
}

bool EditorInspector::applyCompoundCollider(const hbn::PersistentId id,
                                            const EditorCompoundColliderSettings& collider,
                                            std::string* error) {
    if (world_ == nullptr || !id.valid()) {
        setError(error, "no selection");
        return false;
    }
    if (collider.present) {
        if (collider.parts.empty()) {
            setError(error, "compound collider has no parts");
            return false;
        }
        if (collider.parts.size() > hbn::kMaxCompoundParts) {
            setError(error, "compound collider has too many parts");
            return false;
        }
        if (!std::isfinite(collider.friction) || !std::isfinite(collider.restitution) ||
            collider.friction < 0.0F || collider.restitution < 0.0F ||
            collider.restitution > 1.0F) {
            setError(error, "compound collider material is invalid");
            return false;
        }
        for (const EditorCompoundPartSettings& part : collider.parts) {
            if (!finite(part.center) || !finite(part.rotationDegrees) || !finite(part.size)) {
                setError(error, "compound collider part contains a non-finite value");
                return false;
            }
            if (!(part.size.x > 0.0F) || !(part.size.y > 0.0F) || !(part.size.z > 0.0F)) {
                setError(error, "compound collider part size is invalid");
                return false;
            }
            if (static_cast<std::uint8_t>(part.shape) >
                static_cast<std::uint8_t>(hbn::CompoundPartShape::Capsule)) {
                setError(error, "compound collider part shape is invalid");
                return false;
            }
        }
    }
    const entt::entity entity = world_->lookup(id);
    if (entity == entt::null) {
        setError(error, "entity is not in the editor world");
        return false;
    }
    hbn::World* world = world_;
    world_->commands().withComponent(entity, [world, collider](const entt::entity target) {
        auto& registry = world->registry();
        if (!collider.present) {
            registry.remove<hbn::CompoundCollider>(target);
            return;
        }
        registry.remove<hbn::Collider>(target);
        registry.remove<hbn::MeshCollisionSettings>(target);
        hbn::CompoundCollider component;
        if (const auto* existing = registry.try_get<hbn::CompoundCollider>(target)) {
            component.revision = existing->revision + 1;
        } else {
            component.revision = 1;
        }
        component.parts.reserve(collider.parts.size());
        for (const EditorCompoundPartSettings& source : collider.parts) {
            hbn::CompoundPart part;
            part.shape = source.shape;
            part.center = source.center;
            part.rotation = eulerDegreesToQuaternion(source.rotationDegrees);
            part.size = source.size;
            component.parts.push_back(part);
        }
        component.trigger = collider.trigger;
        component.friction = collider.friction;
        component.restitution = collider.restitution;
        component.layer = collider.layer;
        component.mask = collider.mask;
        registry.emplace_or_replace<hbn::CompoundCollider>(target, component);
    });
    world_->endFrame(0.0F);
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool EditorInspector::readCharacterController(const hbn::PersistentId id,
                                              EditorCharacterControllerSettings& controller) const {
    if (world_ == nullptr || !id.valid()) {
        return false;
    }
    const entt::entity entity = world_->lookup(id);
    if (entity == entt::null) {
        return false;
    }
    controller = {};
    const auto* component = world_->registry().try_get<hbn::CharacterController>(entity);
    if (component == nullptr) {
        return true;
    }
    controller.present = true;
    controller.radius = component->radius;
    controller.height = component->height;
    controller.mass = component->mass;
    controller.maxStrength = component->maxStrength;
    controller.maxSlopeAngle = component->maxSlopeAngle;
    controller.mask = component->mask;
    controller.useGravity = component->useGravity;
    return true;
}

bool EditorInspector::applyCharacterController(const hbn::PersistentId id,
                                               const EditorCharacterControllerSettings& controller,
                                               std::string* error) {
    if (world_ == nullptr || !id.valid()) {
        setError(error, "no selection");
        return false;
    }
    if (!std::isfinite(controller.radius) || !std::isfinite(controller.height) ||
        !std::isfinite(controller.mass) || !std::isfinite(controller.maxStrength) ||
        !std::isfinite(controller.maxSlopeAngle)) {
        setError(error, "character controller contains a non-finite value");
        return false;
    }
    if (!(controller.radius > 0.0F) || !(controller.height > 0.0F) || !(controller.mass > 0.0F) ||
        controller.maxStrength < 0.0F || controller.maxSlopeAngle < 0.0F ||
        controller.maxSlopeAngle > 89.0F) {
        setError(error, "character controller dimensions/strength/slope is invalid");
        return false;
    }
    const entt::entity entity = world_->lookup(id);
    if (entity == entt::null) {
        setError(error, "entity is not in the editor world");
        return false;
    }
    hbn::World* world = world_;
    world_->commands().withComponent(entity, [world, controller](const entt::entity target) {
        auto& registry = world->registry();
        if (!controller.present) {
            registry.remove<hbn::CharacterController>(target);
            return;
        }
        hbn::CharacterController component =
            registry.try_get<hbn::CharacterController>(target) != nullptr
                ? registry.get<hbn::CharacterController>(target)
                : hbn::CharacterController{};
        component.radius = controller.radius;
        component.height = controller.height;
        component.mass = controller.mass;
        component.maxStrength = controller.maxStrength;
        component.maxSlopeAngle = controller.maxSlopeAngle;
        component.mask = controller.mask;
        component.useGravity = controller.useGravity;
        registry.emplace_or_replace<hbn::CharacterController>(target, component);
    });
    world_->endFrame(0.0F);
    if (error != nullptr) {
        error->clear();
    }
    return true;
}
bool EditorInspector::readJoint(const hbn::PersistentId id, EditorJointSettings& joint) const {
    if (world_ == nullptr || !id.valid()) {
        return false;
    }
    const entt::entity entity = world_->lookup(id);
    if (entity == entt::null) {
        return false;
    }
    joint = {};
    const auto* component = world_->registry().try_get<hbn::Joint>(entity);
    if (component == nullptr) {
        return true;
    }
    joint.present = true;
    joint.connected = component->connected.value;
    joint.kind = component->kind;
    joint.anchorA = component->anchorA;
    joint.anchorB = component->anchorB;
    joint.axis = component->axis;
    joint.minDistance = component->minDistance;
    joint.maxDistance = component->maxDistance;
    joint.minAngle = component->minAngle;
    joint.maxAngle = component->maxAngle;
    return true;
}

bool EditorInspector::applyJoint(const hbn::PersistentId id, const EditorJointSettings& joint,
                                 std::string* error) {
    if (world_ == nullptr || !id.valid()) {
        setError(error, "no selection");
        return false;
    }
    if (!finite(joint.anchorA) || !finite(joint.anchorB) || !finite(joint.axis) ||
        !std::isfinite(joint.minDistance) || !std::isfinite(joint.maxDistance) ||
        !std::isfinite(joint.minAngle) || !std::isfinite(joint.maxAngle)) {
        setError(error, "joint contains a non-finite value");
        return false;
    }
    if (joint.kind == hbn::JointKind::Hinge) {
        const float axisLengthSquared =
            joint.axis.x * joint.axis.x + joint.axis.y * joint.axis.y + joint.axis.z * joint.axis.z;
        if (!(axisLengthSquared > 1.0e-12F) || joint.minAngle < -kPi || joint.maxAngle > kPi ||
            joint.minAngle > joint.maxAngle || joint.minAngle > 0.0F || joint.maxAngle < 0.0F) {
            setError(error, "joint hinge axis/limits are invalid");
            return false;
        }
    }
    if (joint.kind == hbn::JointKind::Distance && joint.minDistance >= 0.0F &&
        joint.maxDistance >= 0.0F && joint.minDistance > joint.maxDistance) {
        setError(error, "joint distance limits are invalid");
        return false;
    }
    const entt::entity entity = world_->lookup(id);
    if (entity == entt::null) {
        setError(error, "entity is not in the editor world");
        return false;
    }
    hbn::World* world = world_;
    world_->commands().withComponent(entity, [world, joint](const entt::entity target) {
        auto& registry = world->registry();
        if (!joint.present) {
            registry.remove<hbn::Joint>(target);
            return;
        }
        hbn::Joint component;
        component.connected = hbn::PersistentId(joint.connected);
        component.kind = joint.kind;
        component.anchorA = joint.anchorA;
        component.anchorB = joint.anchorB;
        component.axis = joint.axis;
        component.minDistance = joint.minDistance;
        component.maxDistance = joint.maxDistance;
        component.minAngle = joint.minAngle;
        component.maxAngle = joint.maxAngle;
        registry.emplace_or_replace<hbn::Joint>(target, component);
    });
    world_->endFrame(0.0F);
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool EditorInspector::readRigidBody2D(const hbn::PersistentId id,
                                      EditorRigidBody2DSettings& body) const {
    if (world_ == nullptr || !id.valid()) {
        return false;
    }
    const entt::entity entity = world_->lookup(id);
    if (entity == entt::null) {
        return false;
    }
    body = {};
    const auto* component = world_->registry().try_get<hbn::RigidBody2D>(entity);
    if (component == nullptr) {
        return true;
    }
    body.present = true;
    body.motionType = component->motionType;
    body.mass = component->mass;
    body.gravityScale = component->gravityScale;
    body.linearDamping = component->linearDamping;
    body.angularDamping = component->angularDamping;
    body.fixedRotation = component->fixedRotation;
    body.enabled = component->enabled;
    body.continuous = component->continuous;
    return true;
}

bool EditorInspector::applyRigidBody2D(const hbn::PersistentId id,
                                       const EditorRigidBody2DSettings& body, std::string* error) {
    if (world_ == nullptr || !id.valid()) {
        setError(error, "no selection");
        return false;
    }
    if (!std::isfinite(body.mass) || !std::isfinite(body.gravityScale) ||
        !std::isfinite(body.linearDamping) || !std::isfinite(body.angularDamping)) {
        setError(error, "rigid body 2d contains a non-finite value");
        return false;
    }
    if (body.mass < 0.0F || body.linearDamping < 0.0F || body.angularDamping < 0.0F) {
        setError(error, "rigid body 2d mass/damping is invalid");
        return false;
    }
    const entt::entity entity = world_->lookup(id);
    if (entity == entt::null) {
        setError(error, "entity is not in the editor world");
        return false;
    }
    hbn::World* world = world_;
    world_->commands().withComponent(entity, [world, body](const entt::entity target) {
        auto& registry = world->registry();
        if (!body.present) {
            registry.remove<hbn::RigidBody2D>(target);
            return;
        }
        hbn::RigidBody2D component;
        component.motionType = body.motionType;
        component.mass = body.mass;
        component.gravityScale = body.gravityScale;
        component.linearDamping = body.linearDamping;
        component.angularDamping = body.angularDamping;
        component.fixedRotation = body.fixedRotation;
        component.enabled = body.enabled;
        component.continuous = body.continuous;
        registry.emplace_or_replace<hbn::RigidBody2D>(target, component);
    });
    world_->endFrame(0.0F);
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool EditorInspector::readCollider2D(const hbn::PersistentId id,
                                     EditorCollider2DSettings& collider) const {
    if (world_ == nullptr || !id.valid()) {
        return false;
    }
    const entt::entity entity = world_->lookup(id);
    if (entity == entt::null) {
        return false;
    }
    collider = {};
    const auto* component = world_->registry().try_get<hbn::Collider2D>(entity);
    if (component == nullptr) {
        return true;
    }
    collider.present = true;
    collider.shape = component->shape;
    collider.size = component->size;
    collider.radius = component->radius;
    collider.offset = component->offset;
    collider.points = component->points;
    collider.trigger = component->trigger;
    collider.enabled = component->enabled;
    collider.friction = component->friction;
    collider.restitution = component->restitution;
    collider.layer = component->layer;
    collider.mask = component->mask;
    collider.oneWay = component->oneWay;
    return true;
}

bool EditorInspector::applyCollider2D(const hbn::PersistentId id,
                                      const EditorCollider2DSettings& collider,
                                      std::string* error) {
    constexpr std::size_t kMaxPoints = 256;
    if (world_ == nullptr || !id.valid()) {
        setError(error, "no selection");
        return false;
    }
    if (!finite(collider.size) || !finite(collider.offset) || !std::isfinite(collider.radius) ||
        !std::isfinite(collider.friction) || !std::isfinite(collider.restitution)) {
        setError(error, "collider 2d contains a non-finite value");
        return false;
    }
    if (!(collider.size.x > 0.0F) || !(collider.size.y > 0.0F) || !(collider.radius > 0.0F) ||
        collider.friction < 0.0F || collider.restitution < 0.0F || collider.restitution > 1.0F ||
        collider.points.size() > kMaxPoints) {
        setError(error, "collider 2d size/radius/material/points is invalid");
        return false;
    }
    for (const hbn::Vec2 point : collider.points) {
        if (!finite(point)) {
            setError(error, "collider 2d point is non-finite");
            return false;
        }
    }
    if (collider.shape == hbn::Collider2DShape::Polygon && !collider.points.empty() &&
        collider.points.size() < 3U) {
        setError(error, "collider 2d polygon requires at least three points");
        return false;
    }
    if (collider.shape == hbn::Collider2DShape::Edge && collider.points.size() < 2U) {
        setError(error, "collider 2d edge requires at least two points");
        return false;
    }
    const entt::entity entity = world_->lookup(id);
    if (entity == entt::null) {
        setError(error, "entity is not in the editor world");
        return false;
    }
    hbn::World* world = world_;
    world_->commands().withComponent(entity, [world, collider](const entt::entity target) {
        auto& registry = world->registry();
        if (!collider.present) {
            registry.remove<hbn::Collider2D>(target);
            return;
        }
        hbn::Collider2D component;
        component.shape = collider.shape;
        component.size = collider.size;
        component.radius = collider.radius;
        component.offset = collider.offset;
        component.points = collider.points;
        component.trigger = collider.trigger;
        component.enabled = collider.enabled;
        component.friction = collider.friction;
        component.restitution = collider.restitution;
        component.layer = collider.layer;
        component.mask = collider.mask;
        component.oneWay = collider.oneWay;
        registry.emplace_or_replace<hbn::Collider2D>(target, component);
    });
    world_->endFrame(0.0F);
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool EditorInspector::readJoint2D(const hbn::PersistentId id, EditorJoint2DSettings& joint) const {
    if (world_ == nullptr || !id.valid()) {
        return false;
    }
    const entt::entity entity = world_->lookup(id);
    if (entity == entt::null) {
        return false;
    }
    joint = {};
    const auto* component = world_->registry().try_get<hbn::Joint2D>(entity);
    if (component == nullptr) {
        return true;
    }
    joint.present = true;
    joint.connected = component->connected.value;
    joint.kind = component->kind;
    joint.anchorA = component->anchorA;
    joint.anchorB = component->anchorB;
    joint.axis = component->axis;
    joint.length = component->length;
    joint.enableLimit = component->enableLimit;
    joint.minLimit = component->minLimit;
    joint.maxLimit = component->maxLimit;
    joint.enableMotor = component->enableMotor;
    joint.motorSpeed = component->motorSpeed;
    joint.maxMotorForce = component->maxMotorForce;
    joint.frequency = component->frequency;
    joint.damping = component->damping;
    joint.collideConnected = component->collideConnected;
    joint.enabled = component->enabled;
    return true;
}

bool EditorInspector::applyJoint2D(const hbn::PersistentId id, const EditorJoint2DSettings& joint,
                                   std::string* error) {
    if (world_ == nullptr || !id.valid()) {
        setError(error, "no selection");
        return false;
    }
    if (!finite(joint.anchorA) || !finite(joint.anchorB) || !finite(joint.axis) ||
        !std::isfinite(joint.length) || !std::isfinite(joint.minLimit) ||
        !std::isfinite(joint.maxLimit) || !std::isfinite(joint.motorSpeed) ||
        !std::isfinite(joint.maxMotorForce) || !std::isfinite(joint.frequency) ||
        !std::isfinite(joint.damping)) {
        setError(error, "joint 2d contains a non-finite value");
        return false;
    }
    if (joint.length <= 0.0F || joint.maxMotorForce < 0.0F || joint.frequency < 0.0F ||
        joint.damping < 0.0F) {
        setError(error, "joint 2d length/force/spring is invalid");
        return false;
    }
    if (joint.enableLimit && joint.minLimit > joint.maxLimit) {
        setError(error, "joint 2d limits are invalid");
        return false;
    }
    if (joint.kind == hbn::Joint2DKind::Prismatic) {
        const float axisLength =
            std::sqrt(joint.axis.x * joint.axis.x + joint.axis.y * joint.axis.y);
        if (!(axisLength > 1.0e-6F)) {
            setError(error, "joint 2d prismatic axis is invalid");
            return false;
        }
    }
    const entt::entity entity = world_->lookup(id);
    if (entity == entt::null) {
        setError(error, "entity is not in the editor world");
        return false;
    }
    hbn::World* world = world_;
    world_->commands().withComponent(entity, [world, joint](const entt::entity target) {
        auto& registry = world->registry();
        if (!joint.present) {
            registry.remove<hbn::Joint2D>(target);
            return;
        }
        hbn::Joint2D component;
        component.connected = hbn::PersistentId(joint.connected);
        component.kind = joint.kind;
        component.anchorA = joint.anchorA;
        component.anchorB = joint.anchorB;
        component.axis = joint.axis;
        component.length = joint.length;
        component.enableLimit = joint.enableLimit;
        component.minLimit = joint.minLimit;
        component.maxLimit = joint.maxLimit;
        component.enableMotor = joint.enableMotor;
        component.motorSpeed = joint.motorSpeed;
        component.maxMotorForce = joint.maxMotorForce;
        component.frequency = joint.frequency;
        component.damping = joint.damping;
        component.collideConnected = joint.collideConnected;
        component.enabled = joint.enabled;
        registry.emplace_or_replace<hbn::Joint2D>(target, component);
    });
    world_->endFrame(0.0F);
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool EditorInspector::readWheeledVehicle2D(const hbn::PersistentId id,
                                           EditorWheeledVehicle2DSettings& vehicle) const {
    if (world_ == nullptr || !id.valid()) {
        return false;
    }
    const entt::entity entity = world_->lookup(id);
    if (entity == entt::null) {
        return false;
    }
    vehicle = {};
    const auto* component = world_->registry().try_get<hbn::WheeledVehicle2D>(entity);
    if (component == nullptr) {
        return true;
    }
    vehicle.present = true;
    vehicle.motorSpeed = component->motorSpeed;
    vehicle.enabled = component->enabled;
    vehicle.wheels.reserve(component->wheels.size());
    for (const hbn::WheeledVehicle2DWheel& source : component->wheels) {
        EditorWheeledVehicle2DWheelSettings wheel;
        wheel.wheel = source.wheel.value;
        wheel.anchorA = source.anchorA;
        wheel.anchorB = source.anchorB;
        wheel.axis = source.axis;
        wheel.frequency = source.frequency;
        wheel.damping = source.damping;
        wheel.enableLimit = source.enableLimit;
        wheel.minLimit = source.minLimit;
        wheel.maxLimit = source.maxLimit;
        wheel.enableMotor = source.enableMotor;
        wheel.maxMotorTorque = source.maxMotorTorque;
        wheel.drive = source.drive;
        vehicle.wheels.push_back(wheel);
    }
    return true;
}

bool EditorInspector::applyWheeledVehicle2D(const hbn::PersistentId id,
                                            const EditorWheeledVehicle2DSettings& vehicle,
                                            std::string* error) {
    if (world_ == nullptr || !id.valid()) {
        setError(error, "no selection");
        return false;
    }
    if (vehicle.present && vehicle.wheels.empty()) {
        setError(error, "wheeled vehicle 2d has no wheels");
        return false;
    }
    if (!std::isfinite(vehicle.motorSpeed)) {
        setError(error, "wheeled vehicle 2d contains a non-finite value");
        return false;
    }
    for (const EditorWheeledVehicle2DWheelSettings& wheel : vehicle.wheels) {
        if (!hbn::PersistentId(wheel.wheel).valid()) {
            setError(error, "wheeled vehicle 2d wheel reference is invalid");
            return false;
        }
        if (!finite(wheel.anchorA) || !finite(wheel.anchorB) || !finite(wheel.axis) ||
            !std::isfinite(wheel.frequency) || !std::isfinite(wheel.damping) ||
            !std::isfinite(wheel.minLimit) || !std::isfinite(wheel.maxLimit) ||
            !std::isfinite(wheel.maxMotorTorque)) {
            setError(error, "wheeled vehicle 2d wheel contains a non-finite value");
            return false;
        }
        const float axisLengthSquared =
            wheel.axis.x * wheel.axis.x + wheel.axis.y * wheel.axis.y;
        if (!(axisLengthSquared > 1.0e-12F) || wheel.frequency < 0.0F || wheel.damping < 0.0F ||
            wheel.maxMotorTorque < 0.0F ||
            (wheel.enableLimit && wheel.minLimit > wheel.maxLimit)) {
            setError(error, "wheeled vehicle 2d wheel settings are invalid");
            return false;
        }
    }
    const entt::entity entity = world_->lookup(id);
    if (entity == entt::null) {
        setError(error, "entity is not in the editor world");
        return false;
    }
    hbn::World* world = world_;
    world_->commands().withComponent(entity, [world, vehicle](const entt::entity target) {
        auto& registry = world->registry();
        if (!vehicle.present) {
            registry.remove<hbn::WheeledVehicle2D>(target);
            return;
        }
        hbn::WheeledVehicle2D component;
        component.motorSpeed = vehicle.motorSpeed;
        component.enabled = vehicle.enabled;
        component.wheels.reserve(vehicle.wheels.size());
        for (const EditorWheeledVehicle2DWheelSettings& source : vehicle.wheels) {
            hbn::WheeledVehicle2DWheel wheel;
            wheel.wheel = hbn::PersistentId(source.wheel);
            wheel.anchorA = source.anchorA;
            wheel.anchorB = source.anchorB;
            wheel.axis = source.axis;
            wheel.frequency = source.frequency;
            wheel.damping = source.damping;
            wheel.enableLimit = source.enableLimit;
            wheel.minLimit = source.minLimit;
            wheel.maxLimit = source.maxLimit;
            wheel.enableMotor = source.enableMotor;
            wheel.maxMotorTorque = source.maxMotorTorque;
            wheel.drive = source.drive;
            component.wheels.push_back(wheel);
        }
        registry.emplace_or_replace<hbn::WheeledVehicle2D>(target, component);
    });
    world_->endFrame(0.0F);
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool EditorInspector::readWheeledVehicle(const hbn::PersistentId id,
                                         EditorWheeledVehicleSettings& vehicle) const {
    if (world_ == nullptr || !id.valid()) {
        return false;
    }
    const entt::entity entity = world_->lookup(id);
    if (entity == entt::null) {
        return false;
    }
    vehicle = {};
    const auto* component = world_->registry().try_get<hbn::WheeledVehicle>(entity);
    if (component == nullptr) {
        return true;
    }
    vehicle.present = true;
    vehicle.chassis = component->chassis.value;
    vehicle.up = component->up;
    vehicle.forward = component->forward;
    vehicle.maxPitchRollAngle = component->maxPitchRollAngle;
    vehicle.maxEngineTorque = component->maxEngineTorque;
    vehicle.wheels.reserve(component->wheels.size());
    for (const hbn::WheeledVehicleWheel& source : component->wheels) {
        EditorVehicleWheelSettings wheel;
        wheel.position = source.position;
        wheel.radius = source.radius;
        wheel.width = source.width;
        wheel.suspensionMinLength = source.suspensionMinLength;
        wheel.suspensionMaxLength = source.suspensionMaxLength;
        wheel.steerable = source.steerable;
        wheel.maxSteerAngle = source.maxSteerAngle;
        wheel.brakeTorque = source.brakeTorque;
        wheel.handbrakeTorque = source.handbrakeTorque;
        wheel.suspensionFrequency = source.suspensionFrequency;
        wheel.suspensionDamping = source.suspensionDamping;
        wheel.tireFriction = source.tireFriction;
        vehicle.wheels.push_back(wheel);
    }
    vehicle.engineIdleRPM = component->engineIdleRPM;
    vehicle.engineMaxRPM = component->engineMaxRPM;
    vehicle.differentialTorqueSplit = component->differentialTorqueSplit;
    vehicle.antiRollBarStiffness = component->antiRollBarStiffness;
    vehicle.engineTorqueCurve.reserve(component->engineTorqueCurve.size());
    for (const hbn::WheeledVehicleTorquePoint& source : component->engineTorqueCurve) {
        vehicle.engineTorqueCurve.push_back({source.rpm, source.torqueRatio});
    }
    return true;
}

bool EditorInspector::applyWheeledVehicle(const hbn::PersistentId id,
                                          const EditorWheeledVehicleSettings& vehicle,
                                          std::string* error) {
    if (world_ == nullptr || !id.valid()) {
        setError(error, "no selection");
        return false;
    }
    if (vehicle.present) {
        if (vehicle.wheels.empty()) {
            setError(error, "wheeled vehicle has no wheels");
            return false;
        }
        if (!finite(vehicle.up) || !finite(vehicle.forward) ||
            !std::isfinite(vehicle.maxPitchRollAngle) || !std::isfinite(vehicle.maxEngineTorque) ||
            !std::isfinite(vehicle.engineIdleRPM) || !std::isfinite(vehicle.engineMaxRPM) ||
            !std::isfinite(vehicle.differentialTorqueSplit) ||
            !std::isfinite(vehicle.antiRollBarStiffness)) {
            setError(error, "wheeled vehicle contains a non-finite value");
            return false;
        }
        const float upLengthSquared =
            vehicle.up.x * vehicle.up.x + vehicle.up.y * vehicle.up.y + vehicle.up.z * vehicle.up.z;
        const float forwardLengthSquared = vehicle.forward.x * vehicle.forward.x +
                                           vehicle.forward.y * vehicle.forward.y +
                                           vehicle.forward.z * vehicle.forward.z;
        if (!(upLengthSquared > 1.0e-12F) || !(forwardLengthSquared > 1.0e-12F) ||
            vehicle.maxPitchRollAngle < 0.0F || vehicle.maxEngineTorque < 0.0F ||
            vehicle.engineIdleRPM < 0.0F || vehicle.engineMaxRPM <= vehicle.engineIdleRPM ||
            vehicle.differentialTorqueSplit < 0.0F || vehicle.differentialTorqueSplit > 1.0F ||
            vehicle.antiRollBarStiffness < 0.0F) {
            setError(error, "wheeled vehicle orientation/settings are invalid");
            return false;
        }
        for (const EditorVehicleTorquePoint& point : vehicle.engineTorqueCurve) {
            if (!std::isfinite(point.rpm) || !std::isfinite(point.torqueRatio) ||
                point.rpm < 0.0F || point.rpm > vehicle.engineMaxRPM || point.torqueRatio < 0.0F) {
                setError(error, "wheeled vehicle torque curve is invalid");
                return false;
            }
        }
        for (const EditorVehicleWheelSettings& wheel : vehicle.wheels) {
            if (!finite(wheel.position) || !std::isfinite(wheel.radius) ||
                !std::isfinite(wheel.width) || !std::isfinite(wheel.suspensionMinLength) ||
                !std::isfinite(wheel.suspensionMaxLength) || !(wheel.radius > 0.0F) ||
                !(wheel.width > 0.0F) || wheel.suspensionMinLength < 0.0F ||
                wheel.suspensionMaxLength < wheel.suspensionMinLength ||
                !std::isfinite(wheel.maxSteerAngle) || wheel.maxSteerAngle < 0.0F ||
                wheel.maxSteerAngle > 90.0F || !std::isfinite(wheel.brakeTorque) ||
                wheel.brakeTorque < 0.0F || !std::isfinite(wheel.handbrakeTorque) ||
                wheel.handbrakeTorque < 0.0F || !std::isfinite(wheel.suspensionFrequency) ||
                !(wheel.suspensionFrequency > 0.0F) || !std::isfinite(wheel.suspensionDamping) ||
                wheel.suspensionDamping < 0.0F || !std::isfinite(wheel.tireFriction) ||
                wheel.tireFriction < 0.0F) {
                setError(error, "wheeled vehicle wheel settings are invalid");
                return false;
            }
        }
    }
    const entt::entity entity = world_->lookup(id);
    if (entity == entt::null) {
        setError(error, "entity is not in the editor world");
        return false;
    }
    hbn::World* world = world_;
    world_->commands().withComponent(entity, [world, vehicle](const entt::entity target) {
        auto& registry = world->registry();
        if (!vehicle.present) {
            registry.remove<hbn::WheeledVehicle>(target);
            return;
        }
        hbn::WheeledVehicle component;
        component.chassis = hbn::PersistentId(vehicle.chassis);
        component.up = vehicle.up;
        component.forward = vehicle.forward;
        component.maxPitchRollAngle = vehicle.maxPitchRollAngle;
        component.maxEngineTorque = vehicle.maxEngineTorque;
        component.engineIdleRPM = vehicle.engineIdleRPM;
        component.engineMaxRPM = vehicle.engineMaxRPM;
        component.differentialTorqueSplit = vehicle.differentialTorqueSplit;
        component.antiRollBarStiffness = vehicle.antiRollBarStiffness;
        component.engineTorqueCurve.reserve(vehicle.engineTorqueCurve.size());
        for (const EditorVehicleTorquePoint& source : vehicle.engineTorqueCurve) {
            component.engineTorqueCurve.push_back({source.rpm, source.torqueRatio});
        }
        component.wheels.reserve(vehicle.wheels.size());
        for (const EditorVehicleWheelSettings& source : vehicle.wheels) {
            hbn::WheeledVehicleWheel wheel;
            wheel.position = source.position;
            wheel.radius = source.radius;
            wheel.width = source.width;
            wheel.suspensionMinLength = source.suspensionMinLength;
            wheel.suspensionMaxLength = source.suspensionMaxLength;
            wheel.steerable = source.steerable;
            wheel.maxSteerAngle = source.maxSteerAngle;
            wheel.brakeTorque = source.brakeTorque;
            wheel.handbrakeTorque = source.handbrakeTorque;
            wheel.suspensionFrequency = source.suspensionFrequency;
            wheel.suspensionDamping = source.suspensionDamping;
            wheel.tireFriction = source.tireFriction;
            component.wheels.push_back(wheel);
        }
        registry.emplace_or_replace<hbn::WheeledVehicle>(target, component);
    });
    world_->endFrame(0.0F);
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool EditorInspector::readRagdoll(const hbn::PersistentId id,
                                  EditorRagdollSettings& ragdoll) const {
    if (world_ == nullptr || !id.valid()) {
        return false;
    }
    const entt::entity entity = world_->lookup(id);
    if (entity == entt::null) {
        return false;
    }
    ragdoll = {};
    const auto* component = world_->registry().try_get<hbn::Ragdoll>(entity);
    if (component == nullptr) {
        return true;
    }
    ragdoll.present = true;
    ragdoll.layer = component->layer;
    ragdoll.mask = component->mask;
    ragdoll.useGravity = component->useGravity;
    ragdoll.active = component->active;
    ragdoll.bones.reserve(component->bones.size());
    for (const hbn::RagdollBone& source : component->bones) {
        EditorRagdollBoneSettings bone;
        bone.entity = source.entity.value;
        bone.parent = source.parent.value;
        bone.anchor = source.anchor;
        bone.radius = source.radius;
        bone.halfHeight = source.halfHeight;
        bone.mass = source.mass;
        ragdoll.bones.push_back(bone);
    }
    return true;
}

bool EditorInspector::applyRagdoll(const hbn::PersistentId id, const EditorRagdollSettings& ragdoll,
                                   std::string* error) {
    if (world_ == nullptr || !id.valid()) {
        setError(error, "no selection");
        return false;
    }
    if (ragdoll.present) {
        if (ragdoll.bones.empty()) {
            setError(error, "ragdoll has no bones");
            return false;
        }
        std::unordered_set<std::uint64_t> boneIds;
        boneIds.reserve(ragdoll.bones.size());
        for (const EditorRagdollBoneSettings& bone : ragdoll.bones) {
            if (bone.entity == 0 || world_->lookup(hbn::PersistentId(bone.entity)) == entt::null) {
                setError(error, "ragdoll bone entity is missing");
                return false;
            }
            if (!boneIds.insert(bone.entity).second) {
                setError(error, "ragdoll bone entity is duplicated");
                return false;
            }
            if (!finite(bone.anchor) || !std::isfinite(bone.radius) ||
                !std::isfinite(bone.halfHeight) || !std::isfinite(bone.mass)) {
                setError(error, "ragdoll contains a non-finite value");
                return false;
            }
            if (!(bone.radius > 0.0F) || bone.halfHeight < 0.0F || !(bone.mass > 0.0F)) {
                setError(error, "ragdoll bone dimensions or mass is invalid");
                return false;
            }
            const entt::entity boneEntity = world_->lookup(hbn::PersistentId(bone.entity));
            if (world_->registry().try_get<hbn::LocalTransform>(boneEntity) == nullptr) {
                setError(error, "ragdoll bone has no LocalTransform");
                return false;
            }
        }
        for (const EditorRagdollBoneSettings& bone : ragdoll.bones) {
            if (bone.parent != 0 && !boneIds.contains(bone.parent)) {
                setError(error, "ragdoll parent is not a bone in the ragdoll");
                return false;
            }
        }
    }
    const entt::entity entity = world_->lookup(id);
    if (entity == entt::null) {
        setError(error, "entity is not in the editor world");
        return false;
    }
    hbn::World* world = world_;
    world_->commands().withComponent(entity, [world, ragdoll](const entt::entity target) {
        auto& registry = world->registry();
        if (!ragdoll.present) {
            registry.remove<hbn::Ragdoll>(target);
            return;
        }
        hbn::Ragdoll component;
        component.layer = ragdoll.layer;
        component.mask = ragdoll.mask;
        component.useGravity = ragdoll.useGravity;
        component.active = ragdoll.active;
        component.bones.reserve(ragdoll.bones.size());
        for (const EditorRagdollBoneSettings& source : ragdoll.bones) {
            hbn::RagdollBone bone;
            bone.entity = hbn::PersistentId(source.entity);
            bone.parent = hbn::PersistentId(source.parent);
            bone.anchor = source.anchor;
            bone.radius = source.radius;
            bone.halfHeight = source.halfHeight;
            bone.mass = source.mass;
            component.bones.push_back(bone);
        }
        registry.emplace_or_replace<hbn::Ragdoll>(target, component);
    });
    world_->endFrame(0.0F);
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool EditorInspector::generateRagdollFromHierarchy(const hbn::PersistentId id, std::string* error) {
    if (world_ == nullptr || !id.valid()) {
        setError(error, "no selection");
        return false;
    }
    const entt::entity root = world_->lookup(id);
    if (root == entt::null) {
        setError(error, "entity is not in the editor world");
        return false;
    }
    if (world_->registry().try_get<hbn::LocalTransform>(root) == nullptr) {
        setError(error, "ragdoll root has no LocalTransform");
        return false;
    }

    std::vector<entt::entity> entities;
    for (const entt::entity entity : world_->registry().view<const hbn::PersistentId>()) {
        entt::entity cursor = entity;
        std::unordered_set<entt::entity> visited;
        bool included = false;
        while (cursor != entt::null && visited.insert(cursor).second) {
            if (cursor == root) {
                included = true;
                break;
            }
            const auto* parent = world_->registry().try_get<hbn::Parent>(cursor);
            cursor = parent != nullptr ? parent->value : entt::null;
        }
        if (included && world_->registry().try_get<hbn::LocalTransform>(entity) != nullptr) {
            entities.push_back(entity);
        }
    }
    std::sort(entities.begin(), entities.end(),
              [this](const entt::entity lhs, const entt::entity rhs) {
                  return world_->persistentId(lhs).value < world_->persistentId(rhs).value;
              });
    const std::unordered_set<entt::entity> includedEntities(entities.begin(), entities.end());

    const auto* existing = world_->registry().try_get<hbn::Ragdoll>(root);
    EditorRagdollSettings ragdoll;
    ragdoll.present = true;
    if (existing != nullptr) {
        ragdoll.layer = existing->layer;
        ragdoll.mask = existing->mask;
        ragdoll.useGravity = existing->useGravity;
        ragdoll.active = existing->active;
    }

    const auto findExistingBone = [existing](const hbn::PersistentId entity) {
        if (existing == nullptr) {
            return static_cast<const hbn::RagdollBone*>(nullptr);
        }
        for (const hbn::RagdollBone& bone : existing->bones) {
            if (bone.entity == entity) {
                return &bone;
            }
        }
        return static_cast<const hbn::RagdollBone*>(nullptr);
    };

    for (const entt::entity entity : entities) {
        const hbn::PersistentId entityId = world_->persistentId(entity);
        EditorRagdollBoneSettings bone;
        bone.entity = entityId.value;
        const auto* parent = world_->registry().try_get<hbn::Parent>(entity);
        entt::entity parentEntity = parent != nullptr ? parent->value : entt::null;
        std::unordered_set<entt::entity> visited;
        while (parentEntity != entt::null && visited.insert(parentEntity).second) {
            if (includedEntities.contains(parentEntity)) {
                bone.parent = world_->persistentId(parentEntity).value;
                break;
            }
            const auto* nextParent = world_->registry().try_get<hbn::Parent>(parentEntity);
            parentEntity = nextParent != nullptr ? nextParent->value : entt::null;
        }
        bone.anchor = worldPose(*world_, entity).position;
        const hbn::LocalTransform& transform = world_->registry().get<hbn::LocalTransform>(entity);
        const float scaleY = std::abs(transform.scale.y);
        if (const hbn::RagdollBone* oldBone = findExistingBone(entityId); oldBone != nullptr) {
            bone.radius = oldBone->radius;
            bone.halfHeight = oldBone->halfHeight;
            bone.mass = oldBone->mass;
        } else {
            bone.radius = 0.08F;
            bone.halfHeight = std::max(0.0F, scaleY * 0.5F - bone.radius);
            bone.mass = 5.0F;
        }
        ragdoll.bones.push_back(bone);
    }
    return applyRagdoll(id, ragdoll, error);
}

bool EditorInspector::readAnimation(const hbn::PersistentId id,
                                    EditorAnimationSettings& animation) const {
    if (world_ == nullptr || !id.valid()) {
        return false;
    }
    const entt::entity entity = world_->lookup(id);
    if (entity == entt::null) {
        return false;
    }
    animation = {};
    const auto* component = world_->registry().try_get<hbn::AnimationPlayer>(entity);
    if (component == nullptr) {
        return true;
    }
    animation.present = true;
    animation.clipIndex = component->clipIndex;
    animation.speed = component->speed;
    animation.time = component->time;
    animation.fadeDuration = component->fadeDuration;
    animation.fadeMode = component->fadeMode;
    animation.sequenceMode = component->sequenceMode;
    animation.playing = component->playing;
    animation.applyRootMotion = component->applyRootMotion;
    animation.clipCount = component->clips.size();
    return true;
}

bool EditorInspector::applyAnimation(const hbn::PersistentId id,
                                     const EditorAnimationSettings& animation, std::string* error) {
    if (world_ == nullptr || !id.valid()) {
        setError(error, "no selection");
        return false;
    }
    if (!std::isfinite(animation.speed) || !std::isfinite(animation.time) ||
        !std::isfinite(animation.fadeDuration)) {
        setError(error, "animation contains a non-finite value");
        return false;
    }
    if (animation.fadeDuration < 0.0F || animation.clipIndex < 0) {
        setError(error, "animation fade/clip index is invalid");
        return false;
    }
    const entt::entity entity = world_->lookup(id);
    if (entity == entt::null) {
        setError(error, "entity is not in the editor world");
        return false;
    }
    const auto* existingAnimation = world_->registry().try_get<hbn::AnimationPlayer>(entity);
    if (animation.present && existingAnimation != nullptr && !existingAnimation->clips.empty() &&
        static_cast<std::size_t>(animation.clipIndex) >= existingAnimation->clips.size()) {
        setError(error, "animation clip index is out of range");
        return false;
    }
    hbn::World* world = world_;
    world_->commands().withComponent(entity, [world, animation](const entt::entity target) {
        auto& registry = world->registry();
        if (!animation.present) {
            registry.remove<hbn::AnimationPlayer>(target);
            return;
        }
        hbn::AnimationPlayer* existing = registry.try_get<hbn::AnimationPlayer>(target);
        hbn::AnimationPlayer component = existing != nullptr ? *existing : hbn::AnimationPlayer{};
        component.clipIndex = animation.clipIndex;
        component.speed = animation.speed;
        component.time = animation.time;
        component.fadeDuration = animation.fadeDuration;
        component.fadeMode = animation.fadeMode;
        component.sequenceMode = animation.sequenceMode;
        component.playing = animation.playing;
        component.applyRootMotion = animation.applyRootMotion;
        registry.emplace_or_replace<hbn::AnimationPlayer>(target, std::move(component));
    });
    world_->endFrame(0.0F);
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool EditorInspector::readAnimationBlendTree(const hbn::PersistentId id,
                                             EditorAnimationBlendTreeSettings& blendTree) const {
    if (world_ == nullptr || !id.valid()) {
        return false;
    }
    const entt::entity entity = world_->lookup(id);
    if (entity == entt::null) {
        return false;
    }
    blendTree = {};
    const auto* component = world_->registry().try_get<hbn::AnimationBlendTree>(entity);
    if (component == nullptr) {
        return true;
    }
    blendTree.present = true;
    blendTree.enabled = component->enabled;
    blendTree.mode = component->mode;
    blendTree.parameterX = component->parameterX;
    blendTree.parameterY = component->parameterY;
    blendTree.synchronizePhase = component->synchronizePhase;
    blendTree.samples = component->samples;
    return true;
}

bool EditorInspector::applyAnimationBlendTree(const hbn::PersistentId id,
                                              const EditorAnimationBlendTreeSettings& blendTree,
                                              std::string* error) {
    if (world_ == nullptr || !id.valid()) {
        setError(error, "no selection");
        return false;
    }
    if (!std::isfinite(blendTree.parameterX) || !std::isfinite(blendTree.parameterY)) {
        setError(error, "animation blend tree contains a non-finite value");
        return false;
    }
    if (blendTree.mode != hbn::AnimationBlendMode::Linear1D &&
        blendTree.mode != hbn::AnimationBlendMode::Directional2D &&
        blendTree.mode != hbn::AnimationBlendMode::Cartesian2D) {
        setError(error, "animation blend tree mode is invalid");
        return false;
    }
    for (const hbn::AnimationBlendSample& sample : blendTree.samples) {
        if (sample.clipIndex < 0 || !std::isfinite(sample.x) || !std::isfinite(sample.y)) {
            setError(error, "animation blend tree sample is invalid");
            return false;
        }
    }
    if (blendTree.present && blendTree.enabled && blendTree.samples.empty()) {
        setError(error, "animation blend tree has no samples");
        return false;
    }
    const entt::entity entity = world_->lookup(id);
    if (entity == entt::null) {
        setError(error, "entity is not in the editor world");
        return false;
    }
    hbn::World* world = world_;
    world_->commands().withComponent(entity, [world, blendTree](const entt::entity target) {
        auto& registry = world->registry();
        if (!blendTree.present) {
            registry.remove<hbn::AnimationBlendTree>(target);
            return;
        }
        hbn::AnimationBlendTree component;
        component.enabled = blendTree.enabled;
        component.mode = blendTree.mode;
        component.parameterX = blendTree.parameterX;
        component.parameterY = blendTree.parameterY;
        component.synchronizePhase = blendTree.synchronizePhase;
        component.samples = blendTree.samples;
        registry.emplace_or_replace<hbn::AnimationBlendTree>(target, std::move(component));
    });
    world_->endFrame(0.0F);
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool EditorInspector::readAnimationLOD(const hbn::PersistentId id,
                                       EditorAnimationLODSettings& lod) const {
    if (world_ == nullptr || !id.valid()) {
        return false;
    }
    const entt::entity entity = world_->lookup(id);
    if (entity == entt::null) {
        return false;
    }
    lod = {};
    const auto* component = world_->registry().try_get<hbn::AnimationLOD>(entity);
    if (component == nullptr) {
        return true;
    }
    lod.present = true;
    lod.lod = *component;
    return true;
}

bool EditorInspector::applyAnimationLOD(const hbn::PersistentId id,
                                        const EditorAnimationLODSettings& lod, std::string* error) {
    if (world_ == nullptr || !id.valid()) {
        setError(error, "no selection");
        return false;
    }
    const hbn::AnimationLOD& value = lod.lod;
    if (!std::isfinite(value.fullRateDistance) || !std::isfinite(value.halfRateDistance) ||
        !std::isfinite(value.lowRateDistance) || !std::isfinite(value.cullDistance) ||
        value.fullRateDistance < 0.0F || value.halfRateDistance < 0.0F ||
        value.lowRateDistance < 0.0F || value.cullDistance < 0.0F) {
        setError(error, "animation LOD contains an invalid distance");
        return false;
    }
    const entt::entity entity = world_->lookup(id);
    if (entity == entt::null) {
        setError(error, "entity is not in the editor world");
        return false;
    }
    hbn::World* world = world_;
    world_->commands().withComponent(entity, [world, lod](const entt::entity target) {
        auto& registry = world->registry();
        if (!lod.present) {
            registry.remove<hbn::AnimationLOD>(target);
            return;
        }
        registry.emplace_or_replace<hbn::AnimationLOD>(target, lod.lod);
    });
    world_->endFrame(0.0F);
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool EditorInspector::readAnimationIK(const hbn::PersistentId id,
                                      EditorAnimationIKSettings& ik) const {
    if (world_ == nullptr || !id.valid()) {
        return false;
    }
    const entt::entity entity = world_->lookup(id);
    if (entity == entt::null) {
        return false;
    }
    ik = {};
    if (const auto* rig = world_->registry().try_get<hbn::AnimationRig>(entity); rig != nullptr) {
        ik.rig = *rig;
        ik.rigPresent = true;
    }
    if (const auto* foot = world_->registry().try_get<hbn::AnimationFootIK>(entity);
        foot != nullptr) {
        ik.foot = *foot;
        ik.footPresent = true;
    }
    if (const auto* hand = world_->registry().try_get<hbn::AnimationHandIK>(entity);
        hand != nullptr) {
        ik.hand = *hand;
        ik.handPresent = true;
    }
    if (const auto* lookAt = world_->registry().try_get<hbn::AnimationLookAtIK>(entity);
        lookAt != nullptr) {
        ik.lookAt = *lookAt;
        ik.lookAtPresent = true;
    }
    return true;
}

bool EditorInspector::applyAnimationIK(const hbn::PersistentId id,
                                       const EditorAnimationIKSettings& ik, std::string* error) {
    if (world_ == nullptr || !id.valid()) {
        setError(error, "no selection");
        return false;
    }
    if (!std::isfinite(ik.foot.weight) || !std::isfinite(ik.foot.maxStepHeight) ||
        !std::isfinite(ik.foot.footOffset) || !std::isfinite(ik.foot.hipOffset) ||
        !std::isfinite(ik.hand.weight) || !std::isfinite(ik.lookAt.bodyWeight) ||
        !std::isfinite(ik.lookAt.headWeight) || !std::isfinite(ik.lookAt.eyesWeight) ||
        !std::isfinite(ik.lookAt.clampWeight) || !std::isfinite(ik.lookAt.maxYawDegrees) ||
        !std::isfinite(ik.lookAt.maxPitchDegrees)) {
        setError(error, "animation IK contains a non-finite value");
        return false;
    }
    const auto validTarget = [](const hbn::AnimationIKTarget& target) {
        return std::isfinite(target.positionWeight) && std::isfinite(target.rotationWeight) &&
               std::isfinite(target.position.x) && std::isfinite(target.position.y) &&
               std::isfinite(target.position.z) && std::isfinite(target.rotation.x) &&
               std::isfinite(target.rotation.y) && std::isfinite(target.rotation.z) &&
               std::isfinite(target.rotation.w);
    };
    if (!validTarget(ik.foot.left) || !validTarget(ik.foot.right) || !validTarget(ik.hand.left) ||
        !validTarget(ik.hand.right) || !validTarget(ik.lookAt.target)) {
        setError(error, "animation IK target contains a non-finite value");
        return false;
    }
    for (const hbn::AnimationBoneBinding& binding : ik.rig.bones) {
        if (static_cast<std::uint8_t>(binding.role) >
            static_cast<std::uint8_t>(hbn::AnimationBoneRole::RightEye)) {
            setError(error, "animation IK bone role is invalid");
            return false;
        }
    }
    const entt::entity entity = world_->lookup(id);
    if (entity == entt::null) {
        setError(error, "entity is not in the editor world");
        return false;
    }
    hbn::World* world = world_;
    world_->commands().withComponent(entity, [world, ik](const entt::entity target) {
        auto& registry = world->registry();
        if (!ik.rigPresent) {
            registry.remove<hbn::AnimationRig>(target);
        } else {
            registry.emplace_or_replace<hbn::AnimationRig>(target, ik.rig);
        }
        if (!ik.footPresent) {
            registry.remove<hbn::AnimationFootIK>(target);
        } else {
            registry.emplace_or_replace<hbn::AnimationFootIK>(target, ik.foot);
        }
        if (!ik.handPresent) {
            registry.remove<hbn::AnimationHandIK>(target);
        } else {
            registry.emplace_or_replace<hbn::AnimationHandIK>(target, ik.hand);
        }
        if (!ik.lookAtPresent) {
            registry.remove<hbn::AnimationLookAtIK>(target);
        } else {
            registry.emplace_or_replace<hbn::AnimationLookAtIK>(target, ik.lookAt);
        }
    });
    world_->endFrame(0.0F);
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool EditorInspector::readMorph(const hbn::PersistentId id, EditorMorphSettings& morph) const {
    if (world_ == nullptr || !id.valid()) {
        return false;
    }
    const entt::entity entity = world_->lookup(id);
    if (entity == entt::null) {
        return false;
    }
    morph = {};
    const auto* component = world_->registry().try_get<hbn::MorphWeights>(entity);
    if (component == nullptr) {
        return true;
    }
    morph.present = true;
    morph.weights = component->weights;
    morph.targetNames = component->targetNames;
    return true;
}

bool EditorInspector::applyMorph(const hbn::PersistentId id, const EditorMorphSettings& morph,
                                 std::string* error) {
    if (world_ == nullptr || !id.valid()) {
        setError(error, "no selection");
        return false;
    }
    for (const float weight : morph.weights) {
        if (!std::isfinite(weight)) {
            setError(error, "morph weight is not finite");
            return false;
        }
    }
    const entt::entity entity = world_->lookup(id);
    if (entity == entt::null) {
        setError(error, "entity is not in the editor world");
        return false;
    }
    hbn::World* world = world_;
    world_->commands().withComponent(entity, [world, morph](const entt::entity target) {
        auto& registry = world->registry();
        if (!morph.present) {
            registry.remove<hbn::MorphWeights>(target);
            return;
        }
        if (auto* existing = registry.try_get<hbn::MorphWeights>(target)) {
            existing->weights = morph.weights;
            return;
        }
        hbn::MorphWeights component;
        component.weights = morph.weights;
        registry.emplace_or_replace<hbn::MorphWeights>(target, std::move(component));
    });
    world_->endFrame(0.0F);
    if (error != nullptr) {
        error->clear();
    }
    return true;
}
bool EditorInspector::readVfxEmitter(const hbn::PersistentId id,
                                     EditorVfxEmitterSettings& emitter) const {
    if (world_ == nullptr || !id.valid()) {
        return false;
    }
    const entt::entity entity = world_->lookup(id);
    if (entity == entt::null) {
        return false;
    }
    emitter = {};
    const auto* component = world_->registry().try_get<hbn::vfx::VfxEmitter>(entity);
    if (component == nullptr) {
        return true;
    }
    emitter.present = true;
    const hbn::vfx::VfxEffectDesc& effect = component->effect;
    emitter.effectName = effect.name;
    emitter.assetPath = component->assetPath;
    emitter.emissionRate = effect.emissionRate;
    emitter.lifetime = effect.lifetime;
    emitter.startSpeed = effect.startSpeed;
    emitter.gravity = effect.gravity;
    emitter.size = effect.size;
    emitter.duration = effect.duration;
    emitter.looping = effect.looping;
    emitter.maxParticles = effect.maxParticles;
    emitter.seed = effect.seed;
    emitter.color = effect.color;
    emitter.colorStart =
        effect.colorOverLife.empty() ? effect.color : effect.colorOverLife.keys[0].color;
    emitter.colorEnd = effect.colorOverLife.empty()
                           ? effect.color
                           : effect.colorOverLife.keys[effect.colorOverLife.count - 1].color;
    emitter.sizeStart = effect.sizeOverLife.empty() ? 1.0F : effect.sizeOverLife.keys[0].value;
    emitter.sizeEnd = effect.sizeOverLife.empty()
                          ? 1.0F
                          : effect.sizeOverLife.keys[effect.sizeOverLife.count - 1].value;
    emitter.alphaStart = effect.alphaOverLife.empty() ? 1.0F : effect.alphaOverLife.keys[0].value;
    emitter.alphaEnd = effect.alphaOverLife.empty()
                           ? 1.0F
                           : effect.alphaOverLife.keys[effect.alphaOverLife.count - 1].value;
    emitter.emissionStart =
        effect.emissionOverLife.empty() ? 1.0F : effect.emissionOverLife.keys[0].value;
    emitter.emissionEnd =
        effect.emissionOverLife.empty()
            ? 1.0F
            : effect.emissionOverLife.keys[effect.emissionOverLife.count - 1].value;
    emitter.softParticles = effect.softParticles;
    emitter.softDistance = effect.softDistance;
    emitter.unlit = effect.unlit;
    emitter.playing = component->playing;
    emitter.playOnAwake = component->playOnAwake;
    emitter.playRate = component->playRate;
    emitter.gpuUseEffectDesc = component->gpuUseEffectDesc;
    emitter.sortingLayer = component->sortingLayer;
    emitter.sortingOrder = component->sortingOrder;
    emitter.rendererPriority = component->rendererPriority;
    return true;
}

bool EditorInspector::applyVfxEmitter(const hbn::PersistentId id,
                                      const EditorVfxEmitterSettings& emitter, std::string* error) {
    if (world_ == nullptr || !id.valid()) {
        setError(error, "no selection");
        return false;
    }
    const entt::entity entity = world_->lookup(id);
    if (entity == entt::null) {
        setError(error, "entity is not in the editor world");
        return false;
    }
    if (emitter.present && (!finite(emitter.gravity) || !finite(emitter.color) ||
                            !finite(emitter.colorStart) || !finite(emitter.colorEnd) ||
                            !std::isfinite(emitter.softDistance) || emitter.softDistance < 0.0F)) {
        setError(error, "vfx emitter contains an invalid value");
        return false;
    }
    hbn::World* world = world_;
    world_->commands().withComponent(entity, [world, emitter](const entt::entity target) {
        auto& registry = world->registry();
        if (!emitter.present) {
            registry.remove<hbn::vfx::VfxEmitter>(target);
            return;
        }
        hbn::vfx::VfxEmitter* existing = registry.try_get<hbn::vfx::VfxEmitter>(target);
        hbn::vfx::VfxEmitter component;
        if (existing != nullptr) {
            component = *existing;
        }
        component.effect.name = emitter.effectName;
        component.assetPath = emitter.assetPath;
        component.effect.emissionRate = emitter.emissionRate;
        component.effect.lifetime = emitter.lifetime;
        component.effect.startSpeed = emitter.startSpeed;
        component.effect.gravity = emitter.gravity;
        component.effect.size = emitter.size;
        component.effect.duration = emitter.duration;
        component.effect.looping = emitter.looping;
        component.effect.maxParticles = emitter.maxParticles;
        component.effect.seed = emitter.seed;
        component.effect.color = emitter.color;
        component.effect.colorOverLife.setEndpoints(emitter.colorStart, emitter.colorEnd);
        component.effect.sizeOverLife.setEndpoints(emitter.sizeStart, emitter.sizeEnd);
        component.effect.alphaOverLife.setEndpoints(emitter.alphaStart, emitter.alphaEnd);
        component.effect.emissionOverLife.setEndpoints(emitter.emissionStart, emitter.emissionEnd);
        component.effect.softParticles = emitter.softParticles;
        component.effect.softDistance = emitter.softDistance;
        component.effect.unlit = emitter.unlit;
        component.playing = emitter.playing;
        component.playOnAwake = emitter.playOnAwake;
        component.playRate = emitter.playRate;
        component.gpuUseEffectDesc = emitter.gpuUseEffectDesc;
        component.sortingLayer = emitter.sortingLayer;
        component.sortingOrder = emitter.sortingOrder;
        component.rendererPriority = emitter.rendererPriority;
        if (existing != nullptr) {
            *existing = std::move(component);
        } else {
            registry.emplace<hbn::vfx::VfxEmitter>(target, std::move(component));
        }
    });
    world_->endFrame(0.0F);
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool EditorInspector::readAudioListener(const hbn::PersistentId id,
                                        EditorAudioListenerSettings& listener) const {
    if (world_ == nullptr || !id.valid()) {
        return false;
    }
    const entt::entity entity = world_->lookup(id);
    if (entity == entt::null) {
        return false;
    }
    listener = {};
    const auto* component = world_->registry().try_get<hbn::AudioListener>(entity);
    if (component == nullptr) {
        return true;
    }
    listener.present = true;
    listener.enabled = component->enabled;
    return true;
}

bool EditorInspector::applyAudioListener(const hbn::PersistentId id,
                                         const EditorAudioListenerSettings& listener,
                                         std::string* error) {
    if (world_ == nullptr || !id.valid()) {
        setError(error, "no selection");
        return false;
    }
    const entt::entity entity = world_->lookup(id);
    if (entity == entt::null) {
        setError(error, "entity is not in the editor world");
        return false;
    }
    hbn::World* world = world_;
    world_->commands().withComponent(entity, [world, listener](const entt::entity target) {
        auto& registry = world->registry();
        if (!listener.present) {
            registry.remove<hbn::AudioListener>(target);
            return;
        }
        registry.emplace_or_replace<hbn::AudioListener>(target,
                                                        hbn::AudioListener{listener.enabled});
    });
    world_->endFrame(0.0F);
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool EditorInspector::readAudioReverb(const hbn::PersistentId id,
                                      EditorAudioReverbSettings& reverb) const {
    if (world_ == nullptr || !id.valid()) {
        return false;
    }
    const entt::entity entity = world_->lookup(id);
    if (entity == entt::null) {
        return false;
    }
    reverb = {};
    const auto* component = world_->registry().try_get<hbn::AudioReverbZone>(entity);
    if (component == nullptr) {
        return true;
    }
    reverb.present = true;
    reverb.halfExtents = component->halfExtents;
    reverb.preset = component->preset;
    reverb.priority = component->priority;
    reverb.transitionSeconds = component->transitionSeconds;
    reverb.enabled = component->enabled;
    return true;
}

bool EditorInspector::applyAudioReverb(const hbn::PersistentId id,
                                       const EditorAudioReverbSettings& reverb,
                                       std::string* error) {
    if (world_ == nullptr || !id.valid()) {
        setError(error, "no selection");
        return false;
    }
    if (!finite(reverb.halfExtents) || !std::isfinite(reverb.transitionSeconds)) {
        setError(error, "audio reverb contains a non-finite value");
        return false;
    }
    if (!(reverb.halfExtents.x > 0.0F) || !(reverb.halfExtents.y > 0.0F) ||
        !(reverb.halfExtents.z > 0.0F) || reverb.transitionSeconds < 0.0F) {
        setError(error, "audio reverb extents/transition is invalid");
        return false;
    }
    const entt::entity entity = world_->lookup(id);
    if (entity == entt::null) {
        setError(error, "entity is not in the editor world");
        return false;
    }
    hbn::World* world = world_;
    world_->commands().withComponent(entity, [world, reverb](const entt::entity target) {
        auto& registry = world->registry();
        if (!reverb.present) {
            registry.remove<hbn::AudioReverbZone>(target);
            return;
        }
        hbn::AudioReverbZone component = registry.try_get<hbn::AudioReverbZone>(target) != nullptr
                                             ? registry.get<hbn::AudioReverbZone>(target)
                                             : hbn::AudioReverbZone{};
        component.halfExtents = reverb.halfExtents;
        component.preset = reverb.preset;
        component.priority = reverb.priority;
        component.transitionSeconds = reverb.transitionSeconds;
        component.enabled = reverb.enabled;
        registry.emplace_or_replace<hbn::AudioReverbZone>(target, component);
    });
    world_->endFrame(0.0F);
    if (error != nullptr) {
        error->clear();
    }
    return true;
}
} // namespace hbn::editor
