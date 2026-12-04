#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <hbn/editor/editor_material.hpp>

#include <hbn/platform/platform.hpp>

#if defined(HBN_EDITOR_TEST_PARCEL_IMPORT)
#include <parcel/assets/material_asset.hpp>
#include <parcel/import/importers.hpp>
#include <parcel/import/meta.hpp>
#include <parcel/import/texture_dedup.hpp>
#endif

#include <doctest/doctest.h>

#include <filesystem>
#include <string>
#include <utility>

TEST_CASE("material_editor edits fields undo saves and reloads") {
    hbn::editor::MaterialDocument document;
    std::string error;
    REQUIRE_MESSAGE(document.createNew("PaintedMetal", &error), error);
    REQUIRE(document.isOpen());
    CHECK_FALSE(document.isDirty());

    REQUIRE_MESSAGE(document.setMetallic(0.25f, &error), error);
    CHECK(document.source().metallic == 0.25f);
    CHECK(document.isDirty());
    REQUIRE(document.undo());
    CHECK(document.source().metallic == 1.0f);
    REQUIRE(document.redo());
    CHECK(document.source().metallic == 0.25f);

    REQUIRE_MESSAGE(document.setType(hbn::editor::MaterialSourceType::Lit, &error), error);
    REQUIRE_MESSAGE(document.setAlphaMode(hbn::editor::MaterialAlphaMode::Mask, &error), error);
    REQUIRE_MESSAGE(document.setDoubleSided(true, &error), error);
    REQUIRE_MESSAGE(document.setRenderQueue(2450, &error), error);
    REQUIRE_MESSAGE(document.setBaseColor(hbn::Vec4{0.25f, 0.5f, 0.75f, 1.0f}, &error), error);
    REQUIRE_MESSAGE(document.setEmissive(hbn::Vec3{0.125f, 0.0f, 0.5f}, &error), error);
    REQUIRE_MESSAGE(document.setEmissiveStrength(2.0f, &error), error);
    REQUIRE_MESSAGE(document.setNormalScale(0.75f, &error), error);
    REQUIRE_MESSAGE(document.setOcclusionStrength(0.5f, &error), error);
    REQUIRE_MESSAGE(document.setAlphaCutoff(0.4f, &error), error);
    REQUIRE_MESSAGE(document.setClearCoat(0.5f, &error), error);
    REQUIRE_MESSAGE(document.setClearCoatRoughness(0.2f, &error), error);
    REQUIRE_MESSAGE(document.setClearCoatNormalScale(0.8f, &error), error);
    REQUIRE_MESSAGE(document.setTransmission(0.2f, &error), error);
    REQUIRE_MESSAGE(document.setThickness(0.01f, &error), error);
    REQUIRE_MESSAGE(document.setIor(1.4f, &error), error);
    REQUIRE_MESSAGE(document.setIridescence(0.3f, &error), error);
    REQUIRE_MESSAGE(document.setIridescenceIor(1.35f, &error), error);
    REQUIRE_MESSAGE(document.setIridescenceThickness(200.0f, &error), error);
    REQUIRE_MESSAGE(document.setAnisotropy(0.1f, &error), error);
    REQUIRE_MESSAGE(document.setAnisotropyRotation(0.5f, &error), error);
    REQUIRE_MESSAGE(document.setSubsurfaceMask(0.6f, &error), error);
    REQUIRE_MESSAGE(document.setMaskMapPacked(false, &error), error);
    REQUIRE_MESSAGE(document.setDiffusionProfile("Skin", &error), error);
    REQUIRE_MESSAGE(document.setFeature(hbn::editor::MaterialFeature::ClearCoat, true, &error),
                    error);
    REQUIRE_MESSAGE(
        document.setFeature(hbn::editor::MaterialFeature::EmissiveStrength, true, &error), error);

    hbn::editor::MaterialTextureSource baseColor;
    baseColor.path = "assets/textures/paint.png";
    baseColor.uvSet = 1;
    baseColor.sampler.wrapS = hbn::editor::MaterialWrapMode::Repeat;
    baseColor.sampler.magFilter = hbn::editor::MaterialFilterMode::Nearest;
    REQUIRE_MESSAGE(
        document.setTexture(hbn::editor::MaterialTextureSlot::BaseColor, baseColor, &error), error);

    hbn::editor::MaterialVariant wet;
    wet.name = "Wet";
    wet.roughness = 0.1f;
    wet.textures[static_cast<std::size_t>(hbn::editor::MaterialTextureSlot::Normal)] = baseColor;
    REQUIRE_MESSAGE(document.setVariant("Wet", wet, &error), error);
    REQUIRE(document.source().variants.size() == 1);
    CHECK(document.source().variants[0].first == "Wet");

    REQUIRE_MESSAGE(document.setVariant("Dry", hbn::editor::MaterialVariant{}, &error), error);
    REQUIRE(document.source().variants.size() == 2);
    REQUIRE(document.undo());
    CHECK(document.source().variants.size() == 1);
    REQUIRE(document.redo());
    CHECK(document.source().variants.size() == 2);
    CHECK(document.removeVariant("Dry", &error));
    CHECK(document.source().variants.size() == 1);

    const hbn::editor::MaterialSource expected = document.source();
    const std::string text = document.toText();
    REQUIRE_FALSE(text.empty());
    CHECK(text.find("\"PaintedMetal\"") != std::string::npos);
    CHECK(text.find("\"clearCoat\"") != std::string::npos);
    CHECK(text.find("\"assets/textures/paint.png\"") != std::string::npos);
    CHECK(text.find("\"variants\"") != std::string::npos);

    hbn::editor::MaterialDocument fromText;
    REQUIRE_MESSAGE(fromText.loadFromText(text, &error), error);
    CHECK(fromText.source() == expected);

    const std::filesystem::path root =
        std::filesystem::temp_directory_path() / "hbn_editor_material";
    std::error_code fsError;
    std::filesystem::remove_all(root, fsError);
    std::filesystem::create_directories(root, fsError);
    const auto files = hbn::platform::createFileSystem();
    REQUIRE(files);
    const std::filesystem::path path = root / "painted.hbnmaterial";
    REQUIRE_MESSAGE(document.saveToFile(path.string(), *files, &error), error);
    CHECK_FALSE(document.isDirty());
    CHECK(document.path() == path.string());

    hbn::editor::MaterialDocument fromFile;
    REQUIRE_MESSAGE(fromFile.loadFromFile(path.string(), *files, &error), error);
    CHECK(fromFile.source() == expected);
    CHECK_FALSE(fromFile.isDirty());
}

TEST_CASE("material_editor rejects invalid fields and unknown JSON") {
    hbn::editor::MaterialDocument document;
    std::string error;
    REQUIRE_MESSAGE(document.createNew("Material", &error), error);

    CHECK_FALSE(document.setName("", &error));
    CHECK_FALSE(document.setMetallic(1.5f, &error));
    CHECK_FALSE(document.setRoughness(-0.1f, &error));
    CHECK_FALSE(document.setIor(0.0f, &error));

    hbn::editor::MaterialTextureSource texture;
    CHECK_FALSE(document.setTexture(hbn::editor::MaterialTextureSlot::BaseColor, texture, &error));
    texture.path = "assets/texture.png";
    texture.uvSet = 16;
    CHECK_FALSE(document.setTexture(hbn::editor::MaterialTextureSlot::BaseColor, texture, &error));

    CHECK_FALSE(document.setVariant("bad name", hbn::editor::MaterialVariant{}, &error));
    CHECK_FALSE(document.loadFromText("{\"unknown\":1}", &error));
    CHECK_FALSE(document.loadFromText("{\"metallic\":2}", &error));

    hbn::editor::MaterialSource invalid;
    invalid.name = "Invalid";
    invalid.variants.push_back({"same", {}});
    invalid.variants.push_back({"same", {}});
    CHECK_FALSE(document.setSource(std::move(invalid), &error));
    CHECK(document.source().name == "Material");
}

TEST_CASE("material document source imports through the Parcel material importer") {
#if !defined(HBN_EDITOR_TEST_PARCEL_IMPORT) || !defined(HBN_EDITOR_HAS_PARCEL_JSON)
    MESSAGE("Parcel material importer is unavailable");
#else
    const std::filesystem::path root =
        std::filesystem::temp_directory_path() / "hbn_editor_material_phase2";
    std::error_code fsError;
    std::filesystem::remove_all(root, fsError);
    std::filesystem::create_directories(root / "Assets" / "Materials", fsError);
    REQUIRE_FALSE(fsError);
    const auto files = hbn::platform::createFileSystem();
    REQUIRE(files);

    hbn::editor::MaterialDocument document;
    std::string error;
    REQUIRE_MESSAGE(document.createNew("Phase2", &error), error);
    REQUIRE_MESSAGE(document.setMetallic(0.3f, &error), error);
    REQUIRE_MESSAGE(document.setRoughness(0.7f, &error), error);
    REQUIRE_MESSAGE(document.setAlphaMode(hbn::editor::MaterialAlphaMode::Mask, &error), error);
    const std::filesystem::path source = root / "Assets" / "Materials" / "phase2.hbnmaterial";
    REQUIRE_MESSAGE(document.saveToFile(source.string(), *files, &error), error);

    const std::string relative = "Assets/Materials/phase2.hbnmaterial";
    parcel::import::ImportRequest request;
    request.project_root = root.string();
    request.source_path = source.string();
    request.project_relative_path = relative;
    request.source_guid = parcel::import::MakeSourceGuid(relative);
    parcel::assets::JsonValue settings;
    request.settings = &settings;
    parcel::import::TextureCanonicalIndex textures;
    request.texture_index = &textures;

    auto importers = parcel::import::CreateStandardImporterRegistry();
    REQUIRE(importers);
    const auto* importer = importers.Value().FindForExtension(".hbnmaterial");
    REQUIRE(importer != nullptr);
    auto imported = importer->Import(request);
    if (!imported) {
        FAIL(imported.GetError().ToString());
    }
    const parcel::assets::MaterialAsset* material = nullptr;
    for (const parcel::import::CookedAsset& asset : imported.Value().assets) {
        if (asset.role == "material") {
            material = static_cast<const parcel::assets::MaterialAsset*>(asset.object.get());
        }
    }
    REQUIRE(material != nullptr);
    CHECK(material->name == "Phase2");
    CHECK(material->metallic == doctest::Approx(0.3f));
    CHECK(material->roughness == doctest::Approx(0.7f));
    CHECK(material->alpha_mode == parcel::assets::AlphaMode::Mask);
#endif
}
