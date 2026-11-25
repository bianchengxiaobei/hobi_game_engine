#pragma once

#include <cstddef>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include <hbn/scene/scene_loader.hpp>
#include <hbn/scene/scene_settings.hpp>

namespace hbn {

class World;

namespace platform {
class IFileSystem;
}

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
    static bool save(const World& world, const SceneSettingsReferences& settings,
                     std::string_view path, platform::IFileSystem& files,
                     std::string* error = nullptr, SceneSaveStats* stats = nullptr);
};

} // namespace scene
} // namespace hbn
