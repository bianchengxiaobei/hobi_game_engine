#pragma once

#include <hbn/script_csharp/script_compiler.hpp>

#include <chrono>
#include <cstdint>
#include <memory>
#include <string>

namespace hbn::script {

class ScriptService;

struct ScriptHotReloadConfig {
    ScriptCompileConfig compile;
    std::chrono::milliseconds pollInterval{250};
};

struct ScriptHotReloadStatus {
    bool watching = false;
    bool lastBuildSucceeded = false;
    std::uint64_t buildCount = 0;
    double lastBuildMilliseconds = 0.0;
    double lastReloadMilliseconds = 0.0;
    double lastTotalMilliseconds = 0.0;
    std::string output;
    std::string error;
    std::string assemblyPath;
};

class ScriptHotReloadController {
  public:
    explicit ScriptHotReloadController(ScriptService& service);
    ~ScriptHotReloadController();

    ScriptHotReloadController(const ScriptHotReloadController&) = delete;
    ScriptHotReloadController& operator=(const ScriptHotReloadController&) = delete;
    ScriptHotReloadController(ScriptHotReloadController&&) = delete;
    ScriptHotReloadController& operator=(ScriptHotReloadController&&) = delete;

    bool start(const ScriptHotReloadConfig& config, std::string* error = nullptr);
    void stop();
    bool poll(std::string* error = nullptr);
    bool compileNow(const ScriptCompileConfig& config, std::string* error = nullptr);

    [[nodiscard]] const ScriptHotReloadStatus& status() const noexcept;

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace hbn::script
