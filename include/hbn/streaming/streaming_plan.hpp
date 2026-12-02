#pragma once

#include <cstdint>
#include <span>
#include <vector>

#include <hbn/core/math.hpp>
#include <hbn/streaming/world_partition.hpp>

namespace hbn::streaming {

struct StreamingConfig {
    float loadRadius = 256.0f;
    float unloadRadius = 384.0f;
};

struct StreamingPlan {
    std::vector<std::uint16_t> load;
    std::vector<std::uint16_t> unload;

    bool empty() const noexcept { return load.empty() && unload.empty(); }
};

bool validStreamingConfig(const StreamingConfig& config) noexcept;

// Computes the desired cell set around a camera position. Cells inside
// loadRadius are requested when not active; active cells outside unloadRadius
// are released. The gap between the two radii is the hysteresis band.
StreamingPlan planStreaming(const WorldPartition& partition, Vec3 camera,
                            std::span<const std::uint16_t> active,
                            const StreamingConfig& config);

} // namespace hbn::streaming
