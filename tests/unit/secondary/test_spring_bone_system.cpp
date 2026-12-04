#include <doctest/doctest.h>

#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

#include <hbn/core/ids.hpp>
#include <hbn/scene/components.hpp>
#include <hbn/secondary/spring_bone_system.hpp>
#include <hbn/world/world.hpp>

namespace {

struct ChainWorld {
    hbn::World world;
    hbn::PersistentId owner{};
    hbn::PersistentId root{};
    hbn::PersistentId tip{};

    ChainWorld() {
        owner = world.commands().create({}, [this](const entt::entity entity) {
            world.registry().emplace<hbn::LocalTransform>(entity, hbn::LocalTransform{});
        });
        root = world.commands().create(owner, [this](const entt::entity entity) {
            world.registry().emplace<hbn::LocalTransform>(entity,
                                                          hbn::LocalTransform{{0.0F, 1.0F, 0.0F}});
        });
        tip = world.commands().create(root, [this](const entt::entity entity) {
            world.registry().emplace<hbn::LocalTransform>(entity,
                                                          hbn::LocalTransform{{0.0F, 1.0F, 0.0F}});
        });
        world.endFrame();
    }

    void addBone(const hbn::SpringBone& bone) {
        world.commands().withComponent(owner, [this, bone](const entt::entity entity) {
            world.registry().emplace_or_replace<hbn::SpringBone>(entity, bone);
        });
        world.endFrame();
    }

    void removeBone() {
        world.commands().removeComponent<hbn::SpringBone>(world.lookup(owner));
        world.endFrame();
    }
};

hbn::SpringBone makeBone(const hbn::PersistentId root, const hbn::PersistentId tip,
                         const std::uint8_t stride = 1) {
    hbn::SpringBone bone;
    bone.joints = {root, tip};
    bone.updateStride = stride;
    hbn::SpringBoneJointSettings settings;
    settings.gravityPower = 0.0F;
    settings.stiffness = 1.0F;
    bone.settings = {settings};
    return bone;
}

} // namespace

TEST_CASE("springbone system registers at update priority 20") {
    ChainWorld fixture;
    hbn::secondary::SpringBoneSystem system;
    const std::uint64_t id = hbn::secondary::registerSpringBoneSystem(fixture.world, system);

    const auto systems = fixture.world.scheduler().systems(hbn::FramePhase::Update);
    bool found = false;
    for (const hbn::SystemInfo& info : systems) {
        if (info.id == id) {
            found = true;
            CHECK(info.name == "hbn.secondary.springbone");
            CHECK(info.priority == 20);
            CHECK(info.phase == hbn::FramePhase::Update);
        }
    }
    CHECK(found);

    fixture.addBone(makeBone(fixture.root, fixture.tip));
    fixture.world.runPhase(hbn::FramePhase::Update, 1.0F / 60.0F);
    CHECK(system.stats().solved == 1);
    CHECK(fixture.world.scheduler().remove(id));
}

TEST_CASE("springbone system updates a valid chain") {
    ChainWorld fixture;
    fixture.addBone(makeBone(fixture.root, fixture.tip));
    hbn::secondary::SpringBoneSystem system;
    std::string error;

    REQUIRE_MESSAGE(system.update(fixture.world, 1.0F / 60.0F, &error), error);
    CHECK(system.stats().chains == 1);
    CHECK(system.stats().joints == 2);
    CHECK(system.stats().solved == 1);
    CHECK(system.stats().invalid == 0);
    CHECK(system.lastError().empty());
}

TEST_CASE("springbone system accumulates updateStride time") {
    ChainWorld fixture;
    fixture.addBone(makeBone(fixture.root, fixture.tip, 3));
    hbn::secondary::SpringBoneSystem system;

    std::size_t solved = 0;
    std::size_t skipped = 0;
    for (int frame = 0; frame < 6; ++frame) {
        REQUIRE(system.update(fixture.world, 1.0F / 60.0F));
        solved += system.stats().solved;
        skipped += system.stats().skippedStride;
    }
    CHECK(solved == 2);
    CHECK(skipped == 4);

    solved = 0;
    skipped = 0;
    for (int frame = 0; frame < 6; ++frame) {
        REQUIRE(system.update(fixture.world, 1.0F / 60.0F));
        solved += system.stats().solved;
        skipped += system.stats().skippedStride;
    }
    CHECK(solved == 2);
    CHECK(skipped == 4);
}

TEST_CASE("springbone system reports an empty chain") {
    ChainWorld fixture;
    hbn::SpringBone bone;
    bone.settings = makeBone(fixture.root, fixture.tip).settings;
    fixture.addBone(bone);
    hbn::secondary::SpringBoneSystem system;

    CHECK(system.update(fixture.world, 1.0F / 60.0F));
    CHECK(system.stats().invalid == 1);
    CHECK(system.lastError().find("empty") != std::string::npos);

    CHECK(system.update(fixture.world, 1.0F / 60.0F));
    CHECK(system.stats().invalid == 1);
}

TEST_CASE("springbone system rejects missing and duplicate joints") {
    ChainWorld fixture;
    hbn::SpringBone missing;
    missing.joints = {hbn::PersistentId(999999)};
    fixture.addBone(missing);
    hbn::secondary::SpringBoneSystem system;

    CHECK(system.update(fixture.world, 1.0F / 60.0F));
    CHECK(system.stats().invalid == 1);
    CHECK(system.lastError().find("missing") != std::string::npos);

    fixture.addBone(makeBone(fixture.root, fixture.root));
    CHECK(fixture.world.registry().view<hbn::SpringBone>().size() == 1);
    CHECK(system.update(fixture.world, 1.0F / 60.0F));
    CHECK(system.stats().invalid == 1);
    CHECK(system.lastError().find("cycle") != std::string::npos);
}

TEST_CASE("springbone system maps collider entities") {
    ChainWorld fixture;
    const hbn::PersistentId collider =
        fixture.world.commands().create(fixture.owner, [&fixture](const entt::entity entity) {
            fixture.world.registry().emplace<hbn::LocalTransform>(entity, hbn::LocalTransform{});
        });
    fixture.world.endFrame();
    fixture.world.registry().get<hbn::LocalTransform>(fixture.world.lookup(fixture.tip)).position =
        hbn::Vec3{0.0F, -1.0F, 0.0F};

    hbn::SpringBone bone = makeBone(fixture.root, fixture.tip);
    bone.colliders.push_back(hbn::SpringBoneCollider{collider, {}, 0.5F, 0.0F});
    fixture.addBone(bone);

    hbn::secondary::SpringBoneSystem system;
    REQUIRE(system.update(fixture.world, 1.0F / 60.0F));
    REQUIRE(system.update(fixture.world, 1.0F / 60.0F));
    CHECK(system.stats().colliders == 1);

    const hbn::LocalTransform& rootLocal =
        fixture.world.registry().get<hbn::LocalTransform>(fixture.world.lookup(fixture.root));
    const hbn::LocalTransform& tipLocal =
        fixture.world.registry().get<hbn::LocalTransform>(fixture.world.lookup(fixture.tip));
    const hbn::Vec3 tipWorld{rootLocal.position.x + tipLocal.position.x,
                             rootLocal.position.y + tipLocal.position.y,
                             rootLocal.position.z + tipLocal.position.z};
    const float distance =
        std::sqrt(tipWorld.x * tipWorld.x + tipWorld.y * tipWorld.y + tipWorld.z * tipWorld.z);
    CHECK(distance >= 0.5F - 0.01F);
}

TEST_CASE("springbone system handles the 100x4x8 authoring scale") {
    hbn::World world;
    hbn::secondary::SpringBoneSystem system;
    std::vector<hbn::PersistentId> chainOwners;
    chainOwners.reserve(400);

    for (int character = 0; character < 100; ++character) {
        const hbn::PersistentId characterId =
            world.commands().create({}, [&world](const entt::entity entity) {
                world.registry().emplace<hbn::LocalTransform>(entity, hbn::LocalTransform{});
            });
        for (int chain = 0; chain < 4; ++chain) {
            const hbn::PersistentId chainOwner =
                world.commands().create(characterId, [&world](const entt::entity entity) {
                    world.registry().emplace<hbn::LocalTransform>(entity, hbn::LocalTransform{});
                });
            hbn::PersistentId parent = chainOwner;
            std::vector<hbn::PersistentId> joints;
            joints.reserve(8);
            for (int joint = 0; joint < 8; ++joint) {
                const hbn::PersistentId id =
                    world.commands().create(parent, [&world](const entt::entity entity) {
                        world.registry().emplace<hbn::LocalTransform>(
                            entity, hbn::LocalTransform{{0.0F, 0.25F, 0.0F}});
                    });
                joints.push_back(id);
                parent = id;
            }
            world.commands().withComponent(
                chainOwner, [&world, joints = std::move(joints)](const entt::entity entity) {
                    hbn::SpringBone bone;
                    bone.joints = joints;
                    hbn::SpringBoneJointSettings settings;
                    settings.gravityPower = 0.0F;
                    settings.stiffness = 1.0F;
                    bone.settings = {settings};
                    world.registry().emplace<hbn::SpringBone>(entity, std::move(bone));
                });
            chainOwners.push_back(chainOwner);
        }
    }
    world.endFrame();

    REQUIRE(system.update(world, 1.0F / 60.0F));
    CHECK(system.stats().chains == 400);
    CHECK(system.stats().joints == 3200);
    CHECK(system.stats().solved == 400);
    CHECK(system.stats().invalid == 0);
}

TEST_CASE("springbone system clears removed chains") {
    ChainWorld fixture;
    fixture.addBone(makeBone(fixture.root, fixture.tip));
    hbn::secondary::SpringBoneSystem system;

    REQUIRE(system.update(fixture.world, 1.0F / 60.0F));
    CHECK(system.stats().chains == 1);
    fixture.removeBone();
    REQUIRE(system.update(fixture.world, 1.0F / 60.0F));
    CHECK(system.stats().chains == 0);
    CHECK(system.stats().solved == 0);
}
