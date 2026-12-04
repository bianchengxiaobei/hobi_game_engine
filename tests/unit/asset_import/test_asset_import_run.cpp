#include <doctest/doctest.h>

#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

#include <hbn/asset_import/asset_import.hpp>

namespace {

using hbn::asset_import::ImportOptions;
using hbn::asset_import::ImportSummary;

class TempDirectory {
  public:
    TempDirectory() {
        static std::atomic<std::uint64_t> counter{0};
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        path_ = std::filesystem::temp_directory_path() /
                ("hbn_asset_import_run_" + std::to_string(stamp) + "_" +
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

void WriteText(const std::filesystem::path& path, std::string_view text) {
    std::filesystem::create_directories(path.parent_path());
    std::ofstream output(path, std::ios::binary | std::ios::trunc);
    output.write(text.data(), static_cast<std::streamsize>(text.size()));
}

ImportOptions MakeOptions(const TempDirectory& temp) {
    ImportOptions options;
    options.projectRoot = temp.path().string();
    options.sourceRoot = "Assets";
    options.outputRoot = "cooked";
    options.database = "import.db";
    options.target = "windows";
    options.jobs = 1;
    return options;
}

} // namespace

TEST_CASE("asset import runs incremental imports and preserves explicit source records") {
    if (!hbn::asset_import::capabilities().sourceImport) {
        return;
    }

    TempDirectory temp;
    WriteText(temp.path() / "Assets" / "a.txt", "a1");
    WriteText(temp.path() / "Assets" / "b.txt", "b1");

    const ImportOptions options = MakeOptions(temp);
    ImportSummary first = hbn::asset_import::runImport(options);
    REQUIRE(first.ok());
    CHECK(first.imported == 2);
    CHECK(first.skipped == 0);
    CHECK(first.failed == 0);
    REQUIRE(first.entries.size() == 2);
    CHECK(std::filesystem::is_regular_file(temp.path() / "Assets" / "a.txt.parcelmeta"));
    CHECK(std::filesystem::is_regular_file(temp.path() / "Assets" / "b.txt.parcelmeta"));
    CHECK(std::filesystem::is_regular_file(temp.path() / "cooked" / "import_report.json"));

    WriteText(temp.path() / "Assets" / "a.txt", "a2");
    ImportSummary explicitImport =
        hbn::asset_import::runImport(options, std::vector<std::string>{"Assets/a.txt"});
    REQUIRE(explicitImport.ok());
    CHECK(explicitImport.imported == 1);
    CHECK(explicitImport.failed == 0);

    ImportSummary preserved = hbn::asset_import::runImport(options);
    REQUIRE(preserved.ok());
    CHECK(preserved.imported == 0);
    CHECK(preserved.skipped == 2);

    ImportOptions forced = options;
    forced.force = true;
    ImportSummary forcedImport = hbn::asset_import::runImport(forced);
    REQUIRE(forcedImport.ok());
    CHECK(forcedImport.imported == 2);
    CHECK(forcedImport.skipped == 0);
}

TEST_CASE("asset import dry-run reports work without writing metadata") {
    if (!hbn::asset_import::capabilities().sourceImport) {
        return;
    }

    TempDirectory temp;
    WriteText(temp.path() / "Assets" / "dry.txt", "dry");
    ImportOptions options = MakeOptions(temp);
    options.dryRun = true;

    const ImportSummary summary = hbn::asset_import::runImport(options);
    REQUIRE(summary.ok());
    CHECK(summary.imported == 1);
    CHECK_FALSE(std::filesystem::exists(temp.path() / "Assets" / "dry.txt.parcelmeta"));
}

TEST_CASE("asset import validates required paths") {
    if (!hbn::asset_import::capabilities().sourceImport) {
        return;
    }

    ImportOptions options;
    options.sourceRoot = "Assets";
    options.outputRoot = "cooked";
    const ImportSummary missingProject = hbn::asset_import::runImport(options);
    CHECK_FALSE(missingProject.error.empty());

    options.projectRoot = ".";
    options.sourceRoot.clear();
    const ImportSummary missingSource = hbn::asset_import::runImport(options);
    CHECK_FALSE(missingSource.error.empty());
}
