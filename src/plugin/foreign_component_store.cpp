#include "hbn/plugin/foreign_component_store.hpp"

#include <algorithm>
#include <bit>
#include <cstring>
#include <new>
#include <utility>

namespace hbn::plugin {

ForeignComponentStore::ForeignComponentStore() = default;

ForeignComponentStore::~ForeignComponentStore() { clear(); }

bool ForeignComponentStore::registerType(const ForeignComponentType& type) {
    if (type.id == 0 || type.name.empty() || type.size == 0 || type.alignment == 0 ||
        !std::has_single_bit(type.alignment)) {
        return false;
    }
    if (types_.find(type.id) != types_.end()) {
        return false;
    }

    types_.emplace(type.id, type);
    return true;
}

bool ForeignComponentStore::unregisterType(std::uint64_t typeId) {
    const auto typeIt = types_.find(typeId);
    if (typeIt == types_.end()) {
        return false;
    }

    for (auto entityIt = entities_.begin(); entityIt != entities_.end();) {
        auto& values = entityIt->second.values;
        const auto valueIt = values.find(typeId);
        if (valueIt != values.end()) {
            releaseValue(typeId, valueIt->second);
            values.erase(valueIt);
        }
        if (values.empty()) {
            entityIt = entities_.erase(entityIt);
        } else {
            ++entityIt;
        }
    }

    types_.erase(typeIt);
    return true;
}

bool ForeignComponentStore::hasType(std::uint64_t typeId) const noexcept {
    return types_.find(typeId) != types_.end();
}

const ForeignComponentType* ForeignComponentStore::type(std::uint64_t typeId) const noexcept {
    const auto it = types_.find(typeId);
    return it == types_.end() ? nullptr : &it->second;
}

std::size_t ForeignComponentStore::typeCount() const noexcept { return types_.size(); }

bool ForeignComponentStore::add(HbnEntity entity, std::uint64_t typeId, const void* data) {
    if (data == nullptr || entity == 0) {
        return false;
    }
    const auto typeIt = types_.find(typeId);
    if (typeIt == types_.end()) {
        return false;
    }

    auto& values = entities_[entity].values;
    const auto valueIt = values.find(typeId);
    if (valueIt != values.end()) {
        std::memcpy(valueIt->second, data, typeIt->second.size);
        return true;
    }

    void* memory = nullptr;
    try {
        memory = ::operator new(typeIt->second.size, std::align_val_t(typeIt->second.alignment));
    } catch (...) {
        return false;
    }
    std::memcpy(memory, data, typeIt->second.size);
    try {
        values.emplace(typeId, memory);
    } catch (...) {
        ::operator delete(memory, std::align_val_t(typeIt->second.alignment));
        return false;
    }
    allocatedBytes_ += typeIt->second.size;
    return true;
}

void* ForeignComponentStore::get(HbnEntity entity, std::uint64_t typeId) noexcept {
    const auto entityIt = entities_.find(entity);
    if (entityIt == entities_.end()) {
        return nullptr;
    }
    const auto valueIt = entityIt->second.values.find(typeId);
    return valueIt == entityIt->second.values.end() ? nullptr : valueIt->second;
}

const void* ForeignComponentStore::get(HbnEntity entity, std::uint64_t typeId) const noexcept {
    const auto entityIt = entities_.find(entity);
    if (entityIt == entities_.end()) {
        return nullptr;
    }
    const auto valueIt = entityIt->second.values.find(typeId);
    return valueIt == entityIt->second.values.end() ? nullptr : valueIt->second;
}

bool ForeignComponentStore::remove(HbnEntity entity, std::uint64_t typeId) noexcept {
    const auto entityIt = entities_.find(entity);
    if (entityIt == entities_.end()) {
        return false;
    }

    auto& values = entityIt->second.values;
    const auto valueIt = values.find(typeId);
    if (valueIt == values.end()) {
        return false;
    }

    releaseValue(typeId, valueIt->second);
    values.erase(valueIt);
    if (values.empty()) {
        entities_.erase(entityIt);
    }
    return true;
}

void ForeignComponentStore::removeEntity(HbnEntity entity) noexcept {
    const auto entityIt = entities_.find(entity);
    if (entityIt == entities_.end()) {
        return;
    }

    for (const auto& [typeId, data] : entityIt->second.values) {
        releaseValue(typeId, data);
    }
    entities_.erase(entityIt);
}

void ForeignComponentStore::clear() noexcept {
    for (auto& [entity, components] : entities_) {
        for (const auto& [typeId, data] : components.values) {
            releaseValue(typeId, data);
        }
    }
    entities_.clear();
    types_.clear();
    allocatedBytes_ = 0;
}

std::size_t ForeignComponentStore::entityCount() const noexcept { return entities_.size(); }

std::size_t ForeignComponentStore::allocatedBytes() const noexcept { return allocatedBytes_; }

std::vector<ForeignComponentAllocation> ForeignComponentStore::allocations() const {
    std::unordered_map<std::uint64_t, std::size_t> counts;
    for (const auto& [entity, components] : entities_) {
        (void)entity;
        for (const auto& [typeId, data] : components.values) {
            (void)data;
            ++counts[typeId];
        }
    }

    std::vector<ForeignComponentAllocation> result;
    result.reserve(types_.size());
    for (const auto& [typeId, type] : types_) {
        ForeignComponentAllocation allocation;
        allocation.typeId = typeId;
        allocation.name = type.name;
        const auto countIt = counts.find(typeId);
        allocation.count = countIt == counts.end() ? 0 : countIt->second;
        allocation.bytes = allocation.count * type.size;
        result.push_back(std::move(allocation));
    }
    std::sort(result.begin(), result.end(),
              [](const ForeignComponentAllocation& left, const ForeignComponentAllocation& right) {
                  return left.typeId < right.typeId;
              });
    return result;
}

void ForeignComponentStore::releaseValue(std::uint64_t typeId, void* data) const noexcept {
    const auto typeIt = types_.find(typeId);
    if (typeIt != types_.end()) {
        allocatedBytes_ -= typeIt->second.size;
        ::operator delete(data, std::align_val_t(typeIt->second.alignment));
    } else {
        ::operator delete(data);
    }
}

} // namespace hbn::plugin
