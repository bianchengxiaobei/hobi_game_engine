#include <doctest/doctest.h>

#include <hbn/core/ids.hpp>
#include <hbn/scene/components.hpp>
#include <hbn/scene/prefab.hpp>
#include <hbn/scene/scene_loader.hpp>
#include <hbn/scene/scene_writer.hpp>
#include <hbn/world/world.hpp>

#include <cstddef>
#include <string>
#include <vector>

namespace {
bool isNull(entt::entity entity) { return entity == entt::null; }
} // namespace

TEST_CASE("scene round-trips 2d physics components") {
    hbn::World world;
    const hbn::PersistentId ground =
        world.commands().create({}, [&world](const entt::entity entity) {
            world.registry().emplace<hbn::Name>(entity, hbn::Name{"Ground2D"});
            hbn::LocalTransform transform;
            transform.position = {0.0F, 0.0F, 0.0F};
            world.registry().emplace<hbn::LocalTransform>(entity, transform);
            hbn::Collider2D collider;
            collider.shape = hbn::Collider2DShape::Box;
            collider.size = {8.0F, 1.0F};
            collider.layer = 1;
            world.registry().emplace<hbn::Collider2D>(entity, collider);
        });
    const hbn::PersistentId body = world.commands().create({}, [&world](const entt::entity entity) {
        world.registry().emplace<hbn::Name>(entity, hbn::Name{"Body2D"});
        hbn::LocalTransform transform;
        transform.position = {0.0F, 3.0F, 0.0F};
        world.registry().emplace<hbn::LocalTransform>(entity, transform);
        hbn::RigidBody2D rigid;
        rigid.motionType = hbn::MotionType::Dynamic;
        rigid.mass = 2.0F;
        rigid.gravityScale = 0.5F;
        rigid.fixedRotation = true;
        world.registry().emplace<hbn::RigidBody2D>(entity, rigid);
        hbn::Collider2D collider;
        collider.shape = hbn::Collider2DShape::Polygon;
        collider.points = {{-0.5F, -0.5F}, {0.5F, -0.5F}, {0.0F, 0.5F}};
        collider.trigger = true;
        collider.friction = 0.25F;
        collider.layer = 2;
        collider.mask = 0x3U;
        world.registry().emplace<hbn::Collider2D>(entity, collider);
    });
    world.endFrame();
    {
        hbn::Joint2D joint;
        joint.connected = ground;
        joint.kind = hbn::Joint2DKind::Wheel;
        joint.anchorA = {0.0F, 1.0F};
        joint.anchorB = {0.0F, -1.0F};
        joint.enableLimit = true;
        joint.minLimit = -0.5F;
        joint.maxLimit = 0.5F;
        joint.collideConnected = true;
        world.registry().emplace<hbn::Joint2D>(world.lookup(body), joint);
    }

    hbn::scene::SceneData saved;
    std::string error;
    REQUIRE_MESSAGE(hbn::scene::SceneWriter::write(world, {}, saved, &error), error);
    std::vector<std::byte> bytes;
    REQUIRE_MESSAGE(hbn::scene::SceneWriter::encode(saved, bytes, &error), error);
    hbn::scene::SceneData decoded;
    REQUIRE_MESSAGE(hbn::scene::SceneLoader::decode(bytes, decoded, &error), error);
    hbn::World target;
    hbn::scene::SceneLoader loader;
    REQUIRE_MESSAGE(loader.instantiate(decoded, target, &error), error);

    const entt::entity loadedBody = target.lookup(body);
    REQUIRE_FALSE(isNull(loadedBody));
    REQUIRE(target.registry().all_of<hbn::RigidBody2D>(loadedBody));
    REQUIRE(target.registry().all_of<hbn::Collider2D>(loadedBody));
    REQUIRE(target.registry().all_of<hbn::Joint2D>(loadedBody));
    const hbn::RigidBody2D& rigid = target.registry().get<hbn::RigidBody2D>(loadedBody);
    CHECK(rigid.motionType == hbn::MotionType::Dynamic);
    CHECK(rigid.mass == doctest::Approx(2.0F));
    CHECK(rigid.gravityScale == doctest::Approx(0.5F));
    CHECK(rigid.fixedRotation);
    const hbn::Collider2D& collider = target.registry().get<hbn::Collider2D>(loadedBody);
    CHECK(collider.shape == hbn::Collider2DShape::Polygon);
    REQUIRE(collider.points.size() == 3U);
    CHECK(collider.points[1] == (hbn::Vec2{0.5F, -0.5F}));
    CHECK(collider.trigger);
    CHECK(collider.layer == 2U);
    CHECK(collider.mask == 3U);
    const hbn::Joint2D& joint = target.registry().get<hbn::Joint2D>(loadedBody);
    CHECK(joint.connected == ground);
    CHECK(joint.kind == hbn::Joint2DKind::Wheel);
    CHECK(joint.anchorA == (hbn::Vec2{0.0F, 1.0F}));
    CHECK(joint.enableLimit);
    CHECK(joint.minLimit == doctest::Approx(-0.5F));
}

TEST_CASE("prefab round-trips 2d physics components") {
    hbn::World source;
    const hbn::PersistentId root =
        source.commands().create({}, [&source](const entt::entity entity) {
            source.registry().emplace<hbn::Name>(entity, hbn::Name{"Root2D"});
            source.registry().emplace<hbn::LocalTransform>(entity, hbn::LocalTransform{});
            hbn::Collider2D collider;
            collider.shape = hbn::Collider2DShape::Box;
            collider.size = {4.0F, 1.0F};
            source.registry().emplace<hbn::Collider2D>(entity, collider);
        });
    const hbn::PersistentId child =
        source.commands().create({}, [&source, root](const entt::entity entity) {
            source.registry().emplace<hbn::Name>(entity, hbn::Name{"Child2D"});
            source.registry().emplace<hbn::Parent>(entity, hbn::Parent{source.lookup(root)});
            hbn::LocalTransform transform;
            transform.position = {0.0F, 2.0F, 0.0F};
            source.registry().emplace<hbn::LocalTransform>(entity, transform);
            hbn::RigidBody2D rigid;
            rigid.motionType = hbn::MotionType::Dynamic;
            rigid.mass = 1.5F;
            source.registry().emplace<hbn::RigidBody2D>(entity, rigid);
            hbn::Collider2D collider;
            collider.shape = hbn::Collider2DShape::Circle;
            collider.radius = 0.5F;
            collider.trigger = true;
            source.registry().emplace<hbn::Collider2D>(entity, collider);
        });
    source.endFrame();
    {
        hbn::Joint2D joint;
        joint.connected = root;
        joint.kind = hbn::Joint2DKind::Distance;
        joint.length = 2.0F;
        source.registry().emplace<hbn::Joint2D>(source.lookup(child), joint);
    }

    hbn::scene::SceneData document;
    std::string error;
    REQUIRE_MESSAGE(hbn::scene::SceneWriter::write(source, {}, document, &error), error);
    hbn::asset::AssetGuid guid;
    guid.bytes[0] = 0x2d;
    hbn::scene::Prefab prefab;
    REQUIRE_MESSAGE(hbn::scene::Prefab::create(document, root, guid, prefab, &error), error);
    std::vector<std::byte> bytes;
    REQUIRE_MESSAGE(prefab.encode(bytes, &error), error);
    hbn::scene::Prefab loaded;
    REQUIRE_MESSAGE(hbn::scene::Prefab::decode(bytes, loaded, &error), error);
    hbn::World target;
    REQUIRE_MESSAGE(loaded.instantiate(target, {}, {}, &error), error);

    const auto bodies = target.registry().view<const hbn::RigidBody2D>();
    REQUIRE(bodies.size() == 1U);
    const entt::entity loadedChild = bodies.front();
    REQUIRE(target.registry().all_of<hbn::Collider2D>(loadedChild));
    REQUIRE(target.registry().all_of<hbn::Joint2D>(loadedChild));
    const hbn::RigidBody2D& rigid = target.registry().get<hbn::RigidBody2D>(loadedChild);
    CHECK(rigid.motionType == hbn::MotionType::Dynamic);
    CHECK(rigid.mass == doctest::Approx(1.5F));
    const hbn::Collider2D& collider = target.registry().get<hbn::Collider2D>(loadedChild);
    CHECK(collider.shape == hbn::Collider2DShape::Circle);
    CHECK(collider.radius == doctest::Approx(0.5F));
    CHECK(collider.trigger);
    const hbn::Joint2D& joint = target.registry().get<hbn::Joint2D>(loadedChild);
    CHECK(joint.connected.valid());
    CHECK(joint.connected != target.persistentId(loadedChild));
    CHECK(target.registry().all_of<hbn::Collider2D>(target.lookup(joint.connected)));
}
