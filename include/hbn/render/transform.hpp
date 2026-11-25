#pragma once

#include <string>

#include <entt/entt.hpp>

namespace hbn::render {

bool updateLocalToWorld(entt::registry& registry, std::string* error = nullptr);

} // namespace hbn::render
