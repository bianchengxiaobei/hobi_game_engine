#include <hbn/physics/convex_decomposition.hpp>

#include <hbn/world/world.hpp>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <fstream>
#include <iomanip>
#include <iterator>
#include <limits>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

namespace hbn::physics {
namespace {

constexpr std::uint64_t kSidecarVersion = 1;
constexpr std::uint64_t kHashOffset = 14695981039346656037ULL;
constexpr std::uint64_t kHashPrime = 1099511628211ULL;

bool fail(std::string* error, std::string message) {
    if (error != nullptr) {
        *error = std::move(message);
    }
    return false;
}

bool finite(const Vec3 value) {
    return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z);
}

bool nonCoplanar(const std::vector<Vec3>& points) {
    if (points.size() < 4) {
        return false;
    }
    const Vec3 origin = points.front();
    float extent = 0.0F;
    for (const Vec3 point : points) {
        extent = std::max({extent, std::abs(point.x - origin.x), std::abs(point.y - origin.y),
                           std::abs(point.z - origin.z)});
    }
    if (!(extent > 0.0F)) {
        return false;
    }
    const float epsilon = std::max(extent * 1.0e-5F, 1.0e-6F);
    Vec3 edge{};
    bool foundEdge = false;
    for (std::size_t index = 1; index < points.size(); ++index) {
        edge = Vec3{points[index].x - origin.x, points[index].y - origin.y,
                    points[index].z - origin.z};
        if (edge.x * edge.x + edge.y * edge.y + edge.z * edge.z > epsilon * epsilon) {
            foundEdge = true;
            break;
        }
    }
    if (!foundEdge) {
        return false;
    }
    Vec3 normal{};
    bool foundNormal = false;
    for (std::size_t index = 1; index < points.size(); ++index) {
        const Vec3 delta{points[index].x - origin.x, points[index].y - origin.y,
                         points[index].z - origin.z};
        normal = Vec3{edge.y * delta.z - edge.z * delta.y, edge.z * delta.x - edge.x * delta.z,
                      edge.x * delta.y - edge.y * delta.x};
        const float lengthSquared = normal.x * normal.x + normal.y * normal.y + normal.z * normal.z;
        if (lengthSquared > epsilon * epsilon * epsilon) {
            foundNormal = true;
            break;
        }
    }
    if (!foundNormal) {
        return false;
    }
    const float normalLength =
        std::sqrt(normal.x * normal.x + normal.y * normal.y + normal.z * normal.z);
    for (const Vec3 point : points) {
        const float distance =
            std::abs(normal.x * (point.x - origin.x) + normal.y * (point.y - origin.y) +
                     normal.z * (point.z - origin.z)) /
            normalLength;
        if (distance > epsilon) {
            return true;
        }
    }
    return false;
}

Vec3 centroidOf(const std::vector<Vec3>& points) {
    Vec3 center{};
    for (const Vec3 point : points) {
        center.x += point.x;
        center.y += point.y;
        center.z += point.z;
    }
    if (!points.empty()) {
        const float inverse = 1.0F / static_cast<float>(points.size());
        center.x *= inverse;
        center.y *= inverse;
        center.z *= inverse;
    }
    return center;
}

std::vector<Vec3> limitPoints(const std::vector<Vec3>& points, const std::uint32_t maximum) {
    if (points.size() <= maximum) {
        return points;
    }
    const Vec3 center = centroidOf(points);
    std::vector<Vec3> selected = points;
    std::sort(selected.begin(), selected.end(), [center](const Vec3 lhs, const Vec3 rhs) {
        const Vec3 lhsDelta{lhs.x - center.x, lhs.y - center.y, lhs.z - center.z};
        const Vec3 rhsDelta{rhs.x - center.x, rhs.y - center.y, rhs.z - center.z};
        const float lhsDistance =
            lhsDelta.x * lhsDelta.x + lhsDelta.y * lhsDelta.y + lhsDelta.z * lhsDelta.z;
        const float rhsDistance =
            rhsDelta.x * rhsDelta.x + rhsDelta.y * rhsDelta.y + rhsDelta.z * rhsDelta.z;
        if (lhsDistance != rhsDistance) {
            return lhsDistance > rhsDistance;
        }
        if (lhs.x != rhs.x) {
            return lhs.x < rhs.x;
        }
        if (lhs.y != rhs.y) {
            return lhs.y < rhs.y;
        }
        return lhs.z < rhs.z;
    });
    selected.resize(maximum);
    return selected;
}

std::size_t dominantAxis(const std::vector<Vec3>& points) {
    Vec3 minimum = points.front();
    Vec3 maximum = points.front();
    for (const Vec3 point : points) {
        minimum.x = std::min(minimum.x, point.x);
        minimum.y = std::min(minimum.y, point.y);
        minimum.z = std::min(minimum.z, point.z);
        maximum.x = std::max(maximum.x, point.x);
        maximum.y = std::max(maximum.y, point.y);
        maximum.z = std::max(maximum.z, point.z);
    }
    const Vec3 extent{maximum.x - minimum.x, maximum.y - minimum.y, maximum.z - minimum.z};
    if (extent.y > extent.x && extent.y >= extent.z) {
        return 1;
    }
    if (extent.z > extent.x && extent.z > extent.y) {
        return 2;
    }
    return 0;
}

float axisValue(const Vec3 point, const std::size_t axis) {
    return axis == 0 ? point.x : (axis == 1 ? point.y : point.z);
}

void hashBytes(std::uint64_t& hash, const void* data, const std::size_t size) {
    const auto* bytes = static_cast<const unsigned char*>(data);
    for (std::size_t index = 0; index < size; ++index) {
        hash ^= bytes[index];
        hash *= kHashPrime;
    }
}

void hashFloat(std::uint64_t& hash, const float value) { hashBytes(hash, &value, sizeof(value)); }

void hashU32(std::uint64_t& hash, const std::uint32_t value) {
    hashBytes(hash, &value, sizeof(value));
}

void hashU64(std::uint64_t& hash, const std::uint64_t value) {
    hashBytes(hash, &value, sizeof(value));
}

bool settingsEqual(const ConvexDecompositionSettings& lhs, const ConvexDecompositionSettings& rhs) {
    return lhs.maxParts == rhs.maxParts && lhs.maxVerticesPerPart == rhs.maxVerticesPerPart &&
           std::abs(lhs.quality - rhs.quality) <= 1.0e-6F;
}

bool validSettings(const ConvexDecompositionSettings& settings, std::string* error) {
    if (settings.maxParts == 0 || settings.maxParts > kMaxCompoundParts) {
        return fail(error, "convex decomposition max parts is out of range");
    }
    if (settings.maxVerticesPerPart < 4 || settings.maxVerticesPerPart > kMaxCompoundPartVertices) {
        return fail(error, "convex decomposition max vertices is out of range");
    }
    if (!std::isfinite(settings.quality) || settings.quality < 0.0F || settings.quality > 1.0F) {
        return fail(error, "convex decomposition quality is out of range");
    }
    return true;
}

std::uint32_t targetPartCount(const ConvexDecompositionSettings& settings) {
    if (settings.maxParts <= 1) {
        return 1;
    }
    const float scaled = static_cast<float>(settings.maxParts - 1) * settings.quality;
    const auto extra = static_cast<std::uint32_t>(std::lround(scaled));
    return std::min(settings.maxParts, 1U + extra);
}

bool readSettings(std::istringstream& stream, ConvexDecompositionSettings& settings) {
    return static_cast<bool>(stream >> settings.maxParts >> settings.maxVerticesPerPart >>
                             settings.quality);
}

} // namespace

std::uint64_t hashConvexMesh(const std::span<const Vec3> vertices,
                             const std::span<const std::uint32_t> indices) noexcept {
    std::uint64_t hash = kHashOffset;
    hashU64(hash, static_cast<std::uint64_t>(vertices.size()));
    for (const Vec3 vertex : vertices) {
        hashFloat(hash, vertex.x);
        hashFloat(hash, vertex.y);
        hashFloat(hash, vertex.z);
    }
    hashU64(hash, static_cast<std::uint64_t>(indices.size()));
    for (const std::uint32_t index : indices) {
        hashU32(hash, index);
    }
    return hash;
}

bool decomposeConvexMesh(const std::span<const Vec3> vertices,
                         const std::span<const std::uint32_t> indices,
                         const ConvexDecompositionSettings& settings,
                         ConvexDecomposition& decomposition, std::string* error) {
    if (!validSettings(settings, error)) {
        return false;
    }
    if (vertices.size() < 4) {
        return fail(error, "convex decomposition needs at least four vertices");
    }
    for (const Vec3 vertex : vertices) {
        if (!finite(vertex)) {
            return fail(error, "convex decomposition source contains a non-finite vertex");
        }
    }
    if (!indices.empty()) {
        if (indices.size() % 3 != 0) {
            return fail(error, "convex decomposition source index count is invalid");
        }
        for (const std::uint32_t index : indices) {
            if (index >= vertices.size()) {
                return fail(error, "convex decomposition source index is out of range");
            }
        }
    }

    decomposition = {};
    decomposition.sourceHash = hashConvexMesh(vertices, indices);
    decomposition.settings = settings;
    const std::uint32_t target = targetPartCount(settings);
    std::vector<std::vector<Vec3>> clusters;
    clusters.push_back(std::vector<Vec3>(vertices.begin(), vertices.end()));

    while (clusters.size() < target) {
        std::size_t best = clusters.size();
        float bestExtent = 0.0F;
        for (std::size_t index = 0; index < clusters.size(); ++index) {
            if (clusters[index].size() < 8) {
                continue;
            }
            const std::size_t axis = dominantAxis(clusters[index]);
            Vec3 minimum = clusters[index].front();
            Vec3 maximum = clusters[index].front();
            for (const Vec3 point : clusters[index]) {
                const float value = axisValue(point, axis);
                minimum.x = std::min(minimum.x, value);
                maximum.x = std::max(maximum.x, value);
            }
            const float extent = maximum.x - minimum.x;
            if (best == clusters.size() || extent > bestExtent) {
                best = index;
                bestExtent = extent;
            }
        }
        if (best == clusters.size()) {
            break;
        }

        std::vector<Vec3> points = std::move(clusters[best]);
        clusters.erase(clusters.begin() + static_cast<std::ptrdiff_t>(best));
        const std::size_t axis = dominantAxis(points);
        std::stable_sort(points.begin(), points.end(), [axis](const Vec3 lhs, const Vec3 rhs) {
            return axisValue(lhs, axis) < axisValue(rhs, axis);
        });
        std::size_t split = points.size() / 2;
        split = std::max<std::size_t>(split, 4);
        if (points.size() - split < 4) {
            split = points.size() - 4;
        }
        if (split < 4 || points.size() - split < 4) {
            clusters.push_back(std::move(points));
            break;
        }
        std::vector<Vec3> left(points.begin(), points.begin() + static_cast<std::ptrdiff_t>(split));
        std::vector<Vec3> right(points.begin() + static_cast<std::ptrdiff_t>(split), points.end());
        clusters.push_back(std::move(left));
        clusters.push_back(std::move(right));
    }

    const auto appendPart = [&decomposition, &settings](const std::vector<Vec3>& cluster) {
        if (cluster.size() < 4 || decomposition.parts.size() >= settings.maxParts) {
            return;
        }
        const std::vector<Vec3> selected = limitPoints(cluster, settings.maxVerticesPerPart);
        if (selected.size() < 4 || !nonCoplanar(selected)) {
            return;
        }
        const Vec3 center = centroidOf(selected);
        Vec3 minimum = selected.front();
        Vec3 maximum = selected.front();
        CompoundPart part;
        part.shape = CompoundPartShape::ConvexHull;
        part.center = center;
        part.rotation = Quat::identity();
        part.vertices.reserve(selected.size());
        for (const Vec3 point : selected) {
            const Vec3 local{point.x - center.x, point.y - center.y, point.z - center.z};
            minimum.x = std::min(minimum.x, local.x);
            minimum.y = std::min(minimum.y, local.y);
            minimum.z = std::min(minimum.z, local.z);
            maximum.x = std::max(maximum.x, local.x);
            maximum.y = std::max(maximum.y, local.y);
            maximum.z = std::max(maximum.z, local.z);
            part.vertices.push_back(local);
        }
        part.size = {maximum.x - minimum.x, maximum.y - minimum.y, maximum.z - minimum.z};
        decomposition.parts.push_back(std::move(part));
    };

    for (const std::vector<Vec3>& cluster : clusters) {
        appendPart(cluster);
    }
    if (decomposition.parts.empty()) {
        appendPart(std::vector<Vec3>(vertices.begin(), vertices.end()));
    }
    if (decomposition.parts.empty()) {
        return fail(error, "convex decomposition produced no non-degenerate parts");
    }
    if (decomposition.parts.size() > settings.maxParts) {
        return fail(error, "convex decomposition exceeded the part budget");
    }
    return true;
}

std::string encodeConvexDecompositionSidecar(const ConvexDecomposition& decomposition) {
    std::ostringstream stream;
    stream << std::setprecision(std::numeric_limits<float>::max_digits10);
    stream << "hbnconvex " << kSidecarVersion << "\n";
    stream << "source " << decomposition.sourceHash << "\n";
    stream << "settings " << decomposition.settings.maxParts << " "
           << decomposition.settings.maxVerticesPerPart << " " << decomposition.settings.quality
           << "\n";
    stream << "parts " << decomposition.parts.size() << "\n";
    for (const CompoundPart& part : decomposition.parts) {
        stream << "part " << part.vertices.size() << " " << part.center.x << " " << part.center.y
               << " " << part.center.z << " " << part.rotation.x << " " << part.rotation.y << " "
               << part.rotation.z << " " << part.rotation.w << " " << part.size.x << " "
               << part.size.y << " " << part.size.z << "\n";
        for (const Vec3 vertex : part.vertices) {
            stream << "v " << vertex.x << " " << vertex.y << " " << vertex.z << "\n";
        }
    }
    return stream.str();
}

bool decodeConvexDecompositionSidecar(std::string_view text,
                                      const ConvexDecompositionSettings& expectedSettings,
                                      const std::uint64_t expectedSourceHash,
                                      ConvexDecomposition& decomposition, std::string* error) {
    if (!validSettings(expectedSettings, error)) {
        return false;
    }
    std::istringstream stream{std::string(text)};
    std::string magic;
    std::uint64_t version = 0;
    if (!(stream >> magic >> version) || magic != "hbnconvex" || version != kSidecarVersion) {
        return fail(error, "convex decomposition sidecar header is invalid");
    }
    std::string sourceLabel;
    std::uint64_t sourceHash = 0;
    if (!(stream >> sourceLabel >> sourceHash) || sourceLabel != "source") {
        return fail(error, "convex decomposition sidecar source is invalid");
    }
    std::string settingsLabel;
    ConvexDecompositionSettings settings;
    if (!(stream >> settingsLabel) || settingsLabel != "settings" ||
        !readSettings(stream, settings)) {
        return fail(error, "convex decomposition sidecar settings are invalid");
    }
    if (!settingsEqual(settings, expectedSettings)) {
        return fail(error, "convex decomposition sidecar settings changed");
    }
    if (sourceHash != expectedSourceHash) {
        return fail(error, "convex decomposition sidecar is stale");
    }
    std::string partsLabel;
    std::size_t partCount = 0;
    if (!(stream >> partsLabel >> partCount) || partsLabel != "parts" || partCount == 0 ||
        partCount > kMaxCompoundParts) {
        return fail(error, "convex decomposition sidecar parts are invalid");
    }

    ConvexDecomposition decoded;
    decoded.sourceHash = sourceHash;
    decoded.settings = settings;
    decoded.parts.reserve(partCount);
    for (std::size_t index = 0; index < partCount; ++index) {
        std::string partLabel;
        std::size_t vertexCount = 0;
        CompoundPart part;
        if (!(stream >> partLabel >> vertexCount) || partLabel != "part" || vertexCount < 4 ||
            vertexCount > kMaxCompoundPartVertices) {
            return fail(error, "convex decomposition sidecar part is invalid");
        }
        if (!(stream >> part.center.x >> part.center.y >> part.center.z >> part.rotation.x >>
              part.rotation.y >> part.rotation.z >> part.rotation.w >> part.size.x >> part.size.y >>
              part.size.z)) {
            return fail(error, "convex decomposition sidecar part transform is invalid");
        }
        if (!finite(part.center) || !finite(part.size) || !std::isfinite(part.rotation.x) ||
            !std::isfinite(part.rotation.y) || !std::isfinite(part.rotation.z) ||
            !std::isfinite(part.rotation.w)) {
            return fail(error, "convex decomposition sidecar part has a non-finite value");
        }
        part.shape = CompoundPartShape::ConvexHull;
        part.vertices.reserve(vertexCount);
        for (std::size_t vertex = 0; vertex < vertexCount; ++vertex) {
            std::string vertexLabel;
            Vec3 point;
            if (!(stream >> vertexLabel >> point.x >> point.y >> point.z) || vertexLabel != "v" ||
                !finite(point)) {
                return fail(error, "convex decomposition sidecar vertex is invalid");
            }
            part.vertices.push_back(point);
        }
        if (!nonCoplanar(part.vertices)) {
            return fail(error, "convex decomposition sidecar part is degenerate");
        }
        decoded.parts.push_back(std::move(part));
    }
    std::string trailing;
    if (stream >> trailing) {
        return fail(error, "convex decomposition sidecar has trailing data");
    }
    decomposition = std::move(decoded);
    return true;
}

bool loadConvexDecompositionSidecar(const std::filesystem::path& path,
                                    const ConvexDecompositionSettings& expectedSettings,
                                    const std::uint64_t expectedSourceHash,
                                    ConvexDecomposition& decomposition, std::string* error) {
    std::ifstream stream(path, std::ios::binary);
    if (!stream) {
        return fail(error, "convex decomposition sidecar cannot be opened");
    }
    const std::string text{std::istreambuf_iterator<char>(stream),
                           std::istreambuf_iterator<char>()};
    return decodeConvexDecompositionSidecar(text, expectedSettings, expectedSourceHash,
                                            decomposition, error);
}

bool applyConvexDecomposition(World& world, const PersistentId target,
                              const ConvexDecomposition& decomposition, std::string* error) {
    if (!target.valid()) {
        return fail(error, "convex decomposition target is invalid");
    }
    const entt::entity entity = world.lookup(target);
    if (entity == entt::null) {
        return fail(error, "convex decomposition target is not in the world");
    }
    if (decomposition.parts.empty() || decomposition.parts.size() > kMaxCompoundParts) {
        return fail(error, "convex decomposition part count is invalid");
    }
    for (const CompoundPart& part : decomposition.parts) {
        if (part.shape != CompoundPartShape::ConvexHull || part.vertices.size() < 4 ||
            part.vertices.size() > kMaxCompoundPartVertices || !finite(part.center) ||
            !finite(part.size) || !std::isfinite(part.rotation.x) ||
            !std::isfinite(part.rotation.y) || !std::isfinite(part.rotation.z) ||
            !std::isfinite(part.rotation.w)) {
            return fail(error, "convex decomposition part is invalid");
        }
        for (const Vec3 vertex : part.vertices) {
            if (!finite(vertex)) {
                return fail(error, "convex decomposition part has a non-finite vertex");
            }
        }
    }

    World* worldPointer = &world;
    const std::vector<CompoundPart> parts = decomposition.parts;
    world.commands().withComponent(entity, [worldPointer, parts](const entt::entity destination) {
        auto& registry = worldPointer->registry();
        CompoundCollider component;
        if (const auto* existingCompound = registry.try_get<CompoundCollider>(destination)) {
            component = *existingCompound;
        } else if (const auto* existingCollider = registry.try_get<Collider>(destination)) {
            component.trigger = existingCollider->trigger;
            component.friction = existingCollider->friction;
            component.restitution = existingCollider->restitution;
            component.layer = existingCollider->layer;
            component.mask = existingCollider->mask;
        }
        component.parts = parts;
        ++component.revision;
        registry.remove<Collider>(destination);
        registry.remove<MeshCollisionSettings>(destination);
        registry.emplace_or_replace<CompoundCollider>(destination, std::move(component));
    });
    return true;
}

bool applyConvexDecompositionSidecar(World& world, const PersistentId target,
                                     const std::filesystem::path& path,
                                     const ConvexDecompositionSettings& settings,
                                     std::string* error) {
    const entt::entity entity = world.lookup(target);
    if (entity == entt::null) {
        return fail(error, "convex decomposition target is not in the world");
    }
    const auto* mesh = world.registry().try_get<MeshCollision>(entity);
    if (mesh == nullptr) {
        return fail(error, "convex decomposition target has no MeshCollision");
    }
    const std::uint64_t sourceHash = hashConvexMesh(mesh->vertices, mesh->indices);
    ConvexDecomposition decomposition;
    if (!loadConvexDecompositionSidecar(path, settings, sourceHash, decomposition, error)) {
        return false;
    }
    return applyConvexDecomposition(world, target, decomposition, error);
}

} // namespace hbn::physics
