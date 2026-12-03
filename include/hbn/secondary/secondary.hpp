#pragma once

#include <cstdint>

namespace hbn::secondary {

inline constexpr std::uint32_t kApiVersion = 1;

struct ModuleInfo {
    std::uint32_t apiVersion = kApiVersion;
};

struct Capabilities {
    bool springBone = false;
    bool softBody = false;
    bool dynamicMesh = false;
};

ModuleInfo moduleInfo() noexcept;
Capabilities capabilities() noexcept;

} // namespace hbn::secondary
