#pragma once

#include <cstddef>
#include <span>
#include <string>
#include <vector>

#include <hbn/scene/scene_loader.hpp>
#include <hbn/scene/scene_settings.hpp>

namespace hbn {

class World;

namespace scene {

struct SceneSaveStats {
    std::size_t entities = 0;
    std::size_t components = 0;
};

class SceneWriter {
  public:
    static bool write(const World& world, const SceneSettingsReferences& settings, SceneData& out,
                      std::string* error = nullptr, SceneSaveStats* stats = nullptr);
    static bool encode(const SceneData& scene, std::vector<std::byte>& out,
                       std::string* error = nullptr);
};

} // namespace scene
} // namespace hbn
