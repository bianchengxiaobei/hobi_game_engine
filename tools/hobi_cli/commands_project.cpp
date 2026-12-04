#include "commands.hpp"

#include <hbn/asset_import/asset_import.hpp>
#include <hbn/input/input_actions.hpp>
#include <hbn/scene/components.hpp>
#include <hbn/world/world.hpp>

#include <parcel/assets/asset_codec.hpp>
#include <parcel/assets/material_asset.hpp>
#include <parcel/assets/mesh_asset.hpp>
#include <parcel/assets/serializers.hpp>
#include <parcel/core/hash.hpp>
#include <parcel/pack/pack.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <optional>
#include <span>
#include <string_view>
#include <system_error>
#include <tuple>
#include <utility>
#include <vector>

namespace hobi::cli {
namespace {

std::string environmentValue(const char* name) {
#if defined(_WIN32)
    char* value = nullptr;
    std::size_t length = 0;
    if (_dupenv_s(&value, &length, name) != 0 || value == nullptr) {
        return {};
    }
    std::string result(value);
    std::free(value);
    return result;
#else
    const char* value = std::getenv(name);
    return value != nullptr ? std::string(value) : std::string{};
#endif
}

std::filesystem::path absolutePath(const std::filesystem::path& path) {
    std::error_code error;
    const std::filesystem::path result = std::filesystem::absolute(path, error);
    return (error ? path : result).lexically_normal();
}

JsonValue doctorJson(const hbn::editor::ProjectDoctorReport& report) {
    JsonValue result = makeObject();
    addMember(result, "ok", makeBool(report.ok()));
    JsonValue checks = makeArray();
    for (const hbn::editor::ProjectDoctorCheck& check : report.checks) {
        JsonValue item = makeObject();
        addMember(item, "field", makeString(check.field));
        addMember(item, "path", makeString(check.path));
        addMember(item, "exists", makeBool(check.exists));
        addMember(item, "required", makeBool(check.required));
        addElement(checks, std::move(item));
    }
    addMember(result, "checks", std::move(checks));
    JsonValue errors = makeArray();
    for (const std::string& error : report.errors) {
        addElement(errors, makeString(error));
    }
    addMember(result, "errors", std::move(errors));
    return result;
}

bool isRegularFile(const std::filesystem::path& path) {
    std::error_code error;
    return std::filesystem::is_regular_file(path, error) && !error;
}

std::optional<std::string> findOnPath(const std::string_view name) {
    const std::filesystem::path requested{std::string(name)};
    if (requested.has_parent_path()) {
        return isRegularFile(requested) ? std::optional<std::string>(requested.string())
                                        : std::nullopt;
    }

    std::vector<std::string> names{std::string(name)};
#if defined(_WIN32)
    if (requested.extension().empty()) {
        names.push_back(std::string(name) + ".exe");
        names.push_back(std::string(name) + ".cmd");
        names.push_back(std::string(name) + ".bat");
    }
    constexpr char delimiter = ';';
#else
    constexpr char delimiter = ':';
#endif

    const std::string pathValue = environmentValue("PATH");
    if (pathValue.empty()) {
        return std::nullopt;
    }
    const std::string_view path(pathValue);
    std::size_t begin = 0;
    while (begin <= path.size()) {
        const std::size_t end = path.find(delimiter, begin);
        const std::string_view segment =
            path.substr(begin, end == std::string_view::npos ? path.size() - begin : end - begin);
        if (!segment.empty()) {
            for (const std::string& candidate : names) {
                const std::filesystem::path file =
                    std::filesystem::path(std::string(segment)) / candidate;
                if (isRegularFile(file)) {
                    return absolutePath(file).string();
                }
            }
        }
        if (end == std::string_view::npos) {
            break;
        }
        begin = end + 1;
    }
    return std::nullopt;
}

std::string findFirstFile(const std::vector<std::filesystem::path>& candidates) {
    for (const std::filesystem::path& candidate : candidates) {
        if (!candidate.empty() && isRegularFile(candidate)) {
            return absolutePath(candidate).string();
        }
    }
    return {};
}

struct DoctorToolsReport {
    JsonValue tools;
    bool requiredOk = true;
};

DoctorToolsReport collectDoctorTools(const Options& options,
                                     const hbn::editor::ProjectConfig& project,
                                     const hbn::editor::ToolchainConfig& toolchain,
                                     const bool toolchainLoaded) {
    DoctorToolsReport report;
    report.tools = makeArray();
    const auto addTool = [&](std::string name, const bool ok, const bool required, std::string path,
                             std::string message) {
        JsonValue item = makeObject();
        addMember(item, "name", makeString(std::move(name)));
        addMember(item, "ok", makeBool(ok));
        addMember(item, "required", makeBool(required));
        addMember(item, "path", makeString(std::move(path)));
        addMember(item, "message", makeString(std::move(message)));
        addElement(report.tools, std::move(item));
        if (required && !ok) {
            report.requiredOk = false;
        }
    };

    std::string dotnet = findOnPath("dotnet").value_or("");
    if (dotnet.empty()) {
        if (const std::string root = environmentValue("DOTNET_ROOT"); !root.empty()) {
            dotnet = findFirstFile({std::filesystem::path(root) / "dotnet.exe",
                                    std::filesystem::path(root) / "dotnet"});
        }
    }
    addTool("dotnet", !dotnet.empty(), false, dotnet,
            dotnet.empty() ? "dotnet not found on PATH or DOTNET_ROOT" : "dotnet found");

    std::vector<std::filesystem::path> nethostCandidates;
    if (const std::string value = environmentValue("HBN_SCRIPTING_NETHOST_DLL"); !value.empty()) {
        nethostCandidates.emplace_back(value);
    }
    if (!options.executable.empty()) {
        const std::filesystem::path cliDir = absolutePath(options.executable).parent_path();
        nethostCandidates.push_back(cliDir / "nethost.dll");
        nethostCandidates.push_back(cliDir / "libnethost.so");
    }
    if (toolchainLoaded && !toolchain.buildDir.empty()) {
        nethostCandidates.push_back(std::filesystem::path(toolchain.buildDir) / "nethost.dll");
    }
    if (toolchainLoaded && !toolchain.game.empty()) {
        nethostCandidates.push_back(std::filesystem::path(toolchain.game).parent_path() /
                                    "nethost.dll");
    }
    const std::string nethost = findFirstFile(nethostCandidates);
    addTool("nethost", !nethost.empty(), false, nethost,
            nethost.empty() ? "nethost runtime not found next to the CLI or in buildDir"
                            : "nethost runtime found");

    std::string packager = toolchainLoaded ? toolchain.packager : std::string{};
    if (packager.empty() && !options.executable.empty()) {
        const std::filesystem::path cliDir = absolutePath(options.executable).parent_path();
        packager = findFirstFile({cliDir / "hbn_packager.exe", cliDir / "hbn_packager"});
    }
    addTool("packager", !packager.empty() && isRegularFile(packager), toolchainLoaded, packager,
            packager.empty()
                ? "packager not configured or not found"
                : (isRegularFile(packager) ? "packager found" : "packager path does not exist"));

    const std::string renderer = toolchainLoaded ? toolchain.renderer : std::string{};
    const bool rendererKnown =
        !toolchainLoaded || renderer == "ecs" || renderer == "hdrp" || renderer == "stub";
    addTool("renderer", rendererKnown, toolchainLoaded, renderer,
            toolchainLoaded
                ? (rendererKnown ? "renderer recognized" : "unsupported renderer: " + renderer)
                : "toolchain not loaded; renderer not checked");

    bool parcelOk = false;
    std::string parcelMessage;
#if defined(HBN_CLI_HAS_ASSET_IMPORT)
    const hbn::asset_import::Capabilities capabilities = hbn::asset_import::capabilities();
    parcelOk = capabilities.parcel && capabilities.sourceImport && capabilities.pack;
    parcelMessage =
        parcelOk ? "Parcel import/pack available" : "Parcel import/pack backend is incomplete";
#else
    parcelMessage = "asset import support was not built";
#endif
    addTool("parcel_import", parcelOk, false, {}, std::move(parcelMessage));

    const std::string python = findOnPath("python3").value_or(
        findOnPath("python").value_or(findOnPath("py").value_or("")));
    const std::string shaderManifest =
        project.parcel.importConfig.shaderManifest.empty()
            ? std::string{}
            : project.resolve(project.parcel.importConfig.shaderManifest);
    const bool shaderManifestOk = shaderManifest.empty() || isRegularFile(shaderManifest);
    addTool(
        "shader_tools", shaderManifestOk, false, shaderManifest.empty() ? python : shaderManifest,
        shaderManifest.empty()
            ? (python.empty() ? "Python/shaderc tools not found; required only for shader builds"
                              : "Python found; shaderc/bgfx tools are checked by import")
            : (shaderManifestOk ? "shader manifest found"
                                : "shader manifest not found: " + shaderManifest));

    const std::string assimp = findOnPath("assimp").value_or("");
    addTool("fbx", !assimp.empty(), false, assimp,
            assimp.empty() ? "assimp not found; FBX import may be unavailable" : "assimp found");

    return report;
}

bool writePackFile(const std::filesystem::path& path, const std::string& packageName,
                   const std::string& version, Response& error) {
    std::ofstream stream(path, std::ios::binary | std::ios::trunc);
    if (!stream) {
        error = failure("project.new", "io_error", "cannot create " + path.string(),
                        static_cast<int>(ExitCode::Runtime));
        return false;
    }
    std::string text = "{\n";
    text += "  \"package\": \"" + packageName + "\",\n";
    text += "  \"version\": \"" + version + "\",\n";
    text += "  \"target\": \"windows\",\n";
    text += "  \"source\": \"Assets\",\n";
    text += "  \"cooked\": \"cooked\",\n";
    text += "  \"output\": \"build\",\n";
    text += "  \"compression\": \"lz4\",\n";
    text += "  \"collectors\": [\n";
    text += "    {\n";
    text += "      \"name\": \"main\",\n";
    text += "      \"type\": \"main\",\n";
    text += "      \"path\": \"\",\n";
    text += "      \"recursive\": true,\n";
    text += "      \"addressRule\": \"assetPath\"\n";
    text += "    }\n";
    text += "  ]\n";
    text += "}\n";
    stream << text;
    if (!stream) {
        error = failure("project.new", "io_error", "failed to write " + path.string(),
                        static_cast<int>(ExitCode::Runtime));
        return false;
    }
    return true;
}

struct TemplateAssets {
    hbn::asset::AssetGuid mesh{};
    hbn::asset::AssetGuid material{};
    std::string packageRoot;
};

std::string utf8Path(const std::filesystem::path& path) {
    const std::u8string value = path.u8string();
    return std::string(reinterpret_cast<const char*>(value.data()), value.size());
}

parcel::core::AssetGuid guidFrom(const std::string_view name) {
    const parcel::core::Hash256 hash = parcel::core::Sha256("hobi.template:" + std::string(name));
    std::array<std::byte, 16> bytes{};
    for (std::size_t index = 0; index < bytes.size(); ++index) {
        bytes[index] = static_cast<std::byte>(hash.bytes[index]);
    }
    return parcel::core::Guid128::FromBytes(std::span<const std::byte, 16>(bytes));
}

hbn::asset::AssetGuid toEngineGuid(const parcel::core::AssetGuid& source) {
    hbn::asset::AssetGuid result;
    for (std::size_t index = 0; index < result.bytes.size(); ++index) {
        result.bytes[index] = source.bytes[index];
    }
    return result;
}

bool writeBytes(const std::filesystem::path& path, const std::span<const std::byte> bytes,
                std::string& error) {
    std::error_code filesystemError;
    std::filesystem::create_directories(path.parent_path(), filesystemError);
    if (filesystemError) {
        error = "cannot create asset directory: " + filesystemError.message();
        return false;
    }
    std::ofstream stream(path, std::ios::binary | std::ios::trunc);
    if (!stream) {
        error = "cannot write asset: " + path.string();
        return false;
    }
    stream.write(reinterpret_cast<const char*>(bytes.data()),
                 static_cast<std::streamsize>(bytes.size()));
    if (!stream) {
        error = "failed to write asset: " + path.string();
        return false;
    }
    return true;
}

bool writeFallbackInputAsset(const std::filesystem::path& root, std::string& error) {
#if !defined(HBN_CLI_TEMPLATE_ROOT)
    (void)root;
    error = "default input asset is not configured in this build";
    return false;
#else
    const std::filesystem::path source =
        std::filesystem::path(HBN_CLI_TEMPLATE_ROOT) / "input" / "player.insys.json";
    std::error_code filesystemError;
    if (!std::filesystem::is_regular_file(source, filesystemError)) {
        error = "default input asset template is missing: " + source.string();
        return false;
    }
    for (const std::filesystem::path& destination :
         {root / "Assets" / "input" / "player.insys.json",
          root / "cooked" / "input" / "player.insysb"}) {
        std::filesystem::create_directories(destination.parent_path(), filesystemError);
        if (filesystemError) {
            error = "cannot create input directory: " + filesystemError.message();
            return false;
        }
        std::filesystem::copy_file(source, destination,
                                   std::filesystem::copy_options::overwrite_existing,
                                   filesystemError);
        if (filesystemError) {
            error = "cannot write fallback input asset: " + filesystemError.message();
            return false;
        }
    }
    return true;
#endif
}

bool copyTemplateFiles(const std::filesystem::path& root, const std::string& templateName,
                       std::string& error) {
#if !defined(HBN_CLI_TEMPLATE_ROOT) && !defined(HBN_CLI_TEMPLATE_DIR)
    (void)root;
    (void)templateName;
    error = "project templates are not configured in this build";
    return false;
#else
    const std::filesystem::path templateRoot =
#if defined(HBN_CLI_TEMPLATE_ROOT)
        std::filesystem::path(HBN_CLI_TEMPLATE_ROOT) / templateName;
#else
        templateName == "game" ? std::filesystem::path(HBN_CLI_TEMPLATE_DIR)
                               : std::filesystem::path{};
#endif
    std::error_code filesystemError;
    if (templateRoot.empty() || !std::filesystem::is_directory(templateRoot, filesystemError)) {
        error = "project template is not available: " + templateName;
        return false;
    }

    for (std::filesystem::recursive_directory_iterator iterator(
             templateRoot, std::filesystem::directory_options::skip_permission_denied,
             filesystemError);
         iterator != std::filesystem::recursive_directory_iterator(); ++iterator) {
        if (filesystemError) {
            error = "cannot inspect project template: " + filesystemError.message();
            return false;
        }
        if (!iterator->is_regular_file(filesystemError)) {
            if (filesystemError) {
                error = "cannot inspect project template file: " + filesystemError.message();
                return false;
            }
            continue;
        }
        const std::filesystem::path relative =
            std::filesystem::relative(iterator->path(), templateRoot, filesystemError);
        if (filesystemError || relative.empty()) {
            error = "cannot resolve project template file: " +
                    (filesystemError ? filesystemError.message() : iterator->path().string());
            return false;
        }
        const std::filesystem::path destination = root / relative;
        std::filesystem::create_directories(destination.parent_path(), filesystemError);
        if (filesystemError) {
            error = "cannot create template directory: " + filesystemError.message();
            return false;
        }
        std::filesystem::copy_file(iterator->path(), destination,
                                   std::filesystem::copy_options::overwrite_existing,
                                   filesystemError);
        if (filesystemError) {
            error = "cannot copy template " + relative.generic_string() + ": " +
                    filesystemError.message();
            return false;
        }
    }
    return true;
#endif
}

#if defined(HBN_CLI_HAS_ASSET_IMPORT)
bool parseEngineGuid(const std::string_view text, hbn::asset::AssetGuid& guid, std::string& error) {
    const auto parsed = parcel::core::Guid128::FromHex(text);
    if (!parsed) {
        error = parsed.GetError().ToString();
        return false;
    }
    guid = toEngineGuid(parsed.Value());
    return true;
}

bool createImportedTemplateAssets(const std::filesystem::path& root, const std::string& packageName,
                                  const std::string& version, TemplateAssets& assets,
                                  std::string& error) {
    (void)packageName;
    (void)version;

    hbn::asset_import::ImportOptions importOptions;
    importOptions.projectRoot = utf8Path(root);
    importOptions.sourceRoot = "Assets";
    importOptions.outputRoot = "cooked";
    importOptions.database = "import.db";
    importOptions.target = "windows";
    importOptions.jobs = 1;

    const hbn::asset_import::ImportSummary imported = hbn::asset_import::runImport(importOptions);
    if (!imported.ok()) {
        error = imported.error.empty()
                    ? std::to_string(imported.failed) + " template source(s) failed to import"
                    : imported.error;
        return false;
    }

    const std::filesystem::path metaPath =
        root / "Assets" / "Models" / "template_cube.gltf.parcelmeta";
    const hbn::asset_import::MetaDocument meta =
        hbn::asset_import::readMetaFile(utf8Path(metaPath));
    if (!meta.summary.valid) {
        error =
            meta.summary.error.empty() ? "template source metadata is invalid" : meta.summary.error;
        return false;
    }

    bool foundMesh = false;
    bool foundMaterial = false;
    for (const hbn::asset_import::MetaAsset& asset : meta.summary.assets) {
        if (asset.role == "mesh") {
            if (!parseEngineGuid(asset.guid, assets.mesh, error)) {
                return false;
            }
            foundMesh = true;
        } else if (asset.role == "material") {
            if (!parseEngineGuid(asset.guid, assets.material, error)) {
                return false;
            }
            foundMaterial = true;
        }
    }
    if (!foundMesh || !foundMaterial) {
        error = "template source did not produce a mesh and material";
        return false;
    }

    hbn::asset_import::PackOptions packOptions;
    packOptions.projectRoot = utf8Path(root);
    packOptions.configPath = "pack.json";
    packOptions.jobs = 1;
    const hbn::asset_import::PackSummary packed = hbn::asset_import::runPack(packOptions);
    if (!packed.ok()) {
        error = packed.error.empty() ? "template pack failed" : packed.error;
        return false;
    }

    std::error_code filesystemError;
    const std::filesystem::path relative =
        std::filesystem::relative(packed.outputDirectory, root, filesystemError);
    if (filesystemError) {
        error = "cannot resolve package root: " + filesystemError.message();
        return false;
    }
    assets.packageRoot = relative.generic_string();
    return true;
}
#endif

bool createProgrammaticTemplateAssets(const std::filesystem::path& root,
                                      const std::string& packageName, const std::string& version,
                                      TemplateAssets& assets, std::string& error);

bool createTemplateAssets(const std::filesystem::path& root, const std::string& packageName,
                          const std::string& version, const bool preferImported,
                          TemplateAssets& assets, std::string& error) {
#if defined(HBN_CLI_HAS_ASSET_IMPORT)
    if (preferImported && hbn::asset_import::capabilities().sourceImport &&
        hbn::asset_import::capabilities().pack) {
        return createImportedTemplateAssets(root, packageName, version, assets, error);
    }
#else
    (void)preferImported;
#endif
    return createProgrammaticTemplateAssets(root, packageName, version, assets, error);
}

bool createProgrammaticTemplateAssets(const std::filesystem::path& root,
                                      const std::string& packageName, const std::string& version,
                                      TemplateAssets& assets, std::string& error) {
    parcel::assets::TypeRegistry registry;
    const auto serializers = parcel::assets::RegisterStandardAssetSerializers(registry);
    if (!serializers) {
        error = serializers.GetError().ToString();
        return false;
    }

    const parcel::core::AssetGuid materialGuid = guidFrom("material");
    parcel::assets::MaterialAsset material;
    material.name = "TemplateCubeMaterial";
    material.type = parcel::assets::MaterialType::Lit;
    material.double_sided = true;
    material.base_color_factor = {0.20F, 0.65F, 0.95F, 1.0F};
    material.roughness = 0.65F;
    const auto materialBytes = parcel::assets::EncodeAssetBytes(material, registry);
    if (!materialBytes ||
        !writeBytes(root / "cooked" / "materials" / (materialGuid.ToHex() + ".prca"),
                    materialBytes.Value(), error)) {
        if (error.empty()) {
            error = materialBytes.GetError().ToString();
        }
        return false;
    }

    const parcel::core::AssetGuid meshGuid = guidFrom("mesh");
    parcel::assets::MeshAsset mesh;
    mesh.name = "TemplateCube";
    mesh.vertices.resize(8);
    mesh.vertices[0].position = {-0.5F, -0.5F, -0.5F};
    mesh.vertices[1].position = {0.5F, -0.5F, -0.5F};
    mesh.vertices[2].position = {0.5F, 0.5F, -0.5F};
    mesh.vertices[3].position = {-0.5F, 0.5F, -0.5F};
    mesh.vertices[4].position = {-0.5F, -0.5F, 0.5F};
    mesh.vertices[5].position = {0.5F, -0.5F, 0.5F};
    mesh.vertices[6].position = {0.5F, 0.5F, 0.5F};
    mesh.vertices[7].position = {-0.5F, 0.5F, 0.5F};
    for (parcel::assets::MeshVertex& vertex : mesh.vertices) {
        vertex.normal = {0.0F, 0.0F, 1.0F};
        vertex.tangent = {1.0F, 0.0F, 0.0F, 1.0F};
        vertex.texcoord0 = {vertex.position.x + 0.5F, vertex.position.y + 0.5F};
        vertex.texcoord1 = vertex.texcoord0;
    }
    mesh.indices = {0, 1, 2, 0, 2, 3, 4, 6, 5, 4, 7, 6, 0, 4, 5, 0, 5, 1,
                    3, 2, 6, 3, 6, 7, 0, 3, 7, 0, 7, 4, 1, 5, 6, 1, 6, 2};
    mesh.bounds = {.center = {0.0F, 0.0F, 0.0F}, .extents = {0.5F, 0.5F, 0.5F}};
    parcel::assets::SubMesh submesh;
    submesh.index_count = static_cast<std::uint32_t>(mesh.indices.size());
    submesh.bounds = mesh.bounds;
    mesh.sub_meshes.push_back(submesh);
    mesh.has_normals = true;
    mesh.has_tangents = true;
    mesh.has_uv0 = true;
    mesh.has_uv1 = true;
    const auto meshBytes = parcel::assets::EncodeAssetBytes(mesh, registry);
    if (!meshBytes || !writeBytes(root / "cooked" / "meshes" / (meshGuid.ToHex() + ".prca"),
                                  meshBytes.Value(), error)) {
        if (error.empty()) {
            error = meshBytes.GetError().ToString();
        }
        return false;
    }

    parcel::pack::PackConfig packConfig;
    packConfig.project_root = utf8Path(root);
    packConfig.cooked_root = utf8Path(root / "cooked");
    packConfig.output_root = utf8Path(root / "build");
    packConfig.package_name = packageName;
    packConfig.package_version = version;
    packConfig.target = "windows";
    packConfig.jobs = 1;
    for (const auto& [name, path] : std::array<std::tuple<const char*, const char*>, 2>{
             {{"materials", "materials"}, {"meshes", "meshes"}}}) {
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
        error = packResult.GetError().ToString();
        return false;
    }
    const std::filesystem::path output = packResult.Value().output_directory;
    std::error_code filesystemError;
    const std::filesystem::path relative = std::filesystem::relative(output, root, filesystemError);
    if (filesystemError) {
        error = "cannot resolve package root: " + filesystemError.message();
        return false;
    }
    assets.mesh = toEngineGuid(meshGuid);
    assets.material = toEngineGuid(materialGuid);
    assets.packageRoot = relative.generic_string();
    return true;
}

bool writeTemplateScene(const std::filesystem::path& root, const TemplateAssets& assets,
                        const bool includeScript, std::string& error) {
    hbn::editor::SceneDocument document;
    document.createNew();
    hbn::World& world = document.world();

    hbn::PersistentId sceneRoot;
    hbn::PersistentId player;
    for (const auto [entity, name] : world.registry().view<const hbn::Name>().each()) {
        if (name.value == "Scene") {
            sceneRoot = world.persistentId(entity);
        } else if (name.value == "Player") {
            player = world.persistentId(entity);
        }
    }

    world.commands().create(sceneRoot, [&world](const entt::entity entity) {
        world.registry().emplace<hbn::Name>(entity, hbn::Name{"Main Camera"});
        hbn::LocalTransform transform;
        transform.position = {0.0F, 0.0F, 4.0F};
        world.registry().emplace<hbn::LocalTransform>(entity, transform);
        hbn::Camera camera;
        camera.aspect = 16.0F / 9.0F;
        camera.clearColor = {0.02F, 0.02F, 0.08F, 1.0F};
        world.registry().emplace<hbn::Camera>(entity, camera);
    });

    world.commands().create(sceneRoot, [&world](const entt::entity entity) {
        world.registry().emplace<hbn::Name>(entity, hbn::Name{"Sun"});
        hbn::LocalTransform transform;
        transform.position = {0.0F, 3.0F, 2.0F};
        world.registry().emplace<hbn::LocalTransform>(entity, transform);
        hbn::Light light;
        light.type = hbn::LightType::Directional;
        light.intensity = 2.0F;
        world.registry().emplace<hbn::Light>(entity, light);
    });

    world.commands().create(sceneRoot, [&world, &assets, includeScript](const entt::entity entity) {
        world.registry().emplace<hbn::Name>(entity, hbn::Name{"Cube"});
        hbn::LocalTransform transform;
        transform.scale = {1.5F, 1.5F, 1.5F};
        world.registry().emplace<hbn::LocalTransform>(entity, transform);
        hbn::MeshRenderer renderer;
        renderer.mesh = assets.mesh;
        renderer.materials = {assets.material};
        world.registry().emplace<hbn::MeshRenderer>(entity, renderer);
        if (includeScript) {
            hbn::Script script;
            script.className = "Game.Scripts.SpinScript";
            world.registry().emplace<hbn::Script>(entity, script);
        }
    });

    if (includeScript && player.valid() && world.lookup(player) != entt::null) {
        const entt::entity entity = world.lookup(player);
        hbn::Script script;
        script.className = "Game.Scripts.SpinScript";
        world.registry().emplace_or_replace<hbn::Script>(entity, script);
    }

    world.endFrame(0.0F);
    return document.save((root / "scenes" / "main.hbnscene").string(), &error);
}

Response projectNew(const Options& options) {
    std::string target = options.value("dir");
    if (target.empty() && options.positionals.size() > 2U) {
        target = options.positionals[2];
    }
    std::string name = options.value("name");
    if (target.empty() && !name.empty()) {
        target = name;
    }
    if (target.empty()) {
        return failure("project.new", "invalid_argument",
                       "project.new requires a directory or --dir/--name",
                       static_cast<int>(ExitCode::Usage));
    }

    const std::filesystem::path root = absolutePath(target);
    if (name.empty()) {
        name = root.filename().string();
    }
    if (name.empty()) {
        return failure("project.new", "invalid_argument", "project name is empty",
                       static_cast<int>(ExitCode::Usage));
    }

    std::string templateName = options.value("template", "game");
    if (templateName.empty()) {
        templateName = "game";
    }
    if (templateName != "game" && templateName != "minimal") {
        return failure("project.new", "unsupported_argument",
                       "unsupported project template: " + templateName,
                       static_cast<int>(ExitCode::Usage));
    }
    const bool includeScript = templateName == "game";

    std::error_code code;
    if (std::filesystem::exists(root, code)) {
        if (!std::filesystem::is_directory(root, code)) {
            return failure("project.new", "validation_failed",
                           "project path is not a directory: " + root.string(),
                           static_cast<int>(ExitCode::Invalid));
        }
        if (!options.flag("force") && !std::filesystem::is_empty(root, code)) {
            return failure("project.new", "validation_failed",
                           "project directory is not empty: " + root.string(),
                           static_cast<int>(ExitCode::Invalid));
        }
    }

    JsonValue planned = makeObject();
    addMember(planned, "root", makeString(root.string()));
    addMember(planned, "projectFile", makeString((root / "hobi.project.json").string()));
    addMember(planned, "scene", makeString((root / "scenes" / "main.hbnscene").string()));
    addMember(planned, "plan", makeString((root / "plans" / "main.jsonl").string()));
    addMember(planned, "inputAsset",
              makeString((root / "Assets" / "input" / "player.insys.json").string()));
    addMember(planned, "inputCooked",
              makeString((root / "cooked" / "input" / "player.insysb").string()));
    addMember(planned, "name", makeString(name));
    addMember(planned, "template", makeString(templateName));
    addMember(planned, "dryRun", makeBool(options.dryRun()));
    if (options.dryRun()) {
        addMember(planned, "created", makeBool(false));
        return success("project.new", std::move(planned), "would create project " + root.string());
    }

    const auto create = std::filesystem::create_directories(root / "Assets", code);
    if (!create && code) {
        return failure("project.new", "io_error",
                       "failed to create project directories: " + code.message(),
                       static_cast<int>(ExitCode::Runtime));
    }
    std::filesystem::create_directories(root / "cooked", code);
    std::filesystem::create_directories(root / "Assets" / "input", code);
    std::filesystem::create_directories(root / "cooked" / "input", code);
    std::filesystem::create_directories(root / "user" / "input", code);
    std::filesystem::create_directories(root / "scripts", code);
    std::filesystem::create_directories(root / "scenes", code);
    std::filesystem::create_directories(root / "build", code);

    std::string message;
    hbn::InputActionAsset inputAsset;
    bool inputWritten = hbn::InputActionAsset::loadFromDefault(inputAsset, &message);
    if (inputWritten) {
        inputWritten =
            inputAsset.saveJson((root / "Assets" / "input" / "player.insys.json").string(),
                                &message) &&
            inputAsset.saveBinary((root / "cooked" / "input" / "player.insysb").string(), &message);
    }
    if (!inputWritten && !writeFallbackInputAsset(root, message)) {
        return failure("project.new", "input_failed",
                       "failed to write default input asset: " + message,
                       static_cast<int>(ExitCode::Runtime));
    }
    if (!copyTemplateFiles(root, templateName, message)) {
        return failure("project.new", "template_failed",
                       "failed to copy project template: " + message,
                       static_cast<int>(ExitCode::Runtime));
    }

    Response packError;
    if (!writePackFile(root / "pack.json", name, "0.1.0", packError)) {
        return packError;
    }

    TemplateAssets assets;
    if (!createTemplateAssets(root, name, "0.1.0", includeScript, assets, message)) {
        return failure("project.new", "asset_failed",
                       "failed to create template cube assets: " + message,
                       static_cast<int>(ExitCode::Runtime));
    }

    hbn::editor::ProjectConfig project;
    project.schema = 1;
    project.name = name;
    project.version = "0.1.0";
    project.scene = "scenes/main.hbnscene";
    project.assets.package = name;
    project.assets.version = project.version;
    project.assets.root = assets.packageRoot;
    project.input.asset = "Assets/input/player.insys.json";
    project.input.cooked = "cooked/input/player.insysb";
    project.input.overrides = "user/input/bindings.json";
    if (includeScript) {
        project.scripts.project = "scripts/Game.Scripts.csproj";
        project.scripts.output = "build/scripts";
        project.scripts.assembly = "build/scripts/Game.Scripts.dll";
    }

    const std::filesystem::path projectFile = root / "hobi.project.json";
    if (!project.save(projectFile.string(), &message)) {
        return failure("project.new", "save_failed",
                       "failed to write " + projectFile.string() + ": " + message,
                       static_cast<int>(ExitCode::Runtime));
    }

    if (!writeTemplateScene(root, assets, includeScript, message)) {
        return failure("project.new", "save_failed",
                       "failed to write " + (root / "scenes" / "main.hbnscene").string() + ": " +
                           message,
                       static_cast<int>(ExitCode::Runtime));
    }

    JsonValue result = std::move(planned);
    addMember(result, "created", makeBool(true));
    addMember(result, "assetsRoot", makeString(assets.packageRoot));
    if (includeScript) {
        addMember(result, "scriptsProject", makeString("scripts/Game.Scripts.csproj"));
    }
    return success("project.new", std::move(result), "created project " + root.string());
}

Response projectInfo(const Options& options) {
    hbn::editor::ProjectConfig project;
    Response error;
    if (!loadProject(options, project, error)) {
        return error;
    }

    JsonValue result = makeObject();
    addMember(result, "project", projectJson(project));

    hbn::editor::ToolchainConfig toolchain;
    bool toolchainLoaded = false;
    Response toolchainError;
    if (!loadToolchain(options, project, toolchain, toolchainLoaded, toolchainError)) {
        return toolchainError;
    }
    JsonValue toolchainValue = makeObject();
    addMember(toolchainValue, "loaded", makeBool(toolchainLoaded));
    if (toolchainLoaded) {
        addMember(toolchainValue, "file", makeString(toolchain.toolchainFile));
        addMember(toolchainValue, "buildDir", makeString(toolchain.buildDir));
        addMember(toolchainValue, "renderer", makeString(toolchain.renderer));
    }
    addMember(result, "toolchain", std::move(toolchainValue));
    return success("project.info", std::move(result), "project " + project.name);
}

Response projectValidate(const Options& options) {
    hbn::editor::ProjectConfig project;
    Response error;
    if (!loadProject(options, project, error)) {
        return error;
    }

    hbn::editor::ToolchainConfig toolchain;
    bool toolchainLoaded = false;
    if (!loadToolchain(options, project, toolchain, toolchainLoaded, error)) {
        return error;
    }
    const hbn::editor::ProjectDoctorReport report =
        project.doctor(toolchainLoaded ? &toolchain : nullptr);

    JsonValue result = makeObject();
    addMember(result, "project", projectJson(project));
    addMember(result, "doctor", doctorJson(report));

    SceneSession session;
    std::filesystem::path scenePath = project.resolve(project.scene);
    std::error_code code;
    bool sceneOk = std::filesystem::exists(scenePath, code);
    JsonValue scene = makeObject();
    addMember(scene, "path", makeString(scenePath.string()));
    if (sceneOk) {
        if (!openScene(options, session, error)) {
            if (JsonValue* value = mutableMember(error.json, "command"); value != nullptr) {
                *value = makeString("project.validate");
            }
            return error;
        }
        hbn::editor::SceneValidationReport sceneReport;
        const bool valid = session.assetsReady
                               ? session.document.validate(*session.assets, sceneReport)
                               : session.document.validate(sceneReport);
        sceneOk = valid;
        JsonValue issues = makeArray();
        for (const hbn::editor::SceneValidationIssue& issue : sceneReport.issues) {
            JsonValue item = makeObject();
            addMember(item, "severity",
                      makeString(issue.severity == hbn::editor::SceneIssueSeverity::Error
                                     ? "error"
                                     : "warning"));
            addMember(item, "code", makeString(issue.code));
            addMember(item, "message", makeString(issue.message));
            addMember(item, "entity", makeNumber(static_cast<double>(issue.entity.value)));
            addElement(issues, std::move(item));
        }
        addMember(scene, "ok", makeBool(valid));
        addMember(scene, "issues", std::move(issues));
    } else {
        sceneOk = false;
        addMember(scene, "ok", makeBool(false));
        addMember(scene, "issues", makeArray());
        addMember(scene, "error", makeString("scene file not found"));
    }
    addMember(result, "scene", std::move(scene));

    const bool ok = report.ok() && sceneOk;
    addMember(result, "ok", makeBool(ok));
    Response response = success("project.validate", std::move(result),
                                ok ? "project is valid" : "project validation failed");
    if (!ok) {
        markFailure(response, "validation_failed", "project validation failed",
                    static_cast<int>(ExitCode::Invalid));
    }
    return response;
}

Response projectDoctor(const Options& options) {
    hbn::editor::ProjectConfig project;
    Response error;
    if (!loadProject(options, project, error)) {
        return error;
    }

    hbn::editor::ToolchainConfig toolchain;
    bool toolchainLoaded = false;
    if (!loadToolchain(options, project, toolchain, toolchainLoaded, error)) {
        return error;
    }
    const hbn::editor::ProjectDoctorReport report =
        project.doctor(toolchainLoaded ? &toolchain : nullptr);
    DoctorToolsReport tools = collectDoctorTools(options, project, toolchain, toolchainLoaded);

    JsonValue result = doctorJson(report);
    addMember(result, "toolchainLoaded", makeBool(toolchainLoaded));
    if (toolchainLoaded) {
        addMember(result, "toolchainFile", makeString(toolchain.toolchainFile));
    }
    addMember(result, "tools", std::move(tools.tools));
    const bool ok = report.ok() && tools.requiredOk;
    Response response = success("project.doctor", std::move(result),
                                ok ? "doctor checks passed" : "doctor found problems");
    if (!ok) {
        markFailure(response, "validation_failed", "doctor found problems",
                    static_cast<int>(ExitCode::Invalid));
    }
    return response;
}

} // namespace

Response runProject(const Options& options) {
    const std::string subcommand =
        options.positionals.size() > 1U ? options.positionals[1] : std::string{};
    if (subcommand == "new") {
        return projectNew(options);
    }
    if (subcommand == "info") {
        return projectInfo(options);
    }
    if (subcommand == "validate") {
        return projectValidate(options);
    }
    if (subcommand == "doctor") {
        return projectDoctor(options);
    }
    return failure("project", "unknown_command",
                   "unknown project command: " + subcommand +
                       " (expected new, info, validate, doctor)",
                   static_cast<int>(ExitCode::Usage));
}

} // namespace hobi::cli
