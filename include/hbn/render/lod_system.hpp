#pragma once

#include <entt/entity/registry.hpp>

namespace hbn::render {

// Refreshes ECS-graphics LOD ranges and group reference points after world
// transforms have been updated. No-op when the ECS renderer is unavailable.
class LODSystem {
  public:
    static void update(entt::registry& registry) noexcept;
};

} // namespace hbn::render
