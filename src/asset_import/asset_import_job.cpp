#include <hbn/asset_import/asset_import.hpp>

#include <atomic>
#include <chrono>
#include <exception>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <string>
#include <string_view>
#include <system_error>
#include <thread>
#include <utility>
#include <vector>

namespace hbn::asset_import {
namespace {

void SetError(std::string* error, std::string message) {
    if (error != nullptr) {
        *error = std::move(message);
    }
}

std::filesystem::path Utf8Path(std::string_view text) {
    if (text.empty()) {
        return {};
    }
    return std::filesystem::path(
        std::u8string(reinterpret_cast<const char8_t*>(text.data()), text.size()));
}

std::string PathText(const std::filesystem::path& path) {
    const std::u8string text = path.u8string();
    return std::string(reinterpret_cast<const char*>(text.data()), text.size());
}

std::uint64_t ElapsedMs(std::chrono::steady_clock::time_point start) {
    if (start == std::chrono::steady_clock::time_point{}) {
        return 0;
    }
    const auto elapsed = std::chrono::steady_clock::now() - start;
    return static_cast<std::uint64_t>(
        std::chrono::duration_cast<std::chrono::milliseconds>(elapsed).count());
}

std::string LockPathFor(std::string_view projectRoot, std::string_view configured) {
    if (configured.empty()) {
        if (projectRoot.empty()) {
            return {};
        }
        return PathText(Utf8Path(projectRoot) / ".hbn_import.lock");
    }

    const std::filesystem::path configuredPath = Utf8Path(configured);
    if (configuredPath.is_relative() && !projectRoot.empty()) {
        return PathText((Utf8Path(projectRoot) / configuredPath).lexically_normal());
    }
    return PathText(configuredPath.lexically_normal());
}

class FileLock {
  public:
    FileLock() = default;
    ~FileLock() { Release(); }

    FileLock(const FileLock&) = delete;
    FileLock& operator=(const FileLock&) = delete;
    FileLock(FileLock&& other) noexcept : path_(std::move(other.path_)) { other.path_.clear(); }
    FileLock& operator=(FileLock&&) = delete;

    bool Acquire(std::string_view path, std::string* error) {
        Release();
        if (path.empty()) {
            SetError(error, "asset job lock path is empty");
            return false;
        }

        const std::filesystem::path lock = Utf8Path(path);
        std::error_code errorCode;
        if (lock.has_parent_path()) {
            std::filesystem::create_directories(lock.parent_path(), errorCode);
            if (errorCode) {
                SetError(error, "cannot create lock directory: " + errorCode.message());
                return false;
            }
        }

        static std::atomic<std::uint64_t> sequence{0};
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        std::filesystem::path temporary = lock;
        temporary += ".tmp." + std::to_string(stamp) + "." +
                     std::to_string(sequence.fetch_add(1, std::memory_order_relaxed));

        {
            std::ofstream stream(temporary, std::ios::binary | std::ios::trunc);
            if (!stream) {
                SetError(error, "cannot create asset job lock: " + std::string(path));
                return false;
            }
            stream << "hbn_asset_import_job\n";
            if (!stream) {
                SetError(error, "cannot write asset job lock: " + std::string(path));
                std::filesystem::remove(temporary, errorCode);
                return false;
            }
        }

        std::filesystem::create_hard_link(temporary, lock, errorCode);
        std::error_code cleanupError;
        std::filesystem::remove(temporary, cleanupError);
        if (errorCode) {
            std::error_code existsError;
            if (std::filesystem::exists(lock, existsError)) {
                SetError(error,
                         "another asset import/pack job is already running: " + std::string(path));
            } else {
                SetError(error, "cannot acquire asset job lock: " + errorCode.message());
            }
            return false;
        }

        path_ = std::string(path);
        return true;
    }

    void Release() noexcept {
        if (path_.empty()) {
            return;
        }
        std::error_code error;
        std::filesystem::remove(Utf8Path(path_), error);
        path_.clear();
    }

  private:
    std::string path_;
};

bool ValidateImport(const ImportOptions& options, std::string* error) {
    if (options.projectRoot.empty()) {
        SetError(error, "project root is empty");
        return false;
    }
    if (options.sourceRoot.empty()) {
        SetError(error, "source root is empty");
        return false;
    }
    if (options.outputRoot.empty()) {
        SetError(error, "output root is empty");
        return false;
    }
    if (options.jobs == 0) {
        SetError(error, "jobs must be greater than zero");
        return false;
    }
    return true;
}

bool ValidatePack(const PackJobOptions& options, std::string* error) {
    if (options.projectRoot.empty()) {
        SetError(error, "project root is empty");
        return false;
    }
    if (options.configPath.empty()) {
        SetError(error, "pack config path is empty");
        return false;
    }
    return true;
}

std::string ImportFailure(const ImportSummary& summary) {
    if (!summary.error.empty()) {
        return summary.error;
    }
    if (summary.failed != 0) {
        return std::to_string(summary.failed) + " source(s) failed to import";
    }
    return "asset import failed";
}

PackSummary RunPackJob(const PackJobOptions& options) {
    PackOptions pack;
    pack.projectRoot = options.projectRoot;
    pack.configPath = options.configPath;
    return runPack(pack);
}

} // namespace

struct AssetJob::Impl {
    JobKind kind = JobKind::Import;
    ImportJobOptions importOptions;
    PackJobOptions packOptions;
    std::string lockPath;
    mutable std::mutex mutex;
    JobProgress progress;
    ImportSummary importResult;
    PackSummary packResult;
    std::thread worker;
    std::atomic<bool> running{false};
    std::atomic<bool> cancelRequested{false};
    std::chrono::steady_clock::time_point startedAt{};
    bool started = false;

    void Run();
    void Finish(JobState state, std::string stage, std::string message, std::string error);
    void RunImport();
    void RunPack();
};

void AssetJob::Impl::Finish(JobState state, std::string stage, std::string message,
                            std::string error) {
    std::lock_guard<std::mutex> guard(mutex);
    progress.state = state;
    progress.stage = std::move(stage);
    progress.message = std::move(message);
    progress.error = std::move(error);
    progress.elapsedMs = ElapsedMs(startedAt);
    running.store(false, std::memory_order_release);
}

void AssetJob::Impl::RunImport() {
    ImportSummary summary;
    try {
        summary = runImport(importOptions.import, importOptions.explicitSources);
    } catch (const std::exception& exception) {
        summary.error = std::string("asset import exception: ") + exception.what();
    } catch (...) {
        summary.error = "asset import exception";
    }

    std::lock_guard<std::mutex> guard(mutex);
    importResult = std::move(summary);
    const std::uint32_t total = importResult.imported + importResult.skipped + importResult.failed;
    progress.completed = total;
    progress.total = total;
    progress.fraction = 1.0;
    progress.elapsedMs = ElapsedMs(startedAt);
    if (cancelRequested.load(std::memory_order_acquire)) {
        progress.state = JobState::Cancelled;
        progress.stage = "cancelled";
        progress.message = "cancelled after import";
        progress.error.clear();
    } else if (!importResult.ok()) {
        progress.state = JobState::Failed;
        progress.stage = "failed";
        progress.message = "import failed";
        progress.error = ImportFailure(importResult);
    } else {
        progress.state = JobState::Succeeded;
        progress.stage = "done";
        progress.message = "imported " + std::to_string(importResult.imported) + ", skipped " +
                           std::to_string(importResult.skipped) + ", failed " +
                           std::to_string(importResult.failed);
    }
    running.store(false, std::memory_order_release);
}

void AssetJob::Impl::RunPack() {
    PackSummary summary;
    try {
        summary = RunPackJob(packOptions);
    } catch (const std::exception& exception) {
        summary.error = std::string("asset pack exception: ") + exception.what();
    } catch (...) {
        summary.error = "asset pack exception";
    }

    std::lock_guard<std::mutex> guard(mutex);
    packResult = std::move(summary);
    progress.completed = packResult.assetCount;
    progress.total = packResult.assetCount;
    progress.fraction = packResult.ok() ? 1.0 : 0.05;
    progress.elapsedMs = ElapsedMs(startedAt);
    if (cancelRequested.load(std::memory_order_acquire)) {
        progress.state = JobState::Cancelled;
        progress.stage = "cancelled";
        progress.message = "cancelled after pack";
        progress.error.clear();
    } else if (!packResult.ok()) {
        progress.state = JobState::Failed;
        progress.stage = "failed";
        progress.message = "pack failed";
        progress.error = packResult.error.empty() ? "asset pack failed" : packResult.error;
    } else {
        progress.state = JobState::Succeeded;
        progress.stage = "done";
        progress.message = "packed " + std::to_string(packResult.assetCount) + " asset(s) into " +
                           std::to_string(packResult.bundleCount) + " bundle(s)";
    }
    running.store(false, std::memory_order_release);
}

void AssetJob::Impl::Run() {
    {
        std::lock_guard<std::mutex> guard(mutex);
        progress.state = JobState::Running;
        progress.stage = kind == JobKind::Import ? "importing" : "packing";
        progress.message = kind == JobKind::Import ? "importing sources" : "packing assets";
        progress.fraction = 0.05;
        progress.error.clear();
    }

    if (cancelRequested.load(std::memory_order_acquire)) {
        Finish(JobState::Cancelled, "cancelled", "cancelled before work started", {});
        return;
    }

    if (kind == JobKind::Import) {
        RunImport();
    } else {
        RunPack();
    }
}

std::string_view jobKindName(const JobKind kind) noexcept {
    switch (kind) {
    case JobKind::Import:
        return "import";
    case JobKind::Pack:
        return "pack";
    }
    return "unknown";
}

std::string_view jobStateName(const JobState state) noexcept {
    switch (state) {
    case JobState::Idle:
        return "idle";
    case JobState::Running:
        return "running";
    case JobState::Succeeded:
        return "succeeded";
    case JobState::Failed:
        return "failed";
    case JobState::Cancelled:
        return "cancelled";
    }
    return "unknown";
}

AssetJob::AssetJob(ImportJobOptions options) : impl_(std::make_unique<Impl>()) {
    impl_->kind = JobKind::Import;
    impl_->importOptions = std::move(options);
    impl_->lockPath =
        LockPathFor(impl_->importOptions.import.projectRoot, impl_->importOptions.lockPath);
    impl_->progress.kind = JobKind::Import;
}

AssetJob::AssetJob(PackJobOptions options) : impl_(std::make_unique<Impl>()) {
    impl_->kind = JobKind::Pack;
    impl_->packOptions = std::move(options);
    impl_->lockPath = LockPathFor(impl_->packOptions.projectRoot, impl_->packOptions.lockPath);
    impl_->progress.kind = JobKind::Pack;
}

AssetJob::~AssetJob() {
    if (!impl_) {
        return;
    }
    impl_->cancelRequested.store(true, std::memory_order_release);
    wait();
}

bool AssetJob::start(std::string* error) {
    SetError(error, {});
    if (!impl_) {
        SetError(error, "asset job is not initialized");
        return false;
    }

    FileLock lock;
    std::string validation;
    {
        std::lock_guard<std::mutex> guard(impl_->mutex);
        if (impl_->started) {
            SetError(error, "asset job has already been started");
            return false;
        }
        impl_->progress.elapsedMs = 0;

        const bool valid = impl_->kind == JobKind::Import
                               ? ValidateImport(impl_->importOptions.import, &validation)
                               : ValidatePack(impl_->packOptions, &validation);
        if (!valid) {
            impl_->progress.state = JobState::Failed;
            impl_->progress.stage = "failed";
            impl_->progress.error = validation;
            SetError(error, validation);
            return false;
        }

        if (!lock.Acquire(impl_->lockPath, &validation)) {
            impl_->progress.state = JobState::Failed;
            impl_->progress.stage = "failed";
            impl_->progress.error = validation;
            SetError(error, validation);
            return false;
        }

        impl_->started = true;
        impl_->cancelRequested.store(false, std::memory_order_release);
        impl_->running.store(true, std::memory_order_release);
        impl_->startedAt = std::chrono::steady_clock::now();
        impl_->progress.state = JobState::Running;
        impl_->progress.stage = "queued";
        impl_->progress.message = "waiting for worker";
        impl_->progress.fraction = 0.0;
        impl_->progress.elapsedMs = 0;
        impl_->progress.error.clear();

        try {
            impl_->worker = std::thread([this, guard = std::move(lock)]() mutable {
                (void)guard;
                try {
                    impl_->Run();
                } catch (const std::exception& exception) {
                    impl_->Finish(JobState::Failed, "failed", "asset job exception",
                                  "asset job exception: " + std::string(exception.what()));
                } catch (...) {
                    impl_->Finish(JobState::Failed, "failed", "asset job exception",
                                  "asset job exception");
                }
            });
        } catch (const std::exception& exception) {
            impl_->started = false;
            impl_->running.store(false, std::memory_order_release);
            impl_->progress.state = JobState::Failed;
            impl_->progress.stage = "failed";
            impl_->progress.elapsedMs = ElapsedMs(impl_->startedAt);
            impl_->progress.error = std::string("cannot start asset job: ") + exception.what();
            SetError(error, impl_->progress.error);
            return false;
        } catch (...) {
            impl_->started = false;
            impl_->running.store(false, std::memory_order_release);
            impl_->progress.state = JobState::Failed;
            impl_->progress.stage = "failed";
            impl_->progress.elapsedMs = ElapsedMs(impl_->startedAt);
            impl_->progress.error = "cannot start asset job";
            SetError(error, impl_->progress.error);
            return false;
        }
    }
    return true;
}

bool AssetJob::cancel() noexcept {
    if (!impl_ || !impl_->running.load(std::memory_order_acquire)) {
        return false;
    }
    impl_->cancelRequested.store(true, std::memory_order_release);
    return true;
}

void AssetJob::wait() {
    if (!impl_) {
        return;
    }

    std::thread worker;
    {
        std::lock_guard<std::mutex> guard(impl_->mutex);
        if (!impl_->worker.joinable() || impl_->worker.get_id() == std::this_thread::get_id()) {
            return;
        }
        worker = std::move(impl_->worker);
    }
    worker.join();
}

bool AssetJob::running() const noexcept {
    return impl_ && impl_->running.load(std::memory_order_acquire);
}

JobKind AssetJob::kind() const noexcept { return impl_ ? impl_->kind : JobKind::Import; }

JobProgress AssetJob::progress() const {
    if (!impl_) {
        return {};
    }
    std::lock_guard<std::mutex> guard(impl_->mutex);
    JobProgress result = impl_->progress;
    if (result.state == JobState::Running) {
        result.elapsedMs = ElapsedMs(impl_->startedAt);
    }
    return result;
}

ImportSummary AssetJob::importSummary() const {
    if (!impl_) {
        return {};
    }
    std::lock_guard<std::mutex> guard(impl_->mutex);
    return impl_->importResult;
}

PackSummary AssetJob::packSummary() const {
    if (!impl_) {
        return {};
    }
    std::lock_guard<std::mutex> guard(impl_->mutex);
    return impl_->packResult;
}

} // namespace hbn::asset_import
