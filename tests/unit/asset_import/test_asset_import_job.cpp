#include <doctest/doctest.h>

#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>

#include <hbn/asset_import/asset_import.hpp>

namespace {

using hbn::asset_import::AssetJob;
using hbn::asset_import::ImportJobOptions;
using hbn::asset_import::ImportOptions;
using hbn::asset_import::JobKind;
using hbn::asset_import::JobProgress;
using hbn::asset_import::JobState;
using hbn::asset_import::PackJobOptions;

class TempDirectory {
  public:
    TempDirectory() {
        static std::atomic<std::uint64_t> counter{0};
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        path_ = std::filesystem::temp_directory_path() /
                ("hbn_asset_import_job_" + std::to_string(stamp) + "_" +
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

ImportOptions MakeImportOptions(const TempDirectory& temp) {
    ImportOptions options;
    options.projectRoot = temp.path().string();
    options.sourceRoot = "Assets";
    options.outputRoot = "cooked";
    options.database = "import.db";
    options.jobs = 1;
    return options;
}

constexpr std::string_view kPackConfig = R"({
  "package": "hbn_job_test",
  "version": "0.1.0",
  "target": "windows",
  "source": "Assets",
  "cooked": "cooked",
  "output": "package"
})";

} // namespace

TEST_CASE("asset import job runs on a worker and reports success") {
    if (!hbn::asset_import::capabilities().sourceImport) {
        return;
    }

    TempDirectory temp;
    WriteText(temp.path() / "Assets" / "a.txt", "a");
    WriteText(temp.path() / "Assets" / "b.txt", "b");

    ImportJobOptions options;
    options.import = MakeImportOptions(temp);
    AssetJob job(std::move(options));
    CHECK(job.kind() == JobKind::Import);
    CHECK_FALSE(job.cancel());
    CHECK_FALSE(job.running());

    std::string error;
    REQUIRE(job.start(&error));
    job.wait();
    CHECK_FALSE(job.running());

    const JobProgress progress = job.progress();
    CHECK(progress.kind == JobKind::Import);
    CHECK(progress.state == JobState::Succeeded);
    CHECK(hbn::asset_import::jobKindName(progress.kind) == "import");
    CHECK(hbn::asset_import::jobStateName(progress.state) == "succeeded");
    CHECK(progress.stage == "done");
    CHECK(progress.completed == 2);
    CHECK(progress.total == 2);
    CHECK(progress.fraction == 1.0);
    CHECK(progress.error.empty());

    const hbn::asset_import::ImportSummary summary = job.importSummary();
    REQUIRE(summary.ok());
    CHECK(summary.imported == 2);
    CHECK_FALSE(std::filesystem::exists(temp.path() / ".hbn_import.lock"));

    CHECK_FALSE(job.start(&error));
    CHECK_FALSE(error.empty());
}

TEST_CASE("asset job honors the project lock") {
    if (!hbn::asset_import::capabilities().sourceImport) {
        return;
    }

    TempDirectory temp;
    WriteText(temp.path() / "Assets" / "a.txt", "a");
    WriteText(temp.path() / ".hbn_import.lock", "held");
    ImportJobOptions options;
    options.import = MakeImportOptions(temp);

    AssetJob job(std::move(options));
    std::string error;
    CHECK_FALSE(job.start(&error));
    CHECK_FALSE(error.empty());
    CHECK_FALSE(job.running());
    CHECK(job.progress().state == JobState::Failed);

    std::error_code removeError;
    std::filesystem::remove(temp.path() / ".hbn_import.lock", removeError);
    REQUIRE_FALSE(removeError);
    REQUIRE(job.start(&error));
    job.wait();
    CHECK(job.progress().state == JobState::Succeeded);
    CHECK_FALSE(std::filesystem::exists(temp.path() / ".hbn_import.lock"));
}

TEST_CASE("asset import job reports a failed import") {
    if (!hbn::asset_import::capabilities().sourceImport) {
        return;
    }

    TempDirectory temp;
    ImportJobOptions options;
    options.import = MakeImportOptions(temp);
    options.import.sourceRoot = "Missing";
    AssetJob job(std::move(options));

    std::string error;
    REQUIRE(job.start(&error));
    job.wait();

    const JobProgress progress = job.progress();
    CHECK(progress.state == JobState::Failed);
    CHECK(progress.stage == "failed");
    CHECK_FALSE(progress.error.empty());
    CHECK_FALSE(job.importSummary().ok());
    CHECK_FALSE(std::filesystem::exists(temp.path() / ".hbn_import.lock"));
}

TEST_CASE("asset pack job runs from a pack config") {
    if (!hbn::asset_import::capabilities().pack) {
        return;
    }

    TempDirectory temp;
    WriteText(temp.path() / "Assets" / "a.txt", "a");
    const ImportOptions import = MakeImportOptions(temp);
    REQUIRE(hbn::asset_import::runImport(import).ok());
    WriteText(temp.path() / "pack.json", kPackConfig);

    PackJobOptions options;
    options.projectRoot = temp.path().string();
    options.configPath = "pack.json";
    AssetJob job(std::move(options));
    CHECK(job.kind() == JobKind::Pack);

    std::string error;
    REQUIRE(job.start(&error));
    job.wait();

    const JobProgress progress = job.progress();
    CHECK(progress.kind == JobKind::Pack);
    CHECK(progress.state == JobState::Succeeded);
    CHECK(progress.stage == "done");
    CHECK(progress.completed == progress.total);

    const hbn::asset_import::PackSummary summary = job.packSummary();
    REQUIRE(summary.ok());
    CHECK(summary.assetCount >= 1);
    CHECK(summary.bundleCount >= 1);
    CHECK_FALSE(summary.outputDirectory.empty());
    CHECK(std::filesystem::is_directory(summary.outputDirectory));
    CHECK_FALSE(std::filesystem::exists(temp.path() / ".hbn_import.lock"));
}
