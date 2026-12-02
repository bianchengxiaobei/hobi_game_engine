#pragma once

#include <cstdint>
#include <functional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include <hbn/core/math.hpp>
#include <hbn/streaming/world_partition.hpp>

namespace hbn::streaming {

inline constexpr std::uint32_t kHlodSchema = 1;

struct HlodBounds {
    Vec3 min{};
    Vec3 max{};
};

struct HlodLod {
    std::string mesh;
    std::string material;
    float maxDistance = 0.0f;
};

struct HlodCluster {
    HlodBounds bounds{};
    std::vector<HlodLod> lods;
    // "mesh" uses baked mesh/material assets. "bounds" is a runtime-generated
    // box proxy for early worlds that do not have merged proxy meshes yet.
    std::string proxy = "mesh";
};

struct HlodAsset {
    std::uint32_t schema = kHlodSchema;
    std::string cell;
    std::vector<HlodCluster> clusters;
};

// Parses a .hbnhlod JSON payload. Unknown fields are ignored; malformed known
// fields and unsupported schemas fail the whole parse.
bool parseHlodAsset(std::string_view text, HlodAsset& out, std::string* error = nullptr);
bool parseHlodAsset(std::span<const std::byte> bytes, HlodAsset& out,
                    std::string* error = nullptr);
std::string serializeHlodAsset(const HlodAsset& asset);

struct HlodProxy {
    std::uint16_t slot = 0;
    std::uint16_t cluster = 0;
    std::uint32_t lod = 0;
    float distance = 0.0f;
    float maxDistance = 0.0f;
};

// Selects visible HLOD clusters for the cells inside radius. Active cells are
// hidden; loading/unloaded/failed cells keep their proxy visible. Results are
// ordered by slot then cluster so render submissions stay deterministic.
using HlodCellActiveFn = std::function<bool(std::uint16_t slot)>;
std::vector<HlodProxy> selectHlodProxies(
    const WorldPartition& partition, const std::unordered_map<std::uint16_t, HlodAsset>& assets,
    Vec3 camera, float radius, const HlodCellActiveFn& isCellActive = {});

} // namespace hbn::streaming
