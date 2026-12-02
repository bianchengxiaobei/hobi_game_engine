#include <hbn/editor/script_build_panel.hpp>

#include <hbn/script_csharp/script_service.hpp>

#include <cstddef>
#include <fstream>
#include <iterator>
#include <utility>
#include <vector>

namespace hbn::editor {
namespace {

std::vector<std::byte> readAssembly(const std::string& path, std::string* error) {
    std::ifstream input(path, std::ios::binary);
    if (!input) {
        if (error != nullptr) {
            *error = "could not read compiled script assembly: " + path;
        }
        return {};
    }
    std::vector<char> chars;
    chars.assign(std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>());
    std::vector<std::byte> bytes(chars.size());
    for (std::size_t index = 0; index < chars.size(); ++index) {
        bytes[index] = static_cast<std::byte>(chars[index]);
    }
    return bytes;
}

void setError(std::string* error, const std::string& message) {
    if (error != nullptr) {
        *error = message;
    }
}

} // namespace

ScriptBuildPanel::ScriptBuildPanel(EditorConsole& console, hbn::script::ScriptService& service,
                                   hbn::script::ScriptCompileConfig config)
    : console_(&console), service_(&service), config_(std::move(config)), controller_(service) {}

bool ScriptBuildPanel::compile(std::string* error) {
    lastBuild_ = {};
    std::string buildError;
    const bool built = compiler_.build(config_, lastBuild_, &buildError);
    if (!lastBuild_.output.empty()) {
        console_->appendOutput(lastBuild_.output);
    }
    if (!built) {
        console_->append(EditorLogSeverity::Error, buildError);
        setError(error, buildError);
        return false;
    }

    const std::vector<std::byte> assembly = readAssembly(lastBuild_.assemblyPath, &buildError);
    if (assembly.empty()) {
        console_->append(EditorLogSeverity::Error, buildError);
        setError(error, buildError);
        return false;
    }

    std::string reloadError;
    if (!service_->reloadProject(assembly, &reloadError)) {
        console_->append(EditorLogSeverity::Error, reloadError);
        setError(error, reloadError);
        return false;
    }

    console_->append(EditorLogSeverity::Info, "script build succeeded: " + lastBuild_.assemblyPath);
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool ScriptBuildPanel::startWatch(const hbn::script::ScriptHotReloadConfig& config,
                                  std::string* error) {
    config_ = config.compile;
    if (!controller_.start(config, error)) {
        console_->append(EditorLogSeverity::Error,
                         error != nullptr ? *error : "script watch failed");
        return false;
    }
    console_->append(EditorLogSeverity::Info, "script watch started: " + config_.projectPath);
    return true;
}

void ScriptBuildPanel::stopWatch() {
    controller_.stop();
    console_->append(EditorLogSeverity::Info, "script watch stopped");
}

bool ScriptBuildPanel::poll(std::string* error) {
    if (!controller_.poll(error)) {
        return false;
    }
    const hbn::script::ScriptHotReloadStatus& current = controller_.status();
    if (!current.output.empty()) {
        console_->appendOutput(current.output);
    }
    if (current.lastBuildSucceeded) {
        console_->append(EditorLogSeverity::Info,
                         "script reload succeeded: " + current.assemblyPath);
    } else {
        console_->append(EditorLogSeverity::Error, current.error);
    }
    return true;
}

bool ScriptBuildPanel::watching() const noexcept { return controller_.status().watching; }

const hbn::script::ScriptCompileResult& ScriptBuildPanel::lastBuild() const noexcept {
    return lastBuild_;
}

const hbn::script::ScriptHotReloadStatus& ScriptBuildPanel::status() const noexcept {
    return controller_.status();
}

} // namespace hbn::editor
