#include <hbn/nav/nav.hpp>
#include <hbn/nav/scene_geometry.hpp>

#include <hbn/scene/components.hpp>
#include <hbn/world/world.hpp>

#include <recastnavigation/DetourCrowd.h>
#include <recastnavigation/DetourNavMesh.h>
#include <recastnavigation/DetourNavMeshBuilder.h>
#include <recastnavigation/DetourNavMeshQuery.h>
#include <recastnavigation/Recast.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstring>
#include <deque>
#include <limits>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <tuple>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#if defined(TRACY_ENABLE)
#include <hbn/core/profile.hpp>
#include <tracy/Tracy.hpp>
#define HBN_NAV_ZONE(name) ZoneNamedN(hbnNavZone, name, hbn::profile::tracyEnabled())
#else
#define HBN_NAV_ZONE(name)
#endif

namespace hbn::nav {
namespace {

constexpr std::array<std::byte, 8> kNavMeshMagic = {
    std::byte{0x48}, std::byte{0x42}, std::byte{0x4e}, std::byte{0x4e},
    std::byte{0x41}, std::byte{0x56}, std::byte{0x31}, std::byte{0x00},
};
constexpr std::uint32_t kNavMeshVersion = 2;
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

bool buildNavMeshInternal(const std::span<const float> vertices,
                          const std::span<const std::int32_t> indices,
                          const NavMeshBuildSettings& settings, NavMeshBuildResult& out,
                          std::string* error, const std::span<const NavOffMeshLink> offMeshLinks,
                          const NavBakeProgressCallback& progress = {}) {
    out = {};
    const auto reportProgress = [&progress](const float value) {
        return !progress || progress(std::clamp(value, 0.0f, 1.0f));
    };
    if (!reportProgress(0.0f)) {
        return fail(error, "navmesh bake cancelled");
    }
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
    if (!reportProgress(0.25f)) {
        return fail(error, "navmesh bake cancelled");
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
    if (!reportProgress(0.55f)) {
        return fail(error, "navmesh bake cancelled");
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
    if (!reportProgress(0.75f)) {
        return fail(error, "navmesh bake cancelled");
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
    params.tileX = settings.tileX;
    params.tileY = settings.tileY;
    params.tileLayer = static_cast<int>(settings.tileLayer);
    std::memcpy(params.bmin, config.bmin, sizeof(params.bmin));
    std::memcpy(params.bmax, config.bmax, sizeof(params.bmax));
    params.buildBvTree = true;
    std::vector<float> offMeshVerts;
    std::vector<float> offMeshRadii;
    std::vector<unsigned short> offMeshFlags;
    std::vector<unsigned char> offMeshAreas;
    std::vector<unsigned char> offMeshDirections;
    std::vector<unsigned int> offMeshUserIds;
    if (!offMeshLinks.empty()) {
        offMeshVerts.reserve(offMeshLinks.size() * 6);
        offMeshRadii.reserve(offMeshLinks.size());
        offMeshFlags.reserve(offMeshLinks.size());
        offMeshAreas.reserve(offMeshLinks.size());
        offMeshDirections.reserve(offMeshLinks.size());
        offMeshUserIds.reserve(offMeshLinks.size());
        for (const NavOffMeshLink& link : offMeshLinks) {
            if (!std::isfinite(link.start.x) || !std::isfinite(link.start.y) ||
                !std::isfinite(link.start.z) || !std::isfinite(link.end.x) ||
                !std::isfinite(link.end.y) || !std::isfinite(link.end.z) ||
                !std::isfinite(link.radius) || link.radius <= 0.0f) {
                if (error != nullptr) {
                    error->clear();
                }
                return fail(error, "navmesh off-mesh link is invalid");
            }
            offMeshVerts.insert(offMeshVerts.end(), {link.start.x, link.start.y, link.start.z,
                                                     link.end.x, link.end.y, link.end.z});
            offMeshRadii.push_back(link.radius);
            offMeshFlags.push_back(static_cast<unsigned short>(
                link.flags | (link.traversal == NavTraversalKind::Door ? kNavOffMeshDoorFlag : 0)));
            offMeshAreas.push_back(link.area);
            offMeshDirections.push_back(link.bidirectional ? 1 : 0);
            offMeshUserIds.push_back(link.userId);
        }
        params.offMeshConVerts = offMeshVerts.data();
        params.offMeshConRad = offMeshRadii.data();
        params.offMeshConFlags = offMeshFlags.data();
        params.offMeshConAreas = offMeshAreas.data();
        params.offMeshConDir = offMeshDirections.data();
        params.offMeshConUserID = offMeshUserIds.data();
        params.offMeshConCount = static_cast<int>(offMeshLinks.size());
    }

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
    appendF32(bytes, settings.gridOriginX);
    appendF32(bytes, settings.gridOriginZ);
    appendF32(bytes, settings.gridTileWidth);
    appendF32(bytes, settings.gridTileHeight);
    appendU32(bytes, 1);
    appendI32(bytes, settings.tileX);
    appendI32(bytes, settings.tileY);
    appendU32(bytes, settings.tileLayer);
    appendU32(bytes, static_cast<std::uint32_t>(rawTileSize));
    bytes.insert(bytes.end(), reinterpret_cast<const std::byte*>(rawTile),
                 reinterpret_cast<const std::byte*>(rawTile) + rawTileSize);
    appendU32(bytes, walkablePolygons);
    appendU32(bytes, static_cast<std::uint32_t>(offMeshLinks.size()));

    out.bytes = std::move(bytes);
    out.polygonCount = walkablePolygons;
    out.sourceHash = sourceHash;
    if (!reportProgress(1.0f)) {
        return fail(error, "navmesh bake cancelled");
    }
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool buildNavMesh(const std::span<const float> vertices,
                  const std::span<const std::int32_t> indices, const NavMeshBuildSettings& settings,
                  NavMeshBuildResult& out, std::string* error,
                  const std::span<const NavOffMeshLink> offMeshLinks,
                  NavBakeProgressCallback progress) {
    return buildNavMeshInternal(vertices, indices, settings, out, error, offMeshLinks, progress);
}

struct DecodedTile {
    std::vector<std::byte> bytes;
    std::int32_t tileX = 0;
    std::int32_t tileY = 0;
    std::uint32_t tileLayer = 0;
    std::uint32_t polygonCount = 0;
    float gridOriginX = 0.0f;
    float gridOriginZ = 0.0f;
    float gridTileWidth = 0.0f;
    float gridTileHeight = 0.0f;
};

bool decodeTile(const std::span<const std::byte> bytes, DecodedTile& out, std::string* error) {
    Reader reader{bytes};
    std::span<const std::byte> magic;
    if (!reader.readBytes(kNavMeshMagic.size(), magic) ||
        !std::equal(kNavMeshMagic.begin(), kNavMeshMagic.end(), magic.begin())) {
        return fail(error, "navmesh asset has an invalid magic");
    }
    std::uint32_t version = 0;
    if (!reader.readU32(version) || (version != 1 && version != kNavMeshVersion)) {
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
    if (version >= 2 &&
        (!reader.readF32(out.gridOriginX) || !reader.readF32(out.gridOriginZ) ||
         !reader.readF32(out.gridTileWidth) || !reader.readF32(out.gridTileHeight))) {
        return fail(error, "navmesh grid settings are truncated");
    }
    std::uint32_t tileCount = 0;
    if (!reader.readU32(tileCount) || tileCount != 1 || tileCount > kMaxTiles) {
        return fail(error, "navmesh asset must contain exactly one tile");
    }
    std::uint32_t tileSize = 0;
    std::span<const std::byte> tileBytes;
    if (!reader.readI32(out.tileX) || !reader.readI32(out.tileY) ||
        !reader.readU32(out.tileLayer) || !reader.readU32(tileSize) || tileSize == 0 ||
        tileSize > kMaxTileBytes || !reader.readBytes(tileSize, tileBytes)) {
        return fail(error, "navmesh tile is malformed");
    }
    std::uint32_t offMeshCount = 0;
    if (!reader.readU32(out.polygonCount) || !reader.readU32(offMeshCount) ||
        offMeshCount > kMaxTiles || !reader.atEnd()) {
        return fail(error, "navmesh asset is malformed");
    }
    out.bytes.assign(tileBytes.begin(), tileBytes.end());
    return true;
}

namespace {

struct SplitPiece {
    std::vector<std::array<float, 3>> points;
    unsigned short flags = 0;
    unsigned char area = 0;
};

bool samePoint(const std::array<float, 3>& a, const std::array<float, 3>& b) {
    return std::abs(a[0] - b[0]) <= 1.0e-4f && std::abs(a[1] - b[1]) <= 1.0e-4f &&
           std::abs(a[2] - b[2]) <= 1.0e-4f;
}

std::vector<std::array<float, 3>> clipAxis(const std::vector<std::array<float, 3>>& input,
                                           const int axis, const float value,
                                           const bool keepGreater) {
    std::vector<std::array<float, 3>> output;
    if (input.empty()) {
        return output;
    }
    auto inside = [&](const std::array<float, 3>& point) {
        return keepGreater ? point[axis] >= value - 1.0e-4f : point[axis] <= value + 1.0e-4f;
    };
    std::array<float, 3> previous = input.back();
    bool previousInside = inside(previous);
    for (const std::array<float, 3>& current : input) {
        const bool currentInside = inside(current);
        if (currentInside != previousInside) {
            const float delta = current[axis] - previous[axis];
            const float t = std::abs(delta) > 1.0e-8f
                                ? std::clamp((value - previous[axis]) / delta, 0.0f, 1.0f)
                                : 0.5f;
            std::array<float, 3> intersection = {
                previous[0] + (current[0] - previous[0]) * t,
                previous[1] + (current[1] - previous[1]) * t,
                previous[2] + (current[2] - previous[2]) * t,
            };
            intersection[axis] = value;
            if (output.empty() || !samePoint(output.back(), intersection)) {
                output.push_back(intersection);
            }
        }
        if (currentInside && (output.empty() || !samePoint(output.back(), current))) {
            output.push_back(current);
        }
        previous = current;
        previousInside = currentInside;
    }
    if (output.size() > 1 && samePoint(output.front(), output.back())) {
        output.pop_back();
    }
    return output;
}

std::vector<std::array<float, 3>> clipToCell(const std::vector<std::array<float, 3>>& input,
                                             const float minX, const float maxX, const float minZ,
                                             const float maxZ) {
    std::vector<std::array<float, 3>> clipped = clipAxis(input, 0, minX, true);
    clipped = clipAxis(clipped, 0, maxX, false);
    clipped = clipAxis(clipped, 2, minZ, true);
    return clipAxis(clipped, 2, maxZ, false);
}

void appendPiece(std::vector<SplitPiece>& pieces, const std::vector<std::array<float, 3>>& points,
                 const unsigned short flags, const unsigned char area) {
    if (points.size() < 3) {
        return;
    }
    float twiceArea = 0.0f;
    for (std::size_t index = 1; index + 1 < points.size(); ++index) {
        const float ax = points[index][0] - points[0][0];
        const float az = points[index][2] - points[0][2];
        const float bx = points[index + 1][0] - points[0][0];
        const float bz = points[index + 1][2] - points[0][2];
        twiceArea += ax * bz - az * bx;
    }
    if (std::abs(twiceArea) <= 1.0e-4f) {
        return;
    }
    if (points.size() <= DT_VERTS_PER_POLYGON) {
        pieces.push_back({points, flags, area});
        return;
    }
    for (std::size_t index = 1; index + 1 < points.size(); ++index) {
        const std::vector<std::array<float, 3>> triangle = {points[0], points[index],
                                                            points[index + 1]};
        const float ax = triangle[1][0] - triangle[0][0];
        const float az = triangle[1][2] - triangle[0][2];
        const float bx = triangle[2][0] - triangle[0][0];
        const float bz = triangle[2][2] - triangle[0][2];
        if (std::abs(ax * bz - az * bx) > 1.0e-4f) {
            pieces.push_back({triangle, flags, area});
        }
    }
}

} // namespace
bool buildNavMeshTiles(const std::span<const float> vertices,
                       const std::span<const std::int32_t> indices,
                       const NavMeshBuildSettings& settings, std::vector<NavMeshBuildResult>& out,
                       std::string* error, const std::span<const NavOffMeshLink> offMeshLinks,
                       NavBakeProgressCallback progress) {
    out.clear();
    if (settings.gridTileWidth <= 0.0f || settings.gridTileHeight <= 0.0f) {
        return fail(error, "navmesh grid tile size must be positive");
    }
    NavBakeProgressCallback globalProgress;
    if (progress) {
        globalProgress = [&progress](const float value) {
            return progress(value * 0.35f);
        };
    }
    NavMeshBuildResult global;
    if (!buildNavMeshInternal(vertices, indices, settings, global, error, {}, globalProgress)) {
        return false;
    }
    const auto splitProgress = [&progress](const float value) {
        return !progress || progress(std::clamp(0.35f + value * 0.65f, 0.0f, 1.0f));
    };
    DecodedTile decoded;
    if (!decodeTile(global.bytes, decoded, error)) {
        return false;
    }
    auto* tileMemory = static_cast<unsigned char*>(dtAlloc(decoded.bytes.size(), DT_ALLOC_PERM));
    if (tileMemory == nullptr) {
        return fail(error, "failed to allocate navmesh tile");
    }
    std::memcpy(tileMemory, decoded.bytes.data(), decoded.bytes.size());
    dtNavMesh* navMesh = dtAllocNavMesh();
    if (navMesh == nullptr ||
        dtStatusFailed(
            navMesh->init(tileMemory, static_cast<int>(decoded.bytes.size()), DT_TILE_FREE_DATA))) {
        dtFree(tileMemory);
        dtFreeNavMesh(navMesh);
        return fail(error, "failed to inspect global navmesh tile");
    }
    const dtMeshTile* source = nullptr;
    const dtNavMesh* constNavMesh = navMesh;
    for (int index = 0; index < constNavMesh->getMaxTiles(); ++index) {
        const dtMeshTile* tile = constNavMesh->getTile(index);
        if (tile != nullptr && tile->header != nullptr) {
            source = tile;
            break;
        }
    }
    if (source == nullptr || source->header == nullptr) {
        dtFreeNavMesh(navMesh);
        return fail(error, "global navmesh tile is empty");
    }

    const float gridCellWidth =
        std::max(settings.cellSize,
                 std::round(settings.gridTileWidth / settings.cellSize) * settings.cellSize);
    const float gridCellHeight =
        std::max(settings.cellSize,
                 std::round(settings.gridTileHeight / settings.cellSize) * settings.cellSize);
    std::map<std::pair<int, int>, std::vector<SplitPiece>> cells;
    for (int polyIndex = 0; polyIndex < source->header->polyCount; ++polyIndex) {
        const dtPoly& poly = source->polys[polyIndex];
        if (poly.vertCount == 0) {
            continue;
        }
        std::vector<std::array<float, 3>> points;
        points.reserve(static_cast<std::size_t>(poly.vertCount));
        float minX = std::numeric_limits<float>::max();
        float maxX = std::numeric_limits<float>::lowest();
        float minZ = std::numeric_limits<float>::max();
        float maxZ = std::numeric_limits<float>::lowest();
        for (int vertex = 0; vertex < poly.vertCount; ++vertex) {
            const float* position =
                &source->verts[static_cast<std::size_t>(poly.verts[vertex]) * 3];
            points.push_back({position[0], position[1], position[2]});
            minX = std::min(minX, position[0]);
            maxX = std::max(maxX, position[0]);
            minZ = std::min(minZ, position[2]);
            maxZ = std::max(maxZ, position[2]);
        }
        const int minCellX =
            static_cast<int>(std::floor((minX - settings.gridOriginX) / gridCellWidth));
        const int maxCellX =
            static_cast<int>(std::floor((maxX - settings.gridOriginX) / gridCellWidth));
        const int minCellZ =
            static_cast<int>(std::floor((minZ - settings.gridOriginZ) / gridCellHeight));
        const int maxCellZ =
            static_cast<int>(std::floor((maxZ - settings.gridOriginZ) / gridCellHeight));
        for (int cellX = minCellX; cellX <= maxCellX; ++cellX) {
            const float cellMinX = settings.gridOriginX + static_cast<float>(cellX) * gridCellWidth;
            const float cellMaxX = cellMinX + gridCellWidth;
            for (int cellZ = minCellZ; cellZ <= maxCellZ; ++cellZ) {
                const float cellMinZ =
                    settings.gridOriginZ + static_cast<float>(cellZ) * gridCellHeight;
                const float cellMaxZ = cellMinZ + gridCellHeight;
                appendPiece(cells[{cellX, cellZ}],
                            clipToCell(points, cellMinX, cellMaxX, cellMinZ, cellMaxZ), poly.flags,
                            poly.getArea());
            }
        }
    }

    std::size_t processedCells = 0;
    for (const auto& [cell, pieces] : cells) {
        if (pieces.empty()) {
            continue;
        }
        if (progress && !splitProgress(static_cast<float>(processedCells) /
                                       static_cast<float>(std::max<std::size_t>(cells.size(), 1)))) {
            dtFreeNavMesh(navMesh);
            return fail(error, "navmesh bake cancelled");
        }
        ++processedCells;
        std::map<std::array<unsigned short, 3>, unsigned short> remap;
        std::vector<unsigned short> localVerts;
        std::vector<unsigned short> polys(pieces.size() * 2 * DT_VERTS_PER_POLYGON, 0xffff);
        std::vector<unsigned short> flags(pieces.size(), 0);
        std::vector<unsigned char> areas(pieces.size(), 0);
        std::vector<std::vector<unsigned short>> pieceVerts(pieces.size());
        const float cellMinX =
            settings.gridOriginX + static_cast<float>(cell.first) * gridCellWidth;
        const float cellMinZ =
            settings.gridOriginZ + static_cast<float>(cell.second) * gridCellHeight;
        for (std::size_t localPoly = 0; localPoly < pieces.size(); ++localPoly) {
            const SplitPiece& piece = pieces[localPoly];
            flags[localPoly] = piece.flags;
            areas[localPoly] = piece.area;
            for (std::size_t vertex = 0; vertex < piece.points.size(); ++vertex) {
                const auto& point = piece.points[vertex];
                const auto localX = static_cast<unsigned short>(
                    std::lround((point[0] - cellMinX) / settings.cellSize));
                const auto localY = static_cast<unsigned short>(
                    std::lround((point[1] - source->header->bmin[1]) / settings.cellHeight));
                const auto localZ = static_cast<unsigned short>(
                    std::lround((point[2] - cellMinZ) / settings.cellSize));
                const std::array<unsigned short, 3> key = {localX, localY, localZ};
                auto [found, inserted] =
                    remap.emplace(key, static_cast<unsigned short>(localVerts.size() / 3));
                if (inserted) {
                    localVerts.push_back(localX);
                    localVerts.push_back(localY);
                    localVerts.push_back(localZ);
                }
                pieceVerts[localPoly].push_back(found->second);
                polys[localPoly * 2 * DT_VERTS_PER_POLYGON + vertex] = found->second;
            }
        }

        const auto maxLocalX =
            static_cast<unsigned short>(std::lround(gridCellWidth / settings.cellSize));
        const auto maxLocalZ =
            static_cast<unsigned short>(std::lround(gridCellHeight / settings.cellSize));
        std::map<std::pair<unsigned short, unsigned short>, unsigned short> edges;
        for (std::size_t localPoly = 0; localPoly < pieces.size(); ++localPoly) {
            const auto& verts = pieceVerts[localPoly];
            for (std::size_t edge = 0; edge < verts.size(); ++edge) {
                edges[{verts[edge], verts[(edge + 1) % verts.size()]}] =
                    static_cast<unsigned short>(localPoly);
            }
        }
        auto hasCell = [&](const int x, const int z) { return cells.find({x, z}) != cells.end(); };
        for (std::size_t localPoly = 0; localPoly < pieces.size(); ++localPoly) {
            const auto& verts = pieceVerts[localPoly];
            for (std::size_t edge = 0; edge < verts.size(); ++edge) {
                const unsigned short a = verts[edge];
                const unsigned short b = verts[(edge + 1) % verts.size()];
                const unsigned short ax = localVerts[static_cast<std::size_t>(a) * 3];
                const unsigned short az = localVerts[static_cast<std::size_t>(a) * 3 + 2];
                const unsigned short bx = localVerts[static_cast<std::size_t>(b) * 3];
                const unsigned short bz = localVerts[static_cast<std::size_t>(b) * 3 + 2];
                int portal = -1;
                bool hasNeighbor = false;
                if (ax == 0 && bx == 0) {
                    portal = 0;
                    hasNeighbor = hasCell(cell.first - 1, cell.second);
                } else if (ax == maxLocalX && bx == maxLocalX) {
                    portal = 2;
                    hasNeighbor = hasCell(cell.first + 1, cell.second);
                } else if (az == 0 && bz == 0) {
                    portal = 3;
                    hasNeighbor = hasCell(cell.first, cell.second - 1);
                } else if (az == maxLocalZ && bz == maxLocalZ) {
                    portal = 1;
                    hasNeighbor = hasCell(cell.first, cell.second + 1);
                }
                const std::size_t neighborOffset =
                    localPoly * 2 * DT_VERTS_PER_POLYGON + DT_VERTS_PER_POLYGON + edge;
                if (portal >= 0) {
                    polys[neighborOffset] = hasNeighbor
                                                ? static_cast<unsigned short>(0x8000 | portal)
                                                : static_cast<unsigned short>(0xffff);
                    continue;
                }
                const auto reverse = edges.find({b, a});
                polys[neighborOffset] = reverse != edges.end() && reverse->second != localPoly
                                            ? static_cast<unsigned short>(reverse->second)
                                            : static_cast<unsigned short>(0xffff);
            }
        }

        dtNavMeshCreateParams params{};
        params.verts = localVerts.data();
        params.vertCount = static_cast<int>(localVerts.size() / 3);
        params.polys = polys.data();
        params.polyFlags = flags.data();
        params.polyAreas = areas.data();
        params.polyCount = static_cast<int>(pieces.size());
        params.nvp = DT_VERTS_PER_POLYGON;
        params.walkableHeight = source->header->walkableHeight;
        params.walkableRadius = source->header->walkableRadius;
        params.walkableClimb = source->header->walkableClimb;
        params.cs = settings.cellSize;
        params.ch = settings.cellHeight;
        params.tileX = cell.first;
        params.tileY = cell.second;
        params.tileLayer = static_cast<int>(settings.tileLayer);
        params.bmin[0] = cellMinX;
        params.bmin[1] = source->header->bmin[1];
        params.bmin[2] = cellMinZ;
        params.bmax[0] = cellMinX + gridCellWidth;
        params.bmax[1] = source->header->bmax[1];
        params.bmax[2] = cellMinZ + gridCellHeight;
        params.buildBvTree = true;
        std::vector<float> offMeshVerts;
        std::vector<float> offMeshRadii;
        std::vector<unsigned short> offMeshFlags;
        std::vector<unsigned char> offMeshAreas;
        std::vector<unsigned char> offMeshDirections;
        std::vector<unsigned int> offMeshUserIds;
        if (!offMeshLinks.empty()) {
            offMeshVerts.reserve(offMeshLinks.size() * 6);
            offMeshRadii.reserve(offMeshLinks.size());
            offMeshFlags.reserve(offMeshLinks.size());
            offMeshAreas.reserve(offMeshLinks.size());
            offMeshDirections.reserve(offMeshLinks.size());
            offMeshUserIds.reserve(offMeshLinks.size());
            for (const NavOffMeshLink& link : offMeshLinks) {
                offMeshVerts.insert(offMeshVerts.end(), {link.start.x, link.start.y, link.start.z,
                                                         link.end.x, link.end.y, link.end.z});
                offMeshRadii.push_back(std::max(link.radius, 0.05f));
                offMeshFlags.push_back(static_cast<unsigned short>(
                    link.flags |
                    (link.traversal == NavTraversalKind::Door ? kNavOffMeshDoorFlag : 0)));
                offMeshAreas.push_back(link.area);
                offMeshDirections.push_back(link.bidirectional ? 1 : 0);
                offMeshUserIds.push_back(link.userId);
            }
            params.offMeshConVerts = offMeshVerts.data();
            params.offMeshConRad = offMeshRadii.data();
            params.offMeshConFlags = offMeshFlags.data();
            params.offMeshConAreas = offMeshAreas.data();
            params.offMeshConDir = offMeshDirections.data();
            params.offMeshConUserID = offMeshUserIds.data();
            params.offMeshConCount = static_cast<int>(offMeshLinks.size());
        }

        unsigned char* rawTile = nullptr;
        int rawTileSize = 0;
        if (!dtCreateNavMeshData(&params, &rawTile, &rawTileSize) || rawTile == nullptr ||
            rawTileSize <= 0) {
            dtFreeNavMesh(navMesh);
            return fail(error, "failed to create split navmesh tile");
        }
        std::unique_ptr<unsigned char, DtFreeDeleter> tileGuard(rawTile);
        std::vector<std::byte> bytes;
        bytes.reserve(80 + static_cast<std::size_t>(rawTileSize));
        bytes.insert(bytes.end(), kNavMeshMagic.begin(), kNavMeshMagic.end());
        appendU32(bytes, kNavMeshVersion);
        appendF32(bytes, settings.agentRadius);
        appendF32(bytes, settings.agentHeight);
        appendF32(bytes, settings.maxClimb);
        appendF32(bytes, settings.maxSlopeDegrees);
        appendF32(bytes, settings.cellSize);
        appendF32(bytes, settings.cellHeight);
        appendU64(bytes, global.sourceHash);
        appendF32(bytes, settings.gridOriginX);
        appendF32(bytes, settings.gridOriginZ);
        appendF32(bytes, gridCellWidth);
        appendF32(bytes, gridCellHeight);
        appendU32(bytes, 1);
        appendI32(bytes, cell.first);
        appendI32(bytes, cell.second);
        appendU32(bytes, settings.tileLayer);
        appendU32(bytes, static_cast<std::uint32_t>(rawTileSize));
        bytes.insert(bytes.end(), reinterpret_cast<const std::byte*>(rawTile),
                     reinterpret_cast<const std::byte*>(rawTile) + rawTileSize);
        appendU32(bytes, static_cast<std::uint32_t>(pieces.size()));
        appendU32(bytes, static_cast<std::uint32_t>(offMeshLinks.size()));

        NavMeshBuildResult result;
        result.bytes = std::move(bytes);
        result.polygonCount = static_cast<std::uint32_t>(pieces.size());
        result.sourceHash = global.sourceHash;
        result.tileX = cell.first;
        result.tileY = cell.second;
        result.tileLayer = settings.tileLayer;
        out.push_back(std::move(result));
    }
    dtFreeNavMesh(navMesh);
    if (!splitProgress(1.0f)) {
        return fail(error, "navmesh bake cancelled");
    }
    if (error != nullptr) {
        error->clear();
    }
    return !out.empty();
}

struct NavMeshService::Impl {
    dtNavMesh* navMesh = nullptr;
    dtNavMeshQuery* query = nullptr;
    NavMeshStats stats;
    bool ready = false;
    std::uint32_t tileCount = 0;
    std::uint64_t budgetBytes = 0;
    std::uint64_t revision = 1;
    std::set<std::tuple<int, int, unsigned>> pinnedTiles;
    struct TileMeta {
        std::uint64_t bytes = 0;
        std::uint32_t polygons = 0;
    };
    std::map<std::tuple<int, int, unsigned>, TileMeta> loadedTiles;

    ~Impl() { unload(); }

    void unload() {
        dtFreeNavMeshQuery(query);
        query = nullptr;
        dtFreeNavMesh(navMesh);
        navMesh = nullptr;
        stats = {};
        stats.budgetBytes = budgetBytes;
        tileCount = 0;
        loadedTiles.clear();
        pinnedTiles.clear();
        ++revision;
        ready = false;
    }

    bool addTile(const DecodedTile& decoded, std::string* error) {
        auto* tileMemory =
            static_cast<unsigned char*>(dtAlloc(decoded.bytes.size(), DT_ALLOC_PERM));
        if (tileMemory == nullptr) {
            return fail(error, "failed to allocate navmesh tile");
        }
        std::memcpy(tileMemory, decoded.bytes.data(), decoded.bytes.size());
        if (navMesh == nullptr) {
            const auto* header = reinterpret_cast<const dtMeshHeader*>(decoded.bytes.data());
            dtNavMeshParams params{};
            if (decoded.gridTileWidth > 0.0f && decoded.gridTileHeight > 0.0f) {
                params.orig[0] = decoded.gridOriginX;
                params.orig[2] = decoded.gridOriginZ;
                params.tileWidth = decoded.gridTileWidth;
                params.tileHeight = decoded.gridTileHeight;
            } else {
                std::memcpy(params.orig, header->bmin, sizeof(params.orig));
                params.tileWidth = header->bmax[0] - header->bmin[0];
                params.tileHeight = header->bmax[2] - header->bmin[2];
            }
            params.maxTiles = static_cast<int>(kMaxTiles);
            params.maxPolys = std::max(1024, static_cast<int>(decoded.polygonCount));
            navMesh = dtAllocNavMesh();
            if (navMesh == nullptr || dtStatusFailed(navMesh->init(&params))) {
                dtFree(tileMemory);
                dtFreeNavMesh(navMesh);
                navMesh = nullptr;
                return fail(error, "failed to initialize Detour navmesh");
            }
        }
        dtTileRef tileRef = 0;
        if (dtStatusFailed(navMesh->addTile(tileMemory, static_cast<int>(decoded.bytes.size()),
                                            DT_TILE_FREE_DATA, 0, &tileRef))) {
            dtFree(tileMemory);
            return fail(error, "failed to add Detour navmesh tile");
        }
        const auto tileKey = std::make_tuple(decoded.tileX, decoded.tileY, decoded.tileLayer);
        if (const auto existing = loadedTiles.find(tileKey); existing != loadedTiles.end()) {
            stats.bytes -= existing->second.bytes;
            stats.polygons -= existing->second.polygons;
        } else {
            ++tileCount;
        }
        loadedTiles[tileKey] = TileMeta{decoded.bytes.size(), decoded.polygonCount};
        stats.tiles = tileCount;
        stats.bytes += decoded.bytes.size();
        stats.polygons += decoded.polygonCount;
        ready = true;
        return true;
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
    DecodedTile tile;
    if (!decodeTile(bytes, tile, error)) {
        return false;
    }
    if (!impl_->addTile(tile, error)) {
        impl_->unload();
        return false;
    }
    impl_->query = dtAllocNavMeshQuery();
    if (impl_->query == nullptr || dtStatusFailed(impl_->query->init(impl_->navMesh, 2048))) {
        impl_->unload();
        return fail(error, "failed to initialize Detour query");
    }
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool NavMeshService::addTile(const std::span<const std::byte> bytes, std::string* error) {
    HBN_NAV_ZONE("nav/tile_add");
    if (!impl_->ready) {
        return load(bytes, error);
    }
    DecodedTile tile;
    if (!decodeTile(bytes, tile, error)) {
        return false;
    }
    return impl_->addTile(tile, error);
}

bool NavMeshService::removeTile(const int tileX, const int tileY, const unsigned tileLayer) {
    if (impl_->navMesh == nullptr) {
        return false;
    }
    const dtTileRef ref = impl_->navMesh->getTileRefAt(tileX, tileY, static_cast<int>(tileLayer));
    if (ref == 0) {
        return false;
    }
    unsigned char* data = nullptr;
    int dataSize = 0;
    if (dtStatusFailed(impl_->navMesh->removeTile(ref, &data, &dataSize))) {
        return false;
    }
    (void)dataSize;
    if (data != nullptr) {
        dtFree(data);
    }
    const auto tileKey = std::make_tuple(tileX, tileY, tileLayer);
    if (const auto removed = impl_->loadedTiles.find(tileKey);
        removed != impl_->loadedTiles.end()) {
        impl_->stats.bytes -= removed->second.bytes;
        impl_->stats.polygons -= removed->second.polygons;
        impl_->loadedTiles.erase(removed);
        impl_->tileCount = impl_->tileCount > 0 ? impl_->tileCount - 1 : 0;
    }
    impl_->stats.tiles = impl_->tileCount;
    impl_->ready = impl_->tileCount > 0;
    return true;
}

void NavMeshService::unload() { impl_->unload(); }

void NavMeshService::setTileBudget(const std::uint64_t bytes) noexcept {
    impl_->budgetBytes = bytes;
    impl_->stats.budgetBytes = bytes;
}

std::uint32_t NavMeshService::trimTiles(const Vec3 focus, const std::uint32_t maxRemovals) {
    HBN_NAV_ZONE("nav/tile_trim");
    if (impl_->navMesh == nullptr || impl_->budgetBytes == 0 || maxRemovals == 0 ||
        impl_->stats.bytes <= impl_->budgetBytes) {
        return 0;
    }
    const dtNavMeshParams* params = impl_->navMesh->getParams();
    if (params == nullptr) {
        return 0;
    }
    int focusX = 0;
    int focusY = 0;
    impl_->navMesh->calcTileLoc(&focus.x, &focusX, &focusY);
    std::vector<std::tuple<double, int, int, unsigned>> candidates;
    candidates.reserve(impl_->loadedTiles.size());
    for (const auto& [key, meta] : impl_->loadedTiles) {
        (void)meta;
        const auto [tileX, tileY, layer] = key;
        if ((tileX == focusX && tileY == focusY) || impl_->pinnedTiles.contains(key)) {
            continue;
        }
        const double centerX =
            static_cast<double>(params->orig[0]) +
            (static_cast<double>(tileX) + 0.5) * static_cast<double>(params->tileWidth);
        const double centerZ =
            static_cast<double>(params->orig[2]) +
            (static_cast<double>(tileY) + 0.5) * static_cast<double>(params->tileHeight);
        const double dx = centerX - static_cast<double>(focus.x);
        const double dz = centerZ - static_cast<double>(focus.z);
        candidates.emplace_back(dx * dx + dz * dz, tileX, tileY, layer);
    }
    std::sort(candidates.begin(), candidates.end(), [](const auto& first, const auto& second) {
        return std::get<0>(first) > std::get<0>(second);
    });
    std::uint32_t removed = 0;
    for (const auto& candidate : candidates) {
        if (removed >= maxRemovals || impl_->stats.bytes <= impl_->budgetBytes) {
            break;
        }
        (void)removeTile(std::get<1>(candidate), std::get<2>(candidate), std::get<3>(candidate));
        ++removed;
    }
    return removed;
}

void NavMeshService::setTilePinned(const int tileX, const int tileY, const unsigned tileLayer,
                                   const bool pinned) {
    const auto key = std::make_tuple(tileX, tileY, tileLayer);
    if (pinned) {
        impl_->pinnedTiles.insert(key);
    } else {
        impl_->pinnedTiles.erase(key);
    }
}

bool NavMeshService::tilePinned(const int tileX, const int tileY,
                                const unsigned tileLayer) const noexcept {
    return impl_->pinnedTiles.contains(std::make_tuple(tileX, tileY, tileLayer));
}

std::uint64_t NavMeshService::revision() const noexcept { return impl_->revision; }

void* NavMeshService::nativeNavMesh() const noexcept { return impl_->navMesh; }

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
        out.flags = {0, 0};
        out.complete = path[0] == endReference;
        impl_->recordQuery(started);
        if (error != nullptr) {
            error->clear();
        }
        return true;
    }

    float straight[3 * 256]{};
    unsigned char flags[256]{};
    dtPolyRef straightRefs[256]{};
    int straightCount = 0;
    if (dtStatusFailed(impl_->query->findStraightPath(start, end, path, pathCount, straight, flags,
                                                      straightRefs, &straightCount, 256, 0)) ||
        straightCount == 0) {
        impl_->recordQuery(started);
        return fail(error, "navmesh straight path query failed");
    }
    impl_->recordQuery(started);

    out.points.reserve(static_cast<std::size_t>(straightCount));
    out.flags.reserve(static_cast<std::size_t>(straightCount));
    for (int index = 0; index < straightCount; ++index) {
        out.points.push_back(
            {straight[index * 3], straight[index * 3 + 1], straight[index * 3 + 2]});
        std::uint8_t pathFlags = flags[index];
        if ((pathFlags & kNavPathOffMeshFlag) != 0 && straightRefs[index] != 0) {
            const dtMeshTile* tile = nullptr;
            const dtPoly* poly = nullptr;
            if (!dtStatusFailed(
                    impl_->navMesh->getTileAndPolyByRef(straightRefs[index], &tile, &poly)) &&
                poly != nullptr && (poly->flags & kNavOffMeshDoorFlag) != 0) {
                pathFlags |= kNavPathDoorFlag;
            }
        }
        out.flags.push_back(pathFlags);
    }
    out.complete = path[pathCount - 1] == endReference;
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool NavMeshService::nearestPoly(const Vec3 position, const float maxDistance,
                                 std::uint64_t& reference) const {
    return nearestPoly(position, maxDistance, NavQueryFilter{}, reference);
}

bool NavMeshService::nearestPoly(const Vec3 position, const float maxDistance,
                                 const NavQueryFilter& filter, std::uint64_t& reference) const {
    reference = 0;
    if (!impl_->ready || maxDistance <= 0.0f) {
        return false;
    }
    const float center[3] = {position.x, position.y, position.z};
    const float extents[3] = {maxDistance, maxDistance, maxDistance};
    dtQueryFilter queryFilter = makeFilter(filter);
    dtPolyRef result = 0;
    const auto started = std::chrono::steady_clock::now();
    const bool found = !dtStatusFailed(impl_->query->findNearestPoly(center, extents, &queryFilter,
                                                                     &result, nullptr)) &&
                       result != 0;
    impl_->recordQuery(started);
    reference = result;
    return found;
}

NavTileState NavMeshService::tileState(const Vec3 position) const {
    if (impl_->navMesh == nullptr) {
        return NavTileState::Missing;
    }
    int tileX = 0;
    int tileY = 0;
    impl_->navMesh->calcTileLoc(&position.x, &tileX, &tileY);
    if (impl_->navMesh->getTileAt(tileX, tileY, 0) != nullptr) {
        return NavTileState::Loaded;
    }
    if (impl_->loadedTiles.empty()) {
        return NavTileState::OutOfBounds;
    }
    int minX = std::numeric_limits<int>::max();
    int maxX = std::numeric_limits<int>::min();
    int minY = std::numeric_limits<int>::max();
    int maxY = std::numeric_limits<int>::min();
    for (const auto& [key, meta] : impl_->loadedTiles) {
        (void)meta;
        const auto [x, y, layer] = key;
        (void)layer;
        minX = std::min(minX, x);
        maxX = std::max(maxX, x);
        minY = std::min(minY, y);
        maxY = std::max(maxY, y);
    }
    if (tileX < minX - 1 || tileX > maxX + 1 || tileY < minY - 1 || tileY > maxY + 1) {
        return NavTileState::OutOfBounds;
    }
    return NavTileState::Missing;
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

std::vector<NavTileInfo> NavMeshService::tiles() const {
    std::vector<NavTileInfo> result;
    if (impl_->navMesh == nullptr) {
        return result;
    }
    result.reserve(impl_->loadedTiles.size());
    for (const auto& [key, meta] : impl_->loadedTiles) {
        const auto [tileX, tileY, layer] = key;
        NavTileInfo info;
        info.tileX = tileX;
        info.tileY = tileY;
        info.tileLayer = layer;
        info.polygons = meta.polygons;
        info.bytes = meta.bytes;
        const dtMeshTile* tile = impl_->navMesh->getTileAt(tileX, tileY, static_cast<int>(layer));
        if (tile != nullptr && tile->header != nullptr) {
            info.min = {tile->header->bmin[0], tile->header->bmin[1], tile->header->bmin[2]};
            info.max = {tile->header->bmax[0], tile->header->bmax[1], tile->header->bmax[2]};
        }
        result.push_back(info);
    }
    return result;
}
const NavMeshStats& NavMeshService::stats() const noexcept { return impl_->stats; }

struct NavAgentSystem::Impl {
    struct AgentTuning {
        int priority = 0;
        float separationWeight = 1.0f;
    };
    struct CrowdSlot {
        int index = -1;
        bool targetRequested = false;
        Vec3 target{};
    };
    struct Snapshot {
        entt::entity entity = entt::null;
        PersistentId id{};
        Vec3 position{};
        float radius = 0.4f;
        int priority = 0;
        float separationWeight = 1.0f;
        NavAgent agent{};
    };

    explicit Impl(NavMeshService& service) : navMesh(service) {}

    NavMeshService& navMesh;
    std::unordered_map<std::uint64_t, NavAgentRuntimeState> states;
    std::unordered_set<std::uint64_t> dirtyPaths;
    std::unordered_map<std::uint64_t, std::size_t> traversalNotified;
    std::unordered_map<std::uint64_t, AgentTuning> tuning;
    std::unordered_map<std::uint64_t, CrowdSlot> crowdSlots;
    std::vector<Snapshot> agentSnapshots;
    std::unique_ptr<dtCrowd> crowd;
    void* crowdNavMesh = nullptr;
    std::uint64_t crowdRevision = 0;
    std::array<float, 8> areaCosts{1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f};
    NavTraversalCallback traversalCallback;
    NavAgentSystemStats stats;
    bool directMovement = true;
    std::vector<std::size_t> separationOrder;
    float maxSeparationRadius = 0.0f;

    NavQueryFilter makeAgentFilter(const NavAgent& agent) const {
        NavQueryFilter filter;
        filter.areaMask = agent.areaMask;
        for (std::size_t index = 0; index < areaCosts.size(); ++index) {
            filter.areaCosts[index] = areaCosts[index];
        }
        return filter;
    }

    void removeCrowdAgent(const std::uint64_t id) {
        const auto found = crowdSlots.find(id);
        if (found == crowdSlots.end()) {
            return;
        }
        if (crowd != nullptr && found->second.index >= 0 &&
            found->second.index < crowd->getAgentCount()) {
            const dtCrowdAgent* agent = crowd->getAgent(found->second.index);
            if (agent != nullptr && agent->active) {
                crowd->removeAgent(found->second.index);
            }
        }
        crowdSlots.erase(found);
    }

    void resetCrowd() {
        crowd.reset();
        crowdSlots.clear();
        crowdNavMesh = nullptr;
        crowdRevision = 0;
    }

    bool ensureCrowd() {
        void* native = navMesh.nativeNavMesh();
        if (native == nullptr) {
            resetCrowd();
            return false;
        }
        const std::uint64_t revision = navMesh.revision();
        if (crowd != nullptr && crowdNavMesh == native && crowdRevision == revision) {
            return true;
        }
        resetCrowd();
        auto created = std::make_unique<dtCrowd>();
        constexpr int kMaxCrowdAgents = 512;
        constexpr float kMaxCrowdRadius = 2.0f;
        if (!created->init(kMaxCrowdAgents, kMaxCrowdRadius, static_cast<dtNavMesh*>(native))) {
            return false;
        }
        crowd = std::move(created);
        crowdNavMesh = native;
        crowdRevision = revision;
        return true;
    }

    bool addCrowdAgent(const std::uint64_t id, const Vec3 position, const NavAgent& component,
                       const AgentTuning& agentTuning) {
        if (crowd == nullptr) {
            return false;
        }
        if (const auto found = crowdSlots.find(id); found != crowdSlots.end()) {
            const dtCrowdAgent* agent = crowd->getAgent(found->second.index);
            if (agent != nullptr && agent->active) {
                return true;
            }
            crowdSlots.erase(found);
        }
        dtCrowdAgentParams params{};
        params.radius = std::max(component.radius, 0.05f);
        params.height = std::max(component.height, params.radius * 2.0f);
        params.maxAcceleration = std::max(component.acceleration, 0.1f);
        params.maxSpeed = std::max(component.speed, 0.0f);
        params.collisionQueryRange = std::max(params.radius * 8.0f, 1.0f);
        params.pathOptimizationRange = std::max(params.radius * 30.0f, 1.0f);
        const float priorityScale =
            std::max(0.1f, 1.0f - static_cast<float>(agentTuning.priority) * 0.1f);
        params.separationWeight = std::max(0.0f, agentTuning.separationWeight * priorityScale);
        params.updateFlags = DT_CROWD_ANTICIPATE_TURNS | DT_CROWD_OBSTACLE_AVOIDANCE |
                             DT_CROWD_SEPARATION | DT_CROWD_OPTIMIZE_VIS | DT_CROWD_OPTIMIZE_TOPO;
        params.obstacleAvoidanceType = 0;
        params.queryFilterType = 0;
        params.userData = nullptr;
        const float start[3] = {position.x, position.y, position.z};
        const int index = crowd->addAgent(start, &params);
        if (index < 0) {
            return false;
        }
        crowdSlots[id] = CrowdSlot{index, false, {}};
        return true;
    }

    bool prepareCrowd(const std::uint64_t id, const NavAgent& component,
                      const NavAgentRuntimeState& state, const Vec3 position,
                      const AgentTuning& agentTuning) {
        if (!ensureCrowd() || !addCrowdAgent(id, position, component, agentTuning)) {
            return false;
        }
        CrowdSlot& slot = crowdSlots[id];
        dtCrowdAgent* agent = crowd->getEditableAgent(slot.index);
        if (agent == nullptr || !agent->active) {
            crowdSlots.erase(id);
            return false;
        }
        agent->npos[0] = position.x;
        agent->npos[1] = position.y;
        agent->npos[2] = position.z;
        if (!state.destinationSet) {
            (void)crowd->resetMoveTarget(slot.index);
            slot.targetRequested = false;
            return true;
        }
        if (slot.targetRequested && distanceXZ(slot.target, state.destination) <= 0.001f) {
            return true;
        }
        const NavQueryFilter filter = makeAgentFilter(component);
        std::uint64_t reference = 0;
        if (!navMesh.nearestPoly(state.destination, 2.0f, filter, reference)) {
            slot.targetRequested = false;
            return false;
        }
        const float target[3] = {state.destination.x, state.destination.y, state.destination.z};
        if (!crowd->requestMoveTarget(slot.index, static_cast<dtPolyRef>(reference), target)) {
            slot.targetRequested = false;
            return false;
        }
        slot.target = state.destination;
        slot.targetRequested = true;
        return true;
    }

    void applyCrowdVelocities() {
        if (crowd == nullptr) {
            return;
        }
        for (auto& [id, slot] : crowdSlots) {
            auto stateIt = states.find(id);
            if (stateIt == states.end()) {
                continue;
            }
            NavAgentRuntimeState& state = stateIt->second;
            const dtCrowdAgent* agent = crowd->getAgent(slot.index);
            if (agent == nullptr || !agent->active) {
                state.desiredVelocity = {};
                state.status = NavAgentStatus::Inactive;
                continue;
            }
            state.desiredVelocity = {agent->vel[0], 0.0f, agent->vel[2]};
            const bool moving = std::abs(agent->vel[0]) > 0.01f || std::abs(agent->vel[2]) > 0.01f;
            if (agent->targetState == DT_CROWDAGENT_TARGET_FAILED) {
                state.desiredVelocity = {};
                state.status = NavAgentStatus::PathFailed;
            } else if (agent->targetState == DT_CROWDAGENT_TARGET_REQUESTING ||
                       agent->targetState == DT_CROWDAGENT_TARGET_WAITING_FOR_QUEUE ||
                       agent->targetState == DT_CROWDAGENT_TARGET_WAITING_FOR_PATH) {
                state.desiredVelocity = {};
                state.status = NavAgentStatus::PathPending;
            } else if (agent->state == DT_CROWDAGENT_STATE_OFFMESH) {
                state.status = NavAgentStatus::Moving;
            } else {
                state.status = moving ? NavAgentStatus::Moving : NavAgentStatus::Idle;
            }
        }
    }

    void rebuildSeparationOrder(const std::vector<Snapshot>& snapshots) {
        separationOrder.resize(snapshots.size());
        maxSeparationRadius = 0.0f;
        for (std::size_t index = 0; index < snapshots.size(); ++index) {
            separationOrder[index] = index;
            maxSeparationRadius = std::max(maxSeparationRadius, snapshots[index].radius);
        }
        std::sort(separationOrder.begin(), separationOrder.end(),
                  [&snapshots](const std::size_t first, const std::size_t second) {
                      return snapshots[first].position.x < snapshots[second].position.x;
                  });
    }

    Vec3 separationSteering(const Snapshot& self, const std::vector<Snapshot>& snapshots) const {
        Vec3 result{};
        const float maxRange = (self.radius + maxSeparationRadius) * 1.5f;
        if (maxRange <= 0.0f || separationOrder.empty()) {
            return result;
        }
        const auto begin = std::lower_bound(
            separationOrder.begin(), separationOrder.end(), self.position.x - maxRange,
            [&snapshots](const std::size_t index, const float value) {
                return snapshots[index].position.x < value;
            });
        for (auto it = begin; it != separationOrder.end(); ++it) {
            const Snapshot& other = snapshots[*it];
            if (other.position.x > self.position.x + maxRange) {
                break;
            }
            if (other.id.value == self.id.value) {
                continue;
            }
            const float dx = self.position.x - other.position.x;
            const float dz = self.position.z - other.position.z;
            const float range = std::max(0.1f, (self.radius + other.radius) * 1.5f);
            const float distanceSquared = dx * dx + dz * dz;
            if (distanceSquared <= 0.0001f || distanceSquared >= range * range) {
                continue;
            }
            const float distance = std::sqrt(distanceSquared);
            const float priorityScale = other.priority > self.priority ? 1.5f : 0.5f;
            const float weight = (1.0f - distance / range) * self.separationWeight * priorityScale;
            result.x += dx / distance * weight;
            result.z += dz / distance * weight;
        }
        return result;
    }
    void applyMovement(World& world, const std::vector<Snapshot>& snapshots,
                       const float deltaSeconds) {
        for (const Snapshot& snapshot : snapshots) {
            const auto stateIt = states.find(snapshot.id.value);
            if (stateIt == states.end()) {
                continue;
            }
            const NavAgentRuntimeState& state = stateIt->second;
            if (auto* controller = world.registry().try_get<CharacterController>(snapshot.entity)) {
                controller->velocity.x = state.desiredVelocity.x;
                controller->velocity.z = state.desiredVelocity.z;
            } else if (directMovement && deltaSeconds > 0.0f &&
                       state.status == NavAgentStatus::Moving) {
                auto& transform = world.registry().get<LocalTransform>(snapshot.entity);
                transform.position.x += state.desiredVelocity.x * deltaSeconds;
                transform.position.z += state.desiredVelocity.z * deltaSeconds;
            }
        }
    }

    void clearCrowdTarget(const std::uint64_t id) {
        const auto found = crowdSlots.find(id);
        if (found == crowdSlots.end()) {
            return;
        }
        if (crowd != nullptr && found->second.index >= 0) {
            (void)crowd->resetMoveTarget(found->second.index);
        }
        found->second.targetRequested = false;
    }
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
    impl_->dirtyPaths.insert(agent.value);
    impl_->traversalNotified.erase(agent.value);
    impl_->clearCrowdTarget(agent.value);
}

void NavAgentSystem::clearDestination(const PersistentId agent) {
    if (!agent.valid()) {
        return;
    }
    impl_->removeCrowdAgent(agent.value);
    impl_->dirtyPaths.erase(agent.value);
    impl_->traversalNotified.erase(agent.value);
    impl_->states.erase(agent.value);
}

void NavAgentSystem::cancelPath(const PersistentId agent) {
    if (!agent.valid()) {
        return;
    }
    const auto found = impl_->states.find(agent.value);
    if (found == impl_->states.end()) {
        return;
    }
    found->second = {};
    found->second.status = NavAgentStatus::Idle;
    impl_->dirtyPaths.erase(agent.value);
    impl_->traversalNotified.erase(agent.value);
    impl_->removeCrowdAgent(agent.value);
}

void NavAgentSystem::setPathBudget(const std::uint32_t maxPathsPerFrame) noexcept {
    impl_->stats.pathBudget = maxPathsPerFrame;
}

void NavAgentSystem::setAreaCost(const std::uint32_t area, const float cost) noexcept {
    if (area >= impl_->areaCosts.size() || !std::isfinite(cost)) {
        return;
    }
    impl_->areaCosts[area] = std::max(0.01f, std::min(cost, 10.0f));
}

void NavAgentSystem::setAgentPriority(const PersistentId agent, const int priority) {
    if (!agent.valid()) {
        return;
    }
    impl_->tuning[agent.value].priority = priority;
    impl_->removeCrowdAgent(agent.value);
}

void NavAgentSystem::setAgentSeparationWeight(const PersistentId agent, const float weight) {
    if (!agent.valid()) {
        return;
    }
    impl_->tuning[agent.value].separationWeight =
        std::max(0.0f, std::min(std::isfinite(weight) ? weight : 1.0f, 10.0f));
    impl_->removeCrowdAgent(agent.value);
}

void NavAgentSystem::setDirectMovement(const bool enabled) noexcept {
    impl_->directMovement = enabled;
}

void NavAgentSystem::setTraversalCallback(NavTraversalCallback callback) {
    impl_->traversalCallback = std::move(callback);
}

bool NavAgentSystem::state(const PersistentId agent, NavAgentRuntimeState& out) const {
    const auto found = impl_->states.find(agent.value);
    if (found == impl_->states.end()) {
        return false;
    }
    out = found->second;
    return true;
}

const NavAgentSystemStats& NavAgentSystem::stats() const noexcept { return impl_->stats; }

void NavAgentSystem::update(World& world, const float deltaSeconds) {
    HBN_NAV_ZONE("nav/update");
    const auto started = std::chrono::steady_clock::now();
    impl_->stats.pathQueries = 0;
    impl_->stats.pendingPathRequests = 0;
    impl_->stats.crowdAgents = 0;
    if (!impl_->navMesh.ready()) {
        impl_->resetCrowd();
        for (auto& [key, state] : impl_->states) {
            state.status = NavAgentStatus::Inactive;
            state.desiredVelocity = {};
            state.path = {};
            state.pathIndex = 0;
            if (state.destinationSet) {
                impl_->dirtyPaths.insert(key);
            }
        }
        for (const entt::entity entity :
             world.registry().view<const NavAgent, CharacterController>()) {
            CharacterController& controller = world.registry().get<CharacterController>(entity);
            controller.velocity = {0.0f, controller.velocity.y, 0.0f};
        }
        impl_->stats.lastUpdateMs =
            std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started)
                .count();
        return;
    }

    auto view = world.registry().view<const NavAgent, LocalTransform>();
    std::vector<Impl::Snapshot>& snapshots = impl_->agentSnapshots;
    snapshots.clear();
    snapshots.reserve(world.registry().view<const NavAgent>().size());

    for (const entt::entity entity : view) {
        const PersistentId agentId = world.persistentId(entity);
        const NavAgent& agent = world.registry().get<NavAgent>(entity);
        const LocalTransform& transform = world.registry().get<LocalTransform>(entity);
        auto found = impl_->states.find(agentId.value);
        if (found == impl_->states.end() && !agent.destinationSet) {
            continue;
        }
        NavAgentRuntimeState& state = impl_->states[agentId.value];
        if (agent.destinationSet) {
            if (!state.destinationSet || !state.fromComponent ||
                distanceXZ(state.destination, agent.destination) > 0.001f) {
                state.destination = agent.destination;
                state.destinationSet = true;
                state.fromComponent = true;
                state.path = {};
                state.pathIndex = 0;
                state.status = NavAgentStatus::PathPending;
                impl_->dirtyPaths.insert(agentId.value);
                impl_->traversalNotified.erase(agentId.value);
                impl_->clearCrowdTarget(agentId.value);
            }
        } else if (state.fromComponent) {
            state.status = NavAgentStatus::Idle;
            state.desiredVelocity = {};
            state.destinationSet = false;
            state.fromComponent = false;
            state.path = {};
            impl_->dirtyPaths.erase(agentId.value);
            impl_->removeCrowdAgent(agentId.value);
            continue;
        }
        if (!state.destinationSet) {
            state.status = NavAgentStatus::Idle;
            state.desiredVelocity = {};
            continue;
        }
        if (!agent.enabled) {
            state.status = NavAgentStatus::Inactive;
            state.desiredVelocity = {};
            state.path = {};
            state.pathIndex = 0;
            continue;
        }
        if (agent.speed <= 0.0f) {
            state.status = NavAgentStatus::Idle;
            state.desiredVelocity = {};
            state.path = {};
            state.pathIndex = 0;
            continue;
        }
        const auto tuningIt = impl_->tuning.find(agentId.value);
        const Impl::AgentTuning& agentTuning =
            tuningIt != impl_->tuning.end() ? tuningIt->second : Impl::AgentTuning{};
        snapshots.push_back(Impl::Snapshot{entity, agentId, transform.position, agent.radius,
                                           agentTuning.priority, agentTuning.separationWeight,
                                           agent});
    }

    impl_->rebuildSeparationOrder(snapshots);
    std::uint32_t pathQueries = 0;
    const std::uint32_t pathBudget = impl_->stats.pathBudget;
    bool crowdNeedsUpdate = false;
    const auto pathFilter = [](const Impl& self, const NavAgent& agent) {
        return self.makeAgentFilter(agent);
    };

    for (const Impl::Snapshot& snapshot : snapshots) {
        NavAgentRuntimeState& state = impl_->states[snapshot.id.value];
        const NavAgent& agent = snapshot.agent;
        const Impl::AgentTuning& agentTuning = impl_->tuning.contains(snapshot.id.value)
                                                   ? impl_->tuning.at(snapshot.id.value)
                                                   : Impl::AgentTuning{};
        if (agent.avoidance == NavAgentAvoidance::Crowd && impl_->ensureCrowd() &&
            impl_->prepareCrowd(snapshot.id.value, agent, state, snapshot.position, agentTuning)) {
            crowdNeedsUpdate = true;
            if (state.destinationSet) {
                state.status = NavAgentStatus::PathPending;
            }
            continue;
        }

        if (state.path.points.size() < 2 || !state.path.complete) {
            if (!impl_->dirtyPaths.contains(snapshot.id.value)) {
                state.status = NavAgentStatus::PathFailed;
                state.desiredVelocity = {};
                continue;
            }
            if (pathQueries >= pathBudget) {
                state.status = NavAgentStatus::PathPending;
                state.desiredVelocity = {};
                continue;
            }
            ++pathQueries;
            NavPath path;
            std::string error;
            const NavQueryFilter filter = pathFilter(*impl_, agent);
            if (!impl_->navMesh.findPath(snapshot.position, state.destination, filter, path,
                                         &error) ||
                !path.complete || path.points.size() < 2) {
                state.path = {};
                state.pathIndex = 0;
                state.desiredVelocity = {};
                if (impl_->navMesh.tileState(state.destination) == NavTileState::Missing) {
                    state.status = NavAgentStatus::PathPending;
                } else {
                    state.status = NavAgentStatus::PathFailed;
                    impl_->dirtyPaths.erase(snapshot.id.value);
                }
                continue;
            }
            state.path = std::move(path);
            state.pathIndex = 0;
            state.status = NavAgentStatus::Moving;
            impl_->dirtyPaths.erase(snapshot.id.value);
            impl_->traversalNotified.erase(snapshot.id.value);
        }

        const float stopDistance = std::max(agent.stoppingDistance, 0.01f);
        while (state.pathIndex + 1 < state.path.points.size() &&
               distanceXZ(snapshot.position, state.path.points[state.pathIndex + 1]) <=
                   stopDistance) {
            ++state.pathIndex;
        }
        if (state.pathIndex + 1 >= state.path.points.size()) {
            state.status = NavAgentStatus::Idle;
            state.desiredVelocity = {};
            continue;
        }

        const Vec3 target = state.path.points[state.pathIndex + 1];
        const float dx = target.x - snapshot.position.x;
        const float dz = target.z - snapshot.position.z;
        const float length = std::sqrt(dx * dx + dz * dz);
        if (length <= 0.0001f) {
            ++state.pathIndex;
            continue;
        }
        Vec3 desired{dx / length * agent.speed, 0.0f, dz / length * agent.speed};
        if (agent.avoidance == NavAgentAvoidance::Steering) {
            const Vec3 separation = impl_->separationSteering(snapshot, snapshots);
            desired.x += separation.x * agent.speed;
            desired.z += separation.z * agent.speed;
            const float desiredLength = std::sqrt(desired.x * desired.x + desired.z * desired.z);
            if (desiredLength > agent.speed && desiredLength > 0.0001f) {
                desired.x = desired.x / desiredLength * agent.speed;
                desired.z = desired.z / desiredLength * agent.speed;
            }
        }
        state.desiredVelocity = desired;
        state.status = NavAgentStatus::Moving;
        const std::size_t nextPoint = state.pathIndex + 1;
        if (state.path.flags.size() == state.path.points.size() &&
            nextPoint < state.path.flags.size() &&
            (state.path.flags[nextPoint] & kNavPathOffMeshFlag) != 0 &&
            impl_->traversalNotified[snapshot.id.value] != nextPoint) {
            const NavTraversalKind kind =
                (state.path.flags[nextPoint] & kNavPathDoorFlag) != 0
                    ? NavTraversalKind::Door
                    : NavTraversalKind::Jump;
            impl_->traversalNotified[snapshot.id.value] = nextPoint;
            if (impl_->traversalCallback) {
                impl_->traversalCallback(snapshot.id, kind, snapshot.position, target);
            }
            world.events().enqueue(
                NavTraversalEvent{snapshot.id, kind, snapshot.position, target});
        }
    }

    if (crowdNeedsUpdate) {
        impl_->crowd->update(std::max(deltaSeconds, 0.0f), nullptr);
        impl_->applyCrowdVelocities();
    }
    impl_->stats.crowdAgents = static_cast<std::uint32_t>(impl_->crowdSlots.size());

    impl_->applyMovement(world, snapshots, deltaSeconds);
    impl_->stats.pathQueries = pathQueries;
    impl_->stats.pendingPathRequests = static_cast<std::uint32_t>(impl_->dirtyPaths.size());
    impl_->stats.lastUpdateMs =
        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started)
            .count();
}

void NavAgentSystem::reset() {
    impl_->states.clear();
    impl_->dirtyPaths.clear();
    impl_->traversalNotified.clear();
    impl_->tuning.clear();
    impl_->agentSnapshots.clear();
    impl_->resetCrowd();
    impl_->stats.pathQueries = 0;
    impl_->stats.pendingPathRequests = 0;
    impl_->stats.crowdAgents = 0;
    impl_->stats.lastUpdateMs = 0.0;
}

} // namespace hbn::nav
#include "scene_geometry.inc"

