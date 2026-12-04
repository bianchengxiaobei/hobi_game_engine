#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <string>

#include <hbn/core/math.hpp>

namespace hbn::render {

class RenderDevice;

struct TerrainSplatLayer {
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    // Tightly packed RGBA8 albedo.
    std::span<const std::uint8_t> albedo;
    // Optional tightly packed tangent-space RGBA8 normal map. Empty uses a flat
    // normal for this layer.
    std::span<const std::uint8_t> normal;
    float tiling = 1.0f;
};

struct TerrainSplatChunkDesc {
    std::span<const Vec3> positions;
    std::span<const Vec3> normals;
    std::span<const Vec2> uvs;
    std::span<const std::uint32_t> indices;
    std::uint32_t weightWidth = 0;
    std::uint32_t weightHeight = 0;
    // Tightly packed RGBA8 layer weights, normalized at sample time.
    std::span<const std::uint8_t> weights;
};

struct TerrainSplatStats {
    std::size_t chunks = 0;
    std::size_t drawCalls = 0;
    std::uint32_t lastVertexCount = 0;
    std::uint32_t lastIndexCount = 0;
};

// GPU overlay that draws terrain chunks with four tiled albedo/normal layers
// and an RGBA8 weight map through the external terrain pass of ecs-graphics and
// hdrp-bgfx. It intentionally runs after the standard terrain atlas meshes; the
// external pass uses the scene depth so equal-depth fragments replace atlas
// color while retaining the atlas depth/shadow contribution.
class TerrainSplatSink {
  public:
    virtual ~TerrainSplatSink() = default;

    TerrainSplatSink(const TerrainSplatSink&) = delete;
    TerrainSplatSink& operator=(const TerrainSplatSink&) = delete;

    virtual bool configure(std::span<const TerrainSplatLayer> layers,
                           std::string* error = nullptr) = 0;
    virtual void setLight(Vec3 direction, float ambient) noexcept = 0;
    virtual bool createChunk(std::uint64_t handle, const TerrainSplatChunkDesc& desc,
                             std::string* error = nullptr) = 0;
    virtual bool updateChunk(std::uint64_t handle, const TerrainSplatChunkDesc& desc,
                             std::string* error = nullptr) = 0;
    virtual void destroyChunk(std::uint64_t handle) noexcept = 0;
    virtual TerrainSplatStats stats() const noexcept = 0;

  protected:
    TerrainSplatSink() = default;
};

std::unique_ptr<TerrainSplatSink> makeTerrainSplatSink(RenderDevice& device,
                                                       std::string* error = nullptr);

} // namespace hbn::render
