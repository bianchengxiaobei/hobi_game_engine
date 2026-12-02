#pragma once

#include <cstddef>
#include <memory>
#include <span>
#include <string>
#include <string_view>

#include <hbn/core/result.hpp>

namespace hbn::platform {

struct SharedMemoryDesc {
    std::string name;
    std::size_t bytes = 0;
    std::string appContainerName;
    bool writable = false;
};

class ISharedMemory {
  public:
    virtual ~ISharedMemory() = default;

    virtual Result<void> create(const SharedMemoryDesc& desc) = 0;
    virtual Result<void> open(std::string_view name, std::size_t bytes, bool writable = false) = 0;

    virtual std::span<std::byte> bytes() noexcept = 0;
    virtual std::span<const std::byte> bytes() const noexcept = 0;
    virtual std::size_t size() const noexcept = 0;
    virtual std::string_view name() const noexcept = 0;

    virtual void close() noexcept = 0;
};

std::unique_ptr<ISharedMemory> createSharedMemory();

} // namespace hbn::platform
