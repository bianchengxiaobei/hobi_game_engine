#include "commands.hpp"

#include <hbn/editor/editor_project.hpp>

#include <cstdio>
#include <filesystem>
#include <string>
#include <string_view>

namespace hbn::editor {

bool ProjectConfig::load(std::string_view, std::string* error) {
    if (error != nullptr) {
        *error = "project loading is not used by the input doctor test";
    }
    return false;
}

std::string ProjectConfig::resolve(std::string_view path) const { return std::string(path); }

} // namespace hbn::editor

namespace hobi::cli {

bool findProjectFile(const Options&, std::filesystem::path&, Response& error) {
    error = failure("input", "project_not_found", "no project in input doctor test",
                    static_cast<int>(ExitCode::NotFound));
    return false;
}

} // namespace hobi::cli

int main() {
    hobi::cli::Options options;
    options.positionals = {"input", "doctor"};
    const hobi::cli::Response response = hobi::cli::runInput(options);

    const hobi::cli::JsonValue* result = response.json.Find("result");
    const hobi::cli::JsonValue* insys = result != nullptr ? result->Find("insys") : nullptr;
    const hobi::cli::JsonValue* error = response.json.Find("error");
    const hobi::cli::JsonValue* code = error != nullptr ? error->Find("code") : nullptr;
    if (response.ok || response.exitCode != static_cast<int>(hobi::cli::ExitCode::Environment) ||
        code == nullptr || code->string_value != "environment_unavailable" || insys == nullptr ||
        insys->bool_value) {
        std::fprintf(stderr, "cli input doctor stub: unexpected response\n");
        return 1;
    }

    std::puts("cli input doctor stub: ok");
    return 0;
}
