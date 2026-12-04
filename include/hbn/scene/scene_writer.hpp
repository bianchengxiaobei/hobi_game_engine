#pragma once

#include <cstddef>
#include <cstdint>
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
    // Writes only entities whose PersistentId belongs to cellSlot and strips
    // the cell prefix from their ids. References to entities outside the cell
    // are rejected unless allowExternalReferences is true, in which case their
    // slot-prefixed ids are preserved for a co-resident cell.
    static bool writeCell(const World& world, std::uint16_t cellSlot,
                          const SceneSettingsReferences& settings, SceneData& out,
                          std::string* error = nullptr, SceneSaveStats* stats = nullptr,
                          bool allowExternalReferences = false);
    static bool encode(const SceneData& scene, std::vector<std::byte>& out,
                       std::string* error = nullptr);
    // Encodes the scene as a Parcel SceneAsset payload suitable for cooked
    // assets. Engine-only scene metadata (prefab sources and VFX emitters) is
    // not represented in a Parcel SceneAsset.
    static bool encodeAsset(const SceneData& scene, std::string_view name,
                            std::vector<std::byte>& out, std::string* error = nullptr);
    // Encodes engine-only metadata that is not part of a Parcel SceneAsset:
    // prefab sources, VFX emitters, material property blocks, animation blend
    // trees/IK/LOD, spring bones, and video players. The result is empty when the
    // scene has none of those records.
    static bool encodeMetadata(const SceneData& scene, std::vector<std::byte>& out,
                               std::string* error = nullptr);
    static bool save(const World& world, const SceneSettingsReferences& settings,
                     std::string_view path, platform::IFileSystem& files,
                     std::string* error = nullptr, SceneSaveStats* stats = nullptr);
    static bool saveCell(const World& world, std::uint16_t cellSlot,
                         const SceneSettingsReferences& settings, std::string_view path,
                         platform::IFileSystem& files, std::string* error = nullptr,
                         SceneSaveStats* stats = nullptr);
};

} // namespace scene
} // namespace hbn
