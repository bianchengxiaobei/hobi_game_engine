#include <doctest/doctest.h>

#include <cmath>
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

hbn::asset::AssetGuid makeClothGuid() {
    hbn::asset::AssetGuid guid;
    guid.bytes[0] = 0x5a;
    guid.bytes[15] = 0xa5;
    return guid;
}

hbn::SoftBody makeSoftBody() {
    hbn::SoftBody body;
    body.cloth = makeClothGuid();
    body.enabled = false;
    body.gravityFactor = 0.75F;
    body.pressure = 120.0F;
    body.friction = 0.35F;
    body.restitution = 0.15F;
    body.iterations = 9;
    body.vertexRadius = 0.025F;
    body.doubleSided = false;
    body.layer = 7;
    body.mask = 0x00ff00ffU;
    body.selfCollision = true;
    return body;
}

bool isNull(const entt::entity entity) { return entity == entt::null; }

void checkSoftBody(const hbn::SoftBody& body) {
    CHECK(body.cloth == makeClothGuid());
    CHECK_FALSE(body.enabled);
    CHECK(body.gravityFactor == doctest::Approx(0.75F));
    CHECK(body.pressure == doctest::Approx(120.0F));
    CHECK(body.friction == doctest::Approx(0.35F));
    CHECK(body.restitution == doctest::Approx(0.15F));
    CHECK(body.iterations == 9);
    CHECK(body.vertexRadius == doctest::Approx(0.025F));
    CHECK_FALSE(body.doubleSided);
    CHECK(body.layer == 7);
    CHECK(body.mask == 0x00ff00ffU);
    CHECK(body.selfCollision);
}

} // namespace

TEST_CASE("soft body metadata round-trips through scene and prefab") {
    hbn::World source;
    const hbn::PersistentId root =
        source.commands().create({}, [&source](const entt::entity entity) {
            source.registry().emplace<hbn::Name>(entity, hbn::Name{"ClothRoot"});
            source.registry().emplace<hbn::LocalTransform>(entity, hbn::LocalTransform{});
            source.registry().emplace<hbn::SoftBody>(entity, makeSoftBody());
        });
    source.endFrame();

    hbn::scene::SceneData document;
    std::string error;
    REQUIRE_MESSAGE(hbn::scene::SceneWriter::write(source, {}, document, &error), error);
    REQUIRE(document.softBodies().size() == 1);
    CHECK(document.softBodies().front().entity == root);
    checkSoftBody(document.softBodies().front().softBody);

    std::vector<std::byte> bytes;
    REQUIRE_MESSAGE(hbn::scene::SceneWriter::encode(document, bytes, &error), error);
    hbn::scene::SceneData decoded;
    REQUIRE_MESSAGE(hbn::scene::SceneLoader::decode(bytes, decoded, &error), error);
    REQUIRE(decoded.softBodies().size() == 1);
    checkSoftBody(decoded.softBodies().front().softBody);

    hbn::scene::SceneLoader loader;
    hbn::World target;
    REQUIRE_MESSAGE(loader.instantiate(decoded, target, &error), error);
    const entt::entity targetRoot = target.lookup(root);
    REQUIRE_FALSE(isNull(targetRoot));
    const auto* targetBody = target.registry().try_get<hbn::SoftBody>(targetRoot);
    REQUIRE(targetBody != nullptr);
    checkSoftBody(*targetBody);

    hbn::World deferredTarget;
    REQUIRE_MESSAGE(
        loader.instantiateDeferred(decoded, deferredTarget, deferredTarget.commands(), &error),
        error);
    deferredTarget.endFrame();
    const auto* deferredBody =
        deferredTarget.registry().try_get<hbn::SoftBody>(deferredTarget.lookup(root));
    REQUIRE(deferredBody != nullptr);
    checkSoftBody(*deferredBody);

    hbn::scene::SceneLoadOptions cellOptions;
    cellOptions.cellSlot = 3;
    hbn::World cellTarget;
    REQUIRE_MESSAGE(loader.instantiate(decoded, cellTarget, cellOptions, &error), error);
    const auto* cellBody = cellTarget.registry().try_get<hbn::SoftBody>(
        cellTarget.lookup(hbn::toCellEntityId(root, 3)));
    REQUIRE(cellBody != nullptr);
    checkSoftBody(*cellBody);

    hbn::asset::AssetGuid prefabGuid;
    prefabGuid.bytes[1] = 0x77;
    hbn::scene::Prefab prefab;
    REQUIRE_MESSAGE(hbn::scene::Prefab::create(decoded, root, prefabGuid, prefab, &error), error);
    std::vector<std::byte> prefabBytes;
    REQUIRE_MESSAGE(prefab.encode(prefabBytes, &error), error);
    hbn::scene::Prefab loadedPrefab;
    REQUIRE_MESSAGE(hbn::scene::Prefab::decode(prefabBytes, loadedPrefab, &error), error);

    hbn::World prefabTarget;
    hbn::PersistentId prefabRoot;
    REQUIRE_MESSAGE(loadedPrefab.instantiate(prefabTarget, {}, hbn::LocalTransform{}, &error,
                                             nullptr, &prefabRoot),
                    error);
    const auto* prefabBody =
        prefabTarget.registry().try_get<hbn::SoftBody>(prefabTarget.lookup(prefabRoot));
    REQUIRE(prefabBody != nullptr);
    checkSoftBody(*prefabBody);

    hbn::World deferredPrefabTarget;
    hbn::PersistentId deferredPrefabRoot;
    REQUIRE_MESSAGE(loadedPrefab.instantiateDeferred(
                        deferredPrefabTarget, deferredPrefabTarget.commands(), {},
                        hbn::LocalTransform{}, &error, nullptr, &deferredPrefabRoot),
                    error);
    deferredPrefabTarget.endFrame();
    const auto* deferredPrefabBody = deferredPrefabTarget.registry().try_get<hbn::SoftBody>(
        deferredPrefabTarget.lookup(deferredPrefabRoot));
    REQUIRE(deferredPrefabBody != nullptr);
    checkSoftBody(*deferredPrefabBody);

    hbn::World cellPrefabTarget;
    hbn::PersistentId cellPrefabRoot;
    REQUIRE_MESSAGE(loadedPrefab.instantiate(cellPrefabTarget, {}, hbn::LocalTransform{}, &error,
                                             nullptr, &cellPrefabRoot),
                    error);
    const auto* cellPrefabBody =
        cellPrefabTarget.registry().try_get<hbn::SoftBody>(cellPrefabTarget.lookup(cellPrefabRoot));
    REQUIRE(cellPrefabBody != nullptr);
    checkSoftBody(*cellPrefabBody);
}
