#pragma once

#include <cstdint>
#include <filesystem>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include <hbn/vegetation/vegetation_asset.hpp>
#include <hbn/vegetation/vegetation_mesh.hpp>

namespace hbn::asset {
class AssetService;
class RenderAssetRegistry;
} // namespace hbn::asset

namespace hbn::vegetation {

struct VegetationData {
    VegetationAsset asset;
    std::vector<VegetationDensity> densityMaps;
};

// Parses a .hbnveg descriptor and decodes one density payload per layer. The
// density resolution is explicit because the descriptor only names payloads.
bool configureVegetation(std::string_view descriptor,
                         std::span<const std::span<const std::byte>> densityPayloads,
                         std::uint32_t densityWidth, std::uint32_t densityHeight,
                         VegetationData& out, std::string* error = nullptr);

// File variant: density addresses are resolved relative to the descriptor
// directory unless absolute.
bool loadVegetation(const std::filesystem::path& descriptorPath, std::uint32_t densityWidth,
                    std::uint32_t densityHeight, VegetationData& out, std::string* error = nullptr);

// Package variant: density addresses containing '/' are package-root
// addresses; bare names resolve relative to the descriptor address.
bool loadVegetation(asset::AssetService& assets, std::string_view descriptorAddress,
                    std::uint32_t densityWidth, std::uint32_t densityHeight, VegetationData& out,
                    std::string* error = nullptr);

enum class VegetationLoadState : std::uint8_t {
    Unknown = 0,
    Pending,
    Ready,
    Failed,
};

using VegetationRequestId = std::uint64_t;

struct VegetationAsyncLoaderStats {
    std::uint64_t requests = 0;
    std::uint64_t completed = 0;
    std::uint64_t failed = 0;
    std::size_t pending = 0;
    std::size_t inFlightAssets = 0;
};

// Tracks descriptor and density requests on AssetService without driving its
// update loop. Call AssetService::update() separately, then poll(). Ready data
// is retained until release(), so repeated poll() calls return the same result.
class VegetationAsyncLoader {
  public:
    VegetationAsyncLoader();
    ~VegetationAsyncLoader();

    VegetationAsyncLoader(const VegetationAsyncLoader&) = delete;
    VegetationAsyncLoader& operator=(const VegetationAsyncLoader&) = delete;

    bool initialize(asset::AssetService& assets, std::uint32_t densityWidth,
                    std::uint32_t densityHeight, std::string* error = nullptr);
    void shutdown() noexcept;
    bool initialized() const noexcept;

    // Returns 0 and sets error for an empty address, uninitialized loader or
    // immediately rejected asset request.
    VegetationRequestId request(std::string_view descriptorAddress, std::string* error = nullptr);
    VegetationLoadState poll(VegetationRequestId id, VegetationData& out,
                             std::string* error = nullptr);
    void release(VegetationRequestId id) noexcept;
    VegetationAsyncLoaderStats stats() const noexcept;

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

// Resolves each species mesh GUID against meshes already registered in the
// render asset registry and copies their CPU vertex/index data into prototypes.
bool buildVegetationPrototypes(asset::RenderAssetRegistry& assets, const VegetationAsset& asset,
                               VegetationPrototypeTable& out, std::string* error = nullptr);

} // namespace hbn::vegetation
