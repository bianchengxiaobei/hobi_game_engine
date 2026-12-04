#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>

#include <hbn/core/math.hpp>
#include <hbn/terrain/terrain_asset.hpp>
#include <hbn/terrain/terrain_service.hpp>

namespace hbn::terrain {

enum class TerrainBrushMode : std::uint8_t {
    Raise = 0,
    Lower,
    Smooth,
    Flatten,
    Slope,
    Splat,
};

struct TerrainBrushSettings {
    TerrainBrushMode mode = TerrainBrushMode::Raise;
    // Radius in world units.
    float radius = 8.0f;
    // Height brushes use world units per dab; Smooth uses [0, 1] lerp weight;
    // Splat uses [0, 1] weight per dab.
    float strength = 0.5f;
    // 0 = soft falloff, 1 = hard edge.
    float hardness = 0.25f;
    // World-space target height for Flatten and the anchor height for Slope.
    float targetHeight = 0.0f;
    // Slope plane angle and direction in degrees/radians.
    float slopeAngleDegrees = 0.0f;
    float slopeDirectionRadians = 0.0f;
    // Splat layer [0, kTerrainMaxLayers).
    std::uint8_t layer = 0;
};

struct TerrainEditorStats {
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    std::size_t strokes = 0;
    std::size_t redoStrokes = 0;
    bool dirty = false;
};

// Edits a loaded terrain chunk in place. Each stroke captures only the
// affected texel regions for height or splat data; undo/redo is stroke based
// and bounded to 200 strokes. The document writes raw heightmap/splat payloads
// back relative to the descriptor path without rewriting the descriptor.
class TerrainEditor {
  public:
    TerrainEditor();
    ~TerrainEditor();

    TerrainEditor(const TerrainEditor&) = delete;
    TerrainEditor& operator=(const TerrainEditor&) = delete;

    bool load(const std::filesystem::path& descriptorPath, Vec3 origin = {},
              std::string* error = nullptr);
    bool load(TerrainAsset asset, TerrainHeightfield heightfield, TerrainSplatMap splatMap,
              Vec3 origin, std::string* error = nullptr);
    bool save(const std::filesystem::path& descriptorPath, std::string* error = nullptr) const;
    bool applyTo(TerrainService& service, std::string* error = nullptr) const;

    void setBrush(TerrainBrushSettings brush) noexcept;
    const TerrainBrushSettings& brush() const noexcept;

    void beginStroke();
    void endStroke();
    // Edited in chunk-local space. Returns true when any texel changed.
    bool paint(float localX, float localZ);
    bool paintWorld(Vec3 worldPosition);

    bool undo();
    bool redo();
    bool canUndo() const noexcept;
    bool canRedo() const noexcept;
    void clearHistory() noexcept;

    const TerrainAsset& asset() const noexcept;
    const TerrainHeightfield& heightfield() const noexcept;
    const TerrainSplatMap& splatMap() const noexcept;
    Vec3 origin() const noexcept;
    const TerrainEditorStats& stats() const noexcept;
    bool dirty() const noexcept;

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace hbn::terrain
