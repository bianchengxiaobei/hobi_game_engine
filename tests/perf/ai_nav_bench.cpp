#include <hbn/ai/ai.hpp>
#include <hbn/nav/nav.hpp>
#include <hbn/scene/components.hpp>
#include <hbn/world/components.hpp>
#include <hbn/world/world.hpp>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <psapi.h>
#endif

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <span>
#include <string>
#include <thread>
#include <vector>

namespace {

using Clock = std::chrono::steady_clock;

struct Options {
    std::string mode = "bt_nav";
    int agents = 200;
    int frames = 60;
    int warmup = 10;
    int queries = 1000;
    float halfSize = 500.0F;
    float cellSize = 0.3F;
    double budgetMs = 0.0;
    bool realtime = false;
};

bool withinBudget(const double value, const double budget) {
    return budget <= 0.0 || value <= budget;
}

double percentile(std::vector<double> samples, const double fraction) {
    if (samples.empty()) {
        return 0.0;
    }
    std::sort(samples.begin(), samples.end());
    const std::size_t index = static_cast<std::size_t>(
        std::min<double>(static_cast<double>(samples.size() - 1),
                         std::floor(fraction * static_cast<double>(samples.size()))));
    return samples[index];
}

double peakWorkingSetMB() {
#if defined(_WIN32)
    PROCESS_MEMORY_COUNTERS_EX counters{};
    if (GetProcessMemoryInfo(GetCurrentProcess(),
                             reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&counters),
                             sizeof(counters)) == 0) {
        return 0.0;
    }
    return static_cast<double>(counters.PeakWorkingSetSize) / (1024.0 * 1024.0);
#else
    return 0.0;
#endif
}

void waitForRealtimeFrame(const Clock::time_point start) {
    const Clock::time_point deadline = start + std::chrono::microseconds(16667);
    std::this_thread::sleep_until(deadline);
}

hbn::nav::NavMeshBuildResult buildFloor(const float halfSize, const float cellSize = 0.3F) {
    const std::vector<float> vertices = {
        -halfSize, 0.0f, -halfSize, halfSize,  0.0f, -halfSize,
        halfSize,  0.0f, halfSize,  -halfSize, 0.0f, halfSize,
    };
    const std::vector<std::int32_t> indices = {0, 2, 1, 0, 3, 2};
    hbn::nav::NavMeshBuildSettings settings;
    settings.cellSize = cellSize;
    hbn::nav::NavMeshBuildResult result;
    std::string error;
    if (!hbn::nav::buildNavMesh(vertices, indices, settings, result, &error)) {
        std::fprintf(stderr, "navmesh build failed: %s\n", error.c_str());
    }
    return result;
}

bool parseOptions(const int argc, char** argv, Options& options) {
    for (int index = 1; index < argc; ++index) {
        if (std::strncmp(argv[index], "--mode=", 7) == 0) {
            options.mode = argv[index] + 7;
        } else if (std::strncmp(argv[index], "--agents=", 9) == 0) {
            options.agents = std::atoi(argv[index] + 9);
        } else if (std::strncmp(argv[index], "--frames=", 9) == 0) {
            options.frames = std::atoi(argv[index] + 9);
        } else if (std::strncmp(argv[index], "--warmup=", 9) == 0) {
            options.warmup = std::atoi(argv[index] + 9);
        } else if (std::strncmp(argv[index], "--queries=", 10) == 0) {
            options.queries = std::atoi(argv[index] + 10);
        } else if (std::strncmp(argv[index], "--half-size=", 12) == 0) {
            options.halfSize = static_cast<float>(std::atof(argv[index] + 12));
        } else if (std::strncmp(argv[index], "--cell-size=", 12) == 0) {
            options.cellSize = static_cast<float>(std::atof(argv[index] + 12));
        } else if (std::strncmp(argv[index], "--budget-ms=", 12) == 0) {
            options.budgetMs = std::atof(argv[index] + 12);
        } else if (std::strcmp(argv[index], "--realtime") == 0) {
            options.realtime = true;
        } else if (std::strcmp(argv[index], "--headless") == 0) {
        } else {
            std::fprintf(stderr, "unknown argument: %s\n", argv[index]);
            return false;
        }
    }
    if (options.agents <= 0 || options.frames <= 0 || options.queries <= 0 || options.warmup < 0 ||
        options.budgetMs < 0.0) {
        std::fprintf(stderr, "agents/frames/queries must be positive; budget >= 0\n");
        return false;
    }
    return true;
}

int runPathQuery(const Options& options) {
    const hbn::nav::NavMeshBuildResult built = buildFloor(50.0f);
    if (built.bytes.empty()) {
        return 2;
    }
    hbn::nav::NavMeshService service;
    std::string error;
    if (!service.load(built.bytes, &error)) {
        std::fprintf(stderr, "navmesh load failed: %s\n", error.c_str());
        return 2;
    }

    std::vector<double> samples;
    samples.reserve(static_cast<std::size_t>(options.queries));
    for (int query = 0; query < options.queries; ++query) {
        const float offset = static_cast<float>(query % 17) * 0.1F;
        hbn::nav::NavPath path;
        const Clock::time_point start = Clock::now();
        const bool found = service.findPath({-40.0f + offset, 0.1f, -40.0f},
                                            {40.0f, 0.1f, 40.0f - offset}, {}, path, &error);
        const Clock::time_point finish = Clock::now();
        if (!found || !path.complete) {
            std::fprintf(stderr, "path query failed: %s\n", error.c_str());
            return 2;
        }
        samples.push_back(std::chrono::duration<double, std::milli>(finish - start).count());
    }
    const double p95 = percentile(samples, 0.95);
    std::printf("{\"mode\":\"path\",\"queries\":%d,\"p95_ms\":%.4f,\"budget_ms\":%.4f,"
                "\"peak_ws_mb\":%.2f}\n",
                options.queries, p95, options.budgetMs, peakWorkingSetMB());
    return withinBudget(p95, options.budgetMs) ? 0 : 1;
}

int runBehaviorTreeNav(const Options& options) {
    const hbn::nav::NavMeshBuildResult built = buildFloor(50.0f);
    if (built.bytes.empty()) {
        return 2;
    }
    hbn::nav::NavMeshService navMesh;
    std::string error;
    if (!navMesh.load(built.bytes, &error)) {
        std::fprintf(stderr, "navmesh load failed: %s\n", error.c_str());
        return 2;
    }

    hbn::World world;
    std::vector<hbn::PersistentId> agents;
    agents.reserve(static_cast<std::size_t>(options.agents));
    for (int index = 0; index < options.agents; ++index) {
        const hbn::PersistentId id = world.commands().create();
        agents.push_back(id);
    }
    world.endFrame(0.0F);
    for (std::size_t index = 0; index < agents.size(); ++index) {
        const entt::entity entity = world.lookup(agents[index]);
        hbn::LocalTransform transform;
        const int column = static_cast<int>(index) % 16;
        const int row = static_cast<int>(index) / 16;
        transform.position = {-15.0F + static_cast<float>(column) * 1.5F, 0.1F,
                              -15.0F + static_cast<float>(row) * 1.5F};
        world.registry().emplace<hbn::LocalTransform>(entity, transform);
        hbn::NavAgent agent;
        agent.speed = 3.5F;
        agent.stoppingDistance = 0.2F;
        world.registry().emplace<hbn::NavAgent>(entity, agent);
        world.registry().emplace<hbn::CharacterController>(entity, hbn::CharacterController{});
        hbn::BehaviorTreeAgent tree;
        tree.tickInterval = 0.1F;
        tree.enabled = true;
        world.registry().emplace<hbn::BehaviorTreeAgent>(entity, tree);
    }

    hbn::ai::BehaviorTreeService behaviorTrees;
    if (!behaviorTrees.initialize(world, nullptr, &error)) {
        std::fprintf(stderr, "behavior tree initialize failed: %s\n", error.c_str());
        return 2;
    }
    const std::string treeText = R"(<root BTCPP_format="4">
  <BehaviorTree ID="Bench"><NavMoveTo target="target" speed="3.5"/></BehaviorTree>
</root>)";
    for (const hbn::PersistentId id : agents) {
        if (!behaviorTrees.loadTreeFromText(id, treeText, &error)) {
            std::fprintf(stderr, "behavior tree load failed: %s\n", error.c_str());
            return 2;
        }
        hbn::BlackboardValue target;
        target.name = "target";
        target.type = hbn::BlackboardValueType::Vec3;
        target.vec3Value = {40.0F, 0.1F, 40.0F};
        if (!behaviorTrees.setBlackboard(id, "target", target)) {
            std::fprintf(stderr, "behavior tree blackboard set failed\n");
            return 2;
        }
    }

    hbn::nav::NavAgentSystem navAgents(navMesh);
    std::vector<double> samples;
    samples.reserve(static_cast<std::size_t>(options.frames));
    const int totalFrames = options.warmup + options.frames;
    for (int frame = 0; frame < totalFrames; ++frame) {
        const Clock::time_point start = Clock::now();
        behaviorTrees.update(world, 1.0F / 60.0F);
        for (const hbn::ai::NavRequest& request : behaviorTrees.navRequests()) {
            if (request.stop) {
                navAgents.clearDestination(request.entity);
            } else {
                navAgents.setDestination(request.entity, request.destination);
            }
        }
        behaviorTrees.clearOutputs();
        navAgents.update(world, 1.0F / 60.0F);
        const Clock::time_point finish = Clock::now();
        if (frame >= options.warmup) {
            samples.push_back(std::chrono::duration<double, std::milli>(finish - start).count());
        }
    }
    const double p95 = percentile(samples, 0.95);
    std::printf("{\"mode\":\"bt_nav\",\"agents\":%d,\"frames\":%d,\"p95_ms\":%.4f,"
                "\"budget_ms\":%.4f}\n",
                options.agents, options.frames, p95, options.budgetMs);
    return withinBudget(p95, options.budgetMs) ? 0 : 1;
}

int runNavAgents(const Options& options) {
    const hbn::nav::NavMeshBuildResult built = buildFloor(50.0f);
    if (built.bytes.empty()) {
        return 2;
    }
    hbn::nav::NavMeshService navMesh;
    std::string error;
    if (!navMesh.load(built.bytes, &error)) {
        std::fprintf(stderr, "navmesh load failed: %s\n", error.c_str());
        return 2;
    }
    hbn::World world;
    std::vector<hbn::PersistentId> agents;
    agents.reserve(static_cast<std::size_t>(options.agents));
    for (int index = 0; index < options.agents; ++index) {
        agents.push_back(world.commands().create());
    }
    world.endFrame(0.0F);
    for (std::size_t index = 0; index < agents.size(); ++index) {
        const entt::entity entity = world.lookup(agents[index]);
        hbn::LocalTransform transform;
        const int column = static_cast<int>(index) % 32;
        const int row = static_cast<int>(index) / 32;
        transform.position = {-20.0F + static_cast<float>(column) * 1.2F, 0.1F,
                              -20.0F + static_cast<float>(row) * 1.2F};
        world.registry().emplace<hbn::LocalTransform>(entity, transform);
        hbn::NavAgent agent;
        agent.speed = 3.5F;
        agent.stoppingDistance = 0.2F;
        world.registry().emplace<hbn::NavAgent>(entity, agent);
        world.registry().emplace<hbn::CharacterController>(entity, hbn::CharacterController{});
    }
    hbn::nav::NavAgentSystem navAgents(navMesh);
    for (const hbn::PersistentId id : agents) {
        navAgents.setDestination(id, {30.0F, 0.1F, 30.0F});
    }
    std::vector<double> samples;
    samples.reserve(static_cast<std::size_t>(options.frames));
    const int totalFrames = options.warmup + options.frames;
    for (int frame = 0; frame < totalFrames; ++frame) {
        const Clock::time_point start = Clock::now();
        navAgents.update(world, 1.0F / 60.0F);
        const Clock::time_point finish = Clock::now();
        if (frame >= options.warmup) {
            samples.push_back(std::chrono::duration<double, std::milli>(finish - start).count());
        }
    }
    hbn::nav::NavAgentRuntimeState firstState;
    (void)navAgents.state(agents.front(), firstState);
    const double p95 = percentile(samples, 0.95);
    std::printf("{\"mode\":\"nav\",\"agents\":%d,\"frames\":%d,\"p95_ms\":%.4f,"
                "\"budget_ms\":%.4f,\"first_status\":%d,\"first_path_points\":%zu}\n",
                options.agents, options.frames, p95, options.budgetMs,
                static_cast<int>(firstState.status), firstState.path.points.size());
    return withinBudget(p95, options.budgetMs) ? 0 : 1;
}

int runBuild(const Options& options) {
    const Clock::time_point start = Clock::now();
    const hbn::nav::NavMeshBuildResult built = buildFloor(options.halfSize, options.cellSize);
    const Clock::time_point finish = Clock::now();
    if (built.bytes.empty()) {
        return 2;
    }
    const double elapsedMs = std::chrono::duration<double, std::milli>(finish - start).count();
    std::printf("{\"mode\":\"build\",\"half_size_m\":%.1f,\"cell_size_m\":%.3f,"
                "\"polygons\":%u,\"bytes\":%zu,\"elapsed_ms\":%.2f,\"budget_ms\":%.2f,"
                "\"peak_ws_mb\":%.2f}\n",
                static_cast<double>(options.halfSize), static_cast<double>(options.cellSize),
                built.polygonCount, built.bytes.size(), elapsedMs, options.budgetMs,
                peakWorkingSetMB());
    return withinBudget(elapsedMs, options.budgetMs) ? 0 : 1;
}
} // namespace

int main(const int argc, char** argv) {
    Options options;
    if (!parseOptions(argc, argv, options)) {
        return 2;
    }
    if (options.mode == "path") {
        return runPathQuery(options);
    }
    if (options.mode == "build") {
        return runBuild(options);
    }
    if (options.mode == "bt_nav") {
        return runBehaviorTreeNav(options);
    }
    if (options.mode == "nav") {
        return runNavAgents(options);
    }
    std::fprintf(stderr, "unknown mode: %s (use path, bt_nav, nav, or build)\n",
                 options.mode.c_str());
    return 2;
}
