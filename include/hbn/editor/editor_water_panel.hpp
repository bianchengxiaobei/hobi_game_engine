#pragma once

#include <cstddef>
#include <string>

#include <hbn/water/water_asset.hpp>

namespace hbn::editor {

// Editable view of one water sidecar. The panel owns the WaterAsset document;
// loading/saving performs schema validation and preserves the source path.
class EditorWaterPanel {
  public:
    EditorWaterPanel();
    ~EditorWaterPanel();

    bool create(std::string name = "Water");
    bool load(const std::string& path, std::string* error = nullptr);
    bool save(const std::string& path, std::string* error = nullptr);
    bool save(std::string* error = nullptr);

    bool addVolume(const std::string& name, Vec3 center, Vec3 extents, float surfaceHeight,
                   std::string* error = nullptr);
    bool removeSelected();
    bool select(std::size_t index);

    const hbn::water::WaterAsset& asset() const noexcept;
    const hbn::water::WaterVolume* selectedVolume() const noexcept;
    bool replaceSelected(const hbn::water::WaterVolume& volume, std::string* error = nullptr);

    std::size_t selected() const noexcept;
    std::size_t volumeCount() const noexcept;
    bool dirty() const noexcept;
    const std::string& path() const noexcept;

  private:
    hbn::water::WaterAsset asset_{};
    std::string path_;
    std::size_t selected_ = 0;
    bool dirty_ = false;
};

} // namespace hbn::editor
