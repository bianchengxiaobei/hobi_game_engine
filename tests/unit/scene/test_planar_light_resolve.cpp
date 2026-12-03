#include <doctest/doctest.h>

#include <hbn/asset/asset.hpp>
#include <hbn/asset/render_assets.hpp>
#include <hbn/scene/components.hpp>
#include <hbn/scene/planar_light_resolve.hpp>
#include <hbn/scene/sprite_resolve.hpp>
#include <hbn/world/world.hpp>

#include <algorithm>
#include <limits>
#include <string>
#include <vector>

#if defined(HBN_HAS_HBG)
#include <hbn/components/render.hpp>
#include <render/scene/render_scene.h>
#elif defined(HBN_HAS_HDRP)
#include <hbn/render/world_transform.hpp>
#include <render/scene/render_scene.h>
#endif

#if defined(HBN_HAS_HBG) || defined(HBN_HAS_HDRP)

namespace {

#if defined(HBN_HAS_HBG)
using TransformComponent = hbn::components::LocalToWorld;
#else
using TransformComponent = hbn::WorldTransform;
#endif

entt::entity makeTransformedEntity(hbn::World& world, const hbn::PersistentId id,
                                   const float x = 0.0F, const float y = 0.0F) {
    entt::entity entity = world.registry().create();
    world.registry().emplace<hbn::PersistentId>(entity, id);
    TransformComponent transform;
    transform.value.values[12] = x;
    transform.value.values[13] = y;
    world.registry().emplace<TransformComponent>(entity, transform);
    return entity;
}

} // namespace

TEST_CASE("sprite lighting resolves lit normal map and strength") {
    hbn::asset::SpriteView view;
    view.textureWidth = 64;
    view.textureHeight = 64;
    view.secondaryTextures.push_back(
        hbn::asset::SpriteSecondaryTextureView{"_AlphaTex", {}, 4, 0, true});
    view.secondaryTextures.push_back(
        hbn::asset::SpriteSecondaryTextureView{"_normalMap", {}, 3, 1, true});
    view.secondaryTextures.push_back(
        hbn::asset::SpriteSecondaryTextureView{"_NormalMap", {}, 9, 2, true});

    hbn::SpriteRenderer renderer;
    renderer.lit = false;
    renderer.normalMapStrength = 0.25F;
    const hbn::scene::SpriteLighting lighting = hbn::scene::resolveSpriteLighting(view, renderer);
    CHECK_FALSE(lighting.lit);
    CHECK(lighting.normalImageIndex == 9);
    CHECK(lighting.normalMapStrength == doctest::Approx(0.25F));

    view.secondaryTextures[2].valid = false;
    const hbn::scene::SpriteLighting invalid =
        hbn::scene::resolveSpriteLighting(view, renderer);
    CHECK(invalid.normalImageIndex == -1);
    CHECK_FALSE(invalid.lit);
}

TEST_CASE("planar light resolve writes styles geometry and cache stats") {
    hbn::World world;
    hbn::asset::AssetService assets;
    hbn::asset::RenderAssetRegistry renderAssets;
    REQUIRE(renderAssets.scene() != nullptr);

    entt::entity settingsEntity = world.registry().create();
    hbn::PlanarLightSettings settings;
    settings.styles[1].enabled = false;
    settings.styles[2].blendMode = hbn::PlanarLightBlendMode::Subtractive;
    world.registry().emplace<hbn::PlanarLightSettings>(settingsEntity, settings);

    const entt::entity entity =
        makeTransformedEntity(world, hbn::PersistentId(11), 4.0F, 5.0F);
    hbn::PlanarLight light;
    light.shape = hbn::PlanarLightShape::Point;
    light.color = hbn::Vec4{0.25F, 0.5F, 0.75F, 1.0F};
    light.intensity = 2.0F;
    light.falloffIntensity = 0.4F;
    light.pointOuterRadius = 2.0F;
    light.pointInnerAngle = 30.0F;
    light.pointOuterAngle = 90.0F;
    light.blendStyle = 2;
    light.lightOrder = 7;
    light.useNormalMap = true;
    light.normalMapDistance = 4.0F;
    light.targetSortingLayers[0] = 3;
    light.targetSortingLayerCount = 1;
    light.lightLayerMask = 0x0004U;
    world.registry().emplace<hbn::PlanarLight>(entity, light);

    hbn::scene::PlanarLightResolveSystem resolver;
    std::string error;
    REQUIRE_MESSAGE(resolver.update(world, assets, renderAssets, &error), error);

    const auto* scene = renderAssets.scene();
    REQUIRE(scene != nullptr);
    REQUIRE(scene->planarLights.size() == 1);
    const hbg::render::PlanarLight& resolved = scene->planarLights.front();
    CHECK(resolved.shape == hbg::render::PlanarLightShape::Point);
    CHECK(resolved.world.values[12] == doctest::Approx(4.0F));
    CHECK(resolved.world.values[13] == doctest::Approx(5.0F));
    CHECK(resolved.color == (hbg::Vec4{0.25F, 0.5F, 0.75F, 1.0F}));
    CHECK(resolved.intensity == doctest::Approx(2.0F));
    CHECK(resolved.pointOuterRadius == doctest::Approx(2.0F));
    CHECK(resolved.pointInnerAngleRadians ==
          doctest::Approx(30.0F * 0.01745329251994329577F));
    CHECK(resolved.pointOuterAngleRadians ==
          doctest::Approx(90.0F * 0.01745329251994329577F));
    CHECK(resolved.blendStyle == 2);
    CHECK(resolved.lightOrder == 7);
    CHECK(resolved.useNormalMap);
    CHECK(resolved.normalMapDistance == doctest::Approx(4.0F));
    CHECK(resolved.lightLayerMask == 0x0004U);
    CHECK(resolved.targetSortingLayerCount == 1);
    CHECK(resolved.targetSortingLayers[0] == 3);
    CHECK(resolved.vertexCount == 4);
    CHECK(resolved.indexCount == 6);
    REQUIRE(scene->planarLightVertices.size() == 4);
    CHECK(scene->planarLightVertices[0].position == (hbg::Vec3{-2.0F, -2.0F, 0.0F}));
    CHECK(scene->planarLightVertices[2].position == (hbg::Vec3{2.0F, 2.0F, 0.0F}));
    CHECK(scene->planarLightIndices == std::vector<std::uint32_t>{0, 1, 2, 0, 2, 3});

    CHECK(scene->planarLightStyles[0].enabled);
    CHECK_FALSE(scene->planarLightStyles[1].enabled);
    CHECK(scene->planarLightStyles[2].blendMode == hbg::render::PlanarLightBlendMode::Subtractive);

    hbn::scene::PlanarLightRuntime& runtime =
        world.registry().ctx().get<hbn::scene::PlanarLightRuntime>();
    CHECK(runtime.stats.cacheMisses == 1);
    CHECK(runtime.stats.cacheHits == 0);
    CHECK(runtime.stats.cachedGeometries == 1);
    CHECK(resolver.stats().resolvedLights == 1);

    REQUIRE_MESSAGE(resolver.update(world, assets, renderAssets, &error), error);
    CHECK(runtime.stats.cacheMisses == 0);
    CHECK(runtime.stats.cacheHits == 1);
    CHECK(scene->planarLights.size() == 1);
    CHECK(scene->planarLights.front().vertexCount == 4);

    resolver.reset();
    CHECK(runtime.cache.empty());
    CHECK(runtime.stats.cachedGeometries == 0);
}

TEST_CASE("planar light resolve invalidates cache on component and transform changes") {
    hbn::World world;
    hbn::asset::AssetService assets;
    hbn::asset::RenderAssetRegistry renderAssets;
    REQUIRE(renderAssets.scene() != nullptr);

    const entt::entity entity =
        makeTransformedEntity(world, hbn::PersistentId(12), 1.0F, 2.0F);
    hbn::PlanarLight light;
    light.pointOuterRadius = 1.0F;
    world.registry().emplace<hbn::PlanarLight>(entity, light);
    hbn::scene::PlanarLightResolveSystem resolver;
    std::string error;
    REQUIRE_MESSAGE(resolver.update(world, assets, renderAssets, &error), error);

    hbn::scene::PlanarLightRuntime& runtime =
        world.registry().ctx().get<hbn::scene::PlanarLightRuntime>();
    auto* scene = renderAssets.scene();
    REQUIRE(scene != nullptr);
    CHECK(runtime.stats.cacheMisses == 1);
    CHECK(scene->planarLightVertices[2].position.x == doctest::Approx(1.0F));

    light.pointOuterRadius = 3.0F;
    world.registry().emplace_or_replace<hbn::PlanarLight>(entity, light);
    REQUIRE_MESSAGE(resolver.update(world, assets, renderAssets, &error), error);
    CHECK(runtime.stats.cacheMisses == 1);
    CHECK(runtime.stats.cacheHits == 0);
    CHECK(scene->planarLightVertices[2].position.x == doctest::Approx(3.0F));

    TransformComponent transform;
    transform.value.values[12] = 8.0F;
    transform.value.values[13] = 9.0F;
    world.registry().emplace_or_replace<TransformComponent>(entity, transform);
    REQUIRE_MESSAGE(resolver.update(world, assets, renderAssets, &error), error);
    CHECK(runtime.stats.cacheMisses == 1);
    CHECK(scene->planarLights.front().world.values[12] == doctest::Approx(8.0F));
    CHECK(scene->planarLights.front().world.values[13] == doctest::Approx(9.0F));

    REQUIRE_MESSAGE(resolver.update(world, assets, renderAssets, &error), error);
    CHECK(runtime.stats.cacheMisses == 0);
    CHECK(runtime.stats.cacheHits == 1);
}

TEST_CASE("planar light resolve drops cached geometry when the entity is destroyed") {
    hbn::World world;
    hbn::asset::AssetService assets;
    hbn::asset::RenderAssetRegistry renderAssets;
    REQUIRE(renderAssets.scene() != nullptr);

    const entt::entity entity = makeTransformedEntity(world, hbn::PersistentId(13));
    world.registry().emplace<hbn::PlanarLight>(entity, hbn::PlanarLight{});
    hbn::scene::PlanarLightResolveSystem resolver;
    std::string error;
    REQUIRE_MESSAGE(resolver.update(world, assets, renderAssets, &error), error);

    hbn::scene::PlanarLightRuntime& runtime =
        world.registry().ctx().get<hbn::scene::PlanarLightRuntime>();
    REQUIRE(runtime.cache.size() == 1);
    world.registry().destroy(entity);
    CHECK(runtime.cache.empty());
}

TEST_CASE("planar shadow caster geometry uses local paths and world transforms") {
    hbn::World world;
    hbn::asset::AssetService assets;
    hbn::asset::RenderAssetRegistry renderAssets;
    REQUIRE(renderAssets.scene() != nullptr);

    const entt::entity entity =
        makeTransformedEntity(world, hbn::PersistentId(14), 5.0F, 6.0F);
    hbn::PlanarShadowCaster caster;
    caster.shapePath = {{-1.0F, -1.0F}, {1.0F, -1.0F}, {1.0F, 1.0F}, {-1.0F, 1.0F}};
    caster.alphaCutoff = 0.35F;
    caster.selfShadows = true;
    caster.targetSortingLayers[0] = 2;
    caster.targetSortingLayerCount = 1;
    caster.lightLayerMask = 0x0002U;
    world.registry().emplace<hbn::PlanarShadowCaster>(entity, caster);
    hbn::scene::PlanarLightResolveSystem resolver;
    std::string error;
    REQUIRE_MESSAGE(resolver.update(world, assets, renderAssets, &error), error);

    auto* scene = renderAssets.scene();
    REQUIRE(scene != nullptr);
    REQUIRE(scene->planarShadowCasters.size() == 1);
    const hbg::render::PlanarShadowCaster& resolved = scene->planarShadowCasters.front();
    CHECK(resolved.pointOffset == 0);
    CHECK(resolved.pointCount == 4);
    CHECK(resolved.alphaCutoff == doctest::Approx(0.35F));
    CHECK(resolved.selfShadows);
    CHECK(resolved.targetSortingLayerCount == 1);
    CHECK(resolved.targetSortingLayers[0] == 2);
    CHECK(resolved.lightLayerMask == 0x0002U);
    REQUIRE(scene->planarShadowPoints.size() == 4);
    float minimumX = std::numeric_limits<float>::max();
    float maximumX = std::numeric_limits<float>::lowest();
    float minimumY = std::numeric_limits<float>::max();
    float maximumY = std::numeric_limits<float>::lowest();
    for (const hbg::Vec2& point : scene->planarShadowPoints) {
        minimumX = std::min(minimumX, point.x);
        maximumX = std::max(maximumX, point.x);
        minimumY = std::min(minimumY, point.y);
        maximumY = std::max(maximumY, point.y);
    }
    CHECK(minimumX == doctest::Approx(4.0F));
    CHECK(maximumX == doctest::Approx(6.0F));
    CHECK(minimumY == doctest::Approx(5.0F));
    CHECK(maximumY == doctest::Approx(7.0F));

    hbn::scene::PlanarLightRuntime& runtime =
        world.registry().ctx().get<hbn::scene::PlanarLightRuntime>();
    CHECK(runtime.stats.shadowCasters == 1);
    CHECK(runtime.stats.resolvedShadowCasters == 1);
    CHECK(runtime.stats.cacheMisses == 1);

    caster.shapePath = {{-2.0F, -2.0F}, {2.0F, -2.0F}, {2.0F, 2.0F}};
    world.registry().emplace_or_replace<hbn::PlanarShadowCaster>(entity, caster);
    REQUIRE_MESSAGE(resolver.update(world, assets, renderAssets, &error), error);
    CHECK(runtime.stats.cacheMisses == 1);
    CHECK(runtime.stats.cacheHits == 0);
    CHECK(scene->planarShadowCasters.front().pointCount == 3);
}

#endif