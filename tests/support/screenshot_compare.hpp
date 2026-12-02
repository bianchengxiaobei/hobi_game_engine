#ifndef HBN_TEST_SCREENSHOT_COMPARE_HPP
#define HBN_TEST_SCREENSHOT_COMPARE_HPP

#include <cstddef>
#include <string>

namespace hbn::test {

struct GoldenCompareOptions {
    int maxChannelDelta = 0;
    double maxDiffPercent = 0.0;

    bool enabled() const noexcept { return maxChannelDelta > 0 || maxDiffPercent > 0.0; }
};

struct GoldenCompareResult {
    std::size_t totalPixels = 0;
    std::size_t diffPixels = 0;
    int maxChannelDelta = 0;
    int firstDiffX = -1;
    int firstDiffY = -1;
    unsigned char firstDiffActual[4]{};
    unsigned char firstDiffGolden[4]{};
};

bool applyGoldenCompareArg(const char* arg, GoldenCompareOptions& options, bool& matched,
                           std::string* error);

bool compareGoldenScreenshot(const std::string& actualPath, const std::string& goldenPath,
                             const GoldenCompareOptions& options, GoldenCompareResult* result,
                             std::string* error);

} // namespace hbn::test

#endif
