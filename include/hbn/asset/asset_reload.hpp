#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace hbn::asset {

struct AssetReloadConfig {
    std::string sourceRoot;
    std::chrono::milliseconds debounce{300};
    std::chrono::milliseconds retryBackoff{1000};
};

struct AssetReloadBatch {
    std::vector<std::string> changedSources; // Source-root-relative, forward-slash UTF-8.
};

struct AssetReloadStatus {
    bool watching = false;
    bool retryPending = false;
    std::uint64_t applied = 0;
    std::uint64_t failed = 0;
    std::string lastError;
};

// Main-thread source watcher with debounce. It ignores `.parcelmeta` and
// `.parcel.json` sidecars so importing does not trigger another reload loop.
class AssetReloadWatcher {
  public:
    AssetReloadWatcher();
    ~AssetReloadWatcher();

    AssetReloadWatcher(const AssetReloadWatcher&) = delete;
    AssetReloadWatcher& operator=(const AssetReloadWatcher&) = delete;
    AssetReloadWatcher(AssetReloadWatcher&&) = delete;
    AssetReloadWatcher& operator=(AssetReloadWatcher&&) = delete;

    bool start(AssetReloadConfig config, std::string* error = nullptr);
    void stop();
    void reset();
    [[nodiscard]] bool running() const noexcept;
    [[nodiscard]] std::size_t trackedFiles() const noexcept;
    // Poll on the main thread. Returns true once a change batch has been stable
    // for the configured debounce interval. Removed files are included.
    bool poll(std::chrono::steady_clock::time_point now, AssetReloadBatch& batch,
              std::string* error = nullptr);

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

// Serializes reload batches and retries a failed callback after a backoff.
// `update` is main-thread only; the callback runs synchronously.
class AssetHotReloadCoordinator {
  public:
    using Callback = std::function<bool(const AssetReloadBatch&, std::string*)>;

    AssetHotReloadCoordinator();
    ~AssetHotReloadCoordinator();

    AssetHotReloadCoordinator(const AssetHotReloadCoordinator&) = delete;
    AssetHotReloadCoordinator& operator=(const AssetHotReloadCoordinator&) = delete;
    AssetHotReloadCoordinator(AssetHotReloadCoordinator&&) = delete;
    AssetHotReloadCoordinator& operator=(AssetHotReloadCoordinator&&) = delete;

    bool start(AssetReloadConfig config, Callback callback, std::string* error = nullptr);
    void stop();
    void update(std::chrono::steady_clock::time_point now);
    [[nodiscard]] bool running() const noexcept;
    [[nodiscard]] std::size_t trackedFiles() const noexcept;
    [[nodiscard]] const AssetReloadStatus& status() const noexcept;

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace hbn::asset
