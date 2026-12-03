#include <hbn/scene/planar_light_resolve.hpp>

#include <hbn/asset/asset.hpp>
#include <hbn/asset/render_assets.hpp>
#include <hbn/render/world_transform.hpp>
#include <hbn/scene/planar_light_geometry.hpp>
#include <hbn/world/world.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <optional>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#if defined(HBN_HAS_HBG)
#include <hbn/components/render.hpp>
#endif

#if defined(HBN_HAS_HBG) || defined(HBN_HAS_HDRP)
#include <render/scene/render_scene.h>
#endif

namespace hbn::scene {
namespace {

bool fail(std::string* error, std::string message) {
    if (error != nullptr) {
        *error = std::move(message);
    }
    return false;
}

constexpr std::uint64_t kPlanarCacheVersion = 0x9e3779b97f4a7c15ull;
constexpr float kDegreesToRadians = 0.01745329251994329577f;
constexpr float kGeometryEpsilon = 1.0e-6f;

struct GuidHash {
    std::size_t operator()(const asset::AssetGuid& guid) const noexcept {
        std::size_t hash = 1469598103934665603ull;
        for (const std::uint8_t byte : guid.bytes) {
            hash ^= byte;
            hash *= 1099511628211ull;
        }
        return hash;
    }
};

void hashMix(std::uint64_t& hash, const std::uint64_t value) noexcept {
    hash ^= value;
    hash *= 1099511628211ull;
}

void hashFloat(std::uint64_t& hash, const float value) noexcept {
    std::uint32_t bits = 0;
    std::memcpy(&bits, &value, sizeof(bits));
    hashMix(hash, bits);
}

void hashVec2(std::uint64_t& hash, const Vec2& value) noexcept {
    hashFloat(hash, value.x);
    hashFloat(hash, value.y);
}

void hashVec4(std::uint64_t& hash, const Vec4& value) noexcept {
    hashFloat(hash, value.x);
    hashFloat(hash, value.y);
    hashFloat(hash, value.z);
    hashFloat(hash, value.w);
}

void hashMat4(std::uint64_t& hash, const Mat4& value) noexcept {
    for (const float entry : value.values) {
        hashFloat(hash, entry);
    }
}

void hashGuid(std::uint64_t& hash, const asset::AssetGuid& guid) noexcept {
    for (const std::uint8_t byte : guid.bytes) {
        hashMix(hash, byte);
    }
}

void hashPath(std::uint64_t& hash, const std::vector<Vec2>& path) noexcept {
    hashMix(hash, path.size());
    for (const Vec2& point : path) {
        hashVec2(hash, point);
    }
}

void hashLayers(std::uint64_t& hash,
                const std::array<std::int32_t, kMaxPlanarTargetSortingLayers>& layers,
                const std::uint8_t count) noexcept {
    hashMix(hash, count);
    for (const std::int32_t layer : layers) {
        hashMix(hash, static_cast<std::uint32_t>(layer));
    }
}

std::uint64_t hashLight(const PlanarLight& light) noexcept {
    std::uint64_t hash = kPlanarCacheVersion;
    hashMix(hash, static_cast<std::uint8_t>(light.shape));
    hashVec4(hash, light.color);
    hashFloat(hash, light.intensity);
    hashFloat(hash, light.falloffIntensity);
    hashFloat(hash, light.falloffDistance);
    hashFloat(hash, light.pointInnerRadius);
    hashFloat(hash, light.pointOuterRadius);
    hashFloat(hash, light.pointInnerAngle);
    hashFloat(hash, light.pointOuterAngle);
    hashPath(hash, light.shapePath);
    hashGuid(hash, light.cookie);
    hashMix(hash, static_cast<std::uint32_t>(light.blendStyle));
    hashMix(hash, static_cast<std::uint32_t>(light.lightOrder));
    hashMix(hash, static_cast<std::uint8_t>(light.overlapOperation));
    hashMix(hash, light.useNormalMap);
    hashFloat(hash, light.normalMapDistance);
    hashMix(hash, light.shadowsEnabled);
    hashFloat(hash, light.shadowIntensity);
    hashFloat(hash, light.shadowSoftness);
    hashFloat(hash, light.shadowSoftnessFalloff);
    hashMix(hash, light.volumetricEnabled);
    hashFloat(hash, light.volumeIntensity);
    hashMix(hash, light.volumetricShadows);
    hashFloat(hash, light.shadowVolumeIntensity);
    hashLayers(hash, light.targetSortingLayers, light.targetSortingLayerCount);
    hashMix(hash, light.lightLayerMask);
    hashMix(hash, light.enabled);
    return hash;
}

std::uint64_t hashCaster(const PlanarShadowCaster& caster) noexcept {
    std::uint64_t hash = kPlanarCacheVersion;
    hashGuid(hash, caster.sprite);
    hashPath(hash, caster.shapePath);
    hashFloat(hash, caster.alphaCutoff);
    hashMix(hash, caster.castsShadows);
    hashMix(hash, caster.selfShadows);
    hashLayers(hash, caster.targetSortingLayers, caster.targetSortingLayerCount);
    hashMix(hash, caster.lightLayerMask);
    hashMix(hash, caster.enabled);
    return hash;
}

void hashSpriteView(std::uint64_t& hash, const asset::SpriteView& view) noexcept {
    hashMix(hash, view.imageIndex);
    hashVec4(hash, view.rect);
    hashVec2(hash, view.pivot);
    hashFloat(hash, view.pixelsPerUnit);
    hashMix(hash, view.textureWidth);
    hashMix(hash, view.textureHeight);
    hashPath(hash, view.outline);
}

#if defined(HBN_HAS_HBG) || defined(HBN_HAS_HDRP)

#if defined(HBN_HAS_HBG)
using WorldMatrixComponent = components::LocalToWorld;
#else
using WorldMatrixComponent = WorldTransform;
#endif

const Mat4* entityWorldMatrix(const entt::registry& registry, const entt::entity entity) {
#if defined(HBN_HAS_HBG)
    const components::LocalToWorld* transform = registry.try_get<components::LocalToWorld>(entity);
#else
    const WorldTransform* transform = registry.try_get<WorldTransform>(entity);
#endif
    return transform != nullptr ? &transform->value : nullptr;
}

Vec4 spriteUvRect(const asset::SpriteView& view) noexcept {
    const float textureWidth = static_cast<float>(std::max(view.textureWidth, 1U));
    const float textureHeight = static_cast<float>(std::max(view.textureHeight, 1U));
    return Vec4{view.rect.x / textureWidth, view.rect.y / textureHeight,
                (view.rect.x + view.rect.z) / textureWidth,
                (view.rect.y + view.rect.w) / textureHeight};
}

Vec2 spriteSize(const asset::SpriteView& view) noexcept {
    const float pixelsPerUnit = view.pixelsPerUnit > 0.0f ? view.pixelsPerUnit : 100.0f;
    return Vec2{view.rect.z / pixelsPerUnit, view.rect.w / pixelsPerUnit};
}

hbg::render::PlanarLightShape renderShape(const PlanarLightShape shape) noexcept {
    return static_cast<hbg::render::PlanarLightShape>(shape);
}

hbg::render::PlanarLightStyle renderStyle(const PlanarLightStyle& style) noexcept {
    hbg::render::PlanarLightStyle result;
    result.enabled = style.enabled;
    result.blendMode = static_cast<hbg::render::PlanarLightBlendMode>(style.blendMode);
    result.maskChannel = static_cast<hbg::render::PlanarLightMaskChannel>(style.maskChannel);
    return result;
}

float degreesToRadians(const float degrees) noexcept {
    return std::clamp(degrees, 0.0f, 360.0f) * kDegreesToRadians;
}

void appendGeometry(hbg::render::RenderScene& scene, hbg::render::PlanarLight& light,
                    const CachedPlanarGeometry& geometry) {
    if (geometry.vertices.empty() || geometry.indices.empty()) {
        return;
    }
    light.vertexOffset = static_cast<std::uint32_t>(scene.planarLightVertices.size());
    light.vertexCount = static_cast<std::uint32_t>(geometry.vertices.size());
    light.indexOffset = static_cast<std::uint32_t>(scene.planarLightIndices.size());
    light.indexCount = static_cast<std::uint32_t>(geometry.indices.size());
    scene.planarLightVertices.reserve(scene.planarLightVertices.size() + geometry.vertices.size());
    for (const PlanarLightGeometryVertex& source : geometry.vertices) {
        hbg::render::PlanarLightVertex vertex;
        vertex.position = hbg::Vec3{source.position.x, source.position.y, source.position.z};
        vertex.color = hbg::Vec4{source.color.x, source.color.y, source.color.z, source.color.w};
        vertex.uv = hbg::Vec2{source.uv.x, source.uv.y};
        scene.planarLightVertices.push_back(vertex);
    }
    scene.planarLightIndices.reserve(scene.planarLightIndices.size() + geometry.indices.size());
    for (const std::uint32_t index : geometry.indices) {
        scene.planarLightIndices.push_back(light.vertexOffset + index);
    }
}

void buildLightGeometry(const PlanarLight& light, const asset::SpriteView* cookie,
                        CachedPlanarGeometry& cached) {
    cached.vertices.clear();
    cached.indices.clear();

    PlanarLightGeometry geometry;
    switch (light.shape) {
    case PlanarLightShape::Point:
        geometry = buildPlanarPointLightGeometry(light.pointOuterRadius);
        break;
    case PlanarLightShape::Freeform:
        geometry = buildPlanarFreeformLightGeometry(light.shapePath, light.falloffDistance);
        break;
    case PlanarLightShape::Sprite:
        if (cookie != nullptr) {
            geometry = buildPlanarSpriteLightGeometry(spriteSize(*cookie), cookie->pivot,
                                                      spriteUvRect(*cookie));
        }
        break;
    case PlanarLightShape::Global:
        break;
    }

    if (!geometry.empty()) {
        cached.vertices = std::move(geometry.vertices);
        cached.indices = std::move(geometry.indices);
    }
}

std::vector<Vec2> transformPath(const std::vector<Vec2>& path, const Mat4& world) {
    std::vector<Vec2> result;
    result.reserve(path.size());
    for (const Vec2& point : path) {
        const Vec3 transformed = hbg::transformPoint(world, hbg::Vec3{point.x, point.y, 0.0f});
        result.push_back(Vec2{transformed.x, transformed.y});
    }
    return result;
}

std::vector<Vec2> spriteOutline(const asset::SpriteView& view) {
    if (view.outline.size() >= 3) {
        std::vector<Vec2> worldOutline;
        worldOutline.reserve(view.outline.size());
        const Vec2 size = spriteSize(view);
        for (const Vec2& point : view.outline) {
            const Vec2 local{(point.x - view.pivot.x) * size.x,
                             (view.pivot.y - point.y) * size.y};
            worldOutline.push_back(local);
        }
        return worldOutline;
    }

    const Vec2 size = spriteSize(view);
    if (size.x <= kGeometryEpsilon || size.y <= kGeometryEpsilon) {
        return {};
    }
    return {
        Vec2{-view.pivot.x * size.x, -view.pivot.y * size.y},
        Vec2{(1.0f - view.pivot.x) * size.x, -view.pivot.y * size.y},
        Vec2{(1.0f - view.pivot.x) * size.x, (1.0f - view.pivot.y) * size.y},
        Vec2{-view.pivot.x * size.x, (1.0f - view.pivot.y) * size.y},
    };
}

void buildShadowPoints(const PlanarShadowCaster& caster, const asset::SpriteView* sprite,
                       const Mat4& world, CachedPlanarGeometry& cached) {
    cached.shadowPoints.clear();
    std::vector<Vec2> local;
    if (caster.shapePath.size() >= 3) {
        local = caster.shapePath;
    } else if (sprite != nullptr) {
        local = spriteOutline(*sprite);
    }
    if (local.size() < 3) {
        return;
    }
    cached.shadowPoints = cleanPlanarLightShapePath(transformPath(local, world));
}

void onPlanarLightDestroyed(entt::registry& registry, const entt::entity entity) {
    PlanarLightRuntime* runtime = registry.ctx().find<PlanarLightRuntime>();
    if (runtime == nullptr) {
        return;
    }
    const PersistentId* id = registry.try_get<PersistentId>(entity);
    if (id != nullptr) {
        runtime->cache.erase(*id);
    }
}

void onPlanarShadowCasterDestroyed(entt::registry& registry, const entt::entity entity) {
    onPlanarLightDestroyed(registry, entity);
}

#endif

} // namespace

struct PlanarLightResolveSystem::Impl {
    struct LoadedSprite {
        asset::AssetHandle handle;
        bool submitted = false;
    };

    enum class SpriteLookup { Missing, Pending, Ready };

    std::unordered_map<asset::AssetGuid, LoadedSprite, GuidHash> sprites;
    asset::AssetService* service = nullptr;
    World* world = nullptr;
    PlanarLightStats stats;

    void clearRuntimeCache() noexcept {
        if (world == nullptr) {
            return;
        }
        entt::registry& registry = world->registry();
        if (PlanarLightRuntime* runtime = registry.ctx().find<PlanarLightRuntime>()) {
            runtime->styles = PlanarLightSettings{}.styles;
            runtime->cache.clear();
            runtime->stats = {};
        }
        world = nullptr;
    }

    void releaseLoadedSprites() noexcept {
        if (service != nullptr && service->initialized()) {
            for (const auto& [guid, loaded] : sprites) {
                (void)guid;
                if (loaded.handle.valid()) {
                    service->release(loaded.handle);
                }
            }
        }
        service = nullptr;
        sprites.clear();
    }

    SpriteLookup spriteViewFor(asset::AssetService& assets, asset::RenderAssetRegistry& registry,
                               const asset::AssetGuid& guid, const asset::SpriteView*& view) {
        view = nullptr;
        if (!guid.valid()) {
            return SpriteLookup::Missing;
        }
        auto& loaded = sprites[guid];
        if (!loaded.handle.valid()) {
            const std::optional<asset::AssetInfo> info = assets.findByGuid(guid);
            if (!info) {
                return SpriteLookup::Missing;
            }
            loaded.handle = assets.load(info->address, asset::AssetKind::Sprite);
            if (!loaded.handle.valid()) {
                return SpriteLookup::Missing;
            }
        }
        const asset::AssetState state = assets.state(loaded.handle);
        if (state == asset::AssetState::Failed || state == asset::AssetState::Invalid) {
            return SpriteLookup::Missing;
        }
        if (state != asset::AssetState::Ready) {
            return SpriteLookup::Pending;
        }
        if (!loaded.submitted) {
            std::string localError;
            if (!registry.addSpriteAsync(assets, loaded.handle, 0, &localError)) {
                loaded.submitted = true;
                return SpriteLookup::Missing;
            }
            loaded.submitted = true;
        }
        view = registry.sprite(guid);
        if (view == nullptr || !view->valid || view->textureWidth == 0 ||
            view->textureHeight == 0) {
            view = nullptr;
            return SpriteLookup::Pending;
        }
        return SpriteLookup::Ready;
    }
};

PlanarLightResolveSystem::PlanarLightResolveSystem() : impl_(std::make_unique<Impl>()) {}

PlanarLightResolveSystem::~PlanarLightResolveSystem() { reset(); }

void PlanarLightResolveSystem::reset() noexcept {
    impl_->clearRuntimeCache();
    impl_->releaseLoadedSprites();
    impl_->stats = {};
}

const PlanarLightStats& PlanarLightResolveSystem::stats() const noexcept { return impl_->stats; }

bool PlanarLightResolveSystem::update(World& world, asset::AssetService& assets,
                                      asset::RenderAssetRegistry& registry, std::string* error) {
#if !(defined(HBN_HAS_HBG) || defined(HBN_HAS_HDRP))
    (void)world;
    (void)assets;
    (void)registry;
    return fail(error, "hbg renderer is unavailable");
#else
    if (error != nullptr) {
        error->clear();
    }
    if (impl_->world != nullptr && impl_->world != &world) {
        impl_->clearRuntimeCache();
    }
    if (impl_->service != nullptr && impl_->service != &assets) {
        impl_->releaseLoadedSprites();
    }
    impl_->service = &assets;
    impl_->world = &world;
    impl_->stats = {};

    hbg::render::RenderScene* renderScene = registry.scene();
    if (renderScene == nullptr) {
        return fail(error, "render assets are unavailable");
    }
    renderScene->planarLights.clear();
    renderScene->planarLightVertices.clear();
    renderScene->planarLightIndices.clear();
    renderScene->planarShadowCasters.clear();
    renderScene->planarShadowPoints.clear();

    entt::registry& registryWorld = world.registry();
    PlanarLightRuntime& runtime = [&registryWorld]() -> PlanarLightRuntime& {
        if (auto* existing = registryWorld.ctx().find<PlanarLightRuntime>()) {
            return *existing;
        }
        return registryWorld.ctx().emplace<PlanarLightRuntime>();
    }();
    if (!runtime.observersInstalled) {
        registryWorld.on_destroy<PlanarLight>().connect<&onPlanarLightDestroyed>();
        registryWorld.on_destroy<PlanarShadowCaster>().connect<&onPlanarShadowCasterDestroyed>();
        runtime.observersInstalled = true;
    }

    runtime.styles = PlanarLightSettings{}.styles;
    const auto settingsView = registryWorld.view<PlanarLightSettings>(entt::exclude<Disabled>);
    runtime.stats = {};
    runtime.stats.settings = settingsView.size_hint();
    if (settingsView.begin() != settingsView.end()) {
        const entt::entity settingsEntity = *settingsView.begin();
        runtime.styles = registryWorld.get<PlanarLightSettings>(settingsEntity).styles;
    }
    for (std::size_t index = 0; index < runtime.styles.size(); ++index) {
        renderScene->planarLightStyles[index] = renderStyle(runtime.styles[index]);
    }

    const auto lightView =
        registryWorld.view<PlanarLight, WorldMatrixComponent>(entt::exclude<Disabled>);
    const auto casterView =
        registryWorld.view<PlanarShadowCaster, WorldMatrixComponent>(entt::exclude<Disabled>);
    runtime.stats.lights = lightView.size_hint();
    runtime.stats.shadowCasters = casterView.size_hint();
    renderScene->planarLights.reserve(lightView.size_hint());
    renderScene->planarShadowCasters.reserve(casterView.size_hint());

    const auto resolveSprite = [&](const asset::AssetGuid& guid,
                                   std::size_t& missing) -> const asset::SpriteView* {
        const asset::SpriteView* view = nullptr;
        switch (impl_->spriteViewFor(assets, registry, guid, view)) {
        case Impl::SpriteLookup::Missing:
            ++missing;
            return nullptr;
        case Impl::SpriteLookup::Pending:
            ++runtime.stats.pending;
            return nullptr;
        case Impl::SpriteLookup::Ready:
            return view;
        }
        return nullptr;
    };

    const auto process = [&](const entt::entity entity, const PlanarLight* light,
                             const PlanarShadowCaster* caster) {
        const Mat4* worldMatrix = entityWorldMatrix(registryWorld, entity);
        if (worldMatrix == nullptr) {
            ++runtime.stats.skipped;
            return;
        }

        if (light != nullptr && !light->enabled) {
            ++runtime.stats.skipped;
        }
        if (caster != nullptr && !caster->enabled) {
            ++runtime.stats.skipped;
        }

        const asset::SpriteView* cookieView = nullptr;
        const asset::SpriteView* casterSprite = nullptr;
        if (light != nullptr && light->enabled) {
            if (light->cookie.valid()) {
                cookieView = resolveSprite(light->cookie, runtime.stats.missingCookies);
            } else if (light->shape == PlanarLightShape::Sprite) {
                ++runtime.stats.missingCookies;
            }
        }
        if (caster != nullptr && caster->enabled && caster->sprite.valid()) {
            casterSprite = resolveSprite(caster->sprite, runtime.stats.missingShadowSprites);
        }

        std::uint64_t hash = kPlanarCacheVersion;
        hashMix(hash, light != nullptr ? hashLight(*light) : 0ull);
        hashMix(hash, caster != nullptr ? hashCaster(*caster) : 0ull);
        hashMat4(hash, *worldMatrix);
        if (light != nullptr && light->enabled && light->shape == PlanarLightShape::Sprite) {
            if (cookieView != nullptr) {
                hashSpriteView(hash, *cookieView);
            } else {
                hashMix(hash, 0x6d697373696e67ull);
            }
        }
        if (caster != nullptr && caster->enabled && caster->shapePath.size() < 3) {
            if (casterSprite != nullptr) {
                hashSpriteView(hash, *casterSprite);
            } else {
                hashMix(hash, 0x736861646f77ull);
            }
        }

        CachedPlanarGeometry uncached;
        CachedPlanarGeometry* cached = &uncached;
        bool cacheHit = false;
        const PersistentId persistent = world.persistentId(entity);
        if (persistent.valid()) {
            auto [iterator, inserted] = runtime.cache.try_emplace(persistent);
            cached = &iterator->second;
            cacheHit = !inserted && iterator->second.hash == hash;
            if (cacheHit) {
                ++runtime.stats.cacheHits;
            } else {
                ++runtime.stats.cacheMisses;
            }
        } else {
            ++runtime.stats.uncached;
        }

        if (!cacheHit) {
            cached->hash = hash;
            cached->vertices.clear();
            cached->indices.clear();
            cached->shadowPoints.clear();
            if (light != nullptr && light->enabled) {
                buildLightGeometry(*light, cookieView, *cached);
            }
            if (caster != nullptr && caster->enabled) {
                buildShadowPoints(*caster, casterSprite, *worldMatrix, *cached);
            }
        }

        if (light != nullptr && light->enabled && light->shape != PlanarLightShape::Global &&
            cached->vertices.empty()) {
            ++runtime.stats.skipped;
        }
        if (caster != nullptr && caster->enabled && cached->shadowPoints.empty()) {
            ++runtime.stats.skipped;
        }

        if (light != nullptr && light->enabled) {
            hbg::render::PlanarLight resolved;
            resolved.shape = renderShape(light->shape);
            for (std::size_t index = 0; index < worldMatrix->values.size(); ++index) {
                resolved.world.values[index] = worldMatrix->values[index];
            }
            resolved.color =
                hbg::Vec4{light->color.x, light->color.y, light->color.z, light->color.w};
            resolved.intensity = light->intensity;
            resolved.falloffIntensity = light->falloffIntensity;
            resolved.falloffDistance = light->falloffDistance;
            resolved.pointInnerRadius = light->pointInnerRadius;
            resolved.pointOuterRadius = light->pointOuterRadius;
            resolved.pointInnerAngleRadians = degreesToRadians(light->pointInnerAngle);
            resolved.pointOuterAngleRadians = degreesToRadians(light->pointOuterAngle);
            resolved.blendStyle = std::clamp(light->blendStyle, 0, 3);
            resolved.lightOrder = light->lightOrder;
            resolved.overlapOperation = static_cast<hbg::render::PlanarLightOverlapOperation>(
                light->overlapOperation);
            resolved.useNormalMap = light->useNormalMap;
            resolved.normalMapDistance = light->normalMapDistance;
            resolved.cookieImageIndex =
                cookieView != nullptr ? static_cast<int>(cookieView->imageIndex) : -1;
            if (cookieView != nullptr) {
                const Vec4 uv = spriteUvRect(*cookieView);
                resolved.cookieUvRect = hbg::Vec4{uv.x, uv.y, uv.z, uv.w};
            } else {
                resolved.cookieUvRect = hbg::Vec4{0.0f, 0.0f, 1.0f, 1.0f};
            }
            resolved.shadowsEnabled = light->shadowsEnabled;
            resolved.shadowIntensity = light->shadowIntensity;
            resolved.shadowSoftness = light->shadowSoftness;
            resolved.shadowSoftnessFalloff = light->shadowSoftnessFalloff;
            resolved.volumetricEnabled = light->volumetricEnabled;
            resolved.volumeIntensity = light->volumeIntensity;
            resolved.volumetricShadowsEnabled = light->volumetricShadows;
            resolved.shadowVolumeIntensity = light->shadowVolumeIntensity;
            resolved.targetSortingLayers = light->targetSortingLayers;
            resolved.targetSortingLayerCount =
                std::min(light->targetSortingLayerCount,
                         static_cast<std::uint8_t>(kMaxPlanarTargetSortingLayers));
            resolved.lightLayerMask = light->lightLayerMask;
            appendGeometry(*renderScene, resolved, *cached);
            renderScene->planarLights.push_back(resolved);
            ++runtime.stats.resolvedLights;
        }

        if (caster != nullptr && caster->enabled && !cached->shadowPoints.empty()) {
            hbg::render::PlanarShadowCaster resolved;
            resolved.pointOffset = static_cast<std::uint32_t>(renderScene->planarShadowPoints.size());
            resolved.pointCount = static_cast<std::uint32_t>(cached->shadowPoints.size());
            resolved.imageIndex =
                casterSprite != nullptr ? static_cast<int>(casterSprite->imageIndex) : -1;
            if (casterSprite != nullptr) {
                const Vec4 uv = spriteUvRect(*casterSprite);
                resolved.uvRect = hbg::Vec4{uv.x, uv.y, uv.z, uv.w};
                const Vec2 size = spriteSize(*casterSprite);
                resolved.size = hbg::Vec2{size.x, size.y};
                resolved.pivot = hbg::Vec2{casterSprite->pivot.x, casterSprite->pivot.y};
            } else {
                resolved.uvRect = hbg::Vec4{0.0f, 0.0f, 1.0f, 1.0f};
                resolved.size = hbg::Vec2{1.0f, 1.0f};
                resolved.pivot = hbg::Vec2{0.5f, 0.5f};
            }
            for (std::size_t index = 0; index < worldMatrix->values.size(); ++index) {
                resolved.world.values[index] = worldMatrix->values[index];
            }
            resolved.alphaCutoff = caster->alphaCutoff;
            resolved.castsShadows = caster->castsShadows;
            resolved.selfShadows = caster->selfShadows;
            resolved.targetSortingLayers = caster->targetSortingLayers;
            resolved.targetSortingLayerCount =
                std::min(caster->targetSortingLayerCount,
                         static_cast<std::uint8_t>(kMaxPlanarTargetSortingLayers));
            resolved.lightLayerMask = caster->lightLayerMask;
            renderScene->planarShadowPoints.insert(renderScene->planarShadowPoints.end(),
                                                   cached->shadowPoints.begin(),
                                                   cached->shadowPoints.end());
            renderScene->planarShadowCasters.push_back(resolved);
            ++runtime.stats.resolvedShadowCasters;
        }
    };

    for (const entt::entity entity : lightView) {
        const PlanarLight* light = registryWorld.try_get<PlanarLight>(entity);
        const PlanarShadowCaster* caster = registryWorld.try_get<PlanarShadowCaster>(entity);
        process(entity, light, caster);
    }
    for (const entt::entity entity : casterView) {
        if (registryWorld.try_get<PlanarLight>(entity) != nullptr) {
            continue;
        }
        const PlanarShadowCaster* caster = registryWorld.try_get<PlanarShadowCaster>(entity);
        process(entity, nullptr, caster);
    }

    runtime.stats.cachedGeometries = runtime.cache.size();
    runtime.stats.vertices = renderScene->planarLightVertices.size();
    runtime.stats.indices = renderScene->planarLightIndices.size();
    runtime.stats.shadowPoints = renderScene->planarShadowPoints.size();
    impl_->stats = runtime.stats;
    return true;
#endif
}

} // namespace hbn::scene