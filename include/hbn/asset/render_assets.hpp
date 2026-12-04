#pragma once

#include <hbn/asset/asset.hpp>
#include <hbn/asset/texture_residency.hpp>
#include <hbn/core/math.hpp>

#include <cstddef>
#include <cstdint>
#include <functional>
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

struct ProceduralVertex {
    Vec3 position{};
    Vec3 normal{0.0f, 0.0f, 1.0f};
    Vec2 uv{};
};

struct ProceduralMeshDesc {
    std::string name;
    std::span<const ProceduralVertex> vertices;
    std::span<const std::uint32_t> indices;
    AssetGuid material{};
};

struct ProceduralMaterialDesc {
    std::string name;
    Vec4 baseColor{1.0f, 1.0f, 1.0f, 1.0f};
    // Optional scene images already registered through addProceduralImage.
    AssetGuid baseColorTexture{};
    AssetGuid normalTexture{};
    float metallic = 0.0f;
    float roughness = 0.5f;
    float normalScale = 1.0f;
    bool unlit = true;
    bool transparent = false;
    bool doubleSided = true;
};

struct ProceduralImageDesc {
    std::string name;
    TextureUsage usage = TextureUsage::Generic;
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    // Tightly packed RGBA8 pixels.
    std::span<const std::uint8_t> pixels;
};

inline constexpr std::uint8_t kMaxSpriteSecondarySlots = 8;
inline constexpr std::uint8_t kNoSpriteSecondarySlot = kMaxSpriteSecondarySlots;
inline constexpr std::uint8_t kMaxSpriteSkinInfluences = 4;
inline constexpr std::uint32_t kMaxSpriteSkinColumns = 16;
inline constexpr std::uint32_t kMaxSpriteSkinRows = 16;

struct SpriteSecondaryTextureView {
    std::string name;
    AssetGuid texture{};
    std::uint32_t imageIndex = 0;
    std::uint8_t slot = kNoSpriteSecondarySlot;
    bool valid = false;
};

struct SpriteBoneView {
    std::string id;
    std::string name;
    std::string parentId;
    // Sprite-pixel rest pose, top-left origin, y-down.
    Vec2 position{};
    float rotation = 0.0f;
    float length = 1.0f;
};

struct SpriteSkinWeightView {
    std::uint16_t bone = 0;
    float weight = 0.0f;
};

struct SpriteSkinVertexView {
    std::array<SpriteSkinWeightView, kMaxSpriteSkinInfluences> influences{};
    std::uint8_t count = 0;
};

struct SpriteSkinView {
    std::uint32_t columns = 0;
    std::uint32_t rows = 0;
    std::vector<SpriteSkinVertexView> vertices;
};

struct SpriteView {
    AssetGuid sprite{};
    AssetGuid texture{};
    Vec4 rect{};
    Vec2 pivot{0.5f, 0.5f};
    float pixelsPerUnit = 100.0f;
    Vec4 border{};
    // Normalized sprite-local contours in [0, 1], origin top-left,
    // x-right/y-down. Closed from the last point to the first.
    std::vector<Vec2> outline;
    // Primary contour retained for older data. physicsShapes, when non-empty,
    // holds the authoritative set of disconnected collision contours.
    std::vector<Vec2> physicsShape;
    std::vector<std::vector<Vec2>> physicsShapes;
    // Optional named shader-bound textures resolved to scene image indices.
    std::vector<SpriteSecondaryTextureView> secondaryTextures;
    // Rest-pose skeleton and CPU skin lattice; empty skin keeps the static path.
    std::vector<SpriteBoneView> bones;
    SpriteSkinView skin;
    std::uint32_t textureWidth = 0;
    std::uint32_t textureHeight = 0;
    std::uint32_t imageIndex = 0;
    bool valid = false;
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
    bool addMeshObject(AssetGuid guid, std::string* error = nullptr);
    // Logical GUIDs are resolved before every registry lookup. The resolver
    // must return a valid physical GUID; invalid results fall back to logical.
    void setVariantResolver(std::function<AssetGuid(AssetGuid)> resolver);
    [[nodiscard]] AssetGuid resolveGuid(AssetGuid logical) const noexcept;
    bool addTexture(AssetService& service, AssetHandle handle, std::string* error = nullptr);
    bool addIesProfile(AssetService& service, AssetHandle handle, std::string* error = nullptr);
    bool addMaterial(AssetService& service, AssetHandle handle, std::string* error = nullptr);
    bool addMaterialAsync(AssetService& service, AssetHandle handle, int priority = 0,
                          std::string* error = nullptr);
    bool addSpriteAsync(AssetService& service, AssetHandle handle, int priority = 0,
                        std::string* error = nullptr);
    // Replaces registered data from a fresh ready handle while keeping the
    // registry index and stable id. Failed reloads leave the previous entry intact.
    bool reloadTexture(AssetService& service, AssetHandle handle, std::string* error = nullptr);
    bool reloadMaterial(AssetService& service, AssetHandle handle, std::string* error = nullptr);
    bool reloadSprite(AssetService& service, AssetHandle handle, std::string* error = nullptr);
    bool addProceduralMaterial(AssetGuid guid, const ProceduralMaterialDesc& desc,
                               std::string* error = nullptr);
    bool addProceduralMesh(AssetGuid guid, const ProceduralMeshDesc& desc,
                           std::string* error = nullptr);
    // Copies a registered mesh back to CPU-side procedural vertex/index data.
    // Returns false when the GUID is unknown or the renderer runtime is absent.
    bool copyMesh(AssetGuid guid, std::vector<ProceduralVertex>& vertices,
                  std::vector<std::uint32_t>& indices, std::string* error = nullptr) const;
    // Removes an unreferenced mesh and compacts the render scene. The next
    // renderer asset update releases its GPU buffers. `removeMesh` is the
    // physical-GUID removal entry point used by variant switches.
    bool removeMesh(AssetGuid physical, std::string* error = nullptr);
    bool removeProceduralMesh(AssetGuid guid, std::string* error = nullptr);
    bool removeMaterial(AssetGuid physical, std::string* error = nullptr);
    bool removeImage(AssetGuid physical, std::string* error = nullptr);
    bool removeSprite(AssetGuid physical, std::string* error = nullptr);
    // Marks the render scene dirty after an alias switch that reuses an
    // already-registered physical asset.
    void bumpRevision() noexcept;
    // Defers removal until update() observes the mesh unreferenced. Re-adding
    // the mesh before then cancels the request.
    bool queueProceduralMeshRemoval(AssetGuid guid, std::string* error = nullptr);
    bool addProceduralImage(AssetGuid guid, const ProceduralImageDesc& desc,
                            std::string* error = nullptr);
    bool updateProceduralImage(AssetGuid guid, const ProceduralImageDesc& desc,
                               std::string* error = nullptr);
    bool update(std::string* error = nullptr);
    bool applyTextureResidency(std::string* error = nullptr);

    bool ensurePlaceholders(std::string* error = nullptr);
    void clearSceneObjects() noexcept;
    void clear();

    std::size_t pendingCount() const noexcept;
    bool hasPending(AssetGuid physical) const noexcept;
    // Cancels a pending material/sprite registration and releases its texture
    // handles. The caller still owns the material/sprite handle.
    bool cancelPending(AssetGuid physical);
    std::size_t deferredMeshRemovalCount() const noexcept;

    std::size_t meshCount() const noexcept;
    std::size_t materialCount() const noexcept;
    std::size_t imageCount() const noexcept;
    std::size_t sceneObjectCount() const noexcept;
    std::uint64_t meshId(AssetGuid guid) const noexcept;
    std::uint64_t materialId(AssetGuid guid) const noexcept;
    std::uint64_t imageId(AssetGuid guid) const noexcept;
    // Physical image GUIDs referenced by a registered material, deduplicated in
    // baseColor/metallicRoughness/normal/occlusion/emissive order.
    std::vector<AssetGuid> materialTextures(AssetGuid guid) const;
    // Changes the residency usage of an already registered texture while
    // preserving its cell and importance.
    bool setTextureUsage(AssetGuid guid, TextureUsage usage, std::string* error = nullptr);
    std::optional<std::uint32_t> meshIndex(AssetGuid guid) const noexcept;
    std::optional<std::uint32_t> materialIndex(AssetGuid guid) const noexcept;
    std::optional<std::uint32_t> imageIndex(AssetGuid guid) const noexcept;
    const SpriteView* sprite(AssetGuid guid) const noexcept;
    std::optional<std::uint32_t> resolveMeshView(std::uint32_t meshIndex,
                                                 std::uint32_t materialIndex,
                                                 std::int32_t submeshIndex,
                                                 std::string* error = nullptr);
    std::optional<std::uint32_t> resolveMeshView(std::uint32_t meshIndex,
                                                 std::span<const std::uint32_t> materialIndices,
                                                 std::string* error = nullptr);
    std::uint64_t revision() const noexcept;

    TextureResidencyService& textureResidency() noexcept;
    const TextureResidencyService& textureResidency() const noexcept;

    std::optional<LightCookieImage> lightCookie(AssetGuid guid) const noexcept;
    const LightIesProfile* lightIes(AssetGuid guid) const noexcept;

    hbg::render::RenderScene* scene() noexcept;
    const hbg::render::RenderScene* scene() const noexcept;
    // Sprite counts are exposed without leaking the renderer scene header to
    // gameplay hosts that append transient sprites every frame.
    std::size_t sceneSpriteCount() const noexcept;
    void truncateSceneSprites(std::size_t count) noexcept;

  private:
    void processDeferredMeshRemovals();

    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace hbn::asset
