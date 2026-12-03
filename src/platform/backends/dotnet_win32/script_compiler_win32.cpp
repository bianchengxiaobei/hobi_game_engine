#include "script_compiler_backend.hpp"

#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

#define NOMINMAX
#include <windows.h>

namespace hbn::script::detail {
namespace {

void setError(std::string* error, const std::string& message) {
    if (error != nullptr) {
        *error = message;
    }
}

std::wstring widen(const std::string& text) {
    if (text.empty()) {
        return {};
    }
    const int length =
        MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0);
    if (length <= 0) {
        return {};
    }
    std::wstring result(static_cast<std::size_t>(length), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), result.data(),
                        length);
    return result;
}

std::wstring quoteArgument(const std::wstring& argument) {
    if (argument.find_first_of(L" \t\n\v\"") == std::wstring::npos) {
        return argument;
    }
    std::wstring result(1, L'"');
    std::size_t backslashes = 0;
    for (const wchar_t character : argument) {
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
        result.append(backslashes, L'\\');
        backslashes = 0;
        result.push_back(character);
    }
    result.append(backslashes * 2, L'\\');
    result.push_back(L'"');
    return result;
}

std::string readFile(const std::filesystem::path& path) {
    std::ifstream input(path, std::ios::binary);
    if (!input) {
        return {};
    }
    return std::string(std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>());
}

bool waitForProcess(HANDLE process, DWORD& exitCode) {
    if (WaitForSingleObject(process, INFINITE) != WAIT_OBJECT_0) {
        return false;
    }
    return GetExitCodeProcess(process, &exitCode) != 0;
}

} // namespace

bool runScriptBuild(const ScriptBuildRequest& request, ScriptBuildProcessResult& result,
                    std::string* error) {
    wchar_t tempPath[MAX_PATH]{};
    wchar_t tempFile[MAX_PATH]{};
    if (GetTempPathW(MAX_PATH, tempPath) == 0 ||
        GetTempFileNameW(tempPath, L"hbn", 0, tempFile) == 0) {
        setError(error, "failed to create a temporary script build log path");
        return false;
    }

    SECURITY_ATTRIBUTES attributes{};
    attributes.nLength = sizeof(attributes);
    attributes.bInheritHandle = TRUE;
    const HANDLE log = CreateFileW(tempFile, GENERIC_WRITE, FILE_SHARE_READ, &attributes,
                                   CREATE_ALWAYS, FILE_ATTRIBUTE_TEMPORARY, nullptr);
    if (log == INVALID_HANDLE_VALUE) {
        DeleteFileW(tempFile);
        setError(error, "failed to create script build log");
        return false;
    }

    std::wstring commandLine = quoteArgument(
        widen(request.dotnetExecutable.empty() ? std::string("dotnet") : request.dotnetExecutable));
    commandLine += L" build ";
    commandLine += quoteArgument(std::filesystem::path(request.projectPath).wstring());
    commandLine += L" --configuration ";
    commandLine += quoteArgument(
        widen(request.configuration.empty() ? std::string("Release") : request.configuration));
    commandLine += L" --output ";
    commandLine += quoteArgument(std::filesystem::path(request.outputDirectory).wstring());
    if (!request.scriptingAssemblyPath.empty()) {
        commandLine += L" -p:HobiScriptingPath=";
        commandLine +=
            quoteArgument(std::filesystem::path(request.scriptingAssemblyPath).wstring());
    }
    commandLine += L" --nologo";

    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    startup.dwFlags = STARTF_USESTDHANDLES;
    startup.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
    startup.hStdOutput = log;
    startup.hStdError = log;

    PROCESS_INFORMATION process{};
    std::wstring mutableCommand = commandLine;
    const BOOL started = CreateProcessW(nullptr, mutableCommand.data(), nullptr, nullptr, TRUE,
                                        CREATE_NO_WINDOW, nullptr, nullptr, &startup, &process);
    CloseHandle(log);
    if (!started) {
        DeleteFileW(tempFile);
        setError(error, "failed to launch dotnet build");
        return false;
    }

    DWORD code = 1;
    const bool waited = waitForProcess(process.hProcess, code);
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    result.output = readFile(tempFile);
    DeleteFileW(tempFile);
    if (!waited) {
        setError(error, "dotnet build wait failed");
        return false;
    }
    result.exitCode = static_cast<int>(code);
    return true;
}

} // namespace hbn::script::detail
