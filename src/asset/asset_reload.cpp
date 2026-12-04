#include <hbn/asset/asset_reload.hpp>

#include <algorithm>
#include <filesystem>
#include <map>
#include <set>
#include <string_view>
#include <system_error>
#include <utility>

namespace hbn::asset {
namespace {

struct FileStamp {
    std::filesystem::file_time_type modified{};
    std::uintmax_t size = 0;

    [[nodiscard]] bool operator==(const FileStamp& other) const noexcept {
        return modified == other.modified && size == other.size;
    }
};

bool isIgnored(std::string_view path) {
    return path.ends_with(".parcelmeta") || path.ends_with(".parcel.json") ||
           path.ends_with(".tmp") || path == ".hbn_import.lock";
}

bool collectFiles(const std::filesystem::path& root, std::map<std::string, FileStamp>& files,
                  std::string* error) {
    std::error_code code;
    if (!std::filesystem::is_directory(root, code) || code) {
        if (error != nullptr) {
            *error = "asset source root is not a directory: " + root.string();
        }
        return false;
    }

    std::map<std::string, FileStamp> found;
    std::filesystem::recursive_directory_iterator iterator(
        root, std::filesystem::directory_options::skip_permission_denied, code);
    if (code) {
        if (error != nullptr) {
            *error = "failed to scan asset source root: " + code.message();
        }
        return false;
    }
    const std::filesystem::recursive_directory_iterator end;
    while (iterator != end) {
        if (code) {
            code.clear();
        }
        const std::filesystem::directory_entry entry = *iterator;
        if (entry.is_regular_file(code) && !code) {
            const std::filesystem::path relative =
                std::filesystem::relative(entry.path(), root, code);
            if (!code) {
                std::string path = relative.generic_string();
                if (!path.empty() && !isIgnored(path)) {
                    FileStamp stamp;
                    stamp.modified = entry.last_write_time(code);
                    if (!code) {
                        stamp.size = entry.file_size(code);
                    }
                    if (!code) {
                        found.emplace(std::move(path), stamp);
                    }
                    code.clear();
                }
            }
            code.clear();
        }
        iterator.increment(code);
    }
    files = std::move(found);
    return true;
}

} // namespace

struct AssetReloadWatcher::Impl {
    AssetReloadConfig config;
    std::map<std::string, FileStamp> files;
    std::set<std::string> pending;
    std::filesystem::path root;
    std::chrono::steady_clock::time_point lastChange{};
    bool running = false;
};

AssetReloadWatcher::AssetReloadWatcher() : impl_(std::make_unique<Impl>()) {}
AssetReloadWatcher::~AssetReloadWatcher() = default;

bool AssetReloadWatcher::start(AssetReloadConfig config, std::string* error) {
    stop();
    if (config.sourceRoot.empty()) {
        if (error != nullptr) {
            *error = "asset source root is empty";
        }
        return false;
    }
    std::error_code code;
    impl_->root = std::filesystem::absolute(config.sourceRoot, code);
    if (code) {
        if (error != nullptr) {
            *error = "failed to resolve asset source root: " + code.message();
        }
        impl_->root.clear();
        return false;
    }
    impl_->config = std::move(config);
    if (!collectFiles(impl_->root, impl_->files, error)) {
        impl_->files.clear();
        impl_->root.clear();
        return false;
    }
    impl_->pending.clear();
    impl_->lastChange = std::chrono::steady_clock::time_point{};
    impl_->running = true;
    return true;
}

void AssetReloadWatcher::stop() {
    impl_->running = false;
    impl_->files.clear();
    impl_->pending.clear();
    impl_->root.clear();
    impl_->lastChange = std::chrono::steady_clock::time_point{};
}

void AssetReloadWatcher::reset() {
    if (!impl_->running) {
        return;
    }
    std::string ignored;
    (void)collectFiles(impl_->root, impl_->files, &ignored);
    impl_->pending.clear();
    impl_->lastChange = std::chrono::steady_clock::time_point{};
}

bool AssetReloadWatcher::running() const noexcept { return impl_->running; }

std::size_t AssetReloadWatcher::trackedFiles() const noexcept { return impl_->files.size(); }

bool AssetReloadWatcher::poll(std::chrono::steady_clock::time_point now, AssetReloadBatch& batch,
                              std::string* error) {
    if (!impl_->running) {
        if (error != nullptr) {
            *error = "asset reload watcher is not running";
        }
        return false;
    }
    std::map<std::string, FileStamp> current;
    if (!collectFiles(impl_->root, current, error)) {
        return false;
    }

    bool changed = false;
    for (const auto& [path, stamp] : current) {
        const auto existing = impl_->files.find(path);
        if (existing == impl_->files.end() || !(existing->second == stamp)) {
            impl_->pending.insert(path);
            changed = true;
        }
    }
    for (const auto& [path, stamp] : impl_->files) {
        (void)stamp;
        if (current.find(path) == current.end()) {
            impl_->pending.insert(path);
            changed = true;
        }
    }
    impl_->files = std::move(current);
    if (changed) {
        impl_->lastChange = now;
    }
    if (impl_->pending.empty()) {
        return false;
    }
    if (now - impl_->lastChange < impl_->config.debounce) {
        return false;
    }

    batch.changedSources.assign(impl_->pending.begin(), impl_->pending.end());
    impl_->pending.clear();
    return true;
}

struct AssetHotReloadCoordinator::Impl {
    AssetReloadWatcher watcher;
    AssetHotReloadCoordinator::Callback callback;
    AssetReloadStatus status;
    AssetReloadBatch retryBatch;
    AssetReloadConfig config;
    std::chrono::steady_clock::time_point nextAttempt{};
    bool running = false;
    bool retryPending = false;

    bool run(const AssetReloadBatch& batch, std::chrono::steady_clock::time_point now) {
        std::string error;
        bool applied = false;
        try {
            applied = callback ? callback(batch, &error) : false;
        } catch (...) {
            applied = false;
            error = "asset reload callback threw";
        }
        if (applied) {
            ++status.applied;
            status.lastError.clear();
            status.retryPending = false;
            retryPending = false;
            retryBatch = {};
            return true;
        }
        ++status.failed;
        status.lastError = error.empty() ? "asset reload failed" : std::move(error);
        status.retryPending = true;
        retryPending = true;
        retryBatch = batch;
        nextAttempt = now + config.retryBackoff;
        return false;
    }
};

AssetHotReloadCoordinator::AssetHotReloadCoordinator() : impl_(std::make_unique<Impl>()) {}
AssetHotReloadCoordinator::~AssetHotReloadCoordinator() = default;

bool AssetHotReloadCoordinator::start(AssetReloadConfig config, Callback callback,
                                      std::string* error) {
    stop();
    if (!callback) {
        if (error != nullptr) {
            *error = "asset reload callback is empty";
        }
        return false;
    }
    impl_->config = config;
    impl_->callback = std::move(callback);
    if (!impl_->watcher.start(std::move(config), error)) {
        impl_->callback = {};
        return false;
    }
    impl_->status = {};
    impl_->status.watching = true;
    impl_->retryBatch = {};
    impl_->retryPending = false;
    impl_->running = true;
    return true;
}

void AssetHotReloadCoordinator::stop() {
    impl_->watcher.stop();
    impl_->callback = {};
    impl_->status = {};
    impl_->retryBatch = {};
    impl_->retryPending = false;
    impl_->running = false;
}

void AssetHotReloadCoordinator::update(std::chrono::steady_clock::time_point now) {
    if (!impl_->running) {
        return;
    }
    if (impl_->retryPending) {
        if (now < impl_->nextAttempt) {
            return;
        }
        if (impl_->run(impl_->retryBatch, now)) {
            return;
        }
        return;
    }

    AssetReloadBatch batch;
    std::string error;
    if (!impl_->watcher.poll(now, batch, &error)) {
        if (!error.empty()) {
            impl_->status.lastError = std::move(error);
        }
        return;
    }
    if (batch.changedSources.empty()) {
        return;
    }
    (void)impl_->run(batch, now);
}

bool AssetHotReloadCoordinator::running() const noexcept { return impl_->running; }

std::size_t AssetHotReloadCoordinator::trackedFiles() const noexcept {
    return impl_->watcher.trackedFiles();
}

const AssetReloadStatus& AssetHotReloadCoordinator::status() const noexcept {
    return impl_->status;
}

} // namespace hbn::asset
