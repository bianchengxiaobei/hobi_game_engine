#pragma once

#include <hbn/script_csharp/script_service.hpp>

#include <cstdint>
#include <functional>
#include <string>
#include <string_view>

namespace hbn {
class World;
struct HbnVfxEmitterV1;
struct HbnVideoPlayerV1;
} // namespace hbn

namespace hbn::script::detail {

using LogCallback = void (*)(int level, const char* message, void* user);

inline constexpr std::uint32_t kScriptHostAbiVersion = 8;

struct HbnBlackboardValueV1 {
    std::uint32_t type = 0;
    std::int32_t boolValue = 0;
    std::int64_t intValue = 0;
    float floatValue = 0.0F;
    float vec3Value[3] = {0.0F, 0.0F, 0.0F};
    const std::uint8_t* string = nullptr;
    std::int32_t stringLength = 0;
};

struct HostApiV1 {
    using GetTransformFn = int (*)(std::uint64_t entity, float* position, float* rotation,
                                   float* scale);
    using SetTransformFn = int (*)(std::uint64_t entity, const float* position,
                                   const float* rotation, const float* scale);
    using EntityAliveFn = int (*)(std::uint64_t entity);
    using DestroyEntityFn = int (*)(std::uint64_t entity);
    using PropertyCountFn = int (*)(std::uint64_t entity);
    using PropertyNameFn = int (*)(std::uint64_t entity, int index, std::uint8_t* buffer,
                                   int capacity);
    using PropertyTypeFn = int (*)(std::uint64_t entity, int index);
    using PropertyBoolFn = int (*)(std::uint64_t entity, int index);
    using PropertyIntFn = std::int64_t (*)(std::uint64_t entity, int index);
    using PropertyFloatFn = float (*)(std::uint64_t entity, int index);
    using PropertyStringFn = int (*)(std::uint64_t entity, int index, std::uint8_t* buffer,
                                     int capacity);
    using PropertyVec4Fn = int (*)(std::uint64_t entity, int index, float* values);
    using StateBeginFn = void (*)(std::uint64_t entity);
    using StateSetIntFn = void (*)(std::uint64_t entity, const std::uint8_t* key, int keyLength,
                                   std::int64_t value);
    using StateSetFloatFn = void (*)(std::uint64_t entity, const std::uint8_t* key, int keyLength,
                                     double value);
    using StateSetBoolFn = void (*)(std::uint64_t entity, const std::uint8_t* key, int keyLength,
                                    int value);
    using StateSetStringFn = void (*)(std::uint64_t entity, const std::uint8_t* key, int keyLength,
                                      const std::uint8_t* value, int valueLength);
    using StateSetVec3Fn = void (*)(std::uint64_t entity, const std::uint8_t* key, int keyLength,
                                    float x, float y, float z);
    using StateSetVec2Fn = void (*)(std::uint64_t entity, const std::uint8_t* key, int keyLength,
                                    float x, float y);
    using StateSetVec4Fn = void (*)(std::uint64_t entity, const std::uint8_t* key, int keyLength,
                                    float x, float y, float z, float w);
    using StateSetEntityFn = void (*)(std::uint64_t entity, const std::uint8_t* key, int keyLength,
                                      std::uint64_t value);
    using StateEndFn = void (*)(std::uint64_t entity);
    using ComponentHasFn = int (*)(std::uint64_t entity, std::uint32_t type);
    using ComponentGetFn = int (*)(std::uint64_t entity, std::uint32_t type, std::uint8_t* data,
                                   int capacity);
    using ComponentSetFn = int (*)(std::uint64_t entity, std::uint32_t type,
                                   const std::uint8_t* data, int capacity);
    using GetInputFn = void (*)(int* available, float* moveX, float* moveY, int* jumpPressed,
                                int* jumpHeld, int* jumpReleased, int* firePressed, int* fireHeld,
                                int* fireReleased, std::uint64_t* frame);
    using LoadSceneFn = int (*)(const std::uint8_t* path, int length);
    using AssetExistsFn = int (*)(const std::uint8_t* address, int length);
    using AudioPlayFn = int (*)(const std::uint8_t* clip, int length, int loop);
    using UiSetTextFn = int (*)(const std::uint8_t* id, int idLength, const std::uint8_t* text,
                                int textLength);
    using UiSetVisibleFn = int (*)(const std::uint8_t* id, int idLength, int visible);
    using PhysicsRaycastFn = int (*)(float originX, float originY, float originZ, float directionX,
                                     float directionY, float directionZ, float maxDistance,
                                     std::uint32_t layerMask, std::uint64_t ignore, float* point,
                                     float* normal, float* distance, std::uint64_t* target);
    using PhysicsApplyFn = int (*)(std::uint64_t entity, std::uint32_t operation, float x, float y,
                                   float z, int hasPoint, float pointX, float pointY, float pointZ);
    using PhysicsVelocityFn = int (*)(std::uint64_t entity, std::uint32_t operation, float* values);
    using Physics2DRaycastFn = int (*)(float originX, float originY, float directionX,
                                       float directionY, float maxDistance, std::uint32_t layerMask,
                                       std::uint64_t ignore, float* point, float* normal,
                                       float* distance, std::uint64_t* target);
    using Physics2DApplyFn = int (*)(std::uint64_t entity, std::uint32_t operation, float x,
                                     float y);
    using Physics2DVelocityFn = int (*)(std::uint64_t entity, float* values);
    using Physics2DLayerCollisionFn = int (*)(std::uint32_t layerA, std::uint32_t layerB,
                                              int enabled);
    using Physics2DLayerCollisionQueryFn = int (*)(std::uint32_t layerA, std::uint32_t layerB);
    struct Physics2DVehicleWheelV1 {
        std::uint64_t wheel = 0;
        float anchorAX = 0.0F;
        float anchorAY = 0.0F;
        float anchorBX = 0.0F;
        float anchorBY = 0.0F;
        float axisX = 0.0F;
        float axisY = 1.0F;
        float frequency = 4.0F;
        float damping = 0.7F;
        float minLimit = -1.0F;
        float maxLimit = 1.0F;
        float maxMotorTorque = 1000.0F;
        std::uint8_t enableLimit = 0;
        std::uint8_t enableMotor = 1;
        std::uint8_t drive = 1;
    };
    using Physics2DVehicleFn = int (*)(std::uint64_t vehicle, std::uint64_t chassis,
                                       const Physics2DVehicleWheelV1* wheels, int count,
                                       std::uint32_t operation, float motorSpeed,
                                       float maxMotorTorque);
    using Physics2DJointFn = int (*)(std::uint64_t joint, std::uint64_t first, std::uint64_t second,
                                     std::uint32_t operation, std::uint32_t type, float anchorAX,
                                     float anchorAY, float anchorBX, float anchorBY, float axisX,
                                     float axisY, float length, int enableLimit, float minLimit,
                                     float maxLimit, int enableMotor, float motorSpeed,
                                     float maxMotorForce, float frequency, float damping,
                                     int collideConnected);
    using Physics2DContactCountFn = int (*)();
    using Physics2DContactFn = int (*)(int index, std::uint64_t* first, std::uint64_t* second,
                                       float* point, float* normal, float* penetration,
                                       int* sensor);
    using Physics2DContactEventCountFn = int (*)();
    using Physics2DContactEventFn = int (*)(int index, std::uint64_t* first, std::uint64_t* second,
                                            float* point, float* normal, float* penetration,
                                            int* sensor, int* phase);
    using Physics2DContactV2Fn = int (*)(int index, std::uint64_t* first, std::uint64_t* second,
                                         float* point, float* normal, float* penetration,
                                         float* normalImpulse, int* sensor);
    using Physics2DContactEventV2Fn = int (*)(int index, std::uint64_t* first,
                                              std::uint64_t* second, float* point, float* normal,
                                              float* penetration, float* normalImpulse, int* sensor,
                                              int* phase);
    using Physics2DCharacterFn = int (*)(std::uint64_t entity, std::uint32_t operation,
                                         float valueX, float valueY, float deltaSeconds,
                                         float radius, float height, float maxSlopeAngle,
                                         std::uint32_t mask, int useGravity, float* position,
                                         float* velocity, float* groundNormal,
                                         float* groundVelocity, int* grounded, int* steepGround);
    using VideoGetFn = int (*)(std::uint64_t entity, HbnVideoPlayerV1* data, int capacity);
    using VideoSetFn = int (*)(std::uint64_t entity, const HbnVideoPlayerV1* data, int capacity);
    using VideoEntityFn = int (*)(std::uint64_t entity);
    using VideoOpFn = int (*)(std::uint64_t entity, std::uint32_t operation, float value);
    using VideoStatusFn = int (*)(std::uint64_t entity, double* time, double* duration,
                                  std::uint32_t* state);
    using JointFn = int (*)(std::uint64_t joint, std::uint64_t first, std::uint64_t second,
                            std::uint32_t operation, std::uint32_t type, float anchorAX,
                            float anchorAY, float anchorAZ, float anchorBX, float anchorBY,
                            float anchorBZ, float axisX, float axisY, float axisZ,
                            float minDistance, float maxDistance, float minAngle, float maxAngle);
    using CharacterFn = int (*)(std::uint64_t entity, std::uint32_t operation, float valueX,
                                float valueY, float valueZ, float rotationX, float rotationY,
                                float rotationZ, float rotationW, float deltaSeconds, float radius,
                                float height, float mass, float maxStrength, float maxSlopeAngle,
                                std::uint32_t mask, int useGravity, float* outPosition,
                                float* outRotation, float* outVelocity, float* outGroundNormal,
                                float* outGroundVelocity, int* outGrounded, int* outSteepGround);
    using RagdollFn = int (*)(const std::uint8_t* bones, int count, std::uint32_t layer,
                              std::uint32_t mask, int useGravity, int destroy);
    using VehicleFn = int (*)(std::uint64_t vehicle, std::uint64_t chassis,
                              const std::uint8_t* wheels, int count, std::uint32_t operation,
                              float forward, float right, float brake, int handbrake, float upX,
                              float upY, float upZ, float forwardX, float forwardY, float forwardZ,
                              float maxPitchRollAngle, float maxEngineTorque,
                              const std::uint8_t* torqueCurve, int torqueCount, float engineIdleRPM,
                              float engineMaxRPM, float differentialTorqueSplit,
                              float antiRollBarStiffness);
    using VfxGetFn = int (*)(std::uint64_t entity, HbnVfxEmitterV1* data, int capacity);
    using VfxSetFn = int (*)(std::uint64_t entity, const HbnVfxEmitterV1* data, int capacity);
    using VfxEntityFn = int (*)(std::uint64_t entity);
    using VfxOpFn = int (*)(std::uint64_t entity, std::uint32_t operation, float value);
    using BehaviorTreeSetFn = int (*)(std::uint64_t entity, const std::uint8_t* key, int keyLength,
                                      const HbnBlackboardValueV1* value);
    using BehaviorTreeGetFn = int (*)(std::uint64_t entity, const std::uint8_t* key, int keyLength,
                                      HbnBlackboardValueV1* value, std::uint8_t* stringBuffer,
                                      int stringCapacity);
    using BehaviorTreeControlFn = int (*)(std::uint64_t entity, std::uint32_t operation, int value);
    using BehaviorTreeEnabledFn = int (*)(std::uint64_t entity);
    using BehaviorTreeStatusFn = int (*)(std::uint64_t entity);
    using NavSamplePositionFn = int (*)(float x, float y, float z, float maxDistance, float* out);
    using NavPathPendingFn = int (*)(std::uint64_t entity);
    using NavWarpFn = int (*)(std::uint64_t entity, float x, float y, float z);
    using CreateEntityFn = int (*)(const std::uint8_t* name, int nameLength, std::uint64_t parent,
                                   const float* position, const float* rotation, const float* scale,
                                   std::uint64_t* outEntity);
    using AddComponentFn = int (*)(std::uint64_t entity, std::uint32_t type,
                                   const std::uint8_t* data, int size);
    using RemoveComponentFn = int (*)(std::uint64_t entity, std::uint32_t type);
    using GetEntityNameFn = int (*)(std::uint64_t entity, std::uint8_t* buffer, int capacity);
    using SetEntityNameFn = int (*)(std::uint64_t entity, const std::uint8_t* name, int length);
    using FindEntityByNameFn = int (*)(const std::uint8_t* name, int length,
                                       std::uint64_t* outEntity);
    using ComponentCountFn = int (*)(std::uint32_t type);
    using QueryComponentFn = int (*)(std::uint32_t type, std::uint64_t* outEntities, int capacity);
    using GetParentFn = int (*)(std::uint64_t entity, std::uint64_t* outParent);
    using SetParentFn = int (*)(std::uint64_t child, std::uint64_t parent, int keepWorld);
    using GetChildrenFn = int (*)(std::uint64_t entity, std::uint64_t* outChildren, int capacity);
    using AttachScriptFn = int (*)(std::uint64_t entity, const std::uint8_t* className, int length);
    using DetachScriptFn = int (*)(std::uint64_t entity);
    using PrefabExistsFn = int (*)(const std::uint8_t* address, int length);
    using PrefabInstantiateFn = int (*)(const std::uint8_t* address, int length,
                                        std::uint64_t parent, const float* position,
                                        const float* rotation, const float* scale,
                                        std::uint64_t* outRoot);

    std::uint32_t size = sizeof(HostApiV1);
    LogCallback log = nullptr;
    void* user = nullptr;
    GetTransformFn getTransform = nullptr;
    SetTransformFn setTransform = nullptr;
    EntityAliveFn entityAlive = nullptr;
    DestroyEntityFn destroyEntity = nullptr;
    PropertyCountFn propertyCount = nullptr;
    PropertyNameFn propertyName = nullptr;
    PropertyTypeFn propertyType = nullptr;
    PropertyBoolFn propertyBool = nullptr;
    PropertyIntFn propertyInt = nullptr;
    PropertyFloatFn propertyFloat = nullptr;
    PropertyStringFn propertyString = nullptr;
    PropertyVec4Fn propertyVec4 = nullptr;
    StateBeginFn stateBegin = nullptr;
    StateSetIntFn stateSetInt = nullptr;
    StateSetFloatFn stateSetFloat = nullptr;
    StateSetBoolFn stateSetBool = nullptr;
    StateSetStringFn stateSetString = nullptr;
    StateSetVec3Fn stateSetVec3 = nullptr;
    StateSetVec2Fn stateSetVec2 = nullptr;
    StateSetVec4Fn stateSetVec4 = nullptr;
    StateSetEntityFn stateSetEntity = nullptr;
    StateEndFn stateEnd = nullptr;
    ComponentHasFn componentHas = nullptr;
    ComponentGetFn componentGet = nullptr;
    ComponentSetFn componentSet = nullptr;
    GetInputFn getInput = nullptr;
    LoadSceneFn loadScene = nullptr;
    AssetExistsFn assetExists = nullptr;
    AudioPlayFn audioPlay = nullptr;
    UiSetTextFn uiSetText = nullptr;
    UiSetVisibleFn uiSetVisible = nullptr;
    PhysicsRaycastFn physicsRaycast = nullptr;
    PhysicsApplyFn physicsApply = nullptr;
    PhysicsVelocityFn physicsVelocity = nullptr;
    JointFn joint = nullptr;
    CharacterFn character = nullptr;
    RagdollFn ragdoll = nullptr;
    VehicleFn vehicle = nullptr;
    VfxGetFn vfxGet = nullptr;
    VfxSetFn vfxSet = nullptr;
    VfxEntityFn vfxAdd = nullptr;
    VfxEntityFn vfxRemove = nullptr;
    VfxOpFn vfxOp = nullptr;
    BehaviorTreeSetFn behaviorTreeSet = nullptr;
    BehaviorTreeGetFn behaviorTreeGet = nullptr;
    BehaviorTreeControlFn behaviorTreeControl = nullptr;
    BehaviorTreeEnabledFn behaviorTreeEnabled = nullptr;
    BehaviorTreeStatusFn behaviorTreeStatus = nullptr;
    NavSamplePositionFn navSamplePosition = nullptr;
    NavPathPendingFn navPathPending = nullptr;
    NavWarpFn navWarp = nullptr;
    std::uint32_t abiVersion = kScriptHostAbiVersion;
    Physics2DRaycastFn physics2DRaycast = nullptr;
    Physics2DApplyFn physics2DApply = nullptr;
    Physics2DVelocityFn physics2DVelocity = nullptr;
    Physics2DJointFn physics2DJoint = nullptr;
    Physics2DContactCountFn physics2DContactCount = nullptr;
    Physics2DContactFn physics2DContact = nullptr;
    Physics2DContactEventCountFn physics2DContactEventCount = nullptr;
    Physics2DContactEventFn physics2DContactEvent = nullptr;
    Physics2DCharacterFn physics2DCharacter = nullptr;
    VideoGetFn videoGet = nullptr;
    VideoSetFn videoSet = nullptr;
    VideoEntityFn videoAdd = nullptr;
    VideoEntityFn videoRemove = nullptr;
    VideoOpFn videoOp = nullptr;
    VideoStatusFn videoStatus = nullptr;
    Physics2DContactV2Fn physics2DContactV2 = nullptr;
    Physics2DContactEventV2Fn physics2DContactEventV2 = nullptr;
    Physics2DLayerCollisionFn physics2DLayerCollision = nullptr;
    Physics2DLayerCollisionQueryFn physics2DLayerCollisionQuery = nullptr;
    Physics2DVehicleFn physics2DVehicle = nullptr;
    CreateEntityFn createEntity = nullptr;
    AddComponentFn addComponent = nullptr;
    RemoveComponentFn removeComponent = nullptr;
    GetEntityNameFn getEntityName = nullptr;
    SetEntityNameFn setEntityName = nullptr;
    FindEntityByNameFn findEntityByName = nullptr;
    ComponentCountFn componentCount = nullptr;
    QueryComponentFn queryComponent = nullptr;
    GetParentFn getParent = nullptr;
    SetParentFn setParent = nullptr;
    GetChildrenFn getChildren = nullptr;
    AttachScriptFn attachScript = nullptr;
    DetachScriptFn detachScript = nullptr;
    PrefabExistsFn prefabExists = nullptr;
    PrefabInstantiateFn prefabInstantiate = nullptr;
};

struct ManagedFunctions {
    using InitializeFn = int (*)(const HostApiV1*);
    using LoadProjectFn = int (*)(const std::uint8_t*, int);
    using CreateInstanceFn = int (*)(const std::uint8_t*, int, std::uint64_t);
    using DestroyInstanceFn = void (*)(int);
    using GetAbiVersionFn = std::uint32_t (*)();
    using UpdateFn = int (*)(float, std::uint64_t, int);
    using UpdateOneFn = int (*)(int, float, std::uint64_t, int);
    using RestoreStateIntFn = void (*)(int, const std::uint8_t*, int, std::int64_t);
    using RestoreStateFloatFn = void (*)(int, const std::uint8_t*, int, double);
    using RestoreStateBoolFn = void (*)(int, const std::uint8_t*, int, int);
    using RestoreStateStringFn = void (*)(int, const std::uint8_t*, int, const std::uint8_t*, int);
    using RestoreStateVec3Fn = void (*)(int, const std::uint8_t*, int, float, float, float);
    using RestoreStateVec2Fn = void (*)(int, const std::uint8_t*, int, float, float);
    using RestoreStateVec4Fn = void (*)(int, const std::uint8_t*, int, float, float, float, float);
    using RestoreStateEntityFn = void (*)(int, const std::uint8_t*, int, std::uint64_t);
    using GetStateIntFn = int (*)(int, const std::uint8_t*, int);
    using SetStateIntFn = void (*)(int, const std::uint8_t*, int, int);
    using CountFn = int (*)();
    using TypeNameFn = int (*)(int, std::uint8_t*, int);
    using TypeFieldCountFn = int (*)(int);
    using TypeFieldNameFn = int (*)(int, int, std::uint8_t*, int);
    using TypeFieldTypeFn = int (*)(int, int);
    using ErrorFn = int (*)(std::uint8_t*, int);
    using ShutdownFn = int (*)();
    using RunBehaviorTreeNodeFn = int (*)(std::uint64_t, const std::uint8_t*, int);

    InitializeFn initialize = nullptr;
    LoadProjectFn loadProject = nullptr;
    LoadProjectFn reloadProject = nullptr;
    CreateInstanceFn createInstance = nullptr;
    DestroyInstanceFn destroyInstance = nullptr;
    GetAbiVersionFn getAbiVersion = nullptr;
    UpdateFn update = nullptr;
    UpdateOneFn updateOne = nullptr;
    RestoreStateIntFn restoreStateInt = nullptr;
    RestoreStateFloatFn restoreStateFloat = nullptr;
    RestoreStateBoolFn restoreStateBool = nullptr;
    RestoreStateStringFn restoreStateString = nullptr;
    RestoreStateVec3Fn restoreStateVec3 = nullptr;
    RestoreStateVec2Fn restoreStateVec2 = nullptr;
    RestoreStateVec4Fn restoreStateVec4 = nullptr;
    RestoreStateEntityFn restoreStateEntity = nullptr;
    GetStateIntFn getStateInt = nullptr;
    SetStateIntFn setStateInt = nullptr;
    CountFn getTypeCount = nullptr;
    CountFn getInstanceCount = nullptr;
    CountFn getDisabledCount = nullptr;
    CountFn getExceptionCount = nullptr;
    TypeNameFn getTypeName = nullptr;
    TypeFieldCountFn getTypeFieldCount = nullptr;
    TypeFieldNameFn getTypeFieldName = nullptr;
    TypeFieldTypeFn getTypeFieldType = nullptr;
    ErrorFn getLastError = nullptr;
    ShutdownFn shutdownHost = nullptr;
    RunBehaviorTreeNodeFn runBehaviorTreeNode = nullptr;
};

inline bool isManagedScriptHostAbiCompatible(const ManagedFunctions& functions) noexcept {
    return functions.getAbiVersion != nullptr && functions.getAbiVersion() == kScriptHostAbiVersion;
}

#if defined(HBN_HAS_DOTNET)
bool initializeManagedHost(const ScriptServiceConfig& config, ManagedFunctions& functions,
                           std::string* error);
void shutdownManagedHost();
void setManagedWorld(hbn::World* world);
void setManagedInput(const ScriptInputState& input);
void setManagedSceneLoader(std::function<bool(std::string_view, std::string*)> handler);
void setManagedAssetExists(std::function<bool(std::string_view)> handler);
void setManagedAudioPlay(std::function<bool(std::string_view, bool)> handler);
void setManagedEntityCreate(ScriptEntityCreateCallback handler);
void setManagedComponentAdd(ScriptComponentAddCallback handler);
void setManagedComponentRemove(ScriptComponentRemoveCallback handler);
void setManagedEntityNameGet(ScriptEntityNameGetCallback handler);
void setManagedEntityNameSet(ScriptEntityNameSetCallback handler);
void setManagedEntityFindByName(ScriptEntityFindByNameCallback handler);
void setManagedComponentCount(ScriptComponentCountCallback handler);
void setManagedComponentQuery(ScriptComponentQueryCallback handler);
void setManagedEntityParentGet(ScriptEntityParentGetCallback handler);
void setManagedEntityParentSet(ScriptEntityParentSetCallback handler);
void setManagedEntityChildrenGet(ScriptEntityChildrenGetCallback handler);
void setManagedScriptAttach(ScriptAttachCallback handler);
void setManagedScriptDetach(ScriptDetachCallback handler);
void setManagedPrefabExists(ScriptPrefabExistsCallback handler);
void setManagedPrefabInstantiate(ScriptPrefabInstantiateCallback handler);
void setManagedVideoStatus(ScriptVideoStatusCallback handler);
void setManagedUiSetText(std::function<bool(std::string_view, std::string_view)> handler);
void setManagedUiSetVisible(std::function<bool(std::string_view, bool)> handler);
void setManagedPhysicsRaycast(ScriptPhysicsRaycastCallback handler);
void setManagedPhysicsApply(ScriptPhysicsApplyCallback handler);
void setManagedPhysicsVelocity(ScriptPhysicsVelocityCallback handler);
void setManagedPhysics2DRaycast(ScriptPhysics2DRaycastCallback handler);
void setManagedPhysics2DApply(ScriptPhysics2DApplyCallback handler);
void setManagedPhysics2DVelocity(ScriptPhysics2DVelocityCallback handler);
void setManagedPhysics2DLayerCollision(ScriptPhysics2DLayerCollisionCallback handler);
void setManagedPhysics2DLayerCollisionQuery(ScriptPhysics2DLayerCollisionQueryCallback handler);
void setManagedPhysics2DVehicle(ScriptPhysics2DVehicleCallback handler);
void setManagedPhysics2DJoint(ScriptPhysics2DJointCallback handler);
void setManagedPhysics2DContactCount(ScriptPhysics2DContactCountCallback handler);
void setManagedPhysics2DContact(ScriptPhysics2DContactCallback handler);
void setManagedPhysics2DContactEventCount(ScriptPhysics2DContactEventCountCallback handler);
void setManagedPhysics2DContactEvent(ScriptPhysics2DContactEventCallback handler);
void setManagedPhysics2DCharacter(ScriptPhysics2DCharacterCallback handler);
void setManagedJoint(ScriptJointCallback handler);
void setManagedRagdoll(ScriptRagdollCallback handler);
void setManagedVehicle(ScriptVehicleCallback handler);
void setManagedCharacter(ScriptCharacterCallback handler);
void setManagedBehaviorTree(ScriptBehaviorTreeCallbacks callbacks);
void setManagedNav(ScriptNavCallbacks callbacks);
#endif

} // namespace hbn::script::detail
