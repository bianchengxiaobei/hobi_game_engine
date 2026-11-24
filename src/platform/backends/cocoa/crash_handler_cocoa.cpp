#include <hbn/platform/crash_handler.hpp>

namespace hbn::platform {

std::unique_ptr<ICrashHandler> createCrashHandler() { return nullptr; }

} // namespace hbn::platform
