#pragma once

#include <filesystem>
#include <span>
#include <string>
#include <string_view>

#include <hbn/core/math.hpp>
#include <hbn/terrain/terrain_asset.hpp>

namespace hbn::asset {
class AssetService;
}

namespace hbn::terrain {

class TerrainService;
class TerrainHeightSampler;

// Parses a .hbnterrain descriptor and decodes its heightmap/splat payloads into
// a configured service. The splat buffer is optional; when supplied it must
// match the asset resolution and is retained by the service. The caller owns
// the raw payload lifetime only for the duration of this call.
bool configureTerrainService(std::string_view descriptor, std::span<const std::byte> heightmap,
                             std::span<const std::byte> splat, Vec3 origin, TerrainService& service,
                             std::string* error = nullptr);

// Loads the descriptor and resolves heightmap/splat addresses relative to the
// descriptor directory. Absolute addresses are used as-is.
bool loadTerrainService(const std::filesystem::path& descriptorPath, Vec3 origin,
                        TerrainService& service, std::string* error = nullptr);

// Package variant: a bare payload name resolves relative to the descriptor
// address; addresses containing '/' are package-root addresses. Reads use
// AssetService::openRaw.
bool loadTerrainService(asset::AssetService& assets, std::string_view descriptorAddress,
                        Vec3 origin, TerrainService& service, std::string* error = nullptr);

// Loads one cell terrain descriptor into a sampler. Packaged addresses use
// AssetService; local addresses resolve relative to root.
bool loadTerrainHeightChunk(asset::AssetService* assets, bool packaged, std::string_view root,
                            std::string_view address, Vec3 origin, TerrainHeightSampler& sampler,
                            std::string* error = nullptr);

} // namespace hbn::terrain
