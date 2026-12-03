#pragma once

#include <hbn/core/math.hpp>

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace hbn::scene {

struct SpriteAlphaContourOptions {
    std::uint8_t alphaThreshold = 128;
    float simplificationTolerance = 0.5F;
    std::size_t maxPoints = 256;
    std::size_t componentIndex = 0;
};

struct SpriteAlphaContourInfo {
    std::size_t pixelCount = 0;
    std::size_t componentCount = 0;
    std::size_t selectedComponent = 0;
    bool ignoredAdditionalComponents = false;
};

[[nodiscard]] bool extractSpriteAlphaContour(const std::vector<std::uint8_t>& rgba,
                                             std::uint32_t width, std::uint32_t height, Vec4 rect,
                                             const SpriteAlphaContourOptions& options,
                                             std::vector<Vec2>& points,
                                             SpriteAlphaContourInfo* info = nullptr,
                                             std::string* error = nullptr);

} // namespace hbn::scene
