#pragma once

#include <cstdint>
#include <string>

namespace hbn::game {

struct SceneRuntimeOptions {
    std::string scene;
    std::string assetsRoot;
    std::string package = "hbn_sample";
    std::string scriptAssembly;
    std::string scriptRuntimeConfig;
    std::string scriptBootstrap;
    std::string screenshot;
    std::string reportJson;
    std::string inputAsset;
    std::string inputOverrides;
    std::string inputPlan;
    std::string inputReport;
    std::string inputTrace;
    bool strictPlan = false;
    std::string language;
    std::string languageSettings;
    std::string languagesRoot;
    std::string defaultLocale;

    bool headless = true;
    bool realtime = false;
    bool audio = true;
    std::uint32_t width = 640;
    std::uint32_t height = 360;
    std::uint64_t frames = 3;
    double fixedDelta = 1.0 / 60.0;
    std::int32_t expectScriptInstances = -1;
    std::int32_t expectSceneObjects = -1;
};

int runSceneRuntime(const SceneRuntimeOptions& options);

} // namespace hbn::game
