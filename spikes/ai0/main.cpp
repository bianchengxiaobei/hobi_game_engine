#include <behaviortree_cpp/bt_factory.h>

#include <recastnavigation/DetourCommon.h>
#include <recastnavigation/DetourNavMesh.h>
#include <recastnavigation/DetourNavMeshBuilder.h>
#include <recastnavigation/DetourNavMeshQuery.h>
#include <recastnavigation/Recast.h>

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <exception>
#include <iterator>
#include <string>
#include <vector>

#if defined(HBN_AI0_HAS_PARCEL)
bool runParcelSpike();
#endif

namespace {

bool fail(const char* step) {
    std::fprintf(stderr, "[ai0] FAILED: %s\n", step);
    return false;
}

bool runNavSpike() {
    std::printf("[ai0] Recast/Detour navmesh spike\n");

    std::vector<float> vertices = {
        -32.0f, 0.0f, -32.0f,
         32.0f, 0.0f, -32.0f,
         32.0f, 0.0f,  32.0f,
        -32.0f, 0.0f,  32.0f,
    };
    std::vector<int> triangles = {
        0, 2, 1,
        0, 3, 2,
    };

    const int cubeIndices[36] = {
        0, 1, 2, 0, 2, 3,
        4, 7, 6, 4, 6, 5,
        0, 4, 5, 0, 5, 1,
        1, 5, 6, 1, 6, 2,
        2, 6, 7, 2, 7, 3,
        3, 7, 4, 3, 4, 0,
    };
    int cubeCount = 0;
    for (int z = 0; z < 10; ++z) {
        for (int x = 0; x < 10; ++x) {
            const float centerX = -22.5f + static_cast<float>(x) * 5.0f;
            const float centerZ = -22.5f + static_cast<float>(z) * 5.0f;
            const int base = static_cast<int>(vertices.size() / 3);
            const float half = 1.0f;
            const float top = 2.0f;
            const float cubeVertices[24] = {
                centerX - half, 0.0f,   centerZ - half,
                centerX + half, 0.0f,   centerZ - half,
                centerX + half, 0.0f,   centerZ + half,
                centerX - half, 0.0f,   centerZ + half,
                centerX - half, top,   centerZ - half,
                centerX + half, top,   centerZ - half,
                centerX + half, top,   centerZ + half,
                centerX - half, top,   centerZ + half,
            };
            vertices.insert(vertices.end(), std::begin(cubeVertices), std::end(cubeVertices));
            for (const int index : cubeIndices) {
                triangles.push_back(base + index);
            }
            ++cubeCount;
        }
    }
    const int vertexCount = static_cast<int>(vertices.size() / 3);
    const int triangleCount = static_cast<int>(triangles.size() / 3);

    rcConfig config{};
    config.cs = 0.3f;
    config.ch = 0.2f;
    config.bmin[0] = -34.0f;
    config.bmin[1] = -2.0f;
    config.bmin[2] = -34.0f;
    config.bmax[0] = 34.0f;
    config.bmax[1] = 4.0f;
    config.bmax[2] = 34.0f;
    config.walkableSlopeAngle = 45.0f;
    config.walkableHeight = static_cast<int>(std::ceil(1.8f / config.ch));
    config.walkableClimb = static_cast<int>(std::floor(0.4f / config.ch));
    config.walkableRadius = static_cast<int>(std::ceil(0.4f / config.cs));
    config.maxEdgeLen = static_cast<int>(12.0f / config.cs);
    config.maxSimplificationError = 1.3f;
    config.minRegionArea = 8 * 8;
    config.mergeRegionArea = 20 * 20;
    config.maxVertsPerPoly = 6;
    config.detailSampleDist = config.cs * 6.0f;
    config.detailSampleMaxError = config.ch * 1.0f;
    rcCalcGridSize(config.bmin, config.bmax, config.cs, &config.width, &config.height);

    rcContext context;
    rcHeightfield* heightfield = rcAllocHeightfield();
    if (heightfield == nullptr ||
        !rcCreateHeightfield(&context, *heightfield, config.width, config.height, config.bmin,
                             config.bmax, config.cs, config.ch)) {
        return fail("create heightfield");
    }

    std::vector<unsigned char> triangleAreas(static_cast<std::size_t>(triangleCount), 0);
    rcMarkWalkableTriangles(&context, config.walkableSlopeAngle, vertices.data(), vertexCount,
                            triangles.data(), triangleCount, triangleAreas.data());
    if (!rcRasterizeTriangles(&context, vertices.data(), vertexCount, triangles.data(),
                              triangleAreas.data(), triangleCount, *heightfield,
                              config.walkableClimb)) {
        rcFreeHeightField(heightfield);
        return fail("rasterize triangles");
    }

    rcFilterLowHangingWalkableObstacles(&context, config.walkableClimb, *heightfield);
    rcFilterLedgeSpans(&context, config.walkableHeight, config.walkableClimb, *heightfield);
    rcFilterWalkableLowHeightSpans(&context, config.walkableHeight, *heightfield);

    rcCompactHeightfield* compact = rcAllocCompactHeightfield();
    if (compact == nullptr ||
        !rcBuildCompactHeightfield(&context, config.walkableHeight, config.walkableClimb,
                                   *heightfield, *compact)) {
        rcFreeHeightField(heightfield);
        return fail("build compact heightfield");
    }
    rcFreeHeightField(heightfield);

    if (!rcErodeWalkableArea(&context, config.walkableRadius, *compact)) {
        rcFreeCompactHeightfield(compact);
        return fail("erode walkable area");
    }
    if (!rcBuildDistanceField(&context, *compact)) {
        rcFreeCompactHeightfield(compact);
        return fail("build distance field");
    }
    if (!rcBuildRegions(&context, *compact, 0, config.minRegionArea, config.mergeRegionArea)) {
        rcFreeCompactHeightfield(compact);
        return fail("build regions");
    }

    rcContourSet* contours = rcAllocContourSet();
    if (contours == nullptr ||
        !rcBuildContours(&context, *compact, config.maxSimplificationError, config.maxEdgeLen,
                         *contours)) {
        rcFreeCompactHeightfield(compact);
        rcFreeContourSet(contours);
        return fail("build contours");
    }

    rcPolyMesh* polyMesh = rcAllocPolyMesh();
    if (polyMesh == nullptr ||
        !rcBuildPolyMesh(&context, *contours, config.maxVertsPerPoly, *polyMesh)) {
        rcFreeCompactHeightfield(compact);
        rcFreeContourSet(contours);
        rcFreePolyMesh(polyMesh);
        return fail("build poly mesh");
    }

    rcPolyMeshDetail* detailMesh = rcAllocPolyMeshDetail();
    if (detailMesh == nullptr ||
        !rcBuildPolyMeshDetail(&context, *polyMesh, *compact, config.detailSampleDist,
                               config.detailSampleMaxError, *detailMesh)) {
        rcFreeCompactHeightfield(compact);
        rcFreeContourSet(contours);
        rcFreePolyMesh(polyMesh);
        rcFreePolyMeshDetail(detailMesh);
        return fail("build poly mesh detail");
    }

    for (int index = 0; index < polyMesh->npolys; ++index) {
        if (polyMesh->areas[index] == RC_NULL_AREA) {
            continue;
        }
        polyMesh->flags[index] = 0x01;
    }

    dtNavMeshCreateParams params{};
    params.verts = polyMesh->verts;
    params.vertCount = polyMesh->nverts;
    params.polys = polyMesh->polys;
    params.polyAreas = polyMesh->areas;
    params.polyFlags = polyMesh->flags;
    params.polyCount = polyMesh->npolys;
    params.nvp = polyMesh->nvp;
    params.detailMeshes = detailMesh->meshes;
    params.detailVerts = detailMesh->verts;
    params.detailVertsCount = detailMesh->nverts;
    params.detailTris = detailMesh->tris;
    params.detailTriCount = detailMesh->ntris;
    params.walkableHeight = static_cast<float>(config.walkableHeight) * config.ch;
    params.walkableRadius = static_cast<float>(config.walkableRadius) * config.cs;
    params.walkableClimb = static_cast<float>(config.walkableClimb) * config.ch;
    params.tileX = 0;
    params.tileY = 0;
    params.tileLayer = 0;
    rcVcopy(params.bmin, config.bmin);
    rcVcopy(params.bmax, config.bmax);
    params.buildBvTree = true;

    unsigned char* navData = nullptr;
    int navDataSize = 0;
    if (!dtCreateNavMeshData(&params, &navData, &navDataSize)) {
        rcFreeCompactHeightfield(compact);
        rcFreeContourSet(contours);
        rcFreePolyMesh(polyMesh);
        rcFreePolyMeshDetail(detailMesh);
        return fail("create detour navmesh data");
    }

    const int polyCount = polyMesh->npolys;
    std::uint64_t navHash = 1469598103934665603ull;
    for (int index = 0; index < navDataSize; ++index) {
        navHash ^= navData[index];
        navHash *= 1099511628211ull;
    }
    rcFreeCompactHeightfield(compact);
    rcFreeContourSet(contours);
    rcFreePolyMesh(polyMesh);
    rcFreePolyMeshDetail(detailMesh);

    dtNavMesh* navMesh = dtAllocNavMesh();
    if (navMesh == nullptr || dtStatusFailed(navMesh->init(navData, navDataSize, DT_TILE_FREE_DATA))) {
        dtFree(navData);
        dtFreeNavMesh(navMesh);
        return fail("init detour navmesh");
    }

    dtNavMeshQuery* query = dtAllocNavMeshQuery();
    if (query == nullptr || dtStatusFailed(query->init(navMesh, 2048))) {
        dtFreeNavMesh(navMesh);
        dtFreeNavMeshQuery(query);
        return fail("init detour query");
    }

    dtQueryFilter filter;
    const float start[3] = {-30.0f, 0.1f, -30.0f};
    const float end[3] = {30.0f, 0.1f, 30.0f};
    const float halfExtents[3] = {2.0f, 2.0f, 2.0f};
    dtPolyRef startRef = 0;
    dtPolyRef endRef = 0;
    if (dtStatusFailed(query->findNearestPoly(start, halfExtents, &filter, &startRef, nullptr)) ||
        startRef == 0) {
        dtFreeNavMeshQuery(query);
        dtFreeNavMesh(navMesh);
        return fail("find start poly");
    }
    if (dtStatusFailed(query->findNearestPoly(end, halfExtents, &filter, &endRef, nullptr)) ||
        endRef == 0) {
        dtFreeNavMeshQuery(query);
        dtFreeNavMesh(navMesh);
        return fail("find end poly");
    }

    dtPolyRef path[256]{};
    int pathCount = 0;
    if (dtStatusFailed(query->findPath(startRef, endRef, start, end, &filter, path, &pathCount,
                                       256)) ||
        pathCount == 0) {
        dtFreeNavMeshQuery(query);
        dtFreeNavMesh(navMesh);
        return fail("find path");
    }

    float straight[3 * 256]{};
    unsigned char straightFlags[256]{};
    int straightCount = 0;
    query->findStraightPath(start, end, path, pathCount, straight, straightFlags, nullptr,
                            &straightCount, 256, 0);

    std::printf("[ai0] navmesh ok: cubes=%d polys=%d path=%d straight=%d hash=%016llx\n",
                cubeCount, polyCount, pathCount, straightCount,
                static_cast<unsigned long long>(navHash));

    dtFreeNavMeshQuery(query);
    dtFreeNavMesh(navMesh);
    return pathCount > 0 && straightCount > 0;
}

class SetFlag final : public BT::SyncActionNode {
  public:
    SetFlag(const std::string& name, const BT::NodeConfig& config)
        : BT::SyncActionNode(name, config) {}

    static BT::PortsList providedPorts() { return {BT::OutputPort<std::string>("out")}; }

    BT::NodeStatus tick() override {
        setOutput("out", std::string("ok"));
        return BT::NodeStatus::SUCCESS;
    }
};

class CheckFlag final : public BT::ConditionNode {
  public:
    CheckFlag(const std::string& name, const BT::NodeConfig& config)
        : BT::ConditionNode(name, config) {}

    static BT::PortsList providedPorts() { return {BT::InputPort<std::string>("in")}; }

    BT::NodeStatus tick() override {
        const auto value = getInput<std::string>("in");
        return value && *value == "ok" ? BT::NodeStatus::SUCCESS : BT::NodeStatus::FAILURE;
    }
};

bool runBehaviorTreeSpike() {
    std::printf("[ai0] BehaviorTree.CPP spike\n");

    const char* xml = R"(<root BTCPP_format="4">
  <BehaviorTree ID="Spike">
    <Sequence>
      <SetFlag out="{result}"/>
      <CheckFlag in="{result}"/>
    </Sequence>
  </BehaviorTree>
</root>)";

    try {
        BT::BehaviorTreeFactory factory;
        factory.registerNodeType<SetFlag>("SetFlag");
        factory.registerNodeType<CheckFlag>("CheckFlag");

        BT::Tree tree = factory.createTreeFromText(xml);
        const BT::NodeStatus status = tree.tickOnce();
        if (status != BT::NodeStatus::SUCCESS) {
            return fail("behavior tree tick");
        }
        const std::string value = tree.rootBlackboard()->get<std::string>("result");
        if (value != "ok") {
            return fail("behavior tree blackboard");
        }
        std::printf("[ai0] behavior tree ok: blackboard result=%s\n", value.c_str());
        return true;
    } catch (const std::exception& error) {
        std::fprintf(stderr, "[ai0] behavior tree exception: %s\n", error.what());
        return false;
    }
}

} // namespace

int main() {
    bool ok = true;
    ok = runNavSpike() && ok;
    ok = runBehaviorTreeSpike() && ok;
#if defined(HBN_AI0_HAS_PARCEL)
    ok = runParcelSpike() && ok;
#else
    std::printf("[ai0] parcel spike skipped (Parcel unavailable)\n");
#endif
    std::printf("[ai0] %s\n", ok ? "PASS" : "FAIL");
    return ok ? 0 : 1;
}


