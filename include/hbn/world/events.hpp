#pragma once

#include <entt/entity/entity.hpp>

#include <hbn/core/ids.hpp>

namespace hbn {

struct EntityCreated {
    entt::entity entity = entt::null;
    PersistentId id;
};

struct EntityDestroyed {
    entt::entity entity = entt::null;
    PersistentId id;
};

} // namespace hbn
