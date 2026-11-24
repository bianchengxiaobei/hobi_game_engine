#pragma once

#include <string>
#include <string_view>

#include <hbn/core/result.hpp>

namespace hbn::platform {

Result<std::string> userDataDirectory(std::string_view appName);
Result<std::string> executablePath();
Result<std::string> executableDirectory();

} // namespace hbn::platform
