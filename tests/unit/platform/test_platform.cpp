#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <array>
#include <cstddef>
#include <filesystem>
#include <string>
#include <system_error>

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
