#pragma once

#include <hbn/animation/humanoid.hpp>

#include <string>
#include <string_view>

namespace hbn::scene {

// Parses a version 1 `.avatar.json` payload. Bone names are resolved later by
// hbn::animation::buildHumanoidAvatar against the target skeleton.
bool parseHumanoidAvatar(std::string_view json, animation::HumanoidAvatarDesc& out,
                         std::string* error = nullptr);

} // namespace hbn::scene
