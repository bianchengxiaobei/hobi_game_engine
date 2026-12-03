#pragma once

#include <hbn/core/ids.hpp>
#include <hbn/core/math.hpp>

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace hbn {

class World;

namespace physics2d {

struct Physics2DConfig {
    // One world unit is treated as one meter.
    Vec2 gravity{0.0F, -9.81F};
    int subSteps = 4;
    bool enableSleep = true;
    bool enableContinuous = true;
};

struct Physics2DStats {
    std::uint32_t bodies = 0;
    std::uint32_t dynamicBodies = 0;
    std::uint32_t kinematicBodies = 0;
    std::uint32_t staticBodies = 0;
    std::uint32_t shapes = 0;
    std::uint32_t joints = 0;
    std::uint32_t contacts = 0;
    std::uint32_t contactEvents = 0;
};

struct Physics2DContact {
    PersistentId first{};
    PersistentId second{};
    Vec2 point{};
    Vec2 normal{};
    float penetration = 0.0F;
    float normalImpulse = 0.0F;
    bool sensor = false;
};

enum class Physics2DContactPhase : std::uint8_t {
    Begin = 0,
    Stay,
    End,
};

struct Physics2DContactEvent {
    Physics2DContact contact{};
    Physics2DContactPhase phase = Physics2DContactPhase::Stay;
};

struct Physics2DCharacterSettings {
    float radius = 0.4F;
    float height = 1.8F;
    float maxSlopeAngle = 50.0F;
    std::uint32_t mask = 0xffffffffU;
    bool useGravity = true;
};

struct Physics2DCharacterState {
    Vec2 position{};
    Vec2 velocity{};
    Vec2 groundNormal{};
    Vec2 groundVelocity{};
    bool grounded = false;
    bool steepGround = false;
};

struct Physics2DRaycastHit {
    PersistentId target{};
    Vec2 point{};
    Vec2 normal{};
    float distance = 0.0F;
};

enum class Physics2DJointType : std::uint8_t {
    Distance = 0,
    Revolute,
    Prismatic,
    Weld,
    Wheel,
};

struct Physics2DVehicleWheel {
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

struct Physics2DVehicleConfig {
    std::vector<Physics2DVehicleWheel> wheels;
    float motorSpeed = 0.0F;
};

struct Physics2DJointDebug {
    PersistentId joint{};
    PersistentId first{};
    PersistentId second{};
    Physics2DJointType type = Physics2DJointType::Distance;
    Vec2 anchorA{};
    Vec2 anchorB{};
    Vec2 axis{};
    float length = 0.0F;
    bool runtime = false;
};

struct Physics2DJointConfig {
    Physics2DJointType type = Physics2DJointType::Distance;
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

class Physics2DWorld {
  public:
    struct Impl;

    Physics2DWorld();
    ~Physics2DWorld();

    Physics2DWorld(const Physics2DWorld&) = delete;
    Physics2DWorld& operator=(const Physics2DWorld&) = delete;
    Physics2DWorld(Physics2DWorld&&) = delete;
    Physics2DWorld& operator=(Physics2DWorld&&) = delete;

    bool initialize(const Physics2DConfig& config = {}, std::string* error = nullptr);
    void shutdown() noexcept;
    bool initialized() const noexcept;

    bool step(World& world, float deltaSeconds, std::string* error = nullptr);

    bool raycast(Vec2 origin, Vec2 direction, float maxDistance, std::uint32_t layerMask,
                 PersistentId ignore, Physics2DRaycastHit* hit) const;

    bool setLinearVelocity(PersistentId target, Vec2 velocity);
    bool linearVelocity(PersistentId target, Vec2& velocity) const;
    bool applyForce(PersistentId target, Vec2 force);
    bool applyLinearImpulse(PersistentId target, Vec2 impulse);

    bool setLayerCollision(std::uint32_t layerA, std::uint32_t layerB, bool enabled);
    bool layerCollision(std::uint32_t layerA, std::uint32_t layerB) const;

    bool createVehicle(PersistentId vehicle, PersistentId chassis,
                       const Physics2DVehicleConfig& config, std::string* error = nullptr);
    bool setVehicleMotor(PersistentId vehicle, float motorSpeed, float maxMotorTorque);
    bool hasVehicle(PersistentId vehicle) const;
    bool destroyVehicle(PersistentId vehicle);

    bool createJoint(PersistentId joint, PersistentId first, PersistentId second,
                     const Physics2DJointConfig& config, std::string* error = nullptr);
    bool destroyJoint(PersistentId joint);
    bool hasJoint(PersistentId joint) const;

    bool moveCharacter(World& world, PersistentId target, Vec2 desiredVelocity,
                       float deltaSeconds, const Physics2DCharacterSettings& settings,
                       Physics2DCharacterState* state);
    bool teleportCharacter(World& world, PersistentId target, Vec2 position);

    Physics2DStats stats() const noexcept;
    const std::vector<Physics2DContact>& contacts() const noexcept;
    const std::vector<Physics2DContactEvent>& contactEvents() const noexcept;
    std::vector<Physics2DJointDebug> joints() const;

  private:
    std::unique_ptr<Impl> impl_;
};

} // namespace physics2d
} // namespace hbn
