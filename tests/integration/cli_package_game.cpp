#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>

namespace {

namespace fs = std::filesystem;

bool startsWith(const std::string_view value, const std::string_view prefix) {
    return value.starts_with(prefix);
}

} // namespace

int main(int argc, char** argv) {
    fs::path scene;
    fs::path screenshot;
    fs::path report;
    fs::path inputPlan;
    fs::path inputReport;
    fs::path inputTrace;
    std::string language;
    std::string defaultLocale;
    bool strictPlan = false;
    int frames = 0;
    for (int index = 1; index < argc; ++index) {
        const std::string_view argument(argv[index] != nullptr ? argv[index] : "");
        if (startsWith(argument, "--scene=")) {
            scene = std::string(argument.substr(8));
        } else if (startsWith(argument, "--screenshot=")) {
            screenshot = std::string(argument.substr(13));
        } else if (startsWith(argument, "--report-json=")) {
            report = std::string(argument.substr(14));
        } else if (startsWith(argument, "--input-plan=")) {
            inputPlan = std::string(argument.substr(13));
        } else if (startsWith(argument, "--input-report=")) {
            inputReport = std::string(argument.substr(15));
        } else if (startsWith(argument, "--input-trace=")) {
            inputTrace = std::string(argument.substr(14));
        } else if (argument == "--strict-plan") {
            strictPlan = true;
        } else if (startsWith(argument, "--frames=")) {
            frames = std::stoi(std::string(argument.substr(9)));
        } else if (startsWith(argument, "--language=")) {
            language = std::string(argument.substr(11));
        } else if (startsWith(argument, "--default-locale=")) {
            defaultLocale = std::string(argument.substr(17));
        }
    }

    (void)strictPlan;
    std::error_code error;
    if (!scene.empty() && !fs::is_regular_file(scene, error)) {
        return 1;
    }
    if (!inputPlan.empty() && !fs::is_regular_file(inputPlan, error)) {
        return 1;
    }
    if (!screenshot.empty()) {
        if (!screenshot.parent_path().empty()) {
            fs::create_directories(screenshot.parent_path(), error);
            if (error) {
                return 1;
            }
        }
        std::ofstream stream(screenshot, std::ios::binary | std::ios::trunc);
        stream << "fake-png";
        if (!stream) {
            return 1;
        }
    }
    if (!report.empty()) {
        if (!report.parent_path().empty()) {
            fs::create_directories(report.parent_path(), error);
            if (error) {
                return 1;
            }
        }
        std::ofstream stream(report, std::ios::binary | std::ios::trunc);
        stream << "{\"schema\":1,\"frames\":" << frames << ",\"language\":\"" << language
               << "\",\"defaultLocale\":\"" << defaultLocale << "\",\"errors\":[]}\n";
        if (!stream) {
            return 1;
        }
    }
    if (!inputPlan.empty() && !inputReport.empty()) {
        if (!inputReport.parent_path().empty()) {
            fs::create_directories(inputReport.parent_path(), error);
            if (error) {
                return 1;
            }
        }
        std::ofstream stream(inputReport, std::ios::binary | std::ios::trunc);
        stream << "{\"schema\":1,\"input\":{\"available\":true,\"planLines\":1,"
                  "\"appliedLines\":1,\"frames\":"
               << frames << ",\"actions\":[],\"warnings\":[]}}\n";
        if (!stream) {
            return 1;
        }
    }
    if (!inputPlan.empty() && !inputTrace.empty()) {
        if (!inputTrace.parent_path().empty()) {
            fs::create_directories(inputTrace.parent_path(), error);
            if (error) {
                return 1;
            }
        }
        std::ofstream stream(inputTrace, std::ios::binary | std::ios::trunc);
        for (int frame = 0; frame < frames; ++frame) {
            stream << "{\"frame\": " << frame << ", \"actions\": []}\n";
        }
        if (!stream) {
            return 1;
        }
    }
    return 0;
}
