#include <hbn/scene/prefab.hpp>

#include <hbn/world/persistent_id_index.hpp>
#include <hbn/world/world.hpp>

#include <algorithm>
#include <cstdint>
#include <span>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#if defined(HBN_HAS_PARCEL)
#include <parcel/scene/component_codec.hpp>
#include <parcel/scene/scene_data.hpp>
#endif

namespace hbn::scene {

struct Prefab::Impl {
    std::unique_ptr<World> staging;
    PersistentId root{};
    asset::AssetGuid guid{};
    std::size_t entities = 0;
};

namespace {

bool fail(std::string* error, std::string message) {
    if (error != nullptr) {
        *error = std::move(message);
    }
    return false;
}

#if defined(HBN_HAS_PARCEL)

bool buildSubset(const parcel::scene::SceneData& source, PersistentId root,
                 parcel::scene::SceneData& subset, std::string* error) {
    if (!root.valid()) {
        return fail(error, "prefab root id is invalid");
    }
    if (source.FindEntity(parcel::scene::SceneEntityId{root.value}) == nullptr) {
        return fail(error, "prefab root is not present in the scene");
    }

    std::unordered_map<std::uint64_t, std::uint64_t> parents;
    parents.reserve(source.entities.size());
    for (const parcel::scene::SceneEntityRecord& record : source.entities) {
        parents.emplace(record.id.value, record.parent.value);
    }

    std::unordered_set<std::uint64_t> included{root.value};
    bool changed = true;
    while (changed) {
        changed = false;
        for (const parcel::scene::SceneEntityRecord& record : source.entities) {
            if (included.contains(record.id.value)) {
                continue;
            }
            const auto parent = parents.find(record.id.value);
            if (parent != parents.end() && included.contains(parent->second)) {
                included.insert(record.id.value);
                changed = true;
            }
        }
    }

    subset.pipeline_settings = source.pipeline_settings;
    subset.frame_settings = source.frame_settings;
    subset.post_process_profile = source.post_process_profile;
    subset.shadow_settings = source.shadow_settings;
    subset.volumetric_fog_profile = source.volumetric_fog_profile;
    subset.entities.reserve(included.size());
    for (const parcel::scene::SceneEntityRecord& record : source.entities) {
        if (!included.contains(record.id.value)) {
            continue;
        }
        parcel::scene::SceneEntityRecord copy = record;
        if (record.id.value == root.value) {
            copy.parent = parcel::scene::SceneEntityId{0};
        }
        subset.entities.push_back(std::move(copy));
    }

    for (const parcel::scene::ComponentChunk& chunk : source.components) {
        if (chunk.owners.size() != chunk.payloads.size()) {
            return fail(error, "prefab component chunk is malformed");
        }
        if (chunk.type == parcel::scene::kTransformComponentType) {
            for (std::size_t index = 0; index < chunk.owners.size(); ++index) {
                const std::uint64_t owner = chunk.owners[index].value;
                if (!included.contains(owner)) {
                    continue;
                }
                auto decoded =
                    parcel::scene::ComponentCodec<parcel::scene::TransformComponent>::Decode(
                        std::span<const std::byte>(chunk.payloads[index]));
                if (!decoded) {
                    return fail(error, decoded.GetError().ToString());
                }
                parcel::scene::SceneEntityRecord* record =
                    subset.FindEntity(parcel::scene::SceneEntityId{owner});
                if (record == nullptr) {
                    return fail(error, "prefab transform owner is missing");
                }
                record->transform.position = decoded.Value().position;
                record->transform.rotation = decoded.Value().rotation;
                record->transform.scale = decoded.Value().scale;
            }
            continue;
        }

        parcel::scene::ComponentChunk filtered;
        filtered.type = chunk.type;
        filtered.schema_version = chunk.schema_version;
        for (std::size_t index = 0; index < chunk.owners.size(); ++index) {
            if (!included.contains(chunk.owners[index].value)) {
                continue;
            }
            filtered.owners.push_back(chunk.owners[index]);
            filtered.payloads.push_back(chunk.payloads[index]);
        }
        if (!filtered.owners.empty()) {
            subset.components.push_back(std::move(filtered));
        }
    }
    return true;
}

#endif

template <typename T>
void copyComponent(const entt::registry& source, entt::registry& target, entt::entity sourceEntity,
                   entt::entity targetEntity, PrefabInstanceStats& stats) {
    if (const T* component = source.try_get<T>(sourceEntity)) {
        target.emplace<T>(targetEntity, *component);
        ++stats.components;
    }
}

struct SourceEntry {
    entt::entity entity = entt::null;
    PersistentId id{};
};

} // namespace

Prefab::Prefab() = default;
Prefab::~Prefab() = default;
Prefab::Prefab(Prefab&&) noexcept = default;
Prefab& Prefab::operator=(Prefab&&) noexcept = default;

bool Prefab::create(const SceneData& scene, PersistentId root, asset::AssetGuid guid, Prefab& out,
                    std::string* error) {
#if !defined(HBN_HAS_PARCEL)
    (void)scene;
    (void)root;
    (void)guid;
    (void)out;
    return fail(error, "Parcel scene runtime is unavailable");
#else
    if (scene.nativeScene() == nullptr) {
        return fail(error, "scene document is unavailable");
    }

    const auto* source = static_cast<const parcel::scene::SceneData*>(scene.nativeScene());
    parcel::scene::SceneData subset;
    if (!buildSubset(*source, root, subset, error)) {
        return false;
    }

    auto staging = std::make_unique<World>();
    SceneData subsetDocument;
    *static_cast<parcel::scene::SceneData*>(subsetDocument.nativeScene()) = std::move(subset);
    SceneLoader loader;
    if (!loader.instantiate(subsetDocument, *staging, error)) {
        return false;
    }

    auto impl = std::make_unique<Impl>();
    impl->entities = staging->registry().view<PersistentId>().size();
    impl->root = root;
    impl->guid = guid;
    impl->staging = std::move(staging);
    out.impl_ = std::move(impl);
    return true;
#endif
}

bool Prefab::instantiate(World& target, PersistentId parent, const LocalTransform& rootTransform,
                         std::string* error, PrefabInstanceStats* stats) const {
    if (stats != nullptr) {
        *stats = {};
    }
    if (impl_ == nullptr || impl_->staging == nullptr || !impl_->root.valid()) {
        return fail(error, "prefab is not initialized");
    }

    const World& source = *impl_->staging;
    if (parent.valid() && target.lookup(parent) == entt::null) {
        return fail(error, "prefab parent does not exist in the target world");
    }

    std::vector<SourceEntry> entries;
    for (const auto [entity, id] : source.registry().view<const PersistentId>().each()) {
        if (id.valid()) {
            entries.push_back(SourceEntry{entity, id});
        }
    }
    std::sort(entries.begin(), entries.end(),
              [](const SourceEntry& lhs, const SourceEntry& rhs) { return lhs.id < rhs.id; });
    if (entries.empty()) {
        return fail(error, "prefab has no entities");
    }

    std::unordered_set<std::uint64_t> sourceIds;
    sourceIds.reserve(entries.size());
    bool hasRoot = false;
    for (const SourceEntry& entry : entries) {
        sourceIds.insert(entry.id.value);
        hasRoot = hasRoot || entry.id == impl_->root;
    }
    if (!hasRoot) {
        return fail(error, "prefab root is missing from its staging world");
    }

    for (const auto [entity, skin] : source.registry().view<const SkinBinding>().each()) {
        (void)entity;
        for (const PersistentId joint : skin.joints) {
            if (joint.valid() && !sourceIds.contains(joint.value)) {
                return fail(error, "prefab skin references a joint outside the prefab");
            }
        }
    }

    entt::registry& destination = target.registry();
    PersistentIdIndex& index = destination.ctx().get<PersistentIdIndex>();
    std::unordered_map<std::uint64_t, entt::entity> mapping;
    mapping.reserve(entries.size());
    std::vector<entt::entity> created;
    created.reserve(entries.size());

    for (const SourceEntry& entry : entries) {
        const PersistentId targetId = target.allocateId();
        const entt::entity entity = destination.create();
        destination.emplace<PersistentId>(entity, targetId);
        if (!index.bind(targetId, entity)) {
            destination.destroy(entity);
            for (const entt::entity createdEntity : created) {
                index.unbind(destination.get<PersistentId>(createdEntity));
                destination.destroy(createdEntity);
            }
            return fail(error, "failed to allocate a prefab entity id");
        }
        mapping.emplace(entry.id.value, entity);
        created.push_back(entity);
    }

    PrefabInstanceStats instanceStats;
    instanceStats.entities = entries.size();
    entt::entity rootEntity = entt::null;
    for (const SourceEntry& entry : entries) {
        const entt::entity destinationEntity = mapping.at(entry.id.value);
        if (entry.id == impl_->root) {
            rootEntity = destinationEntity;
        }

        copyComponent<Name>(source.registry(), destination, entry.entity, destinationEntity,
                            instanceStats);
        copyComponent<LocalTransform>(source.registry(), destination, entry.entity,
                                      destinationEntity, instanceStats);
        copyComponent<Layer>(source.registry(), destination, entry.entity, destinationEntity,
                             instanceStats);
        copyComponent<Disabled>(source.registry(), destination, entry.entity, destinationEntity,
                                instanceStats);
        copyComponent<Camera>(source.registry(), destination, entry.entity, destinationEntity,
                              instanceStats);
        copyComponent<Light>(source.registry(), destination, entry.entity, destinationEntity,
                             instanceStats);
        copyComponent<MeshRenderer>(source.registry(), destination, entry.entity, destinationEntity,
                                    instanceStats);
        copyComponent<Decal>(source.registry(), destination, entry.entity, destinationEntity,
                             instanceStats);
        copyComponent<ReflectionProbe>(source.registry(), destination, entry.entity,
                                       destinationEntity, instanceStats);
        copyComponent<LocalFogVolume>(source.registry(), destination, entry.entity,
                                      destinationEntity, instanceStats);
        copyComponent<AudioSource>(source.registry(), destination, entry.entity, destinationEntity,
                                   instanceStats);
        copyComponent<AudioListener>(source.registry(), destination, entry.entity,
                                     destinationEntity, instanceStats);
        copyComponent<RigidBody>(source.registry(), destination, entry.entity, destinationEntity,
                                 instanceStats);
        copyComponent<Collider>(source.registry(), destination, entry.entity, destinationEntity,
                                instanceStats);
        copyComponent<Script>(source.registry(), destination, entry.entity, destinationEntity,
                              instanceStats);
        copyComponent<AnimationPlayer>(source.registry(), destination, entry.entity,
                                       destinationEntity, instanceStats);
        copyComponent<MorphWeights>(source.registry(), destination, entry.entity, destinationEntity,
                                    instanceStats);

        if (const SkinBinding* skin = source.registry().try_get<SkinBinding>(entry.entity)) {
            SkinBinding remapped;
            remapped.joints.reserve(skin->joints.size());
            for (const PersistentId joint : skin->joints) {
                if (!joint.valid()) {
                    remapped.joints.push_back(PersistentId::invalid());
                    continue;
                }
                remapped.joints.push_back(destination.get<PersistentId>(mapping.at(joint.value)));
            }
            remapped.inverseBindMatrices = skin->inverseBindMatrices;
            destination.emplace<SkinBinding>(destinationEntity, std::move(remapped));
            ++instanceStats.components;
        }

        PrefabSource prefabSource;
        prefabSource.guid = impl_->guid;
        prefabSource.sourceId = entry.id;
        prefabSource.root = entry.id == impl_->root;
        destination.emplace<PrefabSource>(destinationEntity, prefabSource);
    }

    for (const SourceEntry& entry : entries) {
        if (entry.id == impl_->root) {
            continue;
        }
        const entt::entity destinationEntity = mapping.at(entry.id.value);
        if (const Parent* sourceParent = source.registry().try_get<Parent>(entry.entity)) {
            const PersistentId parentId = source.persistentId(sourceParent->value);
            const entt::entity destinationParent = mapping.at(parentId.value);
            destination.emplace<Parent>(destinationEntity, Parent{destinationParent});
        }
    }

    if (parent.valid() && rootEntity != entt::null) {
        const entt::entity parentEntity = target.lookup(parent);
        destination.emplace<Parent>(rootEntity, Parent{parentEntity});
        auto& children = destination.get_or_emplace<Children>(parentEntity);
        children.value.push_back(rootEntity);
    }

    std::unordered_map<entt::entity, std::vector<entt::entity>> children;
    for (const SourceEntry& entry : entries) {
        if (entry.id == impl_->root) {
            continue;
        }
        const entt::entity child = mapping.at(entry.id.value);
        if (const Parent* sourceParent = source.registry().try_get<Parent>(entry.entity)) {
            const entt::entity parentEntity =
                mapping.at(source.persistentId(sourceParent->value).value);
            children[parentEntity].push_back(child);
        }
    }
    for (const auto& [parentEntity, childEntities] : children) {
        auto& component = destination.get_or_emplace<Children>(parentEntity);
        component.value = childEntities;
    }

    if (rootEntity != entt::null) {
        destination.emplace_or_replace<LocalTransform>(rootEntity, rootTransform);
    }
    if (stats != nullptr) {
        *stats = instanceStats;
    }
    return true;
}

bool Prefab::valid() const noexcept { return impl_ != nullptr && impl_->staging != nullptr; }

std::size_t Prefab::entityCount() const noexcept { return impl_ != nullptr ? impl_->entities : 0; }

PersistentId Prefab::rootSourceId() const noexcept {
    return impl_ != nullptr ? impl_->root : PersistentId::invalid();
}

asset::AssetGuid Prefab::sourceGuid() const noexcept {
    return impl_ != nullptr ? impl_->guid : asset::AssetGuid{};
}

} // namespace hbn::scene
