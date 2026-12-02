#include "screenshot_compare.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <limits>
#include <memory>
#include <string>
#include <vector>

#if defined(HBN_TEST_SCREENSHOT_TOLERANCE)
#include <bimg/bimg.h>
#include <bimg/decode.h>
#include <bx/allocator.h>
#include <bx/error.h>
#endif

namespace hbn::test {

namespace {

bool readFileBytes(const std::string& path, std::vector<unsigned char>& bytes, std::string* error) {
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        if (error != nullptr) {
            *error = "could not open file: " + path;
        }
        return false;
    }
    file.seekg(0, std::ios::end);
    const std::streamoff size = file.tellg();
    if (size < 0) {
        if (error != nullptr) {
            *error = "could not determine file size: " + path;
        }
        return false;
    }
    file.seekg(0, std::ios::beg);
    bytes.resize(static_cast<std::size_t>(size));
    if (size > 0) {
        file.read(reinterpret_cast<char*>(bytes.data()), size);
        if (!file) {
            if (error != nullptr) {
                *error = "could not read file: " + path;
            }
            return false;
        }
    }
    return true;
}

bool compareExact(const std::vector<unsigned char>& actual,
                  const std::vector<unsigned char>& golden, GoldenCompareResult* result,
                  std::string* error) {
    if (result != nullptr) {
        *result = GoldenCompareResult{};
    }
    if (actual.size() != golden.size()) {
        if (error != nullptr) {
            *error = "golden screenshot size mismatch: actual=" + std::to_string(actual.size()) +
                     " golden=" + std::to_string(golden.size());
        }
        return false;
    }
    for (std::size_t index = 0; index < actual.size(); ++index) {
        if (actual[index] != golden[index]) {
            if (error != nullptr) {
                *error = "golden screenshot byte mismatch at offset " + std::to_string(index);
            }
            return false;
        }
    }
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

#if defined(HBN_TEST_SCREENSHOT_TOLERANCE)
struct ImageContainerDeleter {
    void operator()(bimg::ImageContainer* image) const noexcept {
        if (image != nullptr) {
            bimg::imageFree(image);
        }
    }
};

bool parseImage(const std::vector<unsigned char>& bytes, bx::AllocatorI* allocator,
                std::unique_ptr<bimg::ImageContainer, ImageContainerDeleter>& image,
                std::string* error) {
    if (bytes.empty() || bytes.size() > std::numeric_limits<std::uint32_t>::max()) {
        if (error != nullptr) {
            *error = "golden screenshot has an unsupported size";
        }
        return false;
    }
    bx::Error parseError;
    image.reset(bimg::imageParse(allocator, bytes.data(), static_cast<std::uint32_t>(bytes.size()),
                                 bimg::TextureFormat::RGBA8, &parseError));
    if (!image) {
        if (error != nullptr) {
            *error = "could not decode golden screenshot";
        }
        return false;
    }
    if (image->m_format != bimg::TextureFormat::RGBA8) {
        if (error != nullptr) {
            *error = "golden screenshot did not decode to RGBA8";
        }
        return false;
    }
    return true;
}

bool compareWithTolerance(const std::string& actualPath, const std::string& goldenPath,
                          const GoldenCompareOptions& options, GoldenCompareResult* result,
                          std::string* error) {
    std::vector<unsigned char> actualBytes;
    std::vector<unsigned char> goldenBytes;
    if (!readFileBytes(actualPath, actualBytes, error) ||
        !readFileBytes(goldenPath, goldenBytes, error)) {
        return false;
    }

    bx::DefaultAllocator allocator;
    std::unique_ptr<bimg::ImageContainer, ImageContainerDeleter> actualImage;
    std::unique_ptr<bimg::ImageContainer, ImageContainerDeleter> goldenImage;
    if (!parseImage(actualBytes, &allocator, actualImage, error) ||
        !parseImage(goldenBytes, &allocator, goldenImage, error)) {
        return false;
    }
    if (actualImage->m_width != goldenImage->m_width ||
        actualImage->m_height != goldenImage->m_height) {
        if (error != nullptr) {
            *error = "golden screenshot dimension mismatch: actual=" +
                     std::to_string(actualImage->m_width) + "x" +
                     std::to_string(actualImage->m_height) +
                     " golden=" + std::to_string(goldenImage->m_width) + "x" +
                     std::to_string(goldenImage->m_height);
        }
        return false;
    }
    if (actualImage->m_width == 0 || actualImage->m_height == 0) {
        if (error != nullptr) {
            *error = "golden screenshot has an empty image";
        }
        return false;
    }

    const std::uint64_t pixelCount64 =
        static_cast<std::uint64_t>(actualImage->m_width) * actualImage->m_height;
    if (actualImage->m_data == nullptr || goldenImage->m_data == nullptr ||
        pixelCount64 > std::numeric_limits<std::uint32_t>::max() / 4 ||
        actualImage->m_size < pixelCount64 * 4 || goldenImage->m_size < pixelCount64 * 4) {
        if (error != nullptr) {
            *error = "golden screenshot has an invalid pixel size";
        }
        return false;
    }

    const auto pixelCount = static_cast<std::size_t>(pixelCount64);
    const auto* actualPixels = static_cast<const unsigned char*>(actualImage->m_data);
    const auto* goldenPixels = static_cast<const unsigned char*>(goldenImage->m_data);
    GoldenCompareResult localResult;
    localResult.totalPixels = pixelCount;

    for (std::uint32_t y = 0; y < actualImage->m_height; ++y) {
        for (std::uint32_t x = 0; x < actualImage->m_width; ++x) {
            const std::size_t offset = (static_cast<std::size_t>(y) * actualImage->m_width + x) * 4;
            int pixelMaxDelta = 0;
            for (std::size_t channel = 0; channel < 4; ++channel) {
                const int actualValue = static_cast<int>(actualPixels[offset + channel]);
                const int goldenValue = static_cast<int>(goldenPixels[offset + channel]);
                pixelMaxDelta = std::max(pixelMaxDelta, std::abs(actualValue - goldenValue));
            }
            localResult.maxChannelDelta = std::max(localResult.maxChannelDelta, pixelMaxDelta);
            if (pixelMaxDelta > options.maxChannelDelta) {
                if (localResult.diffPixels == 0) {
                    localResult.firstDiffX = static_cast<int>(x);
                    localResult.firstDiffY = static_cast<int>(y);
                    for (std::size_t channel = 0; channel < 4; ++channel) {
                        localResult.firstDiffActual[channel] = actualPixels[offset + channel];
                        localResult.firstDiffGolden[channel] = goldenPixels[offset + channel];
                    }
                }
                ++localResult.diffPixels;
            }
        }
    }

    const double allowedPixels = options.maxDiffPercent * 0.01 * static_cast<double>(pixelCount);
    const auto allowedDiffPixels = static_cast<std::size_t>(std::floor(allowedPixels));
    if (result != nullptr) {
        *result = localResult;
    }
    if (localResult.diffPixels > allowedDiffPixels) {
        if (error != nullptr) {
            *error = "golden screenshot mismatch: diff_pixels=" +
                     std::to_string(localResult.diffPixels) +
                     " allowed=" + std::to_string(allowedDiffPixels) +
                     " max_channel_delta=" + std::to_string(localResult.maxChannelDelta);
            if (localResult.firstDiffX >= 0) {
                *error += " first=(" + std::to_string(localResult.firstDiffX) + "," +
                          std::to_string(localResult.firstDiffY) + ") actual=(" +
                          std::to_string(localResult.firstDiffActual[0]) + "," +
                          std::to_string(localResult.firstDiffActual[1]) + "," +
                          std::to_string(localResult.firstDiffActual[2]) + "," +
                          std::to_string(localResult.firstDiffActual[3]) + ") golden=(" +
                          std::to_string(localResult.firstDiffGolden[0]) + "," +
                          std::to_string(localResult.firstDiffGolden[1]) + "," +
                          std::to_string(localResult.firstDiffGolden[2]) + "," +
                          std::to_string(localResult.firstDiffGolden[3]) + ")";
            }
        }
        return false;
    }
    if (error != nullptr) {
        error->clear();
    }
    return true;
}
#endif

} // namespace

bool applyGoldenCompareArg(const char* arg, GoldenCompareOptions& options, bool& matched,
                           std::string* error) {
    matched = false;
    if (arg == nullptr) {
        return true;
    }

    constexpr char kTolerancePrefix[] = "--golden-tolerance=";
    constexpr char kMaxDiffPercentPrefix[] = "--golden-max-diff-percent=";
    if (std::strncmp(arg, kTolerancePrefix, sizeof(kTolerancePrefix) - 1) == 0) {
        matched = true;
        char* end = nullptr;
        const long value = std::strtol(arg + sizeof(kTolerancePrefix) - 1, &end, 10);
        if (end == arg + sizeof(kTolerancePrefix) - 1 || *end != '\0' || value < 0 || value > 255) {
            if (error != nullptr) {
                *error = "--golden-tolerance must be an integer between 0 and 255";
            }
            return false;
        }
        options.maxChannelDelta = static_cast<int>(value);
        return true;
    }
    if (std::strncmp(arg, kMaxDiffPercentPrefix, sizeof(kMaxDiffPercentPrefix) - 1) == 0) {
        matched = true;
        char* end = nullptr;
        const double value = std::strtod(arg + sizeof(kMaxDiffPercentPrefix) - 1, &end);
        if (end == arg + sizeof(kMaxDiffPercentPrefix) - 1 || *end != '\0' ||
            !std::isfinite(value) || value < 0.0 || value > 100.0) {
            if (error != nullptr) {
                *error = "--golden-max-diff-percent must be a number between 0 and 100";
            }
            return false;
        }
        options.maxDiffPercent = value;
        return true;
    }
    return true;
}

bool compareGoldenScreenshot(const std::string& actualPath, const std::string& goldenPath,
                             const GoldenCompareOptions& options, GoldenCompareResult* result,
                             std::string* error) {
    if (!options.enabled()) {
        std::vector<unsigned char> actual;
        std::vector<unsigned char> golden;
        if (!readFileBytes(actualPath, actual, error) ||
            !readFileBytes(goldenPath, golden, error)) {
            return false;
        }
        return compareExact(actual, golden, result, error);
    }

#if defined(HBN_TEST_SCREENSHOT_TOLERANCE)
    return compareWithTolerance(actualPath, goldenPath, options, result, error);
#else
    if (error != nullptr) {
        *error = "golden screenshot tolerance is not available in this build";
    }
    return false;
#endif
}

} // namespace hbn::test
