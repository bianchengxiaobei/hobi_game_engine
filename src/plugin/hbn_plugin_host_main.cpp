#include <hbn/plugin/sandbox_host_process.hpp>

#include <cstddef>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

namespace {

std::string wideToUtf8(const wchar_t* text) {
    if (text == nullptr) {
        return {};
    }
    const int bytes = WideCharToMultiByte(CP_UTF8, 0, text, -1, nullptr, 0, nullptr, nullptr);
    if (bytes <= 1) {
        return {};
    }
    std::string output(static_cast<std::size_t>(bytes - 1), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text, -1, output.data(), bytes, nullptr, nullptr);
    return output;
}

} // namespace

int wmain(int argc, wchar_t** argv) {
    std::vector<std::string> arguments;
    arguments.reserve(argc > 1 ? static_cast<std::size_t>(argc - 1) : 0);
    for (int index = 1; index < argc; ++index) {
        arguments.push_back(wideToUtf8(argv[index]));
        if (arguments.back().empty()) {
            return 20;
        }
    }

    std::vector<std::string_view> views;
    views.reserve(arguments.size());
    for (const std::string& argument : arguments) {
        views.push_back(argument);
    }
    return hbn::plugin::sandbox::runSandboxHostProcessCommandLine(
        std::span<const std::string_view>(views));
}
