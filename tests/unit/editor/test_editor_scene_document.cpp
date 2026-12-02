#include <hbn/editor/editor_scene_document.hpp>

#include <hbn/asset/asset.hpp>
#include <hbn/scene/components.hpp>
#include <hbn/world/components.hpp>
#include <hbn/world/world.hpp>

#include <doctest/doctest.h>

#include <algorithm>
#include <filesystem>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

namespace {

hbn::PersistentId findEntityId(const hbn::World& world, const std::string_view name) {
    for (const auto [entity, id] : world.registry().view<const hbn::PersistentId>().each()) {
        const auto* component = world.registry().try_get<hbn::Name>(entity);
        if (component != nullptr && component->value == name) {
            return id;
        }
    }
    return hbn::PersistentId::invalid();
}

bool hasIssue(const hbn::editor::SceneValidationReport& report, const std::string_view code) {
    return std::any_of(
        report.issues.begin(), report.issues.end(),
        [code](const hbn::editor::SceneValidationIssue& issue) { return issue.code == code; });
}

bool hasComponent(const std::vector<std::string>& components, const std::string_view name) {
    return std::find(components.begin(), components.end(), name) != components.end();
}

} // namespace

TEST_CASE("editor scene document creates a default scene") {
    hbn::editor::SceneDocument document;
    document.createNew();

    const hbn::World& world = document.world();
    CHECK(world.registry().view<const hbn::PersistentId>().size() == std::size_t{2});

    const hbn::PersistentId root = findEntityId(world, "Scene");
    const hbn::PersistentId player = findEntityId(world, "Player");
    REQUIRE(root.valid());
    REQUIRE(player.valid());

    const entt::entity rootEntity = world.lookup(root);
    const entt::entity playerEntity = world.lookup(player);
    REQUIRE((rootEntity != entt::null));
    REQUIRE((playerEntity != entt::null));

    const auto* playerParent = world.registry().try_get<hbn::Parent>(playerEntity);
    REQUIRE(playerParent != nullptr);
    CHECK(playerParent->value == rootEntity);

    const auto* playerTransform = world.registry().try_get<hbn::LocalTransform>(playerEntity);
    REQUIRE(playerTransform != nullptr);
    CHECK(playerTransform->position == (hbn::Vec3{0.0F, 0.0F, 0.0F}));

    const auto* rootChildren = world.registry().try_get<hbn::Children>(rootEntity);
    REQUIRE(rootChildren != nullptr);
    REQUIRE(rootChildren->value.size() == 1U);
    CHECK(rootChildren->value.front() == playerEntity);

    CHECK(document.path().empty());
    CHECK(document.settings().empty());
}

TEST_CASE("editor scene document describes hierarchy, filtering and pagination") {
    hbn::editor::SceneDocument document;
    document.createNew();

    const hbn::editor::SceneDescription description = document.describe();
    CHECK(description.totalEntities == 2U);
    REQUIRE(description.entities.size() == 2U);
    CHECK(description.entities[0].name == "Scene");
    CHECK(description.entities[0].depth == 0);
    CHECK(description.entities[1].name == "Player");
    CHECK(description.entities[1].depth == 1);
    CHECK(description.entities[1].parent == description.entities[0].id);
    REQUIRE(description.entities[0].children.size() == 1U);
    CHECK(description.entities[0].children.front() == description.entities[1].id);
    CHECK(hasComponent(description.entities[1].components, "Name"));
    CHECK(hasComponent(description.entities[1].components, "LocalTransform"));

    hbn::editor::SceneDescribeOptions options;
    options.filter = "play";
    options.limit = 1;
    const hbn::editor::SceneDescription filtered = document.describe(options);
    CHECK(filtered.totalEntities == 1U);
    REQUIRE(filtered.entities.size() == 1U);
    CHECK(filtered.entities.front().name == "Player");

    options.includeComponents = false;
    const hbn::editor::SceneDescription withoutComponents = document.describe(options);
    REQUIRE(withoutComponents.entities.size() == 1U);
    CHECK(withoutComponents.entities.front().components.empty());

    options.filter.clear();
    options.offset = 1;
    options.includeComponents = true;
    const hbn::editor::SceneDescription page = document.describe(options);
    CHECK(page.totalEntities == 2U);
    CHECK(page.offset == 1U);
    CHECK(page.limit == 1U);
    REQUIRE(page.entities.size() == 1U);
    CHECK(page.entities.front().name == "Player");
}

TEST_CASE("editor scene document validates hierarchy references and assets") {
    hbn::editor::SceneDocument document;
    document.createNew();

    hbn::World& world = document.world();
    const hbn::PersistentId root = findEntityId(world, "Scene");
    const hbn::PersistentId player = findEntityId(world, "Player");
    REQUIRE(root.valid());
    REQUIRE(player.valid());

    const entt::entity stale = world.registry().create();
    world.registry().destroy(stale);
    world.registry().emplace<hbn::Parent>(world.lookup(root), hbn::Parent{stale});

    hbn::MeshRenderer mesh;
    mesh.mesh.bytes[0] = 7;
    world.registry().emplace<hbn::MeshRenderer>(world.lookup(player), mesh);

    hbn::asset::AssetService assets;
    hbn::editor::SceneValidationReport report;
    CHECK_FALSE(document.validate(assets, report));
    CHECK(hasIssue(report, "invalid_parent"));
    CHECK(hasIssue(report, "missing_asset"));
    CHECK(report.errorCount() >= 2U);
}

TEST_CASE("editor scene document keeps the previous scene on a failed load") {
    hbn::editor::SceneDocument document;
    document.createNew();
    const std::size_t entityCount =
        document.world().registry().view<const hbn::PersistentId>().size();

    hbn::asset::AssetService assets;
    std::string error;
    CHECK_FALSE(document.load("missing-hbn-editor-scene.hbnscene", assets, &error));
    CHECK_FALSE(error.empty());
    CHECK(document.world().registry().view<const hbn::PersistentId>().size() == entityCount);
    CHECK(document.path().empty());
}

#if defined(HBN_EDITOR_HAS_PARCEL)
TEST_CASE("editor scene document saves and reloads settings") {
    hbn::editor::SceneDocument document;
    document.createNew();

    hbn::World& world = document.world();
    const hbn::PersistentId player = findEntityId(world, "Player");
    REQUIRE(player.valid());
    world.registry().emplace<hbn::Camera>(world.lookup(player), hbn::Camera{});

    document.settings().pipelineSettings.bytes[1] = 0x22;
    document.settings().shadowSettings.bytes[0] = 0x33;
    document.settings().shadowSettings.bytes[15] = 0x44;

    const std::filesystem::path path =
        std::filesystem::temp_directory_path() / "hbn_editor_scene_document_test.hbnscene";
    std::error_code fsError;
    std::filesystem::remove(path, fsError);

    std::string error;
    REQUIRE_MESSAGE(document.save(path.string(), &error), error);
    CHECK(document.path() == path.string());

    hbn::asset::AssetService assets;
    hbn::editor::SceneDocument loaded;
    REQUIRE_MESSAGE(loaded.load(path.string(), assets, &error), error);
    CHECK(loaded.path() == path.string());
    CHECK(loaded.settings().pipelineSettings.bytes[1] == 0x22);
    CHECK(loaded.settings().shadowSettings.bytes[0] == 0x33);
    CHECK(loaded.settings().shadowSettings.bytes[15] == 0x44);

    const hbn::PersistentId loadedPlayer = findEntityId(loaded.world(), "Player");
    REQUIRE(loadedPlayer.valid());
    CHECK((loaded.world().registry().try_get<hbn::Camera>(loaded.world().lookup(loadedPlayer)) !=
           nullptr));
    CHECK(loaded.world().registry().view<const hbn::PersistentId>().size() == std::size_t{2});

    std::filesystem::remove(path, fsError);
}

TEST_CASE("editor scene document reserves loaded persistent ids") {
    hbn::editor::SceneDocument document;
    hbn::World& world = document.world();
    const hbn::PersistentId high = world.commands().createWithId(
        hbn::PersistentId(1000), {}, [&world](const entt::entity entity) {
            world.registry().emplace<hbn::Name>(entity, hbn::Name{"High"});
        });
    REQUIRE(high.valid());
    world.endFrame(0.0F);

    const std::filesystem::path path =
        std::filesystem::temp_directory_path() / "hbn_editor_scene_document_ids.hbnscene";
    std::error_code fsError;
    std::filesystem::remove(path, fsError);

    std::string error;
    REQUIRE_MESSAGE(document.save(path.string(), &error), error);

    hbn::asset::AssetService assets;
    hbn::editor::SceneDocument loaded;
    REQUIRE_MESSAGE(loaded.load(path.string(), assets, &error), error);

    const hbn::PersistentId next = loaded.world().commands().create({}, [](const entt::entity) {});
    loaded.world().endFrame(0.0F);
    CHECK(next.valid());
    CHECK(next.value > 1000U);

    std::filesystem::remove(path, fsError);
}
#endif
