#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <hbn/editor/editor_material_extract.hpp>

#include <hbn/platform/platform.hpp>
#include <hbn/scene/prefab.hpp>
#include <hbn/scene/scene_loader.hpp>
#include <hbn/scene/scene_writer.hpp>
#include <hbn/world/world.hpp>

#if defined(HBN_EDITOR_HAS_PARCEL_JSON)
#include <parcel/assets/asset_codec.hpp>
#include <parcel/assets/material_asset.hpp>
#include <parcel/assets/serializers.hpp>
#endif

#include <doctest/doctest.h>

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

namespace {

class TempDirectory {
  public:
    TempDirectory() {
        static std::atomic<std::uint64_t> counter{0};
        path_ = std::filesystem::temp_directory_path() /
                ("hbn_editor_material_extract_" + std::to_string(counter.fetch_add(1)));
        std::filesystem::remove_all(path_);
        std::filesystem::create_directories(path_);
    }

    ~TempDirectory() {
        std::error_code error;
        std::filesystem::remove_all(path_, error);
    }

    TempDirectory(const TempDirectory&) = delete;
    TempDirectory& operator=(const TempDirectory&) = delete;

    [[nodiscard]] const std::filesystem::path& path() const noexcept { return path_; }

  private:
    std::filesystem::path path_;
};

hbn::asset::AssetGuid guid(const std::uint8_t value) {
    hbn::asset::AssetGuid result;
    result.bytes.fill(value);
    return result;
}

bool isNull(const entt::entity entity) { return entity == entt::null; }

bool writeBytes(hbn::platform::IFileSystem& files, const std::filesystem::path& path,
                std::span<const std::byte> bytes) {
    std::error_code error;
    std::filesystem::create_directories(path.parent_path(), error);
    return static_cast<bool>(files.writeFile(path.string(), bytes));
}

} // namespace

TEST_CASE("material extraction maps cooked fields and texture references") {
#if !defined(HBN_EDITOR_HAS_PARCEL_JSON)
    MESSAGE("Parcel asset runtime is unavailable");
#else
    parcel::assets::MaterialAsset material;
    material.name = "DCC Material";
    material.type = parcel::assets::MaterialType::Unlit;
    material.alpha_mode = parcel::assets::AlphaMode::Mask;
    material.double_sided = true;
    material.render_queue = 2300;
    material.base_color_factor = parcel::Vec4{0.25f, 0.5f, 0.75f, 1.0f};
    material.metallic = 0.4f;
    material.roughness = 0.6f;
    material.emissive_factor = parcel::Vec3{0.1f, 0.2f, 0.3f};
    material.clear_coat = 0.2f;
    material.features = parcel::assets::MaterialFeatureClearCoat;
    material.base_color_texture.texture.bytes.fill(0x22);
    material.base_color_texture.uv_set = 1;
    material.base_color_texture.sampler.wrap_s = parcel::assets::TextureWrap::Repeat;
    material.base_color_texture.sampler.min_filter = parcel::assets::TextureFilter::Nearest;

    parcel::assets::TypeRegistry registry;
    REQUIRE(parcel::assets::RegisterStandardAssetSerializers(registry));
    auto bytes = parcel::assets::EncodeAssetBytes(material, registry);
    REQUIRE(bytes);

    hbn::editor::MaterialExtractionResult result;
    const auto resolver = [](const hbn::asset::AssetGuid texture, std::string& path) {
        if (texture == guid(0x22)) {
            path = "Assets/Textures/dcc.png";
            return true;
        }
        return false;
    };
    std::string error;
    REQUIRE_MESSAGE(
        hbn::editor::extractMaterialSourceFromBytes(bytes.Value(), result, resolver, &error),
        error);
    CHECK(result.source.name == "DCC Material");
    CHECK(result.source.type == hbn::editor::MaterialSourceType::Unlit);
    CHECK(result.source.alphaMode == hbn::editor::MaterialAlphaMode::Mask);
    CHECK(result.source.doubleSided);
    CHECK(result.source.renderQueue == 2300);
    CHECK(result.source.baseColor.x == doctest::Approx(0.25f));
    CHECK(result.source.metallic == doctest::Approx(0.4f));
    REQUIRE(result.source
                .textures[static_cast<std::size_t>(hbn::editor::MaterialTextureSlot::BaseColor)]);
    const auto& texture =
        *result.source
             .textures[static_cast<std::size_t>(hbn::editor::MaterialTextureSlot::BaseColor)];
    CHECK(texture.path == "Assets/Textures/dcc.png");
    CHECK(texture.uvSet == 1);
    CHECK(texture.sampler.wrapS == hbn::editor::MaterialWrapMode::Repeat);
    CHECK(texture.sampler.minFilter == hbn::editor::MaterialFilterMode::Nearest);
    CHECK(result.unresolvedTextures.empty());
#endif
}

TEST_CASE("material replacement updates scenes and nested prefabs transactionally") {
    TempDirectory temp;
    const auto files = hbn::platform::createFileSystem();
    REQUIRE(files);
    const hbn::asset::AssetGuid oldGuid = guid(0x11);
    const hbn::asset::AssetGuid newGuid = guid(0x44);

    hbn::World world;
    const hbn::PersistentId root =
        world.commands().create({}, [&world, oldGuid](const entt::entity entity) {
            world.registry().emplace<hbn::Name>(entity, hbn::Name{"Root"});
            world.registry().emplace<hbn::LocalTransform>(entity, hbn::LocalTransform{});
            hbn::MeshRenderer renderer;
            renderer.materials.push_back(oldGuid);
            world.registry().emplace<hbn::MeshRenderer>(entity, renderer);
        });
    world.endFrame();

    hbn::scene::SceneData scene;
    std::string error;
    REQUIRE_MESSAGE(hbn::scene::SceneWriter::write(world, {}, scene, &error), error);
    std::vector<std::byte> sceneBytes;
    REQUIRE_MESSAGE(hbn::scene::SceneWriter::encode(scene, sceneBytes, &error), error);
    const std::filesystem::path scenePath = temp.path() / "Level.hbnscene";
    REQUIRE(writeBytes(*files, scenePath, sceneBytes));

    hbn::scene::Prefab prefab;
    REQUIRE_MESSAGE(hbn::scene::Prefab::create(scene, root, guid(0x55), prefab, &error), error);
    std::vector<std::byte> prefabBytes;
    REQUIRE_MESSAGE(prefab.encode(prefabBytes, &error), error);
    const std::filesystem::path prefabPath = temp.path() / "Nested" / "Prop.hbnprefab";
    REQUIRE(writeBytes(*files, prefabPath, prefabBytes));

    const std::filesystem::path brokenPath = temp.path() / "Broken.hbnscene";
    REQUIRE(
        writeBytes(*files, brokenPath,
                   std::span<const std::byte>(reinterpret_cast<const std::byte*>("broken"), 6)));
    const auto originalScene = files->readFile(scenePath.string());
    REQUIRE(originalScene);

    hbn::editor::MaterialReferenceReplacementResult result;
    CHECK_FALSE(hbn::editor::replaceMaterialReferencesInProject(temp.path().string(), oldGuid,
                                                                newGuid, &result, &error));
    CHECK_FALSE(error.empty());
    const auto unchangedScene = files->readFile(scenePath.string());
    REQUIRE(unchangedScene);
    CHECK(unchangedScene.value() == originalScene.value());

    std::filesystem::remove(brokenPath);
    REQUIRE_MESSAGE(hbn::editor::replaceMaterialReferencesInProject(temp.path().string(), oldGuid,
                                                                    newGuid, &result, &error),
                    error);
    CHECK(result.scenes == 1);
    CHECK(result.prefabs == 1);
    CHECK(result.references == 2);

    const auto replacedScene = files->readFile(scenePath.string());
    REQUIRE(replacedScene);
    hbn::scene::SceneData decodedScene;
    REQUIRE_MESSAGE(hbn::scene::SceneLoader::decode(replacedScene.value(), decodedScene, &error),
                    error);
    hbn::World loaded;
    hbn::scene::SceneLoader loader;
    REQUIRE_MESSAGE(loader.instantiate(decodedScene, loaded, &error), error);
    const entt::entity loadedRoot = loaded.lookup(root);
    REQUIRE_FALSE(isNull(loadedRoot));
    const auto* renderer = loaded.registry().try_get<hbn::MeshRenderer>(loadedRoot);
    REQUIRE(renderer != nullptr);
    CHECK(renderer->materials.front() == newGuid);

    const auto replacedPrefab = files->readFile(prefabPath.string());
    REQUIRE(replacedPrefab);
    hbn::scene::Prefab loadedPrefab;
    REQUIRE_MESSAGE(hbn::scene::Prefab::decode(replacedPrefab.value(), loadedPrefab, &error),
                    error);
    REQUIRE(loadedPrefab.world() != nullptr);
    auto prefabView = loadedPrefab.world()->registry().view<hbn::MeshRenderer>();
    REQUIRE(prefabView.begin() != prefabView.end());
    CHECK(prefabView.get<hbn::MeshRenderer>(*prefabView.begin()).materials.front() == newGuid);
}
