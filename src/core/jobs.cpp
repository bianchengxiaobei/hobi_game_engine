#include <hbn/core/jobs.hpp>

#include <hbn/core/log.hpp>
#include <hbn/core/thread.hpp>

#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <cstdlib>
#include <exception>
#include <mutex>
#include <string_view>
#include <thread>
#include <vector>

#if !defined(HBN_JOBS_ENABLED)
#define HBN_JOBS_ENABLED 1
#endif

namespace hbn::jobs {
namespace {

constexpr std::uint32_t kMaxWorkerThreads = 64;
constexpr std::size_t kTasksPerWorker = 4;

struct Job {
    ParallelForFn fn = nullptr;
    void* user = nullptr;
    std::size_t count = 0;
    std::size_t grain = 1;
    std::size_t taskCount = 0;
    std::uint64_t epoch = 0;
    std::atomic<std::size_t> next{0};
    std::atomic<std::size_t> remaining{0};
    std::mutex failureMutex;
    std::exception_ptr failure;
};

thread_local std::uint32_t tlsDepth = 0;

struct Pool {
    explicit Pool(const Config& poolConfig) : config(poolConfig) {}

    Config config{};
    std::vector<std::thread> threads;
    std::mutex mutex;
    std::condition_variable work;
    std::condition_variable done;
    Job* active = nullptr;
    std::uint32_t users = 0;
    std::uint64_t nextEpoch = 0;
    bool stopping = false;
    Stats stats{};

    void start();
    void stop();
    void drain(Job& job);
    void workerLoop(std::uint32_t index);
};

std::mutex g_mutex;
std::shared_ptr<Pool> g_pool;
std::uint64_t g_serialCalls = 0;
std::uint64_t g_serialItems = 0;

void Pool::start() {
    const std::uint32_t spawned = config.workerThreads > 1 ? config.workerThreads - 1 : 0;
    threads.reserve(spawned);
    try {
        for (std::uint32_t index = 0; index < spawned; ++index) {
            threads.emplace_back([this, index] { workerLoop(index + 1); });
        }
    } catch (...) {
        stop();
        throw;
    }
}

void Pool::stop() {
    {
        std::lock_guard<std::mutex> lock(mutex);
        stopping = true;
    }
    work.notify_all();
    for (std::thread& thread : threads) {
        if (thread.joinable()) {
            thread.join();
        }
    }
    threads.clear();
    std::lock_guard<std::mutex> lock(mutex);
    active = nullptr;
    users = 0;
}

void Pool::drain(Job& job) {
    for (;;) {
        const std::size_t index = job.next.fetch_add(1, std::memory_order_relaxed);
        if (index >= job.taskCount) {
            break;
        }
        const std::size_t begin = index * job.grain;
        const std::size_t end = std::min(job.count, begin + job.grain);
        try {
            job.fn(job.user, begin, end);
        } catch (...) {
            std::lock_guard<std::mutex> lock(job.failureMutex);
            if (!job.failure) {
                job.failure = std::current_exception();
            }
        }
        if (job.remaining.fetch_sub(1, std::memory_order_acq_rel) == 1) {
            std::lock_guard<std::mutex> lock(mutex);
            done.notify_all();
        }
    }
}

void Pool::workerLoop(const std::uint32_t index) {
    const std::string name = "hbn-job-" + std::to_string(index);
    setCurrentThreadName(name);
    std::uint64_t lastEpoch = 0;
    for (;;) {
        Job* job = nullptr;
        {
            std::unique_lock<std::mutex> lock(mutex);
            work.wait(lock, [this, lastEpoch] {
                return stopping || (active != nullptr && active->epoch != lastEpoch);
            });
            if (stopping) {
                return;
            }
            job = active;
            lastEpoch = job->epoch;
            ++users;
        }
        ++tlsDepth;
        drain(*job);
        --tlsDepth;
        std::lock_guard<std::mutex> lock(mutex);
        --users;
        done.notify_all();
    }
}

void serialize(std::size_t count, ParallelForFn fn, void* user) {
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        ++g_serialCalls;
        g_serialItems += count;
    }
    fn(user, 0, count);
}

std::size_t deriveGrain(std::size_t count, std::size_t workerThreads) noexcept {
    const std::size_t targetTasks = std::max<std::size_t>(1, workerThreads) * kTasksPerWorker;
    return std::max<std::size_t>(1, count / targetTasks);
}

#if HBN_JOBS_ENABLED
std::uint32_t resolveWorkerThreads(const Config& config) {
    std::uint32_t requested = config.workerThreads;
    if (requested == 0) {
        const unsigned hardware = std::thread::hardware_concurrency();
        requested = hardware == 0 ? 1 : static_cast<std::uint32_t>(hardware);
    }
    return std::clamp(requested, 1u, kMaxWorkerThreads);
}
#endif

#if HBN_JOBS_ENABLED
bool parseThreadCount(std::string_view text, std::uint32_t& out) {
    if (text.empty()) {
        return false;
    }
    std::uint64_t value = 0;
    for (const char character : text) {
        if (character < '0' || character > '9') {
            return false;
        }
        value = value * 10 + static_cast<std::uint64_t>(character - '0');
        if (value > kMaxWorkerThreads) {
            return false;
        }
    }
    out = static_cast<std::uint32_t>(value);
    return out != 0;
}
#endif

} // namespace

bool initialize(const Config& config, std::string* error) {
    if (error != nullptr) {
        error->clear();
    }
#if HBN_JOBS_ENABLED
    const std::uint32_t threads = resolveWorkerThreads(config);
#else
    (void)config;
    constexpr std::uint32_t threads = 1;
#endif
    auto pool = std::make_unique<Pool>(Config{threads});
#if HBN_JOBS_ENABLED
    if (threads > 1) {
        try {
            pool->start();
        } catch (const std::exception& exception) {
            if (error != nullptr) {
                *error = exception.what();
            }
            return false;
        }
    }
#else
    (void)error;
#endif

    std::shared_ptr<Pool> previous;
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        previous = std::move(g_pool);
        g_serialCalls = 0;
        g_serialItems = 0;
        g_pool = std::move(pool);
    }
    if (previous) {
        previous->stop();
    }
#if HBN_JOBS_ENABLED
    if (threads > 1) {
        HBN_LOG_INFO("jobs") << "job system initialized: worker_threads=" << threads;
    } else {
        HBN_LOG_INFO("jobs") << "job system disabled; jobs run inline";
    }
#else
    HBN_LOG_INFO("jobs") << "job system disabled at build time; jobs run inline";
#endif
    return true;
}

#if HBN_JOBS_ENABLED
std::string readEnvironment(const char* name) {
#if defined(_MSC_VER)
    char* value = nullptr;
    std::size_t size = 0;
    if (_dupenv_s(&value, &size, name) != 0 || value == nullptr) {
        return {};
    }
    std::string result(value);
    std::free(value);
    return result;
#else
    const char* value = std::getenv(name);
    return value != nullptr ? std::string(value) : std::string{};
#endif
}
#endif

bool initializeFromEnvironment(std::string* error) {
    Config config;
#if HBN_JOBS_ENABLED
    const std::string environment = readEnvironment("HBN_JOBS");
    if (!environment.empty()) {
        const std::string_view text(environment);
        if (text == "auto") {
            config.workerThreads = 0;
        } else if (text == "off" || text == "0") {
            config.workerThreads = 1;
        } else if (!parseThreadCount(text, config.workerThreads)) {
            if (error != nullptr) {
                *error = "HBN_JOBS must be 'auto', 'off', '0', or a thread count in [1, 64]";
            }
            return false;
        }
    }
#endif
    return initialize(config, error);
}

void shutdown() noexcept {
    std::shared_ptr<Pool> pool;
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        pool = std::move(g_pool);
        g_serialCalls = 0;
        g_serialItems = 0;
    }
    if (pool) {
        pool->stop();
    }
}

bool initialized() noexcept {
    std::lock_guard<std::mutex> lock(g_mutex);
    return static_cast<bool>(g_pool);
}

bool compiledIn() noexcept { return HBN_JOBS_ENABLED != 0; }

std::uint32_t workerCount() noexcept {
    std::lock_guard<std::mutex> lock(g_mutex);
    return g_pool ? g_pool->config.workerThreads : 1;
}

Stats stats() noexcept {
    Stats result{};
    std::shared_ptr<Pool> pool;
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        result.calls += g_serialCalls;
        result.serialCalls += g_serialCalls;
        result.items += g_serialItems;
        pool = g_pool;
    }
    if (pool) {
        std::lock_guard<std::mutex> lock(pool->mutex);
        result.calls += pool->stats.calls;
        result.parallelCalls += pool->stats.parallelCalls;
        result.serialCalls += pool->stats.serialCalls;
        result.tasks += pool->stats.tasks;
        result.items += pool->stats.items;
    }
    return result;
}

void resetStats() noexcept {
    std::shared_ptr<Pool> pool;
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        g_serialCalls = 0;
        g_serialItems = 0;
        pool = g_pool;
    }
    if (pool) {
        std::lock_guard<std::mutex> lock(pool->mutex);
        pool->stats = {};
    }
}

void parallelFor(const std::size_t count, const std::size_t grainSize, ParallelForFn fn,
                 void* user) {
    if (count == 0 || fn == nullptr) {
        return;
    }

    std::shared_ptr<Pool> pool;
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        pool = g_pool;
    }
    if (!pool || pool->config.workerThreads <= 1 || tlsDepth > 0) {
        serialize(count, fn, user);
        return;
    }

    Job job;
    job.count = count;
    job.fn = fn;
    job.user = user;
    const std::size_t grain =
        grainSize == 0 ? deriveGrain(count, pool->config.workerThreads) : grainSize;
    job.grain = std::min(std::max<std::size_t>(grain, 1), count);
    job.taskCount = (count + job.grain - 1) / job.grain;
    if (job.taskCount <= 1) {
        serialize(count, fn, user);
        return;
    }

    bool claimed = false;
    {
        std::lock_guard<std::mutex> lock(pool->mutex);
        if (pool->stopping || pool->active != nullptr) {
            // Another caller owns the pool, or it is stopping: count it as
            // serial and run inline after releasing the pool lock.
            ++pool->stats.calls;
            ++pool->stats.serialCalls;
            pool->stats.items += count;
        } else {
            job.epoch = ++pool->nextEpoch;
            job.remaining.store(job.taskCount, std::memory_order_relaxed);
            pool->active = &job;
            ++pool->stats.calls;
            ++pool->stats.parallelCalls;
            pool->stats.tasks += job.taskCount;
            pool->stats.items += count;
            claimed = true;
        }
    }
    if (!claimed) {
        fn(user, 0, count);
        return;
    }
    pool->work.notify_all();

    ++tlsDepth;
    pool->drain(job);
    --tlsDepth;
    {
        std::unique_lock<std::mutex> lock(pool->mutex);
        pool->done.wait(lock, [&job, &pool] {
            return job.remaining.load(std::memory_order_acquire) == 0 && pool->users == 0;
        });
        pool->active = nullptr;
    }
    if (job.failure) {
        std::rethrow_exception(job.failure);
    }
}

} // namespace hbn::jobs
