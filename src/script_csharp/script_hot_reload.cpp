#include <hbn/script_csharp/script_hot_reload.hpp>

#include <hbn/script_csharp/script_file_watcher.hpp>
#include <hbn/script_csharp/script_service.hpp>

#include <chrono>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <utility>
#include <vector>

namespace hbn::script {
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

struct ScriptHotReloadController::Impl {
    explicit Impl(ScriptService& scriptService) : service(&scriptService) {}

    ScriptService* service = nullptr;
    ScriptHotReloadConfig config;
    ScriptFileWatcher watcher;
    ScriptCompiler compiler;
    ScriptHotReloadStatus status;
    std::chrono::steady_clock::time_point lastPoll{};
};

ScriptHotReloadController::ScriptHotReloadController(ScriptService& service)
    : impl_(std::make_unique<Impl>(service)) {}

ScriptHotReloadController::~ScriptHotReloadController() { stop(); }

bool ScriptHotReloadController::start(const ScriptHotReloadConfig& config, std::string* error) {
    stop();
    if (config.compile.projectPath.empty()) {
        setError(error, "script project path is required for hot reload");
        return false;
    }

    impl_->config = config;
    const std::filesystem::path project(config.compile.projectPath);
    std::error_code filesystemError;
    if (!std::filesystem::is_regular_file(project, filesystemError) || filesystemError) {
        setError(error, "script project was not found: " + project.string());
        return false;
    }
    std::filesystem::path root = project.parent_path();
    if (root.empty()) {
        root = ".";
    }
    if (!impl_->watcher.watch(root.string(), {".cs", ".csproj", ".props"}, error)) {
        return false;
    }
    impl_->status = {};
    impl_->status.watching = true;
    impl_->lastPoll = std::chrono::steady_clock::now();
    return true;
}

void ScriptHotReloadController::stop() {
    impl_->watcher.reset();
    impl_->status.watching = false;
    impl_->lastPoll = {};
}

bool ScriptHotReloadController::poll(std::string* error) {
    if (!impl_->status.watching) {
        return false;
    }

    const auto now = std::chrono::steady_clock::now();
    if (impl_->config.pollInterval.count() > 0 &&
        now - impl_->lastPoll < impl_->config.pollInterval) {
        return false;
    }
    impl_->lastPoll = now;

    if (!impl_->watcher.poll()) {
        return false;
    }
    (void)compileNow(impl_->config.compile, error);
    return true;
}

bool ScriptHotReloadController::compileNow(const ScriptCompileConfig& config, std::string* error) {
    ++impl_->status.buildCount;
    const auto start = std::chrono::steady_clock::now();
    ScriptCompileResult result;
    std::string buildError;
    const bool built = impl_->compiler.build(config, result, &buildError);
    const auto builtAt = std::chrono::steady_clock::now();
    impl_->status.lastBuildMilliseconds =
        std::chrono::duration<double, std::milli>(builtAt - start).count();
    impl_->status.output = result.output;
    impl_->status.assemblyPath = result.assemblyPath;
    if (!built) {
        impl_->status.lastBuildSucceeded = false;
        impl_->status.lastReloadMilliseconds = 0.0;
        impl_->status.lastTotalMilliseconds = impl_->status.lastBuildMilliseconds;
        impl_->status.error = std::move(buildError);
        setError(error, impl_->status.error);
        return false;
    }

    const std::vector<std::byte> assembly = readAssembly(result.assemblyPath, &impl_->status.error);
    if (assembly.empty()) {
        impl_->status.lastBuildSucceeded = false;
        impl_->status.lastReloadMilliseconds =
            std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - builtAt)
                .count();
        impl_->status.lastTotalMilliseconds =
            std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start)
                .count();
        if (impl_->status.error.empty()) {
            impl_->status.error = "compiled script assembly is empty";
        }
        setError(error, impl_->status.error);
        return false;
    }

    std::string reloadError;
    const bool reloaded = impl_->service->reloadProject(assembly, &reloadError);
    const auto reloadedAt = std::chrono::steady_clock::now();
    impl_->status.lastReloadMilliseconds =
        std::chrono::duration<double, std::milli>(reloadedAt - builtAt).count();
    impl_->status.lastTotalMilliseconds =
        std::chrono::duration<double, std::milli>(reloadedAt - start).count();
    if (!reloaded) {
        impl_->status.lastBuildSucceeded = false;
        impl_->status.error = std::move(reloadError);
        setError(error, impl_->status.error);
        return false;
    }

    impl_->status.lastBuildSucceeded = true;
    impl_->status.error.clear();
    return impl_->status.lastBuildSucceeded;
}

const ScriptHotReloadStatus& ScriptHotReloadController::status() const noexcept {
    return impl_->status;
}

} // namespace hbn::script
