#include <hbn/core/jobs.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <numeric>
#include <string>
#include <vector>

namespace {

using Clock = std::chrono::steady_clock;

struct Options {
    std::size_t items = 1000000;
    std::uint32_t threads = 0;
    int repeats = 5;
    int warmup = 2;
    double budgetMs = 0.0;
};

double compute(const std::size_t index) {
    const double value = static_cast<double>(index) * 1.0000001 + 3.0;
    return std::sqrt(value) * 1.5 + static_cast<double>(index % 97) * 0.25;
}

double measure(const std::size_t items, const int warmup, const int repeats,
               std::vector<double>& out) {
    std::vector<double> samples;
    samples.reserve(static_cast<std::size_t>(std::max(1, repeats)));
    for (int iteration = 0; iteration < warmup + repeats; ++iteration) {
        const Clock::time_point start = Clock::now();
        hbn::jobs::parallelFor(items, 0, [&out](const std::size_t begin, const std::size_t end) {
            for (std::size_t index = begin; index < end; ++index) {
                out[index] = compute(index);
            }
        });
        const Clock::time_point finish = Clock::now();
        if (iteration >= warmup) {
            samples.push_back(std::chrono::duration<double, std::milli>(finish - start).count());
        }
    }
    std::sort(samples.begin(), samples.end());
    return samples[samples.size() / 2];
}

bool parseOptions(const int argc, char** argv, Options& options) {
    for (int index = 1; index < argc; ++index) {
        if (std::strncmp(argv[index], "--items=", 8) == 0) {
            const long long value = std::atoll(argv[index] + 8);
            if (value <= 0) {
                std::fprintf(stderr, "--items must be positive\n");
                return false;
            }
            options.items = static_cast<std::size_t>(value);
        } else if (std::strncmp(argv[index], "--threads=", 10) == 0) {
            const int value = std::atoi(argv[index] + 10);
            if (value < 0) {
                std::fprintf(stderr, "--threads must be >= 0\n");
                return false;
            }
            options.threads = static_cast<std::uint32_t>(value);
        } else if (std::strncmp(argv[index], "--repeats=", 10) == 0) {
            options.repeats = std::atoi(argv[index] + 10);
        } else if (std::strncmp(argv[index], "--warmup=", 9) == 0) {
            options.warmup = std::atoi(argv[index] + 9);
        } else if (std::strncmp(argv[index], "--budget-ms=", 12) == 0) {
            options.budgetMs = std::atof(argv[index] + 12);
        } else {
            std::fprintf(stderr, "unknown argument: %s\n", argv[index]);
            return false;
        }
    }
    if (options.repeats < 1 || options.warmup < 0) {
        std::fprintf(stderr, "--repeats must be >= 1 and --warmup >= 0\n");
        return false;
    }
    return true;
}

} // namespace

int main(int argc, char** argv) {
    Options options;
    if (!parseOptions(argc, argv, options)) {
        return 2;
    }

    std::vector<double> serialValues(options.items);
    std::vector<double> parallelValues(options.items);

    hbn::jobs::shutdown();
    const double serialMs = measure(options.items, options.warmup, options.repeats, serialValues);

    std::string error;
    if (!hbn::jobs::initialize(hbn::jobs::Config{options.threads}, &error)) {
        std::fprintf(stderr, "job system initialization failed: %s\n", error.c_str());
        return 1;
    }
    if (hbn::jobs::workerCount() < 2) {
        hbn::jobs::shutdown();
        std::fprintf(stderr, "skip: job system has no worker threads\n");
        return 77;
    }
    const std::uint32_t workerThreads = hbn::jobs::workerCount();
    const double parallelMs =
        measure(options.items, options.warmup, options.repeats, parallelValues);
    hbn::jobs::shutdown();

    const double serialSum = std::accumulate(serialValues.begin(), serialValues.end(), 0.0);
    const double parallelSum = std::accumulate(parallelValues.begin(), parallelValues.end(), 0.0);
    if (serialSum != parallelSum) {
        std::fprintf(stderr, "job result mismatch: serial=%.9f parallel=%.9f\n", serialSum,
                     parallelSum);
        return 1;
    }

    const double speedup = parallelMs > 0.0 ? serialMs / parallelMs : 0.0;
    std::printf("jobs: items=%zu threads=%u serial_ms=%.3f parallel_ms=%.3f speedup=%.2fx\n",
                options.items, workerThreads, serialMs, parallelMs, speedup);

    if (options.budgetMs > 0.0 && parallelMs > options.budgetMs) {
        std::fprintf(stderr, "parallel budget exceeded: %.3fms > %.3fms\n", parallelMs,
                     options.budgetMs);
        return 1;
    }
    return 0;
}
