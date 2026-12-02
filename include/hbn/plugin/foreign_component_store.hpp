#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

#include <hbn/plugin/abi.h>

namespace hbn::plugin {

struct ForeignComponentType {
    std::uint64_t id = 0;
    std::string name;
    std::uint32_t size = 0;
    std::uint32_t alignment = 0;
    std::uint32_t version = 0;
    std::uint32_t flags = 0;
};

struct ForeignComponentAllocation {
    std::uint64_t typeId = 0;
    std::string name;
    std::size_t count = 0;
    std::size_t bytes = 0;
};

class ForeignComponentStore {
  public:
    ForeignComponentStore();
    ~ForeignComponentStore();

    ForeignComponentStore(const ForeignComponentStore&) = delete;
    ForeignComponentStore& operator=(const ForeignComponentStore&) = delete;
    ForeignComponentStore(ForeignComponentStore&&) = delete;
    ForeignComponentStore& operator=(ForeignComponentStore&&) = delete;

    bool registerType(const ForeignComponentType& type);
    bool unregisterType(std::uint64_t typeId);
    bool hasType(std::uint64_t typeId) const noexcept;
    const ForeignComponentType* type(std::uint64_t typeId) const noexcept;
    std::size_t typeCount() const noexcept;

    bool add(HbnEntity entity, std::uint64_t typeId, const void* data);
    void* get(HbnEntity entity, std::uint64_t typeId) noexcept;
    const void* get(HbnEntity entity, std::uint64_t typeId) const noexcept;

    bool remove(HbnEntity entity, std::uint64_t typeId) noexcept;
    void removeEntity(HbnEntity entity) noexcept;
    void clear() noexcept;

    std::size_t entityCount() const noexcept;
    std::size_t allocatedBytes() const noexcept;
    std::vector<ForeignComponentAllocation> allocations() const;

  private:
    void releaseValue(std::uint64_t typeId, void* data) const noexcept;

    struct EntityComponents {
        std::unordered_map<std::uint64_t, void*> values;
    };

    std::unordered_map<std::uint64_t, ForeignComponentType> types_;
    std::unordered_map<HbnEntity, EntityComponents> entities_;
    mutable std::size_t allocatedBytes_ = 0;
};

} // namespace hbn::plugin
