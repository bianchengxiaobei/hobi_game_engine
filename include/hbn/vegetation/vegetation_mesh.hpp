#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include <hbn/asset/render_assets.hpp>
#include <hbn/vegetation/vegetation_placement.hpp>

namespace hbn::vegetation {

// Schema layers are limited per asset; the render system also accepts globally
// remapped layer indices when several cell assets share one prototype table.
inline constexpr std::uint32_t kVegetationMaxRenderLayers = 256;

struct VegetationPrototype {
    std::vector<asset::ProceduralVertex> vertices;
    std::vector<std::uint32_t> indices;
    // Empty falls back to the render system default material.
    asset::AssetGuid material{};
};

// Indexed by [layer][species]. Missing or empty entries are reported as an
// error by buildVegetationChunkMesh.
using VegetationPrototypeTable = std::vector<std::vector<VegetationPrototype>>;

struct VegetationChunkMesh {
    std::uint32_t lod = 0;
    std::uint32_t instanceStride = 1;
    std::size_t sourceInstances = 0;
    std::size_t emittedInstances = 0;
    std::vector<asset::ProceduralVertex> vertices;
    std::vector<std::uint32_t> indices;
};

// Merges transformed prototypes into one chunk mesh. Instance i is emitted
// when i % instanceStride == 0, so LOD n uses stride 1 << n.
bool buildVegetationChunkMesh(const VegetationChunk& chunk,
                              const VegetationPrototypeTable& prototypes, std::uint32_t lod,
                              std::uint32_t instanceStride, VegetationChunkMesh& out,
                              std::string* error = nullptr);

} // namespace hbn::vegetation
