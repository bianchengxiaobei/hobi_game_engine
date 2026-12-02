#include <array>
#include <cerrno>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <unordered_map>
#include <vector>

#include <hbn/scene/scene_loader.hpp>
#include <hbn/scene/scene_writer.hpp>
#include <hbn/streaming/world_bake.hpp>
#include <hbn/world/components.hpp>
#include <hbn/world/world.hpp>

#if defined(HBN_WORLD_BAKE_HAS_PARCEL)
#include <parcel/assets/asset_codec.hpp>
#include <parcel/assets/mesh_asset.hpp>
#include <parcel/assets/raw_file_asset.hpp>
#include <parcel/assets/serializers.hpp>
#include <parcel/core/guid.hpp>
#include <parcel/core/hash.hpp>
#include <parcel/pack/pack.hpp>
#endif

namespace {

namespace fs = std::filesystem;

#if defined(HBN_WORLD_BAKE_HAS_PARCEL)
std::string cellAssetAddress(std::string_view prefix, std::string_view cellId) {
    const parcel::core::Hash256 hash =
        parcel::core::Sha256("hbn.world.cell:" + std::string(cellId));
    std::array<std::byte, 16> bytes{};
    for (std::size_t index = 0; index < bytes.size(); ++index) {
        bytes[index] = static_cast<std::byte>(hash.bytes[index]);
    }
    const std::string guid =
        parcel::core::Guid128::FromBytes(std::span<const std::byte, 16>(bytes)).ToHex();
    std::string address(prefix);
    if (!address.empty() && address.back() != '/' && address.back() != '\\') {
        address.push_back('/');
    }
    address += guid;
    address += ".prca";
    return address;
}

std::string cellMetadataAddress(std::string_view prefix, std::string_view cellId) {
    const parcel::core::Hash256 hash =
        parcel::core::Sha256("hbn.world.cellmeta:" + std::string(cellId));
    std::array<std::byte, 16> bytes{};
    for (std::size_t index = 0; index < bytes.size(); ++index) {
        bytes[index] = static_cast<std::byte>(hash.bytes[index]);
    }
    const std::string guid =
        parcel::core::Guid128::FromBytes(std::span<const std::byte, 16>(bytes)).ToHex();
    std::string address(prefix);
    if (!address.empty() && address.back() != '/' && address.back() != '\\') {
        address.push_back('/');
    }
    address += "meta/";
    address += guid;
    address += ".prca";
    return address;
}

std::string cellHlodAddress(std::string_view prefix, std::string_view cellId) {
    const parcel::core::Hash256 hash =
        parcel::core::Sha256("hbn.world.hlod:" + std::string(cellId));
    std::array<std::byte, 16> bytes{};
    for (std::size_t index = 0; index < bytes.size(); ++index) {
        bytes[index] = static_cast<std::byte>(hash.bytes[index]);
    }
    const std::string guid =
        parcel::core::Guid128::FromBytes(std::span<const std::byte, 16>(bytes)).ToHex();
    std::string address(prefix);
    if (!address.empty() && address.back() != '/' && address.back() != '\\') {
        address.push_back('/');
    }
    address += "hlod/";
    address += guid;
    address += ".prca";
    return address;
}

bool encodeRawAsset(std::span<const std::byte> data, std::string_view name,
                    std::vector<std::byte>& out, std::string& error) {
    parcel::assets::TypeRegistry registry;
    const auto registered = parcel::assets::RegisterStandardAssetSerializers(registry);
    if (!registered) {
        error = registered.GetError().ToString();
        return false;
    }
    parcel::assets::RawFileAsset asset;
    asset.name = std::string(name);
    asset.data.assign(data.begin(), data.end());
    auto encoded = parcel::assets::EncodeAssetBytes(asset, registry);
    if (!encoded) {
        error = encoded.GetError().ToString();
        return false;
    }
    out = std::move(encoded).Value();
    return true;
}
#endif

struct Options {
    fs::path scene;
    fs::path output;
    std::string name = "world";
    std::string prefix = "world";
    float cellSize = 128.0f;
    float cellHeight = 512.0f;
    float terrainChunkSize = 64.0f;
    float originX = 0.0f;
    float originY = 0.0f;
    float originZ = 0.0f;
    std::uint32_t gridX = 32;
    std::uint32_t gridZ = 32;
    hbn::streaming::WorldStreamingSettings streaming;
    hbn::streaming::CrossCellReferencePolicy crossCellReferences =
        hbn::streaming::CrossCellReferencePolicy::AlwaysLoaded;
    std::uint32_t unassignedCell = 0;
    std::uint32_t maxEntitiesPerCell = 0;
    std::string package;
    std::string packageVersion = "1.0.0";
    fs::path packageOutput;
    bool demo = false;
    bool manifestCache = false;
    bool hlod = false;
    fs::path hlodMeshDir;
    bool showHelp = false;
};

void printUsage() {
    std::cout
        << "usage: hbn_world_bake --partition --scene=<file.hbns> --output=<dir> [options]\n"
        << "       hbn_world_bake --demo --output=<dir> [options]\n"
        << "options:\n"
        << "  --name=<name>             world name (default: world)\n"
        << "  --prefix=<address>        cell scene address prefix (default: world)\n"
        << "  --cell-size=<meters>      cell size (default: 128)\n"
        << "  --grid=<x>,<z>            grid dimensions (default: 32,32)\n"
        << "  --origin=<x>,<y>,<z>      world origin (default: 0,0,0)\n"
        << "  --cell-height=<meters>    manifest bounds height (default: 512)\n"
        << "  --terrain-chunk=<meters>  manifest terrain chunk size (default: 64)\n"
        << "  --load-radius=<cells>     streaming load radius (default: 2)\n"
        << "  --unload-radius=<cells>   streaming unload radius (default: 3)\n"
        << "  --max-active=<count>      streaming max active cells (default: 49)\n"
        << "  --cross-cell=<policy>     always-loaded (default) or error\n"
        << "  --unassigned-cell=<slot>  assign roots outside the grid (default: error)\n"
        << "  --max-entities-per-cell=<n> report cells above this entity count "
           "(default: streaming.maxInstancesPerFrame)\n"
        << "  --package=<name>          additionally pack cell scenes as a Parcel package\n"
        << "  --package-version=<ver>   package version (default: 1.0.0)\n"
        << "  --package-output=<dir>    package output root (default: <output>/package)\n"
        << "  --manifest-cache          write <name>.hbnworldc binary manifest cache\n"
        << "  --hlod                    write .hbnhlod per cell (bounds proxy by default)\n"
        << "  --hlod-mesh-dir=<dir>     merge static MeshRenderer mesh .prca files from dir\n"
        << "  --demo                    generate one transform entity per grid cell\n"
        << "  --help                    show this message\n";
}

bool parseFloat(std::string_view text, float& out) {
    const std::string value(text);
    if (value.empty()) {
        return false;
    }
    errno = 0;
    char* end = nullptr;
    const float parsed = std::strtof(value.c_str(), &end);
    if (errno == ERANGE || end == value.c_str() || *end != '\0' || !std::isfinite(parsed)) {
        return false;
    }
    out = parsed;
    return true;
}

bool parseUInt(std::string_view text, std::uint32_t& out) {
    const std::string value(text);
    if (value.empty() || value.front() == '-') {
        return false;
    }
    errno = 0;
    char* end = nullptr;
    const unsigned long parsed = std::strtoul(value.c_str(), &end, 10);
    if (errno == ERANGE || end == value.c_str() || *end != '\0' || parsed > 0xffffffffUL) {
        return false;
    }
    out = static_cast<std::uint32_t>(parsed);
    return true;
}

bool splitValues(std::string_view text, float* values, std::size_t count) {
    std::size_t start = 0;
    for (std::size_t index = 0; index < count; ++index) {
        const std::size_t comma = text.find(',', start);
        const bool last = index + 1 == count;
        if ((last && comma != std::string_view::npos) ||
            (!last && comma == std::string_view::npos)) {
            return false;
        }
        const std::string_view part =
            last ? text.substr(start) : text.substr(start, comma - start);
        if (!parseFloat(part, values[index])) {
            return false;
        }
        start = comma + 1;
    }
    return true;
}

bool parseGrid(std::string_view text, std::uint32_t& x, std::uint32_t& z) {
    std::string normalized(text);
    for (char& character : normalized) {
        if (character == 'x' || character == 'X') {
            character = ',';
        }
    }
    float values[2]{};
    if (!splitValues(normalized, values, 2)) {
        return false;
    }
    if (values[0] < 0.0f || values[1] < 0.0f ||
        std::floor(values[0]) != values[0] || std::floor(values[1]) != values[1]) {
        return false;
    }
    x = static_cast<std::uint32_t>(values[0]);
    z = static_cast<std::uint32_t>(values[1]);
    return true;
}

bool parseOptions(int argc, char** argv, Options& options) {
    for (int index = 1; index < argc; ++index) {
        const std::string_view argument(argv[index]);
        if (argument == "--help" || argument == "-h") {
            printUsage();
            options.showHelp = true;
            return true;
        }
        if (argument == "--partition") {
            continue;
        }
        if (argument == "--demo") {
            options.demo = true;
            continue;
        }
        if (argument == "--manifest-cache") {
            options.manifestCache = true;
            continue;
        }
        if (argument == "--hlod") {
            options.hlod = true;
            continue;
        }
        const std::size_t equals = argument.find('=');
        if (equals == std::string_view::npos) {
            std::cerr << "unknown argument: " << argument << '\n';
            return false;
        }
        const std::string_view key = argument.substr(0, equals);
        const std::string_view value = argument.substr(equals + 1);
        if (key == "--scene") {
            options.scene = fs::path(value);
        } else if (key == "--output") {
            options.output = fs::path(value);
        } else if (key == "--name") {
            options.name = value;
        } else if (key == "--prefix") {
            options.prefix = value;
        } else if (key == "--cell-size") {
            if (!parseFloat(value, options.cellSize)) {
                return false;
            }
        } else if (key == "--cell-height") {
            if (!parseFloat(value, options.cellHeight)) {
                return false;
            }
        } else if (key == "--terrain-chunk") {
            if (!parseFloat(value, options.terrainChunkSize)) {
                return false;
            }
        } else if (key == "--grid") {
            if (!parseGrid(value, options.gridX, options.gridZ)) {
                return false;
            }
        } else if (key == "--origin") {
            float values[3]{};
            if (!splitValues(value, values, 3)) {
                return false;
            }
            options.originX = values[0];
            options.originY = values[1];
            options.originZ = values[2];
        } else if (key == "--load-radius") {
            std::uint32_t radius = 0;
            if (!parseUInt(value, radius)) {
                return false;
            }
            options.streaming.loadRadius = static_cast<int>(radius);
        } else if (key == "--unload-radius") {
            std::uint32_t radius = 0;
            if (!parseUInt(value, radius)) {
                return false;
            }
            options.streaming.unloadRadius = static_cast<int>(radius);
        } else if (key == "--max-active") {
            if (!parseUInt(value, options.streaming.maxActiveCells)) {
                return false;
            }
        } else if (key == "--cross-cell") {
            if (value == "error") {
                options.crossCellReferences =
                    hbn::streaming::CrossCellReferencePolicy::Error;
            } else if (value == "always-loaded") {
                options.crossCellReferences =
                    hbn::streaming::CrossCellReferencePolicy::AlwaysLoaded;
            } else {
                std::cerr << "--cross-cell must be always-loaded or error\n";
                return false;
            }
        } else if (key == "--unassigned-cell") {
            if (!parseUInt(value, options.unassignedCell) || options.unassignedCell > 65535) {
                return false;
            }
        } else if (key == "--max-entities-per-cell") {
            if (!parseUInt(value, options.maxEntitiesPerCell)) {
                return false;
            }
        } else if (key == "--hlod-mesh-dir") {
            options.hlodMeshDir = fs::path(value);
            options.hlod = true;
        } else if (key == "--package") {
            options.package = value;
        } else if (key == "--package-version") {
            options.packageVersion = value;
        } else if (key == "--package-output") {
            options.packageOutput = fs::path(value);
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
        error = "failed to open scene: " + path.string();
        return {};
    }
    const std::streamsize size = file.tellg();
    if (size < 0) {
        error = "failed to size scene: " + path.string();
        return {};
    }
    std::vector<std::byte> bytes(static_cast<std::size_t>(size));
    file.seekg(0, std::ios::beg);
    if (size > 0) {
        file.read(reinterpret_cast<char*>(bytes.data()), size);
    }
    if (!file) {
        error = "failed to read scene: " + path.string();
        return {};
    }
    return bytes;
}

bool writeFile(const fs::path& path, std::span<const std::byte> bytes, std::string& error) {
    std::error_code fsError;
    fs::create_directories(path.parent_path(), fsError);
    if (fsError) {
        error = "failed to create output directory: " + fsError.message();
        return false;
    }
    std::ofstream file(path, std::ios::binary);
    if (!file) {
        error = "failed to write: " + path.string();
        return false;
    }
    file.write(reinterpret_cast<const char*>(bytes.data()),
               static_cast<std::streamsize>(bytes.size()));
    if (!file) {
        error = "failed to write: " + path.string();
        return false;
    }
    return true;
}

#if defined(HBN_WORLD_BAKE_HAS_PARCEL)
std::string hashGuid(std::string_view seed) {
    const parcel::core::Hash256 hash = parcel::core::Sha256(std::string(seed));
    std::array<std::byte, 16> bytes{};
    for (std::size_t index = 0; index < bytes.size(); ++index) {
        bytes[index] = static_cast<std::byte>(hash.bytes[index]);
    }
    return parcel::core::Guid128::FromBytes(std::span<const std::byte, 16>(bytes)).ToHex();
}

parcel::Vec3 transformPoint(const hbn::Mat4& matrix, const parcel::Vec3& point) {
    return parcel::Vec3{
        matrix.values[0] * point.x + matrix.values[4] * point.y +
            matrix.values[8] * point.z + matrix.values[12],
        matrix.values[1] * point.x + matrix.values[5] * point.y +
            matrix.values[9] * point.z + matrix.values[13],
        matrix.values[2] * point.x + matrix.values[6] * point.y +
            matrix.values[10] * point.z + matrix.values[14]};
}

parcel::Vec3 transformNormal(const hbn::Mat4& matrix, const parcel::Vec3& normal) {
    parcel::Vec3 result{
        matrix.values[0] * normal.x + matrix.values[4] * normal.y +
            matrix.values[8] * normal.z,
        matrix.values[1] * normal.x + matrix.values[5] * normal.y +
            matrix.values[9] * normal.z,
        matrix.values[2] * normal.x + matrix.values[6] * normal.y +
            matrix.values[10] * normal.z};
    const float length = std::sqrt(result.x * result.x + result.y * result.y +
                                   result.z * result.z);
    if (length > 1.0e-8f) {
        result.x /= length;
        result.y /= length;
        result.z /= length;
    }
    return result;
}

bool mergeHlodCell(hbn::streaming::BakedCell& cell, const fs::path& meshDirectory,
                   const fs::path& cookedRoot, const float maxDistance,
                   bool& hasMeshAssets, std::string& error) {
    if (cell.hlodInstances.empty()) {
        return true;
    }

    parcel::assets::TypeRegistry registry;
    const auto registered = parcel::assets::RegisterStandardAssetSerializers(registry);
    if (!registered) {
        error = registered.GetError().ToString();
        return false;
    }

    std::map<std::string, std::vector<const hbn::streaming::HlodSourceInstance*>> groups;
    for (const hbn::streaming::HlodSourceInstance& instance : cell.hlodInstances) {
        groups[instance.material.toHex()].push_back(&instance);
    }

    std::vector<hbn::streaming::HlodCluster> clusters;
    std::unordered_map<std::string, std::shared_ptr<parcel::assets::MeshAsset>> meshCache;
    for (const auto& [materialHex, instances] : groups) {
        parcel::assets::MeshAsset merged;
        merged.name = "hlod_" + cell.desc.id + "_" + materialHex;
        parcel::Vec3 minimum{std::numeric_limits<float>::max(),
                             std::numeric_limits<float>::max(),
                             std::numeric_limits<float>::max()};
        parcel::Vec3 maximum{std::numeric_limits<float>::lowest(),
                             std::numeric_limits<float>::lowest(),
                             std::numeric_limits<float>::lowest()};
        bool hasNormals = false;
        bool hasUv0 = false;
        bool hasUv1 = false;
        bool hasColors = false;
        bool hasTangents = false;

        for (const hbn::streaming::HlodSourceInstance* instance : instances) {
            const std::string meshHex = instance->mesh.toHex();
            auto cached = meshCache.find(meshHex);
            if (cached == meshCache.end()) {
                fs::path meshPath = meshDirectory / (meshHex + ".prca");
                std::error_code fsError;
                if (!fs::is_regular_file(meshPath, fsError)) {
                    meshPath = meshDirectory / "meshes" / (meshHex + ".prca");
                }
                std::string fileError;
                const std::vector<std::byte> bytes = readFile(meshPath, fileError);
                if (bytes.empty()) {
                    error = "HLOD source mesh is missing: " + meshPath.string();
                    return false;
                }
                auto decoded = parcel::assets::DecodeAssetBytes(bytes, registry);
                if (!decoded) {
                    error = decoded.GetError().ToString();
                    return false;
                }
                if (decoded.Value()->Type() != parcel::assets::kMeshAssetType) {
                    error = "HLOD source asset is not a MeshAsset: " + meshPath.string();
                    return false;
                }
                cached = meshCache
                             .emplace(meshHex,
                                      std::static_pointer_cast<parcel::assets::MeshAsset>(
                                          decoded.Value()))
                             .first;
            }

            const parcel::assets::MeshAsset& source = *cached->second;
            if (source.vertices.empty() || source.indices.empty()) {
                continue;
            }
            const std::uint32_t base = static_cast<std::uint32_t>(merged.vertices.size());
            for (const parcel::assets::MeshVertex& vertex : source.vertices) {
                parcel::assets::MeshVertex transformed = vertex;
                transformed.position = transformPoint(instance->worldTransform, vertex.position);
                transformed.normal = transformNormal(instance->worldTransform, vertex.normal);
                minimum.x = std::min(minimum.x, transformed.position.x);
                minimum.y = std::min(minimum.y, transformed.position.y);
                minimum.z = std::min(minimum.z, transformed.position.z);
                maximum.x = std::max(maximum.x, transformed.position.x);
                maximum.y = std::max(maximum.y, transformed.position.y);
                maximum.z = std::max(maximum.z, transformed.position.z);
                merged.vertices.push_back(transformed);
            }
            for (const std::uint32_t index : source.indices) {
                if (index >= source.vertices.size()) {
                    error = "HLOD source mesh has an out-of-range index";
                    return false;
                }
                merged.indices.push_back(base + index);
            }
            hasNormals = hasNormals || source.has_normals;
            hasUv0 = hasUv0 || source.has_uv0;
            hasUv1 = hasUv1 || source.has_uv1;
            hasColors = hasColors || source.has_colors;
            hasTangents = hasTangents || source.has_tangents;
        }

        if (merged.vertices.empty() || merged.indices.empty()) {
            continue;
        }
        merged.bounds.center = parcel::Vec3{(minimum.x + maximum.x) * 0.5f,
                                            (minimum.y + maximum.y) * 0.5f,
                                            (minimum.z + maximum.z) * 0.5f};
        merged.bounds.extents = parcel::Vec3{(maximum.x - minimum.x) * 0.5f,
                                             (maximum.y - minimum.y) * 0.5f,
                                             (maximum.z - minimum.z) * 0.5f};
        merged.has_normals = hasNormals;
        merged.has_uv0 = hasUv0;
        merged.has_uv1 = hasUv1;
        merged.has_colors = hasColors;
        merged.has_tangents = hasTangents;
        parcel::assets::SubMesh submesh;
        submesh.index_count = static_cast<std::uint32_t>(merged.indices.size());
        submesh.bounds = merged.bounds;
        merged.sub_meshes.push_back(submesh);

        const std::string meshGuid = hashGuid("hbn.world.hlodmesh:" + cell.desc.id + ":" +
                                              materialHex);
        auto encoded = parcel::assets::EncodeAssetBytes(merged, registry);
        if (!encoded) {
            error = encoded.GetError().ToString();
            return false;
        }
        if (!writeFile(cookedRoot / "meshes" / (meshGuid + ".prca"), encoded.Value(), error)) {
            return false;
        }
        hasMeshAssets = true;

        hbn::streaming::HlodCluster cluster;
        cluster.bounds.min = hbn::Vec3{minimum.x, minimum.y, minimum.z};
        cluster.bounds.max = hbn::Vec3{maximum.x, maximum.y, maximum.z};
        cluster.proxy = "mesh";
        cluster.lods.push_back(
            hbn::streaming::HlodLod{meshGuid, materialHex, maxDistance});
        clusters.push_back(std::move(cluster));
    }

    if (!clusters.empty()) {
        cell.hlod.clusters = std::move(clusters);
    }
    return true;
}
#endif

} // namespace

int main(int argc, char** argv) {
    Options options;
    if (!parseOptions(argc, argv, options)) {
        return 1;
    }
    if (options.showHelp) {
        return 0;
    }
    if (options.output.empty() || (options.scene.empty() && !options.demo)) {
        printUsage();
        return 1;
    }
    if (!options.scene.empty() && options.demo) {
        std::cerr << "--demo and --scene are mutually exclusive\n";
        return 1;
    }
    if (!(options.cellSize > 0.0f) || !(options.cellHeight > 0.0f) ||
        !(options.terrainChunkSize > 0.0f)) {
        std::cerr << "cell dimensions must be positive\n";
        return 1;
    }
    if (!options.hlodMeshDir.empty()) {
#if !defined(HBN_WORLD_BAKE_HAS_PARCEL)
        std::cerr << "HLOD mesh merging requires Parcel\n";
        return 1;
#endif
    }
    if (!options.package.empty()) {
#if !defined(HBN_WORLD_BAKE_HAS_PARCEL)
        std::cerr << "packaging requires the Parcel packer\n";
        return 1;
#else
        if (options.packageVersion.empty()) {
            std::cerr << "package version must not be empty\n";
            return 1;
        }
#endif
    }

    std::string error;
    hbn::World source;
    if (options.demo) {
        const std::uint64_t cellCount =
            static_cast<std::uint64_t>(options.gridX) * options.gridZ;
        if (cellCount == 0 || cellCount > 65535) {
            std::cerr << "demo grid must contain between 1 and 65535 cells\n";
            return 1;
        }
        for (std::uint64_t slot = 1; slot <= cellCount; ++slot) {
            source.commands().createWithId(hbn::PersistentId{slot});
        }
        source.endFrame();
        for (std::uint64_t slot = 1; slot <= cellCount; ++slot) {
            const std::uint32_t index = static_cast<std::uint32_t>(slot - 1);
            const entt::entity entity = source.lookup(hbn::PersistentId{slot});
            if (entity == entt::null) {
                std::cerr << "failed to create demo entity\n";
                return 1;
            }
            hbn::LocalTransform transform;
            transform.position =
                hbn::Vec3{options.originX +
                              (static_cast<float>(index % options.gridX) + 0.5F) *
                                  options.cellSize,
                          options.originY,
                          options.originZ +
                              (static_cast<float>(index / options.gridX) + 0.5F) *
                                  options.cellSize};
            source.registry().emplace<hbn::LocalTransform>(entity, transform);
        }
    } else {
        const std::vector<std::byte> bytes = readFile(options.scene, error);
        if (!error.empty()) {
            std::cerr << error << '\n';
            return 1;
        }

        hbn::scene::SceneData document;
        if (!hbn::scene::SceneLoader::decode(bytes, document, &error)) {
            std::cerr << "failed to decode scene: " << error << '\n';
            return 1;
        }
        hbn::scene::SceneLoader loader;
        if (!loader.instantiate(document, source, &error)) {
            std::cerr << "failed to instantiate scene: " << error << '\n';
            return 1;
        }
    }

    hbn::streaming::WorldBakeConfig config;
    config.partition.origin = hbn::Vec3{options.originX, options.originY, options.originZ};
    config.partition.cellSize = options.cellSize;
    config.partition.cellCountX = options.gridX;
    config.partition.cellCountZ = options.gridZ;
    config.name = options.name;
    config.cellScenePrefix = options.prefix;
    config.cellHeight = options.cellHeight;
    config.terrainChunkSize = options.terrainChunkSize;
    config.streaming = options.streaming;
    config.crossCellReferences = options.crossCellReferences;
    config.unassignedCell = static_cast<std::uint16_t>(options.unassignedCell);
    config.maxEntitiesPerCell = options.maxEntitiesPerCell;
    config.bakeHlod = options.hlod || !options.hlodMeshDir.empty();

    hbn::streaming::WorldBakeResult result;
    if (!hbn::streaming::bakeWorldPartition(source, config, result, &error)) {
        std::cerr << "partition failed: " << error << '\n';
        return 1;
    }
    for (const hbn::streaming::WorldBakeIssue& issue : result.issues) {
        std::cerr << "warning: " << issue.message << '\n';
    }

    const bool packCells = !options.package.empty();
    const fs::path cookedRoot = options.output / "cooked";
    bool hasMetadataAssets = false;
    bool hasHlodAssets = false;
    bool hasHlodMeshAssets = false;
    std::size_t entityCount = 0;
    for (hbn::streaming::BakedCell& cell : result.cells) {
        entityCount += cell.stats.entities;
#if defined(HBN_WORLD_BAKE_HAS_PARCEL)
        if (!options.hlodMeshDir.empty()) {
            const int radiusCells = std::max(1, result.manifest.streaming.hlodRadius);
            const float maxDistance =
                static_cast<float>(radiusCells) * result.manifest.cellSize;
            if (!mergeHlodCell(cell, options.hlodMeshDir, cookedRoot, maxDistance,
                               hasHlodMeshAssets, error)) {
                std::cerr << "HLOD merge failed for cell " << cell.desc.slot << ": " << error
                          << '\n';
                return 1;
            }
        }
#endif
        const std::string address = cell.desc.scene + ".hbns";
        std::vector<std::byte> cellBytes;
        if (!hbn::scene::SceneWriter::encode(cell.scene, cellBytes, &error)) {
            std::cerr << "failed to encode cell " << cell.desc.slot << ": " << error << '\n';
            return 1;
        }
        if (!writeFile(options.output / fs::path(address), cellBytes, error)) {
            std::cerr << error << '\n';
            return 1;
        }

        std::vector<std::byte> hlodPayload;
        std::string manifestHlodAddress = cell.hlodAddress;
        if (!cell.hlodAddress.empty()) {
            const std::string hlodText = hbn::streaming::serializeHlodAsset(cell.hlod);
            hlodPayload.assign(reinterpret_cast<const std::byte*>(hlodText.data()),
                               reinterpret_cast<const std::byte*>(hlodText.data()) +
                                   hlodText.size());
            if (!writeFile(options.output / fs::path(cell.hlodAddress), hlodPayload, error)) {
                std::cerr << error << '\n';
                return 1;
            }
        }

        std::string manifestAddress = address;
        std::string manifestMetadataAddress;
        if (packCells) {
#if defined(HBN_WORLD_BAKE_HAS_PARCEL)
            if (!hlodPayload.empty()) {
                std::vector<std::byte> hlodAsset;
                if (!encodeRawAsset(hlodPayload, cell.desc.id + ".hlod", hlodAsset, error)) {
                    std::cerr << "failed to encode cell HLOD asset " << cell.desc.slot << ": "
                              << error << '\n';
                    return 1;
                }
                manifestHlodAddress = cellHlodAddress(options.prefix, cell.desc.id);
                if (!writeFile(cookedRoot / fs::path(manifestHlodAddress), hlodAsset, error)) {
                    std::cerr << error << '\n';
                    return 1;
                }
                hasHlodAssets = true;
            }

            std::vector<std::byte> assetBytes;
            if (!hbn::scene::SceneWriter::encodeAsset(cell.scene, cell.desc.id, assetBytes,
                                                       &error)) {
                std::cerr << "failed to encode cell asset " << cell.desc.slot << ": " << error
                          << '\n';
                return 1;
            }
            manifestAddress = cellAssetAddress(options.prefix, cell.desc.id);
            if (!writeFile(cookedRoot / fs::path(manifestAddress), assetBytes, error)) {
                std::cerr << error << '\n';
                return 1;
            }

            std::vector<std::byte> metadataBytes;
            if (!hbn::scene::SceneWriter::encodeMetadata(cell.scene, metadataBytes, &error)) {
                std::cerr << "failed to encode cell metadata " << cell.desc.slot << ": "
                          << error << '\n';
                return 1;
            }
            if (!metadataBytes.empty()) {
                std::vector<std::byte> metadataAsset;
                if (!encodeRawAsset(metadataBytes, cell.desc.id + ".metadata", metadataAsset,
                                    error)) {
                    std::cerr << "failed to encode cell metadata asset " << cell.desc.slot
                              << ": " << error << '\n';
                    return 1;
                }
                manifestMetadataAddress = cellMetadataAddress(options.prefix, cell.desc.id);
                if (!writeFile(cookedRoot / fs::path(manifestMetadataAddress), metadataAsset,
                               error)) {
                    std::cerr << error << '\n';
                    return 1;
                }
                hasMetadataAssets = true;
            }
#else
            std::cerr << "packaging requires the Parcel packer\n";
            return 1;
#endif
        }

        for (hbn::streaming::WorldCellDesc& manifestCell : result.manifest.cells) {
            if (manifestCell.slot == cell.desc.slot) {
                manifestCell.scene = manifestAddress;
                manifestCell.sceneMetadata = manifestMetadataAddress;
                manifestCell.hlod = manifestHlodAddress;
            }
        }
    }

    const std::string manifestText =
        hbn::streaming::serializeWorldManifest(result.manifest);
    const fs::path manifestPath = options.output / (options.name + ".hbnworld");
    const std::vector<std::byte> manifestBytes(
        reinterpret_cast<const std::byte*>(manifestText.data()),
        reinterpret_cast<const std::byte*>(manifestText.data()) + manifestText.size());
    if (!writeFile(manifestPath, manifestBytes, error)) {
        std::cerr << error << '\n';
        return 1;
    }

    std::vector<std::byte> manifestCacheBytes;
    fs::path manifestCachePath;
    if (options.manifestCache) {
        manifestCacheBytes =
            hbn::streaming::serializeWorldManifestBinary(result.manifest);
        if (manifestCacheBytes.empty()) {
            std::cerr << "failed to encode binary manifest cache\n";
            return 1;
        }
        manifestCachePath = options.output / (options.name + ".hbnworldc");
        if (!writeFile(manifestCachePath, manifestCacheBytes, error)) {
            std::cerr << error << '\n';
            return 1;
        }
    }

    fs::path packageDirectory;
    if (packCells) {
#if defined(HBN_WORLD_BAKE_HAS_PARCEL)
        std::error_code fsError;
        fs::create_directories(options.output / "project", fsError);
        if (fsError) {
            std::cerr << "failed to create package project directory: " << fsError.message()
                      << '\n';
            return 1;
        }

        parcel::pack::PackConfig packConfig;
        packConfig.project_root = (options.output / "project").string();
        packConfig.cooked_root = cookedRoot.string();
        packConfig.output_root =
            (options.packageOutput.empty() ? options.output / "package" : options.packageOutput)
                .string();
        packConfig.package_name = options.package;
        packConfig.package_version = options.packageVersion;
        packConfig.target = "windows";
        packConfig.jobs = 1;
        parcel::pack::CollectorConfig scenes;
        scenes.name = "scenes";
        scenes.type = parcel::pack::CollectorType::Main;
        scenes.path = options.prefix;
        scenes.filter_rule = parcel::pack::FilterRule::CollectScene;
        scenes.address_rule = parcel::pack::AddressRule::AssetPath;
        scenes.bundle = "scenes";
        packConfig.collectors.push_back(std::move(scenes));

        if (hasHlodAssets) {
            std::string hlodPath = options.prefix;
            if (!hlodPath.empty() && hlodPath.back() != '/' && hlodPath.back() != '\\') {
                hlodPath.push_back('/');
            }
            hlodPath += "hlod";
            parcel::pack::CollectorConfig hlod;
            hlod.name = "hlod";
            hlod.type = parcel::pack::CollectorType::Main;
            hlod.path = std::move(hlodPath);
            hlod.filter_rule = parcel::pack::FilterRule::CollectRaw;
            hlod.address_rule = parcel::pack::AddressRule::AssetPath;
            hlod.bundle = "hlod";
            packConfig.collectors.push_back(std::move(hlod));
        }

        if (hasHlodMeshAssets) {
            parcel::pack::CollectorConfig meshes;
            meshes.name = "meshes";
            meshes.type = parcel::pack::CollectorType::Main;
            meshes.path = "meshes";
            meshes.filter_rule = parcel::pack::FilterRule::CollectMesh;
            meshes.address_rule = parcel::pack::AddressRule::AssetPath;
            meshes.bundle = "meshes";
            packConfig.collectors.push_back(std::move(meshes));
        }

        if (hasMetadataAssets) {
            std::string metadataPath = options.prefix;
            if (!metadataPath.empty() && metadataPath.back() != '/' &&
                metadataPath.back() != '\\') {
                metadataPath.push_back('/');
            }
            metadataPath += "meta";
            parcel::pack::CollectorConfig metadata;
            metadata.name = "metadata";
            metadata.type = parcel::pack::CollectorType::Main;
            metadata.path = std::move(metadataPath);
            metadata.filter_rule = parcel::pack::FilterRule::CollectRaw;
            metadata.address_rule = parcel::pack::AddressRule::AssetPath;
            metadata.bundle = "metadata";
            packConfig.collectors.push_back(std::move(metadata));
        }

        auto packed = parcel::pack::RunPack(packConfig);
        if (!packed) {
            std::cerr << "package failed: " << packed.GetError().ToString() << '\n';
            return 1;
        }
        packageDirectory = fs::path(packed.Value().output_directory);
        const fs::path packageManifest = packageDirectory / (options.name + ".hbnworld");
        if (!writeFile(packageManifest, manifestBytes, error)) {
            std::cerr << error << '\n';
            return 1;
        }
        if (!manifestCacheBytes.empty() &&
            !writeFile(packageDirectory / (options.name + ".hbnworldc"), manifestCacheBytes,
                       error)) {
            std::cerr << error << '\n';
            return 1;
        }
#else
        std::cerr << "packaging requires the Parcel packer\n";
        return 1;
#endif
    }

    std::cout << "baked " << entityCount << " entities into " << result.cells.size()
              << " cells\n";
    std::cout << "manifest: " << manifestPath.string() << '\n';
    if (!manifestCachePath.empty()) {
        std::cout << "manifest cache: " << manifestCachePath.string() << '\n';
    }
    if (!packageDirectory.empty()) {
        std::cout << "package: " << packageDirectory.string() << '\n';
    }
    return 0;
}
