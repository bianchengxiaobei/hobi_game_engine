#include <hbn/scene/scene_loader.hpp>
#include <hbn/scene/scene_writer.hpp>
#include <hbn/streaming/streaming_service.hpp>
#include <hbn/streaming/world_partition.hpp>
#include <hbn/world/world.hpp>

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace {

constexpr int kUnavailable = 77;
constexpr double kPi = 3.14159265358979323846;

struct Options {
    std::uint32_t cells = 4;
    std::uint32_t entities = 128;
    std::uint32_t frames = 240;
    std::uint32_t warmup = 30;
    double budgetMs = 8.0;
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
        if (std::strncmp(argv[index], "--cells=", 8) == 0) {
            if (!parseU32(argv[index] + 8, options.cells)) {
                return false;
            }
        } else if (std::strncmp(argv[index], "--entities=", 11) == 0) {
            if (!parseU32(argv[index] + 11, options.entities)) {
                return false;
            }
        } else if (std::strncmp(argv[index], "--frames=", 9) == 0) {
            if (!parseU32(argv[index] + 9, options.frames)) {
                return false;
            }
        } else if (std::strncmp(argv[index], "--warmup=", 9) == 0) {
            if (!parseU32(argv[index] + 9, options.warmup)) {
                return false;
            }
        } else if (std::strncmp(argv[index], "--budget-ms=", 12) == 0) {
            char* end = nullptr;
            const double parsed = std::strtod(argv[index] + 12, &end);
            if (end == argv[index] + 12 || *end != '\0' || !std::isfinite(parsed) ||
                parsed <= 0.0) {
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

class BenchCellSource final : public hbn::streaming::ICellSceneSource {
  public:
    explicit BenchCellSource(std::vector<std::byte> bytes) : bytes_(std::move(bytes)) {}

    bool request(const hbn::streaming::CellDesc&, std::string* error) override {
        if (error != nullptr) {
            error->clear();
        }
        return true;
    }

    hbn::streaming::CellSourceState poll(const hbn::streaming::CellDesc&,
                                         hbn::scene::SceneData& out, std::string* error) override {
        const auto start = std::chrono::steady_clock::now();
        const bool decoded = hbn::scene::SceneLoader::decode(bytes_, out, error);
        lastPollMs_ =
            std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start)
                .count();
        return decoded ? hbn::streaming::CellSourceState::Ready
                       : hbn::streaming::CellSourceState::Failed;
    }

    void release(const hbn::streaming::CellDesc&) noexcept override {}

    std::size_t loadedBytes(const hbn::streaming::CellDesc&) const noexcept override {
        return bytes_.size();
    }

    double lastPollMs() const noexcept { return lastPollMs_; }

  private:
    std::vector<std::byte> bytes_;
    double lastPollMs_ = 0.0;
};

double percentile(const std::vector<double>& sorted, const double fraction) {
    if (sorted.empty()) {
        return 0.0;
    }
    const double scaled = fraction * static_cast<double>(sorted.size() - 1);
    const auto index = static_cast<std::size_t>(std::max(0.0, scaled));
    return sorted[std::min(index, sorted.size() - 1)];
}

} // namespace

int main(int argc, char** argv) {
    Options options;
    if (!parseOptions(argc, argv, options)) {
        std::fprintf(stderr, "invalid arguments\n");
        return 2;
    }

    hbn::World templateWorld;
    for (std::uint32_t index = 0; index < options.entities; ++index) {
        templateWorld.commands().createWithId(
            hbn::PersistentId(static_cast<hbn::PersistentId::Value>(10 + index)));
    }
    templateWorld.endFrame();

    std::string error;
    hbn::scene::SceneData templateScene;
    if (!hbn::scene::SceneWriter::write(templateWorld, {}, templateScene, &error)) {
        std::fprintf(stderr, "streaming bench scene write unavailable: %s\n", error.c_str());
        return kUnavailable;
    }
    std::vector<std::byte> sceneBytes;
    if (!hbn::scene::SceneWriter::encode(templateScene, sceneBytes, &error)) {
        std::fprintf(stderr, "streaming bench scene encode unavailable: %s\n", error.c_str());
        return kUnavailable;
    }

    hbn::streaming::WorldPartition partition;
    hbn::streaming::WorldPartitionConfig partitionConfig;
    partitionConfig.cellSize = 100.0f;
    partitionConfig.cellCountX = options.cells;
    partitionConfig.cellCountZ = options.cells;
    if (!partition.configure(partitionConfig, &error)) {
        std::fprintf(stderr, "streaming bench partition failed: %s\n", error.c_str());
        return 1;
    }
    for (const hbn::streaming::CellDesc& cell : partition.cells()) {
        hbn::streaming::CellDesc desc = cell;
        desc.scene = "bench.cell";
        if (!partition.addCell(std::move(desc), &error)) {
            std::fprintf(stderr, "streaming bench cell setup failed: %s\n", error.c_str());
            return 1;
        }
    }

    hbn::streaming::StreamingServiceConfig config;
    config.plan.loadRadius = 250.0f;
    config.plan.unloadRadius = 350.0f;
    config.maxLoadsPerUpdate = 4;
    config.maxUnloadsPerUpdate = 4;
    config.maxUnloadEntitiesPerUpdate = 128;
    config.maxPollsPerUpdate = 8;
    config.maxCommitEntitiesPerUpdate = std::min<std::uint32_t>(128, options.entities);
    config.maxCommitMsPerUpdate = options.budgetMs * 0.5;
    config.maxActiveCells = 9;

    hbn::streaming::StreamingService service;
    if (!service.configure(partition, config, &error)) {
        std::fprintf(stderr, "streaming bench service failed: %s\n", error.c_str());
        return 1;
    }

    BenchCellSource source(sceneBytes);
    hbn::World world;
    hbn::scene::SceneLoader loader;

    std::vector<double> updateSamples;
    std::vector<double> commitSamples;
    std::vector<double> decodeSamples;
    std::vector<double> commitFlushSamples;
    std::vector<double> commitFrameSamples;
    updateSamples.reserve(options.frames);
    commitSamples.reserve(options.frames);
    decodeSamples.reserve(options.frames);
    commitFlushSamples.reserve(options.frames);
    commitFrameSamples.reserve(options.frames);

    for (std::uint32_t frame = 0; frame < options.frames; ++frame) {
        const double phase = 0.5 - 0.5 * std::cos(2.0 * kPi * static_cast<double>(frame) /
                                                  static_cast<double>(options.frames));
        const float axis = 50.0f + 300.0f * static_cast<float>(phase);
        const hbn::Vec3 camera{axis, 0.0f, axis};

        const auto updateStart = std::chrono::steady_clock::now();
        const bool updated = service.updateAsync(world, loader, camera, source, &error);
        const auto updateEnd = std::chrono::steady_clock::now();
        world.endFrame();
        const auto flushEnd = std::chrono::steady_clock::now();
        if (!updated) {
            std::fprintf(stderr, "streaming bench update failed: %s\n", error.c_str());
            return 1;
        }

        if (frame < options.warmup) {
            continue;
        }
        const double updateMs =
            std::chrono::duration<double, std::milli>(updateEnd - updateStart).count();
        const double flushMs =
            std::chrono::duration<double, std::milli>(flushEnd - updateEnd).count();
        updateSamples.push_back(updateMs);
        if (service.stats().lastCommittedEntities > 0) {
            commitSamples.push_back(service.stats().lastCommitMs);
            decodeSamples.push_back(source.lastPollMs());
            commitFlushSamples.push_back(flushMs);
            commitFrameSamples.push_back(updateMs + flushMs);
        }
    }

    std::sort(updateSamples.begin(), updateSamples.end());
    std::sort(commitSamples.begin(), commitSamples.end());
    std::sort(decodeSamples.begin(), decodeSamples.end());
    std::sort(commitFlushSamples.begin(), commitFlushSamples.end());
    std::sort(commitFrameSamples.begin(), commitFrameSamples.end());

    double updateP95 = percentile(updateSamples, 0.95);
    const double updateP50 = percentile(updateSamples, 0.50);
    const double updateMax = updateSamples.empty() ? 0.0 : updateSamples.back();
    const double flushP95 = percentile(commitFlushSamples, 0.95);
    const double commitP95 = percentile(commitSamples, 0.95);
    const double decodeP95 = percentile(decodeSamples, 0.95);
    const double instantiateP95 = std::max(0.0, commitP95 - decodeP95);
    const double frameP95 = percentile(commitFrameSamples, 0.95);
    const double commitTotalP95 = commitP95 + flushP95;
    if (commitSamples.empty()) {
        std::fprintf(stderr, "streaming bench exercised no cell commits\n");
        return 1;
    }
    const hbn::streaming::StreamingStats stats = service.stats();
    std::printf("streaming bench: cells=%u entities=%u frames=%u update_p50=%.3fms "
                "update_p95=%.3fms update_max=%.3fms flush_p95=%.3fms commit_p95=%.3fms "
                "decode_p95=%.3fms instantiate_p95=%.3fms frame_p95=%.3fms "
                "commit_total_p95=%.3fms requests=%llu unloads=%llu deferred=%llu active=%u\n",
                options.cells, options.entities, options.frames, updateP50, updateP95, updateMax,
                flushP95, commitP95, decodeP95, instantiateP95, frameP95, commitTotalP95,
                static_cast<unsigned long long>(stats.loadRequests),
                static_cast<unsigned long long>(stats.unloads),
                static_cast<unsigned long long>(stats.deferredCommits), stats.activeCells);

    if (frameP95 > options.budgetMs) {
        std::fprintf(stderr, "streaming commit frame p95 %.3fms exceeds budget %.3fms\n", frameP95,
                     options.budgetMs);
        return 1;
    }
    return 0;
}
