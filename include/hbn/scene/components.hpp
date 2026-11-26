#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include <entt/entity/entity.hpp>

#include <hbn/asset/asset.hpp>
#include <hbn/core/ids.hpp>
#include <hbn/core/math.hpp>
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
    float volume = 1.0f;
    float pitch = 1.0f;
    bool loop = false;
    bool playOnAwake = true;
    bool spatial = true;
    float minDistance = 1.0f;
    float maxDistance = 500.0f;
    AudioRolloffMode rolloff = AudioRolloffMode::Logarithmic;
};

struct AudioListener {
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

enum class ColliderShape : std::uint8_t { Box, Sphere, Capsule, Mesh };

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

struct MorphWeights {
    std::vector<float> weights;
    std::vector<std::string> targetNames;
};

} // namespace hbn
