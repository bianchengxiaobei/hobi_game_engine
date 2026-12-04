#include <hbn/asset/asset_variant.hpp>

#include <hbn/asset/render_assets.hpp>

#include <doctest/doctest.h>

#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <span>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#if defined(HBN_HAS_PARCEL)
#include <parcel/assets/asset_codec.hpp>
#include <parcel/assets/material_asset.hpp>
#include <parcel/assets/serializers.hpp>
#include <parcel/assets/sprite_asset.hpp>
#include <parcel/assets/texture_asset.hpp>
#include <parcel/core/hash.hpp>
#include <parcel/serialize/manifest.hpp>
#endif

namespace {

using hbn::asset::AssetCatalogService;
using hbn::asset::AssetGuid;
using hbn::asset::AssetService;
using hbn::asset::AssetVariantService;
using hbn::asset::RenderAssetRegistry;
using hbn::asset::VariantLoadState;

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

std::filesystem::path WriteCatalog(std::string_view text) {
    static std::atomic<std::uint64_t> counter{0};
    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    const std::filesystem::path path =
        std::filesystem::temp_directory_path() /
        ("hbn_asset_catalog_" + std::to_string(stamp) + "_" + std::to_string(counter.fetch_add(1)));
    std::filesystem::create_directories(path);
    std::ofstream file(path / "asset_catalog.json", std::ios::binary | std::ios::trunc);
    file.write(text.data(), static_cast<std::streamsize>(text.size()));
    return path / "asset_catalog.json";
}

#if defined(HBN_HAS_PARCEL) && (defined(HBN_HAS_HBG) || defined(HBN_HAS_HDRP))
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
#endif

constexpr std::string_view kCatalog = R"json({
  "schema": 1,
  "assets": {
    "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa": {
      "source": "Assets/Hero.png",
      "variants": [
        { "name": "default", "guid": "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa", "address": "Assets/Hero.png" },
        { "name": "low", "guid": "bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb", "address": "Assets/Hero.png#v=low" }
      ]
    },
    "cccccccccccccccccccccccccccccccc": {
      "source": "Assets/Sky.png",
      "variants": [
        { "name": "default", "guid": "cccccccccccccccccccccccccccccccc", "address": "Assets/Sky.png" }
      ]
    }
  },
  "groups": [
    { "name": "hero", "assets": ["aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa", "cccccccccccccccccccccccccccccccc"] }
  ],
  "meshLods": {
    "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa": [
      { "lod": 1, "maxDistance": 25.5 },
      { "lod": 2, "maxDistance": 50.0 }
    ]
  }
})json";

} // namespace

TEST_CASE("asset catalog resolves variants groups and fallback") {
#if !defined(HBN_HAS_PARCEL)
    MESSAGE("asset catalog requires Parcel JSON");
#else
    const std::filesystem::path path = WriteCatalog(kCatalog);
    const AssetGuid hero = GuidFromText("aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa");
    const AssetGuid sky = GuidFromText("cccccccccccccccccccccccccccccccc");

    AssetService assets;
    RenderAssetRegistry registry;
    AssetCatalogService catalog;
    std::string error;
    REQUIRE_MESSAGE(catalog.load(assets, path.string(), &error), error);
    CHECK(catalog.find(hero) != nullptr);
    CHECK(catalog.find(sky) != nullptr);
    CHECK(catalog.find(GuidFromText("dddddddddddddddddddddddddddddddd")) == nullptr);

    const auto low = catalog.resolve(hero, "low");
    REQUIRE(low.has_value());
    CHECK(low->name == "low");
    CHECK(low->guid == GuidFromText("bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb"));
    CHECK(low->address == "Assets/Hero.png#v=low");

    const auto fallback = catalog.resolve(hero, "missing");
    REQUIRE(fallback.has_value());
    CHECK(fallback->name == "default");
    CHECK(fallback->guid == hero);

    CHECK(catalog.variantNames(hero) == std::vector<std::string>{"default", "low"});
    CHECK(catalog.variantNames(sky) == std::vector<std::string>{"default"});
    CHECK(catalog.assets().size() == 2U);
    CHECK(catalog.groupNames() == std::vector<std::string>{"hero"});
    CHECK(catalog.hasVariant(hero, "low"));
    CHECK_FALSE(catalog.hasVariant(hero, "missing"));
    CHECK(catalog.groupAssets("hero").size() == 2U);
    CHECK(catalog.groupAssets("missing").empty());
    CHECK(catalog.lodDistance(hero, 1).value() == doctest::Approx(25.5F));
    CHECK_FALSE(catalog.lodDistance(hero, 3).has_value());

    AssetVariantService variants;
    REQUIRE_MESSAGE(variants.initialize(assets, registry, catalog, &error), error);
    CHECK(variants.activeVariant(hero).empty());
    CHECK(variants.status(hero).state == VariantLoadState::Idle);
    CHECK(registry.resolveGuid(hero) == hero);

    // Without an initialized manifest the requested physical asset cannot be
    // loaded. The failed switch must keep the previous (logical) alias.
    error.clear();
    CHECK_FALSE(variants.setVariant(hero, "low", &error));
    CHECK_FALSE(error.empty());
    CHECK(variants.activeVariant(hero).empty());
    CHECK(variants.status(hero).state == VariantLoadState::Failed);
    CHECK(registry.resolveGuid(hero) == hero);

    CHECK_FALSE(
        variants.setVariant(GuidFromText("dddddddddddddddddddddddddddddddd"), "low", &error));
    CHECK(variants.status(GuidFromText("dddddddddddddddddddddddddddddddd")).state ==
          VariantLoadState::Failed);
    CHECK_FALSE(variants.setGroupVariant("hero", "low", &error));
    CHECK_FALSE(variants.setGroupVariant("missing", "low", &error));

    variants.shutdown();
    CHECK(variants.activeVariant(hero).empty());
    CHECK(registry.resolveGuid(hero) == hero);
    std::error_code fsError;
    std::filesystem::remove_all(path.parent_path(), fsError);
#endif
}

TEST_CASE("asset variant service loads releases and removes physical variants") {
#if !defined(HBN_HAS_PARCEL) || !(defined(HBN_HAS_HBG) || defined(HBN_HAS_HDRP))
    MESSAGE("Parcel runtime or hbg renderer is unavailable");
#else
    std::error_code fsError;
    const std::filesystem::path root =
        std::filesystem::temp_directory_path() / "hbn_asset_variant_package";
    std::filesystem::remove_all(root, fsError);
    std::filesystem::create_directories(root);

    parcel::assets::TypeRegistry types;
    REQUIRE(parcel::assets::RegisterStandardAssetSerializers(types));

    const AssetGuid logical = GuidFromText("11111111111111111111111111111111");
    const AssetGuid low = GuidFromText("22222222222222222222222222222222");
    const AssetGuid broken = GuidFromText("33333333333333333333333333333333");
    const AssetGuid materialLogical = GuidFromText("55555555555555555555555555555555");
    const AssetGuid materialLow = GuidFromText("66666666666666666666666666666666");
    const AssetGuid spriteLogical = GuidFromText("77777777777777777777777777777777");
    const AssetGuid spriteLow = GuidFromText("88888888888888888888888888888888");
    const std::string defaultAddress = "textures/11111111111111111111111111111111.prca";
    const std::string lowAddress = "textures/22222222222222222222222222222222.prca";
    const std::string materialDefaultAddress = "materials/55555555555555555555555555555555.prca";
    const std::string materialLowAddress = "materials/66666666666666666666666666666666.prca";
    const std::string spriteDefaultAddress = "sprites/77777777777777777777777777777777.prca";
    const std::string spriteLowAddress = "sprites/88888888888888888888888888888888.prca";

    const auto defaultBytes = parcel::assets::EncodeAssetBytes(MakeTexture(0x20), types);
    const auto lowBytes = parcel::assets::EncodeAssetBytes(MakeTexture(0x80), types);
    parcel::assets::MaterialAsset materialDefault;
    materialDefault.name = "variant-material-default";
    materialDefault.base_color_texture.texture = ToParcelGuid(logical);
    parcel::assets::MaterialAsset materialLowAsset;
    materialLowAsset.name = "variant-material-low";
    materialLowAsset.base_color_texture.texture = ToParcelGuid(logical);
    const auto materialDefaultBytes = parcel::assets::EncodeAssetBytes(materialDefault, types);
    const auto materialLowBytes = parcel::assets::EncodeAssetBytes(materialLowAsset, types);
    parcel::assets::SpriteAsset spriteDefault;
    spriteDefault.name = "variant-sprite-default";
    spriteDefault.texture = ToParcelGuid(logical);
    spriteDefault.rect = {0.0f, 0.0f, 2.0f, 2.0f};
    parcel::assets::SpriteAsset spriteLowAsset;
    spriteLowAsset.name = "variant-sprite-low";
    spriteLowAsset.texture = ToParcelGuid(logical);
    spriteLowAsset.rect = {0.0f, 0.0f, 1.0f, 2.0f};
    const auto spriteDefaultBytes = parcel::assets::EncodeAssetBytes(spriteDefault, types);
    const auto spriteLowBytes = parcel::assets::EncodeAssetBytes(spriteLowAsset, types);
    REQUIRE(defaultBytes);
    REQUIRE(lowBytes);
    REQUIRE(materialDefaultBytes);
    REQUIRE(materialLowBytes);
    REQUIRE(spriteDefaultBytes);
    REQUIRE(spriteLowBytes);
    WriteBytes(root / defaultAddress, defaultBytes.Value());
    WriteBytes(root / lowAddress, lowBytes.Value());
    WriteBytes(root / materialDefaultAddress, materialDefaultBytes.Value());
    WriteBytes(root / materialLowAddress, materialLowBytes.Value());
    WriteBytes(root / spriteDefaultAddress, spriteDefaultBytes.Value());
    WriteBytes(root / spriteLowAddress, spriteLowBytes.Value());

    parcel::serialize::ManifestDesc manifest;
    manifest.package_name = "hbn_asset_variant";
    manifest.package_version = "1.0.0";
    const auto addAsset = [&](const AssetGuid guid, const std::string& address, const char* type) {
        parcel::serialize::ManifestAssetDesc desc;
        desc.asset_guid = ToParcelGuid(guid);
        desc.address = address;
        desc.asset_path = address;
        desc.type_name = type;
        desc.bundle_id = 0;
        desc.local_object_id = 0;
        manifest.assets.push_back(std::move(desc));
    };
    addAsset(logical, defaultAddress, "TextureAsset");
    addAsset(low, lowAddress, "TextureAsset");
    addAsset(materialLogical, materialDefaultAddress, "MaterialAsset");
    addAsset(materialLow, materialLowAddress, "MaterialAsset");
    addAsset(spriteLogical, spriteDefaultAddress, "SpriteAsset");
    addAsset(spriteLow, spriteLowAddress, "SpriteAsset");
    parcel::serialize::ManifestBundleDesc bundle;
    bundle.bundle_guid = ToParcelGuid(GuidFromText("44444444444444444444444444444444"));
    bundle.bundle_name = "main";
    bundle.file_name = "variant.bundle";
    bundle.file_sha256 = parcel::core::Sha256("hbn-asset-variant");
    manifest.bundles.push_back(bundle);
    REQUIRE(parcel::serialize::WriteManifestFile((root / "manifest.bytes").string(), manifest));

    hbn::asset::AssetConfig config;
    config.packageName = manifest.package_name;
    config.playMode = hbn::asset::AssetPlayMode::EditorSimulate;
    config.simulateRoot = root.string();
    config.simulateManifest = (root / "manifest.bytes").string();
    config.workerThreads = 1;
    AssetService assets;
    std::string error;
    REQUIRE_MESSAGE(assets.initialize(config, &error), error);

    const std::filesystem::path catalogPath = WriteCatalog(R"json({
  "schema": 1,
  "assets": {
    "11111111111111111111111111111111": {
      "source": "Assets/Hero.png",
      "variants": [
        { "name": "default", "guid": "11111111111111111111111111111111", "address": "textures/11111111111111111111111111111111.prca" },
        { "name": "low", "guid": "22222222222222222222222222222222", "address": "textures/22222222222222222222222222222222.prca" },
        { "name": "broken", "guid": "33333333333333333333333333333333", "address": "textures/broken.prca" }
      ]
    },
    "55555555555555555555555555555555": {
      "source": "Assets/Hero.material",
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
    }
  },
  "groups": [],
  "meshLods": {}
})json");
    AssetCatalogService catalog;
    REQUIRE_MESSAGE(catalog.load(assets, catalogPath.string(), &error), error);
    RenderAssetRegistry registry;
    AssetVariantService variants;
    REQUIRE_MESSAGE(variants.initialize(assets, registry, catalog, &error), error);
    const std::uint64_t initialRevision = registry.revision();

    const auto waitForReady = [&](const AssetGuid guid) {
        for (int frame = 0; frame < 4000; ++frame) {
            assets.update(1.0);
            variants.update(1.0);
            const VariantLoadState state = variants.status(guid).state;
            if (state == VariantLoadState::Ready || state == VariantLoadState::Failed) {
                break;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        return variants.status(guid).state;
    };

    REQUIRE_MESSAGE(variants.setVariant(logical, "low", &error), error);
    REQUIRE(waitForReady(logical) == VariantLoadState::Ready);
    CHECK(variants.activeVariant(logical) == "low");
    CHECK(registry.resolveGuid(logical) == low);
    const std::optional<std::uint32_t> lowIndex = registry.imageIndex(logical);
    REQUIRE(lowIndex.has_value());
    CHECK(registry.imageIndex(low) == lowIndex);
    CHECK(registry.imageId(logical) == registry.imageId(low));
    CHECK(registry.revision() > initialRevision);

    REQUIRE_MESSAGE(variants.setVariant(logical, "default", &error), error);
    REQUIRE(waitForReady(logical) == VariantLoadState::Ready);
    CHECK(variants.activeVariant(logical) == "default");
    CHECK(registry.resolveGuid(logical) == logical);
    REQUIRE(registry.imageIndex(logical).has_value());

    CHECK(registry.removeImage(low));
    CHECK_FALSE(registry.imageIndex(low).has_value());
    CHECK(registry.imageIndex(logical).has_value());
    CHECK(registry.imageCount() == 1U);

    REQUIRE_MESSAGE(variants.setVariant(materialLogical, "low", &error), error);
    REQUIRE(waitForReady(materialLogical) == VariantLoadState::Ready);
    CHECK(variants.activeVariant(materialLogical) == "low");
    CHECK(registry.resolveGuid(materialLogical) == materialLow);
    REQUIRE(registry.materialIndex(materialLogical).has_value());
    REQUIRE_MESSAGE(variants.setVariant(materialLogical, "default", &error), error);
    REQUIRE(waitForReady(materialLogical) == VariantLoadState::Ready);
    CHECK(registry.resolveGuid(materialLogical) == materialLogical);
    CHECK(registry.removeMaterial(materialLow));

    REQUIRE_MESSAGE(variants.setVariant(spriteLogical, "low", &error), error);
    REQUIRE(waitForReady(spriteLogical) == VariantLoadState::Ready);
    CHECK(variants.activeVariant(spriteLogical) == "low");
    CHECK(registry.resolveGuid(spriteLogical) == spriteLow);
    REQUIRE(registry.sprite(spriteLogical) != nullptr);
    REQUIRE_MESSAGE(variants.setVariant(spriteLogical, "default", &error), error);
    REQUIRE(waitForReady(spriteLogical) == VariantLoadState::Ready);
    CHECK(registry.resolveGuid(spriteLogical) == spriteLogical);
    CHECK(registry.removeSprite(spriteLow));

    REQUIRE_MESSAGE(variants.setVariant(logical, "low", &error), error);
    variants.releaseUnused();
    CHECK(variants.activeVariant(logical) == "default");
    CHECK(variants.status(logical).state == VariantLoadState::Ready);
    CHECK(registry.resolveGuid(logical) == logical);

    // A failed switch must keep the previous alias and leave the active
    // physical image usable.
    error.clear();
    CHECK_FALSE(variants.setVariant(logical, "broken", &error));
    CHECK_FALSE(error.empty());
    CHECK(variants.activeVariant(logical) == "default");
    CHECK(variants.status(logical).state == VariantLoadState::Failed);
    CHECK(registry.resolveGuid(logical) == logical);
    CHECK(registry.imageIndex(logical).has_value());

    variants.shutdown();
    CHECK(assets.handleCount() == 0U);
    CHECK(registry.removeMaterial(materialLogical));
    CHECK(registry.removeSprite(spriteLogical));
    CHECK(registry.removeImage(logical));
    CHECK(registry.imageCount() == 0U);
    assets.shutdown();
    CHECK(assets.handleCount() == 0U);
    std::filesystem::remove_all(root, fsError);
    std::filesystem::remove_all(catalogPath.parent_path(), fsError);
#endif
}

TEST_CASE("render asset registry removes materials and images safely") {
#if !(defined(HBN_HAS_HBG) || defined(HBN_HAS_HDRP))
    MESSAGE("hbg renderer is unavailable");
#else
    RenderAssetRegistry registry;
    const AssetGuid imageA = GuidFromText("aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa");
    const AssetGuid imageB = GuidFromText("bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb");
    const AssetGuid materialA = GuidFromText("cccccccccccccccccccccccccccccccc");
    const AssetGuid materialB = GuidFromText("dddddddddddddddddddddddddddddddd");
    const std::vector<std::uint8_t> pixels(16, 0x40);
    hbn::asset::ProceduralImageDesc imageDesc;
    imageDesc.name = "remove-image";
    imageDesc.width = 2;
    imageDesc.height = 2;
    imageDesc.pixels = pixels;
    std::string error;
    REQUIRE_MESSAGE(registry.addProceduralImage(imageA, imageDesc, &error), error);
    REQUIRE_MESSAGE(registry.addProceduralImage(imageB, imageDesc, &error), error);
    hbn::asset::ProceduralMaterialDesc materialDesc;
    materialDesc.name = "remove-material";
    materialDesc.baseColorTexture = imageA;
    REQUIRE_MESSAGE(registry.addProceduralMaterial(materialA, materialDesc, &error), error);
    materialDesc.name = "remove-material-b";
    materialDesc.baseColorTexture = imageB;
    REQUIRE_MESSAGE(registry.addProceduralMaterial(materialB, materialDesc, &error), error);

    const std::uint64_t imageBId = registry.imageId(imageB);
    const std::uint64_t materialBId = registry.materialId(materialB);
    const std::uint64_t revision = registry.revision();
    CHECK_FALSE(registry.removeImage(imageA, &error));
    CHECK_FALSE(error.empty());
    REQUIRE_MESSAGE(registry.removeMaterial(materialA, &error), error);
    REQUIRE_MESSAGE(registry.removeImage(imageA, &error), error);
    CHECK(registry.imageCount() == 1U);
    CHECK(registry.materialCount() == 1U);
    CHECK(registry.imageIndex(imageB) == std::optional<std::uint32_t>(0U));
    CHECK(registry.materialIndex(materialB) == std::optional<std::uint32_t>(0U));
    CHECK(registry.imageId(imageB) == imageBId);
    CHECK(registry.materialId(materialB) == materialBId);
    CHECK(registry.revision() > revision);
    REQUIRE_MESSAGE(registry.removeMaterial(materialB, &error), error);
    REQUIRE_MESSAGE(registry.removeImage(imageB, &error), error);
    CHECK(registry.imageCount() == 0U);
    CHECK(registry.materialCount() == 0U);
    CHECK(registry.removeMesh(GuidFromText("eeeeeeeeeeeeeeeeeeeeeeeeeeeeeeee"), &error));
    CHECK(registry.removeSprite(GuidFromText("ffffffffffffffffffffffffffffffff"), &error));
#endif
}

TEST_CASE("render asset registry resolves logical variant aliases") {
    RenderAssetRegistry registry;
    const AssetGuid logical = GuidFromText("eeeeeeeeeeeeeeeeeeeeeeeeeeeeeeee");
    const AssetGuid physical = GuidFromText("ffffffffffffffffffffffffffffffff");
    CHECK(registry.resolveGuid(logical) == logical);

    registry.setVariantResolver(
        [&](const AssetGuid guid) { return guid == logical ? physical : guid; });
    CHECK(registry.resolveGuid(logical) == physical);
    CHECK(registry.resolveGuid(physical) == physical);

    registry.setVariantResolver({});
    CHECK(registry.resolveGuid(logical) == logical);

#if defined(HBN_HAS_HBG) || defined(HBN_HAS_HDRP)
    registry.setVariantResolver(
        [&](const AssetGuid guid) { return guid == logical ? physical : guid; });
    hbn::asset::ProceduralMaterialDesc material;
    material.name = "variant-material";
    std::string error;
    REQUIRE_MESSAGE(registry.addProceduralMaterial(physical, material, &error), error);
    REQUIRE(registry.materialIndex(physical).has_value());
    CHECK(registry.materialIndex(logical) == registry.materialIndex(physical));
    CHECK(registry.materialId(logical) == registry.materialId(physical));
#endif
}

TEST_CASE("asset catalog rejects malformed catalogs") {
#if !defined(HBN_HAS_PARCEL)
    MESSAGE("asset catalog requires Parcel JSON");
#else
    const std::filesystem::path path =
        WriteCatalog(R"({"schema":1,"assets":{},"groups":[],"meshLods":{}})");
    AssetService assets;
    AssetCatalogService catalog;
    std::string error;
    REQUIRE_MESSAGE(catalog.load(assets, path.string(), &error), error);
    CHECK_FALSE(catalog.load(assets, path.string() + ".missing", &error));

    const std::filesystem::path invalid = WriteCatalog(
        R"({"schema":1,"assets":{"zzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzz":{"source":"Assets/A","variants":[]}}})");
    CHECK_FALSE(catalog.load(assets, invalid.string(), &error));
    CHECK(catalog.find(GuidFromText("aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa")) == nullptr);
    std::error_code fsError;
    std::filesystem::remove_all(path.parent_path(), fsError);
    std::filesystem::remove_all(invalid.parent_path(), fsError);
#endif
}
