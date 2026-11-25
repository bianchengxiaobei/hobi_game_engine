#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <array>
#include <cstddef>
#include <filesystem>
#include <string>
#include <system_error>

#include <hbn/platform/crash_handler.hpp>
#include <hbn/platform/paths.hpp>
#include <hbn/platform/platform.hpp>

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
