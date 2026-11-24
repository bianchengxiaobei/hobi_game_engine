#include <array>
#include <cstddef>
#include <cstdio>
#include <filesystem>
#include <fstream>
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
#include <parcel/assets/serializers.hpp>
#include <parcel/assets/texture_asset.hpp>
#include <parcel/core/hash.hpp>
#include <parcel/pack/pack.hpp>

namespace {

std::string ToUtf8(const std::filesystem::path& path) {
    const std::u8string value = path.u8string();
    return std::string(reinterpret_cast<const char*>(value.data()), value.size());
}

parcel::core::AssetGuid GuidFrom(std::string_view name) {
    const parcel::core::Hash256 hash = parcel::core::Sha256("hbn.sample:" + std::string(name));
    std::array<std::byte, 16> bytes{};
    for (std::size_t index = 0; index < bytes.size(); ++index) {
        bytes[index] = static_cast<std::byte>(hash.bytes[index]);
    }
    return parcel::core::Guid128::FromBytes(std::span<const std::byte, 16>(bytes));
}

bool WriteFile(const std::filesystem::path& path, std::span<const std::byte> data) {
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

} // namespace

int main(int argc, char** argv) {
    if (argc != 2) {
        std::fprintf(stderr, "usage: hbn_sample_pack <output-root>\n");
        return 2;
    }

    const std::filesystem::path root = std::filesystem::path(argv[1]);
    std::error_code fsError;
    std::filesystem::remove_all(root, fsError);
    const std::filesystem::path project = root / "source";
    const std::filesystem::path cooked = project / "cooked";
    const std::filesystem::path output = root / "package";
    std::filesystem::create_directories(cooked, fsError);
    if (fsError) {
        std::fprintf(stderr, "failed to create sample source directories\n");
        return 3;
    }

    parcel::assets::TypeRegistry registry;
    const auto serializers = parcel::assets::RegisterStandardAssetSerializers(registry);
    if (!serializers) {
        std::fprintf(stderr, "failed to register Parcel serializers\n");
        return 4;
    }

    parcel::assets::TextureAsset texture;
    texture.format = parcel::assets::TextureFormat::RGBA8;
    texture.sRGB = true;
    texture.mip_count = 1;
    parcel::assets::TextureMip mip;
    mip.width = 2;
    mip.height = 2;
    mip.row_pitch = 8;
    mip.data.assign(16, std::byte{0xff});
    texture.mips.push_back(std::move(mip));
    const parcel::core::AssetGuid textureGuid = GuidFrom("texture");
    const auto textureBytes = parcel::assets::EncodeAssetBytes(texture, registry);
    if (!textureBytes ||
        !WriteFile(cooked / "textures" / (textureGuid.ToHex() + ".prca"), textureBytes.Value())) {
        std::fprintf(stderr, "failed to write sample texture\n");
        return 5;
    }

    parcel::assets::MaterialAsset material;
    material.name = "sample-material";
    material.base_color_texture.texture = textureGuid;
    material.base_color_factor = {0.8f, 0.9f, 1.0f, 1.0f};
    material.roughness = 0.5f;
    const parcel::core::AssetGuid materialGuid = GuidFrom("material");
    const auto materialBytes = parcel::assets::EncodeAssetBytes(material, registry);
    if (!materialBytes || !WriteFile(cooked / "materials" / (materialGuid.ToHex() + ".prca"),
                                     materialBytes.Value())) {
        std::fprintf(stderr, "failed to write sample material\n");
        return 6;
    }

    parcel::assets::MeshAsset mesh;
    mesh.name = "sample-triangle";
    mesh.vertices.resize(3);
    mesh.vertices[0].position = {0.0f, 0.0f, 0.0f};
    mesh.vertices[1].position = {1.0f, 0.0f, 0.0f};
    mesh.vertices[2].position = {0.0f, 1.0f, 0.0f};
    for (parcel::assets::MeshVertex& vertex : mesh.vertices) {
        vertex.normal = {0.0f, 0.0f, 1.0f};
    }
    mesh.vertices[0].texcoord0 = {0.0f, 0.0f};
    mesh.vertices[1].texcoord0 = {1.0f, 0.0f};
    mesh.vertices[2].texcoord0 = {0.0f, 1.0f};
    mesh.indices = {0, 1, 2};
    mesh.bounds = {.center = {0.5f, 0.5f, 0.0f}, .extents = {0.5f, 0.5f, 0.0f}};
    parcel::assets::SubMesh submesh;
    submesh.index_count = 3;
    submesh.material_index = 0;
    submesh.bounds = mesh.bounds;
    mesh.sub_meshes.push_back(submesh);
    mesh.has_normals = true;
    mesh.has_uv0 = true;
    const parcel::core::AssetGuid meshGuid = GuidFrom("mesh");
    const auto meshBytes = parcel::assets::EncodeAssetBytes(mesh, registry);
    if (!meshBytes ||
        !WriteFile(cooked / "meshes" / (meshGuid.ToHex() + ".prca"), meshBytes.Value())) {
        std::fprintf(stderr, "failed to write sample mesh\n");
        return 7;
    }

    parcel::pack::PackConfig packConfig;
    packConfig.project_root = ToUtf8(project);
    packConfig.cooked_root = ToUtf8(cooked);
    packConfig.output_root = ToUtf8(output);
    packConfig.package_name = "hbn_sample";
    packConfig.package_version = "1.0.0";
    packConfig.target = "windows";
    packConfig.jobs = 1;
    for (const auto& [name, type, path] :
         std::array<std::tuple<const char*, parcel::pack::CollectorType, const char*>, 3>{
             std::tuple{"materials", parcel::pack::CollectorType::Main, "materials"},
             std::tuple{"meshes", parcel::pack::CollectorType::Main, "meshes"},
             std::tuple{"textures", parcel::pack::CollectorType::Main, "textures"}}) {
        parcel::pack::CollectorConfig collector;
        collector.name = name;
        collector.type = type;
        collector.path = path;
        collector.address_rule = parcel::pack::AddressRule::AssetPath;
        collector.bundle = name;
        packConfig.collectors.push_back(std::move(collector));
    }
    const auto packResult = parcel::pack::RunPack(packConfig);
    if (!packResult) {
        std::fprintf(stderr, "failed to pack sample assets\n");
        return 8;
    }

    std::printf("%s\n", ToUtf8(output).c_str());
    return 0;
}
