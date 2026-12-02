#include <hbn/editor/editor_pack_panel.hpp>

#include <hbn/platform/platform.hpp>

#include <memory>

#include <utility>
#include <vector>

namespace hbn::editor {
namespace {

EditorPackProcessResult runProcess(const std::string& command) {
    EditorPackProcessResult result;
    std::unique_ptr<hbn::platform::IProcess> process = hbn::platform::createProcess();
    if (!process) {
        result.started = false;
        result.output = "platform process service is unavailable\n";
        return result;
    }
    hbn::platform::ProcessDesc desc;
    desc.commandLine = command;
    const hbn::Result<hbn::platform::ProcessOutput> captured = process->runCapture(desc);
    if (!captured) {
        result.started = false;
        result.output = captured.error() + "\n";
        return result;
    }
    result.exitCode = captured.value().exitCode;
    result.output = captured.value().output;
    return result;
}
bool hasUnsupportedCharacter(const std::string& value) {
    return value.find_first_of("\"\r\n") != std::string::npos;
}

void setError(std::string* error, const std::string& message) {
    if (error != nullptr) {
        *error = message;
    }
}

} // namespace

EditorPackPanel::EditorPackPanel(EditorConsole& console, EditorPackConfig config)
    : console_(&console), config_(std::move(config)) {}

EditorPackPanel::EditorPackPanel(EditorConsole& console, EditorPackConfig config,
                                 EditorPackRunner runner)
    : console_(&console), config_(std::move(config)), runner_(std::move(runner)) {}

bool EditorPackPanel::configured() const noexcept {
    return !config_.packagerPath.empty() && !config_.gamePath.empty() &&
           !config_.assetsRoot.empty() && !config_.outputDirectory.empty() &&
           !config_.package.empty();
}

void EditorPackPanel::setOutputDirectory(std::string directory) {
    config_.outputDirectory = std::move(directory);
}

const EditorPackConfig& EditorPackPanel::config() const noexcept { return config_; }

const EditorPackResult& EditorPackPanel::lastResult() const noexcept { return lastResult_; }

std::string EditorPackPanel::quoteArgument(std::string_view value) {
    std::string quoted = "\"";
    for (const char character : value) {
        if (character == '"') {
            quoted += "\\\"";
        } else {
            quoted.push_back(character);
        }
    }
    quoted.push_back('"');
    return quoted;
}

std::string EditorPackPanel::commandLine() const {
    if (config_.packagerPath.empty()) {
        return {};
    }
    std::vector<std::string> arguments;
    arguments.push_back(quoteArgument(config_.packagerPath));
    arguments.push_back(quoteArgument("--game=" + config_.gamePath));
    arguments.push_back(quoteArgument("--assets=" + config_.assetsRoot));
    arguments.push_back(quoteArgument("--output=" + config_.outputDirectory));
    arguments.push_back(quoteArgument("--package=" + config_.package));
    arguments.push_back(quoteArgument("--package-version=" + config_.version));
    if (!config_.scriptAssembly.empty()) {
        arguments.push_back(quoteArgument("--script-assembly=" + config_.scriptAssembly));
        arguments.push_back(
            quoteArgument("--script-runtime-config=" + config_.scriptRuntimeConfig));
        arguments.push_back(quoteArgument("--script-bootstrap=" + config_.scriptBootstrap));
        if (!config_.scriptClass.empty()) {
            arguments.push_back(quoteArgument("--script-class=" + config_.scriptClass));
        }
    }
    if (config_.force) {
        arguments.emplace_back("--force");
    }
    std::string command;
    for (const std::string& argument : arguments) {
        if (!command.empty()) {
            command.push_back(' ');
        }
        command += argument;
    }
    return command;
}

bool EditorPackPanel::package(std::string* error) {
    lastResult_ = {};
    if (!configured()) {
        const std::string message =
            "packaging is not configured; set --packager, --game-exe, --assets-root, "
            "--package, and --package-output";
        setError(error, message);
        console_->append(EditorLogSeverity::Error, message);
        return false;
    }
    const int scriptInputs = static_cast<int>(!config_.scriptAssembly.empty()) +
                             static_cast<int>(!config_.scriptRuntimeConfig.empty()) +
                             static_cast<int>(!config_.scriptBootstrap.empty());
    if (scriptInputs != 0 && scriptInputs != 3) {
        const std::string message =
            "script packaging requires --script-assembly, --script-runtime-config, and "
            "--script-bootstrap";
        setError(error, message);
        console_->append(EditorLogSeverity::Error, message);
        return false;
    }
    if (!config_.scriptClass.empty() && scriptInputs == 0) {
        const std::string message = "--script-class requires the three script inputs";
        setError(error, message);
        console_->append(EditorLogSeverity::Error, message);
        return false;
    }
    for (const std::string* value :
         {&config_.packagerPath, &config_.gamePath, &config_.assetsRoot, &config_.outputDirectory,
          &config_.package, &config_.version, &config_.scriptAssembly, &config_.scriptRuntimeConfig,
          &config_.scriptBootstrap, &config_.scriptClass}) {
        if (hasUnsupportedCharacter(*value)) {
            const std::string message = "packaging paths must not contain quotes or newlines";
            setError(error, message);
            console_->append(EditorLogSeverity::Error, message);
            return false;
        }
    }

    const std::string command = commandLine();
    console_->append(EditorLogSeverity::Info,
                     "packaging " + config_.package + " -> " + config_.outputDirectory);
    const EditorPackProcessResult process = runner_ ? runner_(command) : runProcess(command);
    lastResult_.exitCode = process.exitCode;
    lastResult_.output = process.output;
    if (!process.output.empty()) {
        console_->appendOutput(process.output);
    }
    if (!process.started) {
        lastResult_.error = "failed to start packager: " + config_.packagerPath;
    } else if (process.exitCode != 0) {
        lastResult_.error = "packager exited with code " + std::to_string(process.exitCode);
    }
    if (!lastResult_.error.empty()) {
        console_->append(EditorLogSeverity::Error, lastResult_.error);
        setError(error, lastResult_.error);
        return false;
    }
    lastResult_.success = true;
    console_->append(EditorLogSeverity::Info, "package succeeded: " + config_.outputDirectory);
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

} // namespace hbn::editor
