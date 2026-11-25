#pragma once

#include <entt/entity/entity.hpp>

#include <hbn/core/math.hpp>

namespace hbn {

struct Parent {
    entt::entity value = entt::null;
};

struct LocalTransform {
    Vec3 position{};
    Quat rotation{};
    Vec3 scale{1.0f, 1.0f, 1.0f};
};

} // namespace hbn
