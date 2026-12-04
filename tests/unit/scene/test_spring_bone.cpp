#include <doctest/doctest.h>

#include <string>
#include <vector>

#include <hbn/core/cell_id.hpp>
#include <hbn/core/ids.hpp>
#include <hbn/scene/components.hpp>
#include <hbn/scene/prefab.hpp>
#include <hbn/scene/scene_loader.hpp>
#include <hbn/scene/scene_writer.hpp>
#include <hbn/world/world.hpp>

namespace {

bool isNull(const entt::entity entity) { return entity == entt::null; }

} // namespace

TEST_CASE("spring bone metadata round-trips through scene data") {
    hbn::World source;
    const hbn::PersistentId root =
        source.commands().create({}, [&source](const entt::entity entity) {
            source.registry().emplace<hbn::Name>(entity, hbn::Name{"Root"});
            source.registry().emplace<hbn::LocalTransform>(entity, hbn::LocalTransform{});
        });
    const hbn::PersistentId jointOne =
        source.commands().create(root, [&source](const entt::entity entity) {
            source.registry().emplace<hbn::Name>(entity, hbn::Name{"JointOne"});
            source.registry().emplace<hbn::LocalTransform>(entity,
                                                           hbn::LocalTransform{{0.0F, 1.0F, 0.0F}});
        });
    const hbn::PersistentId jointTwo =
        source.commands().create(jointOne, [&source](const entt::entity entity) {
            source.registry().emplace<hbn::Name>(entity, hbn::Name{"JointTwo"});
            source.registry().emplace<hbn::LocalTransform>(entity,
                                                           hbn::LocalTransform{{0.0F, 1.0F, 0.0F}});
        });
    source.commands().withComponent(
        root, [&source, root, jointOne, jointTwo](const entt::entity entity) {
            hbn::SpringBone springBone;
            springBone.enabled = false;
            springBone.updateStride = 3;
            springBone.joints = {jointOne, jointTwo};
            springBone.settings = {{0.7F, 0.1F, 0.5F, {0.0F, -0.5F, 0.0F}, 0.03F, 35.0F}};
            springBone.colliders = {{root, {0.0F, 0.5F, 0.0F}, 0.2F, 0.4F}};
            source.registry().emplace<hbn::SpringBone>(entity, std::move(springBone));
        });
    source.endFrame();

    hbn::scene::SceneData document;
    std::string error;
    REQUIRE_MESSAGE(hbn::scene::SceneWriter::write(source, {}, document, &error), error);
    REQUIRE(document.springBones().size() == 1);
    CHECK(document.springBones().front().entity == root);
    CHECK_FALSE(document.springBones().front().springBone.enabled);

    std::vector<std::byte> bytes;
    REQUIRE_MESSAGE(hbn::scene::SceneWriter::encode(document, bytes, &error), error);
    hbn::scene::SceneData decoded;
    REQUIRE_MESSAGE(hbn::scene::SceneLoader::decode(bytes, decoded, &error), error);
    REQUIRE(decoded.springBones().size() == 1);
    const hbn::SpringBone& decodedBone = decoded.springBones().front().springBone;
    CHECK_FALSE(decodedBone.enabled);
    CHECK(decodedBone.updateStride == 3);
    REQUIRE(decodedBone.joints.size() == 2);
    CHECK(decodedBone.joints[0] == jointOne);
    CHECK(decodedBone.joints[1] == jointTwo);
    REQUIRE(decodedBone.settings.size() == 1);
    CHECK(decodedBone.settings.front().stiffness == doctest::Approx(0.7F));
    CHECK(decodedBone.settings.front().gravityDir.y == doctest::Approx(-0.5F));
    CHECK(decodedBone.settings.front().maxAngleDegrees == doctest::Approx(35.0F));
    REQUIRE(decodedBone.colliders.size() == 1);
    CHECK(decodedBone.colliders.front().entity == root);
    CHECK(decodedBone.colliders.front().radius == doctest::Approx(0.2F));
    CHECK(decodedBone.colliders.front().height == doctest::Approx(0.4F));

    hbn::World target;
    hbn::scene::SceneLoader loader;
    REQUIRE_MESSAGE(loader.instantiate(decoded, target, &error), error);
    const entt::entity targetRoot = target.lookup(root);
    REQUIRE_FALSE(isNull(targetRoot));
    const auto* targetBone = target.registry().try_get<hbn::SpringBone>(targetRoot);
    REQUIRE(targetBone != nullptr);
    CHECK(targetBone->joints[0] == jointOne);
    CHECK(targetBone->colliders.front().entity == root);

    hbn::World deferredTarget;
    REQUIRE_MESSAGE(
        loader.instantiateDeferred(decoded, deferredTarget, deferredTarget.commands(), &error),
        error);
    deferredTarget.endFrame();
    const entt::entity deferredRoot = deferredTarget.lookup(root);
    REQUIRE_FALSE(isNull(deferredRoot));
    const auto* deferredBone = deferredTarget.registry().try_get<hbn::SpringBone>(deferredRoot);
    REQUIRE(deferredBone != nullptr);
    CHECK(deferredBone->joints[0] == jointOne);
    CHECK(deferredBone->colliders.front().entity == root);

    hbn::scene::SceneLoadOptions cellOptions;
    cellOptions.cellSlot = 7;

    hbn::World cellTarget;
    REQUIRE_MESSAGE(loader.instantiate(decoded, cellTarget, cellOptions, &error), error);
    const entt::entity cellRoot = cellTarget.lookup(hbn::toCellEntityId(root, 7));
    REQUIRE_FALSE(isNull(cellRoot));
    const auto* cellBone = cellTarget.registry().try_get<hbn::SpringBone>(cellRoot);
    REQUIRE(cellBone != nullptr);
    CHECK(cellBone->joints[0] == hbn::toCellEntityId(jointOne, 7));
    CHECK(cellBone->colliders.front().entity == hbn::toCellEntityId(root, 7));

    hbn::World cellDeferredTarget;
    REQUIRE_MESSAGE(loader.instantiateDeferred(decoded, cellDeferredTarget,
                                               cellDeferredTarget.commands(), cellOptions, &error),
                    error);
    cellDeferredTarget.endFrame();
    const entt::entity cellDeferredRoot = cellDeferredTarget.lookup(hbn::toCellEntityId(root, 7));
    REQUIRE_FALSE(isNull(cellDeferredRoot));
    const auto* cellDeferredBone =
        cellDeferredTarget.registry().try_get<hbn::SpringBone>(cellDeferredRoot);
    REQUIRE(cellDeferredBone != nullptr);
    CHECK(cellDeferredBone->joints[0] == hbn::toCellEntityId(jointOne, 7));
    CHECK(cellDeferredBone->colliders.front().entity == hbn::toCellEntityId(root, 7));

    hbn::asset::AssetGuid prefabGuid;
    prefabGuid.bytes[0] = 0x71;
    hbn::scene::Prefab prefab;
    REQUIRE_MESSAGE(hbn::scene::Prefab::create(decoded, root, prefabGuid, prefab, &error), error);
    std::vector<std::byte> prefabBytes;
    REQUIRE_MESSAGE(prefab.encode(prefabBytes, &error), error);
    hbn::scene::Prefab loadedPrefab;
    REQUIRE_MESSAGE(hbn::scene::Prefab::decode(prefabBytes, loadedPrefab, &error), error);

    hbn::World prefabTarget;
    prefabTarget.commands().reserveIdsThrough(100);
    hbn::PersistentId prefabRoot;
    REQUIRE_MESSAGE(loadedPrefab.instantiate(prefabTarget, {}, hbn::LocalTransform{}, &error,
                                             nullptr, &prefabRoot),
                    error);
    const auto* prefabBone =
        prefabTarget.registry().try_get<hbn::SpringBone>(prefabTarget.lookup(prefabRoot));
    REQUIRE(prefabBone != nullptr);
    REQUIRE(prefabBone->joints.size() == 2);
    CHECK(prefabBone->joints[0].value > 100);
    CHECK(prefabBone->joints[1].value > 100);
    CHECK_FALSE(isNull(prefabTarget.lookup(prefabBone->joints[0])));
    CHECK_FALSE(isNull(prefabTarget.lookup(prefabBone->joints[1])));
    CHECK_FALSE(isNull(prefabTarget.lookup(prefabBone->colliders.front().entity)));

    hbn::World deferredPrefabTarget;
    deferredPrefabTarget.commands().reserveIdsThrough(200);
    hbn::PersistentId deferredPrefabRoot;
    REQUIRE_MESSAGE(loadedPrefab.instantiateDeferred(
                        deferredPrefabTarget, deferredPrefabTarget.commands(), {},
                        hbn::LocalTransform{}, &error, nullptr, &deferredPrefabRoot),
                    error);
    deferredPrefabTarget.endFrame();
    const auto* deferredPrefabBone = deferredPrefabTarget.registry().try_get<hbn::SpringBone>(
        deferredPrefabTarget.lookup(deferredPrefabRoot));
    REQUIRE(deferredPrefabBone != nullptr);
    REQUIRE(deferredPrefabBone->joints.size() == 2);
    CHECK(deferredPrefabBone->joints[0].value > 200);
    CHECK(deferredPrefabBone->joints[1].value > 200);
    CHECK_FALSE(isNull(deferredPrefabTarget.lookup(deferredPrefabBone->joints[0])));
    CHECK_FALSE(isNull(deferredPrefabTarget.lookup(deferredPrefabBone->joints[1])));
    CHECK_FALSE(isNull(deferredPrefabTarget.lookup(deferredPrefabBone->colliders.front().entity)));
}
