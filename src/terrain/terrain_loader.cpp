#include <hbn/terrain/terrain_loader.hpp>

#include <cstddef>
#include <cstdint>
#include <fstream>
#include <limits>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <hbn/asset/asset.hpp>
#include <hbn/terrain/terrain_height_sampler.hpp>
#include <hbn/terrain/terrain_service.hpp>

namespace hbn::terrain {
namespace {

bool fail(std::string* error, std::string message) {
    if (error != nullptr) {
        *error = std::move(message);
    }
    return false;
}

bool readFile(const std::filesystem::path& path, std::vector<std::byte>& out, std::string* error) {
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    if (!file) {
        return fail(error, "failed to open terrain payload: " + path.string());
    }
    const std::streamoff size = file.tellg();
    if (size < 0) {
        return fail(error, "failed to size terrain payload: " + path.string());
    }
    out.resize(static_cast<std::size_t>(size));
    file.seekg(0, std::ios::beg);
    if (!out.empty() &&
        !file.read(reinterpret_cast<char*>(out.data()), static_cast<std::streamsize>(size))) {
        return fail(error, "failed to read terrain payload: " + path.string());
    }
    return true;
}

bool resolvePayload(const std::filesystem::path& directory, const std::string& address,
                    std::vector<std::byte>& out, std::string* error) {
    if (address.empty()) {
        return fail(error, "terrain payload address is empty");
    }
    std::filesystem::path path(address);
    if (path.is_relative()) {
        path = directory / path;
    }
    return readFile(path, out, error);
}

bool readAsset(asset::AssetService& assets, const std::string_view address,
               std::vector<std::byte>& out, std::string* error) {
    if (address.empty()) {
        return fail(error, "terrain asset address is empty");
    }
    std::unique_ptr<asset::RawAssetReader> reader = assets.openRaw(address, error);
    if (!reader || !reader->valid()) {
        if (error != nullptr && error->empty()) {
            *error = "failed to open terrain asset: " + std::string(address);
        }
        return false;
    }
    const std::uint64_t size = reader->size();
    if (size > static_cast<std::uint64_t>(std::numeric_limits<std::size_t>::max())) {
        return fail(error, "terrain asset is too large: " + std::string(address));
    }
    out.resize(static_cast<std::size_t>(size));
    if (!out.empty() && !reader->read(0, std::span<std::byte>(out.data(), out.size()), error)) {
        return false;
    }
    return true;
}

std::string resolveAssetAddress(const std::string_view descriptor, const std::string& payload) {
    if (payload.empty()) {
        return {};
    }
    if (payload.front() == '/' || payload.find('/') != std::string::npos ||
        payload.find("://") != std::string::npos) {
        return payload;
    }
    const std::size_t slash = descriptor.rfind('/');
    if (slash == std::string_view::npos) {
        return payload;
    }
    return std::string(descriptor.substr(0, slash + 1)) + payload;
}

} // namespace

bool configureTerrainService(const std::string_view descriptor,
                             const std::span<const std::byte> heightmap,
                             const std::span<const std::byte> splat, const Vec3 origin,
                             TerrainService& service, std::string* error) {
    TerrainAsset asset;
    if (!parseTerrainAsset(descriptor, asset, error)) {
        return false;
    }

    TerrainHeightfield heightfield;
    if (!decodeTerrainHeightfield(heightmap, asset.heightmapFormat, asset.resolution, heightfield,
                                  error)) {
        return false;
    }
    TerrainSplatMap splatMap;
    if (!splat.empty() && !decodeTerrainSplatMap(splat, asset.resolution, splatMap, error)) {
        return false;
    }
    if (!service.configure(std::move(asset), std::move(heightfield), origin, error)) {
        return false;
    }
    if (!splatMap.weights.empty() && !service.setSplatMap(std::move(splatMap), error)) {
        return false;
    }
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool loadTerrainService(const std::filesystem::path& descriptorPath, const Vec3 origin,
                        TerrainService& service, std::string* error) {
    std::vector<std::byte> descriptorBytes;
    if (!readFile(descriptorPath, descriptorBytes, error)) {
        return false;
    }
    const std::string_view descriptor(reinterpret_cast<const char*>(descriptorBytes.data()),
                                      descriptorBytes.size());

    TerrainAsset asset;
    if (!parseTerrainAsset(descriptor, asset, error)) {
        return false;
    }
    const std::filesystem::path directory = descriptorPath.parent_path();

    std::vector<std::byte> heightmap;
    if (!resolvePayload(directory, asset.heightmapAddress, heightmap, error)) {
        return false;
    }
    std::vector<std::byte> splat;
    if (!asset.splatAddress.empty() &&
        !resolvePayload(directory, asset.splatAddress, splat, error)) {
        return false;
    }
    if (!configureTerrainService(
            descriptor, std::span<const std::byte>(heightmap.data(), heightmap.size()),
            std::span<const std::byte>(splat.data(), splat.size()), origin, service, error)) {
        return false;
    }
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool loadTerrainService(asset::AssetService& assets, const std::string_view descriptorAddress,
                        const Vec3 origin, TerrainService& service, std::string* error) {
    std::vector<std::byte> descriptorBytes;
    if (!readAsset(assets, descriptorAddress, descriptorBytes, error)) {
        return false;
    }
    const std::string_view descriptor(reinterpret_cast<const char*>(descriptorBytes.data()),
                                      descriptorBytes.size());
    TerrainAsset asset;
    if (!parseTerrainAsset(descriptor, asset, error)) {
        return false;
    }

    std::vector<std::byte> heightmap;
    const std::string heightmapAddress =
        resolveAssetAddress(descriptorAddress, asset.heightmapAddress);
    if (heightmapAddress.empty() || !readAsset(assets, heightmapAddress, heightmap, error)) {
        return false;
    }
    std::vector<std::byte> splat;
    if (!asset.splatAddress.empty()) {
        const std::string splatAddress = resolveAssetAddress(descriptorAddress, asset.splatAddress);
        if (splatAddress.empty() || !readAsset(assets, splatAddress, splat, error)) {
            return false;
        }
    }
    if (!configureTerrainService(
            descriptor, std::span<const std::byte>(heightmap.data(), heightmap.size()),
            std::span<const std::byte>(splat.data(), splat.size()), origin, service, error)) {
        return false;
    }
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool loadTerrainHeightChunk(asset::AssetService* assets, const bool packaged,
                            const std::string_view root, const std::string_view address,
                            const Vec3 origin, TerrainHeightSampler& sampler, std::string* error) {
    if (address.empty()) {
        return fail(error, "terrain height chunk address is empty");
    }
    TerrainService service;
    if (packaged) {
        if (assets == nullptr) {
            return fail(error, "packaged terrain chunk requires an AssetService");
        }
        if (!loadTerrainService(*assets, address, origin, service, error)) {
            return false;
        }
    } else if (!loadTerrainService(std::filesystem::path(root) / std::filesystem::path(address),
                                   origin, service, error)) {
        return false;
    }
    return sampler.addChunk(std::move(service), error);
}

} // namespace hbn::terrain
