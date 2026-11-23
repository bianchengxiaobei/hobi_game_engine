#pragma once

#include <cstddef>
#include <unordered_map>

#include <entt/entity/fwd.hpp>

#include <hbn/core/ids.hpp>

namespace hbn {

class PersistentIdIndex {
  public:
    entt::entity lookup(PersistentId id) const noexcept;
    bool contains(PersistentId id) const noexcept;

    bool bind(PersistentId id, entt::entity entity);
    bool unbind(PersistentId id) noexcept;

    void clear() noexcept;
    std::size_t size() const noexcept;

  private:
    std::unordered_map<PersistentId, entt::entity, PersistentIdHash> entities_;
};

} // namespace hbn
