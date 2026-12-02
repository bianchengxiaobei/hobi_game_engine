#include <hbn/terrain/terrain_chunk.hpp>

#include <algorithm>
#include <cmath>
#include <utility>

#include <hbn/core/jobs.hpp>

namespace hbn::terrain {
namespace {

bool fail(std::string* error, std::string message) {
    if (error != nullptr) {
        *error = std::move(message);
    }
    return false;
}

Vec3 normalized(Vec3 value) noexcept {
    const float length = std::sqrt(value.x * value.x + value.y * value.y + value.z * value.z);
    if (length <= 1.0e-8f) {
        return Vec3{0.0f, 1.0f, 0.0f};
    }
    return Vec3{value.x / length, value.y / length, value.z / length};
}

} // namespace

bool buildTerrainChunkMesh(const TerrainHeightfield& heightfield, const TerrainChunkBuildDesc& desc,
                           TerrainChunkMesh& out, std::string* error) {
    if (desc.lod >= kTerrainLodLevels) {
        return fail(error, "terrain lod is out of range");
    }
    if (!(desc.chunkSize > 0.0f) || !(desc.heightScale > 0.0f) || desc.skirtDepth < 0.0f) {
        return fail(error, "terrain chunk dimensions are invalid");
    }
    if (heightfield.resolution < 2 ||
        heightfield.heights.size() !=
            static_cast<std::size_t>(heightfield.resolution) * heightfield.resolution) {
        return fail(error, "terrain heightfield is invalid");
    }

    const std::uint32_t stride = 1U << desc.lod;
    const std::uint32_t cells = heightfield.resolution - 1;
    if (cells % stride != 0) {
        return fail(error, "terrain lod stride does not divide the heightfield");
    }
    const std::uint32_t quads = cells / stride;
    const std::uint32_t grid = quads + 1;
    const std::size_t vertexCount = static_cast<std::size_t>(grid) * static_cast<std::size_t>(grid);
    const std::size_t indexCount =
        static_cast<std::size_t>(quads) * static_cast<std::size_t>(quads) * 6;

    TerrainChunkMesh result;
    result.lod = desc.lod;
    result.stride = stride;
    result.gridResolution = grid;
    result.chunkSize = desc.chunkSize;
    result.skirtDepth = desc.skirtDepth;
    result.vertices.resize(vertexCount);
    result.indices.resize(indexCount);
    result.vertices.reserve(vertexCount + static_cast<std::size_t>(quads) * 8);
    result.indices.reserve(indexCount + static_cast<std::size_t>(quads) * 24);

    const float invSamples = 1.0f / static_cast<float>(cells);
    const auto heightAt = [&heightfield, &desc](const float u, const float v) {
        return heightfield.sample(u, v) * desc.heightScale;
    };
    const auto indexAt = [grid](const std::uint32_t x, const std::uint32_t z) {
        return static_cast<std::uint32_t>(static_cast<std::size_t>(z) * grid + x);
    };

    jobs::parallelFor(
        static_cast<std::size_t>(grid), 0, [&](const std::size_t begin, const std::size_t end) {
            for (std::size_t z = begin; z < end; ++z) {
                const auto row = static_cast<std::uint32_t>(z);
                const float v = static_cast<float>(row * stride) * invSamples;
                const std::size_t rowBegin = z * static_cast<std::size_t>(grid);
                for (std::uint32_t x = 0; x < grid; ++x) {
                    const float u = static_cast<float>(x * stride) * invSamples;
                    const float height = heightAt(u, v);

                    const float u0 = std::max(0.0f, u - invSamples);
                    const float u1 = std::min(1.0f, u + invSamples);
                    const float v0 = std::max(0.0f, v - invSamples);
                    const float v1 = std::min(1.0f, v + invSamples);
                    const float dx = (u1 - u0) * desc.chunkSize;
                    const float dz = (v1 - v0) * desc.chunkSize;
                    const float dhdx = dx > 0.0f ? (heightAt(u1, v) - heightAt(u0, v)) / dx : 0.0f;
                    const float dhdz = dz > 0.0f ? (heightAt(u, v1) - heightAt(u, v0)) / dz : 0.0f;

                    TerrainVertex vertex;
                    vertex.position =
                        Vec3{desc.origin.x + u * desc.chunkSize, desc.origin.y + height,
                             desc.origin.z + v * desc.chunkSize};
                    vertex.normal = normalized(Vec3{-dhdx, 1.0f, -dhdz});
                    vertex.uv = Vec2{u, v};
                    result.vertices[rowBegin + x] = vertex;
                }
            }
        });

    jobs::parallelFor(
        static_cast<std::size_t>(quads), 0, [&](const std::size_t begin, const std::size_t end) {
            for (std::size_t z = begin; z < end; ++z) {
                const auto row = static_cast<std::uint32_t>(z);
                for (std::uint32_t x = 0; x < quads; ++x) {
                    const std::uint32_t a = indexAt(x, row);
                    const std::uint32_t b = indexAt(x, row + 1);
                    const std::uint32_t c = indexAt(x + 1, row);
                    const std::uint32_t d = indexAt(x + 1, row + 1);
                    const std::size_t base = (z * static_cast<std::size_t>(quads) + x) * 6;
                    result.indices[base] = a;
                    result.indices[base + 1] = b;
                    result.indices[base + 2] = c;
                    result.indices[base + 3] = c;
                    result.indices[base + 4] = b;
                    result.indices[base + 5] = d;
                }
            }
        });

    if (desc.skirtDepth > 0.0f) {
        const auto addSkirtEdge = [&result, &desc](const std::uint32_t a, const std::uint32_t b) {
            const Vec3 topA = result.vertices[a].position;
            const Vec3 topB = result.vertices[b].position;
            const Vec3 edge{topB.x - topA.x, 0.0f, topB.z - topA.z};
            Vec3 normal = normalized(Vec3{edge.z, 0.0f, -edge.x});
            if (normal.y != 0.0f) {
                normal = Vec3{0.0f, 1.0f, 0.0f};
            }

            TerrainVertex bottomA;
            bottomA.position = Vec3{topA.x, topA.y - desc.skirtDepth, topA.z};
            bottomA.normal = normal;
            bottomA.uv = result.vertices[a].uv;
            TerrainVertex bottomB;
            bottomB.position = Vec3{topB.x, topB.y - desc.skirtDepth, topB.z};
            bottomB.normal = normal;
            bottomB.uv = result.vertices[b].uv;

            const auto base = static_cast<std::uint32_t>(result.vertices.size());
            result.vertices.push_back(bottomA);
            result.vertices.push_back(bottomB);
            result.indices.push_back(a);
            result.indices.push_back(b);
            result.indices.push_back(base);
            result.indices.push_back(b);
            result.indices.push_back(base + 1);
            result.indices.push_back(base);
        };

        for (std::uint32_t x = 0; x < quads; ++x) {
            addSkirtEdge(indexAt(x, 0), indexAt(x + 1, 0));
        }
        for (std::uint32_t z = 0; z < quads; ++z) {
            addSkirtEdge(indexAt(quads, z), indexAt(quads, z + 1));
        }
        for (std::uint32_t x = quads; x > 0; --x) {
            addSkirtEdge(indexAt(x, quads), indexAt(x - 1, quads));
        }
        for (std::uint32_t z = quads; z > 0; --z) {
            addSkirtEdge(indexAt(0, z), indexAt(0, z - 1));
        }
    }

    out = std::move(result);
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

float terrainSeamSkirtDepth(const TerrainHeightfield& heightfield, const float heightScale,
                            const std::uint32_t lod) noexcept {
    if (lod >= kTerrainLodLevels || !(heightScale > 0.0f) || heightfield.resolution < 2 ||
        heightfield.heights.size() !=
            static_cast<std::size_t>(heightfield.resolution) * heightfield.resolution) {
        return 0.0f;
    }
    const std::uint32_t cells = heightfield.resolution - 1;
    const auto deviationForLod = [&heightfield, cells](const std::uint32_t level) {
        const std::uint32_t stride = 1U << level;
        if (cells % stride != 0) {
            return 0.0f;
        }
        float maxDeviation = 0.0f;
        for (std::uint32_t z = 0; z < heightfield.resolution; ++z) {
            const std::size_t row = static_cast<std::size_t>(z) * heightfield.resolution;
            for (std::uint32_t x = 0; x + stride < heightfield.resolution; x += stride) {
                const float first = heightfield.heights[row + x];
                const float last = heightfield.heights[row + x + stride];
                for (std::uint32_t step = 1; step < stride; ++step) {
                    const float t = static_cast<float>(step) / static_cast<float>(stride);
                    const float interpolated = first + (last - first) * t;
                    maxDeviation = std::max(
                        maxDeviation, std::abs(heightfield.heights[row + x + step] - interpolated));
                }
            }
        }
        for (std::uint32_t x = 0; x < heightfield.resolution; ++x) {
            for (std::uint32_t z = 0; z + stride < heightfield.resolution; z += stride) {
                const std::size_t firstIndex =
                    static_cast<std::size_t>(z) * heightfield.resolution + x;
                const std::size_t lastIndex =
                    static_cast<std::size_t>(z + stride) * heightfield.resolution + x;
                const float first = heightfield.heights[firstIndex];
                const float last = heightfield.heights[lastIndex];
                for (std::uint32_t step = 1; step < stride; ++step) {
                    const float t = static_cast<float>(step) / static_cast<float>(stride);
                    const float interpolated = first + (last - first) * t;
                    const std::size_t index =
                        static_cast<std::size_t>(z + step) * heightfield.resolution + x;
                    maxDeviation =
                        std::max(maxDeviation, std::abs(heightfield.heights[index] - interpolated));
                }
            }
        }
        return maxDeviation;
    };

    float maxDeviation = 0.0f;
    if (lod == 0) {
        for (std::uint32_t level = 1; level < kTerrainLodLevels; ++level) {
            maxDeviation = std::max(maxDeviation, deviationForLod(level));
        }
    } else {
        maxDeviation = deviationForLod(lod);
    }
    return maxDeviation * heightScale;
}

} // namespace hbn::terrain
