#pragma once

#include <cstddef>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace hbn::script {

class ScriptFileWatcher {
  public:
    ScriptFileWatcher();
    ~ScriptFileWatcher();

    ScriptFileWatcher(const ScriptFileWatcher&) = delete;
    ScriptFileWatcher& operator=(const ScriptFileWatcher&) = delete;
    ScriptFileWatcher(ScriptFileWatcher&&) = delete;
    ScriptFileWatcher& operator=(ScriptFileWatcher&&) = delete;

    bool watch(std::string root, const std::vector<std::string>& extensions = {},
               std::string* error = nullptr);
    bool poll();
    void reset();

    [[nodiscard]] bool watching() const noexcept;
    [[nodiscard]] std::size_t fileCount() const noexcept;

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace hbn::script
