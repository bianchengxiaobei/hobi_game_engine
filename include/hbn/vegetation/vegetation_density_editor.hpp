#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

#include <hbn/vegetation/vegetation_asset.hpp>

namespace hbn::vegetation {

struct VegetationBrushSettings {
    // Radius in density texels.
    float radius = 8.0f;
    float strength = 0.5f;
    // 0 = soft falloff, 1 = hard edge.
    float hardness = 0.25f;
    float density = 1.0f;
};

struct VegetationDensityEditorStats {
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    float min = 0.0f;
    float max = 0.0f;
    float mean = 0.0f;
    std::size_t paintedTexels = 0;
    bool dirty = false;
};

// Edits one density layer in-place with a soft circular brush. The document
// keeps undo/redo snapshots and writes the raw R8/RGBA8 payload back to disk.
class VegetationDensityEditor {
  public:
    VegetationDensityEditor();
    ~VegetationDensityEditor();

    VegetationDensityEditor(const VegetationDensityEditor&) = delete;
    VegetationDensityEditor& operator=(const VegetationDensityEditor&) = delete;

    // Loads a local .hbnveg and its layer density payload. The payload size must
    // match width * height * channels for the declared format.
    bool load(const std::filesystem::path& descriptorPath, std::size_t layerIndex,
              std::uint32_t width, std::uint32_t height, std::string* error = nullptr);
    bool loadDensity(VegetationDensity density, std::string name = {});
    bool save(const std::filesystem::path& path, std::string* error = nullptr);

    void setBrush(VegetationBrushSettings brush) noexcept;
    const VegetationBrushSettings& brush() const noexcept;

    void beginStroke();
    void endStroke();
    // Normalized cell coordinates. Returns true when any texel changed.
    bool paint(float u, float v);
    bool erase(float u, float v);
    bool paintWorld(float x, float z, Vec2 cellOrigin, float cellExtent, bool erase = false);

    bool undo();
    bool redo();
    bool canUndo() const noexcept;
    bool canRedo() const noexcept;

    const VegetationDensity& density() const noexcept;
    const VegetationDensityEditorStats& stats() const noexcept;
    bool dirty() const noexcept;
    const std::string& name() const noexcept;

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace hbn::vegetation
