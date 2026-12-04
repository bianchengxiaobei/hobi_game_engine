#pragma once

#include <hbn/asset/asset.hpp>
#include <hbn/core/ids.hpp>
#include <hbn/core/math.hpp>
#include <hbn/scene/components.hpp>
#include <hbn/scene/timeline_config.hpp>
#include <hbn/scene/vfx_components.hpp>
#include <hbn/scene/video_components.hpp>

#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace hbn {
class World;
}

namespace hbn::editor {

struct EditorTransform {
    hbn::Vec3 position{};
    hbn::Quat rotation{};
    hbn::Vec3 scale{1.0f, 1.0f, 1.0f};
};

hbn::Vec3 quaternionToEulerDegrees(const hbn::Quat& rotation);
hbn::Quat eulerDegreesToQuaternion(const hbn::Vec3& degrees);
hbn::Quat rotateQuaternionAroundAxis(const hbn::Quat& rotation, const hbn::Vec3& axis,
                                     float radians);
hbn::Vec3 rotateVector(const hbn::Quat& rotation, const hbn::Vec3& value);

struct EditorMetadata {
    std::string name;
    std::uint32_t layer = 0;
    bool disabled = false;
};

struct EditorScriptSettings {
    std::string className;
    bool enabled = true;
    bool present = false;
};

struct EditorMeshRendererSettings {
    hbn::asset::AssetGuid mesh{};
    std::vector<hbn::asset::AssetGuid> materials;
    std::vector<std::int32_t> submeshMaterials;
    bool castShadows = true;
    bool receiveShadows = true;
    std::int32_t sortingLayer = 0;
    std::int32_t sortingOrder = 0;
    std::uint16_t lightLayerMask = 0xffffU;
    bool present = false;
};

struct EditorSpriteRendererSettings {
    hbn::asset::AssetGuid sprite{};
    hbn::Vec4 color{1.0F, 1.0F, 1.0F, 1.0F};
    bool flipX = false;
    bool flipY = false;
    bool alphaClip = false;
    float alphaCutoff = 0.5F;
    std::int32_t sortingLayer = 0;
    std::int32_t sortingOrder = 0;
    std::int32_t rendererPriority = 0;
    std::uint16_t lightLayerMask = 0xffffU;
    bool castShadows = false;
    bool receiveShadows = false;
    hbn::Vec2 size{};
    hbn::SpriteDrawMode drawMode = hbn::SpriteDrawMode::Simple;
    hbn::SpriteTileMode tileMode = hbn::SpriteTileMode::Continuous;
    hbn::SpriteSortPoint sortPoint = hbn::SpriteSortPoint::Center;
    hbn::SpriteMaskInteraction maskInteraction = hbn::SpriteMaskInteraction::None;
    bool present = false;
};

struct EditorSpriteMaskSettings {
    hbn::asset::AssetGuid sprite{};
    float alphaCutoff = 0.5F;
    std::int32_t frontRange = 0;
    std::int32_t backRange = 0;
    bool enabled = true;
    bool present = false;
};

struct EditorPlanarLightStyleSettings {
    bool enabled = true;
    hbn::PlanarLightBlendMode blendMode = hbn::PlanarLightBlendMode::Additive;
    hbn::PlanarLightMaskChannel maskChannel = hbn::PlanarLightMaskChannel::None;
};

struct EditorPlanarLightSettings {
    hbn::PlanarLightShape shape = hbn::PlanarLightShape::Point;
    hbn::Vec4 color{1.0F, 1.0F, 1.0F, 1.0F};
    float intensity = 1.0F;
    float falloffIntensity = 0.5F;
    float falloffDistance = 0.5F;
    float pointInnerRadius = 0.0F;
    float pointOuterRadius = 1.0F;
    float pointInnerAngle = 0.0F;
    float pointOuterAngle = 360.0F;
    std::vector<hbn::Vec2> shapePath;
    hbn::asset::AssetGuid cookie{};
    std::int32_t blendStyle = 0;
    std::int32_t lightOrder = 0;
    hbn::PlanarLightOverlapOperation overlapOperation =
        hbn::PlanarLightOverlapOperation::Additive;
    bool useNormalMap = false;
    float normalMapDistance = 3.0F;
    bool shadowsEnabled = true;
    float shadowIntensity = 0.75F;
    float shadowSoftness = 0.3F;
    float shadowSoftnessFalloff = 0.5F;
    bool volumetricEnabled = false;
    float volumeIntensity = 1.0F;
    bool volumetricShadows = false;
    float shadowVolumeIntensity = 0.75F;
    std::vector<std::int32_t> targetSortingLayers;
    std::uint16_t lightLayerMask = 0xffffU;
    bool enabled = true;
    bool present = false;
};

struct EditorPlanarShadowCasterSettings {
    hbn::asset::AssetGuid sprite{};
    std::vector<hbn::Vec2> shapePath;
    float alphaCutoff = 0.1F;
    bool castsShadows = true;
    bool selfShadows = false;
    std::vector<std::int32_t> targetSortingLayers;
    std::uint16_t lightLayerMask = 0xffffU;
    bool enabled = true;
    bool present = false;
};

struct EditorPlanarStylesSettings {
    std::array<EditorPlanarLightStyleSettings, hbn::kMaxPlanarLightStyles> styles{{
        {true, hbn::PlanarLightBlendMode::Additive, hbn::PlanarLightMaskChannel::None},
        {true, hbn::PlanarLightBlendMode::Multiply, hbn::PlanarLightMaskChannel::None},
        {true, hbn::PlanarLightBlendMode::Subtractive, hbn::PlanarLightMaskChannel::None},
        {true, hbn::PlanarLightBlendMode::Additive, hbn::PlanarLightMaskChannel::None},
    }};
    bool present = false;
};

struct EditorCameraSettings {
    hbn::CameraProjection projection = hbn::CameraProjection::Perspective;
    float yfovDegrees = 60.0F;
    float nearClip = 0.1F;
    float farClip = 1000.0F;
    float xmag = 1.0F;
    float ymag = 1.0F;
    hbn::Vec4 clearColor{0.0F, 0.0F, 0.0F, 1.0F};
    std::uint32_t cullingMask = 0xffffffffU;
    std::int32_t priority = 0;
    bool present = false;
};

struct EditorLightSettings {
    hbn::LightType type = hbn::LightType::Point;
    hbn::Vec3 color{1.0F, 1.0F, 1.0F};
    float intensity = 1.0F;
    float range = 10.0F;
    float innerConeDegrees = 0.0F;
    float outerConeDegrees = 45.0F;
    bool castShadows = false;
    std::uint16_t lightLayerMask = 0xffffU;
    bool present = false;
};

struct EditorAudioSourceSettings {
    hbn::asset::AssetGuid clip{};
    hbn::AudioBus bus = hbn::AudioBus::Sfx;
    std::int32_t priority = 0;
    float volume = 1.0F;
    float pitch = 1.0F;
    bool loop = false;
    bool playOnAwake = true;
    bool spatial = true;
    float minDistance = 1.0F;
    float maxDistance = 500.0F;
    hbn::AudioRolloffMode rolloff = hbn::AudioRolloffMode::Logarithmic;
    bool present = false;
};

struct EditorVideoPlayerSettings {
    hbn::asset::AssetGuid clip{};
    std::string assetPath;
    std::string subtitlePath;
    bool playOnAwake = true;
    bool paused = false;
    bool loop = false;
    bool muted = false;
    bool muteEmbeddedAudio = false;
    float volume = 1.0F;
    float playbackSpeed = 1.0F;
    hbn::VideoRenderMode renderMode = hbn::VideoRenderMode::Surface;
    hbn::VideoAspectMode aspectMode = hbn::VideoAspectMode::Fit;
    hbn::Vec2 surfaceSize{1.0F, 0.5625F};
    bool doubleSided = false;
    bool receiveScenePostProcess = true;
    bool subtitlesEnabled = true;
    std::int32_t sortingLayer = 0;
    std::int32_t sortingOrder = 0;
    std::int32_t rendererPriority = 0;
    bool present = false;
};

struct EditorDecalSettings {
    hbn::asset::AssetGuid albedo{};
    hbn::Vec3 position{};
    hbn::Vec3 rotation{};
    hbn::Vec3 size{1.0F, 1.0F, 1.0F};
    hbn::Vec4 baseColor{1.0F, 1.0F, 1.0F, 1.0F};
    float opacity = 1.0F;
    std::uint32_t layerMask = 0x7fU;
    std::uint32_t channelMask = 0x1fU;
    bool enabled = true;
    bool present = false;
};

struct EditorReflectionProbeSettings {
    hbn::asset::AssetGuid image{};
    hbn::Vec3 position{};
    hbn::Vec3 rotation{};
    hbn::Vec3 boxExtents{1.0F, 1.0F, 1.0F};
    float blendDistance = 0.1F;
    float intensity = 1.0F;
    bool enabled = true;
    bool present = false;
};

struct EditorLocalFogSettings {
    hbn::LocalFogShape shape = hbn::LocalFogShape::Box;
    hbn::LocalFogFalloff falloff = hbn::LocalFogFalloff::Linear;
    hbn::Vec3 center{};
    hbn::Vec3 rotation{};
    hbn::Vec3 size{1.0F, 1.0F, 1.0F};
    hbn::Vec3 albedo{1.0F, 1.0F, 1.0F};
    float meanFreePath = 10.0F;
    float anisotropy = 0.0F;
    float distanceFadeStart = 10000.0F;
    float distanceFadeEnd = 10000.0F;
    hbn::asset::AssetGuid mask{};
    float maskIntensity = 1.0F;
    bool enabled = true;
    bool present = false;
};

struct EditorRigidBodySettings {
    hbn::MotionType motionType = hbn::MotionType::Dynamic;
    float mass = 1.0F;
    float drag = 0.0F;
    float angularDrag = 0.05F;
    bool useGravity = true;
    std::uint32_t constraints = 0;
    hbn::RigidBodyInterpolation interpolation = hbn::RigidBodyInterpolation::None;
    bool present = false;
};

struct EditorColliderSettings {
    hbn::ColliderShape shape = hbn::ColliderShape::Box;
    hbn::Vec3 size{1.0F, 1.0F, 1.0F};
    hbn::Vec3 center{};
    bool trigger = false;
    float friction = 0.6F;
    float restitution = 0.0F;
    std::uint32_t layer = 0;
    std::uint32_t mask = 0xffffffffU;
    bool doubleSided = false;
    bool present = false;
};

struct EditorCompoundPartSettings {
    hbn::CompoundPartShape shape = hbn::CompoundPartShape::Box;
    hbn::Vec3 center{};
    hbn::Vec3 rotationDegrees{};
    hbn::Vec3 size{1.0F, 1.0F, 1.0F};
};

struct EditorCompoundColliderSettings {
    std::vector<EditorCompoundPartSettings> parts;
    bool trigger = false;
    float friction = 0.6F;
    float restitution = 0.0F;
    std::uint32_t layer = 0;
    std::uint32_t mask = 0xffffffffU;
    bool present = false;
};

struct EditorCharacterControllerSettings {
    float radius = 0.4F;
    float height = 1.8F;
    float mass = 70.0F;
    float maxStrength = 100.0F;
    float maxSlopeAngle = 50.0F;
    std::uint32_t mask = 0xffffffffU;
    bool useGravity = true;
    bool present = false;
};

struct EditorJointSettings {
    std::uint64_t connected = 0;
    hbn::JointKind kind = hbn::JointKind::Fixed;
    hbn::Vec3 anchorA{};
    hbn::Vec3 anchorB{};
    hbn::Vec3 axis{0.0F, 1.0F, 0.0F};
    float minDistance = -1.0F;
    float maxDistance = -1.0F;
    float minAngle = -3.14159265F;
    float maxAngle = 3.14159265F;
    bool present = false;
};

struct EditorRigidBody2DSettings {
    hbn::MotionType motionType = hbn::MotionType::Dynamic;
    float mass = 1.0F;
    float gravityScale = 1.0F;
    float linearDamping = 0.0F;
    float angularDamping = 0.05F;
    bool fixedRotation = false;
    bool enabled = true;
    bool continuous = false;
    bool present = false;
};

struct EditorCollider2DSettings {
    hbn::Collider2DShape shape = hbn::Collider2DShape::Box;
    hbn::Vec2 size{1.0F, 1.0F};
    float radius = 0.5F;
    hbn::Vec2 offset{};
    std::vector<hbn::Vec2> points;
    bool trigger = false;
    bool enabled = true;
    float friction = 0.6F;
    float restitution = 0.0F;
    std::uint32_t layer = 0;
    std::uint32_t mask = 0xffffffffU;
    bool oneWay = false;
    bool present = false;
};

struct EditorJoint2DSettings {
    std::uint64_t connected = 0;
    hbn::Joint2DKind kind = hbn::Joint2DKind::Distance;
    hbn::Vec2 anchorA{};
    hbn::Vec2 anchorB{};
    hbn::Vec2 axis{1.0F, 0.0F};
    float length = 1.0F;
    bool enableLimit = false;
    float minLimit = -1.0F;
    float maxLimit = 1.0F;
    bool enableMotor = false;
    float motorSpeed = 0.0F;
    float maxMotorForce = 1000.0F;
    float frequency = 0.0F;
    float damping = 0.0F;
    bool collideConnected = false;
    bool enabled = true;
    bool present = false;
};

struct EditorWheeledVehicle2DWheelSettings {
    std::uint64_t wheel = 0;
    hbn::Vec2 anchorA{};
    hbn::Vec2 anchorB{};
    hbn::Vec2 axis{0.0F, 1.0F};
    float frequency = 4.0F;
    float damping = 0.7F;
    bool enableLimit = false;
    float minLimit = -1.0F;
    float maxLimit = 1.0F;
    bool enableMotor = true;
    float maxMotorTorque = 1000.0F;
    bool drive = true;
};

struct EditorWheeledVehicle2DSettings {
    std::vector<EditorWheeledVehicle2DWheelSettings> wheels;
    float motorSpeed = 0.0F;
    bool enabled = true;
    bool present = false;
};

struct EditorVehicleWheelSettings {
    hbn::Vec3 position{};
    float radius = 0.3F;
    float width = 0.1F;
    float suspensionMinLength = 0.15F;
    float suspensionMaxLength = 0.5F;
    bool steerable = false;
    float maxSteerAngle = 35.0F;
    float brakeTorque = 1500.0F;
    float handbrakeTorque = 4000.0F;
    float suspensionFrequency = 1.5F;
    float suspensionDamping = 0.5F;
    float tireFriction = 1.0F;
};

struct EditorVehicleTorquePoint {
    float rpm = 0.0F;
    float torqueRatio = 1.0F;
};

struct EditorWheeledVehicleSettings {
    std::uint64_t chassis = 0;
    std::vector<EditorVehicleWheelSettings> wheels;
    hbn::Vec3 up{0.0F, 1.0F, 0.0F};
    hbn::Vec3 forward{0.0F, 0.0F, 1.0F};
    float maxPitchRollAngle = 0.7F;
    float maxEngineTorque = 500.0F;
    float engineIdleRPM = 1000.0F;
    float engineMaxRPM = 6000.0F;
    std::vector<EditorVehicleTorquePoint> engineTorqueCurve;
    float differentialTorqueSplit = 0.5F;
    float antiRollBarStiffness = 0.0F;
    bool present = false;
};

struct EditorRagdollBoneSettings {
    std::uint64_t entity = 0;
    std::uint64_t parent = 0;
    hbn::Vec3 anchor{};
    float radius = 0.08F;
    float halfHeight = 0.2F;
    float mass = 5.0F;
};

struct EditorRagdollSettings {
    std::vector<EditorRagdollBoneSettings> bones;
    std::uint32_t layer = 0;
    std::uint32_t mask = 0xffffffffU;
    bool useGravity = true;
    bool active = true;
    bool present = false;
};

struct EditorTimelinePlayerSettings {
    hbn::asset::AssetGuid asset{};
    bool loop = false;
    float speed = 1.0F;
    std::vector<hbn::PersistentId> bindings;
    double startTime = 0.0;
    bool present = false;
};

struct EditorAnimationSettings {
    std::int32_t clipIndex = 0;
    float speed = 1.0F;
    float time = 0.0F;
    float fadeDuration = 0.0F;
    hbn::AnimationFadeMode fadeMode = hbn::AnimationFadeMode::FixedSpeed;
    hbn::AnimationSequenceMode sequenceMode = hbn::AnimationSequenceMode::Single;
    bool playing = true;
    bool applyRootMotion = false;
    std::size_t clipCount = 0;
    bool present = false;
};

struct EditorAnimationBlendTreeSettings {
    std::vector<hbn::AnimationBlendSample> samples;
    hbn::AnimationBlendMode mode = hbn::AnimationBlendMode::Linear1D;
    float parameterX = 0.0F;
    float parameterY = 0.0F;
    bool enabled = false;
    bool synchronizePhase = true;
    bool present = false;
};

struct EditorAnimationLODSettings {
    hbn::AnimationLOD lod;
    bool present = false;
};

struct EditorAnimationIKSettings {
    hbn::AnimationRig rig;
    hbn::AnimationFootIK foot;
    hbn::AnimationHandIK hand;
    hbn::AnimationLookAtIK lookAt;
    bool rigPresent = false;
    bool footPresent = false;
    bool handPresent = false;
    bool lookAtPresent = false;
};

struct EditorMorphSettings {
    std::vector<float> weights;
    std::vector<std::string> targetNames;
    bool present = false;
};

struct EditorVfxEmitterSettings {
    std::string effectName;
    std::string assetPath;
    float emissionRate = 32.0F;
    float lifetime = 1.0F;
    float startSpeed = 1.0F;
    hbn::Vec3 gravity{0.0F, -9.81F, 0.0F};
    float size = 0.1F;
    float duration = 1.0F;
    bool looping = true;
    std::uint32_t maxParticles = 256;
    std::uint32_t seed = 0;
    hbn::Vec4 color{1.0F, 1.0F, 1.0F, 1.0F};
    hbn::Vec4 colorStart{1.0F, 1.0F, 1.0F, 1.0F};
    hbn::Vec4 colorEnd{1.0F, 1.0F, 1.0F, 1.0F};
    float sizeStart = 1.0F;
    float sizeEnd = 1.0F;
    float alphaStart = 1.0F;
    float alphaEnd = 1.0F;
    float emissionStart = 1.0F;
    float emissionEnd = 1.0F;
    bool softParticles = true;
    float softDistance = 0.1F;
    bool unlit = true;
    bool playing = true;
    bool playOnAwake = true;
    float playRate = 1.0F;
    bool gpuUseEffectDesc = false;
    std::int32_t sortingLayer = 0;
    std::int32_t sortingOrder = 0;
    std::int32_t rendererPriority = 0;
    bool present = false;
};

struct EditorAudioListenerSettings {
    bool enabled = true;
    bool present = false;
};

struct EditorAudioReverbSettings {
    hbn::Vec3 halfExtents{1.0F, 1.0F, 1.0F};
    hbn::AudioReverbPreset preset = hbn::AudioReverbPreset::Generic;
    std::int32_t priority = 0;
    float transitionSeconds = 0.5F;
    bool enabled = true;
    bool present = false;
};

class EditorInspector {
  public:
    explicit EditorInspector(hbn::World& world);

    void setWorld(hbn::World& world);
    bool read(hbn::PersistentId id, EditorTransform& transform) const;
    bool apply(hbn::PersistentId id, const EditorTransform& transform,
               std::string* error = nullptr);
    bool addTransform(hbn::PersistentId id, const EditorTransform& transform,
                      std::string* error = nullptr);
    bool removeTransform(hbn::PersistentId id, std::string* error = nullptr);
    bool addComponent(hbn::PersistentId id, std::string_view type, std::string* error = nullptr);
    bool removeComponent(hbn::PersistentId id, std::string_view type, std::string* error = nullptr);
    bool readMetadata(hbn::PersistentId id, EditorMetadata& metadata) const;
    bool applyMetadata(hbn::PersistentId id, const EditorMetadata& metadata,
                       std::string* error = nullptr);
    bool readScript(hbn::PersistentId id, EditorScriptSettings& script) const;
    bool applyScript(hbn::PersistentId id, const EditorScriptSettings& script,
                     std::string* error = nullptr);
    bool readScriptProperties(hbn::PersistentId id,
                              std::vector<hbn::ScriptProperty>& properties) const;
    bool applyScriptProperties(hbn::PersistentId id,
                               const std::vector<hbn::ScriptProperty>& properties,
                               std::string* error = nullptr);
    bool addScriptProperty(hbn::PersistentId id, std::string_view name,
                           hbn::ScriptPropertyType type, std::string* error = nullptr);
    bool removeScriptProperty(hbn::PersistentId id, std::string_view name,
                              std::string* error = nullptr);
    bool readMeshRenderer(hbn::PersistentId id, EditorMeshRendererSettings& renderer) const;
    bool applyMeshRenderer(hbn::PersistentId id, const EditorMeshRendererSettings& renderer,
                           std::string* error = nullptr);
    bool readSpriteRenderer(hbn::PersistentId id, EditorSpriteRendererSettings& renderer) const;
    bool applySpriteRenderer(hbn::PersistentId id, const EditorSpriteRendererSettings& renderer,
                             std::string* error = nullptr);
    bool readSpriteMask(hbn::PersistentId id, EditorSpriteMaskSettings& mask) const;
    bool applySpriteMask(hbn::PersistentId id, const EditorSpriteMaskSettings& mask,
                         std::string* error = nullptr);
    bool readPlanarLight(hbn::PersistentId id, EditorPlanarLightSettings& light) const;
    bool applyPlanarLight(hbn::PersistentId id, const EditorPlanarLightSettings& light,
                          std::string* error = nullptr);
    bool readPlanarShadowCaster(hbn::PersistentId id,
                                EditorPlanarShadowCasterSettings& caster) const;
    bool applyPlanarShadowCaster(hbn::PersistentId id,
                                 const EditorPlanarShadowCasterSettings& caster,
                                 std::string* error = nullptr);
    bool readPlanarStyles(hbn::PersistentId id, EditorPlanarStylesSettings& styles) const;
    bool applyPlanarStyles(hbn::PersistentId id, const EditorPlanarStylesSettings& styles,
                           std::string* error = nullptr);
    bool readCamera(hbn::PersistentId id, EditorCameraSettings& camera) const;
    bool applyCamera(hbn::PersistentId id, const EditorCameraSettings& camera,
                     std::string* error = nullptr);
    bool readLight(hbn::PersistentId id, EditorLightSettings& light) const;
    bool applyLight(hbn::PersistentId id, const EditorLightSettings& light,
                    std::string* error = nullptr);
    bool readAudioSource(hbn::PersistentId id, EditorAudioSourceSettings& source) const;
    bool applyAudioSource(hbn::PersistentId id, const EditorAudioSourceSettings& source,
                          std::string* error = nullptr);
    bool readVideoPlayer(hbn::PersistentId id, EditorVideoPlayerSettings& player) const;
    bool applyVideoPlayer(hbn::PersistentId id, const EditorVideoPlayerSettings& player,
                          std::string* error = nullptr);
    bool readTimelinePlayer(hbn::PersistentId id, EditorTimelinePlayerSettings& player) const;
    bool applyTimelinePlayer(hbn::PersistentId id, const EditorTimelinePlayerSettings& player,
                             std::string* error = nullptr);
    bool readDecal(hbn::PersistentId id, EditorDecalSettings& decal) const;
    bool applyDecal(hbn::PersistentId id, const EditorDecalSettings& decal,
                    std::string* error = nullptr);
    bool readReflectionProbe(hbn::PersistentId id, EditorReflectionProbeSettings& probe) const;
    bool applyReflectionProbe(hbn::PersistentId id, const EditorReflectionProbeSettings& probe,
                              std::string* error = nullptr);
    bool readLocalFog(hbn::PersistentId id, EditorLocalFogSettings& fog) const;
    bool applyLocalFog(hbn::PersistentId id, const EditorLocalFogSettings& fog,
                       std::string* error = nullptr);
    bool readRigidBody(hbn::PersistentId id, EditorRigidBodySettings& body) const;
    bool applyRigidBody(hbn::PersistentId id, const EditorRigidBodySettings& body,
                        std::string* error = nullptr);
    bool readCollider(hbn::PersistentId id, EditorColliderSettings& collider) const;
    bool applyCollider(hbn::PersistentId id, const EditorColliderSettings& collider,
                       std::string* error = nullptr);
    bool readCompoundCollider(hbn::PersistentId id, EditorCompoundColliderSettings& collider) const;
    bool applyCompoundCollider(hbn::PersistentId id, const EditorCompoundColliderSettings& collider,
                               std::string* error = nullptr);
    bool readCharacterController(hbn::PersistentId id,
                                 EditorCharacterControllerSettings& controller) const;
    bool applyCharacterController(hbn::PersistentId id,
                                  const EditorCharacterControllerSettings& controller,
                                  std::string* error = nullptr);
    bool readJoint(hbn::PersistentId id, EditorJointSettings& joint) const;
    bool applyJoint(hbn::PersistentId id, const EditorJointSettings& joint,
                    std::string* error = nullptr);
    bool readRigidBody2D(hbn::PersistentId id, EditorRigidBody2DSettings& body) const;
    bool applyRigidBody2D(hbn::PersistentId id, const EditorRigidBody2DSettings& body,
                          std::string* error = nullptr);
    bool readCollider2D(hbn::PersistentId id, EditorCollider2DSettings& collider) const;
    bool applyCollider2D(hbn::PersistentId id, const EditorCollider2DSettings& collider,
                         std::string* error = nullptr);
    bool readJoint2D(hbn::PersistentId id, EditorJoint2DSettings& joint) const;
    bool applyJoint2D(hbn::PersistentId id, const EditorJoint2DSettings& joint,
                      std::string* error = nullptr);
    bool readWheeledVehicle(hbn::PersistentId id, EditorWheeledVehicleSettings& vehicle) const;
    bool applyWheeledVehicle(hbn::PersistentId id, const EditorWheeledVehicleSettings& vehicle,
                             std::string* error = nullptr);
    bool readWheeledVehicle2D(hbn::PersistentId id, EditorWheeledVehicle2DSettings& vehicle) const;
    bool applyWheeledVehicle2D(hbn::PersistentId id, const EditorWheeledVehicle2DSettings& vehicle,
                               std::string* error = nullptr);
    bool readRagdoll(hbn::PersistentId id, EditorRagdollSettings& ragdoll) const;
    bool applyRagdoll(hbn::PersistentId id, const EditorRagdollSettings& ragdoll,
                      std::string* error = nullptr);
    bool generateRagdollFromHierarchy(hbn::PersistentId id, std::string* error = nullptr);
    bool readAnimation(hbn::PersistentId id, EditorAnimationSettings& animation) const;
    bool applyAnimation(hbn::PersistentId id, const EditorAnimationSettings& animation,
                        std::string* error = nullptr);
    bool readAnimationBlendTree(hbn::PersistentId id,
                                EditorAnimationBlendTreeSettings& blendTree) const;
    bool applyAnimationBlendTree(hbn::PersistentId id,
                                 const EditorAnimationBlendTreeSettings& blendTree,
                                 std::string* error = nullptr);
    bool readAnimationLOD(hbn::PersistentId id, EditorAnimationLODSettings& lod) const;
    bool applyAnimationLOD(hbn::PersistentId id, const EditorAnimationLODSettings& lod,
                           std::string* error = nullptr);
    bool readAnimationIK(hbn::PersistentId id, EditorAnimationIKSettings& ik) const;
    bool applyAnimationIK(hbn::PersistentId id, const EditorAnimationIKSettings& ik,
                          std::string* error = nullptr);
    bool readMorph(hbn::PersistentId id, EditorMorphSettings& morph) const;
    bool applyMorph(hbn::PersistentId id, const EditorMorphSettings& morph,
                    std::string* error = nullptr);
    bool readVfxEmitter(hbn::PersistentId id, EditorVfxEmitterSettings& emitter) const;
    bool applyVfxEmitter(hbn::PersistentId id, const EditorVfxEmitterSettings& emitter,
                         std::string* error = nullptr);
    bool readAudioListener(hbn::PersistentId id, EditorAudioListenerSettings& listener) const;
    bool applyAudioListener(hbn::PersistentId id, const EditorAudioListenerSettings& listener,
                            std::string* error = nullptr);
    bool readAudioReverb(hbn::PersistentId id, EditorAudioReverbSettings& reverb) const;
    bool applyAudioReverb(hbn::PersistentId id, const EditorAudioReverbSettings& reverb,
                          std::string* error = nullptr);

  private:
    hbn::World* world_ = nullptr;
};

} // namespace hbn::editor
