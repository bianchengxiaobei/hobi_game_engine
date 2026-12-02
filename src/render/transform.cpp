#include <hbn/render/transform.hpp>

#include <hbn/render/lod_system.hpp>
#include <hbn/render/world_transform.hpp>
#include <hbn/world/components.hpp>

#include <cmath>
#include <cstddef>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#if defined(HBN_HAS_HBG)
#include <hbn/components/render.hpp>
#endif

namespace hbn::render {
namespace {

bool fail(std::string* error, std::string message) {
    if (error != nullptr) {
        *error = std::move(message);
    }
    return false;
}

#if defined(HBN_HAS_HBG) || defined(HBN_HAS_HDRP)

Mat4 localMatrix(const LocalTransform& transform) {
    Quat rotation = transform.rotation;
    const float lengthSquared = rotation.x * rotation.x + rotation.y * rotation.y +
                                rotation.z * rotation.z + rotation.w * rotation.w;
    if (lengthSquared > 1.0e-12f) {
        const float inverseLength = 1.0f / std::sqrt(lengthSquared);
        rotation.x *= inverseLength;
        rotation.y *= inverseLength;
        rotation.z *= inverseLength;
        rotation.w *= inverseLength;
    } else {
        rotation = Quat::identity();
    }

    const float x = rotation.x;
    const float y = rotation.y;
    const float z = rotation.z;
    const float w = rotation.w;
    const float xx = x * x;
    const float yy = y * y;
    const float zz = z * z;
    const float xy = x * y;
    const float xz = x * z;
    const float yz = y * z;
    const float xw = x * w;
    const float yw = y * w;
    const float zw = z * w;

    Mat4 matrix = Mat4::identity();
    matrix.values[0] = (1.0f - 2.0f * (yy + zz)) * transform.scale.x;
    matrix.values[1] = (2.0f * (xy + zw)) * transform.scale.x;
    matrix.values[2] = (2.0f * (xz - yw)) * transform.scale.x;
    matrix.values[4] = (2.0f * (xy - zw)) * transform.scale.y;
    matrix.values[5] = (1.0f - 2.0f * (xx + zz)) * transform.scale.y;
    matrix.values[6] = (2.0f * (yz + xw)) * transform.scale.y;
    matrix.values[8] = (2.0f * (xz + yw)) * transform.scale.z;
    matrix.values[9] = (2.0f * (yz - xw)) * transform.scale.z;
    matrix.values[10] = (1.0f - 2.0f * (xx + yy)) * transform.scale.z;
    matrix.values[12] = transform.position.x;
    matrix.values[13] = transform.position.y;
    matrix.values[14] = transform.position.z;
    return matrix;
}

#endif

} // namespace

bool updateLocalToWorld(entt::registry& registry, std::string* error) {
#if !(defined(HBN_HAS_HBG) || defined(HBN_HAS_HDRP))
    (void)registry;
    return fail(error, "hbg renderer is unavailable");
#else
    const auto view = registry.view<const LocalTransform>();
    std::unordered_map<entt::entity, std::vector<entt::entity>> children;
    children.reserve(view.size());
    std::vector<entt::entity> roots;
    roots.reserve(view.size());

    for (const entt::entity entity : view) {
        const Parent* parent = registry.try_get<Parent>(entity);
        if (parent != nullptr && parent->value != entt::null && registry.valid(parent->value) &&
            registry.all_of<LocalTransform>(parent->value)) {
            children[parent->value].push_back(entity);
        } else {
            roots.push_back(entity);
        }
    }

    std::unordered_map<entt::entity, Mat4> matrices;
    matrices.reserve(view.size());
    std::vector<std::pair<entt::entity, Mat4>> stack;
    stack.reserve(view.size());
    for (const entt::entity root : roots) {
        stack.emplace_back(root, Mat4::identity());
        while (!stack.empty()) {
            const auto [entity, parentWorld] = stack.back();
            stack.pop_back();
            if (matrices.contains(entity)) {
                continue;
            }
            const Mat4 world = parentWorld * localMatrix(registry.get<LocalTransform>(entity));
            matrices.emplace(entity, world);
            const auto child = children.find(entity);
            if (child != children.end()) {
                for (const entt::entity childEntity : child->second) {
                    stack.emplace_back(childEntity, world);
                }
            }
        }
    }

    if (matrices.size() != view.size()) {
        return fail(error, "transform hierarchy contains a cycle");
    }

    for (const auto& [entity, matrix] : matrices) {
#if defined(HBN_HAS_HBG)
        components::LocalToWorld component;
#else
        WorldTransform component;
#endif
        component.value = matrix;
        registry.emplace_or_replace<std::decay_t<decltype(component)>>(entity, component);
    }
    LODSystem::update(registry);
    return true;
#endif
}

} // namespace hbn::render
