#pragma once

#include <cstddef>
#include <cstdint>
#include <string_view>
#include <vector>

#include <hbn/core/ids.hpp>

namespace hbn::script {

using ScriptTypeId = std::uint64_t;

constexpr ScriptTypeId scriptTypeId(const std::string_view typeName) noexcept {
    return fnv1a64(typeName);
}

struct ScriptState {
    std::vector<std::byte> blob;
};

} // namespace hbn::script
