#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <type_traits>
#include <utility>

namespace hbn::jobs {

// Total participating threads, including the calling thread. 0 selects
// std::thread::hardware_concurrency(); the value is clamped to [1, 64].
struct Config {
    std::uint32_t workerThreads = 0;
};

struct Stats {
    std::uint64_t calls = 0;
    std::uint64_t parallelCalls = 0;
    std::uint64_t serialCalls = 0;
    std::uint64_t tasks = 0;
    std::uint64_t items = 0;
};

// Initializes the process-global pool. Call from the main thread while no job
// is running; re-initializing stops the previous pool first. Stops are not
// synchronized with in-flight parallelFor calls, so callers must join them.
// Returns false only when threads cannot be created.
bool initialize(const Config& config = {}, std::string* error = nullptr);

// Initializes from HBN_JOBS: "auto" or unset selects hardware concurrency,
// "off" or "0" forces inline execution, and a positive integer sets the total
// thread count.
bool initializeFromEnvironment(std::string* error = nullptr);

void shutdown() noexcept;

bool initialized() noexcept;

// True when the build includes worker threads (HBN_ENABLE_JOBS=ON).
bool compiledIn() noexcept;

// Effective participating thread count; 1 means every job runs inline.
std::uint32_t workerCount() noexcept;

Stats stats() noexcept;
void resetStats() noexcept;

// fn is invoked once per contiguous [begin, end) range partition. The range
// is [0, count); grainSize 0 derives a grain from count and workerCount().
// When the pool is not initialized, is single-threaded, or is called from
// inside a job callback, fn runs once inline over the whole range. Callbacks
// must only touch POD/SoA buffers: no World, entt registry, bgfx, or assets.
// Exceptions thrown by a callback are rethrown on the calling thread after all
// tasks finish. Never shut down the pool from inside a callback.
using ParallelForFn = void (*)(void* user, std::size_t begin, std::size_t end);

void parallelFor(std::size_t count, std::size_t grainSize, ParallelForFn fn, void* user);

template <typename Fn> void parallelFor(std::size_t count, std::size_t grainSize, Fn&& fn) {
    using Callable = std::remove_reference_t<Fn>;
    Callable callable(std::forward<Fn>(fn));
    const ParallelForFn invoke = [](void* user, std::size_t begin, std::size_t end) {
        (*static_cast<Callable*>(user))(begin, end);
    };
    void* user = const_cast<void*>(static_cast<const void*>(std::addressof(callable)));
    parallelFor(count, grainSize, invoke, user);
}

} // namespace hbn::jobs
