#include <hbn/core/jobs.hpp>
#include <hbn/scene/vfx_simulation.hpp>

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

namespace {

using Clock = std::chrono::steady_clock;

struct Options {
    std::size_t particles = 50000;
    std::uint32_t threads = 0;
    int repeats = 7;
    int warmup = 2;
    double budgetMs = 0.0;
};

hbn::vfx::VfxEffectDesc makeEffect(const std::size_t particles) {
    hbn::vfx::VfxEffectDesc effect;
    effect.name = "particle benchmark";
    effect.emissionRate = static_cast<float>(particles);
    effect.lifetime = 10000.0f;
    effect.startSpeed = 0.0f;
    effect.gravity = {};
    effect.size = 1.0f;
    effect.duration = 10000.0f;
    effect.looping = true;
    effect.maxParticles = static_cast<std::uint32_t>(particles);
    effect.seed = 12345;
    return effect;
}

double measure(const std::size_t particles, const int warmup, const int repeats,
               std::vector<double>& samples) {
    hbn::vfx::VfxSimulation simulation(makeEffect(particles));
    simulation.step(1.0f, true);
    for (int iteration = 0; iteration < warmup + repeats; ++iteration) {
        const Clock::time_point start = Clock::now();
        simulation.step(1.0f / 60.0f, false);
        const Clock::time_point finish = Clock::now();
        if (iteration >= warmup) {
            samples.push_back(std::chrono::duration<double, std::milli>(finish - start).count());
        }
    }
    return static_cast<double>(simulation.particles().size());
}

bool parseOptions(const int argc, char** argv, Options& options) {
    for (int index = 1; index < argc; ++index) {
        if (std::strncmp(argv[index], "--particles=", 12) == 0) {
            const long long value = std::atoll(argv[index] + 12);
            if (value <= 0) {
                std::fprintf(stderr, "--particles must be positive\n");
                return false;
            }
            options.particles = static_cast<std::size_t>(value);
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
    if (options.particles > 1000000) {
        std::fprintf(stderr, "--particles must be <= 1000000\n");
        return false;
    }
    return true;
}

} // namespace

int main(const int argc, char** argv) {
    Options options;
    if (!parseOptions(argc, argv, options)) {
        return 2;
    }

    std::vector<double> serialSamples;
    serialSamples.reserve(static_cast<std::size_t>(options.repeats));
    hbn::jobs::shutdown();
    const double serialCount =
        measure(options.particles, options.warmup, options.repeats, serialSamples);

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

    std::vector<double> parallelSamples;
    parallelSamples.reserve(static_cast<std::size_t>(options.repeats));
    const double parallelCount =
        measure(options.particles, options.warmup, options.repeats, parallelSamples);
    hbn::jobs::shutdown();

    if (serialCount != parallelCount) {
        std::fprintf(stderr, "particle count mismatch: serial=%.0f parallel=%.0f\n", serialCount,
                     parallelCount);
        return 1;
    }

    std::sort(serialSamples.begin(), serialSamples.end());
    std::sort(parallelSamples.begin(), parallelSamples.end());
    const double serialMs = serialSamples[serialSamples.size() / 2];
    const double parallelMs = parallelSamples[parallelSamples.size() / 2];
    const double speedup = parallelMs > 0.0 ? serialMs / parallelMs : 0.0;
    std::printf("vfx_particles: particles=%.0f threads=%u serial_ms=%.3f parallel_ms=%.3f "
                "speedup=%.2fx\n",
                serialCount, workerThreads, serialMs, parallelMs, speedup);

    if (options.budgetMs > 0.0 && parallelMs > options.budgetMs) {
        std::fprintf(stderr, "parallel budget exceeded: %.3fms > %.3fms\n", parallelMs,
                     options.budgetMs);
        return 1;
    }
    return 0;
}
