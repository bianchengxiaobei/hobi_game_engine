#pragma once

#include <hbn/editor/editor_console.hpp>

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>

namespace hbn::editor {

struct EditorHlodBakeConfig {
    std::string worldBakePath;
    std::string scenePath;
    std::string outputDirectory;
    std::string name = "world";
    std::string prefix = "world";
    std::uint32_t gridX = 32;
    std::uint32_t gridZ = 32;
    float cellSize = 128.0f;
    bool bakeHlod = true;
    std::string hlodMeshDir;
};

struct EditorHlodBakeProcessResult {
    bool started = true;
    int exitCode = -1;
    std::string output;
};

struct EditorHlodBakeResult {
    bool success = false;
    int exitCode = -1;
    std::size_t cells = 0;
    std::size_t entities = 0;
    std::string manifestPath;
    std::string output;
    std::string error;
};

using EditorHlodBakeRunner = std::function<EditorHlodBakeProcessResult(const std::string&)>;

// Headless model for the HLOD bake panel. start() runs hbn_world_bake on a
// worker thread; poll() joins a completed run and publishes its parsed result.
class EditorHlodBakePanel {
  public:
    EditorHlodBakePanel(EditorConsole& console, EditorHlodBakeConfig config);
    EditorHlodBakePanel(EditorConsole& console, EditorHlodBakeConfig config,
                        EditorHlodBakeRunner runner);
    ~EditorHlodBakePanel();

    EditorHlodBakePanel(const EditorHlodBakePanel&) = delete;
    EditorHlodBakePanel& operator=(const EditorHlodBakePanel&) = delete;

    bool start(std::string* error = nullptr);
    // Returns true when a completed run was published. Call every UI frame.
    bool poll();
    [[nodiscard]] bool running() const noexcept { return running_.load(); }
    [[nodiscard]] float progress() const noexcept;

    [[nodiscard]] bool configured() const noexcept;
    [[nodiscard]] std::string commandLine() const;
    [[nodiscard]] EditorHlodBakeConfig& config() noexcept { return config_; }
    [[nodiscard]] const EditorHlodBakeConfig& config() const noexcept { return config_; }
    [[nodiscard]] const EditorHlodBakeResult& lastResult() const noexcept { return lastResult_; }

    static std::string quoteArgument(std::string_view value);

  private:
    void publish(EditorHlodBakeResult result);

    EditorConsole* console_ = nullptr;
    EditorHlodBakeConfig config_;
    EditorHlodBakeRunner runner_;
    EditorHlodBakeResult lastResult_;
    EditorHlodBakeResult completedResult_;
    mutable std::mutex mutex_;
    std::thread worker_;
    std::atomic<bool> running_{false};
    std::atomic<bool> completed_{false};
};

} // namespace hbn::editor
