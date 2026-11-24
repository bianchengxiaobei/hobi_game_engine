#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <system_error>

#include <hbn/diagnostics/diagnostics.hpp>
#include <hbn/platform/platform.hpp>

TEST_CASE("diagnostics initializes logging, crash handling, and tracing") {
    std::error_code error;
    const std::filesystem::path root =
        std::filesystem::temp_directory_path(error) / "hbn_diagnostics_test";
    REQUIRE_FALSE(error);
    std::filesystem::remove_all(root, error);
    error.clear();

    hbn::platform::Platform platform;
    hbn::platform::PlatformConfig platformConfig;
    platformConfig.headless = true;
    REQUIRE(platform.initialize(platformConfig).hasValue());

    hbn::diagnostics::DiagnosticsConfig config;
    config.appName = "hbn_diagnostics_test";
    config.logDirectory = (root / "logs").string();
    config.crashDirectory = (root / "crashes").string();
    config.logLevel = hbn::LogLevel::Trace;

    hbn::diagnostics::Diagnostics diagnostics;
    REQUIRE(diagnostics.initialize(config, platform.services()).hasValue());
    CHECK(diagnostics.initialized());
    CHECK(diagnostics.logFile().find("hbn_diagnostics_test.log") != std::string::npos);
    CHECK(diagnostics.tracyEnabled());

    HBN_LOG_INFO("diagnostics-test") << "hello-file";

#if defined(_WIN32)
    CHECK(diagnostics.crashHandlerActive());
    const hbn::Result<std::string> dump = diagnostics.writeCrashDump("unit-test");
    REQUIRE(dump.hasValue());
    CHECK(std::filesystem::exists(dump.value()));
    CHECK(std::filesystem::file_size(dump.value(), error) > 0);
    REQUIRE_FALSE(error);
#else
    CHECK_FALSE(diagnostics.crashHandlerActive());
#endif

    const std::string logFile = diagnostics.logFile();
    diagnostics.shutdown();
    CHECK_FALSE(diagnostics.initialized());

    std::ifstream input(logFile, std::ios::binary);
    REQUIRE(input.good());
    const std::string content((std::istreambuf_iterator<char>(input)),
                              std::istreambuf_iterator<char>());
    CHECK(content.find("[diagnostics-test]") != std::string::npos);
    CHECK(content.find("hello-file") != std::string::npos);

    platform.shutdown();
    std::filesystem::remove_all(root, error);
}

TEST_CASE("diagnostics can be initialized again after shutdown") {
    std::error_code error;
    const std::filesystem::path root =
        std::filesystem::temp_directory_path(error) / "hbn_diagnostics_restart_test";
    REQUIRE_FALSE(error);
    std::filesystem::remove_all(root, error);
    error.clear();

    hbn::platform::Platform platform;
    hbn::platform::PlatformConfig platformConfig;
    platformConfig.headless = true;
    REQUIRE(platform.initialize(platformConfig).hasValue());

    hbn::diagnostics::DiagnosticsConfig config;
    config.appName = "hbn_diagnostics_restart_test";
    config.logDirectory = (root / "logs").string();
    config.crashDirectory = (root / "crashes").string();
    config.enableTracy = false;

    hbn::diagnostics::Diagnostics diagnostics;
    REQUIRE(diagnostics.initialize(config, platform.services()).hasValue());
    diagnostics.shutdown();
    REQUIRE(diagnostics.initialize(config, platform.services()).hasValue());
    CHECK(diagnostics.initialized());
    diagnostics.shutdown();

    platform.shutdown();
    std::filesystem::remove_all(root, error);
}

TEST_CASE("diagnostics resolves the default user log directory") {
    hbn::platform::Platform platform;
    hbn::platform::PlatformConfig platformConfig;
    platformConfig.headless = true;
    REQUIRE(platform.initialize(platformConfig).hasValue());

    hbn::diagnostics::DiagnosticsConfig config;
    config.appName = "hbn_diagnostics_path_test";
    config.enableCrashHandler = false;
    config.enableTracy = false;

    hbn::diagnostics::Diagnostics diagnostics;
    REQUIRE(diagnostics.initialize(config, platform.services()).hasValue());
    const std::string logDirectory = diagnostics.logDirectory();
    const std::string logFile = diagnostics.logFile();
    CHECK(logDirectory.find("hbn_diagnostics_path_test") != std::string::npos);
    CHECK(logDirectory.find("logs") != std::string::npos);
    CHECK(logFile.find("hbn_diagnostics_path_test.log") != std::string::npos);
    diagnostics.shutdown();

    std::error_code error;
    std::filesystem::remove_all(std::filesystem::path(logDirectory).parent_path(), error);
    platform.shutdown();
}
