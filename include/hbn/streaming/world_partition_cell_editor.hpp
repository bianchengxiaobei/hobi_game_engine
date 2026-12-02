#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <string_view>

#include <hbn/core/ids.hpp>
#include <hbn/scene/scene_settings.hpp>
#include <hbn/streaming/world_partition_panel.hpp>

namespace hbn {
class World;
}

namespace hbn::asset {
class AssetService;
}

namespace hbn::scene {
class SceneData;
}

namespace hbn::streaming {

// Opens one cell scene into an isolated World for editing. Unpackaged .hbns
// cells are read from disk; packaged .prca cells can be read through an
// AssetService and are saved to the sibling .hbns source path for a later cook.
class WorldPartitionCellEditor {
  public:
    WorldPartitionCellEditor() = default;
    ~WorldPartitionCellEditor() = default;

    WorldPartitionCellEditor(const WorldPartitionCellEditor&) = delete;
    WorldPartitionCellEditor& operator=(const WorldPartitionCellEditor&) = delete;

    // Resolves panel row.scene relative to worldDirectory. Packaged .prca
    // cells prefer a sibling .hbns source; otherwise `assets` is used to read
    // the cooked scene and Save writes the sibling .hbns source path.
    bool open(const WorldPartitionPanel& panel, std::uint16_t slot,
              std::string_view worldDirectory, std::string* error = nullptr,
              asset::AssetService* assets = nullptr);

    bool openBytes(std::span<const std::byte> bytes, std::uint16_t slot, std::string path,
                   std::string* error = nullptr);

    bool save(std::string* error = nullptr);

    void close() noexcept;
    bool editing() const noexcept { return editing_; }
    bool packaged() const noexcept { return packaged_; }
    std::uint16_t slot() const noexcept { return slot_; }
    const std::string& path() const noexcept { return path_; }
    PersistentId root() const noexcept { return root_; }
    World* world() noexcept;
    const World* world() const noexcept;

  private:
    bool openDocument(const scene::SceneData& document, std::uint16_t slot, std::string path,
                      bool packaged, std::string* error);

    std::unique_ptr<World> world_;
    scene::SceneSettingsReferences settings_{};
    PersistentId root_{};
    std::string path_;
    std::uint16_t slot_ = 0;
    bool editing_ = false;
    bool packaged_ = false;
};

} // namespace hbn::streaming
