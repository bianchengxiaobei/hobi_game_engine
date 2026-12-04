#pragma once

#include <filesystem>
#include <string>
#include <string_view>

#include <hbn/water/water_asset.hpp>

namespace hbn::asset {
class AssetService;
}

namespace hbn::water {

// Loads a .hbnwater JSON sidecar from disk. The address may be absolute or
// relative to the current working directory.
bool loadWaterAsset(const std::filesystem::path& path, WaterAsset& out,
                    std::string* error = nullptr);
bool loadWaterAsset(const std::filesystem::path& path, WaterAsset& out,
                    const WaterSettings& defaults, std::string* error = nullptr);

// Package variant: reads the descriptor through AssetService::openRaw. The
// caller resolves bare addresses relative to the world root before calling.
bool loadWaterAsset(asset::AssetService& assets, std::string_view address, WaterAsset& out,
                    std::string* error = nullptr);
bool loadWaterAsset(asset::AssetService& assets, std::string_view address, WaterAsset& out,
                    const WaterSettings& defaults, std::string* error = nullptr);

} // namespace hbn::water
