#include <hbn/core/math.hpp>
#include <hbn/physics/physics.hpp>
#include <hbn/scene/components.hpp>
#include <hbn/world/components.hpp>
#include <hbn/world/world.hpp>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

namespace {

bool fail(const char* step, const std::string& detail) {
    std::fprintf(stderr, "[ai0] character FAILED: %s%s%s\n", step, detail.empty() ? "" : ": ",
                 detail.c_str());
    return false;
}

float distanceXZ(const hbn::Vec3& first, const hbn::Vec3& second) {
    const float dx = first.x - second.x;
    const float dz = first.z - second.z;
    return std::sqrt(dx * dx + dz * dz);
}

} // namespace

int main() {
    std::printf("[ai0] CharacterController follow spike\n");

    hbn::World world;
    hbn::physics::PhysicsWorld physics;
    hbn::physics::PhysicsConfig physicsConfig;
    physicsConfig.workerThreads = 1;

    std::string error;
    if (!physics.initialize(physicsConfig, &error)) {
        return fail("initialize physics", error) ? 0 : 1;
    }

    const hbn::PersistentId groundId = world.commands().create();
    const hbn::PersistentId characterId = world.commands().create();
    world.commands().flush(world.registry());

    const entt::entity ground = world.lookup(groundId);
    const entt::entity character = world.lookup(characterId);
    if (!world.registry().valid(ground) || !world.registry().valid(character)) {
        return fail("create entities", {}) ? 0 : 1;
    }

    hbn::LocalTransform groundTransform{};
    groundTransform.position = {0.0f, -0.5f, 0.0f};
    groundTransform.scale = {1.0f, 1.0f, 1.0f};
    world.registry().emplace<hbn::LocalTransform>(ground, groundTransform);

    hbn::RigidBody groundBody{};
    groundBody.motionType = hbn::MotionType::Static;
    groundBody.useGravity = false;
    world.registry().emplace<hbn::RigidBody>(ground, groundBody);

    hbn::Collider groundCollider{};
    groundCollider.shape = hbn::ColliderShape::Box;
    groundCollider.size = {30.0f, 1.0f, 30.0f};
    world.registry().emplace<hbn::Collider>(ground, groundCollider);

    hbn::LocalTransform characterTransform{};
    characterTransform.position = {0.0f, 1.2f, 0.0f};
    characterTransform.scale = {1.0f, 1.0f, 1.0f};
    world.registry().emplace<hbn::LocalTransform>(character, characterTransform);

    hbn::CharacterController controller{};
    controller.radius = 0.4f;
    controller.height = 1.8f;
    controller.mass = 70.0f;
    controller.useGravity = true;
    world.registry().emplace<hbn::CharacterController>(character, controller);

    const hbn::Vec3 target{8.0f, 0.0f, 8.0f};
    const float deltaSeconds = 1.0f / 60.0f;
    float maxHeight = 0.0f;
    bool grounded = false;

    for (int step = 0; step < 240; ++step) {
        hbn::CharacterController& current = world.registry().get<hbn::CharacterController>(character);
        const hbn::Vec3 position = world.registry().get<hbn::LocalTransform>(character).position;
        if (distanceXZ(position, target) > 0.5f) {
            const float dx = target.x - position.x;
            const float dz = target.z - position.z;
            const float length = std::sqrt(dx * dx + dz * dz);
            current.velocity = {dx / length * 4.0f, 0.0f, dz / length * 4.0f};
        } else {
            current.velocity = {0.0f, 0.0f, 0.0f};
        }

        if (!physics.step(world, deltaSeconds, &error)) {
            return fail("physics step", error) ? 0 : 1;
        }

        const hbn::Vec3 after = world.registry().get<hbn::LocalTransform>(character).position;
        maxHeight = std::max(maxHeight, after.y);
        hbn::physics::CharacterState state;
        if (physics.characterState(characterId, state)) {
            grounded = state.grounded;
        }
    }

    const hbn::Vec3 finalPosition = world.registry().get<hbn::LocalTransform>(character).position;
    const float remaining = distanceXZ(finalPosition, target);
    std::printf("[ai0] character ok: final=(%.2f, %.2f, %.2f) remaining=%.2f grounded=%d\n",
                finalPosition.x, finalPosition.y, finalPosition.z, remaining, grounded ? 1 : 0);

    if (remaining > 1.0f) {
        return fail("did not reach target", {}) ? 0 : 1;
    }
    if (finalPosition.y < -0.25f || finalPosition.y > 2.5f || !grounded) {
        return fail("character is not grounded", {}) ? 0 : 1;
    }
    if (maxHeight > 3.0f) {
        return fail("character climbed unexpectedly", {}) ? 0 : 1;
    }

    physics.shutdown();
    std::printf("[ai0] CharacterController PASS\n");
    return 0;
}
