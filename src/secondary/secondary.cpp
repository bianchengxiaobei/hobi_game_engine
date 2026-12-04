#include <hbn/secondary/secondary.hpp>

namespace hbn::secondary {

ModuleInfo moduleInfo() noexcept { return {}; }

Capabilities capabilities() noexcept { return Capabilities{true, true, false}; }

} // namespace hbn::secondary
