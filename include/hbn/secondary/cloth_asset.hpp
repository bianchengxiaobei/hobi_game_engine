#pragma once

#include <hbn/asset/asset.hpp>

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace hbn::secondary {

struct ClothSkinBinding {
    std::uint32_t vertex = 0;
    std::string bone;
    float weight = 0.0F;
};

// Parsed `.hbncloth` v1 sidecar. contentHash/topologyHash feed SoftBodySettingsKey.
struct ClothAsset {
    std::uint32_t version = 0;
    asset::AssetGuid sourceMesh{};
    std::string sourceHash;
    std::uint64_t topologyHash = 0;
    std::uint64_t contentHash = 0;
    std::vector<std::uint32_t> pinnedVertices;
    std::vector<ClothSkinBinding> skin;
    float pressure = 0.0F;
    float friction = 0.2F;
    float restitution = 0.0F;
    float vertexRadius = 0.01F;
    std::uint32_t iterations = 5;
    float gravityFactor = 1.0F;
    bool doubleSided = true;
    std::uint32_t layer = 0;
    std::uint32_t mask = 0xffffffffU;
    bool selfCollision = false;

    [[nodiscard]] bool valid() const noexcept {
        return version == 1 && sourceMesh.valid() && !sourceHash.empty() && contentHash != 0 &&
               topologyHash != 0;
    }
};

[[nodiscard]] bool clothAssetParsingAvailable() noexcept;
[[nodiscard]] std::uint64_t hashClothBytes(std::string_view text) noexcept;
bool parseClothAsset(std::string_view text, ClothAsset& out, std::string* error = nullptr);
bool loadClothAsset(asset::AssetService& assets, std::string_view location, ClothAsset& out,
                    std::string* error = nullptr);

} // namespace hbn::secondary
