#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include <entt/entity/entity.hpp>

#include <hbn/asset/asset.hpp>
#include <hbn/core/audio.hpp>
#include <hbn/core/ids.hpp>
#include <hbn/core/math.hpp>
#include <hbn/scene/ai_components.hpp>
#include <hbn/world/components.hpp>
#include <hbn/world/skin.hpp>

namespace hbn {

struct Name {
    std::string value;
};

struct Layer {
    std::uint32_t value = 0;
};

struct Disabled {
    std::uint32_t flags = 0;

    bool disabled() const noexcept { return flags != 0; }
};

struct PrefabSource {
    asset::AssetGuid guid{};
    PersistentId sourceId{};
    bool root = false;
};

struct Children {
    std::vector<entt::entity> value;
};

enum class CameraProjection : std::uint8_t { Perspective, Orthographic };

struct Camera {
    CameraProjection projection = CameraProjection::Perspective;
    float yfov = 1.0471975512f;
    float aspect = 1.7777778f;
    float nearClip = 0.1f;
    float farClip = 1000.0f;
    float xmag = 1.0f;
    float ymag = 1.0f;
    Vec4 clearColor{0.0f, 0.0f, 0.0f, 1.0f};
    std::uint32_t cullingMask = 0xffffffffU;
    std::int32_t priority = 0;
};

enum class LightType : std::uint8_t { Directional, Point, Spot, Area };
enum class LightCookieMode : std::uint8_t { None, Clamp, Repeat };
enum class LightCookieType : std::uint8_t { None, Spot2D, PointOctahedral };
enum class LightAreaShape : std::uint8_t { Rectangle, Tube, Disc };
enum class ShadowUpdateMode : std::uint8_t { EveryFrame, OnEnable, OnDemand };

struct LightShadow {
    float dimmer = 1.0f;
    float fadeDistance = 10000.0f;
    float nearPlane = 0.1f;
    std::uint32_t resolution = 0;
    Vec3 tint{};
    bool penumbraTint = false;
    ShadowUpdateMode updateMode = ShadowUpdateMode::EveryFrame;
    bool contactShadows = true;
    float softness = 0.5f;
    std::uint32_t blockerSamples = 16;
    std::uint32_t filterSamples = 24;
};

struct Light {
    LightType type = LightType::Point;
    Vec3 color{1.0f, 1.0f, 1.0f};
    float intensity = 1.0f;
    float range = 10.0f;
    float innerConeAngle = 0.0f;
    float outerConeAngle = 0.78539816339f;
    LightAreaShape areaShape = LightAreaShape::Rectangle;
    float areaWidth = 1.0f;
    float areaHeight = 1.0f;
    float areaShadowCone = 120.0f;
    bool castShadows = false;
    bool shadowConfigured = false;
    std::uint16_t lightLayerMask = 0xffffU;
    LightCookieMode cookieMode = LightCookieMode::None;
    LightCookieType cookieType = LightCookieType::None;
    Vec2 cookieScale{1.0f, 1.0f};
    Vec2 cookieOffset{};
    asset::AssetGuid cookie{};
    asset::AssetGuid ies{};
    bool hasIes = false;
    float iesCut = 0.0f;
    LightShadow shadow{};
};

struct MeshRenderer {
    asset::AssetGuid mesh{};
    std::vector<asset::AssetGuid> materials;
    std::vector<std::int32_t> submeshMaterials;
    bool castShadows = true;
    bool receiveShadows = true;
    std::int32_t sortingLayer = 0;
    std::int32_t sortingOrder = 0;
    std::int32_t rendererPriority = 0;
    std::uint16_t lightLayerMask = 0xffffU;
    std::uint8_t decalLayerMask = 0x7fU;
    asset::AssetGuid lightmapAtlas{};
    Vec4 lightmapSt{};
    Vec2 lightmapSize{};
};

struct MaterialPropertyValue {
    std::string name;
    std::array<float, 4> value{};
    std::uint8_t components = 4;
};

struct MaterialPropertyBlock {
    std::vector<MaterialPropertyValue> properties;
};

enum class SpriteDrawMode : std::uint8_t { Simple, Sliced, Tiled };
enum class SpriteTileMode : std::uint8_t { Continuous, Adaptive };
enum class SpriteSortPoint : std::uint8_t { Center, Pivot };
enum class SpriteMaskInteraction : std::uint8_t { None, VisibleInside, VisibleOutside };

struct SpriteRenderer {
    asset::AssetGuid sprite{};
    Vec4 color{1.0f, 1.0f, 1.0f, 1.0f};
    bool flipX = false;
    bool flipY = false;
    bool alphaClip = false;
    float alphaCutoff = 0.5f;
    std::int32_t sortingLayer = 0;
    std::int32_t sortingOrder = 0;
    std::int32_t rendererPriority = 0;
    std::uint16_t lightLayerMask = 0xffffU;
    bool castShadows = false;
    bool receiveShadows = false;
    Vec2 size{};
    SpriteDrawMode drawMode = SpriteDrawMode::Simple;
    SpriteTileMode tileMode = SpriteTileMode::Continuous;
    SpriteSortPoint sortPoint = SpriteSortPoint::Center;
    SpriteMaskInteraction maskInteraction = SpriteMaskInteraction::None;
    bool lit = true;
    float normalMapStrength = 1.0f;
};

// A mask source is not displayed. Its sprite alpha writes the sprite-pass stencil;
// sprites with SpriteRenderer::maskInteraction are tested against the accumulated
// depth (0..4 masks) within the mask's sorting range.
struct SpriteMask {
    asset::AssetGuid sprite{};
    float alphaCutoff = 0.5f;
    std::int32_t frontRange = 0;
    std::int32_t backRange = 0;
    bool enabled = true;
};

inline constexpr std::size_t kMaxPlanarLightStyles = 4;
inline constexpr std::size_t kMaxPlanarTargetSortingLayers = 16;
inline constexpr std::size_t kMaxPlanarShapePoints = 256;

enum class PlanarLightShape : std::uint8_t { Freeform = 1, Sprite = 2, Point = 3, Global = 4 };

enum class PlanarLightBlendMode : std::uint8_t { Additive, Multiply, Subtractive };

enum class PlanarLightMaskChannel : std::uint8_t {
    None,
    R,
    G,
    B,
    A,
    OneMinusR,
    OneMinusG,
    OneMinusB,
    OneMinusA,
};

enum class PlanarLightOverlapOperation : std::uint8_t { Additive, AlphaBlend };

struct PlanarLightStyle {
    bool enabled = true;
    PlanarLightBlendMode blendMode = PlanarLightBlendMode::Additive;
    PlanarLightMaskChannel maskChannel = PlanarLightMaskChannel::None;
};

struct PlanarLight {
    PlanarLightShape shape = PlanarLightShape::Point;
    Vec4 color{1.0f, 1.0f, 1.0f, 1.0f};
    float intensity = 1.0f;
    float falloffIntensity = 0.5f;
    float falloffDistance = 0.5f;
    float pointInnerRadius = 0.0f;
    float pointOuterRadius = 1.0f;
    float pointInnerAngle = 0.0f;
    float pointOuterAngle = 360.0f;
    std::vector<Vec2> shapePath;
    asset::AssetGuid cookie{};
    std::int32_t blendStyle = 0;
    std::int32_t lightOrder = 0;
    PlanarLightOverlapOperation overlapOperation = PlanarLightOverlapOperation::Additive;
    bool useNormalMap = false;
    float normalMapDistance = 3.0f;
    bool shadowsEnabled = true;
    float shadowIntensity = 0.75f;
    float shadowSoftness = 0.3f;
    float shadowSoftnessFalloff = 0.5f;
    bool volumetricEnabled = false;
    float volumeIntensity = 1.0f;
    bool volumetricShadows = false;
    float shadowVolumeIntensity = 0.75f;
    std::array<std::int32_t, kMaxPlanarTargetSortingLayers> targetSortingLayers{};
    std::uint8_t targetSortingLayerCount = 0;
    std::uint16_t lightLayerMask = 0xffffU;
    bool enabled = true;
};

struct PlanarShadowCaster {
    asset::AssetGuid sprite{};
    std::vector<Vec2> shapePath;
    float alphaCutoff = 0.1f;
    bool castsShadows = true;
    bool selfShadows = false;
    std::array<std::int32_t, kMaxPlanarTargetSortingLayers> targetSortingLayers{};
    std::uint8_t targetSortingLayerCount = 0;
    std::uint16_t lightLayerMask = 0xffffU;
    bool enabled = true;
};

struct PlanarLightSettings {
    std::array<PlanarLightStyle, kMaxPlanarLightStyles> styles{{
        PlanarLightStyle{true, PlanarLightBlendMode::Additive, PlanarLightMaskChannel::None},
        PlanarLightStyle{true, PlanarLightBlendMode::Multiply, PlanarLightMaskChannel::None},
        PlanarLightStyle{true, PlanarLightBlendMode::Subtractive, PlanarLightMaskChannel::None},
        PlanarLightStyle{true, PlanarLightBlendMode::Additive, PlanarLightMaskChannel::None},
    }};
};

struct Decal {
    asset::AssetGuid albedo{};
    asset::AssetGuid normal{};
    asset::AssetGuid mask{};
    Vec3 position{};
    Vec3 rotation{};
    Vec3 size{1.0f, 1.0f, 1.0f};
    Vec4 baseColor{1.0f, 1.0f, 1.0f, 1.0f};
    float opacity = 1.0f;
    float angleFade = 0.0f;
    float normalBlend = 0.0f;
    float metallic = 0.0f;
    float ambientOcclusion = 1.0f;
    float roughness = 0.5f;
    std::uint32_t layerMask = 0x7fU;
    std::uint32_t channelMask = 0x1fU;
    bool enabled = true;
};

struct ReflectionProbe {
    asset::AssetGuid image{};
    Vec3 position{};
    Vec3 rotation{};
    Vec3 boxExtents{1.0f, 1.0f, 1.0f};
    float blendDistance = 0.1f;
    float intensity = 1.0f;
    bool enabled = true;
};

enum class LocalFogShape : std::uint8_t { Box, Sphere };
enum class LocalFogFalloff : std::uint8_t { Linear, Exponential };
enum class LocalFogMaskPlane : std::uint8_t { XY, XZ, YZ };

struct LocalFogVolume {
    bool enabled = true;
    LocalFogShape shape = LocalFogShape::Box;
    Vec3 center{};
    Vec3 rotation{};
    Vec3 size{1.0f, 1.0f, 1.0f};
    Vec3 albedo{1.0f, 1.0f, 1.0f};
    float meanFreePath = 10.0f;
    float anisotropy = 0.0f;
    Vec3 positiveFade{0.1f, 0.1f, 0.1f};
    Vec3 negativeFade{0.1f, 0.1f, 0.1f};
    bool invertFade = false;
    LocalFogFalloff falloff = LocalFogFalloff::Linear;
    float distanceFadeStart = 10000.0f;
    float distanceFadeEnd = 10000.0f;
    asset::AssetGuid mask{};
    Vec3 maskTiling{1.0f, 1.0f, 1.0f};
    Vec3 maskScroll{};
    LocalFogMaskPlane maskPlane = LocalFogMaskPlane::XZ;
    float maskIntensity = 1.0f;
    bool maskInvert = false;
};

enum class AudioRolloffMode : std::uint8_t { Logarithmic, Linear };

struct AudioSource {
    asset::AssetGuid clip{};
    AudioBus bus = AudioBus::Sfx;
    std::int32_t priority = 0;
    float volume = 1.0f;
    float pitch = 1.0f;
    bool loop = false;
    bool playOnAwake = true;
    bool spatial = true;
    float minDistance = 1.0f;
    float maxDistance = 500.0f;
    AudioRolloffMode rolloff = AudioRolloffMode::Logarithmic;
    bool occlusionEnabled = false;
    float occlusionGain = 0.4f;
    float occlusionLowPassGain = 1.0f;
    float occlusionLowPassGainHighFrequency = 0.25f;
};

struct AudioListener {
    bool enabled = true;
};

struct AudioReverbZone {
    Vec3 halfExtents{1.0f, 1.0f, 1.0f};
    AudioReverbPreset preset = AudioReverbPreset::Generic;
    std::int32_t priority = 0;
    float transitionSeconds = 0.5f;
    bool enabled = true;
};

enum class MotionType : std::uint8_t { Static, Kinematic, Dynamic };
enum class RigidBodyInterpolation : std::uint8_t { None, Interpolate, Extrapolate };

struct RigidBody {
    MotionType motionType = MotionType::Dynamic;
    float mass = 1.0f;
    float drag = 0.0f;
    float angularDrag = 0.05f;
    bool useGravity = true;
    std::uint32_t constraints = 0;
    RigidBodyInterpolation interpolation = RigidBodyInterpolation::None;
};

struct RigidBodyImpulse {
    Vec3 value{};
    Vec3 worldPoint{};
    bool atWorldPoint = false;
    bool applied = false;
};
enum class ColliderShape : std::uint8_t { Box, Sphere, Capsule, Mesh, ConvexHull };

struct Collider {
    ColliderShape shape = ColliderShape::Box;
    Vec3 size{1.0f, 1.0f, 1.0f};
    Vec3 center{};
    bool trigger = false;
    float friction = 0.6f;
    float restitution = 0.0f;
    std::uint32_t layer = 0;
    std::uint32_t mask = 0xffffffffU;
};

struct MeshCollisionSettings {
    bool doubleSided = false;
    bool convex = false;
    bool walkable = false;

    friend bool operator==(const MeshCollisionSettings&, const MeshCollisionSettings&) = default;
};

enum class CompoundPartShape : std::uint8_t { Box, Sphere, Capsule, ConvexHull };

inline constexpr std::size_t kMaxCompoundParts = 64;
inline constexpr std::size_t kMaxCompoundPartVertices = 256;

struct CompoundPart {
    CompoundPartShape shape = CompoundPartShape::Box;
    Vec3 center{};
    Quat rotation = Quat::identity();
    Vec3 size{1.0f, 1.0f, 1.0f};
    std::vector<Vec3> vertices;

    friend bool operator==(const CompoundPart&, const CompoundPart&) = default;
};

struct CompoundCollider {
    std::vector<CompoundPart> parts;
    std::uint64_t revision = 0;
    bool trigger = false;
    float friction = 0.6f;
    float restitution = 0.0f;
    std::uint32_t layer = 0;
    std::uint32_t mask = 0xffffffffU;

    friend bool operator==(const CompoundCollider&, const CompoundCollider&) = default;
};

struct MeshCollision {
    asset::AssetGuid mesh{};
    std::uint64_t revision = 0;
    MeshCollisionSettings settings{};
    std::vector<Vec3> vertices;
    std::vector<std::uint32_t> indices;
};

// Static Jolt height-field collider. Heights are row-major normalized samples
// in [0, 1]; Jolt maps sample (x, z) to offset + scale * (x, height, z), so
// scale.x/scale.z are the sample spacing and scale.y is the terrain height.
// Increment revision after changing heights so the physics sync rebuilds it.
struct HeightFieldCollider {
    std::uint32_t sampleCount = 0;
    Vec3 offset{};
    Vec3 scale{1.0f, 1.0f, 1.0f};
    std::vector<float> heights;
    bool trigger = false;
    float friction = 0.6f;
    float restitution = 0.0f;
    std::uint32_t layer = 0;
    std::uint32_t mask = 0xffffffffU;
    std::uint64_t revision = 0;
};

struct CharacterController {
    float radius = 0.4f;
    float height = 1.8f;
    float mass = 70.0f;
    float maxStrength = 100.0f;
    float maxSlopeAngle = 50.0f;
    Vec3 velocity{};
    Vec3 rootMotionTranslation{};
    Quat rootMotionRotation{};
    bool hasRootMotion = false;
    std::uint32_t mask = 0xffffffffU;
    bool useGravity = true;
};

enum class JointKind : std::uint8_t { Fixed, Hinge, Distance };

struct Joint {
    PersistentId connected{};
    JointKind kind = JointKind::Fixed;
    Vec3 anchorA{};
    Vec3 anchorB{};
    Vec3 axis{0.0f, 1.0f, 0.0f};
    float minDistance = -1.0f;
    float maxDistance = -1.0f;
    float minAngle = -3.14159265f;
    float maxAngle = 3.14159265f;
};

struct RigidBody2D {
    MotionType motionType = MotionType::Dynamic;
    float mass = 1.0f;
    float gravityScale = 1.0f;
    float linearDamping = 0.0f;
    float angularDamping = 0.05f;
    bool fixedRotation = false;
    bool enabled = true;
    // Box2D bullet flag; applies continuous collision for fast dynamic bodies.
    bool continuous = false;
};

enum class Collider2DShape : std::uint8_t { Box, Circle, Capsule, Polygon, Edge, Sprite };

struct Collider2D {
    Collider2DShape shape = Collider2DShape::Box;
    Vec2 size{1.0f, 1.0f};
    float radius = 0.5f;
    Vec2 offset{};
    std::vector<Vec2> points;
    bool trigger = false;
    bool enabled = true;
    float friction = 0.6f;
    float restitution = 0.0f;
    std::uint32_t layer = 0;
    std::uint32_t mask = 0xffffffffU;
    bool oneWay = false;
};

enum class Joint2DKind : std::uint8_t { Distance, Revolute, Prismatic, Weld, Wheel };

struct Joint2D {
    PersistentId connected{};
    Joint2DKind kind = Joint2DKind::Distance;
    Vec2 anchorA{};
    Vec2 anchorB{};
    Vec2 axis{1.0f, 0.0f};
    float length = 1.0f;
    bool enableLimit = false;
    float minLimit = -1.0f;
    float maxLimit = 1.0f;
    bool enableMotor = false;
    float motorSpeed = 0.0f;
    float maxMotorForce = 1000.0f;
    float frequency = 0.0f;
    float damping = 0.0f;
    bool collideConnected = false;
    bool enabled = true;
};

struct WheeledVehicle2DWheel {
    PersistentId wheel{};
    Vec2 anchorA{};
    Vec2 anchorB{};
    Vec2 axis{0.0f, 1.0f};
    float frequency = 4.0f;
    float damping = 0.7f;
    bool enableLimit = false;
    float minLimit = -1.0f;
    float maxLimit = 1.0f;
    bool enableMotor = true;
    float maxMotorTorque = 1000.0f;
    bool drive = true;
};

struct WheeledVehicle2D {
    std::vector<WheeledVehicle2DWheel> wheels;
    float motorSpeed = 0.0f;
    bool enabled = true;
};

struct WheeledVehicleWheel {
    Vec3 position{};
    float radius = 0.3f;
    float width = 0.1f;
    float suspensionMinLength = 0.15f;
    float suspensionMaxLength = 0.5f;
    bool steerable = false;
    float maxSteerAngle = 35.0f;
    float brakeTorque = 1500.0f;
    float handbrakeTorque = 4000.0f;
    float suspensionFrequency = 1.5f;
    float suspensionDamping = 0.5f;
    float tireFriction = 1.0f;
};

struct WheeledVehicleTorquePoint {
    float rpm = 0.0f;
    float torqueRatio = 1.0f;
};

struct WheeledVehicle {
    PersistentId chassis{};
    std::vector<WheeledVehicleWheel> wheels;
    Vec3 up{0.0f, 1.0f, 0.0f};
    Vec3 forward{0.0f, 0.0f, 1.0f};
    float maxPitchRollAngle = 0.7f;
    float maxEngineTorque = 500.0f;
    float engineIdleRPM = 1000.0f;
    float engineMaxRPM = 6000.0f;
    std::vector<WheeledVehicleTorquePoint> engineTorqueCurve;
    float differentialTorqueSplit = 0.5f;
    float antiRollBarStiffness = 0.0f;
};

struct RagdollBone {
    PersistentId entity{};
    PersistentId parent{};
    Vec3 anchor{};
    float radius = 0.08f;
    float halfHeight = 0.2f;
    float mass = 5.0f;
};

struct Ragdoll {
    std::vector<RagdollBone> bones;
    std::uint32_t layer = 0;
    std::uint32_t mask = 0xffffffffU;
    bool useGravity = true;
    bool active = true;
};

enum class ScriptLanguage : std::uint8_t { CSharp, Lua, Native };
enum class ScriptPropertyType : std::uint8_t { Bool, Int, Float, String, Vec2, Vec3, Vec4, Guid };

struct ScriptProperty {
    std::string name;
    ScriptPropertyType type = ScriptPropertyType::Bool;
    bool boolValue = false;
    std::int64_t intValue = 0;
    float floatValue = 0.0f;
    std::string stringValue;
    Vec2 vec2Value{};
    Vec3 vec3Value{};
    Vec4 vec4Value{};
    asset::AssetGuid guidValue{};
};

struct Script {
    ScriptLanguage language = ScriptLanguage::CSharp;
    asset::AssetGuid script{};
    std::string className;
    std::string moduleName;
    bool enabled = true;
    std::vector<ScriptProperty> properties;
};

enum class AnimationFadeMode : std::uint8_t {
    FixedSpeed,
    FixedDuration,
    FromStart,
    NormalizedSpeed,
    NormalizedDuration,
    NormalizedFromStart,
};

using AnimationFadeCurve = float (*)(float);

enum class AnimationSequenceMode : std::uint8_t {
    Single,
    Once,
    Loop,
};

struct AnimationLayer {
    std::int32_t clipIndex = 0;
    float time = 0.0f;
    float speed = 1.0f;
    float weight = 1.0f;
    float targetWeight = 1.0f;
    float fadeSpeed = 0.0f;
    bool additive = false;
    std::vector<float> boneMask;
};

enum class AnimationStateTrigger : std::uint8_t { End, Marker };

struct AnimationStateTransition {
    std::int32_t from = 0;
    std::int32_t to = 0;
    AnimationStateTrigger trigger = AnimationStateTrigger::End;
    std::uint64_t marker = 0;
    float fadeDuration = 0.0f;
    AnimationFadeMode fadeMode = AnimationFadeMode::FixedSpeed;
    AnimationFadeCurve fadeCurve = nullptr;
};

struct AnimationStateMachine {
    std::vector<AnimationStateTransition> transitions;
    std::int32_t state = 0;
    bool enabled = true;
};

struct AnimationPlayer {
    std::vector<asset::AssetGuid> clips;
    std::vector<AnimationLayer> layers;
    std::int32_t clipIndex = 0;
    float speed = 1.0f;
    float time = 0.0f;
    float fadeDuration = 0.0f;
    AnimationFadeMode fadeMode = AnimationFadeMode::FixedSpeed;
    AnimationFadeCurve fadeCurve = nullptr;
    AnimationSequenceMode sequenceMode = AnimationSequenceMode::Single;
    bool playing = true;
    bool applyRootMotion = false;
};

enum class AnimationBlendMode : std::uint8_t {
    Linear1D,
    Directional2D,
    Cartesian2D,
};

struct AnimationLOD {
    bool enabled = true;
    float fullRateDistance = 20.0f;
    float halfRateDistance = 40.0f;
    float lowRateDistance = 80.0f;
    float cullDistance = 120.0f;
    std::uint8_t maxUpdateStride = 4;
};

struct AnimationBlendSample {
    std::int32_t clipIndex = 0;
    float x = 0.0f;
    float y = 0.0f;
};

struct AnimationBlendTree {
    bool enabled = false;
    AnimationBlendMode mode = AnimationBlendMode::Linear1D;
    float parameterX = 0.0f;
    float parameterY = 0.0f;
    bool synchronizePhase = true;
    std::vector<AnimationBlendSample> samples;
};

enum class AnimationParameterType : std::uint8_t { Bool, Float, Trigger };

struct AnimationParameter {
    std::string name;
    AnimationParameterType type = AnimationParameterType::Float;
    float defaultValue = 0.0f;
    bool defaultBool = false;
};

struct AnimationGraphState {
    std::string name;
    std::int32_t clipIndex = -1;
    bool useBlendTree = false;
    AnimationBlendMode blendMode = AnimationBlendMode::Linear1D;
    std::int32_t blendParameterX = -1;
    std::int32_t blendParameterY = -1;
    bool synchronizePhase = true;
    std::vector<AnimationBlendSample> samples;
    float speed = 1.0f;
    bool loop = true;
};

enum class AnimationConditionOp : std::uint8_t {
    Greater,
    Less,
    Equals,
    NotEquals,
    True,
    False,
    Trigger,
};

struct AnimationTransitionCondition {
    std::int32_t parameter = -1;
    AnimationConditionOp op = AnimationConditionOp::Greater;
    float threshold = 0.0f;
};

struct AnimationGraphTransition {
    std::int32_t fromState = -1;
    std::int32_t toState = 0;
    AnimationStateTrigger trigger = AnimationStateTrigger::End;
    std::uint64_t marker = 0;
    bool hasExitTime = false;
    float exitTime = 1.0f;
    bool synchronizePhase = false;
    float fadeDuration = 0.0f;
    AnimationFadeMode fadeMode = AnimationFadeMode::FixedDuration;
    std::vector<AnimationTransitionCondition> conditions;
};

struct AnimationGraphLayer {
    std::string name;
    bool additive = false;
    float weight = 1.0f;
    float targetWeight = 1.0f;
    float fadeSpeed = 0.0f;
    std::vector<float> boneMask;

    std::vector<AnimationGraphState> states;
    std::vector<AnimationGraphTransition> transitions;
    std::int32_t defaultState = 0;

    std::int32_t currentState = 0;
    float time = 0.0f;
};

struct AnimationGraph {
    bool enabled = false;
    std::vector<AnimationParameter> parameters;
    std::vector<AnimationGraphLayer> layers;

    std::vector<float> parameterValues;
    std::vector<std::uint8_t> parameterFlags;
};

struct AnimatorController {
    asset::AssetGuid controller{};
    bool enabled = true;
};

enum class AnimationIKSpace : std::uint8_t { World, Entity };

enum class AnimationBoneRole : std::uint8_t {
    Hips,
    Spine,
    Chest,
    Neck,
    Head,
    LeftUpperArm,
    LeftLowerArm,
    LeftHand,
    RightUpperArm,
    RightLowerArm,
    RightHand,
    LeftUpperLeg,
    LeftLowerLeg,
    LeftFoot,
    RightUpperLeg,
    RightLowerLeg,
    RightFoot,
    LeftEye,
    RightEye,
};

struct AnimationIKTarget {
    AnimationIKSpace space = AnimationIKSpace::Entity;
    PersistentId entity{};
    Vec3 position{};
    Quat rotation{};
    float positionWeight = 1.0f;
    float rotationWeight = 0.0f;
};

struct AnimationBoneBinding {
    AnimationBoneRole role = AnimationBoneRole::Hips;
    std::string bone;
};

struct AnimationRig {
    std::vector<AnimationBoneBinding> bones;
};

struct AnimationFootIK {
    bool enabled = true;
    AnimationIKTarget left{};
    AnimationIKTarget right{};
    bool useGroundQuery = true;
    std::uint32_t groundLayerMask = 0xffffffffU;
    float maxStepHeight = 0.5f;
    float footOffset = 0.05f;
    float hipOffset = 0.0f;
    float weight = 1.0f;
};

struct AnimationHandIK {
    bool enabled = true;
    AnimationIKTarget left{};
    AnimationIKTarget right{};
    float weight = 1.0f;
};

struct AnimationLookAtIK {
    bool enabled = true;
    AnimationIKTarget target{};
    float bodyWeight = 0.0f;
    float headWeight = 1.0f;
    float eyesWeight = 0.0f;
    float clampWeight = 0.5f;
    float maxYawDegrees = 90.0f;
    float maxPitchDegrees = 60.0f;
};

struct SpringBoneJointSettings {
    float stiffness = 0.5f;
    float drag = 0.2f;
    float gravityPower = 1.0f;
    Vec3 gravityDir{0.0f, -1.0f, 0.0f};
    float radius = 0.02f;
    float maxAngleDegrees = 45.0f;
};

struct SpringBoneCollider {
    PersistentId entity{};
    Vec3 offset{};
    float radius = 0.05f;
    float height = 0.0f;
};

struct SpringBone {
    bool enabled = true;
    std::vector<PersistentId> joints;
    std::vector<SpringBoneJointSettings> settings;
    std::vector<SpringBoneCollider> colliders;
    std::uint8_t updateStride = 1;
};

struct SoftBody {
    asset::AssetGuid cloth{};
    bool enabled = true;
    float gravityFactor = 1.0f;
    float pressure = 0.0f;
    float friction = 0.2f;
    float restitution = 0.0f;
    std::uint32_t iterations = 5;
    float vertexRadius = 0.01f;
    bool doubleSided = true;
    std::uint32_t layer = 0;
    std::uint32_t mask = 0xffffffffU;
    bool selfCollision = false;
};

enum class DestructionKind : std::uint8_t {
    Fracture,
    Character,
};

struct Destructible {
    DestructionKind kind = DestructionKind::Fracture;
    asset::AssetGuid fracture{};
    float health = 100.0f;
    float impactThreshold = 10.0f;
    float debrisLifetime = 5.0f;
    std::uint32_t maxChunks = 32;
    std::vector<PersistentId> detachableParts;
    bool enabled = true;
};

struct DestructibleState {
    float health = 100.0f;
    bool destroyed = false;
    std::uint32_t chunkCount = 0;
    std::uint64_t revision = 0;
};

struct MorphWeights {
    std::vector<float> weights;
    std::vector<std::string> targetNames;
};

} // namespace hbn
