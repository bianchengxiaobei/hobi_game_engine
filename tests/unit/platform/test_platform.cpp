#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <memory>
#include <string>
#include <system_error>
#include <variant>
#include <vector>

#include <hbn/platform/crash_handler.hpp>
#include <hbn/platform/paths.hpp>
#include <hbn/platform/platform.hpp>
#include <hbn/platform/process_memory.hpp>
#include <hbn/plugin/sandbox_asset_bridge.hpp>
#include <hbn/plugin/sandbox_command_wire.hpp>
#include <hbn/plugin/sandbox_component_snapshot.hpp>
#include <hbn/plugin/sandbox_event_wire.hpp>
#include <hbn/plugin/sandbox_hash.hpp>
#include <hbn/plugin/sandbox_host_controller.hpp>
#include <hbn/plugin/sandbox_host_session.hpp>
#include <hbn/plugin/sandbox_ipc.hpp>
#include <hbn/plugin/sandbox_plugin_runtime.hpp>
#include <hbn/plugin/sandbox_snapshot.hpp>
#include <hbn/plugin/sandbox_world_applier.hpp>
#include <hbn/world/world.hpp>

#include "hello_component.h"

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

struct HostSpin {
    float speed = 0.0f;
    float angle = 0.0f;
};

struct UnauthorizedHostProbe {
    std::uint32_t value = 0;
};

constexpr std::uint64_t kUnauthorizedHostType = 0x554e4155544831ull;

bool isNull(entt::entity entity) { return entity == entt::null; }

std::string systemExecutable(const char* relativePath) {
    char* root = nullptr;
    std::size_t rootSize = 0;
    REQUIRE(_dupenv_s(&root, &rootSize, "SystemRoot") == 0);
    REQUIRE(root != nullptr);
    const std::string result = (std::filesystem::path(root) / relativePath).string();
    std::free(root);
    return result;
}

std::unique_ptr<hbn::plugin::sandbox::SandboxAssetBridge>
makeSandboxAssetBridge(const std::filesystem::path& resolvedPath) {
    hbn::plugin::sandbox::SandboxAssetBridgeConfig config;
    config.allowedRoots = {resolvedPath.parent_path().string()};
    config.backend.load = [resolvedPath](std::string_view) {
        return hbn::Result<hbn::plugin::sandbox::SandboxAssetRecord>::success(
            hbn::plugin::sandbox::SandboxAssetRecord{1, resolvedPath.string()});
    };
    config.backend.release = [](std::uint64_t) {};
    auto bridge = std::make_unique<hbn::plugin::sandbox::SandboxAssetBridge>(std::move(config));
    REQUIRE(bridge->initialize().hasValue());
    return bridge;
}

bool isSandboxAssetCommand(hbn::plugin::sandbox::SandboxCommandKind kind) {
    return hbn::plugin::sandbox::isSandboxAssetCommandKind(kind);
}

} // namespace

TEST_CASE("sandbox sha256 matches known vectors") {
    const auto digest = [](std::string_view text) {
        return hbn::plugin::sandbox::sha256Hex(std::span<const std::byte>(
            reinterpret_cast<const std::byte*>(text.data()), text.size()));
    };
    CHECK(digest("") == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
    CHECK(digest("abc") == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    CHECK(digest("hello") == "2cf24dba5fb0a30e26e83b2ac5b9e29e1b161e5c1fa7425e73043362938b9824");
    CHECK(hbn::plugin::sandbox::isSha256Hex(std::string(64, 'a')));
    CHECK_FALSE(hbn::plugin::sandbox::isSha256Hex("not-a-hash"));
}

TEST_CASE("process memory reports the current process usage") {
    const hbn::platform::ProcessMemoryStats stats = hbn::platform::processMemoryStats();
#if defined(_WIN32)
    CHECK(stats.workingSetBytes > 0);
    CHECK(stats.privateBytes > 0);
#else
    CHECK(stats.workingSetBytes == 0);
    CHECK(stats.privateBytes == 0);
#endif
}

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
#if defined(_WIN32) && defined(HBN_SANDBOX_ECHO_CHILD)
TEST_CASE("sandbox host session performs a hello handshake with an echo child") {
    auto child = hbn::platform::createChildProcess();
    REQUIRE(child != nullptr);
    hbn::plugin::sandbox::SandboxHostSession session(std::move(child));

    hbn::plugin::sandbox::SandboxHostSessionConfig config;
    config.child.executable = std::filesystem::absolute(HBN_SANDBOX_ECHO_CHILD).string();
    config.child.transport = hbn::platform::ChildProcessTransport::NamedPipe;
    config.expected.abiVersion = 1;
    config.expected.sessionId = 0x1122334455667788ull;
    config.expected.pluginHash = 0x8877665544332211ull;
    config.expected.processId = 0;
    REQUIRE(session.start(config).hasValue());
    CHECK(session.processId() != 0);

    const hbn::Result<int> exit = session.waitForExit(10000);
    REQUIRE(exit.hasValue());
    CHECK(exit.value() == 0);
}
#endif

#if defined(_WIN32) && defined(HBN_SANDBOX_IPC_CHILD)
TEST_CASE("sandbox host session routes command ack and typed events") {
    auto child = hbn::platform::createChildProcess();
    REQUIRE(child != nullptr);
    hbn::plugin::sandbox::SandboxHostSession session(std::move(child));

    hbn::plugin::sandbox::SandboxHostSessionConfig config;
    config.child.executable = HBN_SANDBOX_IPC_CHILD;
    config.child.transport = hbn::platform::ChildProcessTransport::NamedPipe;
    config.handshake = false;
    REQUIRE(session.start(config).hasValue());

    hbn::plugin::sandbox::SandboxCommand command;
    command.kind = hbn::plugin::sandbox::SandboxCommandKind::CreateEntity;
    REQUIRE(session.sendCommand(command).hasValue());
    const hbn::Result<hbn::plugin::sandbox::SandboxCommandAck> ack = session.waitForAck(5000);
    REQUIRE(ack.hasValue());
    CHECK(ack.value().commandSequence == session.lastCommandSequence());
    CHECK(ack.value().status == hbn::plugin::sandbox::SandboxCommandStatus::Ok);

    const auto logEvent = session.readEvent(5000);
    REQUIRE(logEvent.hasValue());
    REQUIRE(logEvent.value().has_value());
    CHECK(std::holds_alternative<hbn::plugin::sandbox::SandboxLogEvent>(logEvent.value().value()));
    const auto heartbeatEvent = session.readEvent(5000);
    REQUIRE(heartbeatEvent.hasValue());
    REQUIRE(heartbeatEvent.value().has_value());
    CHECK(std::holds_alternative<hbn::plugin::sandbox::SandboxHeartbeatEvent>(
        heartbeatEvent.value().value()));

    const hbn::Result<int> exit = session.waitForExit(10000);
    REQUIRE(exit.hasValue());
    CHECK(exit.value() == 0);
}
#endif

#if defined(_WIN32) && defined(HBN_PLUGIN_HOST) && defined(HBN_HELLO_PLUGIN)
TEST_CASE("sandbox host controller stops and restarts the plugin host") {
    hbn::plugin::sandbox::SandboxHostController controller(
        [] { return hbn::platform::createChildProcess(); });
    hbn::plugin::sandbox::SandboxHostControllerConfig config;
    config.session.child.executable = std::filesystem::absolute(HBN_PLUGIN_HOST).string();
    config.session.child.arguments =
        "--plugin \"" + std::filesystem::absolute(HBN_HELLO_PLUGIN).string() + "\"";
    config.session.child.transport = hbn::platform::ChildProcessTransport::NamedPipe;
    config.session.expected.abiVersion = 1;
    config.session.expected.sessionId = 0x2233445566778899ull;
    config.session.expected.pluginHash = 0x9988776655443322ull;
    config.shutdownTimeoutMs = 5000;
    config.pollSliceMs = 10;
    config.terminateWaitMs = 2000;

    const auto assetBridge = makeSandboxAssetBridge(std::filesystem::absolute(HBN_HELLO_PLUGIN));
    const auto handler =
        [&assetBridge](const hbn::plugin::sandbox::SandboxReceivedCommand& received)
        -> hbn::Result<hbn::plugin::sandbox::SandboxCommandOutcome> {
        if (isSandboxAssetCommand(received.command.kind)) {
            return assetBridge->handle(received);
        }
        hbn::plugin::sandbox::SandboxCommandOutcome outcome;
        if (received.command.kind == hbn::plugin::sandbox::SandboxCommandKind::CreateEntity) {
            outcome.entity = 1;
        }
        return hbn::Result<hbn::plugin::sandbox::SandboxCommandOutcome>::success(outcome);
    };

    const auto serviceAttach = [&] {
        for (int index = 0; index < 4; ++index) {
            const auto command = controller.readCommand(5000);
            REQUIRE(command.hasValue());
            REQUIRE(command.value().has_value());
            const auto outcome = handler(command.value().value());
            REQUIRE(outcome.hasValue());
            REQUIRE(controller
                        .sendAck(command.value().value().sequence, outcome.value().status,
                                 outcome.value().entity)
                        .hasValue());
        }
        const auto attached = controller.readEvent(5000);
        REQUIRE(attached.hasValue());
        REQUIRE(attached.value().has_value());
        REQUIRE(std::holds_alternative<hbn::plugin::sandbox::SandboxLogEvent>(
            attached.value().value()));
        CHECK(std::get<hbn::plugin::sandbox::SandboxLogEvent>(attached.value().value()).message ==
              "plugin attached");
    };

    const auto startResult = controller.start(config);
    const std::string startError = startResult.hasValue() ? std::string() : startResult.error();
    CAPTURE(startError);
    REQUIRE(startResult.hasValue());
    CHECK(controller.state() == hbn::plugin::sandbox::SandboxHostState::Running);
    serviceAttach();
    REQUIRE(controller.stop(handler).hasValue());
    CHECK(controller.state() == hbn::plugin::sandbox::SandboxHostState::Stopped);
    REQUIRE(controller.exitCode().has_value());
    CHECK(*controller.exitCode() == 0);
    CHECK_FALSE(controller.running());
    assetBridge->releaseAll();

    REQUIRE(controller.restart(handler).hasValue());
    CHECK(controller.state() == hbn::plugin::sandbox::SandboxHostState::Running);
    serviceAttach();
    REQUIRE(controller.stop(handler).hasValue());
    CHECK(controller.state() == hbn::plugin::sandbox::SandboxHostState::Stopped);
}

TEST_CASE("sandbox plugin runtime loads, ticks, and stops a plugin") {
    const std::filesystem::path pluginPath = std::filesystem::absolute(HBN_HELLO_PLUGIN);
    hbn::plugin::sandbox::SandboxPluginRuntimeConfig config;
    config.hostExecutable = std::filesystem::absolute(HBN_PLUGIN_HOST).string();
    config.pluginPath = pluginPath.string();
    config.allowedPluginRoots = {pluginPath.parent_path().string()};
    config.security = hbn::platform::ChildProcessSecurity::RestrictedToken;
    config.attachTimeoutMs = 5000;
    config.frameTimeoutMs = 5000;
    config.stopTimeoutMs = 5000;
    config.assetBridge.allowedRoots = {pluginPath.parent_path().string()};
    config.assetBridge.backend.load = [pluginPath](std::string_view) {
        return hbn::Result<hbn::plugin::sandbox::SandboxAssetRecord>::success(
            hbn::plugin::sandbox::SandboxAssetRecord{1, pluginPath.string()});
    };
    config.assetBridge.backend.release = [](std::uint64_t) {};

    hbn::plugin::sandbox::SandboxComponentBinding binding;
    binding.typeId = hello_spin_type_id();
    binding.size = sizeof(HostSpin);
    binding.write = [](entt::registry& registry, entt::entity entity,
                       std::span<const std::byte> bytes) {
        auto& spin = registry.get_or_emplace<HostSpin>(entity);
        if (bytes.size() >= sizeof(spin)) {
            std::memcpy(&spin, bytes.data(), sizeof(spin));
        }
    };
    binding.remove = [](entt::registry& registry, entt::entity entity) {
        registry.remove<HostSpin>(entity);
    };
    binding.read = [](const entt::registry& registry, entt::entity entity,
                      std::span<std::byte> bytes) {
        const HostSpin* spin = registry.try_get<HostSpin>(entity);
        if (spin == nullptr || bytes.size() < sizeof(*spin)) {
            return false;
        }
        std::memcpy(bytes.data(), spin, sizeof(*spin));
        return true;
    };
    config.componentBindings.push_back(std::move(binding));

    hbn::World world;
    hbn::plugin::sandbox::SandboxPluginRuntime runtime;
    const hbn::Result<void> started = runtime.start(world, std::move(config));
    const std::string startError = started.hasValue() ? std::string() : started.error();
    CAPTURE(startError);
    REQUIRE(started.hasValue());
    CHECK(runtime.ready());
    CHECK(runtime.assetCount() == 1);

    auto view = world.registry().view<HostSpin>();
    REQUIRE(view.begin() != view.end());
    const entt::entity entity = *view.begin();
    auto& spin = view.get<HostSpin>(entity);
    spin.angle = 2.0f;

    const auto frameResult = runtime.beginFrame(0.5f);
    const std::string frameError = frameResult.hasValue() ? std::string() : frameResult.error();
    CAPTURE(frameError);
    CAPTURE(runtime.lastError());
    REQUIRE(frameResult.hasValue());
    CHECK(spin.angle == doctest::Approx(2.5f));
    REQUIRE(runtime.stop().hasValue());
    CHECK_FALSE(runtime.ready());
    CHECK_FALSE(runtime.running());
    world.endFrame();
    const auto finalView = world.registry().view<HostSpin>();
    CHECK(finalView.begin() == finalView.end());
}

#if defined(_WIN32) && defined(HBN_PLUGIN_HOST) && defined(HBN_DEPENDENCY_PLUGIN) &&               \
    defined(HBN_PLUGIN_DEPENDENCY_DIR)
TEST_CASE("sandbox plugin runtime loads dependencies from allowed roots") {
    const std::filesystem::path pluginPath = std::filesystem::absolute(HBN_DEPENDENCY_PLUGIN);
    const std::filesystem::path dependencyRoot =
        std::filesystem::absolute(HBN_PLUGIN_DEPENDENCY_DIR);
    CHECK_FALSE(dependencyRoot == pluginPath.parent_path());
    const hbn::Result<std::string> expectedHash = hbn::plugin::sandbox::sha256FileHex(pluginPath);
    REQUIRE(expectedHash.hasValue());
    hbn::plugin::sandbox::SandboxPluginRuntimeConfig config;
    config.hostExecutable = std::filesystem::absolute(HBN_PLUGIN_HOST).string();
    config.pluginPath = pluginPath.string();
    config.expectedPluginSha256 = expectedHash.value();
    config.allowedPluginRoots = {pluginPath.parent_path().string(), dependencyRoot.string()};
    config.security = hbn::platform::ChildProcessSecurity::RestrictedToken;
    bool dependencyLogSeen = false;
    config.logSink = [&dependencyLogSeen](const hbn::plugin::sandbox::SandboxLogEvent& event) {
        if (event.message == "dependency plugin attached") {
            dependencyLogSeen = true;
        }
    };

    hbn::World world;
    hbn::plugin::sandbox::SandboxPluginRuntime runtime;
    const hbn::Result<void> started = runtime.start(world, std::move(config));
    const std::string startError = started.hasValue() ? std::string() : started.error();
    CAPTURE(startError);
    REQUIRE(started.hasValue());
    CHECK(runtime.ready());
    CHECK(dependencyLogSeen);
    REQUIRE(runtime.stop().hasValue());
}
#endif

#if defined(_WIN32) && defined(HBN_PLUGIN_HOST) && defined(HBN_DEPENDENCY_PLUGIN)
TEST_CASE("sandbox plugin runtime rejects a plugin SHA-256 mismatch") {
    const std::filesystem::path pluginPath = std::filesystem::absolute(HBN_DEPENDENCY_PLUGIN);
    hbn::plugin::sandbox::SandboxPluginRuntimeConfig config;
    config.hostExecutable = std::filesystem::absolute(HBN_PLUGIN_HOST).string();
    config.pluginPath = pluginPath.string();
    config.expectedPluginSha256 = std::string(64, '0');
    config.allowedPluginRoots = {pluginPath.parent_path().string()};
    config.security = hbn::platform::ChildProcessSecurity::RestrictedToken;

    hbn::World world;
    hbn::plugin::sandbox::SandboxPluginRuntime runtime;
    const hbn::Result<void> started = runtime.start(world, std::move(config));
    REQUIRE_FALSE(started.hasValue());
    CHECK(started.error().find("SHA-256 mismatch") != std::string::npos);
    CHECK_FALSE(runtime.running());
}
#endif

TEST_CASE("sandbox plugin runtime rejects a plugin outside allowed roots") {
    std::error_code error;
    const std::filesystem::path root =
        std::filesystem::temp_directory_path(error) /
        ("hbn_runtime_plugin_root_" + std::to_string(GetCurrentProcessId()));
    std::filesystem::create_directories(root, error);
    REQUIRE_FALSE(error);

    hbn::plugin::sandbox::SandboxPluginRuntimeConfig config;
    config.hostExecutable = std::filesystem::absolute(HBN_PLUGIN_HOST).string();
    config.pluginPath = std::filesystem::absolute(HBN_HELLO_PLUGIN).string();
    config.allowedPluginRoots = {root.string()};
    config.security = hbn::platform::ChildProcessSecurity::RestrictedToken;

    hbn::World world;
    hbn::plugin::sandbox::SandboxPluginRuntime runtime;
    const hbn::Result<void> started = runtime.start(world, std::move(config));
    REQUIRE_FALSE(started.hasValue());
    CHECK(started.error().find("outside the allowed plugin roots") != std::string::npos);
    CHECK_FALSE(runtime.running());

    std::filesystem::remove_all(root, error);
}

#if defined(HBN_UNAUTHORIZED_PLUGIN)
TEST_CASE("sandbox unauthorized plugin fixture is contained") {
    static std::atomic<unsigned> sequence{0};
    std::error_code error;
    const std::filesystem::path root =
        std::filesystem::temp_directory_path(error) /
        ("hbn_unauthorized_fixture_" + std::to_string(GetCurrentProcessId()) + "_" +
         std::to_string(sequence.fetch_add(1)));
    std::filesystem::create_directories(root, error);
    REQUIRE_FALSE(error);

    const std::filesystem::path pluginPath = std::filesystem::absolute(HBN_UNAUTHORIZED_PLUGIN);
    hbn::plugin::sandbox::SandboxPluginRuntimeConfig config;
    config.hostExecutable = std::filesystem::absolute(HBN_PLUGIN_HOST).string();
    config.pluginPath = pluginPath.string();
    config.allowedPluginRoots = {pluginPath.parent_path().string()};
    config.security = hbn::platform::ChildProcessSecurity::RestrictedToken;
    config.componentBindings.push_back(
        {kUnauthorizedHostType, sizeof(UnauthorizedHostProbe),
         [](entt::registry& registry, entt::entity entity, std::span<const std::byte> bytes) {
             auto& component = registry.emplace_or_replace<UnauthorizedHostProbe>(entity);
             std::memcpy(&component.value, bytes.data(), sizeof(component.value));
         },
         [](entt::registry& registry, entt::entity entity) {
             registry.remove<UnauthorizedHostProbe>(entity);
         },
         [](const entt::registry& registry, entt::entity entity, std::span<std::byte> bytes) {
             const auto* component = registry.try_get<UnauthorizedHostProbe>(entity);
             if (component == nullptr) {
                 return false;
             }
             std::memcpy(bytes.data(), &component->value, sizeof(component->value));
             return true;
         }});
    config.assetBridge.allowedRoots = {root.string()};
    config.assetBridge.backend.load = [pluginPath](std::string_view) {
        return hbn::Result<hbn::plugin::sandbox::SandboxAssetRecord>::success(
            hbn::plugin::sandbox::SandboxAssetRecord{1, pluginPath.string()});
    };
    config.assetBridge.backend.release = [](std::uint64_t) {};
    bool fixtureLogSeen = false;
    config.logSink = [&fixtureLogSeen](const hbn::plugin::sandbox::SandboxLogEvent& event) {
        if (event.message == "unauthorized fixture rejected all") {
            fixtureLogSeen = true;
        }
    };

    hbn::World world;
    hbn::plugin::sandbox::SandboxPluginRuntime runtime;
    const hbn::Result<void> started = runtime.start(world, std::move(config));
    const std::string startError = started.hasValue() ? std::string() : started.error();
    CAPTURE(startError);
    REQUIRE(started.hasValue());
    CHECK(runtime.ready());
    CHECK(runtime.assetCount() == 0);
    CHECK(fixtureLogSeen);
    REQUIRE(runtime.stop().hasValue());

    std::filesystem::remove_all(root, error);
}
#endif

#if defined(HBN_DETACH_CRASH_PLUGIN)
TEST_CASE("sandbox runtime destroys owned entities after detach failure") {
    const std::filesystem::path pluginPath = std::filesystem::absolute(HBN_DETACH_CRASH_PLUGIN);
    hbn::plugin::sandbox::SandboxPluginRuntimeConfig config;
    config.hostExecutable = std::filesystem::absolute(HBN_PLUGIN_HOST).string();
    config.pluginPath = pluginPath.string();
    config.allowedPluginRoots = {pluginPath.parent_path().string()};
    config.security = hbn::platform::ChildProcessSecurity::RestrictedToken;

    hbn::plugin::sandbox::SandboxComponentBinding binding;
    binding.typeId = 0x4C45414Bull;
    binding.size = sizeof(std::int32_t);
    binding.write = [](entt::registry& registry, entt::entity entity,
                       std::span<const std::byte> bytes) {
        auto& value = registry.get_or_emplace<std::int32_t>(entity);
        if (bytes.size() >= sizeof(value)) {
            std::memcpy(&value, bytes.data(), sizeof(value));
        }
    };
    binding.remove = [](entt::registry& registry, entt::entity entity) {
        registry.remove<std::int32_t>(entity);
    };
    binding.read = [](const entt::registry& registry, entt::entity entity,
                      std::span<std::byte> bytes) {
        const auto* value = registry.try_get<std::int32_t>(entity);
        if (value == nullptr || bytes.size() < sizeof(*value)) {
            return false;
        }
        std::memcpy(bytes.data(), value, sizeof(*value));
        return true;
    };
    config.componentBindings.push_back(std::move(binding));

    hbn::World world;
    hbn::plugin::sandbox::SandboxPluginRuntime runtime;
    const hbn::Result<void> started = runtime.start(world, std::move(config));
    const std::string startError = started.hasValue() ? std::string() : started.error();
    CAPTURE(startError);
    REQUIRE(started.hasValue());
    CHECK(world.registry().view<std::int32_t>().begin() !=
          world.registry().view<std::int32_t>().end());

    const hbn::Result<void> stopped = runtime.stop();
    CHECK_FALSE(stopped.hasValue());
    CHECK_FALSE(runtime.ready());
    world.endFrame();
    CHECK(world.registry().view<std::int32_t>().begin() ==
          world.registry().view<std::int32_t>().end());
}
#endif

#if defined(HBN_SEH_PLUGIN)
TEST_CASE("sandbox plugin runtime restarts after a child crash") {
    const std::filesystem::path pluginPath = std::filesystem::absolute(HBN_SEH_PLUGIN);
    hbn::plugin::sandbox::SandboxPluginRuntimeConfig config;
    config.hostExecutable = std::filesystem::absolute(HBN_PLUGIN_HOST).string();
    config.pluginPath = pluginPath.string();
    config.allowedPluginRoots = {pluginPath.parent_path().string()};
    config.security = hbn::platform::ChildProcessSecurity::RestrictedToken;
    config.attachTimeoutMs = 5000;
    config.frameTimeoutMs = 5000;
    config.stopTimeoutMs = 5000;

    hbn::World world;
    hbn::plugin::sandbox::SandboxPluginRuntime runtime;
    REQUIRE(runtime.start(world, std::move(config)).hasValue());
    CHECK(runtime.ready());
    CHECK_FALSE(runtime.beginFrame(0.1f).hasValue());
    CHECK_FALSE(runtime.ready());

    const hbn::Result<void> restarted = runtime.restart();
    const std::string restartError = restarted.hasValue() ? std::string() : restarted.error();
    CAPTURE(restartError);
    REQUIRE(restarted.hasValue());
    CHECK(runtime.ready());
    REQUIRE(runtime.stop().hasValue());
}

TEST_CASE("sandbox plugin runtime auto restarts a crashed child") {
    const std::filesystem::path pluginPath = std::filesystem::absolute(HBN_SEH_PLUGIN);
    hbn::plugin::sandbox::SandboxPluginRuntimeConfig config;
    config.hostExecutable = std::filesystem::absolute(HBN_PLUGIN_HOST).string();
    config.pluginPath = pluginPath.string();
    config.allowedPluginRoots = {pluginPath.parent_path().string()};
    config.security = hbn::platform::ChildProcessSecurity::RestrictedToken;
    config.attachTimeoutMs = 5000;
    config.frameTimeoutMs = 5000;
    config.stopTimeoutMs = 5000;
    config.autoRestartAttempts = 1;

    hbn::World world;
    hbn::plugin::sandbox::SandboxPluginRuntime runtime;
    REQUIRE(runtime.start(world, std::move(config)).hasValue());
    CHECK(runtime.ready());

    REQUIRE(runtime.beginFrame(0.1f).hasValue());
    CHECK(runtime.ready());
    CHECK(runtime.restartCount() == 1);

    CHECK_FALSE(runtime.beginFrame(0.1f).hasValue());
    CHECK_FALSE(runtime.ready());
    CHECK(runtime.restartCount() == 1);
    REQUIRE(runtime.stop().hasValue());
}
#endif
#endif

#if defined(_WIN32) && defined(HBN_SANDBOX_ECHO_CHILD)
TEST_CASE("sandbox host controller terminates a child that ignores stop") {
    hbn::plugin::sandbox::SandboxHostController controller(
        [] { return hbn::platform::createChildProcess(); });
    hbn::plugin::sandbox::SandboxHostControllerConfig config;
    config.session.child.executable = std::filesystem::absolute(HBN_SANDBOX_ECHO_CHILD).string();
    config.session.child.arguments = "--ignore-stop";
    config.session.child.transport = hbn::platform::ChildProcessTransport::NamedPipe;
    config.session.expected.abiVersion = 1;
    config.session.expected.sessionId = 0x33445566778899aaull;
    config.session.expected.pluginHash = 0xaa99887766554433ull;
    config.shutdownTimeoutMs = 150;
    config.pollSliceMs = 10;
    config.terminateWaitMs = 2000;

    REQUIRE(controller.start(config).hasValue());
    CHECK(controller.running());
    const auto started = std::chrono::steady_clock::now();
    const hbn::Result<void> stopped = controller.stop({});
    REQUIRE_FALSE(stopped.hasValue());
    CHECK(stopped.error().find("did not stop") != std::string::npos);
    CHECK_FALSE(controller.running());
    CHECK(controller.state() == hbn::plugin::sandbox::SandboxHostState::Failed);
    CHECK(controller.exitCode().has_value());
    CHECK(std::chrono::steady_clock::now() - started < std::chrono::seconds(5));
}
#endif

#if defined(_WIN32) && defined(HBN_PLUGIN_HOST) && defined(HBN_SEH_PLUGIN)
TEST_CASE("sandbox host controller detects an isolated child crash") {
    hbn::plugin::sandbox::SandboxHostController controller(
        [] { return hbn::platform::createChildProcess(); });
    hbn::plugin::sandbox::SandboxHostControllerConfig config;
    config.session.child.executable = std::filesystem::absolute(HBN_PLUGIN_HOST).string();
    config.session.child.arguments =
        "--plugin \"" + std::filesystem::absolute(HBN_SEH_PLUGIN).string() + "\"";
    config.session.child.transport = hbn::platform::ChildProcessTransport::NamedPipe;
    config.session.expected.abiVersion = 1;
    config.session.expected.sessionId = 0x445566778899aabbull;
    config.session.expected.pluginHash = 0xbbaa998877665544ull;
    config.shutdownTimeoutMs = 2000;
    config.pollSliceMs = 10;
    config.terminateWaitMs = 2000;

    REQUIRE(controller.start(config).hasValue());
    CHECK(controller.beginFrame(0.016f).hasValue());
    const hbn::Result<int> exit = controller.waitForExit(5000);
    REQUIRE_FALSE(exit.hasValue());
    CHECK_FALSE(controller.running());
    CHECK(controller.state() == hbn::plugin::sandbox::SandboxHostState::Failed);
    REQUIRE(controller.exitCode().has_value());
    CHECK(*controller.exitCode() != 0);
}
#endif

#if defined(_WIN32) && defined(HBN_PLUGIN_HOST) && defined(HBN_HELLO_PLUGIN)
TEST_CASE("sandbox plugin host loads a DLL and routes host-authoritative commands") {
    static std::atomic<unsigned> snapshotSequence{0};
    const std::string snapshotSuffix =
        std::to_string(GetCurrentProcessId()) + "_" +
        std::to_string(snapshotSequence.fetch_add(1)) + "_" +
        std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
    const std::string inputName = "Local\\hbn_plugin_input_" + snapshotSuffix;
    const std::string resultName = "Local\\hbn_plugin_result_" + snapshotSuffix;
    constexpr std::size_t kSnapshotSlotBytes = 4096;
    const std::size_t snapshotBytes =
        sizeof(hbn::plugin::sandbox::SandboxSnapshotHeader) + 2 * kSnapshotSlotBytes;

    const auto inputOwner = hbn::platform::createSharedMemory();
    REQUIRE(inputOwner != nullptr);
    hbn::platform::SharedMemoryDesc inputDesc;
    inputDesc.name = inputName;
    inputDesc.bytes = snapshotBytes;
    REQUIRE(inputOwner->create(inputDesc).hasValue());
    hbn::plugin::sandbox::SandboxSnapshotWriter inputWriter(*inputOwner, kSnapshotSlotBytes);
    REQUIRE(inputWriter.initialize().hasValue());

    const auto resultOwner = hbn::platform::createSharedMemory();
    REQUIRE(resultOwner != nullptr);
    hbn::platform::SharedMemoryDesc resultDesc;
    resultDesc.name = resultName;
    resultDesc.bytes = snapshotBytes;
    resultDesc.writable = true;
    REQUIRE(resultOwner->create(resultDesc).hasValue());
    hbn::plugin::sandbox::SandboxSnapshotReader resultReader(*resultOwner, kSnapshotSlotBytes);

    auto child = hbn::platform::createChildProcess();
    REQUIRE(child != nullptr);
    hbn::plugin::sandbox::SandboxHostSession session(std::move(child));

    hbn::plugin::sandbox::SandboxHostSessionConfig config;
    config.child.executable = std::filesystem::absolute(HBN_PLUGIN_HOST).string();
    config.child.arguments =
        "--plugin \"" + std::filesystem::absolute(HBN_HELLO_PLUGIN).string() + "\"";
    config.child.transport = hbn::platform::ChildProcessTransport::NamedPipe;
    config.child.sharedMemoryName = inputName;
    config.child.sharedMemoryBytes = snapshotBytes;
    config.child.childSharedMemoryName = resultName;
    config.child.childSharedMemoryBytes = snapshotBytes;
    config.expected.abiVersion = 1;
    config.expected.sessionId = 0x123456789abcdef0ull;
    config.expected.pluginHash = 0x0fedcba987654321ull;
    REQUIRE(session.start(config).hasValue());

    hbn::World world;
    hbn::plugin::sandbox::SandboxWorldApplier applier(world);
    hbn::plugin::sandbox::SandboxComponentBinding binding;
    binding.typeId = hello_spin_type_id();
    binding.size = sizeof(HostSpin);
    binding.write = [](entt::registry& registry, entt::entity entity,
                       std::span<const std::byte> bytes) {
        auto& spin = registry.get_or_emplace<HostSpin>(entity);
        if (bytes.size() >= sizeof(spin)) {
            std::memcpy(&spin, bytes.data(), sizeof(spin));
        }
    };
    binding.remove = [](entt::registry& registry, entt::entity entity) {
        registry.remove<HostSpin>(entity);
    };
    binding.read = [](const entt::registry& registry, entt::entity entity,
                      std::span<std::byte> bytes) {
        const HostSpin* spin = registry.try_get<HostSpin>(entity);
        if (spin == nullptr || bytes.size() < sizeof(*spin)) {
            return false;
        }
        std::memcpy(bytes.data(), spin, sizeof(*spin));
        return true;
    };
    REQUIRE(applier.addComponentBinding(binding));
    const auto assetBridge = makeSandboxAssetBridge(std::filesystem::absolute(HBN_HELLO_PLUGIN));

    hbn::PersistentId createdId{};
    std::uint64_t createdHandle = 0;
    auto service = [&](const hbn::plugin::sandbox::SandboxReceivedCommand& received) {
        if (isSandboxAssetCommand(received.command.kind)) {
            const auto outcome = assetBridge->handle(received);
            REQUIRE(outcome.hasValue());
            REQUIRE(
                session.sendAck(received.sequence, outcome.value().status, outcome.value().entity)
                    .hasValue());
            return;
        }
        REQUIRE(applier.enqueue(received.command).hasValue());
        const hbn::plugin::sandbox::SandboxApplyResult applied = applier.applyPending();
        world.endFrame();
        std::uint64_t handle = 0;
        if (!applied.created.empty()) {
            createdId = applied.created.back().id;
            handle = applied.created.back().handle;
            createdHandle = handle;
        }
        REQUIRE(
            session
                .sendAck(received.sequence, hbn::plugin::sandbox::SandboxCommandStatus::Ok, handle)
                .hasValue());
    };

    for (int index = 0; index < 4; ++index) {
        const auto received = session.readCommand(5000);
        REQUIRE(received.hasValue());
        REQUIRE(received.value().has_value());
        service(received.value().value());
    }
    CHECK(createdHandle != 0);

    const auto attached = session.readEvent(5000);
    REQUIRE(attached.hasValue());
    REQUIRE(attached.value().has_value());
    REQUIRE(
        std::holds_alternative<hbn::plugin::sandbox::SandboxLogEvent>(attached.value().value()));
    const auto& attachedLog =
        std::get<hbn::plugin::sandbox::SandboxLogEvent>(attached.value().value());
    CHECK(attachedLog.message == "plugin attached");

    const entt::entity entity = world.lookup(createdId);
    REQUIRE_FALSE(isNull(entity));
    HostSpin* hostSpin = world.registry().try_get<HostSpin>(entity);
    REQUIRE(hostSpin != nullptr);
    CHECK(hostSpin->angle == 0.0f);
    hostSpin->angle = 2.0f;

    auto publishSnapshot = [&] {
        const auto states = applier.captureSnapshot();
        const auto encoded = hbn::plugin::sandbox::encodeSandboxComponentSnapshot(states);
        REQUIRE(encoded.hasValue());
        REQUIRE(inputWriter.write(encoded.value()).hasValue());
    };
    auto readResultSnapshot = [&] {
        const auto bytes = resultReader.read();
        REQUIRE(bytes.hasValue());
        const auto states = hbn::plugin::sandbox::decodeSandboxComponentSnapshot(bytes.value());
        REQUIRE(states.hasValue());
        REQUIRE(applier.applySnapshot(states.value()).hasValue());
        world.endFrame();
    };

    float dt = 0.5f;
    std::array<std::byte, sizeof(float)> framePayload{};
    std::memcpy(framePayload.data(), &dt, sizeof(dt));
    for (int tick = 1; tick <= 2; ++tick) {
        publishSnapshot();
        REQUIRE(session
                    .sendFrame(hbn::plugin::sandbox::IpcMessageType::BeginFrame,
                               std::span<const std::byte>(framePayload))
                    .hasValue());
        const auto heartbeat = session.readEvent(5000);
        REQUIRE(heartbeat.hasValue());
        REQUIRE(heartbeat.value().has_value());
        CHECK(std::holds_alternative<hbn::plugin::sandbox::SandboxHeartbeatEvent>(
            heartbeat.value().value()));
        readResultSnapshot();
        const HostSpin* spin = world.registry().try_get<HostSpin>(world.lookup(createdId));
        REQUIRE(spin != nullptr);
        CHECK(spin->angle == doctest::Approx(2.0f + static_cast<float>(tick) * dt));
    }

    REQUIRE(session.sendFrame(hbn::plugin::sandbox::IpcMessageType::Stop, {}).hasValue());
    for (int index = 0; index < 2; ++index) {
        const auto detachCommand = session.readCommand(5000);
        REQUIRE(detachCommand.hasValue());
        REQUIRE(detachCommand.value().has_value());
        service(detachCommand.value().value());
    }

    const auto stopped = session.readEvent(5000);
    REQUIRE(stopped.hasValue());
    REQUIRE(stopped.value().has_value());
    CHECK(std::holds_alternative<hbn::plugin::sandbox::SandboxStopEvent>(stopped.value().value()));

    const hbn::Result<int> exit = session.waitForExit(10000);
    REQUIRE(exit.hasValue());
    CHECK(exit.value() == 0);
    world.endFrame();
    CHECK(isNull(world.lookup(createdId)));
}
#endif

#if defined(_WIN32) && defined(HBN_PLUGIN_HOST) && defined(HBN_HELLO_PLUGIN)
TEST_CASE("app container plugin host loads a DLL and synchronizes snapshots") {
    static std::atomic<unsigned> sequence{0};
    const std::wstring profileName = L"hbn-ac-plugin-" + std::to_wstring(GetCurrentProcessId()) +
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
    const std::filesystem::path testDirectory = packagePath / "hbn_plugin_host_test";
    std::error_code error;
    std::filesystem::create_directories(testDirectory, error);
    REQUIRE_FALSE(error);

    const std::filesystem::path sourceHost = std::filesystem::absolute(HBN_PLUGIN_HOST);
    const std::filesystem::path sourcePlugin = std::filesystem::absolute(HBN_HELLO_PLUGIN);
    const std::filesystem::path destinationHost = testDirectory / "hbn_plugin_host.exe";
    const std::filesystem::path destinationPlugin = testDirectory / "hello_plugin.dll";
    REQUIRE(std::filesystem::copy_file(sourceHost, destinationHost,
                                       std::filesystem::copy_options::overwrite_existing, error));
    REQUIRE_FALSE(error);
    REQUIRE(std::filesystem::copy_file(sourcePlugin, destinationPlugin,
                                       std::filesystem::copy_options::overwrite_existing, error));
    REQUIRE_FALSE(error);

    for (const auto& entry : std::filesystem::directory_iterator(sourceHost.parent_path(), error)) {
        if (error) {
            break;
        }
        if (!entry.is_regular_file() || entry.path().extension() != ".dll") {
            continue;
        }
        std::filesystem::copy_file(entry.path(), testDirectory / entry.path().filename(),
                                   std::filesystem::copy_options::overwrite_existing, error);
        REQUIRE_FALSE(error);
    }
    REQUIRE_FALSE(error);

    bool allFilesGranted = true;
    for (const auto& entry : std::filesystem::directory_iterator(testDirectory, error)) {
        if (error) {
            break;
        }
        if (entry.is_regular_file() && !grantAppContainerFileAccess(entry.path(), packageSid)) {
            allFilesGranted = false;
        }
    }
    REQUIRE_FALSE(error);
    REQUIRE(allFilesGranted);

    const std::string snapshotSuffix =
        std::to_string(GetCurrentProcessId()) + "_" + std::to_string(sequence.fetch_add(1)) + "_" +
        std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
    const std::string inputName = "Local\\hbn_ac_plugin_input_" + snapshotSuffix;
    const std::string resultName = "Local\\hbn_ac_plugin_result_" + snapshotSuffix;
    constexpr std::size_t kSnapshotSlotBytes = 4096;
    const std::size_t snapshotBytes =
        sizeof(hbn::plugin::sandbox::SandboxSnapshotHeader) + 2 * kSnapshotSlotBytes;

    const auto inputOwner = hbn::platform::createSharedMemory();
    REQUIRE(inputOwner != nullptr);
    hbn::platform::SharedMemoryDesc inputDesc;
    inputDesc.name = inputName;
    inputDesc.bytes = snapshotBytes;
    inputDesc.appContainerName = profileNarrow;
    REQUIRE(inputOwner->create(inputDesc).hasValue());
    hbn::plugin::sandbox::SandboxSnapshotWriter inputWriter(*inputOwner, kSnapshotSlotBytes);
    REQUIRE(inputWriter.initialize().hasValue());

    const auto resultOwner = hbn::platform::createSharedMemory();
    REQUIRE(resultOwner != nullptr);
    hbn::platform::SharedMemoryDesc resultDesc;
    resultDesc.name = resultName;
    resultDesc.bytes = snapshotBytes;
    resultDesc.appContainerName = profileNarrow;
    resultDesc.writable = true;
    REQUIRE(resultOwner->create(resultDesc).hasValue());
    hbn::plugin::sandbox::SandboxSnapshotReader resultReader(*resultOwner, kSnapshotSlotBytes);

    auto child = hbn::platform::createChildProcess();
    REQUIRE(child != nullptr);
    auto session = std::make_unique<hbn::plugin::sandbox::SandboxHostSession>(std::move(child));
    hbn::plugin::sandbox::SandboxHostSessionConfig config;
    config.child.executable = destinationHost.string();
    config.child.arguments = "--plugin \"" + destinationPlugin.string() + "\"";
    config.child.workingDirectory = packagePath.string();
    config.child.transport = hbn::platform::ChildProcessTransport::NamedPipe;
    config.child.security = hbn::platform::ChildProcessSecurity::AppContainer;
    config.child.appContainerName = profileNarrow;
    config.child.sharedMemoryName = inputName;
    config.child.sharedMemoryBytes = snapshotBytes;
    config.child.childSharedMemoryName = resultName;
    config.child.childSharedMemoryBytes = snapshotBytes;
    config.expected.abiVersion = 1;
    config.expected.sessionId = 0x123456789abcdef0ull;
    config.expected.pluginHash = 0x0fedcba987654321ull;
    const auto startResult = session->start(config);
    const std::string startError = startResult.hasValue() ? std::string() : startResult.error();
    CAPTURE(startError);
    REQUIRE(startResult.hasValue());

    hbn::World world;
    hbn::plugin::sandbox::SandboxWorldApplier applier(world);
    hbn::plugin::sandbox::SandboxComponentBinding binding;
    binding.typeId = hello_spin_type_id();
    binding.size = sizeof(HostSpin);
    binding.write = [](entt::registry& registry, entt::entity entity,
                       std::span<const std::byte> bytes) {
        auto& spin = registry.get_or_emplace<HostSpin>(entity);
        if (bytes.size() >= sizeof(spin)) {
            std::memcpy(&spin, bytes.data(), sizeof(spin));
        }
    };
    binding.remove = [](entt::registry& registry, entt::entity entity) {
        registry.remove<HostSpin>(entity);
    };
    binding.read = [](const entt::registry& registry, entt::entity entity,
                      std::span<std::byte> bytes) {
        const HostSpin* spin = registry.try_get<HostSpin>(entity);
        if (spin == nullptr || bytes.size() < sizeof(*spin)) {
            return false;
        }
        std::memcpy(bytes.data(), spin, sizeof(*spin));
        return true;
    };
    REQUIRE(applier.addComponentBinding(binding));
    const auto assetBridge = makeSandboxAssetBridge(destinationPlugin);

    hbn::PersistentId createdId{};
    std::uint64_t createdHandle = 0;
    auto service = [&](const hbn::plugin::sandbox::SandboxReceivedCommand& received) {
        if (isSandboxAssetCommand(received.command.kind)) {
            const auto outcome = assetBridge->handle(received);
            REQUIRE(outcome.hasValue());
            REQUIRE(
                session->sendAck(received.sequence, outcome.value().status, outcome.value().entity)
                    .hasValue());
            return;
        }
        REQUIRE(applier.enqueue(received.command).hasValue());
        const hbn::plugin::sandbox::SandboxApplyResult applied = applier.applyPending();
        world.endFrame();
        std::uint64_t handle = 0;
        if (!applied.created.empty()) {
            createdId = applied.created.back().id;
            handle = applied.created.back().handle;
            createdHandle = handle;
        }
        REQUIRE(
            session
                ->sendAck(received.sequence, hbn::plugin::sandbox::SandboxCommandStatus::Ok, handle)
                .hasValue());
    };

    for (int index = 0; index < 4; ++index) {
        const auto received = session->readCommand(5000);
        REQUIRE(received.hasValue());
        REQUIRE(received.value().has_value());
        service(received.value().value());
    }
    CHECK(createdHandle != 0);

    const auto attached = session->readEvent(5000);
    REQUIRE(attached.hasValue());
    REQUIRE(attached.value().has_value());
    REQUIRE(
        std::holds_alternative<hbn::plugin::sandbox::SandboxLogEvent>(attached.value().value()));
    const auto& attachedLog =
        std::get<hbn::plugin::sandbox::SandboxLogEvent>(attached.value().value());
    CHECK(attachedLog.message == "plugin attached");

    const entt::entity entity = world.lookup(createdId);
    REQUIRE_FALSE(isNull(entity));
    HostSpin* hostSpin = world.registry().try_get<HostSpin>(entity);
    REQUIRE(hostSpin != nullptr);
    hostSpin->angle = 2.0f;

    const auto states = applier.captureSnapshot();
    const auto encoded = hbn::plugin::sandbox::encodeSandboxComponentSnapshot(states);
    REQUIRE(encoded.hasValue());
    REQUIRE(inputWriter.write(encoded.value()).hasValue());

    float dt = 0.5f;
    std::array<std::byte, sizeof(float)> framePayload{};
    std::memcpy(framePayload.data(), &dt, sizeof(dt));
    REQUIRE(session
                ->sendFrame(hbn::plugin::sandbox::IpcMessageType::BeginFrame,
                            std::span<const std::byte>(framePayload))
                .hasValue());
    const auto heartbeat = session->readEvent(5000);
    REQUIRE(heartbeat.hasValue());
    REQUIRE(heartbeat.value().has_value());
    CHECK(std::holds_alternative<hbn::plugin::sandbox::SandboxHeartbeatEvent>(
        heartbeat.value().value()));

    const auto resultBytes = resultReader.read();
    REQUIRE(resultBytes.hasValue());
    const auto resultStates =
        hbn::plugin::sandbox::decodeSandboxComponentSnapshot(resultBytes.value());
    REQUIRE(resultStates.hasValue());
    REQUIRE(applier.applySnapshot(resultStates.value()).hasValue());
    world.endFrame();
    const HostSpin* spin = world.registry().try_get<HostSpin>(world.lookup(createdId));
    REQUIRE(spin != nullptr);
    CHECK(spin->angle == doctest::Approx(2.5f));

    REQUIRE(session->sendFrame(hbn::plugin::sandbox::IpcMessageType::Stop, {}).hasValue());
    for (int index = 0; index < 2; ++index) {
        const auto detachCommand = session->readCommand(5000);
        REQUIRE(detachCommand.hasValue());
        REQUIRE(detachCommand.value().has_value());
        service(detachCommand.value().value());
    }

    const auto stopped = session->readEvent(5000);
    REQUIRE(stopped.hasValue());
    REQUIRE(stopped.value().has_value());
    CHECK(std::holds_alternative<hbn::plugin::sandbox::SandboxStopEvent>(stopped.value().value()));

    const hbn::Result<int> exit = session->waitForExit(10000);
    REQUIRE(exit.hasValue());
    CHECK(exit.value() == 0);
    world.endFrame();
    CHECK(isNull(world.lookup(createdId)));
    session.reset();
    std::filesystem::remove_all(testDirectory, error);
    DeleteAppContainerProfile(profileName.c_str());
    FreeSid(packageSid);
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

TEST_CASE("app container network capability allowlist is applied to the child token") {
    static std::atomic<unsigned> sequence{0};
    const std::wstring profileName = L"hbn-ac-net-" + std::to_wstring(GetCurrentProcessId()) +
                                     L"-" + std::to_wstring(sequence.fetch_add(1));
    std::string profileNarrow;
    for (const wchar_t character : profileName) {
        profileNarrow.push_back(static_cast<char>(character));
    }

    hbn::platform::ChildProcessDesc bootstrap;
    bootstrap.executable = systemExecutable("System32\\cmd.exe");
    bootstrap.arguments = "/c exit 0";
    bootstrap.security = hbn::platform::ChildProcessSecurity::AppContainer;
    bootstrap.appContainerName = profileNarrow;
    bootstrap.networkCapabilities = {hbn::platform::ChildProcessNetworkCapability::InternetClient};
    auto bootstrapChild = hbn::platform::createChildProcess();
    REQUIRE(bootstrapChild != nullptr);
    const hbn::Result<std::uint32_t> bootstrapStarted = bootstrapChild->start(bootstrap);
    const std::string bootstrapError =
        bootstrapStarted.hasValue() ? std::string() : bootstrapStarted.error();
    CAPTURE(bootstrapError);
    REQUIRE(bootstrapStarted.hasValue());
    const hbn::Result<int> bootstrapExit = bootstrapChild->waitForExit(10000);
    REQUIRE(bootstrapExit.hasValue());
    CHECK(bootstrapExit.value() == 0);
    bootstrapChild.reset();

    PSID packageSid = nullptr;
    REQUIRE(SUCCEEDED(DeriveAppContainerSidFromAppContainerName(profileName.c_str(), &packageSid)));

    std::error_code error;
    const std::filesystem::path testDirectory =
        std::filesystem::temp_directory_path(error) /
        ("hbn_net_capability_" + std::to_string(GetCurrentProcessId()) + "_" +
         std::to_string(sequence.fetch_add(1)));
    REQUIRE_FALSE(error);
    std::filesystem::create_directories(testDirectory, error);
    REQUIRE_FALSE(error);
    const std::filesystem::path helper = testDirectory / "sandbox_probe_child.exe";
    std::filesystem::copy_file(std::filesystem::path(HBN_SANDBOX_PROBE_CHILD), helper,
                               std::filesystem::copy_options::overwrite_existing, error);
    REQUIRE_FALSE(error);
    REQUIRE(grantAppContainerFileAccess(testDirectory, packageSid));
    REQUIRE(grantAppContainerFileAccess(helper, packageSid));

    hbn::platform::ChildProcessDesc desc;
    desc.executable = helper.string();
    desc.arguments = "--capability internetClient";
    desc.workingDirectory = testDirectory.string();
    desc.security = hbn::platform::ChildProcessSecurity::AppContainer;
    desc.appContainerName = profileNarrow;
    desc.networkCapabilities = {hbn::platform::ChildProcessNetworkCapability::InternetClient};

    auto child = hbn::platform::createChildProcess();
    REQUIRE(child != nullptr);
    const hbn::Result<std::uint32_t> started = child->start(desc);
    const std::string startError = started.hasValue() ? std::string() : started.error();
    CAPTURE(startError);
    REQUIRE(started.hasValue());
    const hbn::Result<int> exit = child->waitForExit(10000);
    REQUIRE(exit.hasValue());
    CAPTURE(exit.value());
    CHECK(exit.value() == 0);
    child.reset();

    std::filesystem::remove_all(testDirectory, error);
    DeleteAppContainerProfile(profileName.c_str());
    FreeSid(packageSid);
}

TEST_CASE("child network capabilities require app container security") {
    hbn::platform::ChildProcessDesc desc;
    desc.executable = systemExecutable("System32\\cmd.exe");
    desc.arguments = "/c exit 0";
    desc.security = hbn::platform::ChildProcessSecurity::RestrictedToken;
    desc.networkCapabilities = {hbn::platform::ChildProcessNetworkCapability::InternetClient};
    auto child = hbn::platform::createChildProcess();
    REQUIRE(child != nullptr);
    const hbn::Result<std::uint32_t> started = child->start(desc);
    REQUIRE_FALSE(started.hasValue());
    CHECK(started.error().find("AppContainer") != std::string::npos);
}
#endif
