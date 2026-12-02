#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <filesystem>
#include <fstream>
#include <limits>
#include <string>

#if defined(HBN_HAS_HBG) || defined(HBN_HAS_HDRP)
#include <render/scene/render_scene.h>
#endif

#include <hbn/asset/render_assets.hpp>
#include <hbn/render/transform.hpp>
#include <hbn/scene/components.hpp>
#include <hbn/scene/scene_resolve.hpp>
#include <hbn/vfx/vfx.hpp>
#include <hbn/vfx/vfx_asset.hpp>
#include <hbn/world/components.hpp>
#include <hbn/world/world.hpp>

namespace {

std::size_t meshRendererCount(hbn::World& world) {
    return world.registry().view<hbn::MeshRenderer>().size();
}

void clearSprites(hbn::asset::RenderAssetRegistry& assets) {
#if defined(HBN_HAS_HBG) || defined(HBN_HAS_HDRP)
    if (hbg::render::RenderScene* scene = assets.scene(); scene != nullptr) {
        scene->sprites.clear();
    }
#else
    (void)assets;
#endif
}

std::size_t spriteCount(hbn::asset::RenderAssetRegistry& assets) {
#if defined(HBN_HAS_HBG) || defined(HBN_HAS_HDRP)
    if (hbg::render::RenderScene* scene = assets.scene(); scene != nullptr) {
        return scene->sprites.size();
    }
#else
    (void)assets;
#endif
    return 0;
}

} // namespace

TEST_CASE("portable vfx resolves gpu assets against an asset root") {
    const std::filesystem::path root =
        std::filesystem::temp_directory_path() / "hbn_vfx_asset_root_test";
    std::error_code error;
    std::filesystem::remove_all(root, error);
    std::filesystem::create_directories(root / "particles", error);
    {
        std::ofstream asset(root / "particles" / "spark.vfxb", std::ios::binary);
        asset << "vfxb";
    }

    hbn::vfx::VfxSystem vfx;
    CHECK(vfx.resolveAssetPath("particles/spark.vfxb") == "particles/spark.vfxb");
    vfx.setAssetRoot(root.string());
    const std::filesystem::path resolved(vfx.resolveAssetPath("particles/spark.vfxb"));
    CHECK(resolved == (root / "particles" / "spark.vfxb").lexically_normal());
    const std::filesystem::path absolute = root / "particles" / "spark.vfxb";
    CHECK(std::filesystem::path(vfx.resolveAssetPath(absolute.string())) ==
          absolute.lexically_normal());
    vfx.clearAssetRoot();
    std::filesystem::remove_all(root, error);
}

TEST_CASE("portable vfx parses effect assets") {
    constexpr std::string_view json = R"({
        "name": "asset sparks",
        "gpuAsset": "particles/asset_sparks.vfxb",
        "emissionRate": 48,
        "lifetime": 2.5,
        "startSpeed": 3,
        "gravity": [0, -4, 0],
        "size": 0.3,
        "duration": 4,
        "looping": false,
        "maxParticles": 64,
        "seed": 12,
        "color": [1, 0.5, 0.25, 1],
        "softParticles": true,
        "softDistance": 0.35,
        "unlit": false,
        "colorOverLife": [
            {"time": 0, "color": [1, 0.5, 0.25, 1]},
            {"time": 1, "color": [0, 0.2, 1, 0]}
        ],
        "sizeOverLife": [{"time": 0, "value": 0.5}, {"time": 1, "value": 2}],
        "alphaOverLife": {"keys": [{"time": 0, "value": 1}]},
        "emissionOverLife": [{"time": 0, "value": 0.25}, {"time": 1, "value": 1}],
        "lifetimeOverLife": []
    })";

    hbn::vfx::VfxEffectDesc effect;
    hbn::vfx::VfxEffectAssetMetadata metadata;
    std::string error;
    REQUIRE_MESSAGE(hbn::vfx::parseVfxEffectAsset(json, effect, metadata, &error), error);
    CHECK(effect.name == "asset sparks");
    CHECK(metadata.gpuAssetPath == "particles/asset_sparks.vfxb");
    CHECK(effect.emissionRate == doctest::Approx(48.0f));
    CHECK(effect.lifetime == doctest::Approx(2.5f));
    CHECK(effect.gravity.y == doctest::Approx(-4.0f));
    CHECK(effect.size == doctest::Approx(0.3f));
    CHECK_FALSE(effect.looping);
    CHECK(effect.maxParticles == 64);
    CHECK(effect.softDistance == doctest::Approx(0.35f));
    CHECK_FALSE(effect.unlit);
    CHECK(effect.colorOverLife.count == 2);
    CHECK(effect.sizeOverLife.keys[1].value == doctest::Approx(2.0f));
    CHECK(effect.alphaOverLife.count == 1);
    CHECK(effect.emissionOverLife.count == 2);
    CHECK(effect.lifetimeOverLife.empty());

    hbn::vfx::VfxEffectDesc invalid;
    CHECK_FALSE(hbn::vfx::parseVfxEffectAsset(
        R"({"sizeOverLife":[{"time":1,"value":1},{"time":0,"value":2}]})", invalid, &error));
    CHECK_FALSE(error.empty());
}

TEST_CASE("portable vfx serializes effect assets") {
    hbn::vfx::VfxEffectDesc effect;
    effect.name = "roundtrip \"sparks\"";
    effect.emissionRate = 48.0F;
    effect.lifetime = 2.5F;
    effect.startSpeed = 3.0F;
    effect.gravity = hbn::Vec3{0.0F, -4.0F, 0.5F};
    effect.size = 0.3F;
    effect.duration = 4.0F;
    effect.looping = false;
    effect.maxParticles = 64;
    effect.seed = 12;
    effect.color = hbn::Vec4{1.0F, 0.5F, 0.25F, 1.0F};
    effect.softParticles = false;
    effect.softDistance = 0.35F;
    effect.unlit = false;
    effect.colorOverLife.setEndpoints(hbn::Vec4{1.0F, 0.5F, 0.25F, 1.0F},
                                      hbn::Vec4{0.0F, 0.2F, 1.0F, 0.0F});
    effect.sizeOverLife.setEndpoints(0.5F, 2.0F);
    effect.alphaOverLife.setConstant(1.0F);
    effect.emissionOverLife.setEndpoints(0.25F, 1.0F);
    effect.lifetimeOverLife.setConstant(1.0F);

    hbn::vfx::VfxEffectAssetMetadata metadata;
    metadata.gpuAssetPath = "particles/roundtrip.vfxb";
    const std::string json = hbn::vfx::serializeVfxEffectAsset(effect, metadata, true);
    CHECK(json.find("\"gpuAsset\"") != std::string::npos);
    CHECK(json.find("\\\"sparks\\\"") != std::string::npos);

    hbn::vfx::VfxEffectDesc loaded;
    hbn::vfx::VfxEffectAssetMetadata loadedMetadata;
    std::string error;
    REQUIRE_MESSAGE(hbn::vfx::parseVfxEffectAsset(json, loaded, loadedMetadata, &error), error);
    CHECK(loaded == effect);
    CHECK(loadedMetadata.gpuAssetPath == metadata.gpuAssetPath);

    const std::filesystem::path root =
        std::filesystem::temp_directory_path() / "hbn_vfx_serialize_test";
    std::error_code fsError;
    std::filesystem::remove_all(root, fsError);
    std::filesystem::create_directories(root, fsError);
    const std::filesystem::path path = root / "roundtrip.vfx.json";
    REQUIRE_MESSAGE(hbn::vfx::saveVfxEffectAssetFile(path.string(), effect, metadata, true, &error),
                    error);
    hbn::vfx::VfxEffectDesc fileLoaded;
    hbn::vfx::VfxEffectAssetMetadata fileMetadata;
    REQUIRE_MESSAGE(
        hbn::vfx::loadVfxEffectAssetFile(path.string(), fileLoaded, fileMetadata, &error), error);
    CHECK(fileLoaded == effect);
    CHECK(fileMetadata.gpuAssetPath == metadata.gpuAssetPath);

    CHECK_FALSE(hbn::vfx::saveVfxEffectAssetFile((root / "missing" / "bad.vfx.json").string(),
                                                 effect, metadata, true, &error));
    CHECK_FALSE(error.empty());

    hbn::vfx::VfxEffectDesc invalid = effect;
    invalid.lifetime = 0.0F;
    CHECK_FALSE(hbn::vfx::validateVfxEffectAsset(invalid, &error));
    CHECK_FALSE(error.empty());
    CHECK_FALSE(hbn::vfx::saveVfxEffectAssetFile((root / "invalid.vfx.json").string(), invalid,
                                                 metadata, true, &error));
    CHECK_FALSE(error.empty());
    invalid = effect;
    invalid.sizeOverLife.count = hbn::vfx::VfxFloatCurve::kMaxKeys + 1U;
    CHECK_FALSE(hbn::vfx::validateVfxEffectAsset(invalid, &error));
    CHECK_FALSE(error.empty());
    std::filesystem::remove_all(root, fsError);
}

TEST_CASE("portable vfx loads effect asset files") {
    const std::filesystem::path root =
        std::filesystem::temp_directory_path() / "hbn_vfx_effect_file_test";
    std::error_code fsError;
    std::filesystem::remove_all(root, fsError);
    std::filesystem::create_directories(root, fsError);
    const std::filesystem::path path = root / "spark.vfx.json";
    {
        std::ofstream asset(path, std::ios::binary);
        asset << R"({"name":"file sparks","emissionRate":24,"lifetime":0.5})";
    }

    hbn::vfx::VfxEffectDesc effect;
    std::string error;
    REQUIRE_MESSAGE(hbn::vfx::loadVfxEffectAssetFile(path.string(), effect, &error), error);
    CHECK(effect.name == "file sparks");
    CHECK(effect.emissionRate == doctest::Approx(24.0f));
    CHECK(effect.lifetime == doctest::Approx(0.5f));

    CHECK_FALSE(
        hbn::vfx::loadVfxEffectAssetFile((root / "missing.vfx.json").string(), effect, &error));
    CHECK_FALSE(error.empty());

    {
        std::ofstream asset(path, std::ios::binary);
        asset << R"({"sizeOverLife":[{"time":1,"value":1},{"time":0,"value":2}]})";
    }
    CHECK_FALSE(hbn::vfx::loadVfxEffectAssetFile(path.string(), effect, &error));
    CHECK(error.find("spark.vfx.json") != std::string::npos);
    std::filesystem::remove_all(root, fsError);
}

TEST_CASE("portable vfx resolves gpu companions by source then asset root") {
    const std::filesystem::path root =
        std::filesystem::temp_directory_path() / "hbn_vfx_companion_resolve";
    std::error_code fsError;
    std::filesystem::remove_all(root, fsError);
    const std::filesystem::path source = root / "effects" / "hero.vfx.json";
    const std::filesystem::path assetRoot = root / "assets";
    std::filesystem::create_directories(source.parent_path(), fsError);
    std::filesystem::create_directories(assetRoot, fsError);
    {
        std::ofstream sibling(source.parent_path() / "hero.vfxb", std::ios::binary);
        sibling << "sibling";
        std::ofstream rooted(assetRoot / "shared.vfxb", std::ios::binary);
        rooted << "rooted";
    }

    std::string resolved;
    REQUIRE(hbn::vfx::resolveVfxCompanionPath(source.string(), "hero.vfxb", assetRoot.string(),
                                              resolved));
    CHECK(resolved == (source.parent_path() / "hero.vfxb").lexically_normal().string());
    REQUIRE(hbn::vfx::resolveVfxCompanionPath(source.string(), "shared.vfxb", assetRoot.string(),
                                              resolved));
    CHECK(resolved == (assetRoot / "shared.vfxb").lexically_normal().string());
    CHECK_FALSE(hbn::vfx::resolveVfxCompanionPath(source.string(), "missing.vfxb",
                                                  assetRoot.string(), resolved));
    CHECK_FALSE(
        hbn::vfx::resolveVfxCompanionPath(source.string(), "", assetRoot.string(), resolved));
    std::filesystem::remove_all(root, fsError);
}

TEST_CASE("portable vfx loads effect assets through asset root") {
    const std::filesystem::path root =
        std::filesystem::temp_directory_path() / "hbn_vfx_effect_asset_test";
    std::error_code error;
    std::filesystem::remove_all(root, error);
    std::filesystem::create_directories(root, error);
    {
        std::ofstream asset(root / "spark.vfx.json", std::ios::binary);
        asset << R"({
            "name": "asset sparks",
            "emissionRate": 100,
            "lifetime": 1,
            "size": 0.2,
            "maxParticles": 8,
            "softParticles": true,
            "softDistance": 0.25,
            "color": [1, 0.25, 0.5, 1],
            "colorOverLife": [{"time": 0, "color": [1, 0.25, 0.5, 1]}],
            "sizeOverLife": [{"time": 0, "value": 1}],
            "alphaOverLife": [{"time": 0, "value": 1}]
        })";
    }

    hbn::World world;
    hbn::asset::RenderAssetRegistry assets;
    hbn::vfx::VfxSystem vfx;
    vfx.setAssetRoot(root.string());

    const entt::entity emitter = world.registry().create();
    world.registry().emplace<hbn::LocalTransform>(emitter, hbn::LocalTransform{});
    hbn::vfx::VfxEmitter component;
    component.effect.emissionRate = 0.0f;
    component.effect.maxParticles = 1;
    component.assetPath = "spark.vfx.json";
    world.registry().emplace<hbn::vfx::VfxEmitter>(emitter, component);

    clearSprites(assets);
    REQUIRE(vfx.update(world, assets, 0.02f));
    CHECK(vfx.activeParticles() > 0);
    if (assets.scene() != nullptr) {
        REQUIRE_FALSE(assets.scene()->sprites.empty());
        CHECK(assets.scene()->sprites.front().softDistance == doctest::Approx(0.25f));
    }
    std::filesystem::remove_all(root, error);
}

TEST_CASE("portable vfx simulates and emits batched billboard sprites") {
    hbn::World world;
    hbn::asset::RenderAssetRegistry assets;
    hbn::vfx::VfxSystem vfx;

    const entt::entity emitter = world.registry().create();
    hbn::LocalTransform transform;
    transform.position = hbn::Vec3{1.0f, 2.0f, 3.0f};
    world.registry().emplace<hbn::LocalTransform>(emitter, transform);

    hbn::vfx::VfxEmitter component;
    component.effect.name = "spark";
    component.effect.emissionRate = 100.0f;
    component.effect.lifetime = 0.1f;
    component.effect.maxParticles = 8;
    component.effect.seed = 7;
    component.effect.softDistance = 0.42f;
    world.registry().emplace<hbn::vfx::VfxEmitter>(emitter, component);

    clearSprites(assets);
    REQUIRE(vfx.update(world, assets, 0.02f));
    CHECK(vfx.activeEmitters() == 1);
    CHECK(vfx.activeParticles() == 2);
    CHECK(spriteCount(assets) == 2);
    if (assets.scene() != nullptr) {
        CHECK(assets.materialCount() == 0);
        CHECK(assets.meshCount() == 0);
        CHECK(assets.imageCount() == 2);
        CHECK(assets.scene()->sprites.front().softDistance == doctest::Approx(0.42f));
    }
    CHECK(meshRendererCount(world) == 0);
    CHECK(world.registry().view<hbn::SpriteRenderer>().size() == 0);
    CHECK(hbn::vfx::VfxEffectDesc{}.softDistance == doctest::Approx(0.1f));

    component.playing = false;
    world.registry().replace<hbn::vfx::VfxEmitter>(emitter, component);
    clearSprites(assets);
    REQUIRE(vfx.update(world, assets, 0.2f));
    CHECK(vfx.activeParticles() == 2);
    CHECK(spriteCount(assets) == 2);

    component.playing = true;
    world.registry().replace<hbn::vfx::VfxEmitter>(emitter, component);
    clearSprites(assets);
    REQUIRE(vfx.update(world, assets, 0.2f));
    CHECK(vfx.activeParticles() == 0);
    CHECK(spriteCount(assets) == 0);

    world.commands().removeComponent<hbn::vfx::VfxEmitter>(emitter);
    world.endFrame();
    clearSprites(assets);
    REQUIRE(vfx.update(world, assets, 0.0f));
    CHECK(vfx.activeEmitters() == 0);
    CHECK(spriteCount(assets) == 0);
}

TEST_CASE("portable vfx uses an explicit camera basis") {
    hbn::World world;
    hbn::asset::RenderAssetRegistry assets;
    hbn::vfx::VfxSystem vfx;

    hbn::vfx::VfxCameraBasis basis;
    basis.right = hbn::Vec3{0.0f, 1.0f, 0.0f};
    basis.up = hbn::Vec3{0.0f, 0.0f, 1.0f};
    basis.forward = hbn::Vec3{1.0f, 0.0f, 0.0f};
    vfx.setCameraBasis(basis);

    const entt::entity emitter = world.registry().create();
    world.registry().emplace<hbn::LocalTransform>(emitter, hbn::LocalTransform{});
    hbn::vfx::VfxEmitter component;
    component.effect.emissionRate = 100.0f;
    component.effect.lifetime = 1.0f;
    component.effect.maxParticles = 4;
    world.registry().emplace<hbn::vfx::VfxEmitter>(emitter, component);

    clearSprites(assets);
    REQUIRE(vfx.update(world, assets, 0.02f));
    REQUIRE(spriteCount(assets) > 0);
    if (assets.scene() != nullptr) {
        const auto& sprite = assets.scene()->sprites.front();
        CHECK(sprite.world.values[0] == doctest::Approx(basis.right.x));
        CHECK(sprite.world.values[1] == doctest::Approx(basis.right.y));
        CHECK(sprite.world.values[4] == doctest::Approx(basis.up.x));
        CHECK(sprite.world.values[8] == doctest::Approx(basis.forward.x));
    }
    vfx.clearCameraBasis();
}

TEST_CASE("portable vfx composes parent transforms") {
    hbn::World world;
    hbn::asset::RenderAssetRegistry assets;
    hbn::vfx::VfxSystem vfx;

    const entt::entity parent = world.registry().create();
    hbn::LocalTransform parentTransform;
    parentTransform.position = hbn::Vec3{10.0f, 0.0f, 0.0f};
    world.registry().emplace<hbn::LocalTransform>(parent, parentTransform);

    const entt::entity emitter = world.registry().create();
    hbn::LocalTransform local;
    local.position = hbn::Vec3{2.0f, 0.0f, 0.0f};
    world.registry().emplace<hbn::LocalTransform>(emitter, local);
    world.registry().emplace<hbn::Parent>(emitter, hbn::Parent{parent});
    REQUIRE(world.registry().try_get<hbn::Parent>(emitter) != nullptr);
    CHECK(world.registry().try_get<hbn::Parent>(emitter)->value == parent);
    hbn::vfx::VfxEmitter component;
    component.effect.emissionRate = 100.0f;
    component.effect.lifetime = 1.0f;
    component.effect.maxParticles = 4;
    world.registry().emplace<hbn::vfx::VfxEmitter>(emitter, component);

    clearSprites(assets);
    REQUIRE(vfx.update(world, assets, 0.02f));
    REQUIRE(spriteCount(assets) > 0);
    if (assets.scene() != nullptr) {
        CHECK(assets.scene()->sprites.front().world.values[12] ==
              doctest::Approx(12.0f).epsilon(0.01));
    }
}

TEST_CASE("playback controls update the emitter and restart portable particles") {
    hbn::World world;
    hbn::asset::RenderAssetRegistry assets;
    hbn::vfx::VfxSystem vfx;

    const entt::entity emitter = world.registry().create();
    world.registry().emplace<hbn::LocalTransform>(emitter, hbn::LocalTransform{});
    hbn::vfx::VfxEmitter component;
    component.effect.emissionRate = 100.0f;
    component.effect.lifetime = 1.0f;
    component.effect.maxParticles = 8;
    component.effect.seed = 3;
    world.registry().emplace<hbn::vfx::VfxEmitter>(emitter, component);

    clearSprites(assets);
    REQUIRE(vfx.update(world, assets, 0.02f));
    CHECK(vfx.activeParticles() == 2);
    CHECK(vfx.setPlayRate(world, emitter, 0.0f));
    CHECK_FALSE(vfx.setPlayRate(world, emitter, std::numeric_limits<float>::infinity()));
    clearSprites(assets);
    REQUIRE(vfx.update(world, assets, 0.02f));
    CHECK(vfx.activeParticles() == 2);

    CHECK(vfx.restart(world, emitter));
    REQUIRE(vfx.update(world, assets, 0.0f));
    CHECK(vfx.activeParticles() == 0);
    CHECK(world.registry().get<hbn::vfx::VfxEmitter>(emitter).restartRequested == false);

    CHECK(vfx.setPlayRate(world, emitter, 1.0f));
    clearSprites(assets);
    REQUIRE(vfx.update(world, assets, 0.02f));
    CHECK(vfx.activeParticles() == 2);
    CHECK(vfx.step(world, emitter));
    clearSprites(assets);
    REQUIRE(vfx.update(world, assets, 0.0f));
    CHECK(vfx.activeParticles() == 2);
    CHECK(world.registry().get<hbn::vfx::VfxEmitter>(emitter).stepRequested == false);

    CHECK(vfx.setPlaying(world, emitter, false));
    CHECK_FALSE(world.registry().get<hbn::vfx::VfxEmitter>(emitter).playing);
    CHECK_FALSE(vfx.setPlaying(world, entt::null, true));
}

TEST_CASE("portable vfx honors play on awake and non-looping duration") {
    hbn::World world;
    hbn::asset::RenderAssetRegistry assets;
    hbn::vfx::VfxSystem vfx;

    const entt::entity emitter = world.registry().create();
    world.registry().emplace<hbn::LocalTransform>(emitter, hbn::LocalTransform{});
    hbn::vfx::VfxEmitter component;
    component.playOnAwake = false;
    component.effect.emissionRate = 100.0f;
    component.effect.lifetime = 1.0f;
    component.effect.duration = 0.1f;
    component.effect.looping = false;
    component.effect.maxParticles = 16;
    world.registry().emplace<hbn::vfx::VfxEmitter>(emitter, component);

    clearSprites(assets);
    REQUIRE(vfx.update(world, assets, 0.02f));
    CHECK(vfx.activeParticles() == 0);
    CHECK(spriteCount(assets) == 0);
    CHECK_FALSE(world.registry().get<hbn::vfx::VfxEmitter>(emitter).playing);

    REQUIRE(vfx.setPlaying(world, emitter, true));
    clearSprites(assets);
    REQUIRE(vfx.update(world, assets, 0.05f));
    CHECK(vfx.activeParticles() > 0);
    CHECK(spriteCount(assets) > 0);

    // Reaching the non-looping duration stops emission, but live particles
    // must keep aging instead of freezing at their spawn state.
    clearSprites(assets);
    REQUIRE(vfx.update(world, assets, 0.2f));
    CHECK(vfx.activeParticles() > 0);
    clearSprites(assets);
    REQUIRE(vfx.update(world, assets, 1.0f));
    CHECK(vfx.activeParticles() == 0);

    REQUIRE(vfx.setPlaying(world, emitter, true));
    clearSprites(assets);
    REQUIRE(vfx.update(world, assets, 0.05f));
    CHECK(vfx.activeParticles() > 0);
}

TEST_CASE("portable vfx samples color and size curves and sorting keys") {
    hbn::World world;
    hbn::asset::RenderAssetRegistry assets;
    hbn::vfx::VfxSystem vfx;

    const entt::entity emitter = world.registry().create();
    world.registry().emplace<hbn::LocalTransform>(emitter, hbn::LocalTransform{});
    hbn::vfx::VfxEmitter component;
    component.effect.emissionRate = 2.0f;
    component.effect.lifetime = 1.0f;
    component.effect.duration = 2.0f;
    component.effect.startSpeed = 0.0f;
    component.effect.gravity = hbn::Vec3{};
    component.effect.size = 1.0f;
    component.effect.maxParticles = 8;
    component.effect.softParticles = false;
    component.effect.colorOverLife.setEndpoints(hbn::Vec4{1.0f, 0.0f, 0.0f, 1.0f},
                                                hbn::Vec4{0.0f, 0.0f, 1.0f, 1.0f});
    component.effect.sizeOverLife.setEndpoints(1.0f, 2.0f);
    component.sortingLayer = 3;
    component.sortingOrder = 7;
    component.rendererPriority = 2;
    world.registry().emplace<hbn::vfx::VfxEmitter>(emitter, component);

    clearSprites(assets);
    REQUIRE(vfx.update(world, assets, 0.5f));
    REQUIRE(vfx.activeParticles() == 1);
    if (assets.scene() != nullptr) {
        REQUIRE(assets.scene()->sprites.size() == 1);
        const hbg::render::Sprite& sprite = assets.scene()->sprites.front();
        CHECK(sprite.color.x == doctest::Approx(0.5f));
        CHECK(sprite.color.z == doctest::Approx(0.5f));
        CHECK(sprite.size.x == doctest::Approx(1.5f));
        CHECK(sprite.sortingLayer == 3);
        CHECK(sprite.sortingOrder == 7);
        CHECK(sprite.rendererPriority == 2);
    }
}

TEST_CASE("missing GPU asset falls back to the portable backend") {
    hbn::World world;
    hbn::asset::RenderAssetRegistry assets;
    hbn::vfx::VfxSystem vfx;

    const entt::entity emitter = world.registry().create();
    world.registry().emplace<hbn::LocalTransform>(emitter, hbn::LocalTransform{});
    hbn::vfx::VfxEmitter component;
    component.effect.name = "fallback";
    component.effect.emissionRate = 100.0f;
    component.effect.maxParticles = 4;
    component.assetPath = "missing-vfx-asset.vfxb";
    world.registry().emplace<hbn::vfx::VfxEmitter>(emitter, component);

    clearSprites(assets);
    REQUIRE(vfx.update(world, assets, 0.02f));
    CHECK(vfx.activeEmitters() == 1);
    CHECK(vfx.activeParticles() == 2);
    CHECK(spriteCount(assets) == 2);
    CHECK(meshRendererCount(world) == 0);
}

TEST_CASE("exposes backend capability tier") {
    const hbn::vfx::VfxCaps caps = hbn::vfx::VfxSystem::caps();
    CHECK(caps.cpuSimulation);
    CHECK(caps.unlit);
#if defined(HBN_HAS_HDRP) && !defined(HBN_HAS_HBG)
    CHECK(caps.gpuSimulation);
    CHECK(caps.lighting);
    CHECK(caps.shadows);
#elif defined(HBN_HAS_ECS_VFX)
    CHECK(caps.gpuSimulation);
    CHECK(caps.gpuInstancing);
    CHECK_FALSE(caps.lighting);
    CHECK_FALSE(caps.shadows);
#else
    CHECK_FALSE(caps.gpuSimulation);
    CHECK_FALSE(caps.lighting);
    CHECK_FALSE(caps.shadows);
#endif
}