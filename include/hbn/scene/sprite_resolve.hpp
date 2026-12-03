#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>

namespace hbn {
class World;
struct SpriteRenderer;
namespace asset {
class AssetService;
class RenderAssetRegistry;
struct SpriteView;
} // namespace asset
namespace scene {

struct SpriteLighting {
    bool lit = true;
    std::int32_t normalImageIndex = -1;
    float normalMapStrength = 1.0f;
};

[[nodiscard]] SpriteLighting resolveSpriteLighting(const asset::SpriteView& view,
                                                   const SpriteRenderer& renderer);

struct SpriteResolveStats {
    std::size_t renderers = 0;
    std::size_t resolved = 0;
    std::size_t pending = 0;
    std::size_t skipped = 0;
    std::size_t masks = 0;
    std::size_t colliders = 0;
};

// Resolves SpriteRenderer entities into hbg::render::RenderScene::sprites.
// The system owns the SpriteAsset handles it loads and releases them from
// reset()/the destructor; callers should destroy/reset it before shutting the
// AssetService down.
class SpriteResolveSystem {
  public:
    SpriteResolveSystem();
    ~SpriteResolveSystem();

    SpriteResolveSystem(const SpriteResolveSystem&) = delete;
    SpriteResolveSystem& operator=(const SpriteResolveSystem&) = delete;
    SpriteResolveSystem(SpriteResolveSystem&&) = delete;
    SpriteResolveSystem& operator=(SpriteResolveSystem&&) = delete;

    bool update(World& world, asset::AssetService& assets, asset::RenderAssetRegistry& registry,
                std::string* error = nullptr);
    void reset() noexcept;

    const SpriteResolveStats& stats() const noexcept;

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace scene
} // namespace hbn
