#pragma once

#include <string>
#include <string_view>

#include <hbn/core/result.hpp>

namespace hbn::platform {

Result<std::string> userDataDirectory(std::string_view appName);
Result<std::string> executablePath();
Result<std::string> executableDirectory();

/// Returns the normalized editor locale: "zh-Hans" for Chinese systems, otherwise "en".
[[nodiscard]] std::string systemLocale();

/// Returns an existing system CJK font path, or an empty string when unavailable.
[[nodiscard]] std::string systemCjkFontPath();

} // namespace hbn::platform
