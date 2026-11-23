#include <hbn/core/ids.hpp>

namespace hbn {

PersistentIdAllocator::PersistentIdAllocator(PersistentId::Value first) noexcept
    : next_(first == 0 ? 1 : first) {}

PersistentId PersistentIdAllocator::allocate() noexcept {
    PersistentId::Value value = next_.fetch_add(1, std::memory_order_relaxed);
    if (value == 0) {
        value = next_.fetch_add(1, std::memory_order_relaxed);
    }
    return PersistentId(value);
}

PersistentId PersistentIdAllocator::next() const noexcept {
    return PersistentId(next_.load(std::memory_order_relaxed));
}

} // namespace hbn
