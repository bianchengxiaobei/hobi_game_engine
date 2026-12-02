#pragma once

#include <string>

#include <hbn/scene/scene_settings.hpp>

namespace hbn::render {
class RenderDevice;
}

namespace hbn::scene {

bool applySceneSettings(hbn::render::RenderDevice& device, const SceneSettings& settings,
                        std::string* error = nullptr);

} // namespace hbn::scene