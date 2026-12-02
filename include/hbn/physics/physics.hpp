#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include <hbn/core/ids.hpp>
#include <hbn/core/math.hpp>

namespace hbn {

class World;

namespace physics {

struct PhysicsConfig {
    Vec3 gravity{0.0F, -9.81F, 0.0F};
    std::uint32_t maxBodies = 4096;
    std::uint32_t maxBodyPairs = 65536;
    std::uint32_t maxContactConstraints = 8192;
    std::uint32_t tempAllocatorBytes = 8U * 1024U * 1024U;
    std::uint32_t collisionSteps = 1;
    int workerThreads = 0;
};

struct PhysicsStats {
    std::uint32_t bodies = 0;
    std::uint32_t dynamicBodies = 0;
    std::uint32_t kinematicBodies = 0;
    std::uint32_t staticBodies = 0;
    std::uint32_t activeBodies = 0;
    std::uint32_t characters = 0;
    std::uint32_t joints = 0;
    std::uint32_t vehicles = 0;
    std::uint32_t ragdolls = 0;
    std::uint32_t convexHullFallbacks = 0;
};

struct CharacterConfig {
    float radius = 0.4F;
    float height = 1.8F;
    float mass = 70.0F;
    float maxStrength = 100.0F;
    float maxSlopeAngle = 50.0F;
    std::uint32_t mask = 0xffffffffU;
    bool useGravity = true;
};

struct CharacterState {
    Vec3 position{};
    Quat rotation{};
    Vec3 velocity{};
    Vec3 groundNormal{};
    Vec3 groundVelocity{};
    bool grounded = false;
    bool steepGround = false;
};

struct PhysicsRaycastHit {
    PersistentId target{};
    Vec3 point{};
    Vec3 normal{};
    float distance = 0.0F;
};

struct PhysicsContact {
    PersistentId first{};
    PersistentId second{};
    Vec3 point{};
    Vec3 normal{};
    float penetration = 0.0F;
    bool sensor = false;
};

enum class JointType : std::uint8_t { Fixed, Hinge, Distance };

struct JointConfig {
    JointType type = JointType::Fixed;
    Vec3 anchorA{};
    Vec3 anchorB{};
    Vec3 axis{0.0F, 1.0F, 0.0F};
    float minDistance = -1.0F;
    float maxDistance = -1.0F;
    float minAngle = -3.14159265F;
    float maxAngle = 3.14159265F;
};

struct RagdollBone {
    PersistentId entity{};
    PersistentId parent{};
    Vec3 anchor{};
    float radius = 0.08F;
    float halfHeight = 0.2F;
    float mass = 5.0F;
};

struct RagdollConfig {
    std::vector<RagdollBone> bones;
    std::uint32_t layer = 0;
    std::uint32_t mask = 0xffffffffU;
    bool useGravity = true;
};

struct VehicleWheelConfig {
    Vec3 position{};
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

struct VehicleTorquePoint {
    float rpm = 0.0F;
    float torqueRatio = 1.0F;
};

struct VehicleConfig {
    Vec3 up{0.0F, 1.0F, 0.0F};
    Vec3 forward{0.0F, 0.0F, 1.0F};
    float maxPitchRollAngle = 0.7F;
    float maxEngineTorque = 500.0F;
    std::vector<VehicleWheelConfig> wheels;
    float engineIdleRPM = 1000.0F;
    float engineMaxRPM = 6000.0F;
    std::vector<VehicleTorquePoint> engineTorqueCurve;
    float differentialTorqueSplit = 0.5F;
    float antiRollBarStiffness = 0.0F;
};

bool createRagdoll(World& world, const RagdollConfig& config, std::string* error = nullptr);
bool destroyRagdoll(World& world, const RagdollConfig& config, std::string* error = nullptr);

class PhysicsWorld {
  public:
    struct Impl;

    PhysicsWorld();
    ~PhysicsWorld();

    PhysicsWorld(const PhysicsWorld&) = delete;
    PhysicsWorld& operator=(const PhysicsWorld&) = delete;
    PhysicsWorld(PhysicsWorld&&) = delete;
    PhysicsWorld& operator=(PhysicsWorld&&) = delete;

    bool initialize(const PhysicsConfig& config = {}, std::string* error = nullptr);
    void shutdown() noexcept;
    bool initialized() const noexcept;

    bool step(World& world, float deltaSeconds, std::string* error = nullptr);

    bool raycast(Vec3 origin, Vec3 direction, float maxDistance, std::uint32_t layerMask,
                 PersistentId ignore, PhysicsRaycastHit* hit) const;

    bool createJoint(PersistentId joint, PersistentId first, PersistentId second,
                     const JointConfig& config = {}, std::string* error = nullptr);
    bool destroyJoint(PersistentId joint);
    bool hasJoint(PersistentId joint) const;

    bool createVehicle(PersistentId vehicle, PersistentId chassis, const VehicleConfig& config,
                       std::string* error = nullptr);
    bool destroyVehicle(PersistentId vehicle);
    bool hasVehicle(PersistentId vehicle) const;
    bool setVehicleInput(PersistentId vehicle, float forward, float right, float brake,
                         bool handbrake = false);

    bool addForce(PersistentId target, Vec3 force);
    bool addForce(PersistentId target, Vec3 force, Vec3 worldPoint);
    bool addTorque(PersistentId target, Vec3 torque);
    bool addImpulse(PersistentId target, Vec3 impulse);
    bool addImpulse(PersistentId target, Vec3 impulse, Vec3 worldPoint);
    bool addAngularImpulse(PersistentId target, Vec3 impulse);
    bool setLinearVelocity(PersistentId target, Vec3 velocity);
    bool setAngularVelocity(PersistentId target, Vec3 velocity);
    Vec3 linearVelocity(PersistentId target) const;
    Vec3 angularVelocity(PersistentId target) const;
    bool tryLinearVelocity(PersistentId target, Vec3& velocity) const;
    bool tryAngularVelocity(PersistentId target, Vec3& velocity) const;

    bool createCharacter(PersistentId target, Vec3 position, Quat rotation,
                         const CharacterConfig& config = {}, std::string* error = nullptr);
    bool moveCharacter(PersistentId target, Vec3 desiredVelocity, float deltaSeconds,
                       CharacterState* state = nullptr, std::string* error = nullptr);
    bool teleportCharacter(PersistentId target, Vec3 position, Quat rotation);
    bool destroyCharacter(PersistentId target);
    bool characterState(PersistentId target, CharacterState& state) const;

    PhysicsStats stats() const noexcept;
    const std::vector<PhysicsContact>& contacts() const noexcept;

  private:
    bool syncJoints(World& world, std::string* error);
    bool syncVehicles(World& world, std::string* error);
    bool syncRagdolls(World& world, std::string* error);

    std::unique_ptr<Impl> impl_;
};

} // namespace physics
} // namespace hbn
