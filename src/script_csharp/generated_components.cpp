#include "generated_components.hpp"

#include <hbn/scene/ai_components.hpp>
#include <hbn/scene/components.hpp>
#include <hbn/world/components.hpp>

#include <hbn/world/world.hpp>

#include <algorithm>
#include <cstring>
#include <type_traits>

namespace hbn::script::generated {
namespace {

template <typename T> constexpr void validateComponentType() {
    static_assert(std::is_trivially_copyable_v<T>);
    static_assert(std::is_standard_layout_v<T>);
}

template <typename T> int componentHasImpl(hbn::World& world, const std::uint64_t entity) {
    validateComponentType<T>();
    const entt::entity handle = world.lookup(hbn::PersistentId(entity));
    return handle != entt::null && world.registry().try_get<T>(handle) != nullptr ? 1 : 0;
}

template <typename T>
int componentHasNonPodImpl(hbn::World& world, const std::uint64_t entity) {
    const entt::entity handle = world.lookup(hbn::PersistentId(entity));
    return handle != entt::null && world.registry().try_get<T>(handle) != nullptr ? 1 : 0;
}

template <typename T>
int componentGetImpl(hbn::World& world, const std::uint64_t entity, void* data,
                     const std::size_t capacity) {
    validateComponentType<T>();
    if (data == nullptr || capacity != sizeof(T)) {
        return 0;
    }
    const entt::entity handle = world.lookup(hbn::PersistentId(entity));
    if (handle == entt::null) {
        return 0;
    }
    const auto* component = world.registry().try_get<T>(handle);
    if (component == nullptr) {
        return 0;
    }
    std::memcpy(data, component, sizeof(T));
    return 1;
}

template <typename T>
int componentSetImpl(hbn::World& world, const std::uint64_t entity, const void* data,
                     const std::size_t capacity) {
    validateComponentType<T>();
    if (data == nullptr || capacity != sizeof(T)) {
        return 0;
    }
    const entt::entity handle = world.lookup(hbn::PersistentId(entity));
    if (handle == entt::null) {
        return 0;
    }
    auto* component = world.registry().try_get<T>(handle);
    if (component == nullptr) {
        return 0;
    }
    std::memcpy(component, data, sizeof(T));
    return 1;
}

template <typename T>
int componentAddImpl(hbn::World& world, const std::uint64_t entity, const void* data,
                     const std::size_t capacity) {
    validateComponentType<T>();
    const hbn::PersistentId id(entity);
    if (!id.valid() || data == nullptr || capacity != sizeof(T)) {
        return 0;
    }
    T value;
    std::memcpy(&value, data, sizeof(T));
    world.commands().withComponent(
        id, [value](entt::registry& registry, const entt::entity handle) {
            registry.emplace_or_replace<T>(handle, value);
        });
    return 1;
}

template <typename T>
int componentRemoveImpl(hbn::World& world, const std::uint64_t entity) {
    validateComponentType<T>();
    const hbn::PersistentId id(entity);
    if (!id.valid()) {
        return 0;
    }
    world.commands().withComponent(
        id, [](entt::registry& registry, const entt::entity handle) {
            registry.remove<T>(handle);
        });
    return 1;
}

template <typename T> std::size_t componentCountImpl(hbn::World& world) {
    std::size_t count = 0;
    for (const entt::entity handle :
         world.registry().view<const T, const hbn::PersistentId>()) {
        (void)handle;
        ++count;
    }
    return count;
}

template <typename T>
std::size_t componentQueryImpl(hbn::World& world, std::uint64_t* outEntities,
                              const std::size_t capacity) {
    std::size_t total = 0;
    std::size_t written = 0;
    for (const entt::entity handle :
         world.registry().view<const T, const hbn::PersistentId>()) {
        if (written < capacity && outEntities != nullptr) {
            const auto& id = world.registry().get<const hbn::PersistentId>(handle);
            outEntities[written++] = id.value;
        }
        ++total;
    }
    return total;
}

struct Collider2DBridge {
    Collider2DShape shape;
    Vec2 size;
    float radius;
    Vec2 offset;
    std::int32_t pointCount;
    Vec2 points[256];
    std::uint8_t trigger;
    std::uint8_t enabled;
    float friction;
    float restitution;
    std::uint32_t layer;
    std::uint32_t mask;
    std::uint8_t oneWay;
};

struct WheeledVehicle2DBridge {
    std::int32_t wheelCount;
    std::uint64_t wheelIds[32];
    float wheelData[448];
    float motorSpeed;
    std::uint8_t enabled;
};

int componentGetCollider2D(hbn::World& world, const std::uint64_t entity,
                             void* data, const std::size_t capacity) {
    if (data == nullptr || capacity != sizeof(Collider2DBridge)) {
        return 0;
    }
    const entt::entity handle = world.lookup(hbn::PersistentId(entity));
    if (handle == entt::null) {
        return 0;
    }
    const auto* component = world.registry().try_get<hbn::Collider2D>(handle);
    if (component == nullptr) {
        return 0;
    }
    Collider2DBridge out{};
    out.shape = component->shape;
    out.size = component->size;
    out.radius = component->radius;
    out.offset = component->offset;
    out.trigger = static_cast<std::uint8_t>(component->trigger ? 1 : 0);
    out.enabled = static_cast<std::uint8_t>(component->enabled ? 1 : 0);
    out.friction = component->friction;
    out.restitution = component->restitution;
    out.layer = component->layer;
    out.mask = component->mask;
    out.oneWay = static_cast<std::uint8_t>(component->oneWay ? 1 : 0);
    out.pointCount = static_cast<std::int32_t>(
        std::min<std::size_t>(component->points.size(), 256U));
    std::copy_n(component->points.begin(),
                static_cast<std::size_t>(out.pointCount), out.points);
    std::memcpy(data, &out, sizeof(out));
    return 1;
}

int componentSetCollider2D(hbn::World& world, const std::uint64_t entity,
                             const void* data, const std::size_t capacity) {
    if (data == nullptr || capacity != sizeof(Collider2DBridge)) {
        return 0;
    }
    const entt::entity handle = world.lookup(hbn::PersistentId(entity));
    if (handle == entt::null) {
        return 0;
    }
    auto* component = world.registry().try_get<hbn::Collider2D>(handle);
    if (component == nullptr) {
        return 0;
    }
    Collider2DBridge in{};
    std::memcpy(&in, data, sizeof(in));
    const std::int32_t pointCount = std::clamp(in.pointCount, 0, 256);
    component->shape = in.shape;
    component->size = in.size;
    component->radius = in.radius;
    component->offset = in.offset;
    component->trigger = in.trigger != 0;
    component->enabled = in.enabled != 0;
    component->friction = in.friction;
    component->restitution = in.restitution;
    component->layer = in.layer;
    component->mask = in.mask;
    component->oneWay = in.oneWay != 0;
    component->points.assign(in.points,
                                        in.points + pointCount);
    return 1;
}

int componentGetWheeledVehicle2D(hbn::World& world, const std::uint64_t entity,
                             void* data, const std::size_t capacity) {
    if (data == nullptr || capacity != sizeof(WheeledVehicle2DBridge)) {
        return 0;
    }
    const entt::entity handle = world.lookup(hbn::PersistentId(entity));
    if (handle == entt::null) {
        return 0;
    }
    const auto* component = world.registry().try_get<hbn::WheeledVehicle2D>(handle);
    if (component == nullptr) {
        return 0;
    }
    WheeledVehicle2DBridge out{};
    const std::size_t count =
        std::min<std::size_t>(component->wheels.size(), 32U);
    out.wheelCount = static_cast<std::int32_t>(count);
    for (std::size_t index = 0; index < count; ++index) {
        const auto& wheel = component->wheels[index];
        out.wheelIds[index] = wheel.wheel.value;
        float* values = out.wheelData + index * 14U;
        values[0] = wheel.anchorA.x;
        values[1] = wheel.anchorA.y;
        values[2] = wheel.anchorB.x;
        values[3] = wheel.anchorB.y;
        values[4] = wheel.axis.x;
        values[5] = wheel.axis.y;
        values[6] = wheel.frequency;
        values[7] = wheel.damping;
        values[8] = wheel.enableLimit ? 1.0F : 0.0F;
        values[9] = wheel.minLimit;
        values[10] = wheel.maxLimit;
        values[11] = wheel.enableMotor ? 1.0F : 0.0F;
        values[12] = wheel.maxMotorTorque;
        values[13] = wheel.drive ? 1.0F : 0.0F;
    }
    out.motorSpeed = component->motorSpeed;
    out.enabled = static_cast<std::uint8_t>(component->enabled ? 1 : 0);
    std::memcpy(data, &out, sizeof(out));
    return 1;
}

int componentSetWheeledVehicle2D(hbn::World& world, const std::uint64_t entity,
                             const void* data, const std::size_t capacity) {
    if (data == nullptr || capacity != sizeof(WheeledVehicle2DBridge)) {
        return 0;
    }
    const entt::entity handle = world.lookup(hbn::PersistentId(entity));
    if (handle == entt::null) {
        return 0;
    }
    auto* component = world.registry().try_get<hbn::WheeledVehicle2D>(handle);
    if (component == nullptr) {
        return 0;
    }
    WheeledVehicle2DBridge in{};
    std::memcpy(&in, data, sizeof(in));
    const std::size_t count = static_cast<std::size_t>(
        std::clamp(in.wheelCount, 0, 32));
    component->wheels.resize(count);
    for (std::size_t index = 0; index < count; ++index) {
        auto& wheel = component->wheels[index];
        const float* values = in.wheelData + index * 14U;
        wheel.wheel = hbn::PersistentId(in.wheelIds[index]);
        wheel.anchorA = {values[0], values[1]};
        wheel.anchorB = {values[2], values[3]};
        wheel.axis = {values[4], values[5]};
        wheel.frequency = values[6];
        wheel.damping = values[7];
        wheel.enableLimit = values[8] != 0.0F;
        wheel.minLimit = values[9];
        wheel.maxLimit = values[10];
        wheel.enableMotor = values[11] != 0.0F;
        wheel.maxMotorTorque = values[12];
        wheel.drive = values[13] != 0.0F;
    }
    component->motorSpeed = in.motorSpeed;
    component->enabled = in.enabled != 0;
    return 1;
}

} // namespace

int componentHas(hbn::World& world, const std::uint64_t entity, const ComponentType type) {
    switch (type) {
    case ComponentType::LocalTransform:
        return componentHasImpl<hbn::LocalTransform>(world, entity);
    case ComponentType::Layer:
        return componentHasImpl<hbn::Layer>(world, entity);
    case ComponentType::Camera:
        return componentHasImpl<hbn::Camera>(world, entity);
    case ComponentType::SpriteRenderer:
        return componentHasImpl<hbn::SpriteRenderer>(world, entity);
    case ComponentType::NavAgent:
        return componentHasImpl<hbn::NavAgent>(world, entity);
    case ComponentType::NavMeshVolume:
        return componentHasImpl<hbn::NavMeshVolume>(world, entity);
    case ComponentType::SpriteMask:
        return componentHasImpl<hbn::SpriteMask>(world, entity);
    case ComponentType::RigidBody2D:
        return componentHasImpl<hbn::RigidBody2D>(world, entity);
    case ComponentType::Collider2D:
        return componentHasNonPodImpl<hbn::Collider2D>(world, entity);
    case ComponentType::Joint2D:
        return componentHasImpl<hbn::Joint2D>(world, entity);
    case ComponentType::WheeledVehicle2D:
        return componentHasNonPodImpl<hbn::WheeledVehicle2D>(world, entity);
    }
    return 0;
}

int componentGet(hbn::World& world, const std::uint64_t entity, const ComponentType type,
                 void* data, const std::size_t capacity) {
    switch (type) {
    case ComponentType::LocalTransform:
        return componentGetImpl<hbn::LocalTransform>(world, entity, data, capacity);
    case ComponentType::Layer:
        return componentGetImpl<hbn::Layer>(world, entity, data, capacity);
    case ComponentType::Camera:
        return componentGetImpl<hbn::Camera>(world, entity, data, capacity);
    case ComponentType::SpriteRenderer:
        return componentGetImpl<hbn::SpriteRenderer>(world, entity, data, capacity);
    case ComponentType::NavAgent:
        return componentGetImpl<hbn::NavAgent>(world, entity, data, capacity);
    case ComponentType::NavMeshVolume:
        return componentGetImpl<hbn::NavMeshVolume>(world, entity, data, capacity);
    case ComponentType::SpriteMask:
        return componentGetImpl<hbn::SpriteMask>(world, entity, data, capacity);
    case ComponentType::RigidBody2D:
        return componentGetImpl<hbn::RigidBody2D>(world, entity, data, capacity);
    case ComponentType::Collider2D:
        return componentGetCollider2D(world, entity, data, capacity);
    case ComponentType::Joint2D:
        return componentGetImpl<hbn::Joint2D>(world, entity, data, capacity);
    case ComponentType::WheeledVehicle2D:
        return componentGetWheeledVehicle2D(world, entity, data, capacity);
    }
    return 0;
}

int componentSet(hbn::World& world, const std::uint64_t entity, const ComponentType type,
                 const void* data, const std::size_t capacity) {
    switch (type) {
    case ComponentType::LocalTransform:
        return componentSetImpl<hbn::LocalTransform>(world, entity, data, capacity);
    case ComponentType::Layer:
        return componentSetImpl<hbn::Layer>(world, entity, data, capacity);
    case ComponentType::Camera:
        return componentSetImpl<hbn::Camera>(world, entity, data, capacity);
    case ComponentType::SpriteRenderer:
        return componentSetImpl<hbn::SpriteRenderer>(world, entity, data, capacity);
    case ComponentType::NavAgent:
        return componentSetImpl<hbn::NavAgent>(world, entity, data, capacity);
    case ComponentType::NavMeshVolume:
        return componentSetImpl<hbn::NavMeshVolume>(world, entity, data, capacity);
    case ComponentType::SpriteMask:
        return componentSetImpl<hbn::SpriteMask>(world, entity, data, capacity);
    case ComponentType::RigidBody2D:
        return componentSetImpl<hbn::RigidBody2D>(world, entity, data, capacity);
    case ComponentType::Collider2D:
        return componentSetCollider2D(world, entity, data, capacity);
    case ComponentType::Joint2D:
        return componentSetImpl<hbn::Joint2D>(world, entity, data, capacity);
    case ComponentType::WheeledVehicle2D:
        return componentSetWheeledVehicle2D(world, entity, data, capacity);
    }
    return 0;
}

int componentAdd(hbn::World& world, const std::uint64_t entity, const ComponentType type,
                 const void* data, const std::size_t capacity) {
    switch (type) {
    case ComponentType::LocalTransform:
        return componentAddImpl<hbn::LocalTransform>(world, entity, data, capacity);
    case ComponentType::Layer:
        return componentAddImpl<hbn::Layer>(world, entity, data, capacity);
    case ComponentType::Camera:
        return componentAddImpl<hbn::Camera>(world, entity, data, capacity);
    case ComponentType::SpriteRenderer:
        return componentAddImpl<hbn::SpriteRenderer>(world, entity, data, capacity);
    case ComponentType::NavAgent:
        return componentAddImpl<hbn::NavAgent>(world, entity, data, capacity);
    case ComponentType::NavMeshVolume:
        return componentAddImpl<hbn::NavMeshVolume>(world, entity, data, capacity);
    case ComponentType::SpriteMask:
        return componentAddImpl<hbn::SpriteMask>(world, entity, data, capacity);
    case ComponentType::RigidBody2D:
        return componentAddImpl<hbn::RigidBody2D>(world, entity, data, capacity);
    case ComponentType::Collider2D:
        return 0;
    case ComponentType::Joint2D:
        return componentAddImpl<hbn::Joint2D>(world, entity, data, capacity);
    case ComponentType::WheeledVehicle2D:
        return 0;
    }
    return 0;
}

int componentRemove(hbn::World& world, const std::uint64_t entity, const ComponentType type) {
    switch (type) {
    case ComponentType::LocalTransform:
        return componentRemoveImpl<hbn::LocalTransform>(world, entity);
    case ComponentType::Layer:
        return componentRemoveImpl<hbn::Layer>(world, entity);
    case ComponentType::Camera:
        return componentRemoveImpl<hbn::Camera>(world, entity);
    case ComponentType::SpriteRenderer:
        return componentRemoveImpl<hbn::SpriteRenderer>(world, entity);
    case ComponentType::NavAgent:
        return componentRemoveImpl<hbn::NavAgent>(world, entity);
    case ComponentType::NavMeshVolume:
        return componentRemoveImpl<hbn::NavMeshVolume>(world, entity);
    case ComponentType::SpriteMask:
        return componentRemoveImpl<hbn::SpriteMask>(world, entity);
    case ComponentType::RigidBody2D:
        return componentRemoveImpl<hbn::RigidBody2D>(world, entity);
    case ComponentType::Collider2D:
        return 0;
    case ComponentType::Joint2D:
        return componentRemoveImpl<hbn::Joint2D>(world, entity);
    case ComponentType::WheeledVehicle2D:
        return 0;
    }
    return 0;
}

std::size_t componentCount(hbn::World& world, const ComponentType type) {
    switch (type) {
    case ComponentType::LocalTransform:
        return componentCountImpl<hbn::LocalTransform>(world);
    case ComponentType::Layer:
        return componentCountImpl<hbn::Layer>(world);
    case ComponentType::Camera:
        return componentCountImpl<hbn::Camera>(world);
    case ComponentType::SpriteRenderer:
        return componentCountImpl<hbn::SpriteRenderer>(world);
    case ComponentType::NavAgent:
        return componentCountImpl<hbn::NavAgent>(world);
    case ComponentType::NavMeshVolume:
        return componentCountImpl<hbn::NavMeshVolume>(world);
    case ComponentType::SpriteMask:
        return componentCountImpl<hbn::SpriteMask>(world);
    case ComponentType::RigidBody2D:
        return componentCountImpl<hbn::RigidBody2D>(world);
    case ComponentType::Collider2D:
        return componentCountImpl<hbn::Collider2D>(world);
    case ComponentType::Joint2D:
        return componentCountImpl<hbn::Joint2D>(world);
    case ComponentType::WheeledVehicle2D:
        return componentCountImpl<hbn::WheeledVehicle2D>(world);
    }
    return 0;
}

std::size_t componentQuery(hbn::World& world, const ComponentType type,
                          std::uint64_t* outEntities, const std::size_t capacity) {
    switch (type) {
    case ComponentType::LocalTransform:
        return componentQueryImpl<hbn::LocalTransform>(world, outEntities, capacity);
    case ComponentType::Layer:
        return componentQueryImpl<hbn::Layer>(world, outEntities, capacity);
    case ComponentType::Camera:
        return componentQueryImpl<hbn::Camera>(world, outEntities, capacity);
    case ComponentType::SpriteRenderer:
        return componentQueryImpl<hbn::SpriteRenderer>(world, outEntities, capacity);
    case ComponentType::NavAgent:
        return componentQueryImpl<hbn::NavAgent>(world, outEntities, capacity);
    case ComponentType::NavMeshVolume:
        return componentQueryImpl<hbn::NavMeshVolume>(world, outEntities, capacity);
    case ComponentType::SpriteMask:
        return componentQueryImpl<hbn::SpriteMask>(world, outEntities, capacity);
    case ComponentType::RigidBody2D:
        return componentQueryImpl<hbn::RigidBody2D>(world, outEntities, capacity);
    case ComponentType::Collider2D:
        return componentQueryImpl<hbn::Collider2D>(world, outEntities, capacity);
    case ComponentType::Joint2D:
        return componentQueryImpl<hbn::Joint2D>(world, outEntities, capacity);
    case ComponentType::WheeledVehicle2D:
        return componentQueryImpl<hbn::WheeledVehicle2D>(world, outEntities, capacity);
    }
    return 0;
}

} // namespace hbn::script::generated
