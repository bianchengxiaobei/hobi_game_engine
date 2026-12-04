#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <hbn/asset/asset_variant.hpp>
#include <hbn/asset/render_assets.hpp>

#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <span>
#include <string>
#include <string_view>
#include <thread>

#if defined(HBN_HAS_PARCEL) && (defined(HBN_HAS_HBG) || defined(HBN_HAS_HDRP))
#include <parcel/assets/asset_codec.hpp>
#include <parcel/assets/material_asset.hpp>
#include <parcel/assets/serializers.hpp>
#include <parcel/assets/sprite_asset.hpp>
#include <parcel/assets/texture_asset.hpp>
#include <parcel/core/hash.hpp>
#include <parcel/pack/pack.hpp>

namespace {

using hbn::asset::AssetCatalogService;
using hbn::asset::AssetGuid;
using hbn::asset::AssetService;
using hbn::asset::AssetVariantService;
using hbn::asset::RenderAssetRegistry;
using hbn::asset::VariantLoadState;

constexpr std::string_view kLogicalTexture = "11111111111111111111111111111111";
constexpr std::string_view kLowTexture = "22222222222222222222222222222222";
constexpr std::string_view kLogicalMaterial = "55555555555555555555555555555555";
constexpr std::string_view kLowMaterial = "66666666666666666666666666666666";
constexpr std::string_view kLogicalSprite = "77777777777777777777777777777777";
constexpr std::string_view kLowSprite = "88888888888888888888888888888888";
constexpr std::string_view kLogicalSky = "99999999999999999999999999999999";

AssetGuid GuidFromText(std::string_view text) {
    AssetGuid guid;
    for (std::size_t index = 0; index < 16U; ++index) {
        const auto hex = [](const char character) -> unsigned {
            if (character >= '0' && character <= '9') {
                return static_cast<unsigned>(character - '0');
            }
            return static_cast<unsigned>(character - 'a' + 10);
        };
        guid.bytes[index] =
            static_cast<std::uint8_t>((hex(text[index * 2U]) << 4U) | hex(text[index * 2U + 1U]));
    }
    return guid;
}

parcel::core::AssetGuid ToParcelGuid(const AssetGuid guid) {
    std::array<std::byte, 16> bytes{};
    for (std::size_t index = 0; index < bytes.size(); ++index) {
        bytes[index] = static_cast<std::byte>(guid.bytes[index]);
    }
    return parcel::core::Guid128::FromBytes(std::span<const std::byte, 16>(bytes));
}

void WriteBytes(const std::filesystem::path& path, std::span<const std::byte> bytes) {
    std::filesystem::create_directories(path.parent_path());
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    REQUIRE(file);
    file.write(reinterpret_cast<const char*>(bytes.data()),
               static_cast<std::streamsize>(bytes.size()));
    REQUIRE(file);
}

void WriteText(const std::filesystem::path& path, std::string_view text) {
    std::filesystem::create_directories(path.parent_path());
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    REQUIRE(file);
    file.write(text.data(), static_cast<std::streamsize>(text.size()));
    REQUIRE(file);
}

parcel::assets::TextureAsset MakeTexture(std::uint8_t value) {
    parcel::assets::TextureAsset texture;
    texture.format = parcel::assets::TextureFormat::RGBA8;
    texture.sRGB = true;
    texture.mip_count = 1;
    parcel::assets::TextureMip mip;
    mip.width = 2;
    mip.height = 2;
    mip.row_pitch = 8;
    mip.data.assign(16, std::byte{value});
    texture.mips.push_back(std::move(mip));
    return texture;
}

parcel::assets::MaterialAsset MakeMaterial(std::string name, AssetGuid texture) {
    parcel::assets::MaterialAsset material;
    material.name = std::move(name);
    material.base_color_texture.texture = ToParcelGuid(texture);
    return material;
}

parcel::assets::SpriteAsset MakeSprite(std::string name, AssetGuid texture, float width) {
    parcel::assets::SpriteAsset sprite;
    sprite.name = std::move(name);
    sprite.texture = ToParcelGuid(texture);
    sprite.rect = {0.0F, 0.0F, width, 2.0F};
    return sprite;
}

struct PackageFixture {
    std::filesystem::path root;
    std::filesystem::path packageRoot;
    std::filesystem::path catalogPath;
    std::string packageName;

    AssetGuid textureLogical;
    AssetGuid textureLow;
    AssetGuid materialLogical;
    AssetGuid materialLow;
    AssetGuid spriteLogical;
    AssetGuid spriteLow;
    AssetGuid skyLogical;

    ~PackageFixture() {
        std::error_code error;
        std::filesystem::remove_all(root, error);
    }
};

PackageFixture BuildPackage(std::string_view tag) {
    static std::atomic<std::uint64_t> counter{0};
    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    PackageFixture fixture;
    fixture.root = std::filesystem::temp_directory_path() /
                   ("hbn_asset_variant_runtime_" + std::string(tag) + "_" + std::to_string(stamp) +
                    "_" + std::to_string(counter.fetch_add(1)));
    fixture.packageName = "hbn_asset_variant_runtime_" + std::string(tag);
    fixture.textureLogical = GuidFromText(kLogicalTexture);
    fixture.textureLow = GuidFromText(kLowTexture);
    fixture.materialLogical = GuidFromText(kLogicalMaterial);
    fixture.materialLow = GuidFromText(kLowMaterial);
    fixture.spriteLogical = GuidFromText(kLogicalSprite);
    fixture.spriteLow = GuidFromText(kLowSprite);
    fixture.skyLogical = GuidFromText(kLogicalSky);

    std::error_code fsError;
    std::filesystem::remove_all(fixture.root, fsError);
    const std::filesystem::path project = fixture.root / "project";
    const std::filesystem::path cooked = project / "cooked";
    const std::filesystem::path output = fixture.root / "build";
    std::filesystem::create_directories(cooked);

    parcel::assets::TypeRegistry types;
    REQUIRE(parcel::assets::RegisterStandardAssetSerializers(types));
    const auto writeAsset = [&](const std::filesystem::path& directory, const AssetGuid guid,
                                const auto& asset) {
        const auto encoded = parcel::assets::EncodeAssetBytes(asset, types);
        REQUIRE(encoded);
        WriteBytes(directory / (guid.toHex() + ".prca"), encoded.Value());
    };
    writeAsset(cooked / "textures", fixture.textureLogical, MakeTexture(0x20));
    writeAsset(cooked / "textures", fixture.textureLow, MakeTexture(0x80));
    writeAsset(cooked / "materials", fixture.materialLogical,
               MakeMaterial("variant-material-default", fixture.textureLogical));
    writeAsset(cooked / "materials", fixture.materialLow,
               MakeMaterial("variant-material-low", fixture.textureLogical));
    writeAsset(cooked / "sprites", fixture.spriteLogical,
               MakeSprite("variant-sprite-default", fixture.textureLogical, 2.0F));
    writeAsset(cooked / "sprites", fixture.spriteLow,
               MakeSprite("variant-sprite-low", fixture.textureLogical, 1.0F));
    writeAsset(cooked / "textures", fixture.skyLogical, MakeTexture(0x40));

    parcel::pack::PackConfig packConfig;
    packConfig.project_root = project.string();
    packConfig.cooked_root = cooked.string();
    packConfig.output_root = output.string();
    packConfig.package_name = fixture.packageName;
    packConfig.package_version = "1.0.0";
    packConfig.target = "windows";
    packConfig.jobs = 1;
    for (const char* directory : {"textures", "materials", "sprites"}) {
        parcel::pack::CollectorConfig collector;
        collector.name = directory;
        collector.type = parcel::pack::CollectorType::Main;
        collector.path = directory;
        collector.address_rule = parcel::pack::AddressRule::AssetPath;
        collector.bundle = directory;
        packConfig.collectors.push_back(std::move(collector));
    }
    const auto packed = parcel::pack::RunPack(packConfig);
    REQUIRE(packed);
    fixture.packageRoot = packed.Value().output_directory;
    fixture.catalogPath = fixture.packageRoot / "asset_catalog.json";
    WriteText(fixture.catalogPath, R"json({
  "schema": 1,
  "assets": {
    "11111111111111111111111111111111": {
      "source": "Assets/Hero.png",
      "variants": [
        { "name": "default", "guid": "11111111111111111111111111111111", "address": "textures/11111111111111111111111111111111.prca" },
        { "name": "low", "guid": "22222222222222222222222222222222", "address": "textures/22222222222222222222222222222222.prca" }
      ]
    },
    "55555555555555555555555555555555": {
      "source": "Assets/Hero.hbnmaterial",
      "variants": [
        { "name": "default", "guid": "55555555555555555555555555555555", "address": "materials/55555555555555555555555555555555.prca" },
        { "name": "low", "guid": "66666666666666666666666666666666", "address": "materials/66666666666666666666666666666666.prca" }
      ]
    },
    "77777777777777777777777777777777": {
      "source": "Assets/Hero.sprite",
      "variants": [
        { "name": "default", "guid": "77777777777777777777777777777777", "address": "sprites/77777777777777777777777777777777.prca" },
        { "name": "low", "guid": "88888888888888888888888888888888", "address": "sprites/88888888888888888888888888888888.prca" }
      ]
    },
    "99999999999999999999999999999999": {
      "source": "Assets/Sky.png",
      "variants": [
        { "name": "default", "guid": "99999999999999999999999999999999", "address": "textures/99999999999999999999999999999999.prca" }
      ]
    }
  },
  "groups": [
    {
      "name": "hero",
      "assets": [
        "11111111111111111111111111111111",
        "55555555555555555555555555555555",
        "77777777777777777777777777777777",
        "99999999999999999999999999999999"
      ]
    }
  ],
  "meshLods": {}
})json");
    return fixture;
}

void OpenPackage(const PackageFixture& fixture, AssetService& assets, AssetCatalogService& catalog,
                 RenderAssetRegistry& registry, AssetVariantService& variants) {
    hbn::asset::AssetConfig config;
    config.packageName = fixture.packageName;
    config.root = fixture.packageRoot.string();
    config.playMode = hbn::asset::AssetPlayMode::Package;
    config.workerThreads = 1;
    config.frameBudgetMs = 4.0;
    std::string error;
    REQUIRE_MESSAGE(assets.initialize(config, &error), error);
    REQUIRE_MESSAGE(catalog.load(assets, fixture.catalogPath.string(), &error), error);
    REQUIRE_MESSAGE(variants.initialize(assets, registry, catalog, &error), error);
}

VariantLoadState WaitForVariant(AssetService& assets, AssetVariantService& variants,
                                AssetGuid logical) {
    for (int frame = 0; frame < 4000; ++frame) {
        assets.update(4.0);
        variants.update(4.0);
        const VariantLoadState state = variants.status(logical).state;
        if (state == VariantLoadState::Ready || state == VariantLoadState::Failed) {
            return state;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    return variants.status(logical).state;
}

} // namespace
#endif

TEST_CASE("variant_runtime switches packaged texture material and sprite") {
#if !defined(HBN_HAS_PARCEL) || !(defined(HBN_HAS_HBG) || defined(HBN_HAS_HDRP))
    MESSAGE("Parcel runtime or hbg renderer is unavailable");
#else
    PackageFixture fixture = BuildPackage("runtime");
    AssetService assets;
    AssetCatalogService catalog;
    RenderAssetRegistry registry;
    AssetVariantService variants;
    OpenPackage(fixture, assets, catalog, registry, variants);

    std::string error;
    REQUIRE_MESSAGE(variants.setVariant(fixture.textureLogical, "low", &error), error);
    REQUIRE(WaitForVariant(assets, variants, fixture.textureLogical) == VariantLoadState::Ready);
    CHECK(variants.activeVariant(fixture.textureLogical) == "low");
    CHECK(registry.resolveGuid(fixture.textureLogical) == fixture.textureLow);
    REQUIRE(registry.imageIndex(fixture.textureLogical).has_value());
    CHECK(registry.imageIndex(fixture.textureLow) == registry.imageIndex(fixture.textureLogical));

    REQUIRE_MESSAGE(variants.setVariant(fixture.materialLogical, "low", &error), error);
    REQUIRE(WaitForVariant(assets, variants, fixture.materialLogical) == VariantLoadState::Ready);
    CHECK(variants.activeVariant(fixture.materialLogical) == "low");
    CHECK(registry.resolveGuid(fixture.materialLogical) == fixture.materialLow);
    REQUIRE(registry.materialIndex(fixture.materialLogical).has_value());

    REQUIRE_MESSAGE(variants.setVariant(fixture.spriteLogical, "low", &error), error);
    REQUIRE(WaitForVariant(assets, variants, fixture.spriteLogical) == VariantLoadState::Ready);
    CHECK(variants.activeVariant(fixture.spriteLogical) == "low");
    CHECK(registry.resolveGuid(fixture.spriteLogical) == fixture.spriteLow);
    REQUIRE(registry.sprite(fixture.spriteLogical) != nullptr);

    REQUIRE_MESSAGE(variants.setVariant(fixture.textureLogical, "default", &error), error);
    REQUIRE(WaitForVariant(assets, variants, fixture.textureLogical) == VariantLoadState::Ready);
    CHECK(variants.activeVariant(fixture.textureLogical) == "default");
    CHECK(registry.resolveGuid(fixture.textureLogical) == fixture.textureLogical);

    variants.shutdown();
    CHECK(assets.handleCount() == 0U);
    CHECK(registry.removeMaterial(fixture.materialLow));
    CHECK(registry.removeMaterial(fixture.materialLogical));
    CHECK(registry.removeSprite(fixture.spriteLow));
    CHECK(registry.removeSprite(fixture.spriteLogical));
    CHECK(registry.removeImage(fixture.textureLow));
    CHECK(registry.removeImage(fixture.textureLogical));
    assets.shutdown();
#endif
}

TEST_CASE("variant_group switches packaged group and falls back to default") {
#if !defined(HBN_HAS_PARCEL) || !(defined(HBN_HAS_HBG) || defined(HBN_HAS_HDRP))
    MESSAGE("Parcel runtime or hbg renderer is unavailable");
#else
    PackageFixture fixture = BuildPackage("group");
    AssetService assets;
    AssetCatalogService catalog;
    RenderAssetRegistry registry;
    AssetVariantService variants;
    OpenPackage(fixture, assets, catalog, registry, variants);

    std::string error;
    REQUIRE_MESSAGE(variants.setGroupVariant("hero", "low", &error), error);
    REQUIRE(WaitForVariant(assets, variants, fixture.textureLogical) == VariantLoadState::Ready);
    REQUIRE(WaitForVariant(assets, variants, fixture.materialLogical) == VariantLoadState::Ready);
    REQUIRE(WaitForVariant(assets, variants, fixture.spriteLogical) == VariantLoadState::Ready);
    REQUIRE(WaitForVariant(assets, variants, fixture.skyLogical) == VariantLoadState::Ready);
    CHECK(variants.activeVariant(fixture.textureLogical) == "low");
    CHECK(variants.activeVariant(fixture.materialLogical) == "low");
    CHECK(variants.activeVariant(fixture.spriteLogical) == "low");
    CHECK(variants.activeVariant(fixture.skyLogical) == "default");
    CHECK(registry.resolveGuid(fixture.skyLogical) == fixture.skyLogical);
    CHECK_FALSE(variants.setGroupVariant("missing", "low", &error));
    CHECK_FALSE(error.empty());

    variants.shutdown();
    CHECK(assets.handleCount() == 0U);
    assets.shutdown();
#endif
}

TEST_CASE("variant_leaks releases packaged variant handles") {
#if !defined(HBN_HAS_PARCEL) || !(defined(HBN_HAS_HBG) || defined(HBN_HAS_HDRP))
    MESSAGE("Parcel runtime or hbg renderer is unavailable");
#else
    PackageFixture fixture = BuildPackage("leaks");
    AssetService assets;
    AssetCatalogService catalog;
    RenderAssetRegistry registry;
    AssetVariantService variants;
    OpenPackage(fixture, assets, catalog, registry, variants);
    CHECK(assets.handleCount() == 0U);

    std::string error;
    REQUIRE_MESSAGE(variants.setVariant(fixture.textureLogical, "low", &error), error);
    REQUIRE(WaitForVariant(assets, variants, fixture.textureLogical) == VariantLoadState::Ready);
    const std::size_t lowHandleCount = assets.handleCount();
    CHECK(lowHandleCount >= 1U);

    REQUIRE_MESSAGE(variants.setVariant(fixture.textureLogical, "default", &error), error);
    REQUIRE(WaitForVariant(assets, variants, fixture.textureLogical) == VariantLoadState::Ready);
    CHECK(assets.handleCount() == lowHandleCount);

    REQUIRE_MESSAGE(variants.setVariant(fixture.textureLogical, "low", &error), error);
    variants.releaseUnused();
    CHECK(variants.activeVariant(fixture.textureLogical) == "default");
    CHECK(assets.handleCount() == 1U);

    variants.shutdown();
    CHECK(assets.handleCount() == 0U);
    CHECK(registry.removeImage(fixture.textureLow));
    CHECK(registry.removeImage(fixture.textureLogical));
    assets.shutdown();
#endif
}
