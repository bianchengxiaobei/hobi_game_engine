#include <array>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <tuple>
#include <utility>
#include <vector>

#include <parcel/assets/asset_codec.hpp>
#include <parcel/assets/material_asset.hpp>
#include <parcel/assets/mesh_asset.hpp>
#include <parcel/assets/raw_file_asset.hpp>
#include <parcel/assets/serializers.hpp>
#include <parcel/core/hash.hpp>
#include <parcel/pack/pack.hpp>

namespace {

std::string toUtf8(const std::filesystem::path& path) {
    const std::u8string value = path.u8string();
    return std::string(reinterpret_cast<const char*>(value.data()), value.size());
}

parcel::core::AssetGuid guidFrom(const std::string_view name) {
    const parcel::core::Hash256 hash = parcel::core::Sha256("hbn.hello-cube:" + std::string(name));
    std::array<std::byte, 16> bytes{};
    for (std::size_t index = 0; index < bytes.size(); ++index) {
        bytes[index] = static_cast<std::byte>(hash.bytes[index]);
    }
    return parcel::core::Guid128::FromBytes(std::span<const std::byte, 16>(bytes));
}

std::vector<std::byte> makeBeepWav() {
    constexpr std::uint32_t sampleRate = 44100;
    constexpr std::uint32_t sampleCount = 8820;
    constexpr std::uint32_t dataBytes = sampleCount * 2;
    std::vector<std::byte> bytes(44 + dataBytes);
    const auto put16 = [&bytes](const std::size_t offset, const std::uint16_t value) {
        bytes[offset] = static_cast<std::byte>(value & 0xffu);
        bytes[offset + 1] = static_cast<std::byte>((value >> 8u) & 0xffu);
    };
    const auto put32 = [&bytes](const std::size_t offset, const std::uint32_t value) {
        bytes[offset] = static_cast<std::byte>(value & 0xffu);
        bytes[offset + 1] = static_cast<std::byte>((value >> 8u) & 0xffu);
        bytes[offset + 2] = static_cast<std::byte>((value >> 16u) & 0xffu);
        bytes[offset + 3] = static_cast<std::byte>((value >> 24u) & 0xffu);
    };
    const auto putText = [&bytes](const std::size_t offset, const char* text) {
        for (std::size_t index = 0; index < 4; ++index) {
            bytes[offset + index] = static_cast<std::byte>(text[index]);
        }
    };
    putText(0, "RIFF");
    put32(4, 36 + dataBytes);
    putText(8, "WAVE");
    putText(12, "fmt ");
    put32(16, 16);
    put16(20, 1);
    put16(22, 1);
    put32(24, sampleRate);
    put32(28, sampleRate * 2);
    put16(32, 2);
    put16(34, 16);
    putText(36, "data");
    put32(40, dataBytes);
    for (std::uint32_t index = 0; index < sampleCount; ++index) {
        const float time = static_cast<float>(index) / static_cast<float>(sampleRate);
        const float envelope = 1.0f - static_cast<float>(index) / static_cast<float>(sampleCount);
        const float value = std::sin(time * 6.2831853f * 440.0f) * 0.2f * envelope;
        const auto sample = static_cast<std::int16_t>(value * 32767.0f);
        put16(44 + static_cast<std::size_t>(index) * 2, static_cast<std::uint16_t>(sample));
    }
    return bytes;
}

std::string readTextFile(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        return {};
    }
    return std::string(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
}

bool writeFile(const std::filesystem::path& path, const std::span<const std::byte> data) {
    std::error_code error;
    std::filesystem::create_directories(path.parent_path(), error);
    if (error) {
        return false;
    }
    std::ofstream file(path, std::ios::binary);
    if (!file) {
        return false;
    }
    file.write(reinterpret_cast<const char*>(data.data()),
               static_cast<std::streamsize>(data.size()));
    return static_cast<bool>(file);
}

parcel::assets::MeshAsset makeCube() {
    parcel::assets::MeshAsset mesh;
    mesh.name = "cube";
    mesh.vertices.resize(8);
    mesh.vertices[0].position = {-0.5f, -0.5f, -0.5f};
    mesh.vertices[1].position = {0.5f, -0.5f, -0.5f};
    mesh.vertices[2].position = {0.5f, 0.5f, -0.5f};
    mesh.vertices[3].position = {-0.5f, 0.5f, -0.5f};
    mesh.vertices[4].position = {-0.5f, -0.5f, 0.5f};
    mesh.vertices[5].position = {0.5f, -0.5f, 0.5f};
    mesh.vertices[6].position = {0.5f, 0.5f, 0.5f};
    mesh.vertices[7].position = {-0.5f, 0.5f, 0.5f};
    for (parcel::assets::MeshVertex& vertex : mesh.vertices) {
        vertex.normal = {vertex.position.x * 2.0f, vertex.position.y * 2.0f,
                         vertex.position.z * 2.0f};
        vertex.tangent = {1.0f, 0.0f, 0.0f, 1.0f};
        vertex.texcoord0 = {vertex.position.x + 0.5f, vertex.position.y + 0.5f};
    }
    mesh.indices = {0, 1, 2, 0, 2, 3, 4, 6, 5, 4, 7, 6, 0, 4, 5, 0, 5, 1,
                    3, 2, 6, 3, 6, 7, 0, 3, 7, 0, 7, 4, 1, 5, 6, 1, 6, 2};
    mesh.bounds = {.center = {0.0f, 0.0f, 0.0f}, .extents = {0.5f, 0.5f, 0.5f}};
    parcel::assets::SubMesh submesh;
    submesh.index_count = static_cast<std::uint32_t>(mesh.indices.size());
    submesh.material_index = 0;
    submesh.bounds = mesh.bounds;
    mesh.sub_meshes.push_back(submesh);
    mesh.has_normals = true;
    mesh.has_tangents = true;
    mesh.has_uv0 = true;
    return mesh;
}

parcel::assets::MeshAsset makeGround() {
    parcel::assets::MeshAsset mesh;
    mesh.name = "ground";
    mesh.vertices.resize(4);
    mesh.vertices[0].position = {-0.5f, 0.0f, -0.5f};
    mesh.vertices[1].position = {0.5f, 0.0f, -0.5f};
    mesh.vertices[2].position = {0.5f, 0.0f, 0.5f};
    mesh.vertices[3].position = {-0.5f, 0.0f, 0.5f};
    for (parcel::assets::MeshVertex& vertex : mesh.vertices) {
        vertex.normal = {0.0f, 1.0f, 0.0f};
        vertex.tangent = {1.0f, 0.0f, 0.0f, 1.0f};
        vertex.texcoord0 = {vertex.position.x + 0.5f, vertex.position.z + 0.5f};
    }
    mesh.indices = {0, 2, 1, 0, 3, 2};
    mesh.bounds = {.center = {0.0f, 0.0f, 0.0f}, .extents = {0.5f, 0.0f, 0.5f}};
    parcel::assets::SubMesh submesh;
    submesh.index_count = static_cast<std::uint32_t>(mesh.indices.size());
    submesh.material_index = 0;
    submesh.bounds = mesh.bounds;
    mesh.sub_meshes.push_back(submesh);
    mesh.has_normals = true;
    mesh.has_tangents = true;
    mesh.has_uv0 = true;
    return mesh;
}

} // namespace

int main(int argc, char** argv) {
    if (argc != 3) {
        std::fprintf(stderr, "usage: hbn_hello_cube_asset_pack <output-root> <source-root>\n");
        return 2;
    }

    const std::filesystem::path root = std::filesystem::path(argv[1]);
    const std::filesystem::path sourceRoot = std::filesystem::path(argv[2]);
    std::error_code fsError;
    std::filesystem::remove_all(root, fsError);
    const std::filesystem::path project = root / "source";
    const std::filesystem::path cooked = project / "cooked";
    const std::filesystem::path output = root / "package";
    std::filesystem::create_directories(cooked, fsError);
    if (fsError) {
        std::fprintf(stderr, "failed to create asset directories\n");
        return 3;
    }

    const std::string hudRml = readTextFile(sourceRoot / "hello-cube.rml");
    if (hudRml.empty()) {
        std::fprintf(stderr, "failed to read hello-cube.rml\n");
        return 3;
    }

    parcel::assets::TypeRegistry registry;
    const auto serializers = parcel::assets::RegisterStandardAssetSerializers(registry);
    if (!serializers) {
        std::fprintf(stderr, "failed to register Parcel serializers\n");
        return 4;
    }

    struct MaterialDesc {
        const char* name;
        parcel::Vec4 color;
        float metallic;
        float roughness;
    };
    const std::array<MaterialDesc, 2> materials{{
        {"cube", {0.18f, 0.58f, 0.95f, 1.0f}, 0.1f, 0.45f},
        {"ground", {0.16f, 0.18f, 0.21f, 1.0f}, 0.0f, 0.9f},
    }};
    for (const MaterialDesc& desc : materials) {
        parcel::assets::MaterialAsset material;
        material.name = desc.name;
        material.base_color_factor = desc.color;
        material.metallic = desc.metallic;
        material.roughness = desc.roughness;
        const parcel::core::AssetGuid guid = guidFrom(std::string("material:") + desc.name);
        const auto bytes = parcel::assets::EncodeAssetBytes(material, registry);
        if (!bytes || !writeFile(cooked / "materials" / (guid.ToHex() + ".prca"), bytes.Value())) {
            std::fprintf(stderr, "failed to write material asset\n");
            return 5;
        }
    }

    const std::array<std::pair<const char*, parcel::assets::MeshAsset>, 2> meshes{{
        {"cube", makeCube()},
        {"ground", makeGround()},
    }};
    for (const auto& [file, mesh] : meshes) {
        const parcel::core::AssetGuid guid = guidFrom(std::string("mesh:") + file);
        const auto bytes = parcel::assets::EncodeAssetBytes(mesh, registry);
        if (!bytes || !writeFile(cooked / "meshes" / (guid.ToHex() + ".prca"), bytes.Value())) {
            std::fprintf(stderr, "failed to write mesh asset\n");
            return 6;
        }
    }

    const std::vector<std::byte> beep = makeBeepWav();
    {
        parcel::assets::RawFileAsset audio;
        audio.name = "hello-beep.wav";
        audio.data = beep;
        const parcel::core::AssetGuid guid = guidFrom("audio:hello-beep.wav");
        const auto bytes = parcel::assets::EncodeAssetBytes(audio, registry);
        if (!bytes || !writeFile(cooked / "audio" / (guid.ToHex() + ".prca"), bytes.Value())) {
            std::fprintf(stderr, "failed to write audio asset\n");
            return 7;
        }
    }
    {
        parcel::assets::RawFileAsset ui;
        ui.name = "hello-cube.rml";
        ui.data.assign(reinterpret_cast<const std::byte*>(hudRml.data()),
                       reinterpret_cast<const std::byte*>(hudRml.data() + hudRml.size()));
        const parcel::core::AssetGuid guid = guidFrom("ui:hello-cube.rml");
        const auto bytes = parcel::assets::EncodeAssetBytes(ui, registry);
        if (!bytes || !writeFile(cooked / "ui" / (guid.ToHex() + ".prca"), bytes.Value())) {
            std::fprintf(stderr, "failed to write UI asset\n");
            return 8;
        }
    }

    parcel::pack::PackConfig packConfig;
    packConfig.project_root = toUtf8(project);
    packConfig.cooked_root = toUtf8(cooked);
    packConfig.output_root = toUtf8(output);
    packConfig.package_name = "hello_cube";
    packConfig.package_version = "1.0.0";
    packConfig.target = "windows";
    packConfig.jobs = 1;
    for (const auto& [name, path] : std::array<std::pair<const char*, const char*>, 4>{
             std::pair{"materials", "materials"}, std::pair{"meshes", "meshes"},
             std::pair{"audio", "audio"}, std::pair{"ui", "ui"}}) {
        parcel::pack::CollectorConfig collector;
        collector.name = name;
        collector.type = parcel::pack::CollectorType::Main;
        collector.path = path;
        collector.address_rule = parcel::pack::AddressRule::AssetPath;
        collector.bundle = name;
        packConfig.collectors.push_back(std::move(collector));
    }
    const auto packResult = parcel::pack::RunPack(packConfig);
    if (!packResult) {
        std::fprintf(stderr, "failed to pack hello-cube assets\n");
        return 7;
    }

    std::printf("%s\n", toUtf8(output).c_str());
    return 0;
}
