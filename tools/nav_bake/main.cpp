#include <hbn/nav/nav.hpp>
#include <hbn/nav/scene_geometry.hpp>

#include <hbn/scene/components.hpp>
#include <hbn/scene/scene_loader.hpp>
#include <hbn/world/components.hpp>
#include <hbn/world/world.hpp>

#include <parcel/assets/asset_codec.hpp>
#include <parcel/assets/mesh_asset.hpp>
#include <parcel/assets/serializers.hpp>

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <memory>
#include <span>
#include <sstream>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace {

namespace fs = std::filesystem;

enum class GeometrySource { Render, Collision, Both };

struct Options {
    fs::path scene;
    fs::path meshDir;
    fs::path output;
    fs::path gridOutputDir;
    fs::path report;
    hbn::nav::NavMeshBuildSettings settings;
    GeometrySource source = GeometrySource::Render;
    bool demo = false;
    bool showHelp = false;
};

const char* geometrySourceName(const GeometrySource source) {
    switch (source) {
    case GeometrySource::Render:
        return "render";
    case GeometrySource::Collision:
        return "collision";
    case GeometrySource::Both:
        return "both";
    }
    return "render";
}

void printUsage() {
    std::cout << "usage: hbn_nav_bake --scene=<file.hbns> --mesh-dir=<dir> --output=<file.hbnnav>\n"
              << "       hbn_nav_bake --demo --output=<file.hbnnav>\n"
              << "options:\n"
              << "  --scene=<file>            engine scene (.hbns/.hbnscene)\n"
              << "  --mesh-dir=<dir>          directory with <guid>.prca MeshAssets\n"
              << "  --source=<kind>           render|collision|both (default render)\n"
              << "  --output=<file>           output .hbnnav (single tile)\n"
              << "  --grid-output-dir=<dir>   split into tile_<x>_<y>.hbnnav files\n"
              << "  --report=<file>           write a JSON bake report\n"
              << "  --agent-radius=<m>        default 0.4\n"
              << "  --agent-height=<m>        default 1.8\n"
              << "  --max-climb=<m>           default 0.4\n"
              << "  --max-slope=<deg>         default 45\n"
              << "  --cell-size=<m>           default 0.3\n"
              << "  --cell-height=<m>         default 0.2\n"
              << "  --tile-x=<int>            tile grid X (streaming cells)\n"
              << "  --tile-y=<int>            tile grid Y\n"
              << "  --tile-layer=<uint>       tile layer\n"
              << "  --grid-origin-x=<m>       tile grid origin X\n"
              << "  --grid-origin-z=<m>       tile grid origin Z\n"
              << "  --grid-tile-width=<m>     tile grid width\n"
              << "  --grid-tile-height=<m>    tile grid height\n"
              << "  --demo                    bake a flat 20x20 floor\n"
              << "  --help                    show this message\n";
}

bool parseFloat(const std::string_view text, float& out) {
    std::string value(text);
    if (value.empty()) {
        return false;
    }
    char* end = nullptr;
    const float parsed = std::strtof(value.c_str(), &end);
    if (end == value.c_str() || *end != '\0' || !std::isfinite(parsed)) {
        return false;
    }
    out = parsed;
    return true;
}

bool parseOptions(const int argc, char** argv, Options& options) {
    for (int index = 1; index < argc; ++index) {
        const std::string_view argument(argv[index]);
        if (argument == "--help" || argument == "-h") {
            options.showHelp = true;
            continue;
        }
        if (argument == "--demo") {
            options.demo = true;
            continue;
        }
        const std::size_t equals = argument.find('=');
        if (equals == std::string_view::npos) {
            std::cerr << "expected --key=value: " << argument << '\n';
            return false;
        }
        const std::string_view key = argument.substr(0, equals);
        const std::string_view value = argument.substr(equals + 1);
        if (key == "--scene") {
            options.scene = fs::path(std::string(value));
        } else if (key == "--mesh-dir") {
            options.meshDir = fs::path(std::string(value));
        } else if (key == "--source") {
            if (value == "render") {
                options.source = GeometrySource::Render;
            } else if (value == "collision") {
                options.source = GeometrySource::Collision;
            } else if (value == "both") {
                options.source = GeometrySource::Both;
            } else {
                std::cerr << "--source must be render, collision, or both\n";
                return false;
            }
        } else if (key == "--output") {
            options.output = fs::path(std::string(value));
        } else if (key == "--grid-output-dir") {
            options.gridOutputDir = fs::path(std::string(value));
        } else if (key == "--report") {
            options.report = fs::path(std::string(value));
        } else if (key == "--agent-radius") {
            if (!parseFloat(value, options.settings.agentRadius)) {
                return false;
            }
        } else if (key == "--agent-height") {
            if (!parseFloat(value, options.settings.agentHeight)) {
                return false;
            }
        } else if (key == "--max-climb") {
            if (!parseFloat(value, options.settings.maxClimb)) {
                return false;
            }
        } else if (key == "--max-slope") {
            if (!parseFloat(value, options.settings.maxSlopeDegrees)) {
                return false;
            }
        } else if (key == "--cell-size") {
            if (!parseFloat(value, options.settings.cellSize)) {
                return false;
            }
        } else if (key == "--tile-x") {
            options.settings.tileX = std::atoi(std::string(value).c_str());
        } else if (key == "--tile-y") {
            options.settings.tileY = std::atoi(std::string(value).c_str());
        } else if (key == "--grid-origin-x") {
            if (!parseFloat(value, options.settings.gridOriginX)) {
                return false;
            }
        } else if (key == "--grid-origin-z") {
            if (!parseFloat(value, options.settings.gridOriginZ)) {
                return false;
            }
        } else if (key == "--grid-tile-width") {
            if (!parseFloat(value, options.settings.gridTileWidth)) {
                return false;
            }
        } else if (key == "--grid-tile-height") {
            if (!parseFloat(value, options.settings.gridTileHeight)) {
                return false;
            }
        } else if (key == "--tile-layer") {
            const int layer = std::atoi(std::string(value).c_str());
            if (layer < 0) {
                std::cerr << "--tile-layer must be >= 0\n";
                return false;
            }
            options.settings.tileLayer = static_cast<unsigned>(layer);
        } else if (key == "--cell-height") {
            if (!parseFloat(value, options.settings.cellHeight)) {
                return false;
            }
        } else {
            std::cerr << "unknown option: " << key << '\n';
            return false;
        }
    }
    return true;
}

std::vector<std::byte> readFile(const fs::path& path, std::string& error) {
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    if (!file) {
        error = "failed to open " + path.string();
        return {};
    }
    const std::streamsize size = file.tellg();
    if (size < 0) {
        error = "failed to size " + path.string();
        return {};
    }
    std::vector<std::byte> bytes(static_cast<std::size_t>(size));
    file.seekg(0, std::ios::beg);
    if (size > 0) {
        file.read(reinterpret_cast<char*>(bytes.data()), size);
    }
    if (!file) {
        error = "failed to read " + path.string();
        return {};
    }
    return bytes;
}

bool writeFile(const fs::path& path, const std::span<const std::byte> bytes, std::string& error) {
    std::error_code fsError;
    if (!path.parent_path().empty()) {
        fs::create_directories(path.parent_path(), fsError);
    }
    if (fsError) {
        error = "failed to create output directory: " + fsError.message();
        return false;
    }
    std::ofstream file(path, std::ios::binary);
    if (!file) {
        error = "failed to write " + path.string();
        return false;
    }
    file.write(reinterpret_cast<const char*>(bytes.data()),
               static_cast<std::streamsize>(bytes.size()));
    if (!file) {
        error = "failed to write " + path.string();
        return false;
    }
    return true;
}

bool writeReport(const fs::path& path, const Options& options, const bool split,
                 const std::size_t tiles, const std::size_t polygons, const std::size_t bytes,
                 const std::uint64_t sourceHash, std::string& error) {
    if (path.empty()) {
        return true;
    }
    std::error_code fsError;
    if (!path.parent_path().empty()) {
        fs::create_directories(path.parent_path(), fsError);
    }
    if (fsError) {
        error = "failed to create report directory: " + fsError.message();
        return false;
    }
    std::ofstream file(path);
    if (!file) {
        error = "failed to write " + path.string();
        return false;
    }
    file << "{\n"
         << "  \"source\": \"" << geometrySourceName(options.source) << "\",\n"
         << "  \"split\": " << (split ? "true" : "false") << ",\n"
         << "  \"tiles\": " << tiles << ",\n"
         << "  \"polygons\": " << polygons << ",\n"
         << "  \"bytes\": " << bytes << ",\n"
         << "  \"sourceHash\": \"" << std::hex << std::setw(16) << std::setfill('0') << sourceHash
         << "\"\n"
         << "}\n";
    if (!file) {
        error = "failed to write " + path.string();
        return false;
    }
    return true;
}

hbn::Mat4 localMatrix(const hbn::LocalTransform& transform) {
    hbn::Quat rotation = transform.rotation;
    const float lengthSquared = rotation.x * rotation.x + rotation.y * rotation.y +
                                rotation.z * rotation.z + rotation.w * rotation.w;
    if (lengthSquared > 1.0e-12f) {
        const float inverseLength = 1.0f / std::sqrt(lengthSquared);
        rotation.x *= inverseLength;
        rotation.y *= inverseLength;
        rotation.z *= inverseLength;
        rotation.w *= inverseLength;
    } else {
        rotation = hbn::Quat::identity();
    }
    const float x = rotation.x;
    const float y = rotation.y;
    const float z = rotation.z;
    const float w = rotation.w;
    const float xx = x * x;
    const float yy = y * y;
    const float zz = z * z;
    const float xy = x * y;
    const float xz = x * z;
    const float yz = y * z;
    const float xw = x * w;
    const float yw = y * w;
    const float zw = z * w;

    hbn::Mat4 matrix = hbn::Mat4::identity();
    matrix.values[0] = (1.0f - 2.0f * (yy + zz)) * transform.scale.x;
    matrix.values[1] = (2.0f * (xy + zw)) * transform.scale.x;
    matrix.values[2] = (2.0f * (xz - yw)) * transform.scale.x;
    matrix.values[4] = (2.0f * (xy - zw)) * transform.scale.y;
    matrix.values[5] = (1.0f - 2.0f * (xx + zz)) * transform.scale.y;
    matrix.values[6] = (2.0f * (yz + xw)) * transform.scale.y;
    matrix.values[8] = (2.0f * (xz + yw)) * transform.scale.z;
    matrix.values[9] = (2.0f * (yz - xw)) * transform.scale.z;
    matrix.values[10] = (1.0f - 2.0f * (xx + yy)) * transform.scale.z;
    matrix.values[12] = transform.position.x;
    matrix.values[13] = transform.position.y;
    matrix.values[14] = transform.position.z;
    return matrix;
}

hbn::Mat4 multiply(const hbn::Mat4& first, const hbn::Mat4& second) {
    hbn::Mat4 result{};
    for (int column = 0; column < 4; ++column) {
        for (int row = 0; row < 4; ++row) {
            float sum = 0.0f;
            for (int k = 0; k < 4; ++k) {
                sum += first.values[k * 4 + row] * second.values[column * 4 + k];
            }
            result.values[column * 4 + row] = sum;
        }
    }
    return result;
}

hbn::Vec3 transformScenePoint(const hbn::Mat4& matrix, const hbn::Vec3& point) {
    return {matrix.values[0] * point.x + matrix.values[4] * point.y + matrix.values[8] * point.z +
                matrix.values[12],
            matrix.values[1] * point.x + matrix.values[5] * point.y + matrix.values[9] * point.z +
                matrix.values[13],
            matrix.values[2] * point.x + matrix.values[6] * point.y + matrix.values[10] * point.z +
                matrix.values[14]};
}

bool collectSceneGeometry(const Options& options, std::vector<float>& vertices,
                          std::vector<std::int32_t>& indices, std::string& error) {
    std::vector<std::byte> bytes = readFile(options.scene, error);
    if (bytes.empty()) {
        return false;
    }
    hbn::scene::SceneData document;
    if (!hbn::scene::SceneLoader::decode(bytes, document, &error)) {
        return false;
    }
    hbn::World world;
    hbn::scene::SceneLoader loader;
    if (!loader.instantiate(document, world, &error)) {
        return false;
    }

    std::unordered_map<entt::entity, std::vector<entt::entity>> children;
    std::vector<entt::entity> roots;
    for (const entt::entity entity : world.registry().view<const hbn::LocalTransform>()) {
        const hbn::Parent* parent = world.registry().try_get<hbn::Parent>(entity);
        if (parent != nullptr && parent->value != entt::null &&
            world.registry().valid(parent->value) &&
            world.registry().all_of<hbn::LocalTransform>(parent->value)) {
            children[parent->value].push_back(entity);
        } else {
            roots.push_back(entity);
        }
    }

    std::unordered_map<entt::entity, hbn::Mat4> matrices;
    std::vector<std::pair<entt::entity, hbn::Mat4>> stack;
    for (const entt::entity root : roots) {
        stack.emplace_back(root, hbn::Mat4::identity());
        while (!stack.empty()) {
            const auto [entity, parentWorld] = stack.back();
            stack.pop_back();
            const hbn::Mat4 worldMatrix = multiply(
                parentWorld, localMatrix(world.registry().get<hbn::LocalTransform>(entity)));
            matrices.emplace(entity, worldMatrix);
            const auto child = children.find(entity);
            if (child != children.end()) {
                for (const entt::entity childEntity : child->second) {
                    stack.emplace_back(childEntity, worldMatrix);
                }
            }
        }
    }

    const bool includeRender = options.source != GeometrySource::Collision;
    const bool includeCollision = options.source != GeometrySource::Render;

    if (includeRender) {
        parcel::assets::TypeRegistry registry;
        const auto registered = parcel::assets::RegisterStandardAssetSerializers(registry);
        if (!registered) {
            error = registered.GetError().ToString();
            return false;
        }
        std::unordered_map<std::string, std::shared_ptr<parcel::assets::MeshAsset>> meshes;
        for (const entt::entity entity :
             world.registry().view<const hbn::MeshRenderer, const hbn::LocalTransform>()) {
            const hbn::MeshRenderer& renderer = world.registry().get<hbn::MeshRenderer>(entity);
            if (!renderer.mesh.valid()) {
                continue;
            }
            const auto matrixIt = matrices.find(entity);
            if (matrixIt == matrices.end()) {
                continue;
            }
            const hbn::Mat4& worldMatrix = matrixIt->second;
            const std::string meshHex = renderer.mesh.toHex();
            auto cached = meshes.find(meshHex);
            if (cached == meshes.end()) {
                fs::path meshPath = options.meshDir / (meshHex + ".prca");
                std::error_code fsError;
                if (!fs::is_regular_file(meshPath, fsError)) {
                    meshPath = options.meshDir / "meshes" / (meshHex + ".prca");
                }
                std::vector<std::byte> meshBytes = readFile(meshPath, error);
                if (meshBytes.empty()) {
                    return false;
                }
                const auto decoded = parcel::assets::DecodeAssetBytes(meshBytes, registry);
                if (!decoded) {
                    error = decoded.GetError().ToString();
                    return false;
                }
                if (decoded.Value()->Type() != parcel::assets::kMeshAssetType) {
                    error = "not a MeshAsset: " + meshPath.string();
                    return false;
                }
                cached = meshes
                             .emplace(meshHex, std::static_pointer_cast<parcel::assets::MeshAsset>(
                                                   decoded.Value()))
                             .first;
            }
            const parcel::assets::MeshAsset& mesh = *cached->second;
            if (mesh.vertices.empty() || mesh.indices.empty()) {
                continue;
            }
            const std::uint32_t base = static_cast<std::uint32_t>(vertices.size() / 3);
            for (const parcel::assets::MeshVertex& vertex : mesh.vertices) {
                const hbn::Vec3 position =
                    transformScenePoint(worldMatrix, hbn::Vec3{vertex.position.x, vertex.position.y,
                                                               vertex.position.z});
                vertices.push_back(position.x);
                vertices.push_back(position.y);
                vertices.push_back(position.z);
            }
            for (const std::uint32_t index : mesh.indices) {
                if (index >= mesh.vertices.size()) {
                    error = "mesh index is out of range: " + meshHex;
                    return false;
                }
                indices.push_back(static_cast<std::int32_t>(base + index));
            }
        }
    }

    if (includeCollision) {
        std::vector<float> collisionVertices;
        std::vector<std::int32_t> collisionIndices;
        if (!hbn::nav::collectNavCollisionGeometry(world, {}, collisionVertices, collisionIndices,
                                                   &error)) {
            return false;
        }
        const std::uint32_t base = static_cast<std::uint32_t>(vertices.size() / 3);
        vertices.insert(vertices.end(), collisionVertices.begin(), collisionVertices.end());
        indices.reserve(indices.size() + collisionIndices.size());
        for (const std::int32_t index : collisionIndices) {
            indices.push_back(static_cast<std::int32_t>(base) + index);
        }
    }

    if (vertices.empty() || indices.empty()) {
        error = std::string("scene has no ") + geometrySourceName(options.source) +
                " geometry for navmesh baking";
        return false;
    }
    return true;
}

void collectDemoGeometry(std::vector<float>& vertices, std::vector<std::int32_t>& indices) {
    vertices = {-10.0f, 0.0f, -10.0f, 10.0f, 0.0f, -10.0f, 10.0f, 0.0f, 10.0f, -10.0f, 0.0f, 10.0f};
    indices = {0, 2, 1, 0, 3, 2};
}

} // namespace

int main(const int argc, char** argv) {
    Options options;
    if (!parseOptions(argc, argv, options)) {
        printUsage();
        return 1;
    }
    if (options.showHelp) {
        printUsage();
        return 0;
    }
    const bool splitGrid = !options.gridOutputDir.empty();
    if ((!splitGrid && options.output.empty()) || (!options.demo && options.scene.empty())) {
        printUsage();
        return 1;
    }
    if (splitGrid &&
        (options.settings.gridTileWidth <= 0.0f || options.settings.gridTileHeight <= 0.0f)) {
        std::cerr << "grid output requires --grid-tile-width and --grid-tile-height\n";
        return 1;
    }
    if (options.demo && options.source != GeometrySource::Render) {
        std::cerr << "--source requires --scene; --demo always uses render geometry\n";
        return 1;
    }

    std::vector<float> vertices;
    std::vector<std::int32_t> indices;
    std::string error;
    if (options.demo) {
        collectDemoGeometry(vertices, indices);
    } else if (!collectSceneGeometry(options, vertices, indices, error)) {
        std::cerr << "navmesh geometry collection failed: " << error << '\n';
        return 1;
    }

    if (splitGrid) {
        std::vector<hbn::nav::NavMeshBuildResult> tiles;
        if (!hbn::nav::buildNavMeshTiles(vertices, indices, options.settings, tiles, &error)) {
            std::cerr << "navmesh split bake failed: " << error << '\n';
            return 1;
        }
        std::size_t totalBytes = 0;
        std::size_t totalPolygons = 0;
        for (const hbn::nav::NavMeshBuildResult& tile : tiles) {
            std::ostringstream name;
            name << "tile_" << tile.tileX << '_' << tile.tileY;
            if (tile.tileLayer != 0) {
                name << '_' << tile.tileLayer;
            }
            name << ".hbnnav";
            const fs::path path = options.gridOutputDir / name.str();
            if (!writeFile(path, tile.bytes, error)) {
                std::cerr << "navmesh tile write failed: " << error << '\n';
                return 1;
            }
            totalBytes += tile.bytes.size();
            totalPolygons += tile.polygonCount;
        }
        if (!writeReport(options.report, options, true, tiles.size(), totalPolygons, totalBytes,
                         tiles.front().sourceHash, error)) {
            std::cerr << "navmesh report write failed: " << error << '\n';
            return 1;
        }
        std::cout << "wrote " << tiles.size() << " tiles to " << options.gridOutputDir.string()
                  << " bytes=" << totalBytes << " sourceHash=" << std::hex
                  << tiles.front().sourceHash << std::dec << '\n';
        return 0;
    }

    hbn::nav::NavMeshBuildResult result;
    if (!hbn::nav::buildNavMesh(vertices, indices, options.settings, result, &error)) {
        std::cerr << "navmesh bake failed: " << error << '\n';
        return 1;
    }
    if (!writeFile(options.output, result.bytes, error)) {
        std::cerr << "navmesh write failed: " << error << '\n';
        return 1;
    }
    if (!writeReport(options.report, options, false, 1, result.polygonCount, result.bytes.size(),
                     result.sourceHash, error)) {
        std::cerr << "navmesh report write failed: " << error << '\n';
        return 1;
    }

    std::cout << "wrote " << options.output.string() << " polygons=" << result.polygonCount
              << " bytes=" << result.bytes.size() << " sourceHash=" << std::hex << result.sourceHash
              << std::dec << '\n';
    return 0;
}
