#pragma once

#include <memory>
#include <string>
#include <string_view>

#include <hbn/core/result.hpp>

namespace hbn::platform {

class ICrashHandler {
  public:
    virtual ~ICrashHandler() = default;

    virtual bool install(std::string_view dumpDirectory, std::string* error = nullptr) = 0;
    virtual void uninstall() = 0;
    virtual bool installed() const noexcept = 0;
    virtual Result<std::string> writeDump(std::string_view reason) = 0;
};

std::unique_ptr<ICrashHandler> createCrashHandler();

} // namespace hbn::platform
