#include <doctest/doctest.h>

#include <algorithm>
#include <cstddef>
#include <string>
#include <vector>

#include <hbn/destruction/destruction.hpp>
#include <hbn/scene/components.hpp>
#include <hbn/world/world.hpp>

namespace {

hbn::asset::AssetGuid validGuid(const std::uint8_t value) {
    hbn::asset::AssetGuid guid;
    guid.bytes[0] = value;
    return guid;
}

class SystemMockProvider final : public hbn::destruction::FractureProvider {
  public:
    bool fracture(const hbn::destruction::FractureRequest& request,
                  std::vector<hbn::destruction::FractureChunkDesc>& chunks,
                  std::string* error) override {
        lastRequest = request;
        ++calls;
        if (fail) {
            if (error != nullptr) {
                *error = "system mock failure";
            }
            return false;
        }
        chunks.resize(chunkCount);
        for (std::size_t index = 0; index < chunks.size(); ++index) {
            hbn::destruction::FractureChunkDesc& chunk = chunks[index];
            chunk.positions = {
                hbn::Vec3{0.0F, 0.0F, 0.0F},
                hbn::Vec3{1.0F, 0.0F, 0.0F},
                hbn::Vec3{0.0F, 1.0F, 0.0F},
                hbn::Vec3{0.0F, 0.0F, 1.0F},
            };
            chunk.normals.assign(4, hbn::Vec3{0.0F, 0.0F, 1.0F});
            chunk.indices = {0, 1, 2, 0, 2, 3};
            chunk.convexHull = chunk.positions;
            if (clearHull) {
                chunk.convexHull.clear();
            }
            chunk.mass = 1.0F + static_cast<float>(index);
            chunk.localTransform = hbn::Mat4::identity();
            chunk.localTransform.values[12] = static_cast<float>(index);
            chunk.meshAsset = meshAsset;
            chunk.material = material;
        }
        if (error != nullptr) {
            error->clear();
        }
        return true;
    }

    hbn::destruction::FractureRequest lastRequest;
    hbn::asset::AssetGuid meshAsset;
    hbn::asset::AssetGuid material;
    std::size_t chunkCount = 2;
    std::size_t calls = 0;
    bool fail = false;
    bool clearHull = false;
};

struct OwnerOptions {
    float health = 10.0F;
    float lifetime = 1.0F;
    std::uint32_t maxChunks = 32;
    bool addRenderer = true;
    bool addCollider = true;
};

hbn::PersistentId createOwner(hbn::World& world, const OwnerOptions& options = {}) {
    const hbn::asset::AssetGuid mesh = validGuid(2);
    return world.commands().create(
        hbn::PersistentId::invalid(), [&world, options, mesh](const entt::entity entity) {
            entt::registry& registry = world.registry();
            hbn::LocalTransform transform;
            transform.position = hbn::Vec3{10.0F, 0.0F, 0.0F};
            registry.emplace<hbn::LocalTransform>(entity, transform);

            hbn::Destructible destructible;
            destructible.fracture = validGuid(3);
            destructible.health = options.health;
            destructible.debrisLifetime = options.lifetime;
            destructible.maxChunks = options.maxChunks;
            registry.emplace<hbn::Destructible>(entity, destructible);

            if (options.addRenderer) {
                hbn::MeshRenderer renderer;
                renderer.mesh = mesh;
                renderer.materials.push_back(validGuid(4));
                registry.emplace<hbn::MeshRenderer>(entity, std::move(renderer));
            }
            if (options.addCollider) {
                hbn::Collider collider;
                collider.size = hbn::Vec3{1.0F, 2.0F, 3.0F};
                registry.emplace<hbn::Collider>(entity, collider);
            }
        });
}

std::vector<entt::entity> debrisEntities(const entt::registry& registry) {
    std::vector<entt::entity> entities;
    const auto view = registry.view<const hbn::destruction::DebrisTag>();
    entities.reserve(view.size());
    for (const entt::entity entity : view) {
        entities.push_back(entity);
    }
    return entities;
}

} // namespace

TEST_CASE("threshold") {
    hbn::World world;
    const hbn::PersistentId ownerId = createOwner(world);
    world.flushStructural();
    const entt::entity owner = world.lookup(ownerId);
    REQUIRE(world.registry().valid(owner));

    SystemMockProvider provider;
    provider.meshAsset = validGuid(5);
    provider.material = validGuid(6);
    hbn::destruction::DestructionSystem system(&provider);
    hbn::destruction::DamageEvent damage;
    damage.target = ownerId;
    damage.amount = 4.0F;
    damage.impulse = 2.0F;
    system.applyDamage(damage);

    REQUIRE(system.update(world, 0.016F));
    world.flushStructural();
    CHECK(provider.calls == 0);
    {
        const auto* state = world.registry().try_get<hbn::DestructibleState>(owner);
        REQUIRE(state != nullptr);
        CHECK(state->health == doctest::Approx(10.0F));
    }
    damage.impulse = 0.0F;
    system.applyDamage(damage);

    REQUIRE(system.update(world, 0.016F));
    world.flushStructural();
    CHECK(provider.calls == 0);
    CHECK(debrisEntities(world.registry()).empty());
    {
        const auto* state = world.registry().try_get<hbn::DestructibleState>(owner);
        REQUIRE(state != nullptr);
        CHECK(state->health == doctest::Approx(6.0F));
        CHECK_FALSE(state->destroyed);
    }

    damage.amount = 6.0F;
    damage.impulse = 10.0F;
    damage.point = hbn::Vec3{10.0F, 0.0F, 0.0F};
    damage.normal = hbn::Vec3{0.0F, 1.0F, 0.0F};
    system.applyDamage(damage);
    REQUIRE(system.update(world, 0.016F));
    world.flushStructural();
    CHECK(provider.calls == 1);
    CHECK(provider.lastRequest.seed == 0U);
    CHECK(provider.lastRequest.world.values[12] == doctest::Approx(10.0F));
    {
        const auto* state = world.registry().try_get<hbn::DestructibleState>(owner);
        REQUIRE(state != nullptr);
        CHECK(state->health == doctest::Approx(0.0F));
        CHECK(state->destroyed);
        CHECK(state->chunkCount == 2U);
    }
    CHECK_FALSE(world.registry().any_of<hbn::MeshRenderer>(owner));
    CHECK_FALSE(world.registry().any_of<hbn::Collider>(owner));

    auto debris = debrisEntities(world.registry());
    REQUIRE(debris.size() == 2);
    std::sort(debris.begin(), debris.end(),
              [&world](const entt::entity left, const entt::entity right) {
                  const auto* leftTransform = world.registry().try_get<hbn::LocalTransform>(left);
                  const auto* rightTransform = world.registry().try_get<hbn::LocalTransform>(right);
                  return leftTransform->position.x < rightTransform->position.x;
              });
    for (std::size_t index = 0; index < debris.size(); ++index) {
        const auto* tag = world.registry().try_get<hbn::destruction::DebrisTag>(debris[index]);
        REQUIRE(tag != nullptr);
        CHECK(tag->owner == ownerId);
        CHECK(tag->spawnedFrame == system.frame());
        CHECK(tag->lifetime == doctest::Approx(1.0F));
        const auto* data = world.registry().try_get<hbn::destruction::DebrisChunk>(debris[index]);
        REQUIRE(data != nullptr);
        CHECK(data->positions.size() == 4U);
        CHECK(data->indices.size() == 6U);
        CHECK(data->mass == doctest::Approx(1.0F + static_cast<float>(index)));
        const auto* transform = world.registry().try_get<hbn::LocalTransform>(debris[index]);
        REQUIRE(transform != nullptr);
        CHECK(transform->position.x == doctest::Approx(10.0F + static_cast<float>(index)));
        CHECK(world.registry().any_of<hbn::MeshRenderer>(debris[index]));
        const auto* body = world.registry().try_get<hbn::RigidBody>(debris[index]);
        REQUIRE(body != nullptr);
        CHECK(body->motionType == hbn::MotionType::Dynamic);
        CHECK(body->useGravity);
        CHECK(body->mass == doctest::Approx(1.0F + static_cast<float>(index)));
        const auto* compound = world.registry().try_get<hbn::CompoundCollider>(debris[index]);
        REQUIRE(compound != nullptr);
        REQUIRE(compound->parts.size() == 1U);
        CHECK(compound->parts[0].shape == hbn::CompoundPartShape::ConvexHull);
        CHECK(compound->parts[0].vertices.size() == 4U);
        const auto* impulse = world.registry().try_get<hbn::RigidBodyImpulse>(debris[index]);
        REQUIRE(impulse != nullptr);
        CHECK(impulse->atWorldPoint);
        CHECK_FALSE(impulse->applied);
        CHECK(impulse->value.y > 0.0F);
        if (index > 0) {
            CHECK(impulse->value.x > 0.0F);
        }
    }

    damage.amount = 100.0F;
    system.applyDamage(damage);
    REQUIRE(system.update(world, 0.016F));
    world.flushStructural();
    CHECK(provider.calls == 1);
    CHECK(debrisEntities(world.registry()).size() == 2);
}

TEST_CASE("damage events merge within one update") {
    hbn::World world;
    const hbn::PersistentId ownerId = createOwner(world);
    world.flushStructural();
    const entt::entity owner = world.lookup(ownerId);
    REQUIRE(world.registry().valid(owner));

    SystemMockProvider provider;
    hbn::destruction::DestructionSystem system(&provider);
    hbn::destruction::DamageEvent first;
    first.target = ownerId;
    first.amount = 4.0F;
    hbn::destruction::DamageEvent second = first;
    system.applyDamage(first);
    system.applyDamage(second);

    REQUIRE(system.update(world, 0.016F));
    world.flushStructural();
    CHECK(provider.calls == 0);
    const auto* state = world.registry().try_get<hbn::DestructibleState>(owner);
    REQUIRE(state != nullptr);
    CHECK(state->health == doctest::Approx(2.0F));
    CHECK(state->revision == 2U);
    CHECK(debrisEntities(world.registry()).empty());

    hbn::destruction::DamageEvent lethal = first;
    lethal.amount = 2.0F;
    system.applyDamage(lethal);
    REQUIRE(system.update(world, 0.016F));
    world.flushStructural();
    CHECK(provider.calls == 1);
    CHECK(debrisEntities(world.registry()).size() == 2);
}
TEST_CASE("degenerate hull falls back to a box collider") {
    hbn::World world;
    const hbn::PersistentId ownerId = createOwner(world);
    world.flushStructural();

    SystemMockProvider provider;
    provider.chunkCount = 1;
    provider.clearHull = true;
    hbn::destruction::DestructionSystem system(&provider);
    hbn::destruction::DamageEvent damage;
    damage.target = ownerId;
    damage.amount = 10.0F;
    system.applyDamage(damage);

    REQUIRE(system.update(world, 0.0F));
    world.flushStructural();
    const auto debris = debrisEntities(world.registry());
    REQUIRE(debris.size() == 1);
    CHECK_FALSE(world.registry().any_of<hbn::CompoundCollider>(debris[0]));
    const auto* collider = world.registry().try_get<hbn::Collider>(debris[0]);
    REQUIRE(collider != nullptr);
    CHECK(collider->shape == hbn::ColliderShape::Box);
    CHECK(collider->size.x > 0.0F);
    CHECK(collider->size.y > 0.0F);
    CHECK(collider->size.z > 0.0F);
    CHECK(world.registry().any_of<hbn::RigidBody>(debris[0]));
}
TEST_CASE("cover") {
    hbn::World world;
    const hbn::PersistentId ownerId = createOwner(world, OwnerOptions{10.0F, 0.2F});
    world.flushStructural();

    SystemMockProvider provider;
    hbn::destruction::DestructionSystemConfig config;
    config.globalChunkBudget = 1;
    config.maxChunksPerFrame = 8;
    hbn::destruction::DestructionSystem system(&provider, config);
    hbn::destruction::DamageEvent damage;
    damage.target = ownerId;
    damage.amount = 10.0F;
    system.applyDamage(damage);

    REQUIRE(system.update(world, 0.0F));
    world.flushStructural();
    CHECK(system.stats().spawnedDebris == 1);
    CHECK(system.stats().pendingChunks == 1);
    CHECK(debrisEntities(world.registry()).size() == 1);

    REQUIRE(system.update(world, 0.1F));
    world.flushStructural();
    CHECK(debrisEntities(world.registry()).size() == 1);
    CHECK(system.stats().spawnedDebris == 0);
    CHECK(system.stats().pendingChunks == 1);

    REQUIRE(system.update(world, 0.2F));
    world.flushStructural();
    CHECK(debrisEntities(world.registry()).size() == 1);
    CHECK(system.stats().spawnedDebris == 1);
    CHECK(system.stats().pendingChunks == 0);

    REQUIRE(system.update(world, 0.2F));
    world.flushStructural();
    CHECK(debrisEntities(world.registry()).empty());
}

TEST_CASE("max chunks truncates provider output") {
    hbn::World world;
    const hbn::PersistentId ownerId = createOwner(world, OwnerOptions{1.0F, 5.0F, 1U});
    world.flushStructural();

    SystemMockProvider provider;
    provider.chunkCount = 3;
    hbn::destruction::DestructionSystem system(&provider);
    hbn::destruction::DamageEvent damage;
    damage.target = ownerId;
    damage.amount = 1.0F;
    system.applyDamage(damage);

    REQUIRE(system.update(world, 0.0F));
    world.flushStructural();
    CHECK(system.stats().skippedChunks == 2U);
    CHECK(debrisEntities(world.registry()).size() == 1);
    const entt::entity owner = world.lookup(ownerId);
    const auto* state = world.registry().try_get<hbn::DestructibleState>(owner);
    REQUIRE(state != nullptr);
    CHECK(state->chunkCount == 1U);
}
TEST_CASE("provider failure keeps the intact entity hidden") {
    hbn::World world;
    const hbn::PersistentId ownerId = createOwner(world);
    world.flushStructural();
    const entt::entity owner = world.lookup(ownerId);
    REQUIRE(world.registry().valid(owner));

    SystemMockProvider provider;
    provider.fail = true;
    hbn::destruction::DestructionSystem system(&provider);
    hbn::destruction::DamageEvent damage;
    damage.target = ownerId;
    damage.amount = 10.0F;
    system.applyDamage(damage);

    std::string error;
    REQUIRE(system.update(world, 0.016F, &error));
    world.flushStructural();
    CHECK(error == "system mock failure");
    CHECK(system.stats().failedFractures == 1U);
    CHECK(system.stats().lastError == "system mock failure");
    CHECK(debrisEntities(world.registry()).empty());
    CHECK_FALSE(world.registry().any_of<hbn::MeshRenderer>(owner));
    CHECK_FALSE(world.registry().any_of<hbn::Collider>(owner));
    const auto* state = world.registry().try_get<hbn::DestructibleState>(owner);
    REQUIRE(state != nullptr);
    CHECK(state->destroyed);
    CHECK(state->chunkCount == 0U);
}

TEST_CASE("system registers at update priority 30") {
    hbn::World world;
    SystemMockProvider provider;
    hbn::destruction::DestructionSystem system(&provider);
    const std::uint64_t id = hbn::destruction::registerDestructionSystem(world, system);
    CHECK(id != 0U);
    CHECK(world.scheduler().size(hbn::FramePhase::Update) == 1U);
    const auto systems = world.scheduler().systems(hbn::FramePhase::Update);
    REQUIRE(systems.size() == 1U);
    CHECK(systems[0].name == "hbn.destruction");
    CHECK(systems[0].priority == 30);
}

TEST_CASE("character death activates Ragdoll, removes control, and detaches parts") {
    hbn::World world;
    const hbn::PersistentId ownerId =
        world.commands().create({}, [&world](const entt::entity entity) {
            hbn::LocalTransform transform;
            transform.position = hbn::Vec3{10.0F, 0.0F, 0.0F};
            world.registry().emplace<hbn::LocalTransform>(entity, transform);
            world.registry().emplace<hbn::MeshRenderer>(entity, hbn::MeshRenderer{});
            world.registry().emplace<hbn::AnimationPlayer>(entity, hbn::AnimationPlayer{});
            world.registry().emplace<hbn::CharacterController>(entity,
                                                               hbn::CharacterController{});
        });
    world.flushStructural();

    const hbn::PersistentId boneAId =
        world.commands().create(ownerId, [&world](const entt::entity entity) {
            hbn::LocalTransform transform;
            transform.position = hbn::Vec3{0.0F, 1.0F, 0.0F};
            world.registry().emplace<hbn::LocalTransform>(entity, transform);
        });
    const hbn::PersistentId boneBId =
        world.commands().create(boneAId, [&world](const entt::entity entity) {
            hbn::LocalTransform transform;
            transform.position = hbn::Vec3{0.0F, 1.0F, 0.0F};
            world.registry().emplace<hbn::LocalTransform>(entity, transform);
        });
    world.flushStructural();

    const auto createPart = [&world](const hbn::PersistentId parent, const hbn::Vec3 position,
                                     const bool skinned) {
        return world.commands().create(
            parent, [&world, parent, position, skinned](const entt::entity entity) {
                hbn::LocalTransform transform;
                transform.position = position;
                world.registry().emplace<hbn::LocalTransform>(entity, transform);
                if (skinned) {
                    hbn::SkinBinding skin;
                    skin.joints = {parent};
                    world.registry().emplace<hbn::SkinBinding>(entity, std::move(skin));
                }
            });
    };

    const hbn::PersistentId partA = createPart(boneAId, {0.0F, 0.5F, 0.0F}, false);
    const hbn::PersistentId partB = createPart(boneBId, {0.0F, 0.5F, 0.0F}, false);
    const hbn::PersistentId partC = createPart(ownerId, {-1.0F, 0.0F, 0.0F}, false);
    const hbn::PersistentId partD = createPart(boneAId, {1.0F, 0.0F, 0.0F}, false);
    const hbn::PersistentId skinnedPart = createPart(boneAId, {0.0F, 0.0F, 1.0F}, true);
    const hbn::PersistentId outsiderParent =
        world.commands().create({}, [](const entt::entity) {});
    const hbn::PersistentId outsider = createPart(outsiderParent, {0.0F, 0.0F, 0.0F}, false);
    world.flushStructural();

    entt::registry& registry = world.registry();
    const entt::entity owner = world.lookup(ownerId);
    const entt::entity boneA = world.lookup(boneAId);
    const entt::entity boneB = world.lookup(boneBId);
    const entt::entity outsiderParentEntity = world.lookup(outsiderParent);
    for (const auto [parent, part] :
         {std::pair{boneA, world.lookup(partA)}, std::pair{boneB, world.lookup(partB)},
          std::pair{owner, world.lookup(partC)}, std::pair{boneA, world.lookup(partD)},
          std::pair{boneA, world.lookup(skinnedPart)},
          std::pair{outsiderParentEntity, world.lookup(outsider)}}) {
        if (parent != entt::null && part != entt::null) {
            registry.get_or_emplace<hbn::Children>(parent).value.push_back(part);
        }
    }

    hbn::Ragdoll ragdoll;
    ragdoll.active = false;
    ragdoll.bones.push_back(hbn::RagdollBone{boneAId, {}, {0.0F, 0.0F, 0.0F}, 0.1F, 0.2F, 5.0F});
    ragdoll.bones.push_back(
        hbn::RagdollBone{boneBId, boneAId, {0.0F, 0.0F, 0.0F}, 0.1F, 0.2F, 5.0F});
    registry.emplace<hbn::Ragdoll>(owner, ragdoll);

    hbn::SkinBinding bodySkin;
    bodySkin.joints = {boneAId, boneBId};
    registry.emplace<hbn::SkinBinding>(owner, std::move(bodySkin));

    hbn::Destructible destructible;
    destructible.kind = hbn::DestructionKind::Character;
    destructible.health = 5.0F;
    destructible.impactThreshold = 0.0F;
    destructible.detachableParts = {partA, partB, partC, partD, skinnedPart, outsider};
    registry.emplace<hbn::Destructible>(owner, destructible);

    SystemMockProvider provider;
    hbn::destruction::DestructionSystem system(&provider);
    hbn::destruction::DamageEvent damage;
    damage.target = ownerId;
    damage.amount = 5.0F;
    damage.point = hbn::Vec3{10.0F, 1.0F, 0.0F};
    damage.normal = hbn::Vec3{1.0F, 0.0F, 0.0F};
    damage.impulse = 4.0F;
    system.applyDamage(damage);

    REQUIRE(system.update(world, 0.016F));
    world.flushStructural();

    CHECK(provider.calls == 0U);
    CHECK(system.stats().activatedRagdolls == 1U);
    CHECK(system.stats().detachedParts == 4U);
    CHECK(system.stats().skippedParts == 2U);
    const auto* state = registry.try_get<hbn::DestructibleState>(owner);
    REQUIRE(state != nullptr);
    CHECK(state->destroyed);
    CHECK(state->chunkCount == 0U);
    CHECK_FALSE(registry.any_of<hbn::AnimationPlayer>(owner));
    CHECK_FALSE(registry.any_of<hbn::CharacterController>(owner));
    CHECK(registry.any_of<hbn::SkinBinding>(owner));
    CHECK(registry.any_of<hbn::MeshRenderer>(owner));
    const auto* activated = registry.try_get<hbn::Ragdoll>(owner);
    REQUIRE(activated != nullptr);
    CHECK(activated->active);

    const entt::entity detached = world.lookup(partA);
    REQUIRE(registry.valid(detached));
    CHECK_FALSE(registry.any_of<hbn::Parent>(detached));
    const auto* transform = registry.try_get<hbn::LocalTransform>(detached);
    REQUIRE(transform != nullptr);
    CHECK(transform->position.x == doctest::Approx(10.0F));
    CHECK(transform->position.y == doctest::Approx(1.5F));
    const auto* body = registry.try_get<hbn::RigidBody>(detached);
    REQUIRE(body != nullptr);
    CHECK(body->motionType == hbn::MotionType::Dynamic);
    const auto* collider = registry.try_get<hbn::Collider>(detached);
    REQUIRE(collider != nullptr);
    CHECK(collider->shape == hbn::ColliderShape::Box);
    const auto* impulse = registry.try_get<hbn::RigidBodyImpulse>(detached);
    REQUIRE(impulse != nullptr);
    CHECK(impulse->atWorldPoint);
    CHECK(impulse->value.x > 0.0F);
    if (hbn::Children* children = registry.try_get<hbn::Children>(boneA)) {
        CHECK(std::find(children->value.begin(), children->value.end(), detached) ==
              children->value.end());
    }
    CHECK(registry.any_of<hbn::Parent>(world.lookup(skinnedPart)));
    CHECK(registry.any_of<hbn::Parent>(world.lookup(outsider)));
    CHECK_FALSE(registry.any_of<hbn::RigidBody>(world.lookup(skinnedPart)));
}

TEST_CASE("character without a Ragdoll fails without removing control") {
    hbn::World world;
    const hbn::PersistentId ownerId =
        world.commands().create({}, [&world](const entt::entity entity) {
            world.registry().emplace<hbn::LocalTransform>(entity, hbn::LocalTransform{});
            world.registry().emplace<hbn::AnimationPlayer>(entity, hbn::AnimationPlayer{});
            world.registry().emplace<hbn::CharacterController>(entity,
                                                               hbn::CharacterController{});
            hbn::Destructible destructible;
            destructible.kind = hbn::DestructionKind::Character;
            destructible.health = 1.0F;
            world.registry().emplace<hbn::Destructible>(entity, destructible);
        });
    world.flushStructural();

    const entt::entity owner = world.lookup(ownerId);
    hbn::destruction::DestructionSystem system(nullptr);
    hbn::destruction::DamageEvent damage;
    damage.target = ownerId;
    damage.amount = 1.0F;
    system.applyDamage(damage);
    std::string error;
    REQUIRE(system.update(world, 0.016F, &error));
    world.flushStructural();

    CHECK(system.stats().failedCharacters == 1U);
    CHECK(error.find("Ragdoll") != std::string::npos);
    CHECK(world.registry().any_of<hbn::AnimationPlayer>(owner));
    CHECK(world.registry().any_of<hbn::CharacterController>(owner));
    const auto* state = world.registry().try_get<hbn::DestructibleState>(owner);
    REQUIRE(state != nullptr);
    CHECK_FALSE(state->destroyed);
}
