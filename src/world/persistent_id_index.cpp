#include "hbn/world/persistent_id_index.hpp"

#include <entt/entity/entity.hpp>

namespace hbn {

entt::entity PersistentIdIndex::lookup(PersistentId id) const noexcept {
    const auto it = entities_.find(id);
    return it == entities_.end() ? entt::null : it->second;
}

bool PersistentIdIndex::contains(PersistentId id) const noexcept {
    return entities_.find(id) != entities_.end();
}

bool PersistentIdIndex::bind(PersistentId id, entt::entity entity) {
    if (!id.valid() || entity == entt::null) {
        return false;
    }

    const auto [it, inserted] = entities_.try_emplace(id, entity);
    return inserted || it->second == entity;
}

bool PersistentIdIndex::unbind(PersistentId id) noexcept { return entities_.erase(id) != 0; }

void PersistentIdIndex::clear() noexcept { entities_.clear(); }

std::size_t PersistentIdIndex::size() const noexcept { return entities_.size(); }

} // namespace hbn
