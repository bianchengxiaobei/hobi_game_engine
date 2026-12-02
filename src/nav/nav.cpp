#include <hbn/nav/nav.hpp>

#include <hbn/scene/components.hpp>
#include <hbn/world/world.hpp>

#include <recastnavigation/DetourNavMesh.h>
#include <recastnavigation/DetourNavMeshBuilder.h>
#include <recastnavigation/DetourNavMeshQuery.h>
#include <recastnavigation/Recast.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstring>
#include <limits>
#include <memory>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace hbn::nav {
namespace {

constexpr std::array<std::byte, 8> kNavMeshMagic = {
    std::byte{0x48}, std::byte{0x42}, std::byte{0x4e}, std::byte{0x4e},
    std::byte{0x41}, std::byte{0x56}, std::byte{0x31}, std::byte{0x00},
};
constexpr std::uint32_t kNavMeshVersion = 1;
constexpr std::uint32_t kMaxTiles = 4096;
constexpr std::uint32_t kMaxTileBytes = 64U * 1024U * 1024U;

bool fail(std::string* error, std::string message) {
    if (error != nullptr) {
        *error = std::move(message);
    }
    return false;
}

void appendU32(std::vector<std::byte>& out, const std::uint32_t value) {
    for (int shift = 0; shift < 32; shift += 8) {
        out.push_back(static_cast<std::byte>((value >> shift) & 0xffu));
    }
}

void appendI32(std::vector<std::byte>& out, const std::int32_t value) {
    appendU32(out, static_cast<std::uint32_t>(value));
}

void appendF32(std::vector<std::byte>& out, const float value) {
    std::uint32_t bits = 0;
    std::memcpy(&bits, &value, sizeof(bits));
    appendU32(out, bits);
}

void appendU64(std::vector<std::byte>& out, const std::uint64_t value) {
    for (int shift = 0; shift < 64; shift += 8) {
        out.push_back(static_cast<std::byte>((value >> shift) & 0xffu));
    }
}

struct Reader {
    std::span<const std::byte> data;
    std::size_t offset = 0;

    bool readU32(std::uint32_t& value) {
        if (offset + 4 > data.size()) {
            return false;
        }
        value = 0;
        for (int shift = 0; shift < 32; shift += 8) {
            value |= static_cast<std::uint32_t>(std::to_integer<std::uint8_t>(data[offset++]))
                     << shift;
        }
        return true;
    }

    bool readI32(std::int32_t& value) {
        std::uint32_t raw = 0;
        if (!readU32(raw)) {
            return false;
        }
        value = static_cast<std::int32_t>(raw);
        return true;
    }

    bool readF32(float& value) {
        std::uint32_t bits = 0;
        if (!readU32(bits)) {
            return false;
        }
        std::memcpy(&value, &bits, sizeof(value));
        return true;
    }

    bool readU64(std::uint64_t& value) {
        if (offset + 8 > data.size()) {
            return false;
        }
        value = 0;
        for (int shift = 0; shift < 64; shift += 8) {
            value |= static_cast<std::uint64_t>(std::to_integer<std::uint8_t>(data[offset++]))
                     << shift;
        }
        return true;
    }

    bool readBytes(const std::size_t size, std::span<const std::byte>& out) {
        if (offset + size > data.size()) {
            return false;
        }
        out = data.subspan(offset, size);
        offset += size;
        return true;
    }

    bool atEnd() const noexcept { return offset == data.size(); }
};

std::uint64_t hashBytes(std::uint64_t hash, const void* bytes, const std::size_t size) {
    const auto* data = static_cast<const std::byte*>(bytes);
    for (std::size_t index = 0; index < size; ++index) {
        hash ^= std::to_integer<std::uint8_t>(data[index]);
        hash *= 1099511628211ull;
    }
    return hash;
}

struct DtFreeDeleter {
    void operator()(unsigned char* ptr) const noexcept {
        if (ptr != nullptr) {
            dtFree(ptr);
        }
    }
};

struct RcHeightfieldDeleter {
    void operator()(rcHeightfield* ptr) const noexcept { rcFreeHeightField(ptr); }
};

struct RcCompactDeleter {
    void operator()(rcCompactHeightfield* ptr) const noexcept { rcFreeCompactHeightfield(ptr); }
};

struct RcContourDeleter {
    void operator()(rcContourSet* ptr) const noexcept { rcFreeContourSet(ptr); }
};

struct RcPolyMeshDeleter {
    void operator()(rcPolyMesh* ptr) const noexcept { rcFreePolyMesh(ptr); }
};

struct RcPolyDetailDeleter {
    void operator()(rcPolyMeshDetail* ptr) const noexcept { rcFreePolyMeshDetail(ptr); }
};

bool validSettings(const NavMeshBuildSettings& settings) {
    return std::isfinite(settings.agentRadius) && settings.agentRadius > 0.0f &&
           std::isfinite(settings.agentHeight) && settings.agentHeight > 0.0f &&
           std::isfinite(settings.maxClimb) && settings.maxClimb >= 0.0f &&
           std::isfinite(settings.maxSlopeDegrees) && settings.maxSlopeDegrees >= 0.0f &&
           settings.maxSlopeDegrees <= 89.0f && std::isfinite(settings.cellSize) &&
           settings.cellSize > 0.0f && std::isfinite(settings.cellHeight) &&
           settings.cellHeight > 0.0f && std::isfinite(settings.maxEdgeLength) &&
           settings.maxEdgeLength > 0.0f && std::isfinite(settings.maxSimplificationError) &&
           settings.maxSimplificationError >= 0.0f && settings.minRegionArea >= 0 &&
           settings.mergeRegionArea >= 0;
}

float distanceXZ(const Vec3& first, const Vec3& second) {
    const float dx = first.x - second.x;
    const float dz = first.z - second.z;
    return std::sqrt(dx * dx + dz * dz);
}

dtQueryFilter makeFilter(const NavQueryFilter& filter) {
    dtQueryFilter result;
    result.setIncludeFlags(static_cast<unsigned short>(filter.areaMask));
    result.setExcludeFlags(static_cast<unsigned short>(filter.excludeFlags));
    for (int area = 0; area < 8; ++area) {
        result.setAreaCost(area, filter.areaCosts[area]);
    }
    return result;
}

} // namespace

bool buildNavMesh(const std::span<const float> vertices,
                  const std::span<const std::int32_t> indices, const NavMeshBuildSettings& settings,
                  NavMeshBuildResult& out, std::string* error) {
    out = {};
    if (vertices.empty() || vertices.size() % 3 != 0 || indices.empty() ||
        indices.size() % 3 != 0) {
        return fail(error, "navmesh input must contain triangle vertices and indices");
    }
    if (!validSettings(settings)) {
        return fail(error, "navmesh build settings are invalid");
    }

    const int vertexCount = static_cast<int>(vertices.size() / 3);
    const int triangleCount = static_cast<int>(indices.size() / 3);
    for (const std::int32_t index : indices) {
        if (index < 0 || index >= vertexCount) {
            return fail(error, "navmesh triangle index is out of range");
        }
    }

    float minX = std::numeric_limits<float>::max();
    float minY = std::numeric_limits<float>::max();
    float minZ = std::numeric_limits<float>::max();
    float maxX = std::numeric_limits<float>::lowest();
    float maxY = std::numeric_limits<float>::lowest();
    float maxZ = std::numeric_limits<float>::lowest();
    for (std::size_t index = 0; index + 2 < vertices.size(); index += 3) {
        const float x = vertices[index];
        const float y = vertices[index + 1];
        const float z = vertices[index + 2];
        if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(z)) {
            return fail(error, "navmesh vertex is not finite");
        }
        minX = std::min(minX, x);
        minY = std::min(minY, y);
        minZ = std::min(minZ, z);
        maxX = std::max(maxX, x);
        maxY = std::max(maxY, y);
        maxZ = std::max(maxZ, z);
    }

    const float horizontalPadding = std::max(settings.agentRadius * 2.0f, settings.cellSize * 4.0f);
    rcConfig config{};
    config.cs = settings.cellSize;
    config.ch = settings.cellHeight;
    config.bmin[0] = minX - horizontalPadding;
    config.bmin[1] = minY - 2.0f;
    config.bmin[2] = minZ - horizontalPadding;
    config.bmax[0] = maxX + horizontalPadding;
    config.bmax[1] = maxY + 4.0f;
    config.bmax[2] = maxZ + horizontalPadding;
    config.walkableSlopeAngle = settings.maxSlopeDegrees;
    config.walkableHeight =
        std::max(1, static_cast<int>(std::ceil(settings.agentHeight / settings.cellHeight)));
    config.walkableClimb =
        std::max(0, static_cast<int>(std::floor(settings.maxClimb / settings.cellHeight)));
    config.walkableRadius =
        std::max(0, static_cast<int>(std::ceil(settings.agentRadius / settings.cellSize)));
    config.maxEdgeLen =
        std::max(1, static_cast<int>(std::ceil(settings.maxEdgeLength / settings.cellSize)));
    config.maxSimplificationError = settings.maxSimplificationError;
    config.minRegionArea = settings.minRegionArea;
    config.mergeRegionArea = settings.mergeRegionArea;
    config.maxVertsPerPoly = 6;
    config.detailSampleDist = settings.cellSize * 6.0f;
    config.detailSampleMaxError = settings.cellHeight;
    rcCalcGridSize(config.bmin, config.bmax, config.cs, &config.width, &config.height);

    rcContext context(false);
    auto heightfield = std::unique_ptr<rcHeightfield, RcHeightfieldDeleter>(rcAllocHeightfield());
    if (!heightfield || !rcCreateHeightfield(&context, *heightfield, config.width, config.height,
                                             config.bmin, config.bmax, config.cs, config.ch)) {
        return fail(error, "failed to create Recast heightfield");
    }

    std::vector<unsigned char> triangleAreas(static_cast<std::size_t>(triangleCount), 0);
    rcMarkWalkableTriangles(&context, config.walkableSlopeAngle, vertices.data(), vertexCount,
                            indices.data(), triangleCount, triangleAreas.data());
    if (!rcRasterizeTriangles(&context, vertices.data(), vertexCount, indices.data(),
                              triangleAreas.data(), triangleCount, *heightfield,
                              config.walkableClimb)) {
        return fail(error, "failed to rasterize navmesh triangles");
    }
    rcFilterLowHangingWalkableObstacles(&context, config.walkableClimb, *heightfield);
    rcFilterLedgeSpans(&context, config.walkableHeight, config.walkableClimb, *heightfield);
    rcFilterWalkableLowHeightSpans(&context, config.walkableHeight, *heightfield);

    auto compact =
        std::unique_ptr<rcCompactHeightfield, RcCompactDeleter>(rcAllocCompactHeightfield());
    if (!compact || !rcBuildCompactHeightfield(&context, config.walkableHeight,
                                               config.walkableClimb, *heightfield, *compact)) {
        return fail(error, "failed to build navmesh compact heightfield");
    }
    heightfield.reset();
    if (!rcErodeWalkableArea(&context, config.walkableRadius, *compact) ||
        !rcBuildDistanceField(&context, *compact) ||
        !rcBuildRegions(&context, *compact, 0, config.minRegionArea, config.mergeRegionArea)) {
        return fail(error, "failed to build navmesh regions");
    }

    auto contours = std::unique_ptr<rcContourSet, RcContourDeleter>(rcAllocContourSet());
    if (!contours || !rcBuildContours(&context, *compact, config.maxSimplificationError,
                                      config.maxEdgeLen, *contours)) {
        return fail(error, "failed to build navmesh contours");
    }
    auto polyMesh = std::unique_ptr<rcPolyMesh, RcPolyMeshDeleter>(rcAllocPolyMesh());
    if (!polyMesh || !rcBuildPolyMesh(&context, *contours, config.maxVertsPerPoly, *polyMesh)) {
        return fail(error, "failed to build navmesh polygons");
    }
    auto detailMesh =
        std::unique_ptr<rcPolyMeshDetail, RcPolyDetailDeleter>(rcAllocPolyMeshDetail());
    if (!detailMesh ||
        !rcBuildPolyMeshDetail(&context, *polyMesh, *compact, config.detailSampleDist,
                               config.detailSampleMaxError, *detailMesh)) {
        return fail(error, "failed to build navmesh detail mesh");
    }

    std::uint32_t walkablePolygons = 0;
    for (int index = 0; index < polyMesh->npolys; ++index) {
        if (polyMesh->areas[index] == RC_NULL_AREA) {
            continue;
        }
        polyMesh->flags[index] = 0x01;
        ++walkablePolygons;
    }
    if (walkablePolygons == 0) {
        return fail(error, "navmesh has no walkable polygons");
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
    params.cs = config.cs;
    params.ch = config.ch;
    params.tileX = 0;
    params.tileY = 0;
    params.tileLayer = 0;
    std::memcpy(params.bmin, config.bmin, sizeof(params.bmin));
    std::memcpy(params.bmax, config.bmax, sizeof(params.bmax));
    params.buildBvTree = true;

    unsigned char* rawTile = nullptr;
    int rawTileSize = 0;
    if (!dtCreateNavMeshData(&params, &rawTile, &rawTileSize) || rawTile == nullptr ||
        rawTileSize <= 0) {
        return fail(error, "failed to create Detour navmesh tile");
    }
    std::unique_ptr<unsigned char, DtFreeDeleter> tile(rawTile);

    std::uint64_t sourceHash = 1469598103934665603ull;
    sourceHash = hashBytes(sourceHash, vertices.data(), vertices.size() * sizeof(float));
    sourceHash = hashBytes(sourceHash, indices.data(), indices.size() * sizeof(std::int32_t));

    std::vector<std::byte> bytes;
    bytes.reserve(64 + static_cast<std::size_t>(rawTileSize));
    bytes.insert(bytes.end(), kNavMeshMagic.begin(), kNavMeshMagic.end());
    appendU32(bytes, kNavMeshVersion);
    appendF32(bytes, settings.agentRadius);
    appendF32(bytes, settings.agentHeight);
    appendF32(bytes, settings.maxClimb);
    appendF32(bytes, settings.maxSlopeDegrees);
    appendF32(bytes, settings.cellSize);
    appendF32(bytes, settings.cellHeight);
    appendU64(bytes, sourceHash);
    appendU32(bytes, 1);
    appendI32(bytes, 0);
    appendI32(bytes, 0);
    appendU32(bytes, 0);
    appendU32(bytes, static_cast<std::uint32_t>(rawTileSize));
    bytes.insert(bytes.end(), reinterpret_cast<const std::byte*>(rawTile),
                 reinterpret_cast<const std::byte*>(rawTile) + rawTileSize);
    appendU32(bytes, walkablePolygons);
    appendU32(bytes, 0);

    out.bytes = std::move(bytes);
    out.polygonCount = walkablePolygons;
    out.sourceHash = sourceHash;
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

struct NavMeshService::Impl {
    dtNavMesh* navMesh = nullptr;
    dtNavMeshQuery* query = nullptr;
    NavMeshStats stats;
    bool ready = false;

    ~Impl() { unload(); }

    void unload() {
        dtFreeNavMeshQuery(query);
        query = nullptr;
        dtFreeNavMesh(navMesh);
        navMesh = nullptr;
        stats = {};
        ready = false;
    }

    void recordQuery(const std::chrono::steady_clock::time_point started) {
        const double elapsed =
            std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started)
                .count();
        stats.lastQueryMs = elapsed;
        stats.maxQueryMs = std::max(stats.maxQueryMs, elapsed);
    }
};

NavMeshService::NavMeshService() : impl_(std::make_unique<Impl>()) {}

NavMeshService::~NavMeshService() = default;

bool NavMeshService::load(const std::span<const std::byte> bytes, std::string* error) {
    impl_->unload();
    Reader reader{bytes};
    std::span<const std::byte> magic;
    if (!reader.readBytes(kNavMeshMagic.size(), magic) ||
        !std::equal(kNavMeshMagic.begin(), kNavMeshMagic.end(), magic.begin())) {
        return fail(error, "navmesh asset has an invalid magic");
    }
    std::uint32_t version = 0;
    if (!reader.readU32(version) || version != kNavMeshVersion) {
        return fail(error, "navmesh asset version is unsupported");
    }
    std::array<float, 6> settings{};
    for (float& value : settings) {
        if (!reader.readF32(value)) {
            return fail(error, "navmesh asset settings are truncated");
        }
    }
    std::uint64_t sourceHash = 0;
    if (!reader.readU64(sourceHash)) {
        (void)sourceHash;
        return fail(error, "navmesh asset hash is truncated");
    }
    std::uint32_t tileCount = 0;
    if (!reader.readU32(tileCount) || tileCount != 1 || tileCount > kMaxTiles) {
        return fail(error, "navmesh asset must contain exactly one tile");
    }
    std::int32_t tileX = 0;
    std::int32_t tileY = 0;
    std::uint32_t tileLayer = 0;
    std::uint32_t tileSize = 0;
    std::span<const std::byte> tileBytes;
    if (!reader.readI32(tileX) || !reader.readI32(tileY) || !reader.readU32(tileLayer) ||
        !reader.readU32(tileSize) || tileSize == 0 || tileSize > kMaxTileBytes ||
        !reader.readBytes(tileSize, tileBytes)) {
        return fail(error, "navmesh tile is malformed");
    }
    std::uint32_t polygonCount = 0;
    std::uint32_t offMeshCount = 0;
    if (!reader.readU32(polygonCount) || !reader.readU32(offMeshCount) || offMeshCount != 0 ||
        !reader.atEnd()) {
        return fail(error, "navmesh asset is malformed");
    }

    auto* tileMemory = static_cast<unsigned char*>(dtAlloc(tileSize, DT_ALLOC_PERM));
    if (tileMemory == nullptr) {
        return fail(error, "failed to allocate navmesh tile");
    }
    std::memcpy(tileMemory, tileBytes.data(), tileSize);
    auto* navMesh = dtAllocNavMesh();
    if (navMesh == nullptr ||
        dtStatusFailed(navMesh->init(tileMemory, static_cast<int>(tileSize), DT_TILE_FREE_DATA))) {
        dtFree(tileMemory);
        dtFreeNavMesh(navMesh);
        return fail(error, "failed to initialize Detour navmesh");
    }
    auto* query = dtAllocNavMeshQuery();
    if (query == nullptr || dtStatusFailed(query->init(navMesh, 2048))) {
        dtFreeNavMeshQuery(query);
        dtFreeNavMesh(navMesh);
        return fail(error, "failed to initialize Detour query");
    }

    impl_->navMesh = navMesh;
    impl_->query = query;
    impl_->stats.tiles = 1;
    impl_->stats.bytes = bytes.size();
    impl_->stats.polygons = polygonCount;
    impl_->ready = true;
    (void)tileX;
    (void)tileY;
    (void)tileLayer;
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

void NavMeshService::unload() { impl_->unload(); }

bool NavMeshService::ready() const noexcept { return impl_->ready; }

bool NavMeshService::samplePosition(const Vec3 position, const float maxDistance, Vec3& out) const {
    return projectToNavMesh(position, maxDistance, out);
}

bool NavMeshService::projectToNavMesh(const Vec3 position, const float maxDistance,
                                      Vec3& out) const {
    if (!impl_->ready || maxDistance <= 0.0f) {
        return false;
    }
    const float center[3] = {position.x, position.y, position.z};
    const float extents[3] = {maxDistance, maxDistance, maxDistance};
    dtQueryFilter filter;
    dtPolyRef reference = 0;
    float nearest[3] = {0.0f, 0.0f, 0.0f};
    const auto started = std::chrono::steady_clock::now();
    if (dtStatusFailed(
            impl_->query->findNearestPoly(center, extents, &filter, &reference, nearest)) ||
        reference == 0) {
        impl_->recordQuery(started);
        return false;
    }
    float closest[3] = {0.0f, 0.0f, 0.0f};
    if (dtStatusFailed(impl_->query->closestPointOnPoly(reference, center, closest, nullptr))) {
        impl_->recordQuery(started);
        return false;
    }
    impl_->recordQuery(started);
    out = {closest[0], closest[1], closest[2]};
    return true;
}

bool NavMeshService::raycast(const Vec3 from, const Vec3 to, Vec3& hit) const {
    if (!impl_->ready) {
        return false;
    }
    const float start[3] = {from.x, from.y, from.z};
    const float end[3] = {to.x, to.y, to.z};
    const float extents[3] = {1.0f, 1.0f, 1.0f};
    dtQueryFilter filter;
    dtPolyRef startReference = 0;
    const auto started = std::chrono::steady_clock::now();
    if (dtStatusFailed(
            impl_->query->findNearestPoly(start, extents, &filter, &startReference, nullptr)) ||
        startReference == 0) {
        impl_->recordQuery(started);
        return false;
    }
    float t = std::numeric_limits<float>::max();
    float normal[3] = {0.0f, 0.0f, 0.0f};
    dtPolyRef path[32]{};
    int pathCount = 0;
    if (dtStatusFailed(impl_->query->raycast(startReference, start, end, &filter, &t, normal, path,
                                             &pathCount, 32)) ||
        t > 1.0f) {
        impl_->recordQuery(started);
        return false;
    }
    impl_->recordQuery(started);
    hit = {start[0] + (end[0] - start[0]) * t, start[1] + (end[1] - start[1]) * t,
           start[2] + (end[2] - start[2]) * t};
    return true;
}

bool NavMeshService::findPath(const Vec3 from, const Vec3 to, const NavQueryFilter& filter,
                              NavPath& out, std::string* error) const {
    out = {};
    if (!impl_->ready) {
        return fail(error, "navmesh is not loaded");
    }
    const float start[3] = {from.x, from.y, from.z};
    const float end[3] = {to.x, to.y, to.z};
    const float extents[3] = {2.0f, 2.0f, 2.0f};
    dtQueryFilter queryFilter = makeFilter(filter);
    dtPolyRef startReference = 0;
    dtPolyRef endReference = 0;
    const auto started = std::chrono::steady_clock::now();
    if (dtStatusFailed(impl_->query->findNearestPoly(start, extents, &queryFilter, &startReference,
                                                     nullptr)) ||
        startReference == 0 ||
        dtStatusFailed(
            impl_->query->findNearestPoly(end, extents, &queryFilter, &endReference, nullptr)) ||
        endReference == 0) {
        impl_->recordQuery(started);
        return fail(error, "navmesh path endpoint is outside the navmesh");
    }

    dtPolyRef path[256]{};
    int pathCount = 0;
    if (dtStatusFailed(impl_->query->findPath(startReference, endReference, start, end,
                                              &queryFilter, path, &pathCount, 256)) ||
        pathCount == 0) {
        impl_->recordQuery(started);
        return fail(error, "navmesh path query failed");
    }

    if (pathCount == 1) {
        out.points = {from, to};
        out.complete = path[0] == endReference;
        impl_->recordQuery(started);
        if (error != nullptr) {
            error->clear();
        }
        return true;
    }

    float straight[3 * 256]{};
    unsigned char flags[256]{};
    int straightCount = 0;
    if (dtStatusFailed(impl_->query->findStraightPath(start, end, path, pathCount, straight, flags,
                                                      nullptr, &straightCount, 256, 0)) ||
        straightCount == 0) {
        impl_->recordQuery(started);
        return fail(error, "navmesh straight path query failed");
    }
    impl_->recordQuery(started);

    out.points.reserve(static_cast<std::size_t>(straightCount));
    for (int index = 0; index < straightCount; ++index) {
        out.points.push_back(
            {straight[index * 3], straight[index * 3 + 1], straight[index * 3 + 2]});
    }
    out.complete = path[pathCount - 1] == endReference;
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool NavMeshService::debugLines(std::vector<Vec3>& lines) const {
    lines.clear();
    if (!impl_->ready || impl_->navMesh == nullptr) {
        return false;
    }
    const dtNavMesh* navMesh = impl_->navMesh;
    for (int tileIndex = 0; tileIndex < navMesh->getMaxTiles(); ++tileIndex) {
        const dtMeshTile* tile = navMesh->getTile(tileIndex);
        if (tile == nullptr || tile->header == nullptr || tile->verts == nullptr ||
            tile->polys == nullptr) {
            continue;
        }
        for (int polyIndex = 0; polyIndex < tile->header->polyCount; ++polyIndex) {
            const dtPoly& poly = tile->polys[polyIndex];
            if (poly.getType() != DT_POLYTYPE_GROUND) {
                continue;
            }
            for (int vertex = 0; vertex < poly.vertCount; ++vertex) {
                const int next = (vertex + 1) % poly.vertCount;
                const float* first = &tile->verts[poly.verts[vertex] * 3];
                const float* second = &tile->verts[poly.verts[next] * 3];
                lines.push_back({first[0], first[1], first[2]});
                lines.push_back({second[0], second[1], second[2]});
            }
        }
    }
    return true;
}

const NavMeshStats& NavMeshService::stats() const noexcept { return impl_->stats; }

struct NavAgentSystem::Impl {
    explicit Impl(NavMeshService& service) : navMesh(service) {}

    NavMeshService& navMesh;
    std::unordered_map<std::uint64_t, NavAgentRuntimeState> states;
};

NavAgentSystem::NavAgentSystem(NavMeshService& navMesh) : impl_(std::make_unique<Impl>(navMesh)) {}

NavAgentSystem::~NavAgentSystem() = default;

void NavAgentSystem::setDestination(const PersistentId agent, const Vec3 destination) {
    if (!agent.valid()) {
        return;
    }
    NavAgentRuntimeState& state = impl_->states[agent.value];
    state.destination = destination;
    state.destinationSet = true;
    state.fromComponent = false;
    state.path = {};
    state.pathIndex = 0;
    state.status = NavAgentStatus::PathPending;
}

void NavAgentSystem::clearDestination(const PersistentId agent) {
    if (!agent.valid()) {
        return;
    }
    impl_->states.erase(agent.value);
}

bool NavAgentSystem::state(const PersistentId agent, NavAgentRuntimeState& out) const {
    const auto found = impl_->states.find(agent.value);
    if (found == impl_->states.end()) {
        return false;
    }
    out = found->second;
    return true;
}

void NavAgentSystem::update(World& world, const float deltaSeconds) {
    (void)deltaSeconds;
    if (!impl_->navMesh.ready()) {
        for (auto& [key, state] : impl_->states) {
            (void)key;
            state.status = NavAgentStatus::Inactive;
            state.desiredVelocity = {};
            state.path = {};
            state.pathIndex = 0;
        }
        for (const entt::entity entity :
             world.registry().view<const NavAgent, CharacterController>()) {
            CharacterController& controller = world.registry().get<CharacterController>(entity);
            controller.velocity = {0.0f, controller.velocity.y, 0.0f};
        }
        return;
    }
    auto view = world.registry().view<const NavAgent, const LocalTransform>();
    for (const entt::entity entity : view) {
        const PersistentId agentId = world.persistentId(entity);
        const NavAgent& agent = world.registry().get<NavAgent>(entity);
        auto found = impl_->states.find(agentId.value);
        if (agent.destinationSet) {
            NavAgentRuntimeState& state = impl_->states[agentId.value];
            if (!state.destinationSet || !state.fromComponent ||
                distanceXZ(state.destination, agent.destination) > 0.001f) {
                state.destination = agent.destination;
                state.destinationSet = true;
                state.fromComponent = true;
                state.path = {};
                state.pathIndex = 0;
                state.status = NavAgentStatus::PathPending;
            }
        } else if (found != impl_->states.end() && found->second.fromComponent) {
            found->second.status = NavAgentStatus::Idle;
            found->second.desiredVelocity = {};
            found->second.destinationSet = false;
            found->second.fromComponent = false;
            if (auto* controller = world.registry().try_get<CharacterController>(entity)) {
                controller->velocity = {0.0f, controller->velocity.y, 0.0f};
            }
            continue;
        } else if (found == impl_->states.end()) {
            continue;
        }
        NavAgentRuntimeState& state = impl_->states[agentId.value];
        if (!agent.enabled) {
            state.status = NavAgentStatus::Inactive;
            state.desiredVelocity = {};
            continue;
        }
        if (agent.speed <= 0.0f) {
            state.status = NavAgentStatus::Idle;
            state.desiredVelocity = {};
            continue;
        }

        const LocalTransform& transform = world.registry().get<LocalTransform>(entity);
        if (state.path.points.size() < 2 || !state.path.complete) {
            NavPath path;
            std::string error;
            if (!impl_->navMesh.findPath(transform.position, state.destination, {}, path, &error) ||
                !path.complete || path.points.size() < 2) {
                state.status = NavAgentStatus::PathFailed;
                state.desiredVelocity = {};
                if (auto* controller = world.registry().try_get<CharacterController>(entity)) {
                    controller->velocity = {0.0f, controller->velocity.y, 0.0f};
                }
                continue;
            }
            state.path = std::move(path);
            state.pathIndex = 0;
            state.status = NavAgentStatus::Moving;
        }

        const float stopDistance = std::max(agent.stoppingDistance, 0.01f);
        while (state.pathIndex + 1 < state.path.points.size() &&
               distanceXZ(transform.position, state.path.points[state.pathIndex + 1]) <=
                   stopDistance) {
            ++state.pathIndex;
        }
        if (state.pathIndex + 1 >= state.path.points.size()) {
            state.status = NavAgentStatus::Idle;
            state.desiredVelocity = {};
            if (auto* controller = world.registry().try_get<CharacterController>(entity)) {
                controller->velocity = {0.0f, controller->velocity.y, 0.0f};
            }
            continue;
        }

        const Vec3 target = state.path.points[state.pathIndex + 1];
        const float dx = target.x - transform.position.x;
        const float dz = target.z - transform.position.z;
        const float length = std::sqrt(dx * dx + dz * dz);
        if (length <= 0.0001f) {
            ++state.pathIndex;
            continue;
        }
        state.desiredVelocity = {dx / length * agent.speed, 0.0f, dz / length * agent.speed};
        state.status = NavAgentStatus::Moving;
        if (auto* controller = world.registry().try_get<CharacterController>(entity)) {
            controller->velocity = {state.desiredVelocity.x, controller->velocity.y,
                                    state.desiredVelocity.z};
        }
    }
}

void NavAgentSystem::reset() { impl_->states.clear(); }

} // namespace hbn::nav
