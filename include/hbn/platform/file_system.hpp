#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include <hbn/core/result.hpp>
#include <hbn/core/span.hpp>

namespace hbn::platform {

struct FileEntry {
    std::string name;
    std::uint64_t size = 0;
    bool directory = false;
};

class IFileSystem {
  public:
    virtual ~IFileSystem() = default;

    virtual bool exists(std::string_view path) const = 0;
    virtual Result<std::vector<std::byte>> readFile(std::string_view path) const = 0;
    virtual Result<void> writeFile(std::string_view path, ByteSpan data) = 0;
    virtual Result<void> replaceFile(std::string_view source, std::string_view destination) = 0;
    virtual Result<void> removeFile(std::string_view path) = 0;
    virtual Result<void> createDirectories(std::string_view path) = 0;
    virtual Result<std::vector<FileEntry>> list(std::string_view directory) const = 0;
};

} // namespace hbn::platform
