#include <hbn/streaming/hlod_provider.hpp>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <span>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

#include <hbn/asset/asset.hpp>

namespace hbn::streaming {
namespace {

namespace fs = std::filesystem;

bool fail(std::string* error, std::string message) {
    if (error != nullptr) {
        *error = std::move(message);
    }
    return false;
}

float distanceToCellXz(const Vec3 point, const Vec3 min, const Vec3 max) noexcept {
    const auto axisDistance = [](const float value, const float minValue, const float maxValue) {
        if (value < minValue) {
            return minValue - value;
        }
        if (value > maxValue) {
            return value - maxValue;
        }
        return 0.0f;
    };
    const float x = axisDistance(point.x, min.x, max.x);
    const float z = axisDistance(point.z, min.z, max.z);
    return std::sqrt(x * x + z * z);
}

} // namespace

HlodAssetProvider::HlodAssetProvider() = default;
HlodAssetProvider::~HlodAssetProvider() { shutdown(); }

bool HlodAssetProvider::initialize(const WorldManifest& manifest, asset::AssetService* assetService,
                                   HlodProviderConfig config, std::string* error) {
    if (initialized_) {
        if (error != nullptr) {
            error->clear();
        }
        return true;
    }
    if (config.packaged && assetService == nullptr) {
        return fail(error, "HLOD provider requires an AssetService for packaged worlds");
    }
    if (!config.packaged && config.root.empty()) {
        return fail(error, "HLOD provider requires a local world root");
    }

    config_ = std::move(config);
    assetService_ = assetService;
    entries_.clear();
    assets_.clear();
    stats_ = {};
    for (const WorldCellDesc& cell : manifest.cells) {
        if (!cell.hlod.empty()) {
            entries_.emplace(cell.slot, Entry{cell.hlod, 0, false});
        }
    }
    initialized_ = true;

    if (config_.eager) {
        for (const WorldCellDesc& cell : manifest.cells) {
            if (!cell.hlod.empty() && !loadSlot(cell.slot, error)) {
                shutdown();
                return false;
            }
        }
    }
    stats_.resident = assets_.size();
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool HlodAssetProvider::readAddress(const std::string& address, std::vector<std::byte>& bytes,
                                    std::string* error) const {
    if (address.empty()) {
        return fail(error, "HLOD asset address is empty");
    }
    if (config_.packaged) {
        if (assetService_ == nullptr) {
            return fail(error, "HLOD provider has no AssetService");
        }
        auto reader = assetService_->openRaw(address, error);
        if (!reader || !reader->valid()) {
            if (error != nullptr && error->empty()) {
                *error = "could not open packaged HLOD asset: " + address;
            }
            return false;
        }
        bytes.resize(static_cast<std::size_t>(reader->size()));
        if (!bytes.empty() &&
            !reader->read(0, std::span<std::byte>(bytes.data(), bytes.size()), error)) {
            return false;
        }
        return true;
    }

    const fs::path path = fs::path(config_.root) / fs::path(address);
    std::ifstream input(path, std::ios::binary);
    if (!input) {
        return fail(error, "could not read HLOD asset: " + path.string());
    }
    std::vector<char> chars;
    chars.assign(std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>());
    bytes.resize(chars.size());
    for (std::size_t index = 0; index < chars.size(); ++index) {
        bytes[index] = static_cast<std::byte>(chars[index]);
    }
    return true;
}

bool HlodAssetProvider::loadSlot(const std::uint16_t slot, std::string* error) {
    const auto entry = entries_.find(slot);
    if (entry == entries_.end()) {
        return fail(error, "HLOD asset slot is not in the world manifest");
    }
    if (entry->second.loaded) {
        if (error != nullptr) {
            error->clear();
        }
        return true;
    }

    ++stats_.requested;
    std::vector<std::byte> bytes;
    if (!readAddress(entry->second.address, bytes, error)) {
        ++stats_.failed;
        stats_.lastError = error != nullptr ? *error : "HLOD asset read failed";
        return false;
    }
    HlodAsset asset;
    std::string parseError;
    if (!parseHlodAsset(bytes, asset, &parseError)) {
        ++stats_.failed;
        const std::string message =
            "cell slot " + std::to_string(slot) + " HLOD parse failed: " + parseError;
        stats_.lastError = message;
        return fail(error, message);
    }
    assets_.insert_or_assign(slot, std::move(asset));
    entry->second.loaded = true;
    entry->second.bytes = bytes.size();
    ++stats_.loaded;
    stats_.loadedBytes += bytes.size();
    stats_.resident = assets_.size();
    stats_.lastError.clear();
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool HlodAssetProvider::update(const WorldPartition& partition, const Vec3 camera,
                               const float radius, std::string* error) {
    if (!initialized_) {
        return fail(error, "HLOD provider is not initialized");
    }

    std::vector<std::uint16_t> desired;
    if (radius > 0.0f) {
        for (const CellDesc& cell : partition.cells()) {
            if (cell.hlod.empty()) {
                continue;
            }
            const Vec3 min = partition.cellMin(cell.coord);
            const Vec3 max = partition.cellMax(cell.coord);
            if (distanceToCellXz(camera, min, max) <= radius) {
                desired.push_back(cell.slot);
            }
        }
    }
    std::sort(desired.begin(), desired.end());

    std::uint32_t loads = 0;
    for (const std::uint16_t slot : desired) {
        const auto entry = entries_.find(slot);
        if (entry == entries_.end() || entry->second.loaded) {
            continue;
        }
        if (loads >= std::max(1U, config_.maxLoadsPerUpdate)) {
            break;
        }
        if (!loadSlot(slot, error)) {
            return false;
        }
        ++loads;
    }

    std::vector<std::uint16_t> releaseSlots;
    releaseSlots.reserve(assets_.size());
    for (const auto& [slot, asset] : assets_) {
        (void)asset;
        if (std::find(desired.begin(), desired.end(), slot) == desired.end()) {
            releaseSlots.push_back(slot);
        }
    }
    for (const std::uint16_t slot : releaseSlots) {
        (void)release(slot);
    }
    stats_.resident = assets_.size();
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool HlodAssetProvider::release(const std::uint16_t slot) noexcept {
    const auto asset = assets_.find(slot);
    if (asset == assets_.end()) {
        return false;
    }
    const auto entry = entries_.find(slot);
    if (entry != entries_.end()) {
        entry->second.loaded = false;
        stats_.loadedBytes = stats_.loadedBytes >= entry->second.bytes
                                 ? stats_.loadedBytes - entry->second.bytes
                                 : 0;
        entry->second.bytes = 0;
    }
    assets_.erase(asset);
    ++stats_.released;
    stats_.resident = assets_.size();
    return true;
}

void HlodAssetProvider::shutdown() noexcept {
    entries_.clear();
    assets_.clear();
    assetService_ = nullptr;
    config_ = {};
    stats_ = {};
    initialized_ = false;
}

const HlodAsset* HlodAssetProvider::asset(const std::uint16_t slot) const noexcept {
    const auto found = assets_.find(slot);
    return found == assets_.end() ? nullptr : &found->second;
}

} // namespace hbn::streaming
