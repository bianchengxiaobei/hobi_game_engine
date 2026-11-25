#pragma once

#include <hbn/asset/asset.hpp>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace hbg::render {
struct RenderScene;
}

namespace hbn::asset {

enum class LightCookieFormat : std::uint8_t {
    R8,
    RGBA8,
    BGRA8,
    RGBA16F,
    RGBA32F,
};

struct LightCookieImage {
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    std::uint32_t rowPitch = 0;
    LightCookieFormat format = LightCookieFormat::RGBA8;
    std::span<const std::byte> pixels;
};

struct LightIesProfile {
    std::vector<float> verticalAngles;
    std::vector<float> horizontalAngles;
    std::vector<float> values;
};

class RenderAssetRegistry {
  public:
    RenderAssetRegistry();
    ~RenderAssetRegistry();

    RenderAssetRegistry(const RenderAssetRegistry&) = delete;
    RenderAssetRegistry& operator=(const RenderAssetRegistry&) = delete;
    RenderAssetRegistry(RenderAssetRegistry&&) = delete;
    RenderAssetRegistry& operator=(RenderAssetRegistry&&) = delete;

    bool addMesh(AssetService& service, AssetHandle handle,
                 std::span<const AssetGuid> submeshMaterials = {}, std::string* error = nullptr);
    bool addTexture(AssetService& service, AssetHandle handle, std::string* error = nullptr);
    bool addIesProfile(AssetService& service, AssetHandle handle, std::string* error = nullptr);
    bool addMaterial(AssetService& service, AssetHandle handle, std::string* error = nullptr);
    bool addMaterialAsync(AssetService& service, AssetHandle handle, int priority = 0,
                          std::string* error = nullptr);
    bool update(std::string* error = nullptr);

    bool ensurePlaceholders(std::string* error = nullptr);
    void clear();

    std::size_t pendingCount() const noexcept;

    std::size_t meshCount() const noexcept;
    std::size_t materialCount() const noexcept;
    std::size_t imageCount() const noexcept;
    std::uint64_t meshId(AssetGuid guid) const noexcept;
    std::uint64_t materialId(AssetGuid guid) const noexcept;
    std::uint64_t imageId(AssetGuid guid) const noexcept;
    std::optional<std::uint32_t> meshIndex(AssetGuid guid) const noexcept;
    std::optional<std::uint32_t> materialIndex(AssetGuid guid) const noexcept;
    std::optional<std::uint32_t> imageIndex(AssetGuid guid) const noexcept;
    std::optional<std::uint32_t> resolveMeshView(std::uint32_t meshIndex,
                                                 std::uint32_t materialIndex,
                                                 std::int32_t submeshIndex,
                                                 std::string* error = nullptr);
    std::optional<std::uint32_t> resolveMeshView(std::uint32_t meshIndex,
                                                 std::span<const std::uint32_t> materialIndices,
                                                 std::string* error = nullptr);
    std::uint64_t revision() const noexcept;

    std::optional<LightCookieImage> lightCookie(AssetGuid guid) const noexcept;
    const LightIesProfile* lightIes(AssetGuid guid) const noexcept;

    hbg::render::RenderScene* scene() noexcept;
    const hbg::render::RenderScene* scene() const noexcept;

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace hbn::asset
