#include <doctest/doctest.h>

#include <hbn/asset/render_assets.hpp>
#include <hbn/scene/components.hpp>
#include <hbn/scene/scene_resolve.hpp>
#include <hbn/world/world.hpp>

#if defined(HBN_HAS_HBG)
#include <hbn/components/render.hpp>

TEST_CASE("scene resolve maps material property blocks to ecs overrides") {
    hbn::World world;
    hbn::asset::AssetService assets;
    hbn::asset::RenderAssetRegistry renderAssets;
    REQUIRE(renderAssets.scene() != nullptr);

    const entt::entity entity = world.registry().create();
    world.registry().emplace<hbn::PersistentId>(entity, hbn::PersistentId(11));
    world.registry().emplace<hbn::Name>(entity, hbn::Name{"MaterialOverride"});
    world.registry().emplace<hbn::MeshRenderer>(entity, hbn::MeshRenderer{});

    hbn::MaterialPropertyBlock block;
    block.properties.push_back(
        hbn::MaterialPropertyValue{"_BaseColor", {0.8F, 0.2F, 0.1F, 1.0F}, 4});
    block.properties.push_back(
        hbn::MaterialPropertyValue{"_EmissiveColor", {2.0F, 0.5F, 0.25F, 0.0F}, 3});
    block.properties.push_back(
        hbn::MaterialPropertyValue{"_AlphaCutoff", {0.4F, 0.0F, 0.0F, 0.0F}, 1});
    block.properties.push_back(
        hbn::MaterialPropertyValue{"_Metallic", {0.75F, 0.0F, 0.0F, 0.0F}, 1});
    block.properties.push_back(
        hbn::MaterialPropertyValue{"_Smoothness", {0.35F, 0.0F, 0.0F, 0.0F}, 1});
    world.registry().emplace<hbn::MaterialPropertyBlock>(entity, block);

    hbn::scene::SceneResolveSystem resolver;
    std::string error;
    REQUIRE_MESSAGE(resolver.update(world, renderAssets, &error), error);
    world.endFrame();

    const auto* baseColor =
        world.registry().try_get<hbn::components::HDRPMaterialPropertyBaseColor>(entity);
    REQUIRE(baseColor != nullptr);
    CHECK(baseColor->value.x == doctest::Approx(0.8F));
    CHECK(baseColor->value.y == doctest::Approx(0.2F));
    CHECK(baseColor->value.z == doctest::Approx(0.1F));
    CHECK(baseColor->value.w == doctest::Approx(1.0F));
    const auto* emissive =
        world.registry().try_get<hbn::components::HDRPMaterialPropertyEmissiveColor>(entity);
    REQUIRE(emissive != nullptr);
    CHECK(emissive->value.x == doctest::Approx(2.0F));
    CHECK(emissive->value.y == doctest::Approx(0.5F));
    CHECK(emissive->value.z == doctest::Approx(0.25F));
    const auto* alphaCutoff =
        world.registry().try_get<hbn::components::HDRPMaterialPropertyAlphaCutoff>(entity);
    REQUIRE(alphaCutoff != nullptr);
    CHECK(alphaCutoff->value == doctest::Approx(0.4F));
    const auto* metallic =
        world.registry().try_get<hbn::components::HDRPMaterialPropertyMetallic>(entity);
    REQUIRE(metallic != nullptr);
    CHECK(metallic->value == doctest::Approx(0.75F));
    const auto* smoothness =
        world.registry().try_get<hbn::components::HDRPMaterialPropertySmoothness>(entity);
    REQUIRE(smoothness != nullptr);
    CHECK(smoothness->value == doctest::Approx(0.35F));

    block.properties.resize(2);
    block.properties[0] = hbn::MaterialPropertyValue{"_BaseColor", {0.1F, 0.2F, 0.3F, 0.4F}, 4};
    block.properties[1] = hbn::MaterialPropertyValue{"_Metallic", {0.25F, 0.0F, 0.0F, 0.0F}, 1};
    world.registry().get<hbn::MaterialPropertyBlock>(entity) = block;
    REQUIRE_MESSAGE(resolver.update(world, renderAssets, &error), error);
    world.endFrame();

    REQUIRE(world.registry().try_get<hbn::components::HDRPMaterialPropertyBaseColor>(entity) !=
            nullptr);
    CHECK(world.registry().get<hbn::components::HDRPMaterialPropertyBaseColor>(entity).value.z ==
          doctest::Approx(0.3F));
    REQUIRE(world.registry().try_get<hbn::components::HDRPMaterialPropertyMetallic>(entity) !=
            nullptr);
    CHECK(world.registry().get<hbn::components::HDRPMaterialPropertyMetallic>(entity).value ==
          doctest::Approx(0.25F));
    CHECK(world.registry().try_get<hbn::components::HDRPMaterialPropertyEmissiveColor>(entity) ==
          nullptr);
    CHECK(world.registry().try_get<hbn::components::HDRPMaterialPropertyAlphaCutoff>(entity) ==
          nullptr);
    CHECK(world.registry().try_get<hbn::components::HDRPMaterialPropertySmoothness>(entity) ==
          nullptr);

    world.registry().remove<hbn::MaterialPropertyBlock>(entity);
    REQUIRE_MESSAGE(resolver.update(world, renderAssets, &error), error);
    world.endFrame();

    CHECK(world.registry().try_get<hbn::components::HDRPMaterialPropertyBaseColor>(entity) ==
          nullptr);
    CHECK(world.registry().try_get<hbn::components::HDRPMaterialPropertyMetallic>(entity) ==
          nullptr);

    hbn::components::HDRPMaterialPropertyBaseColor direct;
    direct.value = hbg::Vec4{0.5F, 0.5F, 0.5F, 1.0F};
    world.registry().emplace<hbn::components::HDRPMaterialPropertyBaseColor>(entity, direct);
    REQUIRE_MESSAGE(resolver.update(world, renderAssets, &error), error);
    world.endFrame();
    REQUIRE(world.registry().try_get<hbn::components::HDRPMaterialPropertyBaseColor>(entity) !=
            nullptr);
    CHECK(world.registry().get<hbn::components::HDRPMaterialPropertyBaseColor>(entity).value.x ==
          doctest::Approx(0.5F));
}
#endif
