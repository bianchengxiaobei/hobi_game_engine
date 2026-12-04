#include <hbn/editor/editor_hlod_bake_panel.hpp>

#include <hbn/platform/platform.hpp>

#include <charconv>
#include <memory>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace hbn::editor {
namespace {

EditorHlodBakeProcessResult runProcess(const std::string& command) {
    EditorHlodBakeProcessResult result;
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

EditorHlodBakeResult makeResult(const EditorHlodBakeConfig& config,
                                EditorHlodBakeProcessResult process) {
    EditorHlodBakeResult result;
    result.exitCode = process.exitCode;
    result.output = std::move(process.output);
    if (!process.started) {
        result.error = "failed to start world bake: " + config.worldBakePath;
        return result;
    }
    if (process.exitCode != 0) {
        result.error = "world bake exited with code " + std::to_string(process.exitCode);
        return result;
    }

    const std::size_t baked = result.output.find("baked ");
    if (baked != std::string::npos) {
        const char* const begin = result.output.data() + baked + 6;
        const char* const end = result.output.data() + result.output.size();
        unsigned long long entities = 0;
        unsigned long long cells = 0;
        const auto parsedEntities = std::from_chars(begin, end, entities);
        constexpr std::string_view kEntitiesInto = " entities into ";
        if (parsedEntities.ec == std::errc() &&
            static_cast<std::size_t>(end - parsedEntities.ptr) >= kEntitiesInto.size() &&
            std::string_view(parsedEntities.ptr, kEntitiesInto.size()) == kEntitiesInto) {
            const auto parsedCells =
                std::from_chars(parsedEntities.ptr + kEntitiesInto.size(), end, cells);
            if (parsedCells.ec == std::errc()) {
                result.entities = static_cast<std::size_t>(entities);
                result.cells = static_cast<std::size_t>(cells);
            }
        }
    }
    const std::size_t manifest = result.output.find("manifest: ");
    if (manifest != std::string::npos) {
        const std::size_t begin = manifest + 10;
        const std::size_t end = result.output.find_first_of("\r\n", begin);
        result.manifestPath = result.output.substr(begin, end - begin);
    }
    result.success = true;
    return result;
}

} // namespace

EditorHlodBakePanel::EditorHlodBakePanel(EditorConsole& console, EditorHlodBakeConfig config)
    : console_(&console), config_(std::move(config)) {}

EditorHlodBakePanel::EditorHlodBakePanel(EditorConsole& console, EditorHlodBakeConfig config,
                                         EditorHlodBakeRunner runner)
    : console_(&console), config_(std::move(config)), runner_(std::move(runner)) {}

EditorHlodBakePanel::~EditorHlodBakePanel() {
    if (worker_.joinable()) {
        worker_.join();
    }
}

bool EditorHlodBakePanel::configured() const noexcept {
    if (config_.worldBakePath.empty() || config_.scenePath.empty() ||
        config_.outputDirectory.empty() || config_.name.empty() || config_.gridX == 0 ||
        config_.gridZ == 0 || static_cast<std::uint64_t>(config_.gridX) * config_.gridZ > 65535 ||
        !(config_.cellSize > 0.0f)) {
        return false;
    }
    return true;
}

std::string EditorHlodBakePanel::quoteArgument(const std::string_view value) {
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

std::string EditorHlodBakePanel::commandLine() const {
    if (config_.worldBakePath.empty()) {
        return {};
    }
    std::vector<std::string> arguments;
    arguments.push_back(quoteArgument(config_.worldBakePath));
    arguments.push_back("--partition");
    arguments.push_back(quoteArgument("--scene=" + config_.scenePath));
    arguments.push_back(quoteArgument("--output=" + config_.outputDirectory));
    arguments.push_back(quoteArgument("--name=" + config_.name));
    arguments.push_back(quoteArgument("--prefix=" + config_.prefix));
    arguments.push_back(quoteArgument("--cell-size=" + std::to_string(config_.cellSize)));
    arguments.push_back(quoteArgument("--grid=" + std::to_string(config_.gridX) + "," +
                                      std::to_string(config_.gridZ)));
    if (config_.bakeHlod) {
        arguments.emplace_back("--hlod");
    }
    if (!config_.hlodMeshDir.empty()) {
        arguments.push_back(quoteArgument("--hlod-mesh-dir=" + config_.hlodMeshDir));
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

bool EditorHlodBakePanel::start(std::string* error) {
    if (running_.load()) {
        setError(error, "HLOD bake is already running");
        return false;
    }
    if (completed_.load()) {
        (void)poll();
    }
    lastResult_ = {};
    if (!configured()) {
        const std::string message =
            "HLOD bake is not configured; set world bake, scene, output, name, grid, and cell size";
        setError(error, message);
        console_->append(EditorLogSeverity::Error, message);
        return false;
    }
    for (const std::string* value :
         {&config_.worldBakePath, &config_.scenePath, &config_.outputDirectory, &config_.name,
          &config_.prefix, &config_.hlodMeshDir}) {
        if (hasUnsupportedCharacter(*value)) {
            const std::string message = "HLOD bake paths must not contain quotes or newlines";
            setError(error, message);
            console_->append(EditorLogSeverity::Error, message);
            return false;
        }
    }

    const std::string command = commandLine();
    const EditorHlodBakeConfig config = config_;
    const EditorHlodBakeRunner runner = runner_;
    console_->append(EditorLogSeverity::Info,
                     "HLOD bake " + config_.scenePath + " -> " + config_.outputDirectory);
    running_.store(true);
    completed_.store(false);
    worker_ = std::thread([this, command, config, runner]() {
        EditorHlodBakeProcessResult process = runner ? runner(command) : runProcess(command);
        EditorHlodBakeResult result = makeResult(config, std::move(process));
        {
            std::lock_guard<std::mutex> lock(mutex_);
            completedResult_ = std::move(result);
        }
        running_.store(false);
        completed_.store(true);
    });
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool EditorHlodBakePanel::poll() {
    if (!completed_.load()) {
        return false;
    }
    if (worker_.joinable()) {
        worker_.join();
    }
    EditorHlodBakeResult result;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        result = std::move(completedResult_);
        completedResult_ = {};
    }
    completed_.store(false);
    publish(std::move(result));
    return true;
}

void EditorHlodBakePanel::publish(EditorHlodBakeResult result) {
    lastResult_ = std::move(result);
    if (!lastResult_.output.empty()) {
        console_->appendOutput(lastResult_.output);
    }
    if (!lastResult_.error.empty()) {
        console_->append(EditorLogSeverity::Error, lastResult_.error);
        return;
    }
    std::string message = "HLOD bake succeeded: " + std::to_string(lastResult_.entities) +
                          " entities, " + std::to_string(lastResult_.cells) + " cells";
    if (!lastResult_.manifestPath.empty()) {
        message += ", manifest " + lastResult_.manifestPath;
    }
    console_->append(EditorLogSeverity::Info, message);
}

float EditorHlodBakePanel::progress() const noexcept { return running_.load() ? 0.0f : 1.0f; }

} // namespace hbn::editor
