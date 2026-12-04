#include <doctest/doctest.h>

#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <string_view>
#include <system_error>

#include <hbn/asset_import/asset_import.hpp>

namespace {

using hbn::asset_import::ImportOptions;
using hbn::asset_import::PackOptions;
using hbn::asset_import::SyncOptions;
using hbn::asset_import::VerifyOptions;

class TempDirectory {
  public:
    TempDirectory() {
        static std::atomic<std::uint64_t> counter{0};
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        path_ = std::filesystem::temp_directory_path() /
                ("hbn_asset_import_pack_" + std::to_string(stamp) + "_" +
                 std::to_string(counter.fetch_add(1)));
        std::filesystem::create_directories(path_);
    }

    ~TempDirectory() {
        std::error_code error;
        std::filesystem::remove_all(path_, error);
    }

    TempDirectory(const TempDirectory&) = delete;
    TempDirectory& operator=(const TempDirectory&) = delete;

    [[nodiscard]] const std::filesystem::path& path() const noexcept { return path_; }

  private:
    std::filesystem::path path_;
};

void WriteText(const std::filesystem::path& path, const std::string_view text) {
    std::filesystem::create_directories(path.parent_path());
    std::ofstream output(path, std::ios::binary | std::ios::trunc);
    output.write(text.data(), static_cast<std::streamsize>(text.size()));
}

std::string ReadText(const std::filesystem::path& path) {
    std::ifstream input(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>());
}

ImportOptions MakeImportOptions(const TempDirectory& temp) {
    ImportOptions options;
    options.projectRoot = temp.path().string();
    options.sourceRoot = "Assets";
    options.outputRoot = "cooked";
    options.database = "import.db";
    options.jobs = 1;
    return options;
}

PackOptions MakePackOptions(const TempDirectory& temp) {
    PackOptions options;
    options.projectRoot = temp.path().string();
    options.configPath = "pack.json";
    options.jobs = 1;
    return options;
}

constexpr std::string_view kPackConfig = R"({
  "package": "hbn_pack_test",
  "version": "0.1.0",
  "target": "windows",
  "source": "Assets",
  "cooked": "cooked",
  "output": "package"
})";

} // namespace

TEST_CASE("asset pack writes and verifies a package") {
    if (!hbn::asset_import::capabilities().pack) {
        return;
    }

    TempDirectory temp;
    WriteText(temp.path() / "Assets" / "a.txt", "packed");
    REQUIRE(hbn::asset_import::runImport(MakeImportOptions(temp)).ok());
    WriteText(temp.path() / "pack.json", kPackConfig);

    PackOptions options = MakePackOptions(temp);
    options.verifyOutput = true;
    const hbn::asset_import::PackSummary summary = hbn::asset_import::runPack(options);

    REQUIRE_MESSAGE(summary.ok(), summary.error);
    CHECK(summary.assetCount >= 1);
    CHECK(summary.bundleCount >= 1);
    CHECK(summary.totalBundleBytes > 0);
    CHECK(summary.outputVerified);
    CHECK(summary.packageName == "hbn_pack_test");
    CHECK(summary.packageVersion == "0.1.0");
    CHECK_FALSE(summary.outputDirectory.empty());
    CHECK(std::filesystem::is_directory(summary.outputDirectory));
    CHECK(
        std::filesystem::exists(std::filesystem::path(summary.outputDirectory) / "manifest.bytes"));
    const std::filesystem::path catalogPath =
        std::filesystem::path(summary.outputDirectory) / "asset_catalog.json";
    REQUIRE(std::filesystem::exists(catalogPath));
    const std::string catalogText = ReadText(catalogPath);
    CHECK(catalogText.find("\"schema\": 1") != std::string::npos);
    CHECK(catalogText.find("\"name\": \"default\"") != std::string::npos);
    CHECK(catalogText.find("Assets/a.txt") != std::string::npos);

    VerifyOptions verify;
    verify.outputRoot = summary.outputDirectory;
    const hbn::asset_import::VerifySummary verified = hbn::asset_import::runVerify(verify);
    REQUIRE_MESSAGE(verified.ok(), verified.error);
    CHECK(verified.bundleCount == summary.bundleCount);
    CHECK(verified.catalogVerified);

    options.clean = true;
    const hbn::asset_import::PackSummary repeated = hbn::asset_import::runPack(options);
    REQUIRE_MESSAGE(repeated.ok(), repeated.error);
    CHECK(ReadText(std::filesystem::path(repeated.outputDirectory) / "asset_catalog.json") ==
          catalogText);
}

TEST_CASE("asset pack and verify report missing inputs") {
    if (!hbn::asset_import::capabilities().pack) {
        return;
    }

    TempDirectory temp;

    const hbn::asset_import::PackSummary packed = hbn::asset_import::runPack(MakePackOptions(temp));
    CHECK_FALSE(packed.ok());
    CHECK(packed.error.find("failed to load pack config") != std::string::npos);

    VerifyOptions verify;
    verify.outputRoot = (temp.path() / "missing-package").string();
    const hbn::asset_import::VerifySummary verified = hbn::asset_import::runVerify(verify);
    CHECK_FALSE(verified.ok());
    CHECK_FALSE(verified.error.empty());
}

TEST_CASE("asset sync imports packs and verifies in order") {
    if (!hbn::asset_import::capabilities().assetSync) {
        return;
    }

    TempDirectory temp;
    WriteText(temp.path() / "Assets" / "a.txt", "synced");
    WriteText(temp.path() / "pack.json", kPackConfig);

    SyncOptions options;
    options.import = MakeImportOptions(temp);
    options.pack = MakePackOptions(temp);

    const hbn::asset_import::SyncSummary summary = hbn::asset_import::runSync(options);
    REQUIRE_MESSAGE(summary.ok(), summary.error);
    CHECK(summary.import.imported == 1);
    CHECK(summary.pack.assetCount >= 1);
    CHECK(summary.verifyExecuted);
    CHECK(summary.verify.ok());
    CHECK_FALSE(summary.pack.outputDirectory.empty());
    CHECK(std::filesystem::is_directory(summary.pack.outputDirectory));

    options.import.dryRun = true;
    const hbn::asset_import::SyncSummary dry = hbn::asset_import::runSync(options);
    CHECK_FALSE(dry.ok());
    CHECK(dry.error.find("dry-run") != std::string::npos);
}

TEST_CASE("asset sync stops before pack when import fails") {
    if (!hbn::asset_import::capabilities().assetSync) {
        return;
    }

    TempDirectory temp;
    WriteText(temp.path() / "pack.json", kPackConfig);

    SyncOptions options;
    options.import = MakeImportOptions(temp);
    options.import.sourceRoot = "Missing";
    options.pack = MakePackOptions(temp);

    const hbn::asset_import::SyncSummary summary = hbn::asset_import::runSync(options);
    CHECK_FALSE(summary.ok());
    CHECK_FALSE(summary.import.ok());
    CHECK(summary.pack.outputDirectory.empty());
    CHECK_FALSE(summary.verifyExecuted);
}
