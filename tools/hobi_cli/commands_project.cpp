#include "commands.hpp"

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
#include <filesystem>
#include <fstream>
#include <span>
#include <string_view>
#include <system_error>
#include <tuple>
#include <utility>
#include <vector>

namespace hobi::cli {
namespace {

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

bool writePackFile(const std::filesystem::path& path, Response& error) {
    std::error_code code;
    if (std::filesystem::exists(path, code)) {
        return true;
    }
    std::ofstream stream(path, std::ios::binary | std::ios::trunc);
    if (!stream) {
        error = failure("project.new", "io_error", "cannot create " + path.string(),
                        static_cast<int>(ExitCode::Runtime));
        return false;
    }
    stream << "{\n  \"schema\": 1\n}\n";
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

bool copyTemplateFiles(const std::filesystem::path& root, std::string& error) {
#if !defined(HBN_CLI_TEMPLATE_DIR)
    (void)root;
    error = "project templates are not configured in this build";
    return false;
#else
    const std::filesystem::path templateRoot = HBN_CLI_TEMPLATE_DIR;
    constexpr std::array<std::string_view, 5> files{"AGENTS.md", ".gitignore", "plans/main.jsonl",
                                                    "scripts/Game.Scripts.csproj",
                                                    "scripts/SpinScript.cs"};
    for (const std::string_view relative : files) {
        const std::filesystem::path source = templateRoot / std::filesystem::path(relative);
        const std::filesystem::path destination = root / std::filesystem::path(relative);
        std::error_code filesystemError;
        std::filesystem::create_directories(destination.parent_path(), filesystemError);
        if (filesystemError) {
            error = "cannot create template directory: " + filesystemError.message();
            return false;
        }
        std::filesystem::copy_file(source, destination,
                                   std::filesystem::copy_options::overwrite_existing,
                                   filesystemError);
        if (filesystemError) {
            error =
                "cannot copy template " + std::string(relative) + ": " + filesystemError.message();
            return false;
        }
    }
    return true;
#endif
}

bool createTemplateAssets(const std::filesystem::path& root, const std::string& packageName,
                          const std::string& version, TemplateAssets& assets, std::string& error) {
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
                        std::string& error) {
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

    world.commands().create(sceneRoot, [&world, &assets](const entt::entity entity) {
        world.registry().emplace<hbn::Name>(entity, hbn::Name{"Cube"});
        hbn::LocalTransform transform;
        transform.scale = {1.5F, 1.5F, 1.5F};
        world.registry().emplace<hbn::LocalTransform>(entity, transform);
        hbn::MeshRenderer renderer;
        renderer.mesh = assets.mesh;
        renderer.materials = {assets.material};
        world.registry().emplace<hbn::MeshRenderer>(entity, renderer);
        hbn::Script script;
        script.className = "Game.Scripts.SpinScript";
        world.registry().emplace<hbn::Script>(entity, script);
    });

    if (player.valid() && world.lookup(player) != entt::null) {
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
    if (templateName != "game") {
        return failure("project.new", "unsupported_argument",
                       "unsupported project template: " + templateName,
                       static_cast<int>(ExitCode::Usage));
    }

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
    std::filesystem::create_directories(root / "scripts", code);
    std::filesystem::create_directories(root / "scenes", code);
    std::filesystem::create_directories(root / "build", code);

    std::string message;
    if (!copyTemplateFiles(root, message)) {
        return failure("project.new", "template_failed",
                       "failed to copy project template: " + message,
                       static_cast<int>(ExitCode::Runtime));
    }

    TemplateAssets assets;
    if (!createTemplateAssets(root, name, "0.1.0", assets, message)) {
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
    project.scripts.project = "scripts/Game.Scripts.csproj";
    project.scripts.output = "build/scripts";
    project.scripts.assembly = "build/scripts/Game.Scripts.dll";

    const std::filesystem::path projectFile = root / "hobi.project.json";
    if (!project.save(projectFile.string(), &message)) {
        return failure("project.new", "save_failed",
                       "failed to write " + projectFile.string() + ": " + message,
                       static_cast<int>(ExitCode::Runtime));
    }
    Response packError;
    if (!writePackFile(root / "pack.json", packError)) {
        return packError;
    }

    if (!writeTemplateScene(root, assets, message)) {
        return failure("project.new", "save_failed",
                       "failed to write " + (root / "scenes" / "main.hbnscene").string() + ": " +
                           message,
                       static_cast<int>(ExitCode::Runtime));
    }

    JsonValue result = std::move(planned);
    addMember(result, "created", makeBool(true));
    addMember(result, "assetsRoot", makeString(assets.packageRoot));
    addMember(result, "scriptsProject", makeString("scripts/Game.Scripts.csproj"));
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

    JsonValue result = doctorJson(report);
    addMember(result, "toolchainLoaded", makeBool(toolchainLoaded));
    if (toolchainLoaded) {
        addMember(result, "toolchainFile", makeString(toolchain.toolchainFile));
    }
    Response response = success("project.doctor", std::move(result),
                                report.ok() ? "doctor checks passed" : "doctor found problems");
    if (!report.ok()) {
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
