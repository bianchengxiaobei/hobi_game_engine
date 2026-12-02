#pragma once

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>

namespace hbn::editor {

class CSharpEditorUiHost {
  public:
    CSharpEditorUiHost() = default;
    ~CSharpEditorUiHost();

    CSharpEditorUiHost(const CSharpEditorUiHost&) = delete;
    CSharpEditorUiHost& operator=(const CSharpEditorUiHost&) = delete;

    bool initialize(const std::string& uiAssemblyPath, const std::string& hostAssemblyPath,
                    const std::string& runtimeConfigPath, std::string* error = nullptr);
    bool available() const noexcept;
    std::string build(std::string_view contextJson, std::string* error = nullptr);
    bool reload(std::string* error = nullptr);
    bool pollForChanges(std::string* status = nullptr);
    void shutdown();

  private:
    using FileTime = std::filesystem::file_time_type;

    bool loadUiAssembly(std::string* error);
    void rememberTimestamp();

    void* hostfxrModule_ = nullptr;
    void* loadFunction_ = nullptr;
    void* buildFunction_ = nullptr;
    void* unloadFunction_ = nullptr;
    std::string uiAssemblyPath_;
    FileTime lastWrite_{};
    FileTime pendingWrite_{};
    bool hasTimestamp_ = false;
    std::chrono::steady_clock::time_point nextPoll_{};
    std::chrono::steady_clock::time_point pendingSince_{};
};

} // namespace hbn::editor