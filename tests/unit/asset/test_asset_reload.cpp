#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <hbn/asset/asset_reload.hpp>

#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>
#include <system_error>

namespace {

class TempDirectory {
  public:
    TempDirectory() {
        static std::atomic<std::uint64_t> counter{0};
        path_ = std::filesystem::temp_directory_path() /
                ("hbn_asset_reload_" + std::to_string(counter.fetch_add(1)));
        std::filesystem::remove_all(path_);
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

void writeText(const std::filesystem::path& path, std::string_view text) {
    std::filesystem::create_directories(path.parent_path());
    std::ofstream output(path, std::ios::binary | std::ios::trunc);
    REQUIRE(output);
    output.write(text.data(), static_cast<std::streamsize>(text.size()));
    REQUIRE(output);
}

void touchFuture(const std::filesystem::path& path) {
    std::error_code error;
    const auto future = std::filesystem::file_time_type::clock::now() + std::chrono::seconds(5);
    std::filesystem::last_write_time(path, future, error);
    REQUIRE_FALSE(error);
}

} // namespace

TEST_CASE("asset reload watcher debounces source changes") {
    const TempDirectory temp;
    const std::filesystem::path sourceRoot = temp.path() / "Assets";
    writeText(sourceRoot / "textures/hero.png", "one");
    writeText(sourceRoot / "textures/hero.png.parcelmeta", "{}");

    hbn::asset::AssetReloadConfig config;
    config.sourceRoot = sourceRoot.string();
    config.debounce = std::chrono::milliseconds(300);
    hbn::asset::AssetReloadWatcher watcher;
    std::string error;
    REQUIRE_MESSAGE(watcher.start(config, &error), error);
    CHECK(watcher.running());
    CHECK(watcher.trackedFiles() == 1);

    const auto start = std::chrono::steady_clock::now();
    hbn::asset::AssetReloadBatch batch;
    CHECK_FALSE(watcher.poll(start, batch, &error));
    CHECK(batch.changedSources.empty());

    writeText(sourceRoot / "textures/hero.png", "two");
    touchFuture(sourceRoot / "textures/hero.png");
    CHECK_FALSE(watcher.poll(start + std::chrono::milliseconds(100), batch, &error));
    CHECK(batch.changedSources.empty());

    REQUIRE(watcher.poll(start + std::chrono::milliseconds(400), batch, &error));
    REQUIRE(batch.changedSources.size() == 1);
    CHECK(batch.changedSources.front() == "textures/hero.png");
    CHECK_FALSE(watcher.poll(start + std::chrono::milliseconds(500), batch, &error));
}

TEST_CASE("asset reload coordinator retries failed batches") {
    const TempDirectory temp;
    const std::filesystem::path sourceRoot = temp.path() / "Assets";
    writeText(sourceRoot / "a.txt", "one");

    hbn::asset::AssetReloadConfig config;
    config.sourceRoot = sourceRoot.string();
    config.debounce = std::chrono::milliseconds(50);
    config.retryBackoff = std::chrono::milliseconds(100);

    std::size_t calls = 0;
    hbn::asset::AssetReloadBatch lastBatch;
    hbn::asset::AssetHotReloadCoordinator coordinator;
    std::string error;
    REQUIRE_MESSAGE(coordinator.start(
                        config,
                        [&](const hbn::asset::AssetReloadBatch& batch, std::string* callbackError) {
                            ++calls;
                            lastBatch = batch;
                            if (calls == 1) {
                                *callbackError = "first reload failed";
                                return false;
                            }
                            return true;
                        },
                        &error),
                    error);

    const auto start = std::chrono::steady_clock::now();
    writeText(sourceRoot / "a.txt", "two");
    touchFuture(sourceRoot / "a.txt");
    coordinator.update(start + std::chrono::milliseconds(20));
    CHECK(calls == 0);
    coordinator.update(start + std::chrono::milliseconds(80));
    CHECK(calls == 1);
    CHECK(coordinator.status().failed == 1);
    CHECK(coordinator.status().retryPending);

    coordinator.update(start + std::chrono::milliseconds(150));
    CHECK(calls == 1);
    coordinator.update(start + std::chrono::milliseconds(200));
    CHECK(calls == 2);
    CHECK(coordinator.status().applied == 1);
    CHECK_FALSE(coordinator.status().retryPending);
    REQUIRE(lastBatch.changedSources.size() == 1);
    CHECK(lastBatch.changedSources.front() == "a.txt");
}
