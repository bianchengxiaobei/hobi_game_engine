#include <hbn/editor/editor_hierarchy.hpp>

#include <hbn/scene/components.hpp>
#include <hbn/world/world.hpp>

#include <algorithm>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace hbn::editor {
namespace {

bool containsFold(const std::string& text, const std::string& needle) {
    if (needle.empty()) {
        return true;
    }
    const auto lower = [](const char value) {
        return value >= 'A' && value <= 'Z' ? static_cast<char>(value - 'A' + 'a') : value;
    };
    for (std::size_t index = 0; index + needle.size() <= text.size(); ++index) {
        bool match = true;
        for (std::size_t offset = 0; offset < needle.size(); ++offset) {
            if (lower(text[index + offset]) != lower(needle[offset])) {
                match = false;
                break;
            }
        }
        if (match) {
            return true;
        }
    }
    return false;
}

int depthOf(hbn::World& world, const entt::entity entity) {
    int depth = 0;
    entt::entity current = entity;
    std::unordered_set<entt::entity> visited;
    while (current != entt::null && visited.insert(current).second) {
        const auto* parent = world.registry().try_get<hbn::Parent>(current);
        if (parent == nullptr || parent->value == entt::null ||
            !world.registry().valid(parent->value)) {
            break;
        }
        current = parent->value;
        ++depth;
    }
    return depth;
}

} // namespace

EditorHierarchy::EditorHierarchy(hbn::World& world) : world_(&world) {}

void EditorHierarchy::setWorld(hbn::World& world) {
    world_ = &world;
    selected_ = hbn::PersistentId::invalid();
    selection_.clear();
    collapsed_.clear();
    filter_.clear();
}

std::vector<EditorHierarchyItem> EditorHierarchy::items() const {
    std::vector<EditorHierarchyItem> result;
    if (world_ == nullptr) {
        return result;
    }

    std::vector<entt::entity> entities;
    for (const entt::entity entity : world_->registry().view<const hbn::PersistentId>()) {
        if (world_->persistentId(entity).valid()) {
            entities.push_back(entity);
        }
    }
    const auto entityLess = [this](const entt::entity left, const entt::entity right) {
        return world_->persistentId(left).value < world_->persistentId(right).value;
    };
    std::sort(entities.begin(), entities.end(), entityLess);

    std::unordered_map<entt::entity, std::vector<entt::entity>> children;
    std::unordered_set<entt::entity> hasParent;
    for (const entt::entity entity : entities) {
        const auto* parent = world_->registry().try_get<hbn::Parent>(entity);
        if (parent != nullptr && parent->value != entt::null && parent->value != entity &&
            world_->registry().valid(parent->value)) {
            children[parent->value].push_back(entity);
            hasParent.insert(entity);
        }
    }
    for (auto& [parent, childList] : children) {
        std::sort(childList.begin(), childList.end(), entityLess);
        const auto* ordered = world_->registry().try_get<hbn::Children>(parent);
        if (ordered == nullptr) {
            continue;
        }
        std::vector<entt::entity> reordered;
        reordered.reserve(childList.size());
        for (const entt::entity child : ordered->value) {
            if (!world_->registry().valid(child) || child == parent ||
                std::find(reordered.begin(), reordered.end(), child) != reordered.end()) {
                continue;
            }
            const auto* parentOfChild = world_->registry().try_get<hbn::Parent>(child);
            if (parentOfChild == nullptr || parentOfChild->value != parent) {
                continue;
            }
            reordered.push_back(child);
        }
        for (const entt::entity child : childList) {
            if (std::find(reordered.begin(), reordered.end(), child) == reordered.end()) {
                reordered.push_back(child);
            }
        }
        childList = std::move(reordered);
    }

    std::unordered_set<hbn::PersistentId::Value> visible;
    if (!filter_.empty()) {
        for (const entt::entity entity : world_->registry().view<hbn::Name>()) {
            const hbn::Name& name = world_->registry().get<hbn::Name>(entity);
            if (!containsFold(name.value.empty() ? std::string("<entity>") : name.value, filter_)) {
                continue;
            }
            entt::entity cursor = entity;
            std::unordered_set<entt::entity> visited;
            while (cursor != entt::null && visited.insert(cursor).second) {
                const hbn::PersistentId id = world_->persistentId(cursor);
                if (id.valid()) {
                    visible.insert(id.value);
                }
                const auto* parent = world_->registry().try_get<hbn::Parent>(cursor);
                cursor = parent != nullptr ? parent->value : entt::null;
            }
        }
    }

    const auto appendItem = [&](const entt::entity entity, const int depth,
                                const bool hasChildren) {
        const hbn::PersistentId id = world_->persistentId(entity);
        if (!id.valid()) {
            return;
        }
        if (!filter_.empty() && visible.find(id.value) == visible.end()) {
            return;
        }
        const auto* name = world_->registry().try_get<hbn::Name>(entity);
        if (name == nullptr) {
            return;
        }
        const bool disabled = world_->registry().try_get<hbn::Disabled>(entity) != nullptr;
        result.push_back(EditorHierarchyItem{
            id, name->value.empty() ? std::string("<entity>") : name->value, depth, isSelected(id),
            hasChildren, filter_.empty() ? !collapsed_.contains(id.value) : true, disabled});
    };

    std::vector<std::pair<entt::entity, int>> pending;
    for (auto iterator = entities.rbegin(); iterator != entities.rend(); ++iterator) {
        if (hasParent.find(*iterator) == hasParent.end()) {
            pending.emplace_back(*iterator, 0);
        }
    }
    std::unordered_set<entt::entity> visited;
    while (!pending.empty()) {
        const auto [entity, depth] = pending.back();
        pending.pop_back();
        if (!world_->registry().valid(entity) || !visited.insert(entity).second) {
            continue;
        }
        const auto childIt = children.find(entity);
        const bool hasChildren = childIt != children.end() && !childIt->second.empty();
        appendItem(entity, depth, hasChildren);
        if (!hasChildren) {
            continue;
        }
        const hbn::PersistentId id = world_->persistentId(entity);
        if (filter_.empty() && id.valid() && collapsed_.contains(id.value)) {
            continue;
        }
        for (auto iterator = childIt->second.rbegin(); iterator != childIt->second.rend();
             ++iterator) {
            pending.emplace_back(*iterator, depth + 1);
        }
    }

    const auto hiddenByCollapsedAncestor = [&](entt::entity entity) {
        if (!filter_.empty()) {
            return false;
        }
        std::unordered_set<entt::entity> seen;
        while (entity != entt::null && seen.insert(entity).second) {
            const auto* parent = world_->registry().try_get<hbn::Parent>(entity);
            if (parent == nullptr || parent->value == entt::null ||
                !world_->registry().valid(parent->value)) {
                break;
            }
            entity = parent->value;
            const hbn::PersistentId id = world_->persistentId(entity);
            if (id.valid() && collapsed_.contains(id.value)) {
                return true;
            }
        }
        return false;
    };
    for (const entt::entity entity : entities) {
        if (visited.find(entity) == visited.end() && !hiddenByCollapsedAncestor(entity)) {
            const auto childIt = children.find(entity);
            appendItem(entity, depthOf(*world_, entity),
                       childIt != children.end() && !childIt->second.empty());
        }
    }
    return result;
}

hbn::PersistentId EditorHierarchy::selected() const noexcept { return selected_; }

const std::vector<hbn::PersistentId>& EditorHierarchy::selection() const noexcept {
    return selection_;
}

bool EditorHierarchy::isSelected(const hbn::PersistentId id) const noexcept {
    return std::find(selection_.begin(), selection_.end(), id) != selection_.end();
}

void EditorHierarchy::setFilter(std::string filter) { filter_ = std::move(filter); }

const std::string& EditorHierarchy::filter() const noexcept { return filter_; }

void EditorHierarchy::clearSelection() {
    selected_ = hbn::PersistentId::invalid();
    selection_.clear();
}

bool EditorHierarchy::select(const hbn::PersistentId id) {
    if (world_ == nullptr || !id.valid() || world_->lookup(id) == entt::null) {
        return false;
    }
    selected_ = id;
    selection_.clear();
    selection_.push_back(id);
    return true;
}

bool EditorHierarchy::toggleExpanded(const hbn::PersistentId id) {
    if (!id.valid()) {
        return false;
    }
    if (collapsed_.erase(id.value) > 0) {
        return true;
    }
    collapsed_.insert(id.value);
    return false;
}

bool EditorHierarchy::isExpanded(const hbn::PersistentId id) const noexcept {
    return !id.valid() || !collapsed_.contains(id.value);
}

void EditorHierarchy::expandAll() { collapsed_.clear(); }

void EditorHierarchy::collapseAll() {
    if (world_ == nullptr) {
        return;
    }
    for (const entt::entity entity : world_->registry().view<const hbn::PersistentId>()) {
        const hbn::PersistentId id = world_->persistentId(entity);
        if (id.valid()) {
            collapsed_.insert(id.value);
        }
    }
}

bool EditorHierarchy::toggleSelect(const hbn::PersistentId id) {
    if (world_ == nullptr || !id.valid() || world_->lookup(id) == entt::null) {
        return false;
    }
    const auto iterator = std::find(selection_.begin(), selection_.end(), id);
    if (iterator != selection_.end()) {
        if (selection_.size() <= 1) {
            return true;
        }
        selection_.erase(iterator);
        if (selected_ == id) {
            selected_ = selection_.back();
        }
        return true;
    }
    selection_.push_back(id);
    selected_ = id;
    return true;
}

} // namespace hbn::editor
