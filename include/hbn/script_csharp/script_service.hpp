#pragma once

#include <hbn/core/ids.hpp>
#include <hbn/core/math.hpp>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace hbn {
class World;
namespace asset {
struct AssetGuid;
}
} // namespace hbn

namespace hbn::script {

class PropertyBag;

struct ScriptServiceConfig {
    std::string runtimeConfigPath;
    std::string bootstrapAssemblyPath;
};

struct ScriptInputState {
    bool available = false;
    float moveX = 0.0F;
    float moveY = 0.0F;
    bool jumpPressed = false;
    bool jumpHeld = false;
    bool jumpReleased = false;
    bool firePressed = false;
    bool fireHeld = false;
    bool fireReleased = false;
    std::uint64_t frame = 0;
};

enum class ScriptInputQueryOperation : std::uint32_t {
    Action = 0,
    Mouse,
    MouseButton,
    Key,
    GamepadAxis,
    GamepadButton,
    UiCapture,
};

struct ScriptInputQueryResult {
    bool available = false;
    bool pressed = false;
    bool held = false;
    bool released = false;
    float value = 0.0F;
    Vec2 axis{};
    Vec2 position{};
    Vec2 delta{};
    float wheel = 0.0F;
    bool uiCapturesPointer = false;
    bool uiCapturesKeyboard = false;
    bool uiCapturesText = false;
    bool focused = false;
    bool pointerOverUi = false;
};

using ScriptInputQueryCallback =
    std::function<bool(ScriptInputQueryOperation operation, std::string_view name,
                       std::uint32_t index, ScriptInputQueryResult& result)>;

enum class ScriptSceneOperation : std::uint32_t { Load = 0, Reload, Unload };

struct ScriptSceneStatus {
    bool loaded = false;
    bool loading = false;
    std::string currentPath;
    std::string lastError;
};

using ScriptSceneRequestCallback =
    std::function<bool(ScriptSceneOperation operation, std::string_view path, std::string* error)>;
using ScriptSceneStatusCallback = std::function<ScriptSceneStatus()>;

enum class ScriptAnimatorParameterOperation : std::uint32_t {
    SetFloat = 0,
    SetBool,
    SetTrigger,
    ResetTrigger,
    GetFloat,
    GetBool,
};

/// value is the input for set operations and the output for get operations.
using ScriptAnimatorParameterCallback =
    std::function<bool(PersistentId entity, ScriptAnimatorParameterOperation operation,
                       std::string_view name, float value, float& result)>;

struct ScriptAnimatorLayerState {
    std::int32_t clipIndex = -1;
    float time = 0.0F;
    float speed = 1.0F;
    float weight = 1.0F;
    float targetWeight = 1.0F;
    bool additive = false;
};

using ScriptAnimatorLayerStateCallback =
    std::function<bool(PersistentId entity, int layer, ScriptAnimatorLayerState& state)>;
struct ScriptAnimatorState {
    std::int32_t clipIndex = -1;
    float time = 0.0F;
    float normalizedTime = 0.0F;
    float speed = 1.0F;
    bool playing = false;
    bool applyRootMotion = false;
    int layerCount = 0;
    int stateMachineState = 0;
    bool stateMachineEnabled = false;
    bool blendTreeEnabled = false;
    float blendTreeX = 0.0F;
    float blendTreeY = 0.0F;
    Vec3 rootMotionTranslation{};
    Quat rootMotionRotation{};
    bool rootMotionValid = false;
    int lastIKIssue = 0;
};

enum class ScriptAnimatorOperation : std::uint32_t {
    PlayIndex = 0,
    CrossFadeIndex = 1,
    Stop = 2,
    Pause = 3,
    Resume = 4,
    SetTime = 5,
    SetSpeed = 6,
    SetApplyRootMotion = 7,
    SetPlaying = 8,
    SetLayerWeight = 9,
    SetLayerTargetWeight = 10,
    SetLayerSpeed = 11,
    SetLayerClip = 12,
    SetLayerTime = 13,
    PlayAddress = 14,
    SetStateMachineState = 15,
    SetStateMachineEnabled = 16,
    SetBlendTreeParameterX = 17,
    SetBlendTreeParameterY = 18,
    SetBlendTreeEnabled = 19,
};

struct ScriptAnimatorClipGuid {
    std::uint8_t bytes[16] = {};
};

struct ScriptAnimationEvent {
    std::uint64_t entity = 0;
    std::uint8_t clip[16] = {};
    std::uint64_t nameHash = 0;
    float normalizedTime = 0.0F;
    float time = 0.0F;
    std::uint8_t kind = 0;
};

using ScriptAnimatorGetStateCallback =
    std::function<bool(PersistentId entity, ScriptAnimatorState& state)>;
using ScriptAnimatorOpCallback =
    std::function<bool(PersistentId entity, ScriptAnimatorOperation operation, float a, float b,
                       std::string_view text)>;
using ScriptAnimatorClipCountCallback = std::function<std::size_t(PersistentId entity)>;
using ScriptAnimatorGetClipCallback =
    std::function<bool(PersistentId entity, int index, ScriptAnimatorClipGuid& clip)>;
using ScriptAnimatorClipDurationCallback =
    std::function<bool(PersistentId entity, int index, float& seconds)>;

enum class ScriptAnimatorMorphOperation : std::uint32_t { Count = 0, Get = 1, Set = 2 };
using ScriptAnimatorMorphCallback =
    std::function<bool(PersistentId entity, ScriptAnimatorMorphOperation operation, int index,
                       float value, float& result)>;

struct ScriptAnimatorIK {
    std::uint32_t kind = 0;
    std::uint32_t side = 0;
    std::uint32_t space = 0;
    PersistentId target{};
    Vec3 position{};
    Quat rotation{};
    float positionWeight = 1.0F;
    float rotationWeight = 0.0F;
    float weight = 1.0F;
    bool enabled = true;
};
using ScriptAnimatorIKCallback =
    std::function<bool(PersistentId entity, const ScriptAnimatorIK& target)>;

struct ScriptAudioPlayExRequest {
    std::string_view clip;
    bool loop = false;
    bool spatial = false;
    float volume = 1.0F;
    Vec3 position{};
};
using ScriptAudioPlayExCallback = std::function<std::uint32_t(const ScriptAudioPlayExRequest&)>;
using ScriptAudioVoiceOpCallback =
    std::function<bool(std::uint32_t voice, std::uint32_t operation, float a, float b, float c)>;
using ScriptAudioBusGainCallback = std::function<bool(std::uint32_t bus, float gain)>;
using ScriptAudioListenerCallback = std::function<void(Vec3 position, Quat rotation)>;

enum class ScriptAssetOperation : std::uint32_t { Preload = 0, Resolve = 1, State = 2 };
using ScriptAssetOpCallback =
    std::function<bool(ScriptAssetOperation operation, std::string_view address,
                       hbn::asset::AssetGuid& guid, int& state)>;

enum class ScriptL10nOperation : std::uint32_t { Locale = 0, SetLocale = 1, Translate = 2 };
using ScriptL10nCallback =
    std::function<bool(ScriptL10nOperation operation, std::string_view input, std::string& output)>;
using ScriptSceneSaveCallback = std::function<bool(std::string_view path)>;

enum class ScriptDebugDrawShape : std::uint32_t { Line = 0, Sphere };

struct ScriptDebugDrawRequest {
    ScriptDebugDrawShape shape = ScriptDebugDrawShape::Line;
    Vec3 from{};
    Vec3 to{};
    Vec3 center{};
    float radius = 0.0F;
    Vec4 color{1.0F, 1.0F, 1.0F, 1.0F};
    bool depthTest = true;
    int segments = 16;
    float duration = 0.0F;
};

using ScriptDebugDrawCallback = std::function<bool(const ScriptDebugDrawRequest&)>;

enum class ScriptBlackboardType : std::uint8_t { Bool = 0, Int, Float, String, Vec3 };

struct ScriptBlackboardValue {
    ScriptBlackboardType type = ScriptBlackboardType::Bool;
    bool boolValue = false;
    std::int64_t intValue = 0;
    float floatValue = 0.0F;
    Vec3 vec3Value{};
    std::string stringValue;
};

struct ScriptNavCallbacks {
    std::function<bool(Vec3, float, Vec3&)> samplePosition;
    std::function<bool(PersistentId)> isPathPending;
    std::function<bool(PersistentId, Vec3)> warp;
};

struct ScriptBehaviorTreeCallbacks {
    std::function<bool(PersistentId, std::string_view, const ScriptBlackboardValue&)> setBlackboard;
    std::function<bool(PersistentId, std::string_view, ScriptBlackboardValue&)> getBlackboard;
    std::function<bool(PersistentId)> restart;
    std::function<bool(PersistentId)> halt;
    std::function<bool(PersistentId, bool)> setEnabled;
    std::function<bool(PersistentId, bool&)> getEnabled;
    std::function<int(PersistentId)> status;
};

enum class ScriptPhysicsOperation : std::uint32_t {
    AddForce = 0,
    AddTorque,
    AddImpulse,
    AddAngularImpulse,
    SetLinearVelocity,
    SetAngularVelocity,
};

enum class ScriptPhysicsRead : std::uint32_t {
    LinearVelocity = 0,
    AngularVelocity,
};

struct ScriptPhysicsRaycastHit {
    PersistentId target{};
    Vec3 point{};
    Vec3 normal{};
    float distance = 0.0F;
};

using ScriptPhysicsRaycastCallback =
    std::function<bool(Vec3 origin, Vec3 direction, float maxDistance, std::uint32_t layerMask,
                       PersistentId ignore, ScriptPhysicsRaycastHit& hit)>;
using ScriptPhysicsApplyCallback =
    std::function<bool(PersistentId target, ScriptPhysicsOperation operation, Vec3 value,
                       bool hasPoint, Vec3 worldPoint)>;
using ScriptPhysicsVelocityCallback =
    std::function<bool(PersistentId target, ScriptPhysicsRead operation, Vec3& velocity)>;

enum class ScriptPhysics2DOperation : std::uint32_t {
    AddForce = 0,
    AddImpulse,
    SetLinearVelocity,
    AddTorque,
    AddAngularImpulse,
    SetAngularVelocity,
    SetContinuousCollision,
    GetContinuousCollision,
    SetGravity,
};

struct ScriptPhysics2DRaycastHit {
    PersistentId target{};
    Vec2 point{};
    Vec2 normal{};
    float distance = 0.0F;
};

using ScriptPhysics2DRaycastCallback =
    std::function<bool(Vec2 origin, Vec2 direction, float maxDistance, std::uint32_t layerMask,
                       PersistentId ignore, ScriptPhysics2DRaycastHit& hit)>;
using ScriptPhysics2DApplyCallback =
    std::function<bool(PersistentId target, ScriptPhysics2DOperation operation, Vec2 value)>;
using ScriptPhysics2DApplyV2Callback =
    std::function<bool(PersistentId target, ScriptPhysics2DOperation operation, Vec2 value,
                       bool hasPoint, Vec2 worldPoint)>;
using ScriptPhysics2DOverlapCallback =
    std::function<bool(Vec2 center, float radius, std::uint32_t layerMask, PersistentId ignore,
                       std::vector<PersistentId>& targets, std::size_t maxResults)>;
using ScriptPhysics2DVelocityCallback = std::function<bool(PersistentId target, Vec2& velocity)>;
using ScriptPhysics2DAngularVelocityCallback =
    std::function<bool(PersistentId target, float& velocity)>;
using ScriptPhysics2DLayerCollisionCallback =
    std::function<bool(std::uint32_t layerA, std::uint32_t layerB, bool enabled)>;
using ScriptPhysics2DLayerCollisionQueryCallback =
    std::function<bool(std::uint32_t layerA, std::uint32_t layerB)>;

enum class ScriptPhysics2DJointOperation : std::uint32_t {
    Create = 0,
    Destroy,
    Has,
    SetMotor,
    SetLimits,
};

enum class ScriptPhysics2DJointType : std::uint32_t {
    Distance = 0,
    Revolute,
    Prismatic,
    Weld,
    Wheel,
};

struct ScriptPhysics2DJointSettings {
    ScriptPhysics2DJointType type = ScriptPhysics2DJointType::Distance;
    Vec2 anchorA{};
    Vec2 anchorB{};
    Vec2 axis{1.0F, 0.0F};
    float length = 1.0F;
    bool enableLimit = false;
    float minLimit = 0.0F;
    float maxLimit = 0.0F;
    bool enableMotor = false;
    float motorSpeed = 0.0F;
    float maxMotorForce = 0.0F;
    float frequency = 0.0F;
    float damping = 0.0F;
    bool collideConnected = false;
};

struct ScriptPhysics2DContact {
    PersistentId first{};
    PersistentId second{};
    Vec2 point{};
    Vec2 normal{};
    float penetration = 0.0F;
    float normalImpulse = 0.0F;
    bool sensor = false;
};

enum class ScriptPhysics2DContactPhase : std::uint32_t {
    Begin = 0,
    Stay,
    End,
};

struct ScriptPhysics2DContactEvent {
    ScriptPhysics2DContact contact{};
    ScriptPhysics2DContactPhase phase = ScriptPhysics2DContactPhase::Stay;
};

enum class ScriptPhysics2DCharacterOperation : std::uint32_t {
    Move = 0,
    Teleport,
};

struct ScriptPhysics2DCharacterSettings {
    float radius = 0.4F;
    float height = 1.8F;
    float maxSlopeAngle = 50.0F;
    std::uint32_t mask = 0xffffffffU;
    bool useGravity = true;
};

struct ScriptPhysics2DCharacterState {
    Vec2 position{};
    Vec2 velocity{};
    Vec2 groundNormal{};
    Vec2 groundVelocity{};
    bool grounded = false;
    bool steepGround = false;
};

using ScriptPhysics2DJointCallback = std::function<bool(
    PersistentId joint, PersistentId first, PersistentId second,
    ScriptPhysics2DJointOperation operation, const ScriptPhysics2DJointSettings& settings)>;
using ScriptPhysics2DContactCountCallback = std::function<std::size_t()>;
using ScriptPhysics2DContactCallback =
    std::function<bool(std::size_t index, ScriptPhysics2DContact& contact)>;
using ScriptPhysics2DContactEventCountCallback = std::function<std::size_t()>;
using ScriptPhysics2DContactEventCallback =
    std::function<bool(std::size_t index, ScriptPhysics2DContactEvent& event)>;
using ScriptPhysics2DCharacterCallback =
    std::function<bool(PersistentId target, ScriptPhysics2DCharacterOperation operation, Vec2 value,
                       float deltaSeconds, const ScriptPhysics2DCharacterSettings& settings,
                       ScriptPhysics2DCharacterState& state)>;

enum class ScriptPhysics2DVehicleOperation : std::uint32_t {
    Create = 0,
    SetMotor,
    Has,
    Destroy,
};

struct ScriptPhysics2DVehicleWheel {
    PersistentId wheel{};
    Vec2 anchorA{};
    Vec2 anchorB{};
    Vec2 axis{0.0F, 1.0F};
    float frequency = 4.0F;
    float damping = 0.7F;
    bool enableLimit = false;
    float minLimit = -1.0F;
    float maxLimit = 1.0F;
    bool enableMotor = true;
    float maxMotorTorque = 1000.0F;
    bool drive = true;
};

using ScriptPhysics2DVehicleCallback =
    std::function<bool(PersistentId vehicle, PersistentId chassis,
                       const std::vector<ScriptPhysics2DVehicleWheel>& wheels, float motorSpeed,
                       float maxMotorTorque, ScriptPhysics2DVehicleOperation operation)>;

enum class ScriptJointType : std::uint32_t {
    Fixed = 0,
    Hinge,
    Distance,
};

enum class ScriptJointOperation : std::uint32_t {
    Create = 0,
    Destroy,
    Has,
};

struct ScriptJointSettings {
    ScriptJointType type = ScriptJointType::Fixed;
    Vec3 anchorA{};
    Vec3 anchorB{};
    Vec3 axis{0.0F, 1.0F, 0.0F};
    float minDistance = -1.0F;
    float maxDistance = -1.0F;
    float minAngle = -3.14159265F;
    float maxAngle = 3.14159265F;
};

using ScriptJointCallback =
    std::function<bool(PersistentId joint, PersistentId first, PersistentId second,
                       ScriptJointOperation operation, const ScriptJointSettings& settings)>;

struct ScriptRagdollBone {
    PersistentId entity{};
    PersistentId parent{};
    Vec3 anchor{};
    float radius = 0.08F;
    float halfHeight = 0.2F;
    float mass = 5.0F;
};

struct ScriptRagdollConfig {
    std::vector<ScriptRagdollBone> bones;
    std::uint32_t layer = 0;
    std::uint32_t mask = 0xffffffffU;
    bool useGravity = true;
};

using ScriptRagdollCallback = std::function<bool(const ScriptRagdollConfig& config, bool destroy)>;

enum class ScriptVehicleOperation : std::uint32_t {
    Create = 0,
    Destroy,
    Has,
    Input,
};

struct ScriptVehicleWheel {
    Vec3 position{};
    float radius = 0.3F;
    float width = 0.1F;
    float suspensionMinLength = 0.15F;
    float suspensionMaxLength = 0.5F;
    std::uint32_t steerable = 0;
    float maxSteerAngle = 35.0F;
    float brakeTorque = 1500.0F;
    float handbrakeTorque = 4000.0F;
    float suspensionFrequency = 1.5F;
    float suspensionDamping = 0.5F;
    float tireFriction = 1.0F;
};

struct ScriptVehicleTorquePoint {
    float rpm = 0.0F;
    float torqueRatio = 1.0F;
};

struct ScriptVehicleConfig {
    std::vector<ScriptVehicleWheel> wheels;
    Vec3 up{0.0F, 1.0F, 0.0F};
    Vec3 forward{0.0F, 0.0F, 1.0F};
    float maxPitchRollAngle = 0.7F;
    float maxEngineTorque = 500.0F;
    float engineIdleRPM = 1000.0F;
    float engineMaxRPM = 6000.0F;
    std::vector<ScriptVehicleTorquePoint> engineTorqueCurve;
    float differentialTorqueSplit = 0.5F;
    float antiRollBarStiffness = 0.0F;
};

using ScriptVehicleCallback = std::function<bool(
    PersistentId vehicle, PersistentId chassis, ScriptVehicleOperation operation,
    const ScriptVehicleConfig& config, float forward, float right, float brake, bool handbrake)>;

enum class ScriptCharacterOperation : std::uint32_t {
    Create = 0,
    Move,
    Teleport,
    Destroy,
    State,
};

struct ScriptCharacterSettings {
    float radius = 0.4F;
    float height = 1.8F;
    float mass = 70.0F;
    float maxStrength = 100.0F;
    float maxSlopeAngle = 50.0F;
    std::uint32_t mask = 0xffffffffU;
    bool useGravity = true;
};

struct ScriptCharacterState {
    Vec3 position{};
    Quat rotation{};
    Vec3 velocity{};
    Vec3 groundNormal{};
    Vec3 groundVelocity{};
    bool grounded = false;
    bool steepGround = false;
};

using ScriptCharacterCallback = std::function<bool(
    PersistentId target, ScriptCharacterOperation operation, Vec3 value, Quat rotation,
    float deltaSeconds, const ScriptCharacterSettings& settings, ScriptCharacterState& state)>;

struct ScriptVideoStatus {
    double time = 0.0;
    double duration = 0.0;
    bool playing = false;
    bool paused = false;
    bool ended = false;
};
using ScriptVideoStatusCallback = std::function<bool(PersistentId, ScriptVideoStatus&)>;

using ScriptEntityCreateCallback =
    std::function<bool(std::string_view name, PersistentId parent, Vec3 position, Quat rotation,
                       Vec3 scale, PersistentId& entity)>;
using ScriptComponentAddCallback = std::function<bool(PersistentId entity, std::uint32_t type,
                                                      std::span<const std::uint8_t> data)>;
using ScriptComponentRemoveCallback = std::function<bool(PersistentId entity, std::uint32_t type)>;
using ScriptEntityNameGetCallback = std::function<bool(PersistentId entity, std::string& name)>;
using ScriptEntityNameSetCallback = std::function<bool(PersistentId entity, std::string_view name)>;
using ScriptEntityFindByNameCallback =
    std::function<bool(std::string_view name, PersistentId& entity)>;
using ScriptComponentCountCallback = std::function<std::size_t(std::uint32_t type)>;
using ScriptComponentQueryCallback =
    std::function<std::size_t(std::uint32_t type, PersistentId* entities, std::size_t capacity)>;
using ScriptEntityParentGetCallback =
    std::function<bool(PersistentId entity, PersistentId& parent)>;
using ScriptEntityParentSetCallback =
    std::function<bool(PersistentId child, PersistentId parent, bool keepWorld)>;
using ScriptEntityChildrenGetCallback =
    std::function<std::size_t(PersistentId entity, PersistentId* children, std::size_t capacity)>;
using ScriptAttachCallback = std::function<bool(PersistentId entity, std::string_view className)>;
using ScriptDetachCallback = std::function<bool(PersistentId entity)>;
using ScriptPrefabExistsCallback = std::function<bool(std::string_view address)>;
using ScriptPrefabInstantiateCallback =
    std::function<bool(std::string_view address, PersistentId parent, Vec3 position, Quat rotation,
                       Vec3 scale, PersistentId& root)>;

// Logical asset GUIDs use the 32-character hex form produced by
// AssetGuid::toHex. Variant selection is asynchronous; scripts poll status.
enum class ScriptAssetVariantState : std::uint8_t {
    Idle = 0,
    Loading,
    Ready,
    Failed,
};

struct ScriptAssetVariantStatus {
    std::string variant;
    ScriptAssetVariantState state = ScriptAssetVariantState::Idle;
    std::string error;
};

struct ScriptAssetVariantCallbacks {
    std::function<bool(std::string_view logicalGuid, std::string_view variant, std::string* error)>
        setVariant;
    std::function<bool(std::string_view group, std::string_view variant, std::string* error)>
        setGroupVariant;
    std::function<bool(std::string_view logicalGuid, std::string& variant)> activeVariant;
    std::function<bool(std::string_view logicalGuid, ScriptAssetVariantStatus& status)> status;
};

struct ScriptUiEvent {
    int subscriptionId = 0;
    std::string elementId;
    std::string value;
};

struct ScriptUiDocumentCallbacks {
    std::function<bool(std::string_view path, bool show, std::uint32_t& document)> loadDocument;
    std::function<bool(std::string_view rml, std::string_view source, bool show,
                       std::uint32_t& document)>
        loadDocumentFromMemory;
    std::function<void(std::uint32_t document)> unloadDocument;
    std::function<bool(std::string_view path, std::uint32_t& document)> findDocument;
    std::function<std::size_t()> documentCount;
    std::function<bool(std::size_t index, std::uint32_t& document)> documentAt;
    std::function<bool(std::uint32_t document, std::string_view elementId)> elementExists;
    std::function<bool(std::uint32_t document, std::string_view elementId, std::string& text)>
        getText;
    std::function<bool(std::uint32_t document, std::string_view elementId, std::string_view value)>
        setValue;
    std::function<bool(std::uint32_t document, std::string_view elementId, std::string& value)>
        getValue;
    std::function<bool(std::uint32_t document, std::string_view elementId,
                       std::string_view property, std::string_view value)>
        setStyle;
    std::function<bool(std::string_view name, std::string_view value)> bindData;
    std::function<bool(std::string_view name, std::string_view value)> setData;
    std::function<bool(std::string_view name, std::string& value)> getData;
    std::function<bool(std::uint32_t document, std::string_view elementId, int kind,
                       int subscriptionId)>
        subscribe;
    std::function<bool(std::uint32_t document, int subscriptionId)> unsubscribe;
    std::function<bool(int query, int& value)> captureState;
    std::function<bool(std::uint32_t document)> documentValid;
    std::function<bool(std::uint32_t document, bool& visible)> documentVisible;
    std::function<bool(std::uint32_t document, std::string_view elementId, std::string_view text)>
        documentSetText;
    std::function<bool(std::uint32_t document, bool visible)> documentSetVisible;
    std::function<bool(ScriptUiEvent& event)> pollEvent;
};

enum class ScriptFieldType : std::uint8_t {
    Bool,
    Int,
    Float,
    String,
    Vec2,
    Vec3,
    Vec4,
    Entity,
};

struct ScriptFieldInfo {
    std::string name;
    ScriptFieldType type = ScriptFieldType::Bool;
};

struct ScriptTypeInfo {
    std::uint64_t id = 0;
    std::string name;
    std::vector<ScriptFieldInfo> fields;
};

struct ScriptServiceStats {
    std::size_t typeCount = 0;
    std::size_t instanceCount = 0;
    std::size_t disabledCount = 0;
    std::size_t exceptionCount = 0;
};

class ScriptService {
  public:
    ScriptService();
    ~ScriptService();

    ScriptService(const ScriptService&) = delete;
    ScriptService& operator=(const ScriptService&) = delete;
    ScriptService(ScriptService&&) = delete;
    ScriptService& operator=(ScriptService&&) = delete;

    bool initialize(const ScriptServiceConfig& config, std::string* error = nullptr);
    void shutdown();
    void setWorld(hbn::World* world);
    void setDebugDrawCallback(ScriptDebugDrawCallback callback);
    void setInputState(const ScriptInputState& input);
    void setInputQueryCallback(ScriptInputQueryCallback callback);
    void setSceneRequestCallback(ScriptSceneRequestCallback callback);
    void setSceneStatusCallback(ScriptSceneStatusCallback callback);
    void setAnimatorParameterCallback(ScriptAnimatorParameterCallback callback);
    void setAnimatorLayerStateCallback(ScriptAnimatorLayerStateCallback callback);
    void setAnimatorGetStateCallback(ScriptAnimatorGetStateCallback callback);
    void setAnimatorOpCallback(ScriptAnimatorOpCallback callback);
    void setAnimatorClipCountCallback(ScriptAnimatorClipCountCallback callback);
    void setAnimatorGetClipCallback(ScriptAnimatorGetClipCallback callback);
    void setAnimatorClipDurationCallback(ScriptAnimatorClipDurationCallback callback);
    void setAnimatorMorphCallback(ScriptAnimatorMorphCallback callback);
    void setAnimatorIKCallback(ScriptAnimatorIKCallback callback);
    void setAudioPlayExCallback(ScriptAudioPlayExCallback callback);
    void setAudioVoiceOpCallback(ScriptAudioVoiceOpCallback callback);
    void setAudioBusGainCallback(ScriptAudioBusGainCallback callback);
    void setAudioListenerCallback(ScriptAudioListenerCallback callback);
    void setAssetOpCallback(ScriptAssetOpCallback callback);
    void setL10nCallback(ScriptL10nCallback callback);
    void setSceneSaveCallback(ScriptSceneSaveCallback callback);
    void enqueueAnimationEvent(const ScriptAnimationEvent& event);
    void setSceneLoadCallback(std::function<bool(std::string_view, std::string*)> callback);
    void setAssetExistsCallback(std::function<bool(std::string_view)> callback);
    void setAudioPlayCallback(std::function<bool(std::string_view, bool)> callback);
    void setEntityCreateCallback(ScriptEntityCreateCallback callback);
    void setComponentAddCallback(ScriptComponentAddCallback callback);
    void setComponentRemoveCallback(ScriptComponentRemoveCallback callback);
    void setEntityNameGetCallback(ScriptEntityNameGetCallback callback);
    void setEntityNameSetCallback(ScriptEntityNameSetCallback callback);
    void setEntityFindByNameCallback(ScriptEntityFindByNameCallback callback);
    void setComponentCountCallback(ScriptComponentCountCallback callback);
    void setComponentQueryCallback(ScriptComponentQueryCallback callback);
    void setEntityParentGetCallback(ScriptEntityParentGetCallback callback);
    void setEntityParentSetCallback(ScriptEntityParentSetCallback callback);
    void setEntityChildrenGetCallback(ScriptEntityChildrenGetCallback callback);
    void setScriptAttachCallback(ScriptAttachCallback callback);
    void setScriptDetachCallback(ScriptDetachCallback callback);
    void setPrefabExistsCallback(ScriptPrefabExistsCallback callback);
    void setPrefabInstantiateCallback(ScriptPrefabInstantiateCallback callback);
    void setAssetVariantCallbacks(ScriptAssetVariantCallbacks callbacks);
    void setVideoStatusCallback(ScriptVideoStatusCallback callback);
    void setUiSetTextCallback(std::function<bool(std::string_view, std::string_view)> callback);
    void setUiSetVisibleCallback(std::function<bool(std::string_view, bool)> callback);
    void setUiDocumentCallbacks(ScriptUiDocumentCallbacks callbacks);
    void setPhysicsRaycastCallback(ScriptPhysicsRaycastCallback callback);
    void setPhysicsApplyCallback(ScriptPhysicsApplyCallback callback);
    void setPhysicsVelocityCallback(ScriptPhysicsVelocityCallback callback);
    void setPhysics2DRaycastCallback(ScriptPhysics2DRaycastCallback callback);
    void setPhysics2DApplyCallback(ScriptPhysics2DApplyCallback callback);
    void setPhysics2DApplyV2Callback(ScriptPhysics2DApplyV2Callback callback);
    void setPhysics2DOverlapCallback(ScriptPhysics2DOverlapCallback callback);
    void setPhysics2DVelocityCallback(ScriptPhysics2DVelocityCallback callback);
    void setPhysics2DAngularVelocityCallback(ScriptPhysics2DAngularVelocityCallback callback);
    void setPhysics2DLayerCollisionCallback(ScriptPhysics2DLayerCollisionCallback callback);
    void
    setPhysics2DLayerCollisionQueryCallback(ScriptPhysics2DLayerCollisionQueryCallback callback);
    void setPhysics2DJointCallback(ScriptPhysics2DJointCallback callback);
    void setPhysics2DContactCountCallback(ScriptPhysics2DContactCountCallback callback);
    void setPhysics2DContactCallback(ScriptPhysics2DContactCallback callback);
    void setPhysics2DContactEventCountCallback(ScriptPhysics2DContactEventCountCallback callback);
    void setPhysics2DContactEventCallback(ScriptPhysics2DContactEventCallback callback);
    void setPhysics2DCharacterCallback(ScriptPhysics2DCharacterCallback callback);
    void setPhysics2DVehicleCallback(ScriptPhysics2DVehicleCallback callback);
    void setJointCallback(ScriptJointCallback callback);
    void setRagdollCallback(ScriptRagdollCallback callback);
    void setVehicleCallback(ScriptVehicleCallback callback);
    void setCharacterCallback(ScriptCharacterCallback callback);
    void setNavCallbacks(ScriptNavCallbacks callbacks);
    void setBehaviorTreeCallbacks(ScriptBehaviorTreeCallbacks callbacks);
    int invokeBehaviorTreeNode(PersistentId entity, std::string_view nodeName) const;

    bool loadProject(std::span<const std::byte> assembly, std::string* error = nullptr);
    bool reloadProject(std::span<const std::byte> assembly, std::string* error = nullptr);

    int createInstance(std::string_view typeName, std::uint64_t entity,
                       std::string* error = nullptr);
    void destroyInstance(int handle);

    bool update(float deltaSeconds, std::uint64_t frame, bool late, std::string* error = nullptr);
    bool updateInstance(int handle, float deltaSeconds, std::uint64_t frame, bool late,
                        std::string* error = nullptr);
    bool restoreState(int handle, const PropertyBag& state);

    bool getStateInt(int handle, std::string_view name, int& value) const;
    bool setStateInt(int handle, std::string_view name, int value);

    std::size_t typeCount() const;
    std::string typeName(std::size_t index) const;
    std::uint64_t typeId(std::size_t index) const;
    std::vector<ScriptTypeInfo> types() const;
    std::uint64_t revision() const noexcept;
    std::string typeNameForId(std::uint64_t typeId) const;
    std::string lastError() const;
    ScriptServiceStats stats() const;

  private:
    void dispatchUiEvents();
    void dispatchAnimationEvents();

    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace hbn::script
