#pragma once

#include <atomic>
#include <compare>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <span>
#include <string_view>

namespace hbn {

inline constexpr std::uint64_t kFnv1a64OffsetBasis = 14695981039346656037ull;
inline constexpr std::uint64_t kFnv1a64Prime = 1099511628211ull;

constexpr std::uint64_t fnv1a64(std::string_view text) noexcept {
    std::uint64_t hash = kFnv1a64OffsetBasis;
    for (const char c : text) {
        hash ^= static_cast<std::uint8_t>(c);
        hash *= kFnv1a64Prime;
    }
    return hash;
}

constexpr std::uint64_t fnv1a64(std::span<const std::byte> bytes) noexcept {
    std::uint64_t hash = kFnv1a64OffsetBasis;
    for (const std::byte b : bytes) {
        hash ^= static_cast<std::uint64_t>(b);
        hash *= kFnv1a64Prime;
    }
    return hash;
}

struct PersistentId {
    using Value = std::uint64_t;

    Value value = 0;

    static constexpr PersistentId invalid() noexcept { return {}; }

    constexpr PersistentId() noexcept = default;
    explicit constexpr PersistentId(Value raw) noexcept : value(raw) {}

    constexpr bool valid() const noexcept { return value != 0; }

    friend constexpr bool operator==(PersistentId lhs, PersistentId rhs) noexcept {
        return lhs.value == rhs.value;
    }

    friend constexpr auto operator<=>(PersistentId lhs, PersistentId rhs) noexcept {
        return lhs.value <=> rhs.value;
    }
};

struct PersistentIdHash {
    std::size_t operator()(PersistentId id) const noexcept {
        std::uint64_t x = id.value;
        x ^= x >> 33;
        x *= 0xff51afd7ed558ccdull;
        x ^= x >> 33;
        return static_cast<std::size_t>(x);
    }
};

class PersistentIdAllocator {
  public:
    explicit PersistentIdAllocator(PersistentId::Value first = 1) noexcept;

    PersistentId allocate() noexcept;
    void reserveThrough(PersistentId::Value last) noexcept;
    PersistentId next() const noexcept;

  private:
    std::atomic<PersistentId::Value> next_;
};

} // namespace hbn

namespace std {

template <> struct hash<hbn::PersistentId> {
    std::size_t operator()(hbn::PersistentId id) const noexcept {
        return hbn::PersistentIdHash{}(id);
    }
};

} // namespace std
