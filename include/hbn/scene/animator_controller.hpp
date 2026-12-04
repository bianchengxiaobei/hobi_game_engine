#pragma once

#include <hbn/scene/components.hpp>

#include <string>
#include <string_view>
#include <vector>

namespace hbn::scene {

struct AnimatorControllerAsset {
    std::vector<asset::AssetGuid> clips;
    AnimationGraph graph;
};

// Parses a version 1 `.animator.json` payload. Clip references are resolved to
// the asset GUID table in the same document; state and parameter names are
// resolved to indices.
bool parseAnimatorController(std::string_view json, AnimatorControllerAsset& out,
                             std::string* error = nullptr);

// Serializes the editable controller asset back to the version 1 JSON shape.
// Runtime-only graph fields (currentState/time/parameter values) are omitted.
bool serializeAnimatorController(const AnimatorControllerAsset& controller, std::string& out,
                                 std::string* error = nullptr);

} // namespace hbn::scene
