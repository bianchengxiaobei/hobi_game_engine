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
    component->points.assign(in.points,
                                        in.points + pointCount);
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
    }
    return 0;
}

} // namespace hbn::script::generated
