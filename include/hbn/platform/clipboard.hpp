#pragma once

#include <string>
#include <string_view>

#include <hbn/core/result.hpp>

namespace hbn::platform {

class IClipboard {
  public:
    virtual ~IClipboard() = default;

    virtual bool setText(std::string_view text) = 0;
    virtual Result<std::string> getText() const = 0;
};

} // namespace hbn::platform
