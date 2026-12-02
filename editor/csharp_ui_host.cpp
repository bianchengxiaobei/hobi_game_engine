#include "csharp_ui_host.hpp"

#include <string>
#include <utility>

#if defined(HBN_EDITOR_HAS_CSHARP_UI) && defined(_WIN32)

#define NETHOST_USE_AS_STATIC 1
#include <coreclr_delegates.h>
#include <hostfxr.h>
#include <nethost.h>

#include <windows.h>

#include <array>

namespace hbn::editor {
namespace {

using LoadUiFn = int(CORECLR_DELEGATE_CALLTYPE*)(const char* assemblyPath, char* error,
                                                 int errorCapacity);
using BuildUiFn = int(CORECLR_DELEGATE_CALLTYPE*)(const char* contextUtf8, char* outputUtf8,
                                                  int outputCapacity);
using UnloadUiFn = void(CORECLR_DELEGATE_CALLTYPE*)();

constexpr wchar_t kEditorUiHostType[] = L"Hobi.Editor.UI.Bootstrap.Host, Hobi.Editor.UI.Bootstrap";

std::wstring widen(const std::string& value) {
    if (value.empty()) {
        return {};
    }
    const int length =
        MultiByteToWideChar(CP_UTF8, 0, value.data(), static_cast<int>(value.size()), nullptr, 0);
    if (length <= 0) {
        return {};
    }
    std::wstring result(static_cast<std::size_t>(length), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, value.data(), static_cast<int>(value.size()), result.data(),
                        length);
    return result;
}

bool fail(std::string* error, std::string message) {
    if (error != nullptr) {
        *error = std::move(message);
    }
    return false;
}

} // namespace

CSharpEditorUiHost::~CSharpEditorUiHost() { shutdown(); }

bool CSharpEditorUiHost::initialize(const std::string& uiAssemblyPath,
                                    const std::string& hostAssemblyPath,
                                    const std::string& runtimeConfigPath, std::string* error) {
    shutdown();
    const std::wstring hostAssembly = widen(hostAssemblyPath);
    const std::wstring runtimeConfig = widen(runtimeConfigPath);
    if (uiAssemblyPath.empty() || hostAssembly.empty() || runtimeConfig.empty()) {
        return fail(error, "C# editor UI paths are empty");
    }

    std::array<wchar_t, 32768> hostfxrPath{};
    std::size_t hostfxrPathSize = hostfxrPath.size();
    if (get_hostfxr_path(hostfxrPath.data(), &hostfxrPathSize, nullptr) != 0) {
        return fail(error, "nethost could not locate hostfxr");
    }
    HMODULE hostfxr = LoadLibraryW(hostfxrPath.data());
    if (hostfxr == nullptr) {
        return fail(error, "failed to load hostfxr");
    }

    const auto initializeRuntime = reinterpret_cast<hostfxr_initialize_for_runtime_config_fn>(
        GetProcAddress(hostfxr, "hostfxr_initialize_for_runtime_config"));
    const auto getRuntimeDelegate = reinterpret_cast<hostfxr_get_runtime_delegate_fn>(
        GetProcAddress(hostfxr, "hostfxr_get_runtime_delegate"));
    const auto closeRuntime =
        reinterpret_cast<hostfxr_close_fn>(GetProcAddress(hostfxr, "hostfxr_close"));
    if (initializeRuntime == nullptr || getRuntimeDelegate == nullptr || closeRuntime == nullptr) {
        FreeLibrary(hostfxr);
        return fail(error, "hostfxr entry points are incomplete");
    }

    hostfxr_handle context = nullptr;
    const int initializeResult = initializeRuntime(runtimeConfig.c_str(), nullptr, &context);
    if (initializeResult < 0 || context == nullptr) {
        if (context != nullptr) {
            closeRuntime(context);
        }
        FreeLibrary(hostfxr);
        return fail(error, "hostfxr initialization failed: " + std::to_string(initializeResult));
    }

    void* loadAssemblyPointer = nullptr;
    const int delegateResult = getRuntimeDelegate(
        context, hdt_load_assembly_and_get_function_pointer, &loadAssemblyPointer);
    closeRuntime(context);
    if (delegateResult < 0 || loadAssemblyPointer == nullptr) {
        FreeLibrary(hostfxr);
        return fail(error, "hostfxr did not provide the assembly loader: " +
                               std::to_string(delegateResult));
    }

    const auto loadAssembly =
        reinterpret_cast<load_assembly_and_get_function_pointer_fn>(loadAssemblyPointer);
    const auto acquire = [&](const wchar_t* method, void** target) {
        void* pointer = nullptr;
        const int result = loadAssembly(hostAssembly.c_str(), kEditorUiHostType, method,
                                        UNMANAGEDCALLERSONLY_METHOD, nullptr, &pointer);
        if (result < 0 || pointer == nullptr) {
            return false;
        }
        *target = pointer;
        return true;
    };
    if (!acquire(L"Load", &loadFunction_) || !acquire(L"Build", &buildFunction_) ||
        !acquire(L"Unload", &unloadFunction_)) {
        FreeLibrary(hostfxr);
        loadFunction_ = nullptr;
        buildFunction_ = nullptr;
        unloadFunction_ = nullptr;
        return fail(error, "failed to load the C# editor UI bootstrap entry points");
    }

    hostfxrModule_ = hostfxr;
    uiAssemblyPath_ = uiAssemblyPath;
    if (!loadUiAssembly(error)) {
        shutdown();
        return false;
    }
    rememberTimestamp();
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool CSharpEditorUiHost::available() const noexcept {
    return hostfxrModule_ != nullptr && loadFunction_ != nullptr && buildFunction_ != nullptr &&
           unloadFunction_ != nullptr;
}

bool CSharpEditorUiHost::loadUiAssembly(std::string* error) {
    if (!available()) {
        return fail(error, "C# editor UI host is not initialized");
    }

    std::array<char, 1024> errorBuffer{};
    const auto loadUi = reinterpret_cast<LoadUiFn>(loadFunction_);
    const int result =
        loadUi(uiAssemblyPath_.c_str(), errorBuffer.data(), static_cast<int>(errorBuffer.size()));
    errorBuffer.back() = '\0';
    if (result != 0) {
        return fail(error, errorBuffer[0] == '\0' ? "C# editor UI load failed"
                                                  : std::string(errorBuffer.data()));
    }
    return true;
}

bool CSharpEditorUiHost::reload(std::string* error) {
    if (!loadUiAssembly(error)) {
        return false;
    }
    rememberTimestamp();
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool CSharpEditorUiHost::pollForChanges(std::string* status) {
    if (!available()) {
        return false;
    }

    const auto now = std::chrono::steady_clock::now();
    if (now < nextPoll_) {
        return false;
    }
    nextPoll_ = now + std::chrono::milliseconds(250);

    std::error_code fileError;
    const FileTime writeTime = std::filesystem::last_write_time(uiAssemblyPath_, fileError);
    if (fileError) {
        return false;
    }
    if (!hasTimestamp_) {
        lastWrite_ = writeTime;
        hasTimestamp_ = true;
        return false;
    }
    if (writeTime == lastWrite_) {
        pendingWrite_ = FileTime{};
        return false;
    }
    if (writeTime != pendingWrite_) {
        pendingWrite_ = writeTime;
        pendingSince_ = now;
        return false;
    }
    if (now - pendingSince_ < std::chrono::milliseconds(250)) {
        return false;
    }

    std::string reloadError;
    const bool reloaded = reload(&reloadError);
    lastWrite_ = writeTime;
    pendingWrite_ = FileTime{};
    if (status != nullptr) {
        *status = reloaded ? "C# editor UI reloaded" : "C# editor UI reload failed: " + reloadError;
    }
    return true;
}

std::string CSharpEditorUiHost::build(std::string_view contextJson, std::string* error) {
    if (!available()) {
        (void)fail(error, "C# editor UI host is not initialized");
        return {};
    }
    const auto buildUi = reinterpret_cast<BuildUiFn>(buildFunction_);
    const std::string context(contextJson);
    const int required = buildUi(context.c_str(), nullptr, 0);
    if (required <= 0) {
        (void)fail(error, "C# editor UI returned an invalid model size");
        return {};
    }
    std::string output(static_cast<std::size_t>(required), '\0');
    const int written = buildUi(context.c_str(), output.data(), required);
    if (written < 0 || written > required) {
        (void)fail(error, "C# editor UI failed to build the model");
        return {};
    }
    output.resize(static_cast<std::size_t>(written));
    if (!output.empty() && output.back() == '\0') {
        output.pop_back();
    }
    if (error != nullptr) {
        error->clear();
    }
    return output;
}

void CSharpEditorUiHost::rememberTimestamp() {
    std::error_code fileError;
    const FileTime writeTime = std::filesystem::last_write_time(uiAssemblyPath_, fileError);
    if (!fileError) {
        lastWrite_ = writeTime;
        hasTimestamp_ = true;
        pendingWrite_ = FileTime{};
    }
}

void CSharpEditorUiHost::shutdown() {
    if (unloadFunction_ != nullptr) {
        const auto unloadUi = reinterpret_cast<UnloadUiFn>(unloadFunction_);
        unloadUi();
    }
    unloadFunction_ = nullptr;
    buildFunction_ = nullptr;
    loadFunction_ = nullptr;
    if (hostfxrModule_ != nullptr) {
        FreeLibrary(static_cast<HMODULE>(hostfxrModule_));
        hostfxrModule_ = nullptr;
    }
    uiAssemblyPath_.clear();
    lastWrite_ = FileTime{};
    pendingWrite_ = FileTime{};
    hasTimestamp_ = false;
    nextPoll_ = {};
    pendingSince_ = {};
}

} // namespace hbn::editor

#endif