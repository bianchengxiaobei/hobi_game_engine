#pragma once

#include <memory>
#include <string>
#include <string_view>

namespace hbn::platform {

class IDynamicLibrary {
  public:
    virtual ~IDynamicLibrary() = default;

    virtual bool load(std::string_view path, std::string* error = nullptr) = 0;
    virtual void unload() = 0;
    virtual bool loaded() const = 0;
    virtual void* symbol(std::string_view name) const = 0;
    virtual std::string_view path() const = 0;
};

std::unique_ptr<IDynamicLibrary> createDynamicLibrary();

} // namespace hbn::platform
