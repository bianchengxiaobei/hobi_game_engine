#include <hbn/vegetation/vegetation_loader.hpp>

#include <cctype>
#include <cstddef>
#include <cstdint>
#include <fstream>
#include <limits>
#include <memory>
#include <span>
#include <utility>
#include <vector>

#include <hbn/asset/asset.hpp>
#include <hbn/asset/render_assets.hpp>

namespace hbn::vegetation {
namespace {

bool fail(std::string* error, std::string message) {
    if (error != nullptr) {
        *error = std::move(message);
    }
    return false;
}

int hexValue(const char character) noexcept {
    if (character >= '0' && character <= '9') {
        return character - '0';
    }
    if (character >= 'a' && character <= 'f') {
        return character - 'a' + 10;
    }
    if (character >= 'A' && character <= 'F') {
        return character - 'A' + 10;
    }
    return -1;
}

bool parseGuid(std::string_view text, asset::AssetGuid& out) noexcept {
    std::uint8_t bytes[16]{};
    std::size_t byteIndex = 0;
    int high = -1;
    for (const char character : text) {
        if (character == '-') {
            continue;
        }
        const int value = hexValue(character);
        if (value < 0 || byteIndex >= 16) {
            return false;
        }
        if (high < 0) {
            high = value;
        } else {
            bytes[byteIndex++] = static_cast<std::uint8_t>((high << 4) | value);
            high = -1;
        }
    }
    if (byteIndex != 16 || high >= 0) {
        return false;
    }
    asset::AssetGuid guid;
    for (std::size_t index = 0; index < 16; ++index) {
        guid.bytes[index] = bytes[index];
    }
    if (!guid.valid()) {
        return false;
    }
    out = guid;
    return true;
}

bool readFile(const std::filesystem::path& path, std::vector<std::byte>& out, std::string* error) {
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    if (!file) {
        return fail(error, "failed to open vegetation payload: " + path.string());
    }
    const std::streamoff size = file.tellg();
    if (size < 0) {
        return fail(error, "failed to size vegetation payload: " + path.string());
    }
    out.resize(static_cast<std::size_t>(size));
    file.seekg(0, std::ios::beg);
    if (!out.empty() &&
        !file.read(reinterpret_cast<char*>(out.data()), static_cast<std::streamsize>(size))) {
        return fail(error, "failed to read vegetation payload: " + path.string());
    }
    return true;
}

bool resolvePayload(const std::filesystem::path& directory, const std::string& address,
                    std::vector<std::byte>& out, std::string* error) {
    if (address.empty()) {
        return fail(error, "vegetation density address is empty");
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
        return fail(error, "vegetation asset address is empty");
    }
    std::unique_ptr<asset::RawAssetReader> reader = assets.openRaw(address, error);
    if (!reader || !reader->valid()) {
        if (error != nullptr && error->empty()) {
            *error = "failed to open vegetation asset: " + std::string(address);
        }
        return false;
    }
    const std::uint64_t size = reader->size();
    if (size > static_cast<std::uint64_t>(std::numeric_limits<std::size_t>::max())) {
        return fail(error, "vegetation asset is too large: " + std::string(address));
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

bool buildData(VegetationAsset asset,
               const std::span<const std::span<const std::byte>> densityPayloads,
               const std::uint32_t densityWidth, const std::uint32_t densityHeight,
               VegetationData& out, std::string* error) {
    if (densityPayloads.size() != asset.layers.size()) {
        return fail(error, "vegetation density payload count must match layer count");
    }
    std::vector<VegetationDensity> densities;
    densities.resize(asset.layers.size());
    for (std::size_t layerIndex = 0; layerIndex < asset.layers.size(); ++layerIndex) {
        if (!decodeVegetationDensity(densityPayloads[layerIndex], densityWidth, densityHeight,
                                     asset.layers[layerIndex].density.format, densities[layerIndex],
                                     error)) {
            return false;
        }
    }
    out.asset = std::move(asset);
    out.densityMaps = std::move(densities);
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

} // namespace

struct VegetationAsyncLoader::Impl {
    struct Request {
        VegetationRequestId id = 0;
        std::string descriptorAddress;
        asset::AssetHandle descriptorHandle{};
        std::vector<std::byte> descriptorBytes;
        VegetationAsset asset;
        std::vector<std::string> densityAddresses;
        std::vector<asset::AssetHandle> densityHandles;
        std::vector<std::vector<std::byte>> densityBytes;
        VegetationData data;
        VegetationLoadState state = VegetationLoadState::Pending;
        std::string error;
        bool descriptorParsed = false;
    };

    asset::AssetService* assets = nullptr;
    std::uint32_t densityWidth = 0;
    std::uint32_t densityHeight = 0;
    VegetationRequestId nextId = 1;
    std::unordered_map<VegetationRequestId, Request> requests;
    VegetationAsyncLoaderStats stats{};
    bool initialized = false;

    void releaseHandle(asset::AssetHandle& handle) noexcept {
        if (assets != nullptr && handle.valid()) {
            assets->release(handle);
        }
        handle = {};
    }

    void releaseAssets(Request& request) noexcept {
        releaseHandle(request.descriptorHandle);
        for (asset::AssetHandle& handle : request.densityHandles) {
            releaseHandle(handle);
        }
    }

    VegetationLoadState fail(Request& request, std::string message) {
        releaseAssets(request);
        request.state = VegetationLoadState::Failed;
        request.error = std::move(message);
        ++stats.failed;
        if (stats.pending > 0) {
            --stats.pending;
        }
        return VegetationLoadState::Failed;
    }

    VegetationLoadState complete(Request& request, VegetationData data) {
        request.data = std::move(data);
        request.state = VegetationLoadState::Ready;
        request.descriptorBytes.clear();
        request.densityBytes.clear();
        request.error.clear();
        ++stats.completed;
        if (stats.pending > 0) {
            --stats.pending;
        }
        return VegetationLoadState::Ready;
    }
};

VegetationAsyncLoader::VegetationAsyncLoader() : impl_(std::make_unique<Impl>()) {}
VegetationAsyncLoader::~VegetationAsyncLoader() { shutdown(); }

bool VegetationAsyncLoader::initialize(asset::AssetService& assets,
                                       const std::uint32_t densityWidth,
                                       const std::uint32_t densityHeight, std::string* error) {
    if (impl_->initialized) {
        return fail(error, "vegetation async loader is already initialized");
    }
    if (!assets.initialized()) {
        return fail(error, "vegetation async loader requires an initialized AssetService");
    }
    if (densityWidth == 0 || densityHeight == 0 || densityWidth > kVegetationMaxDensityResolution ||
        densityHeight > kVegetationMaxDensityResolution) {
        return fail(error, "vegetation async loader density resolution is invalid");
    }
    impl_->assets = &assets;
    impl_->densityWidth = densityWidth;
    impl_->densityHeight = densityHeight;
    impl_->requests.clear();
    impl_->stats = {};
    impl_->nextId = 1;
    impl_->initialized = true;
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

void VegetationAsyncLoader::shutdown() noexcept {
    if (impl_ != nullptr && impl_->assets != nullptr) {
        for (auto& [id, request] : impl_->requests) {
            (void)id;
            impl_->releaseAssets(request);
        }
    }
    if (impl_ != nullptr) {
        impl_->requests.clear();
        impl_->stats = {};
        impl_->assets = nullptr;
        impl_->densityWidth = 0;
        impl_->densityHeight = 0;
        impl_->initialized = false;
    }
}

bool VegetationAsyncLoader::initialized() const noexcept {
    return impl_ != nullptr && impl_->initialized;
}

VegetationRequestId VegetationAsyncLoader::request(const std::string_view descriptorAddress,
                                                   std::string* error) {
    if (!initialized() || impl_->assets == nullptr) {
        fail(error, "vegetation async loader is not initialized");
        return 0;
    }
    if (descriptorAddress.empty()) {
        fail(error, "vegetation descriptor address is empty");
        return 0;
    }
    asset::AssetHandle handle = impl_->assets->loadAsync(descriptorAddress, asset::AssetKind::Raw);
    if (!handle.valid()) {
        fail(error, "failed to request vegetation descriptor: " + std::string(descriptorAddress));
        return 0;
    }

    Impl::Request request;
    request.id = impl_->nextId++;
    request.descriptorAddress = descriptorAddress;
    request.descriptorHandle = handle;
    const VegetationRequestId id = request.id;
    impl_->requests.emplace(id, std::move(request));
    ++impl_->stats.requests;
    ++impl_->stats.pending;
    if (error != nullptr) {
        error->clear();
    }
    return id;
}

VegetationLoadState VegetationAsyncLoader::poll(const VegetationRequestId id, VegetationData& out,
                                                std::string* error) {
    if (!initialized() || impl_->assets == nullptr) {
        fail(error, "vegetation async loader is not initialized");
        return VegetationLoadState::Unknown;
    }
    const auto found = impl_->requests.find(id);
    if (found == impl_->requests.end()) {
        fail(error, "unknown vegetation request");
        return VegetationLoadState::Unknown;
    }
    Impl::Request& request = found->second;
    if (request.state == VegetationLoadState::Ready) {
        out = request.data;
        if (error != nullptr) {
            error->clear();
        }
        return VegetationLoadState::Ready;
    }
    if (request.state == VegetationLoadState::Failed) {
        fail(error, request.error);
        return VegetationLoadState::Failed;
    }

    if (!request.descriptorParsed) {
        const asset::AssetState descriptorState = impl_->assets->state(request.descriptorHandle);
        if (descriptorState == asset::AssetState::Loading) {
            if (error != nullptr) {
                error->clear();
            }
            return VegetationLoadState::Pending;
        }
        if (descriptorState != asset::AssetState::Ready) {
            return impl_->fail(request, "failed to load vegetation descriptor: " +
                                            request.descriptorAddress);
        }

        const std::span<const std::byte> descriptorBytes =
            impl_->assets->bytes(request.descriptorHandle);
        request.descriptorBytes.assign(descriptorBytes.begin(), descriptorBytes.end());
        impl_->releaseHandle(request.descriptorHandle);
        if (!parseVegetationAsset(std::span<const std::byte>(request.descriptorBytes.data(),
                                                             request.descriptorBytes.size()),
                                  request.asset, &request.error)) {
            return impl_->fail(request, request.error);
        }

        request.densityAddresses.resize(request.asset.layers.size());
        request.densityHandles.resize(request.asset.layers.size());
        for (std::size_t layerIndex = 0; layerIndex < request.asset.layers.size(); ++layerIndex) {
            const std::string address = resolveAssetAddress(
                request.descriptorAddress, request.asset.layers[layerIndex].density.address);
            if (address.empty()) {
                return impl_->fail(request, "vegetation density address is empty");
            }
            request.densityAddresses[layerIndex] = address;
            request.densityHandles[layerIndex] =
                impl_->assets->loadAsync(address, asset::AssetKind::Raw);
            if (!request.densityHandles[layerIndex].valid()) {
                return impl_->fail(request, "failed to request vegetation density: " + address);
            }
        }
        request.descriptorParsed = true;
    }

    bool allReady = true;
    for (asset::AssetHandle& handle : request.densityHandles) {
        const asset::AssetState state = impl_->assets->state(handle);
        if (state == asset::AssetState::Failed || state == asset::AssetState::Invalid) {
            return impl_->fail(request, "failed to load a vegetation density payload");
        }
        if (state != asset::AssetState::Ready) {
            allReady = false;
        }
    }
    if (!allReady) {
        if (error != nullptr) {
            error->clear();
        }
        return VegetationLoadState::Pending;
    }

    request.densityBytes.resize(request.densityHandles.size());
    for (std::size_t index = 0; index < request.densityHandles.size(); ++index) {
        const std::span<const std::byte> bytes =
            impl_->assets->bytes(request.densityHandles[index]);
        request.densityBytes[index].assign(bytes.begin(), bytes.end());
        impl_->releaseHandle(request.densityHandles[index]);
    }

    std::vector<std::span<const std::byte>> payloads;
    payloads.reserve(request.densityBytes.size());
    for (const std::vector<std::byte>& payload : request.densityBytes) {
        payloads.emplace_back(payload.data(), payload.size());
    }
    VegetationData data;
    if (!configureVegetation(
            std::string_view(reinterpret_cast<const char*>(request.descriptorBytes.data()),
                             request.descriptorBytes.size()),
            payloads, impl_->densityWidth, impl_->densityHeight, data, &request.error)) {
        return impl_->fail(request, request.error);
    }
    out = data;
    if (error != nullptr) {
        error->clear();
    }
    return impl_->complete(request, std::move(data));
}

void VegetationAsyncLoader::release(const VegetationRequestId id) noexcept {
    if (impl_ == nullptr || impl_->assets == nullptr) {
        return;
    }
    const auto found = impl_->requests.find(id);
    if (found == impl_->requests.end()) {
        return;
    }
    Impl::Request& request = found->second;
    impl_->releaseAssets(request);
    if (request.state == VegetationLoadState::Pending && impl_->stats.pending > 0) {
        --impl_->stats.pending;
    }
    impl_->requests.erase(found);
}

VegetationAsyncLoaderStats VegetationAsyncLoader::stats() const noexcept {
    VegetationAsyncLoaderStats result =
        impl_ != nullptr ? impl_->stats : VegetationAsyncLoaderStats{};
    if (impl_ == nullptr) {
        return result;
    }
    for (const auto& [id, request] : impl_->requests) {
        (void)id;
        if (request.descriptorHandle.valid()) {
            ++result.inFlightAssets;
        }
        for (const asset::AssetHandle& handle : request.densityHandles) {
            if (handle.valid()) {
                ++result.inFlightAssets;
            }
        }
    }
    return result;
}

bool configureVegetation(const std::string_view descriptor,
                         const std::span<const std::span<const std::byte>> densityPayloads,
                         const std::uint32_t densityWidth, const std::uint32_t densityHeight,
                         VegetationData& out, std::string* error) {
    VegetationAsset asset;
    if (!parseVegetationAsset(descriptor, asset, error)) {
        return false;
    }
    return buildData(std::move(asset), densityPayloads, densityWidth, densityHeight, out, error);
}

bool loadVegetation(const std::filesystem::path& descriptorPath, const std::uint32_t densityWidth,
                    const std::uint32_t densityHeight, VegetationData& out, std::string* error) {
    std::vector<std::byte> descriptorBytes;
    if (!readFile(descriptorPath, descriptorBytes, error)) {
        return false;
    }
    VegetationAsset asset;
    if (!parseVegetationAsset(
            std::string_view(reinterpret_cast<const char*>(descriptorBytes.data()),
                             descriptorBytes.size()),
            asset, error)) {
        return false;
    }

    const std::filesystem::path directory = descriptorPath.parent_path();
    std::vector<std::vector<std::byte>> payloads;
    payloads.resize(asset.layers.size());
    for (std::size_t layerIndex = 0; layerIndex < asset.layers.size(); ++layerIndex) {
        if (!resolvePayload(directory, asset.layers[layerIndex].density.address,
                            payloads[layerIndex], error)) {
            return false;
        }
    }
    std::vector<std::span<const std::byte>> spans;
    spans.reserve(payloads.size());
    for (const std::vector<std::byte>& payload : payloads) {
        spans.emplace_back(payload.data(), payload.size());
    }
    return buildData(std::move(asset), spans, densityWidth, densityHeight, out, error);
}

bool loadVegetation(asset::AssetService& assets, const std::string_view descriptorAddress,
                    const std::uint32_t densityWidth, const std::uint32_t densityHeight,
                    VegetationData& out, std::string* error) {
    std::vector<std::byte> descriptorBytes;
    if (!readAsset(assets, descriptorAddress, descriptorBytes, error)) {
        return false;
    }
    VegetationAsset asset;
    if (!parseVegetationAsset(
            std::string_view(reinterpret_cast<const char*>(descriptorBytes.data()),
                             descriptorBytes.size()),
            asset, error)) {
        return false;
    }

    std::vector<std::vector<std::byte>> payloads;
    payloads.resize(asset.layers.size());
    for (std::size_t layerIndex = 0; layerIndex < asset.layers.size(); ++layerIndex) {
        const std::string address =
            resolveAssetAddress(descriptorAddress, asset.layers[layerIndex].density.address);
        if (address.empty() || !readAsset(assets, address, payloads[layerIndex], error)) {
            return false;
        }
    }
    std::vector<std::span<const std::byte>> spans;
    spans.reserve(payloads.size());
    for (const std::vector<std::byte>& payload : payloads) {
        spans.emplace_back(payload.data(), payload.size());
    }
    return buildData(std::move(asset), spans, densityWidth, densityHeight, out, error);
}

bool buildVegetationPrototypes(asset::RenderAssetRegistry& assets, const VegetationAsset& asset,
                               VegetationPrototypeTable& out, std::string* error) {
    VegetationPrototypeTable result;
    result.resize(asset.layers.size());
    for (std::size_t layerIndex = 0; layerIndex < asset.layers.size(); ++layerIndex) {
        const VegetationLayer& layer = asset.layers[layerIndex];
        result[layerIndex].resize(layer.species.size());
        for (std::size_t speciesIndex = 0; speciesIndex < layer.species.size(); ++speciesIndex) {
            const VegetationSpecies& species = layer.species[speciesIndex];
            asset::AssetGuid guid;
            if (!parseGuid(species.mesh, guid)) {
                return fail(error, "vegetation species mesh must be a valid GUID at layers[" +
                                       std::to_string(layerIndex) + "].species[" +
                                       std::to_string(speciesIndex) + "]");
            }
            VegetationPrototype prototype;
            if (!assets.copyMesh(guid, prototype.vertices, prototype.indices, error)) {
                return false;
            }
            if (prototype.vertices.empty() || prototype.indices.empty()) {
                return fail(error, "vegetation species mesh has no geometry at layers[" +
                                       std::to_string(layerIndex) + "].species[" +
                                       std::to_string(speciesIndex) + "]");
            }
            asset::AssetGuid material;
            if (!species.material.empty() && parseGuid(species.material, material)) {
                prototype.material = material;
            }
            prototype.lodDistances = species.lodDistances;
            prototype.windStrengthScale = species.wind.strength;
            prototype.windSpeedScale = species.wind.speed;
            result[layerIndex][speciesIndex] = std::move(prototype);
        }
    }
    out = std::move(result);
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

} // namespace hbn::vegetation
