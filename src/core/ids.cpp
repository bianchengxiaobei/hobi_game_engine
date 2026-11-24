#include <hbn/core/ids.hpp>

#include <limits>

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

void PersistentIdAllocator::reserveThrough(PersistentId::Value last) noexcept {
    if (last == 0 || last >= std::numeric_limits<PersistentId::Value>::max()) {
        return;
    }
    const PersistentId::Value desired = last + 1;
    PersistentId::Value current = next_.load(std::memory_order_relaxed);
    while (current <= last &&
           !next_.compare_exchange_weak(current, desired, std::memory_order_relaxed,
                                        std::memory_order_relaxed)) {
    }
}

PersistentId PersistentIdAllocator::next() const noexcept {
    return PersistentId(next_.load(std::memory_order_relaxed));
}

} // namespace hbn
