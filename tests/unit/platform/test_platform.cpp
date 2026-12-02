#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <string>
#include <system_error>
#include <variant>
#include <vector>

#include <hbn/platform/crash_handler.hpp>
#include <hbn/platform/paths.hpp>
#include <hbn/platform/platform.hpp>
#include <hbn/plugin/sandbox_command_wire.hpp>
#include <hbn/plugin/sandbox_event_wire.hpp>
#include <hbn/plugin/sandbox_ipc.hpp>
#include <hbn/plugin/sandbox_snapshot.hpp>

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#include <aclapi.h>
#include <sddl.h>
#include <userenv.h>
#include <windows.h>
#include <winsock2.h>
#include <ws2tcpip.h>
#endif

namespace {

std::string systemExecutable(const char* relativePath) {
    char* root = nullptr;
    std::size_t rootSize = 0;
    REQUIRE(_dupenv_s(&root, &rootSize, "SystemRoot") == 0);
    REQUIRE(root != nullptr);
    const std::string result = (std::filesystem::path(root) / relativePath).string();
    std::free(root);
    return result;
}

} // namespace

TEST_CASE("system locale is normalized for the editor") {
    const std::string locale = hbn::platform::systemLocale();
    CHECK((locale == "en" || locale == "zh-Hans"));
}

TEST_CASE("system CJK font path is usable when present") {
    const std::string path = hbn::platform::systemCjkFontPath();
    if (!path.empty()) {
        std::error_code error;
        CHECK(std::filesystem::is_regular_file(path, error));
        CHECK_FALSE(error);
    }
}

TEST_CASE("platform initializes headless without a window") {
    hbn::platform::Platform platform;
    hbn::platform::PlatformConfig config;
    config.headless = true;

    const hbn::Result<void> initialized = platform.initialize(config);
    REQUIRE(initialized.hasValue());
    CHECK(platform.initialized());
    CHECK(platform.services().window == nullptr);
    CHECK(platform.services().files != nullptr);

    platform.shutdown();
    CHECK_FALSE(platform.initialized());
    CHECK(platform.services().window == nullptr);
}

TEST_CASE("file system reads, writes, lists, and creates directories") {
    const auto files = hbn::platform::createFileSystem();
    REQUIRE(files != nullptr);

    std::error_code error;
    const std::filesystem::path directory =
        std::filesystem::temp_directory_path(error) / "hbn_platform_test";
    REQUIRE_FALSE(error);
    std::filesystem::remove_all(directory, error);
    error.clear();

    REQUIRE(files->createDirectories(directory.string()).hasValue());

    const std::filesystem::path file = directory / "sample.bin";
    const std::array<std::byte, 3> data{std::byte{1}, std::byte{2}, std::byte{3}};
    REQUIRE(files->writeFile(file.string(), data).hasValue());
    CHECK(files->exists(file.string()));

    const hbn::Result<std::vector<std::byte>> read = files->readFile(file.string());
    REQUIRE(read.hasValue());
    REQUIRE(read.value().size() == data.size());
    CHECK(read.value()[0] == std::byte{1});
    CHECK(read.value()[2] == std::byte{3});

    const hbn::Result<std::vector<hbn::platform::FileEntry>> entries =
        files->list(directory.string());
    REQUIRE(entries.hasValue());
    REQUIRE(entries.value().size() == 1);
    CHECK(entries.value()[0].name == "sample.bin");
    CHECK_FALSE(entries.value()[0].directory);
    CHECK(entries.value()[0].size == data.size());

    const std::filesystem::path replacement = directory / "replacement.bin";
    const std::array<std::byte, 2> replacementData{std::byte{4}, std::byte{5}};
    REQUIRE(files->writeFile(replacement.string(), replacementData).hasValue());
    REQUIRE(files->replaceFile(replacement.string(), file.string()).hasValue());
    CHECK_FALSE(files->exists(replacement.string()));
    const hbn::Result<std::vector<std::byte>> replaced = files->readFile(file.string());
    REQUIRE(replaced.hasValue());
    REQUIRE(replaced.value().size() == replacementData.size());
    CHECK(replaced.value()[0] == std::byte{4});
    REQUIRE(files->removeFile(file.string()).hasValue());
    CHECK_FALSE(files->exists(file.string()));

    std::filesystem::remove_all(directory, error);
}

#if defined(_WIN32)
TEST_CASE("dynamic library loads and resolves a symbol") {
    const auto library = hbn::platform::createDynamicLibrary();
    REQUIRE(library != nullptr);
    CHECK(library->load("kernel32.dll"));
    CHECK(library->loaded());
    CHECK(library->symbol("GetCurrentProcess") != nullptr);
    library->unload();
    CHECK_FALSE(library->loaded());
}

TEST_CASE("process returns the child exit code") {
    const auto process = hbn::platform::createProcess();
    REQUIRE(process != nullptr);

    hbn::platform::ProcessDesc desc;
    desc.commandLine = "cmd.exe /c exit 7";
    const hbn::Result<int> result = process->run(desc);
    REQUIRE(result.hasValue());
    CHECK(result.value() == 7);
}

TEST_CASE("child process starts in a job and returns its exit code") {
    const auto child = hbn::platform::createChildProcess();
    REQUIRE(child != nullptr);

    hbn::platform::ChildProcessDesc desc;
    desc.executable = systemExecutable("System32\\cmd.exe");
    desc.arguments = "/c exit 7";
    const hbn::Result<std::uint32_t> started = child->start(desc);
    const std::string startError = started.hasValue() ? std::string() : started.error();
    CAPTURE(startError);
    REQUIRE(started.hasValue());
    CHECK(started.value() > 0);
    CHECK(child->processId() == started.value());

    const hbn::Result<int> result = child->waitForExit(10000);
    REQUIRE(result.hasValue());
    CHECK(result.value() == 7);
    CHECK_FALSE(child->running());
}

TEST_CASE("child process rejects a relative executable") {
    const auto child = hbn::platform::createChildProcess();
    REQUIRE(child != nullptr);

    hbn::platform::ChildProcessDesc desc;
    desc.executable = "cmd.exe";
    const hbn::Result<std::uint32_t> started = child->start(desc);
    REQUIRE_FALSE(started.hasValue());
    CHECK(started.error().find("absolute") != std::string::npos);
}

TEST_CASE("child process can be terminated as a job") {
    const auto child = hbn::platform::createChildProcess();
    REQUIRE(child != nullptr);

    hbn::platform::ChildProcessDesc desc;
    desc.executable = systemExecutable("System32\\WindowsPowerShell\\v1.0\\powershell.exe");
    desc.arguments = "-NoProfile -NonInteractive -Command \"Start-Sleep -Seconds 5\"";
    const hbn::Result<std::uint32_t> started = child->start(desc);
    const std::string startError = started.hasValue() ? std::string() : started.error();
    CAPTURE(startError);
    REQUIRE(started.hasValue());
    CHECK(child->running());

    const hbn::Result<int> timeout = child->waitForExit(0);
    REQUIRE_FALSE(timeout.hasValue());
    CHECK(timeout.error().find("timed out") != std::string::npos);

    const hbn::Result<std::vector<std::byte>> readTimeout = child->read(16, 0);
    REQUIRE_FALSE(readTimeout.hasValue());
    CHECK(readTimeout.error().find("timed out") != std::string::npos);

    child->terminate();
    const hbn::Result<int> result = child->waitForExit(5000);
    REQUIRE(result.hasValue());
    CHECK_FALSE(child->running());
}

TEST_CASE("child process pipes stdout") {
    const auto child = hbn::platform::createChildProcess();
    REQUIRE(child != nullptr);

    hbn::platform::ChildProcessDesc desc;
    desc.executable = systemExecutable("System32\\cmd.exe");
    desc.arguments = "/c echo hello";
    REQUIRE(child->start(desc).hasValue());
    const hbn::Result<int> exit = child->waitForExit(10000);
    REQUIRE(exit.hasValue());
    CHECK(exit.value() == 0);

    const hbn::Result<std::vector<std::byte>> output = child->read(1024, 5000);
    REQUIRE(output.hasValue());
    const std::string text(reinterpret_cast<const char*>(output.value().data()),
                           output.value().size());
    CHECK(text.find("hello") != std::string::npos);
}

TEST_CASE("child process pipes stdin to the child") {
    const auto child = hbn::platform::createChildProcess();
    REQUIRE(child != nullptr);

    hbn::platform::ChildProcessDesc desc;
    desc.executable = systemExecutable("System32\\WindowsPowerShell\\v1.0\\powershell.exe");
    desc.arguments =
        "-NoProfile -NonInteractive -Command \"$input | ForEach-Object { Write-Output $_ }\"";
    desc.activeProcessLimit = 0;
    REQUIRE(child->start(desc).hasValue());

    const std::string input = "hello\n";
    const hbn::Result<std::size_t> written = child->write(
        std::span<const std::byte>(reinterpret_cast<const std::byte*>(input.data()), input.size()));
    REQUIRE(written.hasValue());
    CHECK(written.value() == input.size());
    child->closeInput();

    const hbn::Result<int> exit = child->waitForExit(10000);
    REQUIRE(exit.hasValue());
    const hbn::Result<std::vector<std::byte>> output = child->read(1024, 5000);
    REQUIRE(output.hasValue());
    const std::string text(reinterpret_cast<const char*>(output.value().data()),
                           output.value().size());
    CHECK(text.find("hello") != std::string::npos);
}

#if defined(HBN_SANDBOX_ECHO_CHILD)
TEST_CASE("child process exchanges a sandbox hello over pipes") {
    const auto child = hbn::platform::createChildProcess();
    REQUIRE(child != nullptr);

    hbn::platform::ChildProcessDesc desc;
    desc.executable = std::filesystem::absolute(HBN_SANDBOX_ECHO_CHILD).string();
    const hbn::Result<std::uint32_t> started = child->start(desc);
    REQUIRE(started.hasValue());

    hbn::plugin::sandbox::SandboxHello hello;
    hello.abiVersion = 1;
    hello.sessionId = 0x123456789abcdef0ull;
    hello.pluginHash = 0x0fedcba987654321ull;

    const auto payload = hbn::plugin::sandbox::encodeSandboxHello(hello);
    REQUIRE(payload.hasValue());
    const auto request = hbn::plugin::sandbox::encodeFrame(
        hbn::plugin::sandbox::IpcMessageType::Hello, 1, 0,
        std::span<const std::byte>(payload.value().data(), payload.value().size()));
    REQUIRE(request.hasValue());
    const auto written = child->write(request.value());
    REQUIRE(written.hasValue());
    CHECK(written.value() == request.value().size());
    child->closeInput();

    const auto exit = child->waitForExit(10000);
    REQUIRE(exit.hasValue());
    CHECK(exit.value() == 0);

    std::vector<std::byte> response;
    while (response.size() < request.value().size()) {
        const auto chunk = child->read(request.value().size() - response.size(), 5000);
        REQUIRE(chunk.hasValue());
        if (chunk.value().empty()) {
            break;
        }
        response.insert(response.end(), chunk.value().begin(), chunk.value().end());
    }
    REQUIRE(response.size() == request.value().size());

    const auto decoded = hbn::plugin::sandbox::decodeFrame(response);
    REQUIRE(decoded.hasValue());
    CHECK(decoded.value().frame.header.type == hbn::plugin::sandbox::IpcMessageType::Hello);
    const auto responseHello =
        hbn::plugin::sandbox::decodeSandboxHello(decoded.value().frame.payload);
    REQUIRE(responseHello.hasValue());
    hbn::plugin::sandbox::SandboxHandshakeExpectation expected;
    expected.abiVersion = hello.abiVersion;
    expected.sessionId = hello.sessionId;
    expected.pluginHash = hello.pluginHash;
    expected.processId = started.value();
    CHECK(hbn::plugin::sandbox::validateSandboxHello(responseHello.value(), expected).hasValue());
}
#endif
#endif

TEST_CASE("platform resolves user data and executable paths") {
    const hbn::Result<std::string> data = hbn::platform::userDataDirectory("hobi_new_test");
    REQUIRE(data.hasValue());
    CHECK(data.value().find("hobi_new_test") != std::string::npos);

    const hbn::Result<std::string> executable = hbn::platform::executablePath();
    REQUIRE(executable.hasValue());
    CHECK(std::filesystem::exists(executable.value()));

    const hbn::Result<std::string> directory = hbn::platform::executableDirectory();
    REQUIRE(directory.hasValue());
    CHECK(std::filesystem::is_directory(directory.value()));
}

#if defined(_WIN32)
TEST_CASE("crash handler writes a minidump") {
    const auto handler = hbn::platform::createCrashHandler();
    REQUIRE(handler != nullptr);

    std::error_code error;
    const std::filesystem::path directory =
        std::filesystem::temp_directory_path(error) / "hbn_platform_crash_test";
    REQUIRE_FALSE(error);
    std::filesystem::remove_all(directory, error);
    error.clear();

    std::string installError;
    REQUIRE(handler->install(directory.string(), &installError));
    CHECK(handler->installed());

    const hbn::Result<std::string> dump = handler->writeDump("unit-test");
    REQUIRE(dump.hasValue());
    CHECK(std::filesystem::exists(dump.value()));
    CHECK(std::filesystem::file_size(dump.value(), error) > 0);
    REQUIRE_FALSE(error);

    handler->uninstall();
    CHECK_FALSE(handler->installed());
    std::filesystem::remove_all(directory, error);
    REQUIRE_FALSE(error);
}
#endif

TEST_CASE("child process can start with a restricted low-integrity token") {
    const auto child = hbn::platform::createChildProcess();
    REQUIRE(child != nullptr);

    hbn::platform::ChildProcessDesc desc;
    desc.executable = systemExecutable("System32\\cmd.exe");
    desc.arguments = "/c exit 7";
    desc.security = hbn::platform::ChildProcessSecurity::RestrictedToken;
    const hbn::Result<std::uint32_t> started = child->start(desc);
    const std::string startError = started.hasValue() ? std::string() : started.error();
    CAPTURE(startError);
    REQUIRE(started.hasValue());

    const hbn::Result<int> result = child->waitForExit(10000);
    REQUIRE(result.hasValue());
    CHECK(result.value() == 7);
}

#if defined(HBN_SANDBOX_ECHO_CHILD)
TEST_CASE("sandbox hello works over pipes with a restricted child") {
    const auto child = hbn::platform::createChildProcess();
    REQUIRE(child != nullptr);

    hbn::platform::ChildProcessDesc desc;
    desc.executable = std::filesystem::absolute(HBN_SANDBOX_ECHO_CHILD).string();
    desc.security = hbn::platform::ChildProcessSecurity::RestrictedToken;
    const hbn::Result<std::uint32_t> started = child->start(desc);
    const std::string startError = started.hasValue() ? std::string() : started.error();
    CAPTURE(startError);
    REQUIRE(started.hasValue());

    hbn::plugin::sandbox::SandboxHello hello;
    hello.sessionId = 0x1234;
    hello.pluginHash = 0x5678;
    const auto payload = hbn::plugin::sandbox::encodeSandboxHello(hello);
    REQUIRE(payload.hasValue());
    const auto request = hbn::plugin::sandbox::encodeFrame(
        hbn::plugin::sandbox::IpcMessageType::Hello, 1, 0,
        std::span<const std::byte>(payload.value().data(), payload.value().size()));
    REQUIRE(request.hasValue());
    REQUIRE(child->write(request.value()).hasValue());
    child->closeInput();
    REQUIRE(child->waitForExit(10000).hasValue());

    const auto response = child->read(request.value().size(), 5000);
    REQUIRE(response.hasValue());
    REQUIRE(response.value().size() == request.value().size());
    const auto decoded = hbn::plugin::sandbox::decodeFrame(response.value());
    REQUIRE(decoded.hasValue());
    const auto responseHello =
        hbn::plugin::sandbox::decodeSandboxHello(decoded.value().frame.payload);
    REQUIRE(responseHello.hasValue());
    hbn::plugin::sandbox::SandboxHandshakeExpectation expected;
    expected.abiVersion = hello.abiVersion;
    expected.sessionId = hello.sessionId;
    expected.pluginHash = hello.pluginHash;
    expected.processId = started.value();
    CHECK(hbn::plugin::sandbox::validateSandboxHello(responseHello.value(), expected).hasValue());
}
#endif

#if defined(HBN_SANDBOX_ECHO_CHILD)
TEST_CASE("sandbox hello works over an ACL-protected named pipe") {
    const auto child = hbn::platform::createChildProcess();
    REQUIRE(child != nullptr);

    hbn::platform::ChildProcessDesc desc;
    desc.executable = std::filesystem::absolute(HBN_SANDBOX_ECHO_CHILD).string();
    desc.security = hbn::platform::ChildProcessSecurity::RestrictedToken;
    desc.transport = hbn::platform::ChildProcessTransport::NamedPipe;
    const hbn::Result<std::uint32_t> started = child->start(desc);
    const std::string startError = started.hasValue() ? std::string() : started.error();
    CAPTURE(startError);
    REQUIRE(started.hasValue());

    hbn::plugin::sandbox::SandboxHello hello;
    hello.sessionId = 0x9abc;
    hello.pluginHash = 0xdef0;
    const auto payload = hbn::plugin::sandbox::encodeSandboxHello(hello);
    REQUIRE(payload.hasValue());
    const auto request = hbn::plugin::sandbox::encodeFrame(
        hbn::plugin::sandbox::IpcMessageType::Hello, 1, 0,
        std::span<const std::byte>(payload.value().data(), payload.value().size()));
    REQUIRE(request.hasValue());
    REQUIRE(child->write(request.value()).hasValue());
    REQUIRE(child->waitForExit(10000).hasValue());

    const auto response = child->read(request.value().size(), 5000);
    REQUIRE(response.hasValue());
    REQUIRE(response.value().size() == request.value().size());
    const auto decoded = hbn::plugin::sandbox::decodeFrame(response.value());
    REQUIRE(decoded.hasValue());
    const auto responseHello =
        hbn::plugin::sandbox::decodeSandboxHello(decoded.value().frame.payload);
    REQUIRE(responseHello.hasValue());
    hbn::plugin::sandbox::SandboxHandshakeExpectation expected;
    expected.abiVersion = hello.abiVersion;
    expected.sessionId = hello.sessionId;
    expected.pluginHash = hello.pluginHash;
    expected.processId = started.value();
    CHECK(hbn::plugin::sandbox::validateSandboxHello(responseHello.value(), expected).hasValue());
}
#endif

TEST_CASE("shared memory creates a named read-only mapping") {
    static std::atomic<unsigned> sequence{0};
    const std::string name =
        "Local\\hbn_shm_test_" + std::to_string(sequence.fetch_add(1)) + "_" +
        std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
    const auto owner = hbn::platform::createSharedMemory();
    const auto reader = hbn::platform::createSharedMemory();
    REQUIRE(owner != nullptr);
    REQUIRE(reader != nullptr);

    hbn::platform::SharedMemoryDesc desc;
    desc.name = name;
    desc.bytes = 4096;
    REQUIRE(owner->create(desc).hasValue());
    CHECK(owner->size() == 4096);
    REQUIRE(owner->bytes().size() == 4096);
    owner->bytes()[0] = std::byte{0x5a};
    owner->bytes()[4095] = std::byte{0xa5};

    REQUIRE(reader->open(name, 4096).hasValue());
    REQUIRE(reader->bytes().size() == 4096);
    CHECK(reader->bytes()[0] == std::byte{0x5a});
    CHECK(reader->bytes()[4095] == std::byte{0xa5});

    reader->close();
    owner->close();
    CHECK(owner->size() == 0);
}

#if defined(HBN_SANDBOX_ECHO_CHILD)
TEST_CASE("sandbox child reads a shared-memory snapshot") {
    static std::atomic<unsigned> sequence{0};
    const std::string name =
        "Local\\hbn_snapshot_child_" + std::to_string(sequence.fetch_add(1)) + "_" +
        std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
    constexpr std::size_t kSlotBytes = 4096;
    const std::size_t totalBytes =
        sizeof(hbn::plugin::sandbox::SandboxSnapshotHeader) + 2 * kSlotBytes;

    const auto owner = hbn::platform::createSharedMemory();
    REQUIRE(owner != nullptr);
    hbn::platform::SharedMemoryDesc memoryDesc;
    memoryDesc.name = name;
    memoryDesc.bytes = totalBytes;
    REQUIRE(owner->create(memoryDesc).hasValue());
    hbn::plugin::sandbox::SandboxSnapshotWriter writer(*owner, kSlotBytes);
    REQUIRE(writer.initialize().hasValue());
    const std::vector<std::byte> snapshot{std::byte{1}, std::byte{2}, std::byte{3}, std::byte{4}};
    REQUIRE(writer.write(snapshot).hasValue());

    const auto child = hbn::platform::createChildProcess();
    REQUIRE(child != nullptr);
    hbn::platform::ChildProcessDesc desc;
    desc.executable = std::filesystem::absolute(HBN_SANDBOX_ECHO_CHILD).string();
    desc.security = hbn::platform::ChildProcessSecurity::RestrictedToken;
    desc.transport = hbn::platform::ChildProcessTransport::NamedPipe;
    desc.sharedMemoryName = name;
    desc.sharedMemoryBytes = totalBytes;
    const hbn::Result<std::uint32_t> started = child->start(desc);
    const std::string startError = started.hasValue() ? std::string() : started.error();
    CAPTURE(startError);
    REQUIRE(started.hasValue());

    hbn::plugin::sandbox::SandboxHello hello;
    hello.sessionId = 0x1111;
    const auto payload = hbn::plugin::sandbox::encodeSandboxHello(hello);
    REQUIRE(payload.hasValue());
    const auto request = hbn::plugin::sandbox::encodeFrame(
        hbn::plugin::sandbox::IpcMessageType::Hello, 1, 0,
        std::span<const std::byte>(payload.value().data(), payload.value().size()));
    REQUIRE(request.hasValue());
    REQUIRE(child->write(request.value()).hasValue());
    REQUIRE(child->waitForExit(10000).hasValue());

    const auto response = child->read(request.value().size(), 5000);
    REQUIRE(response.hasValue());
    REQUIRE(response.value().size() == request.value().size());
    const auto decoded = hbn::plugin::sandbox::decodeFrame(response.value());
    REQUIRE(decoded.hasValue());
    const auto responseHello =
        hbn::plugin::sandbox::decodeSandboxHello(decoded.value().frame.payload);
    REQUIRE(responseHello.hasValue());
    hbn::plugin::sandbox::SandboxHandshakeExpectation expected;
    expected.abiVersion = hello.abiVersion;
    expected.sessionId = hello.sessionId;
    expected.pluginHash = hbn::fnv1a64(std::span<const std::byte>(snapshot));
    expected.processId = started.value();
    CHECK(hbn::plugin::sandbox::validateSandboxHello(responseHello.value(), expected).hasValue());
}
#endif

TEST_CASE("child process can start in an app container") {
    const auto child = hbn::platform::createChildProcess();
    REQUIRE(child != nullptr);

    hbn::platform::ChildProcessDesc desc;
    desc.executable = systemExecutable("System32\\cmd.exe");
    desc.arguments = "/c exit 7";
    desc.security = hbn::platform::ChildProcessSecurity::AppContainer;
    const hbn::Result<std::uint32_t> started = child->start(desc);
    const std::string startError = started.hasValue() ? std::string() : started.error();
    CAPTURE(startError);
    REQUIRE(started.hasValue());

    const hbn::Result<int> result = child->waitForExit(10000);
    REQUIRE(result.hasValue());
    CHECK(result.value() == 7);
}

#if defined(_WIN32)
namespace {

bool grantAppContainerFileAccess(const std::filesystem::path& path, PSID sid) {
    std::wstring mutablePath = path.wstring();
    PACL oldDacl = nullptr;
    PSECURITY_DESCRIPTOR descriptor = nullptr;
    if (GetNamedSecurityInfoW(mutablePath.data(), SE_FILE_OBJECT, DACL_SECURITY_INFORMATION,
                              nullptr, nullptr, &oldDacl, nullptr, &descriptor) != ERROR_SUCCESS) {
        return false;
    }

    EXPLICIT_ACCESSW access{};
    access.grfAccessPermissions = FILE_GENERIC_READ | FILE_GENERIC_EXECUTE;
    access.grfAccessMode = GRANT_ACCESS;
    access.grfInheritance = NO_INHERITANCE;
    access.Trustee.TrusteeForm = TRUSTEE_IS_SID;
    access.Trustee.TrusteeType = TRUSTEE_IS_UNKNOWN;
    access.Trustee.ptstrName = reinterpret_cast<LPWSTR>(sid);

    PACL newDacl = nullptr;
    if (SetEntriesInAclW(1, &access, oldDacl, &newDacl) != ERROR_SUCCESS) {
        LocalFree(descriptor);
        return false;
    }
    const DWORD updated =
        SetNamedSecurityInfoW(mutablePath.data(), SE_FILE_OBJECT, DACL_SECURITY_INFORMATION,
                              nullptr, nullptr, newDacl, nullptr);
    LocalFree(newDacl);
    LocalFree(descriptor);
    return updated == ERROR_SUCCESS;
}

bool grantCurrentUserFileAccess(const std::filesystem::path& path) {
    HANDLE token = nullptr;
    if (OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token) == FALSE) {
        return false;
    }
    DWORD userBytes = 0;
    GetTokenInformation(token, TokenUser, nullptr, 0, &userBytes);
    std::vector<unsigned char> storage(userBytes);
    if (userBytes == 0 ||
        GetTokenInformation(token, TokenUser, storage.data(), userBytes, &userBytes) == FALSE) {
        CloseHandle(token);
        return false;
    }
    CloseHandle(token);
    const auto* user = reinterpret_cast<const TOKEN_USER*>(storage.data());
    return grantAppContainerFileAccess(path, user->User.Sid);
}
bool setSystemOnlyFileAcl(const std::filesystem::path& path) {
    std::array<std::byte, SECURITY_MAX_SID_SIZE> systemSid{};
    DWORD systemSidSize = static_cast<DWORD>(systemSid.size());
    if (CreateWellKnownSid(WinLocalSystemSid, nullptr, systemSid.data(), &systemSidSize) == FALSE) {
        return false;
    }

    EXPLICIT_ACCESSW access{};
    access.grfAccessPermissions = FILE_ALL_ACCESS;
    access.grfAccessMode = SET_ACCESS;
    access.grfInheritance = NO_INHERITANCE;
    access.Trustee.TrusteeForm = TRUSTEE_IS_SID;
    access.Trustee.TrusteeType = TRUSTEE_IS_UNKNOWN;
    access.Trustee.ptstrName = reinterpret_cast<LPWSTR>(systemSid.data());

    PACL acl = nullptr;
    if (SetEntriesInAclW(1, &access, nullptr, &acl) != ERROR_SUCCESS) {
        return false;
    }
    std::wstring mutablePath = path.wstring();
    const DWORD updated =
        SetNamedSecurityInfoW(mutablePath.data(), SE_FILE_OBJECT,
                              DACL_SECURITY_INFORMATION | PROTECTED_DACL_SECURITY_INFORMATION,
                              nullptr, nullptr, acl, nullptr);
    LocalFree(acl);
    return updated == ERROR_SUCCESS;
}

} // namespace
#endif

#if defined(_WIN32) && defined(HBN_SANDBOX_SHM_CHILD)
TEST_CASE("app container child exchanges a package-ACL named pipe and snapshot") {
    static std::atomic<unsigned> sequence{0};
    const std::wstring profileName = L"hbn-ac-shm-" + std::to_wstring(GetCurrentProcessId()) +
                                     L"-" + std::to_wstring(sequence.fetch_add(1));
    PSID packageSid = nullptr;
    const HRESULT created = CreateAppContainerProfile(profileName.c_str(), profileName.c_str(),
                                                      profileName.c_str(), nullptr, 0, &packageSid);
    REQUIRE(SUCCEEDED(created));
    REQUIRE(packageSid != nullptr);

    wchar_t* packagePathRaw = nullptr;
    wchar_t* packageSidText = nullptr;
    REQUIRE(ConvertSidToStringSidW(packageSid, &packageSidText) != FALSE);
    const HRESULT folderResult = GetAppContainerFolderPath(packageSidText, &packagePathRaw);
    LocalFree(packageSidText);
    REQUIRE(SUCCEEDED(folderResult));
    REQUIRE(packagePathRaw != nullptr);

    std::string profileNarrow;
    for (const wchar_t character : profileName) {
        profileNarrow.push_back(static_cast<char>(character));
    }

    const std::filesystem::path packagePath(packagePathRaw);
    LocalFree(packagePathRaw);
    const std::filesystem::path testDirectory = packagePath / "hbn_snapshot_test";
    std::error_code error;
    std::filesystem::create_directories(testDirectory, error);
    REQUIRE_FALSE(error);
    const std::filesystem::path helper = testDirectory / "sandbox_shm_child.exe";
    std::filesystem::copy_file(std::filesystem::path(HBN_SANDBOX_SHM_CHILD), helper,
                               std::filesystem::copy_options::overwrite_existing, error);
    REQUIRE_FALSE(error);

    const std::string memoryName =
        "Local\\hbn_ac_shm_" + std::to_string(sequence.fetch_add(1)) + "_" +
        std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
    const std::string resultMemoryName =
        "Local\\hbn_ac_result_" + std::to_string(sequence.fetch_add(1)) + "_" +
        std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
    constexpr std::size_t kSlotBytes = 4096;
    const std::size_t totalBytes =
        sizeof(hbn::plugin::sandbox::SandboxSnapshotHeader) + 2 * kSlotBytes;
    const auto owner = hbn::platform::createSharedMemory();
    REQUIRE(owner != nullptr);
    hbn::platform::SharedMemoryDesc memoryDesc;
    memoryDesc.name = memoryName;
    memoryDesc.bytes = totalBytes;
    memoryDesc.appContainerName = profileNarrow;
    REQUIRE(owner->create(memoryDesc).hasValue());
    const auto resultOwner = hbn::platform::createSharedMemory();
    REQUIRE(resultOwner != nullptr);
    hbn::platform::SharedMemoryDesc resultDesc;
    resultDesc.name = resultMemoryName;
    resultDesc.bytes = totalBytes;
    resultDesc.appContainerName = profileNarrow;
    resultDesc.writable = true;
    REQUIRE(resultOwner->create(resultDesc).hasValue());
    hbn::plugin::sandbox::SandboxSnapshotWriter writer(*owner, kSlotBytes);
    REQUIRE(writer.initialize().hasValue());
    const std::vector<std::byte> snapshot{std::byte{9}, std::byte{8}, std::byte{7}};
    REQUIRE(writer.write(snapshot).hasValue());
    const std::uint64_t expectedHash = hbn::fnv1a64(owner->bytes());

    auto child = hbn::platform::createChildProcess();
    REQUIRE(child != nullptr);
    hbn::platform::ChildProcessDesc desc;
    desc.executable = helper.string();
    desc.security = hbn::platform::ChildProcessSecurity::AppContainer;
    desc.appContainerName = profileNarrow;
    desc.transport = hbn::platform::ChildProcessTransport::NamedPipe;
    desc.sharedMemoryName = memoryName;
    desc.sharedMemoryBytes = totalBytes;
    desc.childSharedMemoryName = resultMemoryName;
    desc.childSharedMemoryBytes = totalBytes;
    const hbn::Result<std::uint32_t> started = child->start(desc);
    const std::string startError = started.hasValue() ? std::string() : started.error();
    CAPTURE(startError);
    REQUIRE(started.hasValue());
    const std::byte acknowledgement{};
    REQUIRE(child->write(std::span<const std::byte>(&acknowledgement, 1)).hasValue());

    const hbn::Result<int> exit = child->waitForExit(10000);
    REQUIRE(exit.hasValue());
    CHECK(exit.value() == 0);
    const hbn::Result<std::vector<std::byte>> output = child->read(8, 5000);
    REQUIRE(output.hasValue());
    REQUIRE(output.value().size() == 8);
    std::uint64_t actualHash = 0;
    std::memcpy(&actualHash, output.value().data(), sizeof(actualHash));
    CHECK(actualHash == expectedHash);

    hbn::plugin::sandbox::SandboxSnapshotReader resultReader(*resultOwner, kSlotBytes);
    const hbn::Result<std::vector<std::byte>> result = resultReader.read();
    REQUIRE(result.hasValue());
    REQUIRE(result.value().size() == 8);
    std::uint64_t resultHash = 0;
    std::memcpy(&resultHash, result.value().data(), sizeof(resultHash));
    CHECK(resultHash == expectedHash);

    child.reset();
    std::filesystem::remove_all(testDirectory, error);
    DeleteAppContainerProfile(profileName.c_str());
    FreeSid(packageSid);
}
#endif

#if defined(_WIN32) && defined(HBN_SANDBOX_IPC_CHILD)
TEST_CASE("sandbox child round trips a queued command and ack") {
    auto child = hbn::platform::createChildProcess();
    REQUIRE(child != nullptr);
    hbn::platform::ChildProcessDesc desc;
    desc.executable = HBN_SANDBOX_IPC_CHILD;
    desc.transport = hbn::platform::ChildProcessTransport::NamedPipe;
    const hbn::Result<std::uint32_t> started = child->start(desc);
    const std::string startError = started.hasValue() ? std::string() : started.error();
    CAPTURE(startError);
    REQUIRE(started.hasValue());

    hbn::plugin::sandbox::SandboxCommandQueue queue;
    hbn::plugin::sandbox::SandboxCommand commandData;
    commandData.kind = hbn::plugin::sandbox::SandboxCommandKind::CreateEntity;
    REQUIRE(queue.push(commandData).hasValue());
    const std::vector<hbn::plugin::sandbox::SandboxCommand> drained = queue.drain();
    REQUIRE(drained.size() == 1);
    const hbn::Result<std::vector<std::byte>> commandPayload =
        hbn::plugin::sandbox::encodeSandboxCommand(drained.front());
    REQUIRE(commandPayload.hasValue());
    const hbn::Result<std::vector<std::byte>> command =
        hbn::plugin::sandbox::encodeFrame(hbn::plugin::sandbox::IpcMessageType::Command, 7, 0,
                                          std::span<const std::byte>(commandPayload.value()));
    REQUIRE(command.hasValue());
    REQUIRE(child->write(std::span<const std::byte>(command.value())).hasValue());

    hbn::plugin::sandbox::IpcFrameStreamDecoder stream;
    std::vector<hbn::plugin::sandbox::IpcDecodedFrame> frames;
    while (frames.size() < 3) {
        const hbn::Result<std::vector<std::byte>> chunk = child->read(4096, 5000);
        REQUIRE(chunk.hasValue());
        REQUIRE(stream.append(std::span<const std::byte>(chunk.value())).hasValue());
        for (;;) {
            const auto next = stream.next();
            REQUIRE(next.hasValue());
            if (!next.value().has_value()) {
                break;
            }
            frames.push_back(std::move(next.value().value()));
        }
    }
    REQUIRE(frames.size() == 3);
    CHECK(frames[0].frame.header.type == hbn::plugin::sandbox::IpcMessageType::Ack);
    CHECK(frames[0].frame.header.sequence == 8);
    const hbn::Result<hbn::plugin::sandbox::SandboxCommandAck> ack =
        hbn::plugin::sandbox::decodeSandboxCommandAck(frames[0].frame.payload);
    REQUIRE(ack.hasValue());
    CHECK(ack.value().commandSequence == 7);
    CHECK(ack.value().status == hbn::plugin::sandbox::SandboxCommandStatus::Ok);
    CHECK(frames[1].frame.header.type == hbn::plugin::sandbox::IpcMessageType::Log);
    CHECK(frames[1].frame.header.sequence == 9);
    const auto logEvent = hbn::plugin::sandbox::decodeSandboxEventFrame(frames[1].frame);
    REQUIRE(logEvent.hasValue());
    const auto& parsedLog = std::get<hbn::plugin::sandbox::SandboxLogEvent>(logEvent.value());
    CHECK(parsedLog.level == hbn::plugin::sandbox::SandboxLogLevel::Info);
    CHECK(parsedLog.category == "sandbox");
    CHECK(parsedLog.message == "hbn-log");
    CHECK(frames[2].frame.header.type == hbn::plugin::sandbox::IpcMessageType::Heartbeat);
    CHECK(frames[2].frame.header.sequence == 10);
    const auto heartbeatEvent = hbn::plugin::sandbox::decodeSandboxEventFrame(frames[2].frame);
    REQUIRE(heartbeatEvent.hasValue());
    const auto& parsedHeartbeat =
        std::get<hbn::plugin::sandbox::SandboxHeartbeatEvent>(heartbeatEvent.value());
    CHECK(parsedHeartbeat.tick == 42);
    CHECK(parsedHeartbeat.frame == 7);
    CHECK(stream.bufferedBytes() == 0);
    const hbn::Result<int> exit = child->waitForExit(10000);
    REQUIRE(exit.hasValue());
    CHECK(exit.value() == 0);
}
#endif
#if defined(_WIN32) && defined(HBN_SANDBOX_PROBE_CHILD)
TEST_CASE("app container child respects file and network isolation") {
    static std::atomic<unsigned> sequence{0};
    const std::wstring profileName = L"hbn-ac-probe-" + std::to_wstring(GetCurrentProcessId()) +
                                     L"-" + std::to_wstring(sequence.fetch_add(1));
    PSID packageSid = nullptr;
    const HRESULT created = CreateAppContainerProfile(profileName.c_str(), profileName.c_str(),
                                                      profileName.c_str(), nullptr, 0, &packageSid);
    REQUIRE(SUCCEEDED(created));
    REQUIRE(packageSid != nullptr);
    PSID derivedPackageSid = nullptr;
    REQUIRE(SUCCEEDED(
        DeriveAppContainerSidFromAppContainerName(profileName.c_str(), &derivedPackageSid)));
    CHECK(EqualSid(packageSid, derivedPackageSid) != FALSE);
    FreeSid(derivedPackageSid);

    wchar_t* packagePathRaw = nullptr;
    wchar_t* packageSidText = nullptr;
    REQUIRE(ConvertSidToStringSidW(packageSid, &packageSidText) != FALSE);
    const HRESULT folderResult = GetAppContainerFolderPath(packageSidText, &packagePathRaw);
    LocalFree(packageSidText);
    REQUIRE(SUCCEEDED(folderResult));
    REQUIRE(packagePathRaw != nullptr);

    std::string profileNarrow;
    for (const wchar_t character : profileName) {
        profileNarrow.push_back(static_cast<char>(character));
    }

    const std::filesystem::path packagePath(packagePathRaw);
    LocalFree(packagePathRaw);
    const std::filesystem::path testDirectory = packagePath / "hbn_probe_test";
    std::error_code error;
    std::filesystem::create_directories(testDirectory, error);
    REQUIRE_FALSE(error);
    const std::filesystem::path helper = testDirectory / "sandbox_probe_child.exe";
    std::filesystem::copy_file(std::filesystem::path(HBN_SANDBOX_PROBE_CHILD), helper,
                               std::filesystem::copy_options::overwrite_existing, error);
    REQUIRE_FALSE(error);

    const std::filesystem::path probeDirectory = testDirectory / "probe";
    std::filesystem::create_directories(probeDirectory, error);
    REQUIRE_FALSE(error);
    const std::filesystem::path probeFile = probeDirectory / "probe.txt";

    hbn::platform::ChildProcessDesc desc;
    desc.executable = helper.string();
    desc.workingDirectory = packagePath.string();
    desc.security = hbn::platform::ChildProcessSecurity::AppContainer;
    desc.appContainerName = profileNarrow;

    auto creator = hbn::platform::createChildProcess();
    REQUIRE(creator != nullptr);
    desc.arguments = "--create \"" + probeFile.string() + "\"";
    const hbn::Result<std::uint32_t> creatorStarted = creator->start(desc);
    const std::string creatorError =
        creatorStarted.hasValue() ? std::string() : creatorStarted.error();
    CAPTURE(creatorError);
    REQUIRE(creatorStarted.hasValue());
    const hbn::Result<int> creatorExit = creator->waitForExit(10000);
    REQUIRE(creatorExit.hasValue());
    CHECK(creatorExit.value() == 0);
    creator.reset();

    REQUIRE(setSystemOnlyFileAcl(probeFile));
    desc.arguments = "\"" + probeFile.string() + "\"";

    auto firstChild = hbn::platform::createChildProcess();
    REQUIRE(firstChild != nullptr);
    const hbn::Result<std::uint32_t> firstStarted = firstChild->start(desc);
    const std::string firstError = firstStarted.hasValue() ? std::string() : firstStarted.error();
    CAPTURE(firstError);
    REQUIRE(firstStarted.hasValue());
    const hbn::Result<int> firstExit = firstChild->waitForExit(10000);
    REQUIRE(firstExit.hasValue());
    CHECK(firstExit.value() == 10);
    firstChild.reset();

    REQUIRE(grantCurrentUserFileAccess(probeFile));
    auto secondChild = hbn::platform::createChildProcess();
    REQUIRE(secondChild != nullptr);
    const hbn::Result<std::uint32_t> secondStarted = secondChild->start(desc);
    const std::string secondError =
        secondStarted.hasValue() ? std::string() : secondStarted.error();
    CAPTURE(secondError);
    REQUIRE(secondStarted.hasValue());
    const hbn::Result<int> secondExit = secondChild->waitForExit(10000);
    REQUIRE(secondExit.hasValue());
    CHECK(secondExit.value() == 10);
    secondChild.reset();

    REQUIRE(grantAppContainerFileAccess(probeFile, packageSid));
    auto thirdChild = hbn::platform::createChildProcess();
    REQUIRE(thirdChild != nullptr);
    const hbn::Result<std::uint32_t> thirdStarted = thirdChild->start(desc);
    const std::string thirdError = thirdStarted.hasValue() ? std::string() : thirdStarted.error();
    CAPTURE(thirdError);
    REQUIRE(thirdStarted.hasValue());
    const hbn::Result<int> thirdExit = thirdChild->waitForExit(10000);
    REQUIRE(thirdExit.hasValue());
    CHECK(thirdExit.value() == 12);
    thirdChild.reset();
    WSADATA wsaData{};
    REQUIRE(WSAStartup(MAKEWORD(2, 2), &wsaData) == 0);
    SOCKET listener = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    REQUIRE(listener != INVALID_SOCKET);
    sockaddr_in listenAddress{};
    listenAddress.sin_family = AF_INET;
    listenAddress.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    listenAddress.sin_port = 0;
    REQUIRE(bind(listener, reinterpret_cast<const sockaddr*>(&listenAddress),
                 sizeof(listenAddress)) == 0);
    int listenAddressBytes = sizeof(listenAddress);
    REQUIRE(getsockname(listener, reinterpret_cast<sockaddr*>(&listenAddress),
                        &listenAddressBytes) == 0);
    REQUIRE(listen(listener, SOMAXCONN) == 0);
    const unsigned short listenPort = ntohs(listenAddress.sin_port);
    desc.arguments = "--network " + std::to_string(listenPort);

    auto networkChild = hbn::platform::createChildProcess();
    REQUIRE(networkChild != nullptr);
    const hbn::Result<std::uint32_t> networkStarted = networkChild->start(desc);
    const std::string networkError =
        networkStarted.hasValue() ? std::string() : networkStarted.error();
    CAPTURE(networkError);
    REQUIRE(networkStarted.hasValue());
    const hbn::Result<int> networkExit = networkChild->waitForExit(10000);
    REQUIRE(networkExit.hasValue());
    CAPTURE(networkExit.value());
    CHECK((networkExit.value() == 50 || networkExit.value() == 51 || networkExit.value() == 52 ||
           networkExit.value() == 55));
    networkChild.reset();
    closesocket(listener);
    WSACleanup();
    std::filesystem::remove_all(probeDirectory, error);
    std::filesystem::remove_all(testDirectory, error);
    DeleteAppContainerProfile(profileName.c_str());
    FreeSid(packageSid);
}
#endif
