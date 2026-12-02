#include <hbn/editor/editor_entity_ops.hpp>

#include <hbn/scene/components.hpp>
#include <hbn/world/components.hpp>
#include <hbn/world/world.hpp>

#include <algorithm>
#include <cstddef>
#include <unordered_set>
#include <utility>
#include <vector>

namespace hbn::editor {
namespace {

void setError(std::string* error, std::string message) {
    if (error != nullptr) {
        *error = std::move(message);
    }
}

} // namespace

EditorEntityOps::EditorEntityOps(hbn::World& world) : world_(&world) {}

void EditorEntityOps::setWorld(hbn::World& world) { world_ = &world; }

hbn::PersistentId EditorEntityOps::addEntity(const hbn::PersistentId parent,
                                             const std::string_view name) {
    if (world_ == nullptr) {
        return hbn::PersistentId::invalid();
    }
    const std::string entityName = name.empty() ? "<entity>" : std::string(name);
    const float positionX =
        static_cast<float>(world_->registry().view<const hbn::LocalTransform>().size()) * 1.5F;
    hbn::World& world = *world_;
    const hbn::PersistentId id = world.commands().create(
        parent, [&world, &entityName, positionX, parent](const entt::entity entity) {
            hbn::Name name;
            name.value = entityName;
            world.registry().emplace<hbn::Name>(entity, std::move(name));
            hbn::LocalTransform transform;
            transform.position.x = positionX;
            world.registry().emplace<hbn::LocalTransform>(entity, transform);
            if (parent.valid()) {
                const entt::entity parentEntity = world.lookup(parent);
                if (parentEntity != entt::null) {
                    auto& children = world.registry().get_or_emplace<hbn::Children>(parentEntity);
                    children.value.push_back(entity);
                }
            }
        });
    world.endFrame(0.0F);
    return id;
}

bool EditorEntityOps::setEnabled(const hbn::PersistentId id, const bool enabled,
                                 std::string* error) {
    if (world_ == nullptr || !id.valid() || world_->lookup(id) == entt::null) {
        setError(error, "entity is not in the editor world");
        return false;
    }
    hbn::World* world = world_;
    world_->commands().withComponent(id, [world, enabled](const entt::entity target) {
        if (enabled) {
            world->registry().remove<hbn::Disabled>(target);
        } else {
            world->registry().emplace_or_replace<hbn::Disabled>(target, hbn::Disabled{1});
        }
    });
    world_->endFrame(0.0F);
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

hbn::PersistentId EditorEntityOps::duplicate(const hbn::PersistentId id, std::string* error) {
    if (world_ == nullptr || !id.valid() || world_->lookup(id) == entt::null) {
        setError(error, "entity is not in the editor world");
        return hbn::PersistentId::invalid();
    }
    const entt::entity source = world_->lookup(id);
    const auto* sourceName = world_->registry().try_get<hbn::Name>(source);
    const std::string name = sourceName != nullptr ? sourceName->value + " Copy" : "<entity> Copy";
    const auto* sourceTransform = world_->registry().try_get<hbn::LocalTransform>(source);
    const bool hasTransform = sourceTransform != nullptr;
    hbn::LocalTransform transform;
    if (hasTransform) {
        transform = *sourceTransform;
        transform.position.x += 1.5F;
    }
    const auto* sourceLayer = world_->registry().try_get<hbn::Layer>(source);
    const bool hasLayer = sourceLayer != nullptr;
    const hbn::Layer layer = hasLayer ? *sourceLayer : hbn::Layer{};
    const auto* sourceDisabled = world_->registry().try_get<hbn::Disabled>(source);
    const bool hasDisabled = sourceDisabled != nullptr;
    const hbn::Disabled disabled = hasDisabled ? *sourceDisabled : hbn::Disabled{};
    const auto* sourceScript = world_->registry().try_get<hbn::Script>(source);
    const bool hasScript = sourceScript != nullptr;
    const hbn::Script script = hasScript ? *sourceScript : hbn::Script{};
    const auto* sourceParent = world_->registry().try_get<hbn::Parent>(source);
    const entt::entity parentEntity = sourceParent != nullptr ? sourceParent->value : entt::null;
    const hbn::PersistentId parentId = parentEntity != entt::null
                                           ? world_->persistentId(parentEntity)
                                           : hbn::PersistentId::invalid();

    hbn::World* world = world_;
    const hbn::PersistentId duplicateId = world_->commands().create(
        parentId, [world, parentId, name, hasTransform, transform, hasLayer, layer, hasDisabled,
                   disabled, hasScript, script](const entt::entity entity) {
            auto& registry = world->registry();
            registry.emplace<hbn::Name>(entity, hbn::Name{name});
            if (hasTransform) {
                registry.emplace<hbn::LocalTransform>(entity, transform);
            }
            if (hasLayer) {
                registry.emplace<hbn::Layer>(entity, layer);
            }
            if (hasDisabled) {
                registry.emplace<hbn::Disabled>(entity, disabled);
            }
            if (hasScript) {
                registry.emplace<hbn::Script>(entity, script);
            }
            if (parentId.valid()) {
                const entt::entity parent = world->lookup(parentId);
                if (parent != entt::null) {
                    auto& children = registry.get_or_emplace<hbn::Children>(parent);
                    children.value.push_back(entity);
                }
            }
        });
    world_->endFrame(0.0F);
    if (error != nullptr) {
        error->clear();
    }
    return duplicateId;
}
bool EditorEntityOps::reparent(const hbn::PersistentId id, const hbn::PersistentId newParent,
                               std::string* error) {
    if (world_ == nullptr || !id.valid() || world_->lookup(id) == entt::null) {
        setError(error, "entity is not in the editor world");
        return false;
    }
    if (newParent.valid() && world_->lookup(newParent) == entt::null) {
        setError(error, "new parent is not in the editor world");
        return false;
    }
    if (id == newParent) {
        setError(error, "cannot parent an entity to itself");
        return false;
    }

    const entt::entity child = world_->lookup(id);
    const entt::entity parentEntity = newParent.valid() ? world_->lookup(newParent) : entt::null;
    std::unordered_set<entt::entity> visited;
    for (entt::entity cursor = parentEntity; cursor != entt::null;) {
        if (cursor == child) {
            setError(error, "reparent would create a cycle");
            return false;
        }
        if (!visited.insert(cursor).second) {
            setError(error, "existing hierarchy contains a cycle");
            return false;
        }
        const auto* parent = world_->registry().try_get<hbn::Parent>(cursor);
        cursor = parent != nullptr ? parent->value : entt::null;
    }

    const auto* previous = world_->registry().try_get<hbn::Parent>(child);
    const entt::entity oldParent = previous != nullptr ? previous->value : entt::null;
    if (oldParent == parentEntity) {
        if (error != nullptr) {
            error->clear();
        }
        return true;
    }

    hbn::World* world = world_;
    world_->commands().withComponent(
        child, [world, child, oldParent, parentEntity](const entt::entity target) {
            if (!world->registry().valid(target)) {
                return;
            }
            entt::registry& registry = world->registry();
            const auto removeChild = [child](entt::registry& current, const entt::entity parent) {
                if (parent == entt::null || !current.valid(parent)) {
                    return;
                }
                auto* children = current.try_get<hbn::Children>(parent);
                if (children == nullptr) {
                    return;
                }
                children->value.erase(
                    std::remove(children->value.begin(), children->value.end(), child),
                    children->value.end());
            };
            removeChild(registry, oldParent);
            if (parentEntity != entt::null) {
                registry.emplace_or_replace<hbn::Parent>(child, hbn::Parent{parentEntity});
                auto& children = registry.get_or_emplace<hbn::Children>(parentEntity);
                if (std::find(children.value.begin(), children.value.end(), child) ==
                    children.value.end()) {
                    children.value.push_back(child);
                }
            } else {
                registry.remove<hbn::Parent>(child);
            }
        });
    world_->endFrame(0.0F);
    if (error != nullptr) {
        error->clear();
    }
    return true;
}
bool EditorEntityOps::moveSibling(const hbn::PersistentId id, const int delta, std::string* error) {
    if (world_ == nullptr || !id.valid() || world_->lookup(id) == entt::null) {
        setError(error, "entity is not in the editor world");
        return false;
    }
    if (delta == 0) {
        if (error != nullptr) {
            error->clear();
        }
        return true;
    }
    const entt::entity entity = world_->lookup(id);
    const auto* parent = world_->registry().try_get<hbn::Parent>(entity);
    if (parent == nullptr || parent->value == entt::null ||
        !world_->registry().valid(parent->value)) {
        setError(error, "entity has no parent to reorder within");
        return false;
    }
    auto* children = world_->registry().try_get<hbn::Children>(parent->value);
    if (children == nullptr) {
        setError(error, "parent has no Children list");
        return false;
    }
    const auto iterator = std::find(children->value.begin(), children->value.end(), entity);
    if (iterator == children->value.end()) {
        setError(error, "entity is not in its parent's child list");
        return false;
    }
    const auto index = static_cast<std::ptrdiff_t>(iterator - children->value.begin());
    const auto target = index + static_cast<std::ptrdiff_t>(delta);
    if (target < 0 || target >= static_cast<std::ptrdiff_t>(children->value.size())) {
        if (error != nullptr) {
            error->clear();
        }
        return true;
    }
    std::swap(children->value[static_cast<std::size_t>(index)],
              children->value[static_cast<std::size_t>(target)]);
    if (error != nullptr) {
        error->clear();
    }
    return true;
}
bool EditorEntityOps::destroy(const hbn::PersistentId id, std::string* error) {
    if (world_ == nullptr || !id.valid() || world_->lookup(id) == entt::null) {
        setError(error, "entity is not in the editor world");
        return false;
    }
    const entt::entity entity = world_->lookup(id);
    const auto* parent = world_->registry().try_get<hbn::Parent>(entity);
    const entt::entity parentEntity = parent != nullptr ? parent->value : entt::null;

    std::vector<hbn::PersistentId> doomed;
    std::unordered_set<entt::entity> visited;
    std::vector<entt::entity> pending{entity};
    while (!pending.empty()) {
        const entt::entity current = pending.back();
        pending.pop_back();
        if (!world_->registry().valid(current) || !visited.insert(current).second) {
            continue;
        }
        doomed.push_back(world_->persistentId(current));
        const auto* children = world_->registry().try_get<hbn::Children>(current);
        if (children != nullptr) {
            for (const entt::entity child : children->value) {
                if (world_->registry().valid(child)) {
                    pending.push_back(child);
                }
            }
        }
    }

    for (const hbn::PersistentId doomedId : doomed) {
        if (doomedId.valid()) {
            world_->commands().destroy(doomedId);
        }
    }
    world_->endFrame(0.0F);
    if (parentEntity != entt::null && world_->registry().valid(parentEntity)) {
        auto* children = world_->registry().try_get<hbn::Children>(parentEntity);
        if (children != nullptr) {
            children->value.erase(
                std::remove(children->value.begin(), children->value.end(), entity),
                children->value.end());
        }
    }
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

} // namespace hbn::editor
