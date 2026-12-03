#include <hbn/vegetation/vegetation_mesh.hpp>

#include <cmath>
#include <limits>
#include <utility>

namespace hbn::vegetation {
namespace {

bool fail(std::string* error, std::string message) {
    if (error != nullptr) {
        *error = std::move(message);
    }
    return false;
}

} // namespace

bool buildVegetationChunkMesh(const VegetationChunk& chunk,
                              const VegetationPrototypeTable& prototypes, const std::uint32_t lod,
                              const std::uint32_t instanceStride, VegetationChunkMesh& out,
                              std::string* error) {
    if (instanceStride == 0) {
        return fail(error, "vegetation mesh instanceStride must be positive");
    }
    if (prototypes.empty()) {
        return fail(error, "vegetation mesh has no prototypes");
    }

    VegetationChunkMesh result;
    result.lod = lod;
    result.instanceStride = instanceStride;
    result.sourceInstances = chunk.instances.size();

    for (std::size_t instanceIndex = 0; instanceIndex < chunk.instances.size();
         instanceIndex += instanceStride) {
        const VegetationInstance& instance = chunk.instances[instanceIndex];
        if (instance.layer >= prototypes.size() ||
            instance.species >= prototypes[instance.layer].size()) {
            return fail(error, "vegetation instance references a missing prototype");
        }
        const VegetationPrototype& prototype = prototypes[instance.layer][instance.species];
        if (prototype.vertices.empty() || prototype.indices.empty()) {
            return fail(error, "vegetation prototype is empty");
        }
        if (prototype.indices.size() % 3 != 0) {
            return fail(error, "vegetation prototype indices must form triangles");
        }
        for (const std::uint32_t index : prototype.indices) {
            if (index >= prototype.vertices.size()) {
                return fail(error, "vegetation prototype index is out of range");
            }
        }
        if (result.vertices.size() + prototype.vertices.size() >
            static_cast<std::size_t>(std::numeric_limits<std::uint32_t>::max())) {
            return fail(error, "vegetation chunk mesh vertex count overflows uint32");
        }

        const float cosine = std::cos(instance.yawRadians);
        const float sine = std::sin(instance.yawRadians);
        const auto baseVertex = static_cast<std::uint32_t>(result.vertices.size());
        result.vertices.reserve(result.vertices.size() + prototype.vertices.size());
        for (const asset::ProceduralVertex& source : prototype.vertices) {
            asset::ProceduralVertex vertex;
            const float localX = source.position.x * instance.scale;
            const float localZ = source.position.z * instance.scale;
            vertex.position = Vec3{instance.position.x + localX * cosine - localZ * sine,
                                   instance.position.y + source.position.y * instance.scale,
                                   instance.position.z + localX * sine + localZ * cosine};
            vertex.normal = Vec3{source.normal.x * cosine - source.normal.z * sine, source.normal.y,
                                 source.normal.x * sine + source.normal.z * cosine};
            vertex.uv = source.uv;
            result.vertices.push_back(vertex);
        }
        result.indices.reserve(result.indices.size() + prototype.indices.size());
        for (const std::uint32_t index : prototype.indices) {
            result.indices.push_back(baseVertex + index);
        }
        ++result.emittedInstances;
    }

    out = std::move(result);
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

} // namespace hbn::vegetation
