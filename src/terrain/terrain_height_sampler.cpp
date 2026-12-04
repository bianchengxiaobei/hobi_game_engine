#include <hbn/terrain/terrain_height_sampler.hpp>

#include <cmath>
#include <utility>

namespace hbn::terrain {
namespace {

bool fail(std::string* error, std::string message) {
    if (error != nullptr) {
        *error = std::move(message);
    }
    return false;
}

} // namespace

bool TerrainHeightSampler::addChunk(TerrainService service, std::string* error) {
    if (!service.ready()) {
        return fail(error, "terrain height sampler chunk is not configured");
    }
    const Vec3 origin = service.origin();
    if (!std::isfinite(origin.x) || !std::isfinite(origin.y) || !std::isfinite(origin.z)) {
        return fail(error, "terrain height sampler chunk origin is invalid");
    }
    chunks_.push_back(Chunk{std::move(service)});
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

void TerrainHeightSampler::clear() noexcept { chunks_.clear(); }

float TerrainHeightSampler::sampleHeightWorld(const Vec3 worldPosition) const noexcept {
    if (!std::isfinite(worldPosition.x) || !std::isfinite(worldPosition.z)) {
        return 0.0f;
    }
    for (const Chunk& chunk : chunks_) {
        const Vec3 origin = chunk.service.origin();
        const float size = chunk.service.asset().chunkSize;
        if (worldPosition.x >= origin.x && worldPosition.x <= origin.x + size &&
            worldPosition.z >= origin.z && worldPosition.z <= origin.z + size) {
            return chunk.service.sampleHeightWorld(worldPosition);
        }
    }
    return 0.0f;
}

} // namespace hbn::terrain