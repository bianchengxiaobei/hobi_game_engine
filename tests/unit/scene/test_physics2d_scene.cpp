#include <doctest/doctest.h>

#include <hbn/core/ids.hpp>
#include <hbn/scene/components.hpp>
#include <hbn/scene/prefab.hpp>
#include <hbn/scene/scene_loader.hpp>
#include <hbn/scene/sprite_alpha_contour.hpp>
#include <hbn/scene/sprite_collision.hpp>
#include <hbn/scene/scene_writer.hpp>
#include <hbn/world/world.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace {
bool isNull(entt::entity entity) { return entity == entt::null; }
} // namespace

TEST_CASE("sprite physics shape reports convex parts and point limits") {
    hbn::scene::SpritePhysicsShapeInfo info;
    std::string error;
    REQUIRE(hbn::scene::inspectSpritePhysicsShape({}, info, &error));
    CHECK(info.fallback);
    CHECK_FALSE(info.warning.empty());

    REQUIRE(hbn::scene::inspectSpritePhysicsShape(
        {{0.0F, 0.0F}, {1.0F, 0.0F}, {1.0F, 1.0F}, {0.0F, 1.0F}}, info, &error));
    CHECK(info.pointCount == 4);
    CHECK(info.triangleCount == 2);
    CHECK(info.convexPartCount == 1);
    CHECK(info.convex);
    CHECK(info.warning.empty());

    REQUIRE(hbn::scene::inspectSpritePhysicsShape(
        {{0.1F, 0.1F}, {0.9F, 0.1F}, {0.9F, 0.4F}, {0.4F, 0.4F}, {0.4F, 0.9F},
         {0.1F, 0.9F}}, info, &error));
    CHECK(info.pointCount == 6);
    CHECK(info.triangleCount == 4);
    CHECK(info.convexPartCount == 2);
    CHECK_FALSE(info.convex);
    CHECK(info.warning.find("concave") != std::string::npos);

    const std::vector<hbn::Vec2> tooMany(hbn::scene::kMaxSpritePhysicsShapePoints + 1U,
                                         hbn::Vec2{0.5F, 0.5F});
    CHECK_FALSE(hbn::scene::inspectSpritePhysicsShape(tooMany, info, &error));
    CHECK(error.find("4096") != std::string::npos);

    CHECK_FALSE(hbn::scene::inspectSpritePhysicsShape(
        {{0.0F, 0.0F}, {1.1F, 0.0F}, {0.0F, 1.0F}}, info, &error));
    CHECK(error.find("normalized") != std::string::npos);
}

TEST_CASE("sprite physics shape simplification removes redundant points") {
    const std::vector<hbn::Vec2> points = {
        {0.0F, 0.0F}, {0.5F, 0.0F}, {1.0F, 0.0F}, {1.0F, 0.5F},
        {1.0F, 1.0F}, {0.5F, 1.0F}, {0.0F, 1.0F}, {0.0F, 0.5F},
    };
    std::vector<hbn::Vec2> simplified;
    std::string error;
    REQUIRE_MESSAGE(hbn::scene::simplifySpritePhysicsShape(points, 0.0F, 256, simplified, &error),
                    error);
    CHECK(simplified.size() == 4U);
    hbn::scene::SpritePhysicsShapeInfo info;
    REQUIRE(hbn::scene::inspectSpritePhysicsShape(simplified, info, &error));
    CHECK(info.convex);
    CHECK(info.triangleCount == 2U);

    CHECK_FALSE(hbn::scene::simplifySpritePhysicsShape(points, -1.0F, 256, simplified, &error));
    CHECK(error.find("non-negative") != std::string::npos);
    CHECK_FALSE(hbn::scene::simplifySpritePhysicsShape(points, 0.0F, 2, simplified, &error));
    CHECK(error.find("between 3") != std::string::npos);
}

TEST_CASE("sprite physics shape ignores duplicate contour points") {
    hbn::scene::SpritePhysicsShapeInfo info;
    std::string error;
    REQUIRE(hbn::scene::inspectSpritePhysicsShape(
        {{0.0F, 0.0F}, {1.0F, 0.0F}, {1.0F, 0.0F}, {1.0F, 1.0F}, {0.0F, 1.0F}}, info,
        &error));
    CHECK(info.pointCount == 5);
    CHECK(info.triangleCount == 2);
    CHECK(info.convexPartCount == 1);
    CHECK(info.convex);

    hbn::asset::SpriteView view;
    view.valid = true;
    view.rect = {0.0F, 0.0F, 16.0F, 16.0F};
    view.pivot = {0.5F, 0.5F};
    view.pixelsPerUnit = 8.0F;
    view.physicsShape = {{0.0F, 0.0F}, {1.0F, 0.0F}, {1.0F, 0.0F}, {1.0F, 1.0F},
                         {0.0F, 1.0F}};
    hbn::SpriteRenderer renderer;
    renderer.size = {2.0F, 2.0F};
    hbn::MeshCollision collision;
    REQUIRE_MESSAGE(hbn::scene::buildSpriteCollisionMesh(view, renderer, 3, collision, &error),
                    error);
    CHECK(collision.vertices.size() == 4);
    CHECK(collision.indices.size() == 6);
}

TEST_CASE("sprite collision mesh builds disconnected physics contours") {
    hbn::asset::SpriteView view;
    view.valid = true;
    view.rect = {0.0F, 0.0F, 16.0F, 16.0F};
    view.pivot = {0.5F, 0.5F};
    view.pixelsPerUnit = 8.0F;
    view.physicsShape = {{0.0F, 0.0F}, {1.0F, 0.0F}, {1.0F, 1.0F}, {0.0F, 1.0F}};
    view.physicsShapes = {
        {{0.05F, 0.05F}, {0.45F, 0.05F}, {0.45F, 0.45F}, {0.05F, 0.45F}},
        {{0.55F, 0.55F}, {0.95F, 0.55F}, {0.95F, 0.95F}, {0.55F, 0.95F}},
    };
    hbn::SpriteRenderer renderer;
    renderer.size = {2.0F, 2.0F};
    hbn::MeshCollision collision;
    std::string error;
    REQUIRE_MESSAGE(hbn::scene::buildSpriteCollisionMesh(view, renderer, 7, collision, &error),
                    error);
    CHECK(collision.revision == 7U);
    CHECK(collision.settings.doubleSided);
    CHECK(collision.vertices.size() == 8U);
    CHECK(collision.indices.size() == 12U);
    for (std::size_t index = 0; index < collision.indices.size(); index += 3U) {
        const std::uint32_t a = collision.indices[index];
        const std::uint32_t b = collision.indices[index + 1U];
        const std::uint32_t c = collision.indices[index + 2U];
        const bool firstPart = a < 4U && b < 4U && c < 4U;
        const bool secondPart = a >= 4U && b >= 4U && c >= 4U;
        CHECK((firstPart || secondPart));
    }

    view.physicsShapes[1].resize(2U);
    CHECK_FALSE(hbn::scene::buildSpriteCollisionMesh(view, renderer, 8, collision, &error));
    CHECK(error.find("requires at least three points") != std::string::npos);
}

TEST_CASE("sprite alpha contour extracts the largest component") {
    constexpr std::uint32_t width = 8;
    constexpr std::uint32_t height = 8;
    std::vector<std::uint8_t> rgba(static_cast<std::size_t>(width) * height * 4U, 0);
    const auto fill = [&](const int x0, const int y0, const int x1, const int y1) {
        for (int y = y0; y < y1; ++y) {
            for (int x = x0; x < x1; ++x) {
                rgba[(static_cast<std::size_t>(y) * width + x) * 4U + 3U] = 255;
            }
        }
    };
    fill(2, 2, 6, 6);
    std::vector<hbn::Vec2> points;
    hbn::scene::SpriteAlphaContourInfo info;
    std::string error;
    REQUIRE(hbn::scene::extractSpriteAlphaContour(
        rgba, width, height, {0.0F, 0.0F, 8.0F, 8.0F}, {}, points, &info, &error));
    CHECK(info.pixelCount == 16);
    CHECK(info.componentCount == 1);
    CHECK(points.size() == 4);
    for (const hbn::Vec2& point : points) {
        CHECK(point.x >= 0.25F);
        CHECK(point.x <= 0.75F);
        CHECK(point.y >= 0.25F);
        CHECK(point.y <= 0.75F);
    }

    fill(0, 0, 1, 1);
    REQUIRE(hbn::scene::extractSpriteAlphaContour(
        rgba, width, height, {0.0F, 0.0F, 8.0F, 8.0F}, {}, points, &info, &error));
    CHECK(info.componentCount == 2);
    CHECK(info.ignoredAdditionalComponents);
    CHECK(info.pixelCount == 16);

    hbn::scene::SpriteAlphaContourOptions options;
    options.componentIndex = 1;
    REQUIRE(hbn::scene::extractSpriteAlphaContour(rgba, width, height,
                                                 {0.0F, 0.0F, 8.0F, 8.0F}, options, points,
                                                 &info, &error));
    CHECK(info.selectedComponent == 1);
    CHECK(info.pixelCount == 1);
    CHECK(points.size() == 4);
    for (const hbn::Vec2& point : points) {
        CHECK(point.x >= 0.0F);
        CHECK(point.x <= 0.125F);
        CHECK(point.y >= 0.0F);
        CHECK(point.y <= 0.125F);
    }
    options.componentIndex = 2;
    CHECK_FALSE(hbn::scene::extractSpriteAlphaContour(
        rgba, width, height, {0.0F, 0.0F, 8.0F, 8.0F}, options, points, &info, &error));
    CHECK(error.find("out of range") != std::string::npos);

    std::fill(rgba.begin(), rgba.end(), 0);
    fill(1, 1, 7, 2);
    fill(1, 1, 2, 7);
    REQUIRE(hbn::scene::extractSpriteAlphaContour(
        rgba, width, height, {0.0F, 0.0F, 8.0F, 8.0F}, {}, points, &info, &error));
    CHECK(points.size() == 6);
    hbn::scene::SpritePhysicsShapeInfo shape;
    REQUIRE(hbn::scene::inspectSpritePhysicsShape(points, shape, &error));
    CHECK_FALSE(shape.convex);

    CHECK_FALSE(hbn::scene::extractSpriteAlphaContour(
        rgba, width, height, {0.0F, 0.0F, 1.0F, 1.0F}, {}, points, &info, &error));
    CHECK(error.find("alpha") != std::string::npos);
}

TEST_CASE("sprite alpha contour handles holes and single pixels") {
    constexpr std::uint32_t width = 10;
    constexpr std::uint32_t height = 10;
    std::vector<std::uint8_t> rgba(static_cast<std::size_t>(width) * height * 4U, 0);
    for (std::size_t index = 3U; index < rgba.size(); index += 4U) {
        rgba[index] = 255;
    }
    for (int y = 3; y < 7; ++y) {
        for (int x = 3; x < 7; ++x) {
            rgba[(static_cast<std::size_t>(y) * width + x) * 4U + 3U] = 0;
        }
    }
    std::vector<hbn::Vec2> points;
    hbn::scene::SpriteAlphaContourInfo info;
    std::string error;
    REQUIRE(hbn::scene::extractSpriteAlphaContour(
        rgba, width, height, {0.0F, 0.0F, 10.0F, 10.0F}, {}, points, &info, &error));
    CHECK(info.pixelCount == 84U);
    CHECK(points.size() == 4U);
    for (const hbn::Vec2& point : points) {
        CHECK((point.x == 0.0F || point.x == 1.0F));
        CHECK((point.y == 0.0F || point.y == 1.0F));
    }

    std::fill(rgba.begin(), rgba.end(), 0);
    rgba[(static_cast<std::size_t>(4) * width + 4) * 4U + 3U] = 255;
    REQUIRE(hbn::scene::extractSpriteAlphaContour(
        rgba, width, height, {0.0F, 0.0F, 8.0F, 8.0F}, {}, points, &info, &error));
    CHECK(info.pixelCount == 1U);
    CHECK(points.size() == 4U);
}

TEST_CASE("sprite alpha contour respects the point budget") {
    constexpr std::uint32_t width = 32;
    constexpr std::uint32_t height = 32;
    std::vector<std::uint8_t> rgba(static_cast<std::size_t>(width) * height * 4U, 0);
    for (std::uint32_t y = 0; y < height; ++y) {
        for (std::uint32_t x = 0; x <= y; ++x) {
            rgba[(static_cast<std::size_t>(y) * width + x) * 4U + 3U] = 255;
        }
    }
    std::vector<hbn::Vec2> points;
    hbn::scene::SpriteAlphaContourInfo info;
    std::string error;
    hbn::scene::SpriteAlphaContourOptions options;
    options.simplificationTolerance = 0.0F;
    options.maxPoints = 8;
    REQUIRE(hbn::scene::extractSpriteAlphaContour(rgba, width, height,
                                                 {0.0F, 0.0F, 32.0F, 32.0F}, options, points,
                                                 &info, &error));
    CHECK(points.size() <= 8U);
    CHECK(points.size() >= 3U);
    hbn::scene::SpritePhysicsShapeInfo shape;
    REQUIRE(hbn::scene::inspectSpritePhysicsShape(points, shape, &error));

    options.maxPoints = 2;
    CHECK_FALSE(hbn::scene::extractSpriteAlphaContour(rgba, width, height,
                                                      {0.0F, 0.0F, 32.0F, 32.0F}, options,
                                                      points, &info, &error));
    CHECK(error.find("requires more than") != std::string::npos);
}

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
            collider.oneWay = true;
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
        rigid.continuous = true;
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
        hbn::WheeledVehicle2D vehicle;
        hbn::WheeledVehicle2DWheel wheel;
        wheel.wheel = ground;
        wheel.anchorA = {1.0F, -0.5F};
        wheel.anchorB = {0.0F, 0.0F};
        wheel.drive = true;
        vehicle.motorSpeed = 2.0F;
        vehicle.wheels.push_back(wheel);
        world.registry().emplace<hbn::WheeledVehicle2D>(world.lookup(body), vehicle);
    }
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
    CHECK(rigid.continuous);
    const hbn::Collider2D& collider = target.registry().get<hbn::Collider2D>(loadedBody);
    CHECK(collider.shape == hbn::Collider2DShape::Polygon);
    REQUIRE(collider.points.size() == 3U);
    CHECK(collider.points[1] == (hbn::Vec2{0.5F, -0.5F}));
    CHECK(collider.trigger);
    CHECK(collider.layer == 2U);
    CHECK(collider.mask == 3U);
    CHECK(target.registry().get<hbn::Collider2D>(target.lookup(ground)).oneWay);
    REQUIRE(target.registry().all_of<hbn::WheeledVehicle2D>(loadedBody));
    const hbn::WheeledVehicle2D& vehicle =
        target.registry().get<hbn::WheeledVehicle2D>(loadedBody);
    REQUIRE(vehicle.wheels.size() == 1U);
    CHECK(vehicle.motorSpeed == doctest::Approx(2.0F));
    CHECK(vehicle.wheels[0].wheel == ground);
    CHECK(vehicle.wheels[0].drive);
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
            collider.oneWay = true;
            source.registry().emplace<hbn::Collider2D>(entity, collider);
            hbn::WheeledVehicle2D vehicle;
            hbn::WheeledVehicle2DWheel wheel;
            wheel.wheel = root;
            wheel.anchorA = {1.0F, 0.0F};
            wheel.anchorB = {0.0F, 0.0F};
            vehicle.wheels.push_back(wheel);
            source.registry().emplace<hbn::WheeledVehicle2D>(entity, vehicle);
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
    CHECK(collider.oneWay);
    REQUIRE(target.registry().all_of<hbn::WheeledVehicle2D>(loadedChild));
    const hbn::WheeledVehicle2D& vehicle =
        target.registry().get<hbn::WheeledVehicle2D>(loadedChild);
    REQUIRE(vehicle.wheels.size() == 1U);
    CHECK(vehicle.wheels[0].wheel.valid());
    CHECK(vehicle.wheels[0].wheel != target.persistentId(loadedChild));
    const hbn::Joint2D& joint = target.registry().get<hbn::Joint2D>(loadedChild);
    CHECK(joint.connected.valid());
    CHECK(joint.connected != target.persistentId(loadedChild));
    CHECK(target.registry().all_of<hbn::Collider2D>(target.lookup(joint.connected)));
}
