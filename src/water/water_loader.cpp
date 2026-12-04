#include <hbn/water/water_loader.hpp>

#include <cstddef>
#include <fstream>
#include <iterator>
#include <limits>
#include <memory>
#include <span>
#include <utility>
#include <vector>

#include <hbn/asset/asset.hpp>

namespace hbn::water {
namespace {

bool fail(std::string* error, std::string message) {
    if (error != nullptr) {
        *error = std::move(message);
    }
    return false;
}

bool readFile(const std::filesystem::path& path, std::vector<std::byte>& out, std::string* error) {
    std::ifstream input(path, std::ios::binary);
    if (!input) {
        return fail(error, "could not open water asset: " + path.string());
    }
    std::vector<char> chars;
    chars.assign(std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>());
    out.resize(chars.size());
    for (std::size_t index = 0; index < chars.size(); ++index) {
        out[index] = static_cast<std::byte>(chars[index]);
    }
    return true;
}

bool readPackage(asset::AssetService& assets, const std::string_view address,
                 std::vector<std::byte>& out, std::string* error) {
    if (address.empty()) {
        return fail(error, "water asset address is empty");
    }
    std::unique_ptr<asset::RawAssetReader> reader = assets.openRaw(address, error);
    if (!reader || !reader->valid()) {
        if (error != nullptr && error->empty()) {
            *error = "failed to open water asset: " + std::string(address);
        }
        return false;
    }
    const std::uint64_t size = reader->size();
    if (size > static_cast<std::uint64_t>(std::numeric_limits<std::size_t>::max())) {
        return fail(error, "water asset is too large: " + std::string(address));
    }
    out.resize(static_cast<std::size_t>(size));
    if (!out.empty() && !reader->read(0, std::span<std::byte>(out.data(), out.size()), error)) {
        return false;
    }
    return true;
}

} // namespace

bool loadWaterAsset(const std::filesystem::path& path, WaterAsset& out, std::string* error) {
    return loadWaterAsset(path, out, WaterSettings{}, error);
}

bool loadWaterAsset(const std::filesystem::path& path, WaterAsset& out,
                    const WaterSettings& defaults, std::string* error) {
    std::vector<std::byte> bytes;
    if (!readFile(path, bytes, error)) {
        return false;
    }
    return parseWaterAsset(std::span<const std::byte>(bytes.data(), bytes.size()), out, defaults,
                           error);
}

bool loadWaterAsset(asset::AssetService& assets, const std::string_view address, WaterAsset& out,
                    std::string* error) {
    return loadWaterAsset(assets, address, out, WaterSettings{}, error);
}

bool loadWaterAsset(asset::AssetService& assets, const std::string_view address, WaterAsset& out,
                    const WaterSettings& defaults, std::string* error) {
    std::vector<std::byte> bytes;
    if (!readPackage(assets, address, bytes, error)) {
        return false;
    }
    return parseWaterAsset(std::span<const std::byte>(bytes.data(), bytes.size()), out, defaults,
                           error);
}

} // namespace hbn::water
