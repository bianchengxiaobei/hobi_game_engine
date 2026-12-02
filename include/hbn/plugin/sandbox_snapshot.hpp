#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <new>
#include <span>
#include <thread>
#include <utility>
#include <vector>

#include <hbn/core/ids.hpp>
#include <hbn/core/result.hpp>
#include <hbn/platform/shared_memory.hpp>

namespace hbn::plugin::sandbox {

inline constexpr std::uint64_t kSandboxSnapshotMagic = 0x48424e53484d5631ull;
inline constexpr std::uint32_t kSandboxSnapshotVersion = 1;
inline constexpr std::uint32_t kSandboxSnapshotSlots = 2;

struct SandboxSnapshotHeader {
    std::uint64_t magic = 0;
    std::uint32_t version = 0;
    std::uint32_t slotBytes = 0;
    std::uint32_t slotCount = 0;
    std::uint32_t reserved = 0;
    std::atomic<std::uint32_t> sequence{0};
    std::atomic<std::uint32_t> activeSlot{0};
    std::atomic<std::uint32_t> dataBytes{0};
    std::atomic<std::uint64_t> checksum{0};
};

class SandboxSnapshotWriter {
  public:
    SandboxSnapshotWriter(platform::ISharedMemory& memory, std::size_t slotBytes)
        : memory_(memory), slotBytes_(slotBytes) {}

    Result<void> initialize() {
        if (slotBytes_ == 0 || memory_.size() < requiredBytes()) {
            return Result<void>::failure("sandbox snapshot buffer is too small");
        }
        if (memory_.bytes().size() < requiredBytes() ||
            reinterpret_cast<std::uintptr_t>(memory_.bytes().data()) %
                    alignof(SandboxSnapshotHeader) !=
                0) {
            return Result<void>::failure("sandbox snapshot buffer is misaligned");
        }

        header_ = ::new (memory_.bytes().data()) SandboxSnapshotHeader{};
        header_->magic = kSandboxSnapshotMagic;
        header_->version = kSandboxSnapshotVersion;
        header_->slotBytes = static_cast<std::uint32_t>(slotBytes_);
        header_->slotCount = kSandboxSnapshotSlots;
        return Result<void>::success();
    }

    Result<void> write(std::span<const std::byte> bytes) {
        if (header_ == nullptr || bytes.size() > slotBytes_) {
            return Result<void>::failure("sandbox snapshot payload is too large");
        }
        const std::uint32_t sequence = header_->sequence.load(std::memory_order_relaxed);
        if ((sequence & 1u) != 0 || sequence > UINT32_MAX - 2 || header_->slotBytes != slotBytes_ ||
            header_->slotCount != kSandboxSnapshotSlots) {
            return Result<void>::failure("sandbox snapshot writer is busy or uninitialized");
        }

        const std::uint32_t slot = header_->activeSlot.load(std::memory_order_relaxed) ^ 1u;
        if (slot >= kSandboxSnapshotSlots) {
            return Result<void>::failure("sandbox snapshot slot is invalid");
        }
        header_->sequence.store(sequence + 1, std::memory_order_release);
        std::memcpy(slotData(slot), bytes.data(), bytes.size());
        header_->dataBytes.store(static_cast<std::uint32_t>(bytes.size()),
                                 std::memory_order_relaxed);
        header_->checksum.store(fnv1a64(bytes), std::memory_order_relaxed);
        header_->activeSlot.store(slot, std::memory_order_release);
        header_->sequence.store(sequence + 2, std::memory_order_release);
        return Result<void>::success();
    }

  private:
    std::size_t requiredBytes() const {
        if (slotBytes_ > UINT32_MAX) {
            return 0;
        }
        return sizeof(SandboxSnapshotHeader) + slotBytes_ * kSandboxSnapshotSlots;
    }

    std::byte* slotData(std::uint32_t slot) {
        return memory_.bytes().data() + sizeof(SandboxSnapshotHeader) + slot * slotBytes_;
    }

    platform::ISharedMemory& memory_;
    std::size_t slotBytes_ = 0;
    SandboxSnapshotHeader* header_ = nullptr;
};

class SandboxSnapshotReader {
  public:
    SandboxSnapshotReader(const platform::ISharedMemory& memory, std::size_t slotBytes)
        : memory_(memory), slotBytes_(slotBytes) {}

    Result<void> validate() const {
        if (slotBytes_ == 0 || memory_.size() < requiredBytes()) {
            return Result<void>::failure("sandbox snapshot buffer is too small");
        }
        const auto* header = reinterpret_cast<const SandboxSnapshotHeader*>(memory_.bytes().data());
        if (header->magic != kSandboxSnapshotMagic || header->version != kSandboxSnapshotVersion ||
            header->slotBytes != slotBytes_ || header->slotCount != kSandboxSnapshotSlots) {
            return Result<void>::failure("sandbox snapshot header is invalid");
        }
        return Result<void>::success();
    }

    Result<std::vector<std::byte>> read() const {
        const Result<void> valid = validate();
        if (!valid.hasValue()) {
            return Result<std::vector<std::byte>>::failure(valid.error());
        }
        const auto* header = reinterpret_cast<const SandboxSnapshotHeader*>(memory_.bytes().data());
        for (int attempt = 0; attempt < 8; ++attempt) {
            const std::uint32_t sequenceBefore = header->sequence.load(std::memory_order_acquire);
            if ((sequenceBefore & 1u) != 0) {
                std::this_thread::yield();
                continue;
            }

            const std::uint32_t slot = header->activeSlot.load(std::memory_order_acquire);
            const std::uint32_t dataBytes = header->dataBytes.load(std::memory_order_relaxed);
            const std::uint64_t checksum = header->checksum.load(std::memory_order_relaxed);
            if (slot >= kSandboxSnapshotSlots || dataBytes > slotBytes_) {
                return Result<std::vector<std::byte>>::failure(
                    "sandbox snapshot metadata is invalid");
            }

            std::vector<std::byte> result(dataBytes);
            std::memcpy(result.data(), slotData(slot), dataBytes);
            const std::uint32_t sequenceAfter = header->sequence.load(std::memory_order_acquire);
            if (sequenceBefore == sequenceAfter &&
                fnv1a64(std::span<const std::byte>(result)) == checksum) {
                return Result<std::vector<std::byte>>::success(std::move(result));
            }
            std::this_thread::yield();
        }
        return Result<std::vector<std::byte>>::failure(
            "sandbox snapshot changed or failed checksum");
    }

  private:
    std::size_t requiredBytes() const {
        if (slotBytes_ > UINT32_MAX) {
            return 0;
        }
        return sizeof(SandboxSnapshotHeader) + slotBytes_ * kSandboxSnapshotSlots;
    }

    const std::byte* slotData(std::uint32_t slot) const {
        return memory_.bytes().data() + sizeof(SandboxSnapshotHeader) + slot * slotBytes_;
    }

    const platform::ISharedMemory& memory_;
    std::size_t slotBytes_ = 0;
};

} // namespace hbn::plugin::sandbox
