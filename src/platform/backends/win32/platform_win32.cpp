#include <hbn/platform/platform.hpp>

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cwchar>
#include <filesystem>
#include <memory>
#include <span>
#include <string>
#include <utility>
#include <vector>

#define WIN32_LEAN_AND_MEAN
#include <aclapi.h>
#include <sddl.h>
#include <userenv.h>
#include <windows.h>

#include "glfw_window.hpp"
#include "win32_util.hpp"

namespace hbn::platform {

namespace {

class Win32DynamicLibrary final : public IDynamicLibrary {
  public:
    ~Win32DynamicLibrary() override { unload(); }

    bool load(std::string_view path, std::string* error) override {
        unload();
        const std::wstring wide = win32::toWide(path);
        module_ = LoadLibraryW(wide.c_str());
        if (module_ == nullptr) {
            if (error != nullptr) {
                *error = "LoadLibrary failed: " + std::string(path);
            }
            return false;
        }
        path_.assign(path);
        return true;
    }

    void unload() override {
        if (module_ != nullptr) {
            FreeLibrary(module_);
            module_ = nullptr;
        }
        path_.clear();
    }

    bool loaded() const override { return module_ != nullptr; }

    void* symbol(std::string_view name) const override {
        if (module_ == nullptr) {
            return nullptr;
        }
        const std::string narrow(name);
        return reinterpret_cast<void*>(GetProcAddress(module_, narrow.c_str()));
    }

    std::string_view path() const override { return path_; }

  private:
    HMODULE module_ = nullptr;
    std::string path_;
};

class Win32Process final : public IProcess {
  public:
    Result<int> run(const ProcessDesc& desc) const override {
        if (desc.commandLine.empty()) {
            return Result<int>::failure("empty command line");
        }

        std::wstring commandLine = win32::toWide(desc.commandLine);
        const std::wstring workingDirectory = win32::toWide(desc.workingDirectory);

        STARTUPINFOW startup{};
        startup.cb = sizeof(startup);
        PROCESS_INFORMATION process{};
        if (!CreateProcessW(nullptr, commandLine.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW,
                            nullptr, workingDirectory.empty() ? nullptr : workingDirectory.c_str(),
                            &startup, &process)) {
            return Result<int>::failure("CreateProcess failed: " + std::to_string(GetLastError()));
        }

        WaitForSingleObject(process.hProcess, INFINITE);
        DWORD exitCode = 0;
        GetExitCodeProcess(process.hProcess, &exitCode);
        CloseHandle(process.hThread);
        CloseHandle(process.hProcess);
        return Result<int>::success(static_cast<int>(exitCode));
    }

    Result<ProcessOutput> runCapture(const ProcessDesc& desc) const override {
        if (desc.commandLine.empty()) {
            return Result<ProcessOutput>::failure("empty command line");
        }

        SECURITY_ATTRIBUTES security{};
        security.nLength = sizeof(security);
        security.bInheritHandle = TRUE;
        HANDLE readPipe = nullptr;
        HANDLE writePipe = nullptr;
        if (!CreatePipe(&readPipe, &writePipe, &security, 0)) {
            return Result<ProcessOutput>::failure("CreatePipe failed: " +
                                                  std::to_string(GetLastError()));
        }
        SetHandleInformation(readPipe, HANDLE_FLAG_INHERIT, 0);

        std::wstring commandLine = win32::toWide(desc.commandLine);
        const std::wstring workingDirectory = win32::toWide(desc.workingDirectory);

        STARTUPINFOW startup{};
        startup.cb = sizeof(startup);
        startup.dwFlags = STARTF_USESTDHANDLES;
        startup.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
        startup.hStdOutput = writePipe;
        startup.hStdError = writePipe;
        PROCESS_INFORMATION process{};
        const BOOL started = CreateProcessW(
            nullptr, commandLine.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr,
            workingDirectory.empty() ? nullptr : workingDirectory.c_str(), &startup, &process);
        CloseHandle(writePipe);
        if (!started) {
            CloseHandle(readPipe);
            return Result<ProcessOutput>::failure("CreateProcess failed: " +
                                                  std::to_string(GetLastError()));
        }

        ProcessOutput output;
        char buffer[4096];
        DWORD read = 0;
        while (ReadFile(readPipe, buffer, sizeof(buffer), &read, nullptr) && read > 0) {
            output.output.append(buffer, read);
        }
        CloseHandle(readPipe);
        WaitForSingleObject(process.hProcess, INFINITE);
        DWORD exitCode = 0;
        GetExitCodeProcess(process.hProcess, &exitCode);
        CloseHandle(process.hThread);
        CloseHandle(process.hProcess);
        output.exitCode = static_cast<int>(exitCode);
        return Result<ProcessOutput>::success(std::move(output));
    }
};

Result<HANDLE> createRestrictedChildToken() {
    HANDLE baseToken = nullptr;
    if (OpenProcessToken(GetCurrentProcess(),
                         TOKEN_DUPLICATE | TOKEN_ASSIGN_PRIMARY | TOKEN_QUERY |
                             TOKEN_ADJUST_DEFAULT,
                         &baseToken) == FALSE) {
        return Result<HANDLE>::failure("OpenProcessToken failed: " +
                                       std::to_string(GetLastError()));
    }

    HANDLE restrictedToken = nullptr;
    if (CreateRestrictedToken(baseToken, DISABLE_MAX_PRIVILEGE, 0, nullptr, 0, nullptr, 0, nullptr,
                              &restrictedToken) == FALSE) {
        const std::string error = "CreateRestrictedToken failed: " + std::to_string(GetLastError());
        CloseHandle(baseToken);
        return Result<HANDLE>::failure(error);
    }
    CloseHandle(baseToken);

    PSID lowIntegritySid = nullptr;
    if (ConvertStringSidToSidW(L"S-1-16-4096", &lowIntegritySid) == FALSE) {
        const std::string error = "ConvertStringSidToSid failed: " + std::to_string(GetLastError());
        CloseHandle(restrictedToken);
        return Result<HANDLE>::failure(error);
    }

    const DWORD labelSize = sizeof(TOKEN_MANDATORY_LABEL) + GetLengthSid(lowIntegritySid);
    std::vector<unsigned char> labelStorage(labelSize);
    auto* label = reinterpret_cast<TOKEN_MANDATORY_LABEL*>(labelStorage.data());
    label->Label.Sid = lowIntegritySid;
    label->Label.Attributes = SE_GROUP_INTEGRITY;
    const BOOL lowIntegritySet =
        SetTokenInformation(restrictedToken, TokenIntegrityLevel, label, labelSize);
    const DWORD lowIntegrityError = GetLastError();
    LocalFree(lowIntegritySid);
    if (lowIntegritySet == FALSE) {
        CloseHandle(restrictedToken);
        return Result<HANDLE>::failure("SetTokenInformation failed: " +
                                       std::to_string(lowIntegrityError));
    }

    return Result<HANDLE>::success(restrictedToken);
}

Result<HANDLE> createNamedPipeServer(std::wstring* pipeName, PSID appContainerSid) {
    static std::atomic<std::uint64_t> sequence{0};
    *pipeName = L"\\\\.\\pipe\\hbn-sandbox-" + std::to_wstring(GetCurrentProcessId()) + L"-" +
                std::to_wstring(GetTickCount64()) + L"-" + std::to_wstring(sequence.fetch_add(1));

    HANDLE token = nullptr;
    if (OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token) == FALSE) {
        return Result<HANDLE>::failure("OpenProcessToken failed: " +
                                       std::to_string(GetLastError()));
    }

    DWORD userBytes = 0;
    GetTokenInformation(token, TokenUser, nullptr, 0, &userBytes);
    std::vector<unsigned char> userStorage(userBytes);
    if (userBytes == 0 ||
        GetTokenInformation(token, TokenUser, userStorage.data(), userBytes, &userBytes) == FALSE) {
        const std::string error = "GetTokenInformation failed: " + std::to_string(GetLastError());
        CloseHandle(token);
        return Result<HANDLE>::failure(error);
    }
    CloseHandle(token);
    const auto* user = reinterpret_cast<const TOKEN_USER*>(userStorage.data());

    BYTE systemSid[SECURITY_MAX_SID_SIZE]{};
    DWORD systemSidBytes = sizeof(systemSid);
    if (CreateWellKnownSid(WinLocalSystemSid, nullptr, systemSid, &systemSidBytes) == FALSE) {
        return Result<HANDLE>::failure("CreateWellKnownSid failed: " +
                                       std::to_string(GetLastError()));
    }

    EXPLICIT_ACCESSW entries[3]{};
    DWORD entryCount = 2;
    entries[0].grfAccessPermissions = GENERIC_READ | GENERIC_WRITE;
    entries[0].grfAccessMode = SET_ACCESS;
    entries[0].grfInheritance = NO_INHERITANCE;
    entries[0].Trustee.TrusteeForm = TRUSTEE_IS_SID;
    entries[0].Trustee.TrusteeType = TRUSTEE_IS_USER;
    entries[0].Trustee.ptstrName = reinterpret_cast<LPWSTR>(user->User.Sid);
    entries[1].grfAccessPermissions = GENERIC_READ | GENERIC_WRITE;
    entries[1].grfAccessMode = SET_ACCESS;
    entries[1].grfInheritance = NO_INHERITANCE;
    entries[1].Trustee.TrusteeForm = TRUSTEE_IS_SID;
    entries[1].Trustee.TrusteeType = TRUSTEE_IS_WELL_KNOWN_GROUP;
    entries[1].Trustee.ptstrName = reinterpret_cast<LPWSTR>(systemSid);
    if (appContainerSid != nullptr) {
        entries[2].grfAccessPermissions = GENERIC_READ | GENERIC_WRITE;
        entries[2].grfAccessMode = SET_ACCESS;
        entries[2].grfInheritance = NO_INHERITANCE;
        entries[2].Trustee.TrusteeForm = TRUSTEE_IS_SID;
        entries[2].Trustee.TrusteeType = TRUSTEE_IS_UNKNOWN;
        entries[2].Trustee.ptstrName = reinterpret_cast<LPWSTR>(appContainerSid);
        entryCount = 3;
    }

    PACL dacl = nullptr;
    if (SetEntriesInAclW(entryCount, entries, nullptr, &dacl) != ERROR_SUCCESS) {
        return Result<HANDLE>::failure("SetEntriesInAcl failed: " + std::to_string(GetLastError()));
    }

    SECURITY_DESCRIPTOR descriptor{};
    if (InitializeSecurityDescriptor(&descriptor, SECURITY_DESCRIPTOR_REVISION) == FALSE ||
        SetSecurityDescriptorDacl(&descriptor, TRUE, dacl, FALSE) == FALSE) {
        const std::string error =
            "SetSecurityDescriptorDacl failed: " + std::to_string(GetLastError());
        LocalFree(dacl);
        return Result<HANDLE>::failure(error);
    }

    SECURITY_ATTRIBUTES attributes{};
    attributes.nLength = sizeof(attributes);
    attributes.lpSecurityDescriptor = &descriptor;
    attributes.bInheritHandle = FALSE;
    HANDLE pipe =
        CreateNamedPipeW(pipeName->c_str(), PIPE_ACCESS_DUPLEX | FILE_FLAG_FIRST_PIPE_INSTANCE,
                         PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_NOWAIT, 1, 64u * 1024u,
                         64u * 1024u, 0, &attributes);
    LocalFree(dacl);
    if (pipe == INVALID_HANDLE_VALUE) {
        return Result<HANDLE>::failure("CreateNamedPipe failed: " + std::to_string(GetLastError()));
    }

    PSID lowIntegritySid = nullptr;
    if (ConvertStringSidToSidW(L"S-1-16-4096", &lowIntegritySid) == FALSE) {
        const std::string error = "ConvertStringSidToSid failed: " + std::to_string(GetLastError());
        CloseHandle(pipe);
        return Result<HANDLE>::failure(error);
    }

    const DWORD aceBytes =
        sizeof(SYSTEM_MANDATORY_LABEL_ACE) + GetLengthSid(lowIntegritySid) - sizeof(DWORD);
    const DWORD saclBytes = sizeof(ACL) + aceBytes;
    std::vector<unsigned char> saclStorage(saclBytes);
    auto* sacl = reinterpret_cast<ACL*>(saclStorage.data());
    BOOL labelSet = InitializeAcl(sacl, saclBytes, ACL_REVISION) != FALSE &&
                    AddMandatoryAce(sacl, ACL_REVISION, 0, SYSTEM_MANDATORY_LABEL_NO_WRITE_UP,
                                    lowIntegritySid) != FALSE &&
                    SetSecurityInfo(pipe, SE_KERNEL_OBJECT, LABEL_SECURITY_INFORMATION, nullptr,
                                    nullptr, nullptr, sacl) == ERROR_SUCCESS;
    LocalFree(lowIntegritySid);
    if (labelSet == FALSE) {
        const std::string error =
            "SetSecurityInfo(label) failed: " + std::to_string(GetLastError());
        CloseHandle(pipe);
        return Result<HANDLE>::failure(error);
    }

    return Result<HANDLE>::success(pipe);
}

bool waitForNamedPipeClient(HANDLE pipe, HANDLE process, DWORD timeoutMs, DWORD* childExitCode) {
    const ULONGLONG deadline = GetTickCount64() + timeoutMs;
    for (;;) {
        if (ConnectNamedPipe(pipe, nullptr) != FALSE) {
            break;
        }
        const DWORD error = GetLastError();
        if (error == ERROR_PIPE_CONNECTED) {
            break;
        }
        DWORD exitCode = 0;
        if (process != nullptr && WaitForSingleObject(process, 0) == WAIT_OBJECT_0 &&
            GetExitCodeProcess(process, &exitCode) != FALSE) {
            if (childExitCode != nullptr) {
                *childExitCode = exitCode;
            }
            return false;
        }
        if (error != ERROR_PIPE_LISTENING || GetTickCount64() >= deadline) {
            return false;
        }
        Sleep(1);
    }

    DWORD mode = PIPE_READMODE_BYTE | PIPE_WAIT;
    return SetNamedPipeHandleState(pipe, &mode, nullptr, nullptr) != FALSE;
}

std::vector<wchar_t> buildSandboxEnvironment(const std::wstring& pipeName,
                                             const std::string& sharedMemoryName,
                                             std::size_t sharedMemoryBytes,
                                             const std::string& childSharedMemoryName,
                                             std::size_t childSharedMemoryBytes) {
    if (pipeName.empty() && sharedMemoryName.empty() && childSharedMemoryName.empty()) {
        return {};
    }

    std::vector<std::wstring> entries;
    wchar_t* block = GetEnvironmentStringsW();
    if (block != nullptr) {
        const wchar_t* cursor = block;
        while (*cursor != L'\0') {
            const std::size_t length = wcslen(cursor);
            entries.emplace_back(cursor, length);
            cursor += length + 1;
        }
        FreeEnvironmentStringsW(block);
    }
    entries.erase(
        std::remove_if(entries.begin(), entries.end(),
                       [](const std::wstring& entry) {
                           return _wcsnicmp(entry.c_str(), L"HBN_CHILD_PIPE=", 15) == 0 ||
                                  _wcsnicmp(entry.c_str(), L"HBN_SNAPSHOT_SHM=", 17) == 0 ||
                                  _wcsnicmp(entry.c_str(), L"HBN_SNAPSHOT_BYTES=", 19) == 0 ||
                                  _wcsnicmp(entry.c_str(), L"HBN_CHILD_SNAPSHOT_SHM=", 23) == 0 ||
                                  _wcsnicmp(entry.c_str(), L"HBN_CHILD_SNAPSHOT_BYTES=", 25) == 0;
                       }),
        entries.end());
    if (!pipeName.empty()) {
        entries.push_back(L"HBN_CHILD_PIPE=" + pipeName);
    }
    if (!sharedMemoryName.empty()) {
        entries.push_back(L"HBN_SNAPSHOT_SHM=" + win32::toWide(sharedMemoryName));
        entries.push_back(L"HBN_SNAPSHOT_BYTES=" + std::to_wstring(sharedMemoryBytes));
    }
    if (!childSharedMemoryName.empty()) {
        entries.push_back(L"HBN_CHILD_SNAPSHOT_SHM=" + win32::toWide(childSharedMemoryName));
        entries.push_back(L"HBN_CHILD_SNAPSHOT_BYTES=" + std::to_wstring(childSharedMemoryBytes));
    }
    std::sort(entries.begin(), entries.end(),
              [](const std::wstring& left, const std::wstring& right) {
                  return _wcsicmp(left.c_str(), right.c_str()) < 0;
              });

    std::vector<wchar_t> environment;
    for (const std::wstring& entry : entries) {
        environment.insert(environment.end(), entry.begin(), entry.end());
        environment.push_back(L'\0');
    }
    environment.push_back(L'\0');
    return environment;
}

struct DerivedCapabilitySids {
    PSID* groupSids = nullptr;
    DWORD groupSidCount = 0;
    PSID* capabilitySids = nullptr;
    DWORD capabilitySidCount = 0;

    ~DerivedCapabilitySids() { release(); }

    void release() noexcept {
        if (groupSids != nullptr) {
            for (DWORD index = 0; index < groupSidCount; ++index) {
                LocalFree(groupSids[index]);
            }
            LocalFree(groupSids);
            groupSids = nullptr;
            groupSidCount = 0;
        }
        if (capabilitySids != nullptr) {
            for (DWORD index = 0; index < capabilitySidCount; ++index) {
                LocalFree(capabilitySids[index]);
            }
            LocalFree(capabilitySids);
            capabilitySids = nullptr;
            capabilitySidCount = 0;
        }
    }

    Result<void> derive(ChildProcessNetworkCapability capability) {
        const char* capabilityName = childProcessNetworkCapabilityName(capability);
        if (capabilityName == nullptr || *capabilityName == '\0') {
            return Result<void>::failure("unknown AppContainer network capability");
        }
        const std::wstring wideName = win32::toWide(capabilityName);
        if (DeriveCapabilitySidsFromName(wideName.c_str(), &groupSids, &groupSidCount,
                                         &capabilitySids, &capabilitySidCount) == FALSE) {
            return Result<void>::failure("DeriveCapabilitySidsFromName failed: " +
                                         std::to_string(GetLastError()));
        }
        return Result<void>::success();
    }
};

struct AppContainerProfile {
    std::wstring name;
    PSID sid = nullptr;
    std::vector<std::unique_ptr<DerivedCapabilitySids>> capabilities;
    std::vector<SID_AND_ATTRIBUTES> capabilityEntries;
    bool retained = false;
    bool owned = false;

    ~AppContainerProfile() {
        if (sid != nullptr) {
            FreeSid(sid);
        }
        if (!retained && owned && !name.empty()) {
            DeleteAppContainerProfile(name.c_str());
        }
    }

    Result<void> create(std::string_view requestedName,
                        std::span<const ChildProcessNetworkCapability> networkCapabilities) {
        static std::atomic<std::uint64_t> sequence{0};
        name = requestedName.empty() ? L"hbn-sc-" + std::to_wstring(GetCurrentProcessId()) + L"-" +
                                           std::to_wstring(sequence.fetch_add(1))
                                     : win32::toWide(requestedName);

        if (!networkCapabilities.empty()) {
            capabilities.reserve(networkCapabilities.size());
            capabilityEntries.reserve(networkCapabilities.size());
            for (const ChildProcessNetworkCapability capability : networkCapabilities) {
                auto derivedSids = std::make_unique<DerivedCapabilitySids>();
                const Result<void> derived = derivedSids->derive(capability);
                if (!derived.hasValue()) {
                    return derived;
                }
                if (derivedSids->capabilitySidCount != 1) {
                    return Result<void>::failure(
                        "AppContainer capability did not derive exactly one SID");
                }
                SID_AND_ATTRIBUTES entry{};
                entry.Sid = derivedSids->capabilitySids[0];
                entry.Attributes = SE_GROUP_ENABLED;
                capabilityEntries.push_back(entry);
                capabilities.push_back(std::move(derivedSids));
            }
        }

        const HRESULT result = CreateAppContainerProfile(
            name.c_str(), name.c_str(), name.c_str(), capabilityEntries.data(),
            static_cast<DWORD>(capabilityEntries.size()), &sid);
        if (SUCCEEDED(result)) {
            owned = true;
            return Result<void>::success();
        }
        if (result == HRESULT_FROM_WIN32(ERROR_ALREADY_EXISTS)) {
            if (!capabilityEntries.empty()) {
                return Result<void>::failure(
                    "existing AppContainer profile cannot add network capabilities");
            }
            const HRESULT derived = DeriveAppContainerSidFromAppContainerName(name.c_str(), &sid);
            if (SUCCEEDED(derived)) {
                owned = false;
                return Result<void>::success();
            }
        }
        name.clear();
        return Result<void>::failure("CreateAppContainerProfile failed: " +
                                     std::to_string(static_cast<unsigned long>(result)));
    }
};

std::wstring quoteWindowsArgument(const std::wstring& value) {
    if (value.find_first_of(L" \t\n\v\"") == std::wstring::npos) {
        return value;
    }

    std::wstring result;
    result.push_back(L'"');
    std::size_t backslashes = 0;
    for (const wchar_t character : value) {
        if (character == L'\\') {
            ++backslashes;
            continue;
        }
        if (character == L'"') {
            result.append(backslashes * 2 + 1, L'\\');
            result.push_back(L'"');
            backslashes = 0;
            continue;
        }
        if (backslashes > 0) {
            result.append(backslashes, L'\\');
            backslashes = 0;
        }
        result.push_back(character);
    }
    result.append(backslashes * 2, L'\\');
    result.push_back(L'"');
    return result;
}

class Win32ChildProcess final : public IChildProcess {
  public:
    ~Win32ChildProcess() override { release(); }

    Result<std::uint32_t> start(const ChildProcessDesc& desc) override {
        if (process_ != nullptr) {
            return Result<std::uint32_t>::failure("child process already started");
        }
        if (desc.executable.empty()) {
            return Result<std::uint32_t>::failure("child executable is empty");
        }
        if (!desc.sharedMemoryName.empty() && desc.sharedMemoryBytes == 0) {
            return Result<std::uint32_t>::failure("child shared memory size is zero");
        }
        if (!desc.childSharedMemoryName.empty() && desc.childSharedMemoryBytes == 0) {
            return Result<std::uint32_t>::failure("child output shared memory size is zero");
        }
        if (!desc.networkCapabilities.empty() &&
            desc.security != ChildProcessSecurity::AppContainer) {
            return Result<std::uint32_t>::failure(
                "child network capabilities require AppContainer security");
        }

        AppContainerProfile appContainer;
        if (desc.security == ChildProcessSecurity::AppContainer) {
            const Result<void> profile =
                appContainer.create(desc.appContainerName, desc.networkCapabilities);
            if (!profile.hasValue()) {
                return Result<std::uint32_t>::failure(profile.error());
            }
        }

        HANDLE job = CreateJobObjectW(nullptr, nullptr);
        if (job == nullptr) {
            return Result<std::uint32_t>::failure("CreateJobObject failed: " +
                                                  std::to_string(GetLastError()));
        }

        JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
        limits.BasicLimitInformation.LimitFlags =
            JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE | JOB_OBJECT_LIMIT_DIE_ON_UNHANDLED_EXCEPTION;
        if (desc.activeProcessLimit > 0) {
            limits.BasicLimitInformation.LimitFlags |= JOB_OBJECT_LIMIT_ACTIVE_PROCESS;
            limits.BasicLimitInformation.ActiveProcessLimit = desc.activeProcessLimit;
        }
        if (desc.memoryLimitBytes > 0) {
            limits.BasicLimitInformation.LimitFlags |= JOB_OBJECT_LIMIT_PROCESS_MEMORY;
            limits.ProcessMemoryLimit = static_cast<SIZE_T>(desc.memoryLimitBytes);
        }
        if (SetInformationJobObject(job, JobObjectExtendedLimitInformation, &limits,
                                    sizeof(limits)) == FALSE) {
            const std::string error =
                "SetInformationJobObject failed: " + std::to_string(GetLastError());
            CloseHandle(job);
            return Result<std::uint32_t>::failure(error);
        }

        const std::wstring executable = win32::toWide(desc.executable);
        if (!std::filesystem::path(executable).is_absolute()) {
            CloseHandle(job);
            return Result<std::uint32_t>::failure("child executable must be an absolute path");
        }
        std::wstring commandLine = quoteWindowsArgument(executable);
        if (!desc.arguments.empty()) {
            commandLine.push_back(L' ');
            commandLine.append(win32::toWide(desc.arguments));
        }
        const std::wstring workingDirectory = win32::toWide(desc.workingDirectory);

        SECURITY_ATTRIBUTES inheritable{};
        inheritable.nLength = sizeof(inheritable);
        inheritable.bInheritHandle = TRUE;
        HANDLE childStdinRead = nullptr;
        HANDLE parentStdinWrite = nullptr;
        HANDLE parentStdoutRead = nullptr;
        HANDLE childStdoutWrite = nullptr;
        HANDLE namedPipe = nullptr;
        std::wstring namedPipeName;
        std::vector<wchar_t> environmentBlock;
        const auto closePipes = [&] {
            if (childStdinRead != nullptr) {
                CloseHandle(childStdinRead);
                childStdinRead = nullptr;
            }
            if (parentStdinWrite != nullptr) {
                CloseHandle(parentStdinWrite);
                parentStdinWrite = nullptr;
            }
            if (parentStdoutRead != nullptr) {
                CloseHandle(parentStdoutRead);
                parentStdoutRead = nullptr;
            }
            if (childStdoutWrite != nullptr) {
                CloseHandle(childStdoutWrite);
                childStdoutWrite = nullptr;
            }
            if (namedPipe != nullptr) {
                CloseHandle(namedPipe);
                namedPipe = nullptr;
            }
        };

        if (CreatePipe(&childStdinRead, &parentStdinWrite, &inheritable, 0) == FALSE ||
            SetHandleInformation(parentStdinWrite, HANDLE_FLAG_INHERIT, 0) == FALSE) {
            const std::string error = "CreatePipe failed: " + std::to_string(GetLastError());
            closePipes();
            CloseHandle(job);
            return Result<std::uint32_t>::failure(error);
        }
        if (CreatePipe(&parentStdoutRead, &childStdoutWrite, &inheritable, 0) == FALSE ||
            SetHandleInformation(parentStdoutRead, HANDLE_FLAG_INHERIT, 0) == FALSE) {
            const std::string error = "CreatePipe failed: " + std::to_string(GetLastError());
            closePipes();
            CloseHandle(job);
            return Result<std::uint32_t>::failure(error);
        }

        if (desc.transport == ChildProcessTransport::NamedPipe) {
            Result<HANDLE> pipe = createNamedPipeServer(&namedPipeName, appContainer.sid);
            if (!pipe.hasValue()) {
                closePipes();
                CloseHandle(job);
                return Result<std::uint32_t>::failure(pipe.error());
            }
            namedPipe = pipe.value();
        }
        if (namedPipe != nullptr || !desc.sharedMemoryName.empty() ||
            !desc.childSharedMemoryName.empty()) {
            environmentBlock = buildSandboxEnvironment(
                namedPipeName, desc.sharedMemoryName, desc.sharedMemoryBytes,
                desc.childSharedMemoryName, desc.childSharedMemoryBytes);
        }

        STARTUPINFOEXW startup{};
        startup.StartupInfo.cb = sizeof(startup);
        startup.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
        startup.StartupInfo.hStdInput = childStdinRead;
        startup.StartupInfo.hStdOutput = childStdoutWrite;
        startup.StartupInfo.hStdError = childStdoutWrite;
        SIZE_T attributeSize = 0;
        InitializeProcThreadAttributeList(nullptr, 2, 0, &attributeSize);
        std::vector<unsigned char> attributeStorage(attributeSize);
        auto* attributes = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(attributeStorage.data());
        if (attributeStorage.empty() ||
            InitializeProcThreadAttributeList(attributes, 2, 0, &attributeSize) == FALSE) {
            const std::string error = "InitializeProcThreadAttributeList failed";
            closePipes();
            CloseHandle(job);
            return Result<std::uint32_t>::failure(error);
        }
        HANDLE inheritedHandles[] = {childStdinRead, childStdoutWrite};
        if (UpdateProcThreadAttribute(attributes, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST,
                                      inheritedHandles, sizeof(inheritedHandles), nullptr,
                                      nullptr) == FALSE) {
            const std::string error =
                "UpdateProcThreadAttribute failed: " + std::to_string(GetLastError());
            DeleteProcThreadAttributeList(attributes);
            closePipes();
            CloseHandle(job);
            return Result<std::uint32_t>::failure(error);
        }
        startup.lpAttributeList = attributes;

        HANDLE restrictedToken = nullptr;
        if (desc.security == ChildProcessSecurity::RestrictedToken) {
            Result<HANDLE> token = createRestrictedChildToken();
            if (!token.hasValue()) {
                DeleteProcThreadAttributeList(attributes);
                closePipes();
                CloseHandle(job);
                return Result<std::uint32_t>::failure(token.error());
            }
            restrictedToken = token.value();
        }

        SECURITY_CAPABILITIES securityCapabilities{};
        if (desc.security == ChildProcessSecurity::AppContainer) {
            securityCapabilities.AppContainerSid = appContainer.sid;
            securityCapabilities.Capabilities = appContainer.capabilityEntries.data();
            securityCapabilities.CapabilityCount =
                static_cast<DWORD>(appContainer.capabilityEntries.size());
            if (UpdateProcThreadAttribute(attributes, 0,
                                          PROC_THREAD_ATTRIBUTE_SECURITY_CAPABILITIES,
                                          &securityCapabilities, sizeof(securityCapabilities),
                                          nullptr, nullptr) == FALSE) {
                const std::string error =
                    "UpdateProcThreadAttribute(security) failed: " + std::to_string(GetLastError());
                DeleteProcThreadAttributeList(attributes);
                closePipes();
                CloseHandle(job);
                return Result<std::uint32_t>::failure(error);
            }
        }

        PROCESS_INFORMATION process{};
        const DWORD creationFlags = EXTENDED_STARTUPINFO_PRESENT | CREATE_SUSPENDED |
                                    CREATE_NO_WINDOW |
                                    (environmentBlock.empty() ? 0 : CREATE_UNICODE_ENVIRONMENT);
        const BOOL created =
            restrictedToken != nullptr
                ? CreateProcessAsUserW(restrictedToken, executable.c_str(), commandLine.data(),
                                       nullptr, nullptr, TRUE, creationFlags,
                                       environmentBlock.empty() ? nullptr : environmentBlock.data(),
                                       workingDirectory.empty() ? nullptr
                                                                : workingDirectory.c_str(),
                                       &startup.StartupInfo, &process)
                : CreateProcessW(executable.c_str(), commandLine.data(), nullptr, nullptr, TRUE,
                                 creationFlags,
                                 environmentBlock.empty() ? nullptr : environmentBlock.data(),
                                 workingDirectory.empty() ? nullptr : workingDirectory.c_str(),
                                 &startup.StartupInfo, &process);
        if (restrictedToken != nullptr) {
            CloseHandle(restrictedToken);
        }
        DeleteProcThreadAttributeList(attributes);
        if (created == FALSE) {
            const std::string error = "CreateProcess failed: " + std::to_string(GetLastError());
            closePipes();
            CloseHandle(job);
            return Result<std::uint32_t>::failure(error);
        }

        CloseHandle(childStdinRead);
        childStdinRead = nullptr;
        CloseHandle(childStdoutWrite);
        childStdoutWrite = nullptr;

        const auto fail = [&](std::string message) {
            TerminateProcess(process.hProcess, 1);
            WaitForSingleObject(process.hProcess, 1000);
            CloseHandle(process.hThread);
            CloseHandle(process.hProcess);
            closePipes();
            CloseHandle(job);
            return Result<std::uint32_t>::failure(std::move(message));
        };

        if (AssignProcessToJobObject(job, process.hProcess) == FALSE) {
            return fail("AssignProcessToJobObject failed: " + std::to_string(GetLastError()));
        }
        if (ResumeThread(process.hThread) == static_cast<DWORD>(-1)) {
            return fail("ResumeThread failed: " + std::to_string(GetLastError()));
        }
        if (namedPipe != nullptr) {
            DWORD childExitCode = 0;
            if (!waitForNamedPipeClient(namedPipe, process.hProcess, 5000, &childExitCode)) {
                return fail("named pipe client did not connect (child exit " +
                            std::to_string(childExitCode) + ")");
            }
            namedPipe_ = namedPipe;
            namedPipe = nullptr;
        }

        CloseHandle(process.hThread);
        job_ = job;
        process_ = process.hProcess;
        stdin_ = parentStdinWrite;
        stdout_ = parentStdoutRead;
        parentStdinWrite = nullptr;
        parentStdoutRead = nullptr;
        processId_ = process.dwProcessId;
        if (!appContainer.name.empty()) {
            appContainer.retained = true;
            appContainerName_ = appContainer.name;
            appContainerOwned_ = appContainer.owned;
        }
        return Result<std::uint32_t>::success(processId_);
    }

    bool running() const noexcept override {
        return process_ != nullptr && WaitForSingleObject(process_, 0) == WAIT_TIMEOUT;
    }

    Result<std::size_t> write(std::span<const std::byte> bytes) override {
        HANDLE output = namedPipe_ != nullptr ? namedPipe_ : stdin_;
        if (output == nullptr) {
            return Result<std::size_t>::failure("child process input is closed");
        }
        if (bytes.size() > MAXDWORD) {
            return Result<std::size_t>::failure("child process write is too large");
        }
        DWORD written = 0;
        if (WriteFile(output, bytes.data(), static_cast<DWORD>(bytes.size()), &written, nullptr) ==
            FALSE) {
            return Result<std::size_t>::failure("child process write failed: " +
                                                std::to_string(GetLastError()));
        }
        return Result<std::size_t>::success(static_cast<std::size_t>(written));
    }

    Result<std::vector<std::byte>> read(std::size_t maxBytes, std::uint32_t timeoutMs) override {
        HANDLE input = namedPipe_ != nullptr ? namedPipe_ : stdout_;
        if (input == nullptr) {
            return Result<std::vector<std::byte>>::failure("child process output is closed");
        }
        if (maxBytes == 0) {
            return Result<std::vector<std::byte>>::failure("child process read size is zero");
        }
        const std::size_t request = std::min<std::size_t>(maxBytes, 1024u * 1024u);
        const ULONGLONG deadline = GetTickCount64() + timeoutMs;
        for (;;) {
            DWORD available = 0;
            if (PeekNamedPipe(input, nullptr, 0, nullptr, &available, nullptr) == FALSE) {
                const DWORD error = GetLastError();
                if (error == ERROR_BROKEN_PIPE || error == ERROR_PIPE_NOT_CONNECTED) {
                    return Result<std::vector<std::byte>>::success({});
                }
                return Result<std::vector<std::byte>>::failure("child process peek failed: " +
                                                               std::to_string(error));
            }
            if (available > 0) {
                const DWORD toRead = std::min<DWORD>(
                    available, static_cast<DWORD>(std::min<std::size_t>(request, 1024u * 1024u)));
                std::vector<std::byte> result(toRead);
                DWORD readBytes = 0;
                if (ReadFile(input, result.data(), toRead, &readBytes, nullptr) == FALSE) {
                    return Result<std::vector<std::byte>>::failure("child process read failed: " +
                                                                   std::to_string(GetLastError()));
                }
                result.resize(readBytes);
                return Result<std::vector<std::byte>>::success(std::move(result));
            }
            if (GetTickCount64() >= deadline) {
                return Result<std::vector<std::byte>>::failure("child process read timed out");
            }
            Sleep(1);
        }
    }

    void closeInput() noexcept override {
        if (namedPipe_ != nullptr) {
            return;
        }
        if (stdin_ != nullptr) {
            CloseHandle(stdin_);
            stdin_ = nullptr;
        }
    }

    Result<int> waitForExit(std::uint32_t timeoutMs) override {
        if (process_ == nullptr) {
            return Result<int>::failure("child process is not running");
        }
        const DWORD waitResult = WaitForSingleObject(process_, timeoutMs);
        if (waitResult == WAIT_TIMEOUT) {
            return Result<int>::failure("child process wait timed out");
        }
        if (waitResult != WAIT_OBJECT_0) {
            return Result<int>::failure("WaitForSingleObject failed: " +
                                        std::to_string(GetLastError()));
        }
        DWORD exitCode = 0;
        if (GetExitCodeProcess(process_, &exitCode) == FALSE) {
            return Result<int>::failure("GetExitCodeProcess failed: " +
                                        std::to_string(GetLastError()));
        }
        return Result<int>::success(static_cast<int>(exitCode));
    }

    void terminate() noexcept override {
        if (job_ != nullptr) {
            TerminateJobObject(job_, 1);
        } else if (process_ != nullptr) {
            TerminateProcess(process_, 1);
        }
    }

    std::uint32_t processId() const noexcept override { return processId_; }

  private:
    void release() noexcept {
        terminate();
        closeInput();
        if (stdin_ != nullptr) {
            CloseHandle(stdin_);
            stdin_ = nullptr;
        }
        if (stdout_ != nullptr) {
            CloseHandle(stdout_);
            stdout_ = nullptr;
        }
        if (namedPipe_ != nullptr) {
            CloseHandle(namedPipe_);
            namedPipe_ = nullptr;
        }
        if (job_ != nullptr) {
            CloseHandle(job_);
            job_ = nullptr;
        }
        if (process_ != nullptr) {
            CloseHandle(process_);
            process_ = nullptr;
        }
        processId_ = 0;
        if (appContainerOwned_ && !appContainerName_.empty()) {
            DeleteAppContainerProfile(appContainerName_.c_str());
        }
        appContainerName_.clear();
        appContainerOwned_ = false;
    }

    HANDLE job_ = nullptr;
    HANDLE process_ = nullptr;
    HANDLE stdin_ = nullptr;
    HANDLE stdout_ = nullptr;
    HANDLE namedPipe_ = nullptr;
    std::wstring appContainerName_;
    bool appContainerOwned_ = false;
    std::uint32_t processId_ = 0;
};

bool setLowMandatoryLabel(HANDLE object) {
    BYTE lowSid[SECURITY_MAX_SID_SIZE]{};
    DWORD lowSidBytes = sizeof(lowSid);
    if (CreateWellKnownSid(WinLowLabelSid, nullptr, lowSid, &lowSidBytes) == FALSE) {
        return false;
    }
    const DWORD aceBytes =
        static_cast<DWORD>(offsetof(SYSTEM_MANDATORY_LABEL_ACE, SidStart) + lowSidBytes);
    const DWORD aclBytes = static_cast<DWORD>(sizeof(ACL) + aceBytes + 16);
    std::vector<BYTE> storage(aclBytes);
    auto* acl = reinterpret_cast<PACL>(storage.data());
    if (InitializeAcl(acl, aclBytes, ACL_REVISION) == FALSE) {
        return false;
    }
    auto* ace = reinterpret_cast<SYSTEM_MANDATORY_LABEL_ACE*>(storage.data() + sizeof(ACL));
    ace->Header.AceType = SYSTEM_MANDATORY_LABEL_ACE_TYPE;
    ace->Header.AceFlags = 0;
    ace->Header.AceSize = static_cast<WORD>(aceBytes);
    ace->Mask = SYSTEM_MANDATORY_LABEL_NO_WRITE_UP;
    if (CopySid(lowSidBytes, &ace->SidStart, lowSid) == FALSE) {
        return false;
    }
    if (AddAce(acl, ACL_REVISION, MAXDWORD, ace, aceBytes) == FALSE) {
        return false;
    }
    return SetSecurityInfo(object, SE_KERNEL_OBJECT, LABEL_SECURITY_INFORMATION, nullptr, nullptr,
                           nullptr, acl) == ERROR_SUCCESS;
}

class Win32SharedMemory final : public ISharedMemory {
  public:
    ~Win32SharedMemory() override { close(); }

    Result<void> create(const SharedMemoryDesc& desc) override {
        close();
        if (desc.name.empty() || desc.bytes == 0) {
            return Result<void>::failure("shared memory name/size is invalid");
        }

        HANDLE token = nullptr;
        if (OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token) == FALSE) {
            return Result<void>::failure("OpenProcessToken failed: " +
                                         std::to_string(GetLastError()));
        }

        DWORD userBytes = 0;
        GetTokenInformation(token, TokenUser, nullptr, 0, &userBytes);
        std::vector<unsigned char> userStorage(userBytes);
        if (userBytes == 0 || GetTokenInformation(token, TokenUser, userStorage.data(), userBytes,
                                                  &userBytes) == FALSE) {
            const std::string error =
                "GetTokenInformation failed: " + std::to_string(GetLastError());
            CloseHandle(token);
            return Result<void>::failure(error);
        }
        CloseHandle(token);
        const auto* user = reinterpret_cast<const TOKEN_USER*>(userStorage.data());

        BYTE systemSid[SECURITY_MAX_SID_SIZE]{};
        DWORD systemSidBytes = sizeof(systemSid);
        if (CreateWellKnownSid(WinLocalSystemSid, nullptr, systemSid, &systemSidBytes) == FALSE) {
            return Result<void>::failure("CreateWellKnownSid failed: " +
                                         std::to_string(GetLastError()));
        }

        EXPLICIT_ACCESSW entries[3]{};
        DWORD entryCount = 2;
        const DWORD mappingAccess =
            desc.writable ? (FILE_MAP_READ | FILE_MAP_WRITE) : FILE_MAP_READ;
        entries[0].grfAccessPermissions = mappingAccess;
        entries[0].grfAccessMode = SET_ACCESS;
        entries[0].grfInheritance = NO_INHERITANCE;
        entries[0].Trustee.TrusteeForm = TRUSTEE_IS_SID;
        entries[0].Trustee.TrusteeType = TRUSTEE_IS_USER;
        entries[0].Trustee.ptstrName = reinterpret_cast<LPWSTR>(user->User.Sid);
        entries[1].grfAccessPermissions = mappingAccess;
        entries[1].grfAccessMode = SET_ACCESS;
        entries[1].grfInheritance = NO_INHERITANCE;
        entries[1].Trustee.TrusteeForm = TRUSTEE_IS_SID;
        entries[1].Trustee.TrusteeType = TRUSTEE_IS_WELL_KNOWN_GROUP;
        entries[1].Trustee.ptstrName = reinterpret_cast<LPWSTR>(systemSid);

        PSID appContainerSid = nullptr;
        if (!desc.appContainerName.empty()) {
            const std::wstring appContainerName = win32::toWide(desc.appContainerName);
            const HRESULT derived = DeriveAppContainerSidFromAppContainerName(
                appContainerName.c_str(), &appContainerSid);
            if (FAILED(derived)) {
                return Result<void>::failure("DeriveAppContainerSid failed: " +
                                             std::to_string(static_cast<unsigned long>(derived)));
            }
            entries[2].grfAccessPermissions = mappingAccess;
            entries[2].grfAccessMode = SET_ACCESS;
            entries[2].grfInheritance = NO_INHERITANCE;
            entries[2].Trustee.TrusteeForm = TRUSTEE_IS_SID;
            entries[2].Trustee.TrusteeType = TRUSTEE_IS_UNKNOWN;
            entries[2].Trustee.ptstrName = reinterpret_cast<LPWSTR>(appContainerSid);
            entryCount = 3;
        }

        PACL dacl = nullptr;
        if (SetEntriesInAclW(entryCount, entries, nullptr, &dacl) != ERROR_SUCCESS) {
            if (appContainerSid != nullptr) {
                FreeSid(appContainerSid);
            }
            return Result<void>::failure("SetEntriesInAcl failed: " +
                                         std::to_string(GetLastError()));
        }

        SECURITY_DESCRIPTOR descriptor{};
        if (InitializeSecurityDescriptor(&descriptor, SECURITY_DESCRIPTOR_REVISION) == FALSE ||
            SetSecurityDescriptorDacl(&descriptor, TRUE, dacl, FALSE) == FALSE) {
            const std::string error =
                "SetSecurityDescriptorDacl failed: " + std::to_string(GetLastError());
            LocalFree(dacl);
            if (appContainerSid != nullptr) {
                FreeSid(appContainerSid);
            }
            return Result<void>::failure(error);
        }

        SECURITY_ATTRIBUTES attributes{};
        attributes.nLength = sizeof(attributes);
        attributes.lpSecurityDescriptor = &descriptor;
        attributes.bInheritHandle = FALSE;
        const std::wstring wideName = win32::toWide(desc.name);
        const auto size = static_cast<unsigned long long>(desc.bytes);
        HANDLE mapping = CreateFileMappingW(INVALID_HANDLE_VALUE, &attributes, PAGE_READWRITE,
                                            static_cast<DWORD>(size >> 32),
                                            static_cast<DWORD>(size), wideName.c_str());
        const DWORD createError = GetLastError();
        LocalFree(dacl);
        if (appContainerSid != nullptr) {
            FreeSid(appContainerSid);
        }
        if (mapping == nullptr || createError == ERROR_ALREADY_EXISTS) {
            if (mapping != nullptr) {
                CloseHandle(mapping);
            }
            return Result<void>::failure("CreateFileMapping failed: " +
                                         std::to_string(createError));
        }
        if (desc.writable && !setLowMandatoryLabel(mapping)) {
            const std::string error =
                "SetSecurityInfo(low label) failed: " + std::to_string(GetLastError());
            CloseHandle(mapping);
            return Result<void>::failure(error);
        }

        void* view = MapViewOfFile(mapping, FILE_MAP_ALL_ACCESS, 0, 0, desc.bytes);
        if (view == nullptr) {
            const std::string error = "MapViewOfFile failed: " + std::to_string(GetLastError());
            CloseHandle(mapping);
            return Result<void>::failure(error);
        }

        mapping_ = mapping;
        view_ = view;
        size_ = desc.bytes;
        name_ = desc.name;
        return Result<void>::success();
    }

    Result<void> open(std::string_view name, std::size_t bytes, bool writable = false) override {
        close();
        if (name.empty() || bytes == 0) {
            return Result<void>::failure("shared memory name/size is invalid");
        }

        const std::wstring wideName = win32::toWide(name);
        const DWORD access = writable ? (FILE_MAP_READ | FILE_MAP_WRITE) : FILE_MAP_READ;
        HANDLE mapping = OpenFileMappingW(access, FALSE, wideName.c_str());
        if (mapping == nullptr) {
            return Result<void>::failure("OpenFileMapping failed: " +
                                         std::to_string(GetLastError()));
        }
        void* view = MapViewOfFile(mapping, access, 0, 0, bytes);
        if (view == nullptr) {
            const std::string error = "MapViewOfFile failed: " + std::to_string(GetLastError());
            CloseHandle(mapping);
            return Result<void>::failure(error);
        }

        mapping_ = mapping;
        view_ = view;
        size_ = bytes;
        name_.assign(name);
        return Result<void>::success();
    }

    std::span<std::byte> bytes() noexcept override {
        return std::span<std::byte>(static_cast<std::byte*>(view_), size_);
    }

    std::span<const std::byte> bytes() const noexcept override {
        return std::span<const std::byte>(static_cast<const std::byte*>(view_), size_);
    }

    std::size_t size() const noexcept override { return size_; }
    std::string_view name() const noexcept override { return name_; }

    void close() noexcept override {
        if (view_ != nullptr) {
            UnmapViewOfFile(view_);
            view_ = nullptr;
        }
        if (mapping_ != nullptr) {
            CloseHandle(mapping_);
            mapping_ = nullptr;
        }
        size_ = 0;
        name_.clear();
    }

  private:
    HANDLE mapping_ = nullptr;
    void* view_ = nullptr;
    std::size_t size_ = 0;
    std::string name_;
};

class Win32Clipboard final : public IClipboard {
  public:
    bool setText(std::string_view text) override {
        if (!OpenClipboard(nullptr)) {
            return false;
        }
        EmptyClipboard();

        const std::wstring wide = win32::toWide(text);
        const SIZE_T bytes = (wide.size() + 1) * sizeof(wchar_t);
        HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, bytes);
        if (memory == nullptr) {
            CloseClipboard();
            return false;
        }

        auto* destination = static_cast<wchar_t*>(GlobalLock(memory));
        if (destination == nullptr) {
            GlobalFree(memory);
            CloseClipboard();
            return false;
        }
        std::copy(wide.begin(), wide.end(), destination);
        destination[wide.size()] = L'\0';
        GlobalUnlock(memory);

        if (SetClipboardData(CF_UNICODETEXT, memory) == nullptr) {
            GlobalFree(memory);
            CloseClipboard();
            return false;
        }
        CloseClipboard();
        return true;
    }

    Result<std::string> getText() const override {
        if (!OpenClipboard(nullptr)) {
            return Result<std::string>::failure("OpenClipboard failed");
        }
        HANDLE handle = GetClipboardData(CF_UNICODETEXT);
        if (handle == nullptr) {
            CloseClipboard();
            return Result<std::string>::failure("clipboard has no text");
        }

        const auto* source = static_cast<const wchar_t*>(GlobalLock(handle));
        if (source == nullptr) {
            CloseClipboard();
            return Result<std::string>::failure("GlobalLock failed");
        }
        const std::string text = win32::toUtf8(source);
        GlobalUnlock(handle);
        CloseClipboard();
        return Result<std::string>::success(text);
    }
};

} // namespace

std::unique_ptr<IWindow> createWindow() { return std::make_unique<GlfwWindow>(); }

std::unique_ptr<IDynamicLibrary> createDynamicLibrary() {
    return std::make_unique<Win32DynamicLibrary>();
}

std::unique_ptr<IClipboard> createClipboard() { return std::make_unique<Win32Clipboard>(); }

std::unique_ptr<IProcess> createProcess() { return std::make_unique<Win32Process>(); }

std::unique_ptr<IChildProcess> createChildProcess() {
    return std::make_unique<Win32ChildProcess>();
}

std::unique_ptr<ISharedMemory> createSharedMemory() {
    return std::make_unique<Win32SharedMemory>();
}

} // namespace hbn::platform
