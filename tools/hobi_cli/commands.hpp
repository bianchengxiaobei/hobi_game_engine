#pragma once

#include "cli.hpp"

#include <hbn/asset/asset.hpp>
#include <hbn/editor/editor_command_service.hpp>
#include <hbn/editor/editor_project.hpp>
#include <hbn/editor/editor_scene_document.hpp>

#include <filesystem>
#include <memory>
#include <string>

namespace hobi::cli {

struct SceneSession {
    hbn::editor::ProjectConfig project;
    hbn::editor::SceneDocument document;
    std::unique_ptr<hbn::asset::AssetService> assets;
    std::string scenePath;
    std::string assetWarning;
    bool assetsReady = false;
};

bool findProjectFile(const Options& options, std::filesystem::path& path, Response& error);
bool loadProject(const Options& options, hbn::editor::ProjectConfig& project, Response& error);
bool openScene(const Options& options, SceneSession& session, Response& error);
bool saveScene(SceneSession& session, Response& error);
bool loadToolchain(const Options& options, const hbn::editor::ProjectConfig& project,
                   hbn::editor::ToolchainConfig& toolchain, bool& loaded, Response& error);

JsonValue projectJson(const hbn::editor::ProjectConfig& project);
JsonValue settingsJson(const hbn::scene::SceneSettingsReferences& settings);

Response executeSceneCommand(const Options& options, std::string command, JsonValue args,
                             bool writes);

Response runSchema(const Options& options);
Response runProject(const Options& options);
Response runScene(const Options& options);
Response runEntity(const Options& options);
Response runComponent(const Options& options);
Response runBatch(const Options& options);
Response runScript(const Options& options);
Response runAnimator(const Options& options);
Response runAnimator(const Options& options, SceneSession& session);
Response runRuntime(const Options& options);
Response runAsset(const Options& options);
Response runInput(const Options& options);
Response runPackage(const Options& options);
Response runRelease(const Options& options);

} // namespace hobi::cli
