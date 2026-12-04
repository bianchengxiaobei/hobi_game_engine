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

// Renderer-neutral LOD dither fade. The ECS bridge mirrors this value into the
// backend's per-instance LOD fade property; other backends may ignore it.
struct RenderLodFade {
    Vec4 value{1.0f, 1.0f, 0.0f, 0.0f};
};

} // namespace hbn
