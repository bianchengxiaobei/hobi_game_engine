#include <hbn/destruction/destruction.hpp>
#include <hbn/scene/components.hpp>
#include <hbn/world/world.hpp>

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

namespace {

struct Options {
    std::uint32_t chunks = 32;
    std::uint32_t samples = 7;
    double budgetMs = 2.0;
};

bool parseU32(const char* text, std::uint32_t& value) {
    char* end = nullptr;
    errno = 0;
    const unsigned long parsed = std::strtoul(text, &end, 10);
    if (errno != 0 || end == text || *end != '\0' || parsed == 0 || parsed > UINT32_MAX) {
        return false;
    }
    value = static_cast<std::uint32_t>(parsed);
    return true;
}

bool parseOptions(const int argc, char** argv, Options& options) {
    for (int index = 1; index < argc; ++index) {
        if (std::strncmp(argv[index], "--chunks=", 9) == 0) {
            if (!parseU32(argv[index] + 9, options.chunks)) {
                return false;
            }
        } else if (std::strncmp(argv[index], "--samples=", 10) == 0) {
            if (!parseU32(argv[index] + 10, options.samples)) {
                return false;
            }
        } else if (std::strncmp(argv[index], "--budget-ms=", 12) == 0) {
            char* end = nullptr;
            errno = 0;
            const double parsed = std::strtod(argv[index] + 12, &end);
            if (errno != 0 || end == argv[index] + 12 || *end != '\0' || parsed <= 0.0) {
                return false;
            }
            options.budgetMs = parsed;
        } else {
            std::fprintf(stderr, "unknown argument: %s\n", argv[index]);
            return false;
        }
    }
    return true;
}

class BenchFractureProvider final : public hbn::destruction::FractureProvider {
  public:
    bool fracture(const hbn::destruction::FractureRequest&,
                  std::vector<hbn::destruction::FractureChunkDesc>& chunks,
                  std::string*) override {
        chunks.resize(chunkCount);
        for (hbn::destruction::FractureChunkDesc& chunk : chunks) {
            chunk.positions = {hbn::Vec3{0.0F, 0.0F, 0.0F}, hbn::Vec3{1.0F, 0.0F, 0.0F},
                               hbn::Vec3{0.0F, 1.0F, 0.0F}, hbn::Vec3{0.0F, 0.0F, 1.0F}};
            chunk.indices = {0, 1, 2, 0, 2, 3};
            chunk.convexHull = chunk.positions;
            chunk.mass = 1.0F;
        }
        return true;
    }

    std::uint32_t chunkCount = 32;
};

struct SampleResult {
    double ms = 0.0;
    std::size_t spawned = 0;
};

SampleResult runSample(const std::uint32_t chunks) {
    hbn::World world;
    hbn::PersistentId target;
    target = world.commands().create({}, [&world, chunks](const entt::entity entity) {
        world.registry().emplace<hbn::LocalTransform>(entity, hbn::LocalTransform{});
        hbn::Destructible destructible;
        destructible.health = 1.0F;
        destructible.impactThreshold = 0.0F;
        destructible.maxChunks = chunks;
        world.registry().emplace<hbn::Destructible>(entity, destructible);
    });
    world.flushStructural();

    BenchFractureProvider provider;
    provider.chunkCount = chunks;
    hbn::destruction::DestructionSystemConfig config;
    config.maxChunksPerObject = chunks;
    config.maxChunksPerFrame = chunks;
    config.globalChunkBudget = 128;
    config.hardChunkBudget = 128;
    hbn::destruction::DestructionSystem system(&provider, config);
    hbn::destruction::DamageEvent damage;
    damage.target = target;
    damage.amount = 1.0F;
    system.applyDamage(damage);

    const auto begin = std::chrono::steady_clock::now();
    system.update(world, 1.0F / 60.0F);
    const auto end = std::chrono::steady_clock::now();
    return SampleResult{std::chrono::duration<double, std::milli>(end - begin).count(),
                        system.stats().spawnedDebris};
}

} // namespace

int main(int argc, char** argv) {
    Options options;
    if (!parseOptions(argc, argv, options) || options.chunks == 0 || options.samples == 0) {
        std::fprintf(stderr, "usage: hbn_destruction_bench [--chunks=N] [--samples=N] "
                             "[--budget-ms=MS]\n");
        return 2;
    }

    std::vector<double> samples;
    samples.reserve(options.samples);
    std::size_t spawned = 0;
    for (std::uint32_t sample = 0; sample < options.samples; ++sample) {
        const SampleResult result = runSample(options.chunks);
        samples.push_back(result.ms);
        spawned = result.spawned;
    }
    std::sort(samples.begin(), samples.end());
    const double median = samples[samples.size() / 2U];
    const double maximum = samples.back();
    std::printf("destruction bench: chunks=%u spawned=%zu median_ms=%.3f max_ms=%.3f "
                "budget_ms=%.3f\n",
                options.chunks, spawned, median, maximum, options.budgetMs);
    if (spawned != options.chunks) {
        std::fprintf(stderr, "destruction bench spawned the wrong chunk count\n");
        return 1;
    }
    if (median > options.budgetMs) {
        std::fprintf(stderr, "destruction median exceeds budget\n");
        return 1;
    }
    return 0;
}
