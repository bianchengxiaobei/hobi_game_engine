#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

namespace hbn::anim_compress {

struct CompressSettings {
    float epsilon = 1.0e-3f;
    std::size_t chunkBytes = 16 * 1024;
    bool verify = true;
    bool adaptiveEpsilon = true;
    float adaptiveEpsilonStep = 0.9f;
    std::uint32_t maxAdaptiveAttempts = 4;
};

struct CompressReport {
    std::uint64_t sourceHash = 0;
    std::size_t sourceBytes = 0;
    std::size_t payloadBytes = 0;
    std::size_t originalKeys = 0;
    std::size_t reducedKeys = 0;
    std::size_t chunkCount = 1;
    float maxError = 0.0f;
    float epsilon = 0.0f;
    float requestedEpsilon = 0.0f;
    std::uint32_t attempts = 1;
};

struct AbhInfo {
    std::uint64_t sourceHash = 0;
    std::uint64_t payloadHash = 0;
    std::size_t sourceBytes = 0;
    std::size_t payloadBytes = 0;
    std::size_t originalKeys = 0;
    std::size_t reducedKeys = 0;
    std::size_t chunkCount = 1;
    float epsilon = 0.0f;
};

bool compressFile(const std::string& input, const std::string& output,
                  const CompressSettings& settings, CompressReport& report, std::string& error);

bool decompressFile(const std::string& input, const std::string& output, CompressReport& report,
                    std::string& error);

bool readInfo(const std::string& input, AbhInfo& info, std::string& error);

} // namespace hbn::anim_compress
