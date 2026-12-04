#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include <hbn/core/math.hpp>
#include <hbn/streaming/world_partition.hpp>

namespace hbn::streaming {

inline constexpr std::uint32_t kWorldManifestSchema = 1;

using WorldMigrationFn = bool (*)(std::span<const std::byte> input, std::vector<std::byte>& output,
                                  std::string* error);
bool registerWorldMigration(std::uint16_t fromVersion, std::uint16_t toVersion,
                            WorldMigrationFn apply);

struct WorldSettingsRefs {
    std::string pipeline;
    std::string frame;
    std::string postProcess;
    std::string shadow;
    std::string volumetricFog;
    // Optional settings-only .hbnwater used as defaults for cell water sidecars.
    std::string water;
};

struct WorldStreamingSettings {
    int loadRadius = 2;
    int unloadRadius = 3;
    int hlodRadius = 12;
    std::uint32_t maxActiveCells = 49;
    std::uint32_t maxRequestsPerFrame = 1;
    std::uint32_t maxInstancesPerFrame = 128;
    // Bounds eviction destroys per updateAsync call so a large cell does not
    // spike EndFrame. 0 keeps the legacy one-shot destroy queue.
    std::uint32_t maxUnloadEntitiesPerUpdate = 128;
    float budgetMs = 2.0f;
};

struct WorldCellDesc {
    std::string id;
    std::uint16_t slot = 0;
    Vec3 boundsMin{};
    Vec3 boundsSize{};
    std::string scene;
    std::string sceneMetadata;
    std::string terrain;
    std::vector<std::string> vegetation;
    std::vector<std::string> water;
    std::string hlod;
    bool alwaysLoaded = false;
};

struct WorldManifest {
    std::uint32_t schema = kWorldManifestSchema;
    std::string name;
    Vec3 origin{};
    float cellSize = 128.0f;
    std::uint32_t gridX = 32;
    std::uint32_t gridZ = 32;
    float terrainChunkSize = 64.0f;
    WorldSettingsRefs settings;
    WorldStreamingSettings streaming;
    std::vector<WorldCellDesc> cells;
};

// Parses .hbnworld JSON v1. Unknown fields are ignored for forward
// compatibility; malformed or out-of-range known fields fail the whole parse.
bool parseWorldManifest(std::string_view text, WorldManifest& out, std::string* error = nullptr);
bool parseWorldManifest(std::span<const std::byte> bytes, WorldManifest& out,
                        std::string* error = nullptr);
std::string serializeWorldManifest(const WorldManifest& manifest);

// Binary cache used by the bake tool. It stores the same manifest fields
// without Parcel JSON; the JSON format remains the source of truth.
inline constexpr char kWorldManifestBinaryMagic[4] = {'H', 'B', 'W', 'M'};
inline constexpr std::uint16_t kWorldManifestBinaryVersion = 3;
std::vector<std::byte> serializeWorldManifestBinary(const WorldManifest& manifest);
bool parseWorldManifestBinary(std::span<const std::byte> bytes, WorldManifest& out,
                              std::string* error = nullptr);
// Reads either the binary cache or JSON based on the leading magic.
bool parseWorldManifestAny(std::span<const std::byte> bytes, WorldManifest& out,
                           std::string* error = nullptr);

// Applies the manifest grid and cells to a runtime partition. Cell coordinates
// are derived from slot, matching the manifest's stable slot assignment.
bool buildWorldPartition(const WorldManifest& manifest, WorldPartition& out,
                         std::string* error = nullptr);

} // namespace hbn::streaming
