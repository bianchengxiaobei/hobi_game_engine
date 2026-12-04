#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <cstddef>
#include <cstdint>

#include "debug_shaders.hpp"

namespace {

template <std::size_t Size> bool containsDxbc(const std::uint8_t (&data)[Size]) {
    constexpr std::uint8_t signature[] = {0x44, 0x58, 0x42, 0x43};
    if constexpr (Size < sizeof(signature)) {
        return false;
    }
    for (std::size_t offset = 0; offset + sizeof(signature) <= Size; ++offset) {
        bool match = true;
        for (std::size_t index = 0; index < sizeof(signature); ++index) {
            if (data[offset + index] != signature[index]) {
                match = false;
                break;
            }
        }
        if (match) {
            return true;
        }
    }
    return false;
}
template <std::size_t Size> bool containsSpirvMagic(const std::uint8_t (&data)[Size]) {
    constexpr std::uint8_t magic[] = {0x03, 0x02, 0x23, 0x07};
    if constexpr (Size < sizeof(magic)) {
        return false;
    }
    for (std::size_t offset = 0; offset + sizeof(magic) <= Size; ++offset) {
        bool match = true;
        for (std::size_t index = 0; index < sizeof(magic); ++index) {
            if (data[offset + index] != magic[index]) {
                match = false;
                break;
            }
        }
        if (match) {
            return true;
        }
    }
    return false;
}

} // namespace

TEST_CASE("debug_line_shaders_embed_dxbc_and_spirv") {
    using namespace hbn::render::shaders;

    CHECK(kDebugLineVertexDxbcSize > 16);
    CHECK(kDebugLineFragmentDxbcSize > 16);
    CHECK(kDebugLineVertexSpirvSize > 16);
    CHECK(kDebugLineFragmentSpirvSize > 16);

    CHECK(kDebugLineVertexDxbc[0] == 'V');
    CHECK(kDebugLineVertexDxbc[1] == 'S');
    CHECK(kDebugLineVertexDxbc[2] == 'H');
    CHECK(kDebugLineFragmentDxbc[0] == 'F');
    CHECK(kDebugLineFragmentDxbc[1] == 'S');
    CHECK(kDebugLineFragmentDxbc[2] == 'H');
    CHECK(containsDxbc(kDebugLineVertexDxbc));
    CHECK(containsDxbc(kDebugLineFragmentDxbc));
    CHECK(containsSpirvMagic(kDebugLineVertexSpirv));
    CHECK(containsSpirvMagic(kDebugLineFragmentSpirv));
}
