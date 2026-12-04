#include <hbn/destruction/destruction.hpp>

namespace hbn::destruction {

ModuleInfo moduleInfo() noexcept { return {}; }

Capabilities capabilities() noexcept { return Capabilities{true, true, false}; }

} // namespace hbn::destruction
