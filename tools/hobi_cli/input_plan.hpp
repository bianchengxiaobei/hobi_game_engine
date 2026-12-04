#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace hobi::cli {

struct InputPlanLine {
    std::uint64_t frame = 0;
    std::uint32_t player = 0;
    std::string action;
    bool hasButton = false;
    bool button = false;
    bool hasValue = false;
    float value = 0.0f;
    bool hasAxis = false;
    float axisX = 0.0f;
    float axisY = 0.0f;
    std::size_t sourceLine = 0;
};

struct InputPlan {
    std::vector<InputPlanLine> lines;
    std::vector<std::string> warnings;
    std::size_t lineCount = 0;
};

bool parseInputPlanFile(const std::filesystem::path& path, InputPlan& plan,
                        std::string* error = nullptr);

} // namespace hobi::cli
