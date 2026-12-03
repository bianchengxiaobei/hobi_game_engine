#pragma once

#include <hbn/core/ids.hpp>
#include <hbn/scene/components.hpp>
#include <hbn/scene/planar_light_geometry.hpp>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace hbn {

class World;

namespace asset {
class AssetService;
class RenderAssetRegistry;
} // namespace asset

namespace scene {

struct PlanarLightStats {
    std::size_t settings = 0;
    std::size_t lights = 0;
    std::size_t shadowCasters = 0;
    std::size_t resolvedLights = 0;
    std::size_t resolvedShadowCasters = 0;
    std::size_t skipped = 0;
    std::size_t pending = 0;
    std::size_t missingCookies = 0;
    std::size_t missingShadowSprites = 0;
    std::size_t cacheHits = 0;
    std::size_t cacheMisses = 0;
    std::size_t uncached = 0;
    std::size_t cachedGeometries = 0;
    std::size_t vertices = 0;
    std::size_t indices = 0;
    std::size_t shadowPoints = 0;
};

struct CachedPlanarGeometry {
    std::uint64_t hash = 0;
    std::vector<PlanarLightGeometryVertex> vertices;
    std::vector<std::uint32_t> indices;
    std::vector<Vec2> shadowPoints;
};

struct PlanarLightRuntime {
    std::array<PlanarLightStyle, kMaxPlanarLightStyles> styles = PlanarLightSettings{}.styles;
    std::unordered_map<PersistentId, CachedPlanarGeometry, PersistentIdHash> cache;
    PlanarLightStats stats;
    bool observersInstalled = false;
};

// Resolves PlanarLight/PlanarShadowCaster entities into RenderScene::planar*.
// Cookie sprites are loaded through AssetService and referenced through the
// render asset registry. Call reset() before shutting those services down.
class PlanarLightResolveSystem {
  public:
    PlanarLightResolveSystem();
    ~PlanarLightResolveSystem();

    PlanarLightResolveSystem(const PlanarLightResolveSystem&) = delete;
    PlanarLightResolveSystem& operator=(const PlanarLightResolveSystem&) = delete;
    PlanarLightResolveSystem(PlanarLightResolveSystem&&) = delete;
    PlanarLightResolveSystem& operator=(PlanarLightResolveSystem&&) = delete;

    bool update(World& world, asset::AssetService& assets, asset::RenderAssetRegistry& registry,
                std::string* error = nullptr);
    void reset() noexcept;

    const PlanarLightStats& stats() const noexcept;

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace scene
} // namespace hbn