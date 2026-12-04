#include "asset_scene.hpp"
#include "game_console.hpp"
#if defined(HBN_GAME_HAS_SCENE_RUNTIME)
#include "scene_runtime.hpp"
#include <hbn/session/script_runtime_bindings.hpp>
#endif

#if defined(HBN_HAS_HBG) || defined(HBN_HAS_HDRP)
#include "app/debug_ui.h"
#include "app/window.h"
#endif

#include <hbn/app/frame_loop.hpp>
#include <hbn/audio/audio.hpp>
#include <hbn/core/jobs.hpp>
#include <hbn/core/log.hpp>
#include <hbn/diagnostics/debug_cvars.hpp>
#include <hbn/physics/physics.hpp>
#if defined(HBN_HAS_PHYSICS2D)
#include <hbn/physics2d/physics2d.hpp>
#endif
#include <hbn/platform/paths.hpp>
#include <hbn/plugin/plugin_library_cache.hpp>
#include <hbn/plugin/plugin_manager.hpp>
#include <hbn/plugin/sandbox_plugin_runtime.hpp>
#include <hbn/render/debug_draw.hpp>
#include <hbn/render/ecs_bridge.hpp>
#include <hbn/render/render_device.hpp>
#include <hbn/render/render_submit.hpp>
#include <hbn/render/transform.hpp>
#include <hbn/scene/components.hpp>
#include <hbn/scene/occlusion_query.hpp>
#include <hbn/scene/scene_resolve.hpp>
#include <hbn/script_csharp/script_compiler.hpp>
#include <hbn/script_csharp/script_hot_reload.hpp>
#include <hbn/script_csharp/script_service.hpp>
#include <hbn/script_csharp/script_system.hpp>
#if defined(HBN_HAS_VIDEO)
#include <hbn/video/video.hpp>
#endif

#if defined(HBN_GAME_HAS_STREAMING)
#include <hbn/streaming/hlod_proxy_system.hpp>
#include <hbn/streaming/world_runtime.hpp>
#endif
#if defined(HBN_GAME_HAS_VEGETATION)
#include <hbn/vegetation/vegetation_runtime.hpp>
#endif
#if defined(HBN_GAME_HAS_TERRAIN)
#include <hbn/terrain/terrain_height_sampler.hpp>
#include <hbn/terrain/terrain_loader.hpp>
#endif
#if defined(HBN_GAME_HAS_WATER)
#include <hbn/water/water_runtime.hpp>
#endif

#if defined(HBN_LINK_SIBLING_MODULES)
#include <anim/skeleton/Skeleton.h>
#include <cinerig/cinerig.hpp>
#include <insys/control_path.h>
#include <parcel/assets/asset.hpp>
#include <parcel/core/guid.hpp>
#include <parcel/runtime/asset_system.hpp>
#include <parcel/scene/scene_data.hpp>
#include <parcel/serialize/format.hpp>
#include <timeline/Version.h>
#endif

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <thread>
#include <unordered_map>
#include <utility>
#include <vector>

namespace hbn::vegetation {
class VegetationRuntime;
}
namespace hbn::water {
class WaterRuntime;
} // namespace hbn::water

namespace {

int parseFrames(const char* value) {
    const int frames = std::atoi(value);
    return frames > 0 ? frames : 3;
}

bool parsePositiveDouble(const char* text, double& value) {
    char* end = nullptr;
    const double parsed = std::strtod(text, &end);
    if (end == text || *end != '\0' || !std::isfinite(parsed) || parsed <= 0.0) {
        return false;
    }
    value = parsed;
    return true;
}

bool parseVec3(const char* text, hbn::Vec3& value) {
    double components[3] = {0.0, 0.0, 0.0};
    const char* cursor = text;
    for (int index = 0; index < 3; ++index) {
        char* end = nullptr;
        components[index] = std::strtod(cursor, &end);
        if (end == cursor || !std::isfinite(components[index])) {
            return false;
        }
        if (index < 2) {
            if (*end != ',') {
                return false;
            }
            cursor = end + 1;
        } else if (*end != '\0') {
            return false;
        }
    }
    value = hbn::Vec3{static_cast<float>(components[0]), static_cast<float>(components[1]),
                      static_cast<float>(components[2])};
    return true;
}

std::filesystem::path executableDirectory(const char* argv0) {
    std::error_code error;
    const std::filesystem::path executable = std::filesystem::absolute(argv0, error);
    return error ? std::filesystem::current_path(error) : executable.parent_path();
}

std::vector<std::byte> readBytes(const std::string& path) {
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        return {};
    }
    file.seekg(0, std::ios::end);
    const std::streamoff size = file.tellg();
    if (size <= 0) {
        return {};
    }
    file.seekg(0, std::ios::beg);
    std::vector<char> chars(static_cast<std::size_t>(size));
    file.read(chars.data(), size);
    std::vector<std::byte> bytes(chars.size());
    std::transform(chars.begin(), chars.end(), bytes.begin(),
                   [](const char value) { return static_cast<std::byte>(value); });
    return bytes;
}

float resolveAudioOcclusion(hbn::scene::SceneOcclusionQuery& query,
                            const hbn::PersistentId sourceId, const hbn::Vec3 source,
                            const hbn::Vec3 listener) {
    const hbn::Vec3 direction{source.x - listener.x, source.y - listener.y, source.z - listener.z};
    const float distance = std::sqrt(direction.x * direction.x + direction.y * direction.y +
                                     direction.z * direction.z);
    if (distance <= 1.0e-4f) {
        return 0.0f;
    }
    hbn::camera::CameraOcclusionHit hit;
    return query.raycast(listener, direction, distance, 1U, sourceId, &hit) ? 1.0f : 0.0f;
}

} // namespace

int main(int argc, char** argv) {
    bool headless = true;
    bool realtime = false;
    bool sceneRuntime = false;
    bool expectScene = false;
    bool enableAudio = true;
    bool consoleEnabled = false;
    bool consoleRequested = false;
#if !defined(NDEBUG)
    consoleEnabled = true;
#endif
    int frames = 3;
    double assetBudgetMs = 2.0;
    bool assetBudgetSpecified = false;
    double maxSceneUpdateMs = 0.0;
    std::string assetRoot;
    std::string package = "hbn_sample";
    std::string vfxEffect;
    std::string scenePath;
    std::string sceneAssetAddress;
    int vfxExpectParticles = 0;
    int vfxExpectGpu = 0;
    bool render = false;
    int expectSceneObjects = -1;
    int expectAnimationSamples = -1;
    double expectAnimationMotion = -1.0;
    std::string screenshotPath;
    std::string reportJsonPath;
    std::string scriptAssemblyPath;
    std::string scriptRuntimeConfigPath;
    std::string scriptBootstrapPath;
    std::string scriptProjectPath;
    std::string scriptOutputDirectory;
    std::string scriptClass;
    int scriptExpectInstances = -1;
    bool scriptCompile = false;
    bool scriptWatch = false;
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
    std::string worldFile;
    hbn::Vec3 worldPosition{0.0f, 0.0f, 0.0f};
    int expectWorldCells = -1;
    std::vector<std::string> consoleExecCommands;
    std::vector<std::string> pluginPaths;
    std::string pluginManifest;
    bool pluginsEnabled = true;
    std::vector<std::string> sandboxPluginPaths;
    std::vector<std::string> sandboxPluginRoots;
    std::vector<std::string> sandboxAssetRoots;
    std::vector<hbn::platform::ChildProcessNetworkCapability> sandboxNetworkCapabilities;
    std::string sandboxHostPath;
    bool sandboxAppContainer = false;
    for (int index = 1; index < argc; ++index) {
        if (std::strcmp(argv[index], "--headless") == 0) {
            headless = true;
        } else if (std::strcmp(argv[index], "--window") == 0) {
            headless = false;
        } else if (std::strcmp(argv[index], "--realtime") == 0) {
            realtime = true;
        } else if (std::strcmp(argv[index], "--scene-runtime") == 0) {
            sceneRuntime = true;
        } else if (std::strcmp(argv[index], "--expect-scene") == 0) {
            expectScene = true;
        } else if (std::strcmp(argv[index], "--no-audio") == 0) {
            enableAudio = false;
        } else if (std::strncmp(argv[index], "--frames=", 9) == 0) {
            frames = parseFrames(argv[index] + 9);
        } else if (std::strncmp(argv[index], "--assets-root=", 14) == 0) {
            assetRoot = argv[index] + 14;
        } else if (std::strncmp(argv[index], "--package=", 10) == 0) {
            package = argv[index] + 10;
        } else if (std::strncmp(argv[index], "--vfx-effect=", 13) == 0) {
            vfxEffect = argv[index] + 13;
        } else if (std::strncmp(argv[index], "--scene=", 8) == 0) {
            scenePath = argv[index] + 8;
        } else if (std::strncmp(argv[index], "--scene-asset=", 14) == 0) {
            sceneAssetAddress = argv[index] + 14;
        } else if (std::strncmp(argv[index], "--input-asset=", 14) == 0) {
            inputAsset = argv[index] + 14;
        } else if (std::strncmp(argv[index], "--input-overrides=", 18) == 0) {
            inputOverrides = argv[index] + 18;
        } else if (std::strncmp(argv[index], "--input-plan=", 13) == 0) {
            inputPlan = argv[index] + 13;
        } else if (std::strncmp(argv[index], "--input-report=", 15) == 0) {
            inputReport = argv[index] + 15;
        } else if (std::strncmp(argv[index], "--input-trace=", 14) == 0) {
            inputTrace = argv[index] + 14;
        } else if (std::strcmp(argv[index], "--strict-plan") == 0) {
            strictPlan = true;
        } else if (std::strncmp(argv[index], "--language=", 11) == 0) {
            language = argv[index] + 11;
        } else if (std::strncmp(argv[index], "--language-settings=", 20) == 0) {
            languageSettings = argv[index] + 20;
        } else if (std::strncmp(argv[index], "--languages-root=", 17) == 0) {
            languagesRoot = argv[index] + 17;
        } else if (std::strncmp(argv[index], "--default-locale=", 17) == 0) {
            defaultLocale = argv[index] + 17;
        } else if (std::strncmp(argv[index], "--vfx-expect-particles=", 23) == 0) {
            vfxExpectParticles = std::atoi(argv[index] + 23);
        } else if (std::strncmp(argv[index], "--vfx-expect-gpu=", 17) == 0) {
            vfxExpectGpu = std::atoi(argv[index] + 17);
        } else if (std::strcmp(argv[index], "--render") == 0) {
            render = true;
        } else if (std::strncmp(argv[index], "--expect-scene-objects=", 23) == 0) {
            expectSceneObjects = std::atoi(argv[index] + 23);
        } else if (std::strncmp(argv[index], "--expect-animation-samples=", 27) == 0) {
            expectAnimationSamples = std::atoi(argv[index] + 27);
        } else if (std::strncmp(argv[index], "--expect-animation-motion=", 26) == 0) {
            expectAnimationMotion = std::atof(argv[index] + 26);
        } else if (std::strncmp(argv[index], "--screenshot=", 13) == 0) {
            screenshotPath = argv[index] + 13;
        } else if (std::strncmp(argv[index], "--report-json=", 14) == 0) {
            reportJsonPath = argv[index] + 14;
        } else if (std::strncmp(argv[index], "--asset-budget-ms=", 18) == 0) {
            if (!parsePositiveDouble(argv[index] + 18, assetBudgetMs)) {
                std::fprintf(stderr, "--asset-budget-ms must be positive\n");
                return 2;
            }
            assetBudgetSpecified = true;
        } else if (std::strncmp(argv[index], "--max-scene-update-ms=", 22) == 0) {
            if (!parsePositiveDouble(argv[index] + 22, maxSceneUpdateMs)) {
                std::fprintf(stderr, "--max-scene-update-ms must be positive\n");
                return 2;
            }
        } else if (std::strcmp(argv[index], "--script-compile") == 0) {
            scriptCompile = true;
        } else if (std::strcmp(argv[index], "--script-watch") == 0) {
            scriptWatch = true;
        } else if (std::strncmp(argv[index], "--script-project=", 17) == 0) {
            scriptProjectPath = argv[index] + 17;
        } else if (std::strncmp(argv[index], "--script-output-dir=", 20) == 0) {
            scriptOutputDirectory = argv[index] + 20;
        } else if (std::strncmp(argv[index], "--script-assembly=", 18) == 0) {
            scriptAssemblyPath = argv[index] + 18;
        } else if (std::strncmp(argv[index], "--script-runtime-config=", 24) == 0) {
            scriptRuntimeConfigPath = argv[index] + 24;
        } else if (std::strncmp(argv[index], "--script-bootstrap=", 19) == 0) {
            scriptBootstrapPath = argv[index] + 19;
        } else if (std::strncmp(argv[index], "--script-class=", 15) == 0) {
            scriptClass = argv[index] + 15;
        } else if (std::strncmp(argv[index], "--script-expect-instances=", 26) == 0) {
            scriptExpectInstances = std::atoi(argv[index] + 26);
        } else if (std::strncmp(argv[index], "--world-file=", 13) == 0) {
            worldFile = argv[index] + 13;
        } else if (std::strncmp(argv[index], "--world=", 8) == 0) {
            worldFile = argv[index] + 8;
        } else if (std::strncmp(argv[index], "--world-position=", 17) == 0) {
            if (!parseVec3(argv[index] + 17, worldPosition)) {
                std::fprintf(stderr, "--world-position must be x,y,z\n");
                return 2;
            }
        } else if (std::strncmp(argv[index], "--expect-world-cells=", 21) == 0) {
            expectWorldCells = std::atoi(argv[index] + 21);
        } else if (std::strcmp(argv[index], "--console") == 0) {
            consoleEnabled = true;
            consoleRequested = true;
        } else if (std::strncmp(argv[index], "--console-exec=", 15) == 0) {
            consoleExecCommands.emplace_back(argv[index] + 15);
        } else if (std::strncmp(argv[index], "--plugin=", 9) == 0) {
            pluginPaths.emplace_back(argv[index] + 9);
        } else if (std::strncmp(argv[index], "--plugin-manifest=", 18) == 0) {
            pluginManifest = argv[index] + 18;
        } else if (std::strcmp(argv[index], "--no-plugins") == 0) {
            pluginsEnabled = false;
        } else if (std::strncmp(argv[index], "--sandbox-plugin=", 17) == 0) {
            sandboxPluginPaths.emplace_back(argv[index] + 17);
        } else if (std::strncmp(argv[index], "--sandbox-plugin-root=", 22) == 0) {
            sandboxPluginRoots.emplace_back(argv[index] + 22);
        } else if (std::strncmp(argv[index], "--sandbox-asset-root=", 21) == 0) {
            sandboxAssetRoots.emplace_back(argv[index] + 21);
        } else if (std::strncmp(argv[index], "--sandbox-host=", 15) == 0) {
            sandboxHostPath = argv[index] + 15;
        } else if (std::strncmp(argv[index], "--sandbox-network=", 18) == 0) {
            const std::optional<hbn::platform::ChildProcessNetworkCapability> capability =
                hbn::platform::parseChildProcessNetworkCapability(argv[index] + 18);
            if (!capability.has_value()) {
                std::fprintf(stderr, "unknown sandbox network capability: %s\n", argv[index] + 18);
                return 2;
            }
            sandboxNetworkCapabilities.push_back(*capability);
        } else if (std::strcmp(argv[index], "--sandbox-appcontainer") == 0) {
            sandboxAppContainer = true;
        } else {
            std::fprintf(stderr, "unknown argument: %s\n", argv[index]);
            return 2;
        }
    }
#if defined(HBN_GAME_HAS_SCENE_RUNTIME)
    constexpr bool sceneRuntimeAvailable = true;
#else
    constexpr bool sceneRuntimeAvailable = false;
#endif
    const char* legacySceneOption = nullptr;
    if (!sceneAssetAddress.empty()) {
        legacySceneOption = "--scene-asset";
    } else if (!vfxEffect.empty()) {
        legacySceneOption = "--vfx-effect";
    } else if (!worldFile.empty()) {
        legacySceneOption = "--world-file";
    } else if (scriptCompile || scriptWatch) {
        legacySceneOption = "--script-compile/--script-watch";
    } else if (!scriptClass.empty()) {
        legacySceneOption = "--script-class";
    } else if (expectScene) {
        legacySceneOption = "--expect-scene";
    } else if (expectAnimationSamples >= 0) {
        legacySceneOption = "--expect-animation-samples";
    } else if (expectAnimationMotion >= 0.0) {
        legacySceneOption = "--expect-animation-motion";
    } else if (expectWorldCells >= 0) {
        legacySceneOption = "--expect-world-cells";
    } else if (vfxExpectParticles > 0) {
        legacySceneOption = "--vfx-expect-particles";
    } else if (vfxExpectGpu > 0) {
        legacySceneOption = "--vfx-expect-gpu";
    } else if (!pluginPaths.empty() || !pluginManifest.empty()) {
        legacySceneOption = "--plugin/--plugin-manifest";
    } else if (!sandboxPluginPaths.empty() || !sandboxPluginRoots.empty() ||
               !sandboxAssetRoots.empty() || !sandboxHostPath.empty() ||
               !sandboxNetworkCapabilities.empty() || sandboxAppContainer) {
        legacySceneOption = "sandbox plugin options";
    } else if (assetBudgetSpecified || maxSceneUpdateMs > 0.0) {
        legacySceneOption = "--asset-budget-ms/--max-scene-update-ms";
    }

    if (sceneRuntime && !sceneRuntimeAvailable) {
        std::fprintf(stderr, "scene runtime requires HBN_ENABLE_SESSION\n");
        return 2;
    }
    if (sceneRuntime && legacySceneOption != nullptr) {
        std::fprintf(stderr,
                     "--scene-runtime cannot be combined with %s; the option is supported only by "
                     "the legacy game path\n",
                     legacySceneOption);
        return 2;
    }
    const bool useSceneRuntime =
        sceneRuntimeAvailable &&
        (sceneRuntime || (!scenePath.empty() && legacySceneOption == nullptr));

    if (!inputPlan.empty() && !useSceneRuntime) {
        std::fprintf(stderr, "--input-plan requires --scene-runtime or --scene\n");
        return 2;
    }
    if (inputPlan.empty() && (!inputReport.empty() || !inputTrace.empty() || strictPlan)) {
        std::fprintf(stderr, "--input-report/--input-trace/--strict-plan require --input-plan\n");
        return 2;
    }
    if (expectScene && assetRoot.empty()) {
        std::fprintf(stderr, "--expect-scene requires --assets-root\n");
        return 2;
    }
    if (!vfxEffect.empty() && assetRoot.empty()) {
        std::fprintf(stderr, "--vfx-effect requires --assets-root\n");
        return 2;
    }
    if (!scenePath.empty() && assetRoot.empty() && !useSceneRuntime) {
        std::fprintf(stderr, "--scene requires --assets-root\n");
        return 2;
    }
    if (!sceneAssetAddress.empty() && assetRoot.empty()) {
        std::fprintf(stderr, "--scene-asset requires --assets-root\n");
        return 2;
    }
    if (!scenePath.empty() && !sceneAssetAddress.empty()) {
        std::fprintf(stderr, "--scene and --scene-asset are mutually exclusive\n");
        return 2;
    }
    if (!scenePath.empty() && !vfxEffect.empty()) {
        std::fprintf(stderr, "--scene and --vfx-effect are mutually exclusive\n");
        return 2;
    }
    if (!sceneAssetAddress.empty() && !vfxEffect.empty()) {
        std::fprintf(stderr, "--scene-asset and --vfx-effect are mutually exclusive\n");
        return 2;
    }
    if (vfxExpectParticles < 0) {
        std::fprintf(stderr, "--vfx-expect-particles must be non-negative\n");
        return 2;
    }
    if (vfxExpectGpu < 0) {
        std::fprintf(stderr, "--vfx-expect-gpu must be non-negative\n");
        return 2;
    }
    if (vfxExpectGpu > 0 && vfxEffect.empty() && scenePath.empty() && sceneAssetAddress.empty()) {
        std::fprintf(stderr, "--vfx-expect-gpu requires --vfx-effect or --scene\n");
        return 2;
    }
    if (vfxExpectParticles > 0 && vfxEffect.empty() && scenePath.empty() &&
        sceneAssetAddress.empty()) {
        std::fprintf(stderr, "--vfx-expect-particles requires --vfx-effect or --scene\n");
        return 2;
    }
    if (expectSceneObjects < -1) {
        std::fprintf(stderr, "--expect-scene-objects must be non-negative\n");
        return 2;
    }
    if (expectSceneObjects >= 0 && !expectScene && !useSceneRuntime) {
        std::fprintf(stderr, "--expect-scene-objects requires --expect-scene\n");
        return 2;
    }
    if (expectAnimationSamples < -1) {
        std::fprintf(stderr, "--expect-animation-samples must be non-negative\n");
        return 2;
    }
    if (expectAnimationSamples >= 0 && scenePath.empty() && sceneAssetAddress.empty()) {
        std::fprintf(stderr, "--expect-animation-samples requires --scene or --scene-asset\n");
        return 2;
    }
    if (!std::isfinite(expectAnimationMotion) || expectAnimationMotion < -1.0) {
        std::fprintf(stderr, "--expect-animation-motion must be non-negative\n");
        return 2;
    }
    if (expectAnimationMotion >= 0.0 && scenePath.empty() && sceneAssetAddress.empty()) {
        std::fprintf(stderr, "--expect-animation-motion requires --scene or --scene-asset\n");
        return 2;
    }
    if (render && headless) {
        std::fprintf(stderr, "--render requires --window\n");
        return 2;
    }
    if (render && vfxEffect.empty() && scenePath.empty() && sceneAssetAddress.empty()) {
        std::fprintf(stderr, "--render requires --vfx-effect or --scene\n");
        return 2;
    }
    if (!screenshotPath.empty() && !render && !useSceneRuntime) {
        std::fprintf(stderr, "--screenshot requires --render\n");
        return 2;
    }
    if (!screenshotPath.empty()) {
        std::error_code removeError;
        std::filesystem::remove(screenshotPath, removeError);
    }
    if (scriptWatch && !scriptCompile) {
        std::fprintf(stderr, "--script-watch requires --script-compile\n");
        return 2;
    }
    if (scriptCompile &&
        (scriptProjectPath.empty() || scriptOutputDirectory.empty() || scriptClass.empty())) {
        std::fprintf(stderr, "--script-compile requires --script-project, --script-output-dir, and "
                             "--script-class\n");
        return 2;
    }
    if (!scriptClass.empty() && (scriptRuntimeConfigPath.empty() || scriptBootstrapPath.empty() ||
                                 (!scriptCompile && scriptAssemblyPath.empty()))) {
        std::fprintf(stderr, "--script-class requires --script-assembly (or --script-compile), "
                             "--script-runtime-config, and --script-bootstrap\n");
        return 2;
    }
    if (scriptExpectInstances >= 0 && scriptClass.empty() && !useSceneRuntime) {
        std::fprintf(stderr, "--script-expect-instances requires --script-class\n");
        return 2;
    }
    if (expectWorldCells >= 0 && worldFile.empty()) {
        std::fprintf(stderr, "--expect-world-cells requires --world or --world-file\n");
        return 2;
    }
    if (!sandboxPluginPaths.empty() && !pluginsEnabled) {
        std::fprintf(stderr, "--sandbox-plugin cannot be combined with --no-plugins\n");
        return 2;
    }
    if (!sandboxPluginRoots.empty() && sandboxPluginPaths.empty()) {
        std::fprintf(stderr, "--sandbox-plugin-root requires --sandbox-plugin\n");
        return 2;
    }
    if (!sandboxNetworkCapabilities.empty() && !sandboxAppContainer) {
        std::fprintf(stderr, "--sandbox-network requires --sandbox-appcontainer\n");
        return 2;
    }
#if !defined(HBN_GAME_HAS_STREAMING)
    if (!worldFile.empty()) {
        std::fprintf(stderr, "--world-file requires HBN_ENABLE_STREAMING\n");
        return 2;
    }
#endif

    if (useSceneRuntime) {
#if defined(HBN_GAME_HAS_SCENE_RUNTIME)
        hbn::game::SceneRuntimeOptions options;
        options.scene = scenePath;
        options.assetsRoot = assetRoot;
        options.package = package;
        options.scriptAssembly = scriptAssemblyPath;
        options.scriptRuntimeConfig = scriptRuntimeConfigPath;
        options.scriptBootstrap = scriptBootstrapPath;
        options.screenshot = screenshotPath;
        options.reportJson = reportJsonPath;
        options.inputAsset = inputAsset;
        options.inputOverrides = inputOverrides;
        options.inputPlan = inputPlan;
        options.inputReport = inputReport;
        options.inputTrace = inputTrace;
        options.strictPlan = strictPlan;
        options.language = language;
        options.languageSettings = languageSettings;
        options.languagesRoot = languagesRoot;
        options.defaultLocale = defaultLocale;
        options.headless = headless;
        options.realtime = realtime;
        options.audio = enableAudio;
        options.width = 640;
        options.height = 360;
        options.frames = static_cast<std::uint64_t>(frames);
        options.expectScriptInstances = scriptExpectInstances;
        options.expectSceneObjects = expectSceneObjects;
        return hbn::game::runSceneRuntime(options);
#else
        std::fprintf(stderr, "scene runtime requires HBN_ENABLE_SESSION\n");
        return 2;
#endif
    }

    std::string jobsError;
    if (!hbn::jobs::initializeFromEnvironment(&jobsError)) {
        std::fprintf(stderr, "job system initialization failed: %s\n", jobsError.c_str());
        return 2;
    }
    struct JobsShutdown {
        ~JobsShutdown() { hbn::jobs::shutdown(); }
    };
    const JobsShutdown jobsShutdown;
    (void)jobsShutdown;

    HBN_LOG_INFO("game") << "starting game loop";
#if defined(HBN_LINK_SIBLING_MODULES)
    const auto version = timeline::versionString();
    (void)version;
    (void)cinerig::versionString();

    anim::Skeleton skeleton;
    (void)skeleton.rootIndex();

    const auto path = insys::parse_path("Keyboard/space");
    (void)path;

    const auto guid = parcel::core::Guid128::FromHex("00000000000000000000000000000000");
    (void)guid;
    (void)parcel::serialize::CheckVersion(parcel::serialize::kAssetVersion,
                                          parcel::serialize::kAssetVersion, "asset");
    (void)parcel::scene::StandardComponentRegistry();

    parcel::assets::TypeRegistry assetTypes;
    (void)assetTypes.Find("missing");
    parcel::runtime::AssetSystem assets;
    (void)assets.IsInitialized();
#endif

    hbn::World world;
    hbn::render::installDebugDraw(world);
    hbn::plugin::PluginManager pluginManager(world);
    std::vector<std::unique_ptr<hbn::plugin::sandbox::SandboxPluginRuntime>> sandboxPlugins;
    hbn::app::FrameLoop loop(world);
    hbn::app::FrameLoopConfig config;
    config.headless = headless;
    config.realtime = realtime;
    config.maxFrames = frames;
    config.window.width = 640;
    config.window.height = 360;
    config.window.title = "hobi_new";
    config.input.actionAssetPath = inputAsset;
    config.input.bindingOverridesPath = inputOverrides;
    config.input.enableInHeadless = headless;
    config.requireInput = !headless;

    std::string error;
    if (!loop.initialize(config, &error)) {
        std::fprintf(stderr, "game loop initialization failed: %s\n", error.c_str());
        return 1;
    }

    hbn::diagnostics::CvarRegistry cvarRegistry;
    hbn::diagnostics::ConsoleService consoleService;
    hbn::game::GameConsole gameConsole(consoleService);
    hbn::diagnostics::FirstBatchCvarDefaults cvarDefaults;
    cvarDefaults.consoleEnabled = consoleEnabled;
    std::string cvarError;
    if (!hbn::diagnostics::registerFirstBatchCvars(cvarRegistry, cvarDefaults, &cvarError)) {
        HBN_LOG_WARN("game") << "cvar registration failed: " << cvarError;
    }
    if (!hbn::diagnostics::registerCvarConsoleCommands(consoleService, cvarRegistry)) {
        HBN_LOG_WARN("game") << "cvar console commands unavailable";
    }
    gameConsole.registerRuntimeCommands();
    if (consoleRequested) {
        gameConsole.setOpen(true);
    }

    if (pluginsEnabled) {
        if (!pluginManifest.empty()) {
            const auto discovered = pluginManager.discover(pluginManifest);
            if (!discovered) {
                std::fprintf(stderr, "plugin manifest failed: %s\n", discovered.error().c_str());
                loop.shutdown();
                return 14;
            }
            const auto loaded = pluginManager.loadEnabled();
            if (!loaded) {
                std::fprintf(stderr, "plugin load failed: %s\n", loaded.error().c_str());
                loop.shutdown();
                return 14;
            }
        }
        for (const std::string& pluginPath : pluginPaths) {
            const auto loaded = pluginManager.load(pluginPath);
            if (!loaded) {
                std::fprintf(stderr, "plugin load failed: %s: %s\n", pluginPath.c_str(),
                             loaded.error().c_str());
                loop.shutdown();
                return 14;
            }
            HBN_LOG_INFO("game") << "plugin loaded: " << pluginPath;
        }
    }

    hbn::physics::PhysicsWorld physicsWorld;
    hbn::physics::PhysicsConfig physicsConfig;
    physicsConfig.workerThreads = 1;
    if (!physicsWorld.initialize(physicsConfig, &error)) {
        std::fprintf(stderr, "physics initialization failed: %s\n", error.c_str());
        loop.shutdown();
        return 10;
    }
    const std::uint64_t physicsSystem = world.scheduler().add(
        hbn::FramePhase::FixedUpdate, "game.physics", {}, 0,
        [&physicsWorld](hbn::World& currentWorld, const float deltaSeconds) {
            std::string physicsError;
            if (!physicsWorld.step(currentWorld, deltaSeconds, &physicsError)) {
                HBN_LOG_WARN("game") << "physics step failed: " << physicsError;
            }
        });
    HBN_LOG_INFO("game") << "physics ready: jolt";

#if defined(HBN_HAS_PHYSICS2D)
    hbn::physics2d::Physics2DWorld physics2DWorld;
    hbn::physics2d::Physics2DConfig physics2DConfig;
    if (!physics2DWorld.initialize(physics2DConfig, &error)) {
        std::fprintf(stderr, "physics2d initialization failed: %s\n", error.c_str());
        loop.shutdown();
        return 11;
    }
    const std::uint64_t physics2DSystem = world.scheduler().add(
        hbn::FramePhase::FixedUpdate, "game.physics2d", {}, 0,
        [&physics2DWorld](hbn::World& currentWorld, const float deltaSeconds) {
            std::string physics2DError;
            if (!physics2DWorld.step(currentWorld, deltaSeconds, &physics2DError)) {
                HBN_LOG_WARN("game") << "physics2d step failed: " << physics2DError;
            }
        });
    HBN_LOG_INFO("game") << "physics ready: box2d";
#endif

    std::unique_ptr<hbn::script::ScriptService> scriptService;
    std::unique_ptr<hbn::script::ScriptUpdateSystem> scriptSystem;
    std::unique_ptr<hbn::script::ScriptHotReloadController> scriptReloader;
    hbn::script::ScriptSystemHandles scriptHandles;
    hbn::script::ScriptCompileConfig scriptCompileConfig;
    std::uint64_t scriptWatchSystem = 0;

    if (scriptCompile) {
        hbn::script::ScriptCompileConfig& compileConfig = scriptCompileConfig;
        compileConfig.projectPath = scriptProjectPath;
        compileConfig.outputDirectory = scriptOutputDirectory;
        hbn::script::ScriptCompileResult compileResult;
        hbn::script::ScriptCompiler compiler;
        if (!compiler.build(compileConfig, compileResult, &error)) {
            std::fprintf(stderr, "script build failed: %s\n", error.c_str());
            if (!compileResult.output.empty()) {
                std::fprintf(stderr, "%s\n", compileResult.output.c_str());
            }
            loop.shutdown();
            return 9;
        }
        scriptAssemblyPath = compileResult.assemblyPath;
        HBN_LOG_INFO("game") << "script build succeeded: " << scriptAssemblyPath;
    }

    if (!scriptClass.empty()) {
        scriptService = std::make_unique<hbn::script::ScriptService>();
        hbn::script::ScriptServiceConfig scriptConfig;
        scriptConfig.runtimeConfigPath = scriptRuntimeConfigPath;
        scriptConfig.bootstrapAssemblyPath = scriptBootstrapPath;
        if (!scriptService->initialize(scriptConfig, &error)) {
            std::fprintf(stderr, "script service initialization failed: %s\n", error.c_str());
            scriptService.reset();
            loop.shutdown();
            return 9;
        }

        const std::vector<std::byte> assembly = readBytes(scriptAssemblyPath);
        if (assembly.empty() || !scriptService->loadProject(assembly, &error)) {
            std::fprintf(stderr, "script project load failed: %s\n", error.c_str());
            scriptService->shutdown();
            scriptService.reset();
            loop.shutdown();
            return 9;
        }

        scriptService->setDebugDrawCallback(
            [&world](const hbn::script::ScriptDebugDrawRequest& request) {
                hbn::render::DebugDraw* draw = hbn::render::debugDraw(world);
                if (draw == nullptr) {
                    return false;
                }
                if (request.shape == hbn::script::ScriptDebugDrawShape::Line) {
                    draw->line(request.from, request.to, request.color, request.duration,
                               request.depthTest);
                } else {
                    const int segments = request.segments > 0 ? request.segments : 16;
                    draw->sphere(request.center, request.radius, request.color,
                                 static_cast<std::uint32_t>(segments), request.duration,
                                 request.depthTest);
                }
                return true;
            });

        scriptService->setPhysicsRaycastCallback(
            [&physicsWorld](const hbn::Vec3 origin, const hbn::Vec3 direction,
                            const float maxDistance, const std::uint32_t layerMask,
                            const hbn::PersistentId ignore,
                            hbn::script::ScriptPhysicsRaycastHit& hit) {
                hbn::physics::PhysicsRaycastHit result;
                if (!physicsWorld.raycast(origin, direction, maxDistance, layerMask, ignore,
                                          &result)) {
                    return false;
                }
                hit.target = result.target;
                hit.point = result.point;
                hit.normal = result.normal;
                hit.distance = result.distance;
                return true;
            });
        scriptService->setPhysicsApplyCallback(
            [&physicsWorld](const hbn::PersistentId target,
                            const hbn::script::ScriptPhysicsOperation operation,
                            const hbn::Vec3 value, const bool hasPoint, const hbn::Vec3 point) {
                switch (operation) {
                case hbn::script::ScriptPhysicsOperation::AddForce:
                    return hasPoint ? physicsWorld.addForce(target, value, point)
                                    : physicsWorld.addForce(target, value);
                case hbn::script::ScriptPhysicsOperation::AddTorque:
                    return physicsWorld.addTorque(target, value);
                case hbn::script::ScriptPhysicsOperation::AddImpulse:
                    return hasPoint ? physicsWorld.addImpulse(target, value, point)
                                    : physicsWorld.addImpulse(target, value);
                case hbn::script::ScriptPhysicsOperation::AddAngularImpulse:
                    return physicsWorld.addAngularImpulse(target, value);
                case hbn::script::ScriptPhysicsOperation::SetLinearVelocity:
                    return physicsWorld.setLinearVelocity(target, value);
                case hbn::script::ScriptPhysicsOperation::SetAngularVelocity:
                    return physicsWorld.setAngularVelocity(target, value);
                }
                return false;
            });
        scriptService->setPhysicsVelocityCallback(
            [&physicsWorld](const hbn::PersistentId target,
                            const hbn::script::ScriptPhysicsRead operation, hbn::Vec3& velocity) {
                switch (operation) {
                case hbn::script::ScriptPhysicsRead::LinearVelocity:
                    return physicsWorld.tryLinearVelocity(target, velocity);
                case hbn::script::ScriptPhysicsRead::AngularVelocity:
                    return physicsWorld.tryAngularVelocity(target, velocity);
                }
                return false;
            });

#if defined(HBN_HAS_PHYSICS2D)
        scriptService->setPhysics2DOverlapCallback(
            [&physics2DWorld](const hbn::Vec2 center, const float radius,
                              const std::uint32_t layerMask, const hbn::PersistentId ignore,
                              std::vector<hbn::PersistentId>& targets,
                              const std::size_t maxResults) {
                return physics2DWorld.overlapCircle(center, radius, layerMask, ignore, targets,
                                                    maxResults);
            });
        scriptService->setPhysics2DRaycastCallback(
            [&physics2DWorld](const hbn::Vec2 origin, const hbn::Vec2 direction,
                              const float maxDistance, const std::uint32_t layerMask,
                              const hbn::PersistentId ignore,
                              hbn::script::ScriptPhysics2DRaycastHit& hit) {
                hbn::physics2d::Physics2DRaycastHit result;
                if (!physics2DWorld.raycast(origin, direction, maxDistance, layerMask, ignore,
                                            &result)) {
                    return false;
                }
                hit.target = result.target;
                hit.point = result.point;
                hit.normal = result.normal;
                hit.distance = result.distance;
                return true;
            });
        scriptService->setPhysics2DApplyCallback(
            [&physics2DWorld](const hbn::PersistentId target,
                              const hbn::script::ScriptPhysics2DOperation operation,
                              const hbn::Vec2 value) {
                switch (operation) {
                case hbn::script::ScriptPhysics2DOperation::AddForce:
                    return physics2DWorld.applyForce(target, value);
                case hbn::script::ScriptPhysics2DOperation::AddImpulse:
                    return physics2DWorld.applyLinearImpulse(target, value);
                case hbn::script::ScriptPhysics2DOperation::SetLinearVelocity:
                    return physics2DWorld.setLinearVelocity(target, value);
                case hbn::script::ScriptPhysics2DOperation::AddTorque:
                    return physics2DWorld.addTorque(target, value.x);
                case hbn::script::ScriptPhysics2DOperation::AddAngularImpulse:
                    return physics2DWorld.addAngularImpulse(target, value.x);
                case hbn::script::ScriptPhysics2DOperation::SetAngularVelocity:
                    return physics2DWorld.setAngularVelocity(target, value.x);
                case hbn::script::ScriptPhysics2DOperation::SetContinuousCollision:
                    return physics2DWorld.setContinuousCollision(value.x != 0.0F);
                case hbn::script::ScriptPhysics2DOperation::GetContinuousCollision:
                    return physics2DWorld.continuousCollision();
                case hbn::script::ScriptPhysics2DOperation::SetGravity:
                    return physics2DWorld.setGravity(value);
                }
                return false;
            });
        scriptService->setPhysics2DApplyV2Callback(
            [&physics2DWorld](const hbn::PersistentId target,
                              const hbn::script::ScriptPhysics2DOperation operation,
                              const hbn::Vec2 value, const bool hasPoint, const hbn::Vec2 point) {
                switch (operation) {
                case hbn::script::ScriptPhysics2DOperation::AddForce:
                    return hasPoint ? physics2DWorld.applyForce(target, value, point)
                                    : physics2DWorld.applyForce(target, value);
                case hbn::script::ScriptPhysics2DOperation::AddImpulse:
                    return hasPoint ? physics2DWorld.applyLinearImpulse(target, value, point)
                                    : physics2DWorld.applyLinearImpulse(target, value);
                case hbn::script::ScriptPhysics2DOperation::SetLinearVelocity:
                    return physics2DWorld.setLinearVelocity(target, value);
                case hbn::script::ScriptPhysics2DOperation::AddTorque:
                    return physics2DWorld.addTorque(target, value.x);
                case hbn::script::ScriptPhysics2DOperation::AddAngularImpulse:
                    return physics2DWorld.addAngularImpulse(target, value.x);
                case hbn::script::ScriptPhysics2DOperation::SetAngularVelocity:
                    return physics2DWorld.setAngularVelocity(target, value.x);
                }
                return false;
            });
        scriptService->setPhysics2DVelocityCallback(
            [&physics2DWorld](const hbn::PersistentId target, hbn::Vec2& velocity) {
                return physics2DWorld.linearVelocity(target, velocity);
            });
        scriptService->setPhysics2DAngularVelocityCallback(
            [&physics2DWorld](const hbn::PersistentId target, float& velocity) {
                return physics2DWorld.tryAngularVelocity(target, velocity);
            });
        scriptService->setPhysics2DLayerCollisionCallback(
            [&physics2DWorld](const std::uint32_t layerA, const std::uint32_t layerB,
                              const bool enabled) {
                return physics2DWorld.setLayerCollision(layerA, layerB, enabled);
            });
        scriptService->setPhysics2DLayerCollisionQueryCallback(
            [&physics2DWorld](const std::uint32_t layerA, const std::uint32_t layerB) {
                return physics2DWorld.layerCollision(layerA, layerB);
            });
        scriptService->setPhysics2DVehicleCallback(
            [&physics2DWorld](const hbn::PersistentId vehicle, const hbn::PersistentId chassis,
                              const std::vector<hbn::script::ScriptPhysics2DVehicleWheel>& wheels,
                              const float motorSpeed, const float maxMotorTorque,
                              const hbn::script::ScriptPhysics2DVehicleOperation operation) {
                switch (operation) {
                case hbn::script::ScriptPhysics2DVehicleOperation::Create: {
                    hbn::physics2d::Physics2DVehicleConfig config;
                    config.motorSpeed = motorSpeed;
                    config.wheels.reserve(wheels.size());
                    for (const hbn::script::ScriptPhysics2DVehicleWheel& source : wheels) {
                        hbn::physics2d::Physics2DVehicleWheel wheel;
                        wheel.wheel = source.wheel;
                        wheel.anchorA = source.anchorA;
                        wheel.anchorB = source.anchorB;
                        wheel.axis = source.axis;
                        wheel.frequency = source.frequency;
                        wheel.damping = source.damping;
                        wheel.enableLimit = source.enableLimit;
                        wheel.minLimit = source.minLimit;
                        wheel.maxLimit = source.maxLimit;
                        wheel.enableMotor = source.enableMotor;
                        wheel.maxMotorTorque = source.maxMotorTorque;
                        wheel.drive = source.drive;
                        config.wheels.push_back(wheel);
                    }
                    return physics2DWorld.createVehicle(vehicle, chassis, config);
                }
                case hbn::script::ScriptPhysics2DVehicleOperation::SetMotor:
                    return physics2DWorld.setVehicleMotor(vehicle, motorSpeed, maxMotorTorque);
                case hbn::script::ScriptPhysics2DVehicleOperation::Has:
                    return physics2DWorld.hasVehicle(vehicle);
                case hbn::script::ScriptPhysics2DVehicleOperation::Destroy:
                    return physics2DWorld.destroyVehicle(vehicle);
                }
                return false;
            });
        scriptService->setPhysics2DJointCallback(
            [&physics2DWorld](const hbn::PersistentId joint, const hbn::PersistentId first,
                              const hbn::PersistentId second,
                              const hbn::script::ScriptPhysics2DJointOperation operation,
                              const hbn::script::ScriptPhysics2DJointSettings& settings) {
                switch (operation) {
                case hbn::script::ScriptPhysics2DJointOperation::Create: {
                    hbn::physics2d::Physics2DJointConfig config;
                    switch (settings.type) {
                    case hbn::script::ScriptPhysics2DJointType::Distance:
                        config.type = hbn::physics2d::Physics2DJointType::Distance;
                        break;
                    case hbn::script::ScriptPhysics2DJointType::Revolute:
                        config.type = hbn::physics2d::Physics2DJointType::Revolute;
                        break;
                    case hbn::script::ScriptPhysics2DJointType::Prismatic:
                        config.type = hbn::physics2d::Physics2DJointType::Prismatic;
                        break;
                    case hbn::script::ScriptPhysics2DJointType::Weld:
                        config.type = hbn::physics2d::Physics2DJointType::Weld;
                        break;
                    case hbn::script::ScriptPhysics2DJointType::Wheel:
                        config.type = hbn::physics2d::Physics2DJointType::Wheel;
                        break;
                    }
                    config.anchorA = settings.anchorA;
                    config.anchorB = settings.anchorB;
                    config.axis = settings.axis;
                    config.length = settings.length;
                    config.enableLimit = settings.enableLimit;
                    config.minLimit = settings.minLimit;
                    config.maxLimit = settings.maxLimit;
                    config.enableMotor = settings.enableMotor;
                    config.motorSpeed = settings.motorSpeed;
                    config.maxMotorForce = settings.maxMotorForce;
                    config.frequency = settings.frequency;
                    config.damping = settings.damping;
                    config.collideConnected = settings.collideConnected;
                    return physics2DWorld.createJoint(joint, first, second, config);
                }
                case hbn::script::ScriptPhysics2DJointOperation::Destroy:
                    return physics2DWorld.destroyJoint(joint);
                case hbn::script::ScriptPhysics2DJointOperation::Has:
                    return physics2DWorld.hasJoint(joint);
                case hbn::script::ScriptPhysics2DJointOperation::SetMotor:
                    return physics2DWorld.setJointMotor(
                        joint, settings.enableMotor, settings.motorSpeed, settings.maxMotorForce);
                case hbn::script::ScriptPhysics2DJointOperation::SetLimits:
                    return physics2DWorld.setJointLimits(joint, settings.enableLimit,
                                                         settings.minLimit, settings.maxLimit);
                }
                return false;
            });
        scriptService->setPhysics2DContactCountCallback(
            [&physics2DWorld]() { return physics2DWorld.contacts().size(); });
        scriptService->setPhysics2DContactCallback(
            [&physics2DWorld](const std::size_t index,
                              hbn::script::ScriptPhysics2DContact& contact) {
                const auto& contacts = physics2DWorld.contacts();
                if (index >= contacts.size()) {
                    return false;
                }
                const hbn::physics2d::Physics2DContact& source = contacts[index];
                contact.first = source.first;
                contact.second = source.second;
                contact.point = source.point;
                contact.normal = source.normal;
                contact.penetration = source.penetration;
                contact.normalImpulse = source.normalImpulse;
                contact.sensor = source.sensor;
                return true;
            });
        scriptService->setPhysics2DContactEventCountCallback(
            [&physics2DWorld]() { return physics2DWorld.contactEvents().size(); });
        scriptService->setPhysics2DContactEventCallback(
            [&physics2DWorld](const std::size_t index,
                              hbn::script::ScriptPhysics2DContactEvent& event) {
                const auto& events = physics2DWorld.contactEvents();
                if (index >= events.size()) {
                    return false;
                }
                const hbn::physics2d::Physics2DContactEvent& source = events[index];
                event.contact.first = source.contact.first;
                event.contact.second = source.contact.second;
                event.contact.point = source.contact.point;
                event.contact.normal = source.contact.normal;
                event.contact.penetration = source.contact.penetration;
                event.contact.normalImpulse = source.contact.normalImpulse;
                event.contact.sensor = source.contact.sensor;
                event.phase = static_cast<hbn::script::ScriptPhysics2DContactPhase>(source.phase);
                return true;
            });
        scriptService->setPhysics2DCharacterCallback(
            [&physics2DWorld,
             &world](const hbn::PersistentId target,
                     const hbn::script::ScriptPhysics2DCharacterOperation operation,
                     const hbn::Vec2 value, const float deltaSeconds,
                     const hbn::script::ScriptPhysics2DCharacterSettings& settings,
                     hbn::script::ScriptPhysics2DCharacterState& state) {
                switch (operation) {
                case hbn::script::ScriptPhysics2DCharacterOperation::Move: {
                    hbn::physics2d::Physics2DCharacterSettings nativeSettings;
                    nativeSettings.radius = settings.radius;
                    nativeSettings.height = settings.height;
                    nativeSettings.maxSlopeAngle = settings.maxSlopeAngle;
                    nativeSettings.mask = settings.mask;
                    nativeSettings.useGravity = settings.useGravity;
                    hbn::physics2d::Physics2DCharacterState nativeState;
                    if (!physics2DWorld.moveCharacter(world, target, value, deltaSeconds,
                                                      nativeSettings, &nativeState)) {
                        return false;
                    }
                    state.position = nativeState.position;
                    state.velocity = nativeState.velocity;
                    state.groundNormal = nativeState.groundNormal;
                    state.groundVelocity = nativeState.groundVelocity;
                    state.grounded = nativeState.grounded;
                    state.steepGround = nativeState.steepGround;
                    return true;
                }
                case hbn::script::ScriptPhysics2DCharacterOperation::Teleport:
                    if (!physics2DWorld.teleportCharacter(world, target, value)) {
                        return false;
                    }
                    state.position = value;
                    state.grounded = false;
                    state.steepGround = false;
                    return true;
                }
                return false;
            });
#endif

        scriptService->setJointCallback(
            [&physicsWorld](const hbn::PersistentId joint, const hbn::PersistentId first,
                            const hbn::PersistentId second,
                            const hbn::script::ScriptJointOperation operation,
                            const hbn::script::ScriptJointSettings& settings) {
                switch (operation) {
                case hbn::script::ScriptJointOperation::Create: {
                    hbn::physics::JointConfig config;
                    switch (settings.type) {
                    case hbn::script::ScriptJointType::Fixed:
                        config.type = hbn::physics::JointType::Fixed;
                        break;
                    case hbn::script::ScriptJointType::Hinge:
                        config.type = hbn::physics::JointType::Hinge;
                        break;
                    case hbn::script::ScriptJointType::Distance:
                        config.type = hbn::physics::JointType::Distance;
                        break;
                    }
                    config.anchorA = settings.anchorA;
                    config.anchorB = settings.anchorB;
                    config.axis = settings.axis;
                    config.minDistance = settings.minDistance;
                    config.maxDistance = settings.maxDistance;
                    config.minAngle = settings.minAngle;
                    config.maxAngle = settings.maxAngle;
                    return physicsWorld.createJoint(joint, first, second, config);
                }
                case hbn::script::ScriptJointOperation::Destroy:
                    return physicsWorld.destroyJoint(joint);
                case hbn::script::ScriptJointOperation::Has:
                    return physicsWorld.hasJoint(joint);
                }
                return false;
            });

        scriptService->setRagdollCallback(
            [&world](const hbn::script::ScriptRagdollConfig& source, const bool destroy) {
                hbn::physics::RagdollConfig config;
                config.layer = source.layer;
                config.mask = source.mask;
                config.useGravity = source.useGravity;
                config.bones.reserve(source.bones.size());
                for (const hbn::script::ScriptRagdollBone& bone : source.bones) {
                    config.bones.push_back({bone.entity, bone.parent, bone.anchor, bone.radius,
                                            bone.halfHeight, bone.mass});
                }
                return destroy ? hbn::physics::destroyRagdoll(world, config)
                               : hbn::physics::createRagdoll(world, config);
            });

        scriptService->setVehicleCallback(
            [&physicsWorld](const hbn::PersistentId vehicle, const hbn::PersistentId chassis,
                            const hbn::script::ScriptVehicleOperation operation,
                            const hbn::script::ScriptVehicleConfig& source, const float forward,
                            const float right, const float brake, const bool handbrake) {
                switch (operation) {
                case hbn::script::ScriptVehicleOperation::Create: {
                    hbn::physics::VehicleConfig config;
                    config.up = source.up;
                    config.forward = source.forward;
                    config.maxPitchRollAngle = source.maxPitchRollAngle;
                    config.maxEngineTorque = source.maxEngineTorque;
                    config.engineIdleRPM = source.engineIdleRPM;
                    config.engineMaxRPM = source.engineMaxRPM;
                    config.differentialTorqueSplit = source.differentialTorqueSplit;
                    config.antiRollBarStiffness = source.antiRollBarStiffness;
                    config.engineTorqueCurve.reserve(source.engineTorqueCurve.size());
                    for (const hbn::script::ScriptVehicleTorquePoint& point :
                         source.engineTorqueCurve) {
                        config.engineTorqueCurve.push_back({point.rpm, point.torqueRatio});
                    }
                    config.wheels.reserve(source.wheels.size());
                    for (const hbn::script::ScriptVehicleWheel& wheel : source.wheels) {
                        hbn::physics::VehicleWheelConfig target;
                        target.position = wheel.position;
                        target.radius = wheel.radius;
                        target.width = wheel.width;
                        target.suspensionMinLength = wheel.suspensionMinLength;
                        target.suspensionMaxLength = wheel.suspensionMaxLength;
                        target.steerable = wheel.steerable != 0;
                        target.maxSteerAngle = wheel.maxSteerAngle;
                        target.brakeTorque = wheel.brakeTorque;
                        target.handbrakeTorque = wheel.handbrakeTorque;
                        target.suspensionFrequency = wheel.suspensionFrequency;
                        target.suspensionDamping = wheel.suspensionDamping;
                        target.tireFriction = wheel.tireFriction;
                        config.wheels.push_back(target);
                    }
                    return physicsWorld.createVehicle(vehicle, chassis, config);
                }
                case hbn::script::ScriptVehicleOperation::Destroy:
                    return physicsWorld.destroyVehicle(vehicle);
                case hbn::script::ScriptVehicleOperation::Has:
                    return physicsWorld.hasVehicle(vehicle);
                case hbn::script::ScriptVehicleOperation::Input:
                    return physicsWorld.setVehicleInput(vehicle, forward, right, brake, handbrake);
                }
                return false;
            });

        scriptService->setCharacterCallback(
            [&physicsWorld](const hbn::PersistentId target,
                            const hbn::script::ScriptCharacterOperation operation,
                            const hbn::Vec3 value, const hbn::Quat rotation,
                            const float deltaSeconds,
                            const hbn::script::ScriptCharacterSettings& settings,
                            hbn::script::ScriptCharacterState& state) {
                switch (operation) {
                case hbn::script::ScriptCharacterOperation::Create: {
                    hbn::physics::CharacterConfig config;
                    config.radius = settings.radius;
                    config.height = settings.height;
                    config.mass = settings.mass;
                    config.maxStrength = settings.maxStrength;
                    config.maxSlopeAngle = settings.maxSlopeAngle;
                    config.mask = settings.mask;
                    config.useGravity = settings.useGravity;
                    return physicsWorld.createCharacter(target, value, rotation, config);
                }
                case hbn::script::ScriptCharacterOperation::Move: {
                    hbn::physics::CharacterState physicsState;
                    if (!physicsWorld.moveCharacter(target, value, deltaSeconds, &physicsState)) {
                        return false;
                    }
                    state.position = physicsState.position;
                    state.rotation = physicsState.rotation;
                    state.velocity = physicsState.velocity;
                    state.groundNormal = physicsState.groundNormal;
                    state.groundVelocity = physicsState.groundVelocity;
                    state.grounded = physicsState.grounded;
                    state.steepGround = physicsState.steepGround;
                    return true;
                }
                case hbn::script::ScriptCharacterOperation::Teleport:
                    return physicsWorld.teleportCharacter(target, value, rotation);
                case hbn::script::ScriptCharacterOperation::Destroy:
                    return physicsWorld.destroyCharacter(target);
                case hbn::script::ScriptCharacterOperation::State: {
                    hbn::physics::CharacterState physicsState;
                    if (!physicsWorld.characterState(target, physicsState)) {
                        return false;
                    }
                    state.position = physicsState.position;
                    state.rotation = physicsState.rotation;
                    state.velocity = physicsState.velocity;
                    state.groundNormal = physicsState.groundNormal;
                    state.groundVelocity = physicsState.groundVelocity;
                    state.grounded = physicsState.grounded;
                    state.steepGround = physicsState.steepGround;
                    return true;
                }
                }
                return false;
            });
        world.commands().create({}, [&world, &scriptClass](const entt::entity entity) {
            hbn::Script script;
            script.className = scriptClass;
            world.registry().emplace<hbn::Script>(entity, script);
        });
        scriptSystem = std::make_unique<hbn::script::ScriptUpdateSystem>(*scriptService);
        scriptHandles = hbn::script::attachScriptSystems(world, *scriptSystem);
#if defined(HBN_GAME_HAS_SCENE_RUNTIME)
        scriptService->setInputQueryCallback(
            hbn::session::makeScriptInputQueryCallback(loop.input(), nullptr));
#endif
        HBN_LOG_INFO("game") << "script runtime ready: class=" << scriptClass
                             << " types=" << scriptService->typeCount();

        if (scriptWatch) {
            scriptReloader =
                std::make_unique<hbn::script::ScriptHotReloadController>(*scriptService);
            hbn::script::ScriptHotReloadConfig watchConfig;
            watchConfig.compile = scriptCompileConfig;
            std::string watchError;
            if (!scriptReloader->start(watchConfig, &watchError)) {
                std::fprintf(stderr, "script watcher initialization failed: %s\n",
                             watchError.c_str());
                hbn::script::detachScriptSystems(world, scriptHandles);
                scriptSystem.reset();
                scriptReloader.reset();
                scriptService->shutdown();
                scriptService.reset();
                loop.shutdown();
                return 9;
            }
            scriptWatchSystem = world.scheduler().add(
                hbn::FramePhase::BeginFrame, "game.script_watch", {}, 0,
                [&scriptReloader](hbn::World&, float) {
                    std::string reloadError;
                    if (scriptReloader->poll(&reloadError) && !reloadError.empty()) {
                        HBN_LOG_WARN("game") << "script reload failed: " << reloadError;
                    }
                });
            HBN_LOG_INFO("game") << "script watch ready: " << scriptProjectPath;
        }
    }

    std::unique_ptr<hbn::game::AssetScene> assetScene;
    std::unique_ptr<hbn::render::RenderDevice> renderDevice;
    std::unique_ptr<hbn::render::EcsBridge> ecsBridge;
    std::unique_ptr<hbn::render::RenderSubmitSystem> renderSubmit;
    std::uint64_t assetSystem = 0;
    std::uint64_t vfxSystem = 0;
    std::unique_ptr<hbn::audio::AudioService> audioService;
    std::unique_ptr<hbn::audio::AudioSystem> audioSystem;
    std::unique_ptr<hbn::scene::SceneOcclusionQuery> audioOcclusion;
    std::uint64_t audioSystemId = 0;
#if defined(HBN_HAS_VIDEO)
    std::unique_ptr<hbn::video::VideoSystem> videoSystem;
    std::uint64_t videoSystemId = 0;
#endif
    if (!assetRoot.empty()) {
        assetScene = std::make_unique<hbn::game::AssetScene>();
        const bool requireAssetSceneReady = worldFile.empty() || expectScene;
        if (!assetScene->initialize(assetRoot, package, &error, requireAssetSceneReady)) {
            std::fprintf(stderr, "asset scene initialization failed: %s\n", error.c_str());
            loop.shutdown();
            return 3;
        }

        if (requireAssetSceneReady) {
            const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
            while (assetScene->healthy() && !assetScene->ready() &&
                   std::chrono::steady_clock::now() < deadline) {
                assetScene->update(assetBudgetMs);
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
            }
            if (!assetScene->healthy()) {
                std::fprintf(stderr, "asset scene failed: %s\n", assetScene->error().c_str());
                assetScene->shutdown();
                loop.shutdown();
                return 4;
            }
            if (!assetScene->ready()) {
                std::fprintf(stderr, "asset scene did not become ready before timeout\n");
                assetScene->shutdown();
                loop.shutdown();
                return 4;
            }
        }

        if (scriptService) {
            scriptService->setAssetExistsCallback(
                [assets = &assetScene->assets()](const std::string_view address) {
                    return assets->find(address).has_value();
                });
        }
        assetSystem = world.scheduler().add(hbn::FramePhase::BeginFrame, "game.asset_scene", {}, 0,
                                            [&assetScene, assetBudgetMs](hbn::World&, float) {
                                                assetScene->update(assetBudgetMs);
                                            });
        const bool hasScene = !scenePath.empty() || !sceneAssetAddress.empty();
        const bool hasVfx = !vfxEffect.empty() || hasScene;
        if (hasVfx) {
            const bool sceneOk = !hasScene ? assetScene->initializeVfx(vfxEffect, &error)
                                 : scenePath.empty()
                                     ? assetScene->initializeSceneAsset(sceneAssetAddress, &error)
                                     : assetScene->initializeScene(scenePath, &error);
            if (!sceneOk) {
                std::fprintf(stderr, "vfx/scene initialization failed: %s\n", error.c_str());
                world.scheduler().remove(assetSystem);
                assetScene->shutdown();
                loop.shutdown();
                return 11;
            }
            vfxSystem = world.scheduler().add(
                hbn::FramePhase::Update, "game.vfx", {}, 0,
                [&assetScene](hbn::World&, const float deltaSeconds) {
                    std::string vfxError;
                    if (!assetScene->updateVfx(deltaSeconds, &vfxError) && !vfxError.empty()) {
                        HBN_LOG_WARN("game") << "vfx update failed: " << vfxError;
                    }
                });
            if (hasScene) {
                HBN_LOG_INFO("game")
                    << "scene vfx ready: " << (scenePath.empty() ? sceneAssetAddress : scenePath)
                    << " emitters=" << assetScene->sceneVfxEmitterCount();
            } else {
                HBN_LOG_INFO("game") << "vfx runtime ready: " << vfxEffect;
            }
        }
        if (render) {
            const std::uint16_t renderWidth = static_cast<std::uint16_t>(config.window.width);
            const std::uint16_t renderHeight = static_cast<std::uint16_t>(config.window.height);
            hbn::render::RenderDeviceConfig renderConfig;
            renderConfig.nativeWindow = loop.nativeWindowHandle();
            renderConfig.width = renderWidth;
            renderConfig.height = renderHeight;
            renderConfig.backend = hbn::render::RenderBackend::Auto;
            renderConfig.vsync = false;
            if (const hbn::Result<std::string> data =
                    hbn::platform::userDataDirectory("hobi_new");
                data.hasValue()) {
                renderConfig.psoCacheDirectory =
                    (std::filesystem::path(data.value()) / "cache" / "pso").string();
            }
            if (const std::optional<hbn::diagnostics::CvarInfo> psoCache =
                    cvarRegistry.find("r.pso.cache");
                psoCache.has_value()) {
                renderConfig.psoCacheEnabled = psoCache->value == "true";
            }
            if (const std::optional<hbn::diagnostics::CvarInfo> psoWarmup =
                    cvarRegistry.find("r.pso.warmup");
                psoWarmup.has_value()) {
                renderConfig.psoWarmupEnabled = psoWarmup->value == "true";
            }
            renderDevice = std::make_unique<hbn::render::RenderDevice>();
            if (!renderDevice->initialize(renderConfig, *assetScene->renderScene(), &error)) {
                const bool deviceUnavailable =
                    renderDevice->initializationStage() == hbn::render::RenderInitStage::Device;
                std::fprintf(stderr, "render device initialization failed: %s\n", error.c_str());
                renderDevice.reset();
                if (vfxSystem != 0) {
                    world.scheduler().remove(vfxSystem);
                }
                world.scheduler().remove(assetSystem);
                assetScene->shutdown();
                loop.shutdown();
                return deviceUnavailable ? 77 : 12;
            }
#if defined(HBN_GAME_HAS_STREAMING)
            if (!worldFile.empty()) {
                hbn::render::EcsBridgeConfig bridgeConfig;
                bridgeConfig.maxEntitiesPerBatch = 64;
                bridgeConfig.allocatorBytes = 1u << 20;
                bridgeConfig.initialInstanceBytes = 16u << 10;
                bridgeConfig.maxInstanceBytes = 1u << 20;
                bridgeConfig.copyChunkBytes = 4u << 10;
                ecsBridge = std::make_unique<hbn::render::EcsBridge>();
                if (!ecsBridge->initializeWithResources(renderDevice->resources(), bridgeConfig,
                                                        &error)) {
                    std::fprintf(stderr, "world ECS bridge initialization failed: %s\n",
                                 error.c_str());
                    ecsBridge.reset();
                    renderDevice->shutdown();
                    renderDevice.reset();
                    if (vfxSystem != 0) {
                        world.scheduler().remove(vfxSystem);
                    }
                    world.scheduler().remove(assetSystem);
                    assetScene->shutdown();
                    loop.shutdown();
                    return 12;
                }
                renderSubmit =
                    std::make_unique<hbn::render::RenderSubmitSystem>(*renderDevice, *ecsBridge);
            }
#endif
            assetScene->setRenderDevice(renderDevice.get());
            renderDevice->setDebugDraw(hbn::render::debugDraw(world));
            int renderedFrames = 0;
            loop.setPresentCallback([&]() {
                std::string renderError;
                if (!screenshotPath.empty() && renderedFrames + 1 == frames) {
                    if (!renderDevice->requestScreenshot(screenshotPath, &renderError)) {
                        std::fprintf(stderr, "screenshot request failed: %s\n",
                                     renderError.c_str());
                    }
                }
                const float renderTime = static_cast<float>(loop.time().time());
                const bool submitted =
                    renderSubmit != nullptr
                        ? renderSubmit->submit(world, *assetScene->renderScene(), renderWidth,
                                               renderHeight, renderTime, &renderError)
                        : assetScene->renderFrame(renderWidth, renderHeight, renderTime,
                                                  &renderError);
                if (!submitted && !renderError.empty()) {
                    std::fprintf(stderr, "render failed: %s\n", renderError.c_str());
                }
                ++renderedFrames;
            });
            HBN_LOG_INFO("game") << "render ready: backend=" << renderDevice->backendName();
        }
        HBN_LOG_INFO("game") << "asset scene ready: meshes=" << assetScene->meshCount()
                             << " materials=" << assetScene->materialCount()
                             << " images=" << assetScene->imageCount()
                             << " revision=" << assetScene->revision()
                             << " asset_updates=" << assetScene->assets().updateStats().updateCount
                             << " max_asset_service_ms="
                             << assetScene->assets().updateStats().maxUpdateMs
                             << " max_scene_update_ms=" << assetScene->maxUpdateMs();
        if (maxSceneUpdateMs > 0.0 && assetScene->maxUpdateMs() > maxSceneUpdateMs) {
            std::fprintf(stderr, "asset scene update exceeded budget: max=%.3fms budget=%.3fms\n",
                         assetScene->maxUpdateMs(), maxSceneUpdateMs);
            world.scheduler().remove(assetSystem);
            assetScene->shutdown();
            loop.shutdown();
            return 8;
        }
    }

    if (enableAudio) {
        audioService = std::make_unique<hbn::audio::AudioService>();
        if (!audioService->initialize(&error)) {
            std::fprintf(stderr, "audio initialization failed: %s\n", error.c_str());
            if (renderDevice) {
                loop.setPresentCallback({});
                renderDevice->shutdown();
                renderDevice.reset();
            }
            if (vfxSystem != 0) {
                world.scheduler().remove(vfxSystem);
            }
            if (assetSystem != 0) {
                world.scheduler().remove(assetSystem);
            }
            if (assetScene) {
                assetScene->shutdown();
            }
            loop.shutdown();
            return 7;
        }
        audioSystem = std::make_unique<hbn::audio::AudioSystem>(*audioService);
        if (scriptService) {
            scriptService->setAudioPlayCallback(
                [audio = audioService.get()](const std::string_view clip, const bool loop) {
                    const hbn::audio::AudioClipId clipId = audio->findClip(clip);
                    if (clipId == 0) {
                        return false;
                    }
                    hbn::audio::AudioPlayRequest request;
                    request.clip = clipId;
                    request.loop = loop;
                    request.spatial = false;
                    return audio->play(request) != 0;
                });
        }
        if (assetScene) {
            audioSystem->setAssetService(&assetScene->assets());
        }
        audioOcclusion = std::make_unique<hbn::scene::SceneOcclusionQuery>(world);
        audioSystem->setOcclusionResolver(
            [query = audioOcclusion.get()](hbn::World&, const hbn::PersistentId id,
                                           const hbn::Vec3 source, const hbn::Vec3 listener) {
                return resolveAudioOcclusion(*query, id, source, listener);
            });
        audioSystemId =
            world.scheduler().add(hbn::FramePhase::Update, "game.audio", {}, 0,
                                  [&audioSystem](hbn::World& world, float deltaSeconds) {
                                      audioSystem->update(world, deltaSeconds, nullptr);
                                  });
        HBN_LOG_INFO("game") << "audio ready: device=" << audioService->deviceAvailable()
                             << " occlusion=scene-query";
    }

#if defined(HBN_HAS_VIDEO)
    videoSystem = std::make_unique<hbn::video::VideoSystem>();
    videoSystem->setAudioService(audioService.get());
    videoSystem->setAssetService(assetScene ? &assetScene->assets() : nullptr);
    videoSystem->setRenderDevice(renderDevice.get());
    if (scriptService) {
        scriptService->setVideoStatusCallback(
            [&videoSystem, &world](const hbn::PersistentId id,
                                   hbn::script::ScriptVideoStatus& status) {
                if (!videoSystem) {
                    return false;
                }
                const entt::entity entity = world.lookup(id);
                if (entity == entt::null ||
                    world.registry().try_get<hbn::VideoPlayer>(entity) == nullptr) {
                    return false;
                }
                const hbn::video::VideoPlayerStatus player = videoSystem->playerStatus(id);
                status.time = player.time;
                status.duration = player.duration;
                status.playing = player.playing;
                status.paused = player.paused;
                status.ended = player.finished;
                return true;
            });
    }
    bool videoErrorReported = false;
    videoSystemId = world.scheduler().add(
        hbn::FramePhase::Update, "game.video", {}, 20,
        [&videoSystem, &videoErrorReported](hbn::World& target, const float deltaSeconds) {
            std::string videoError;
            if (!videoSystem->update(target, deltaSeconds, &videoError) && !videoError.empty() &&
                !videoErrorReported) {
                HBN_LOG_WARN("game") << "video update failed: " << videoError;
                videoErrorReported = true;
            }
        });
    const hbn::video::VideoCaps videoCaps = hbn::video::VideoSystem::caps();
    HBN_LOG_INFO("game") << "video ready: decode=" << videoCaps.decode
                         << " gpu=" << videoCaps.gpuYuv << " subtitles=" << videoCaps.subtitles;
#endif

#if defined(HBN_GAME_HAS_STREAMING)
    std::unique_ptr<hbn::streaming::WorldRuntime> worldRuntime;
    std::unique_ptr<hbn::streaming::HlodProxySystem> hlodProxies;
    hbn::vegetation::VegetationRuntime* vegetationRuntime = nullptr;
    hbn::water::WaterRuntime* waterRuntime = nullptr;
#if defined(HBN_GAME_HAS_TERRAIN)
    hbn::terrain::TerrainHeightSampler terrainHeight;
#endif
#if defined(HBN_GAME_HAS_VEGETATION)
    std::unique_ptr<hbn::vegetation::VegetationRuntime> vegetationOwner;
#endif
#if defined(HBN_GAME_HAS_WATER)
    std::unique_ptr<hbn::water::WaterRuntime> waterOwner;
#endif
    std::unique_ptr<hbn::scene::SceneResolveSystem> worldResolve;
    std::uint64_t worldSystem = 0;
    std::uint64_t worldResolveSystem = 0;
    bool worldRuntimeErrorReported = false;
    if (!worldFile.empty()) {
        worldRuntime = std::make_unique<hbn::streaming::WorldRuntime>();
        hbn::asset::AssetService* worldAssets = assetScene ? &assetScene->assets() : nullptr;
        if (!worldRuntime->initialize(worldFile, worldAssets, &error)) {
            std::fprintf(stderr, "world runtime initialization failed: %s\n", error.c_str());
            loop.shutdown();
            return 12;
        }
#if defined(HBN_GAME_HAS_TERRAIN)
        terrainHeight.clear();
        {
            const auto& partition = worldRuntime->service().partition();
            for (const hbn::streaming::WorldCellDesc& cell : worldRuntime->manifest().cells) {
                if (cell.terrain.empty()) {
                    continue;
                }
                const auto coord = partition.coordForSlot(cell.slot);
                if (!coord.has_value()) {
                    continue;
                }
                std::string terrainError;
                if (!hbn::terrain::loadTerrainHeightChunk(
                        worldAssets, worldRuntime->packaged(), worldRuntime->root(), cell.terrain,
                        partition.cellMin(*coord), terrainHeight, &terrainError)) {
                    HBN_LOG_WARN("game") << "terrain height chunk failed: " << terrainError;
                }
            }
        }
#endif
        if (assetScene != nullptr && !worldRuntime->hlodAssets().empty()) {
            hlodProxies = std::make_unique<hbn::streaming::HlodProxySystem>();
            if (!hlodProxies->initialize(assetScene->renderAssets(), assetScene->assets(),
                                         &error)) {
                HBN_LOG_WARN("game") << "HLOD proxy system initialization failed: " << error;
                hlodProxies.reset();
            } else {
                hlodProxies->setLocalAssetRoot(worldRuntime->root());
                worldResolve = std::make_unique<hbn::scene::SceneResolveSystem>();
                worldResolveSystem = world.scheduler().add(
                    hbn::FramePhase::PostTransform, "game.world_resolve", {}, 0,
                    [&worldResolve, &assetScene, &worldRuntimeErrorReported](hbn::World& target,
                                                                             float) {
                        std::string resolveError;
                        if (!hbn::render::updateLocalToWorld(target.registry(), &resolveError)) {
                            if (!resolveError.empty() && !worldRuntimeErrorReported) {
                                HBN_LOG_WARN("game")
                                    << "world transform update failed: " << resolveError;
                                worldRuntimeErrorReported = true;
                            }
                            return;
                        }
                        if (!worldResolve->update(target, assetScene->renderAssets(),
                                                  &resolveError) &&
                            !resolveError.empty() && !worldRuntimeErrorReported) {
                            HBN_LOG_WARN("game") << "world scene resolve failed: " << resolveError;
                            worldRuntimeErrorReported = true;
                        }
                    });
            }
        }
#if defined(HBN_GAME_HAS_VEGETATION)
        if (assetScene != nullptr) {
            vegetationOwner = std::make_unique<hbn::vegetation::VegetationRuntime>();
            vegetationRuntime = vegetationOwner.get();
            hbn::vegetation::VegetationRuntimeConfig vegetationConfig;
            vegetationConfig.densityWidth = 1024;
            vegetationConfig.densityHeight = 1024;
            vegetationConfig.render.maxVisibleInstances = 100'000;
#if defined(HBN_HAS_HBG)
            vegetationConfig.render.instancing = true;
            vegetationConfig.render.lodFadeSeconds = 0.25f;
            vegetationConfig.render.wind = true;
#endif
            std::string vegetationError;
#if defined(HBN_GAME_HAS_TERRAIN)
            hbn::vegetation::VegetationHeightSampler heightSampler = [&terrainHeight](float x,
                                                                                      float z) {
                return terrainHeight.sampleHeightWorld(hbn::Vec3{x, 0.0f, z});
            };
#else
            hbn::vegetation::VegetationHeightSampler heightSampler;
#endif
            if (!vegetationRuntime->initialize(world, assetScene->assets(),
                                               assetScene->renderAssets(), worldRuntime->service(),
                                               std::move(heightSampler), vegetationConfig,
                                               &vegetationError)) {
                HBN_LOG_WARN("game")
                    << "vegetation runtime initialization failed: " << vegetationError;
                vegetationOwner.reset();
                vegetationRuntime = nullptr;
            }
        }
#endif
#if defined(HBN_GAME_HAS_WATER)
        if (assetScene != nullptr) {
            waterOwner = std::make_unique<hbn::water::WaterRuntime>();
            waterRuntime = waterOwner.get();
            hbn::water::WaterRuntimeConfig waterConfig;
            waterConfig.root = worldRuntime->root();
            waterConfig.packaged = worldRuntime->packaged();
            waterConfig.settingsAddress = worldRuntime->manifest().settings.water;
            waterConfig.system.surface.resolution = 16;
            waterConfig.system.surface.textureResolution = 64;
#if defined(HBN_GAME_HAS_TERRAIN)
            hbn::water::WaterHeightSampler waterHeight = [&terrainHeight](hbn::Vec3 position) {
                return terrainHeight.sampleHeightWorld(position);
            };
#else
            hbn::water::WaterHeightSampler waterHeight;
#endif
            std::string waterError;
            if (!waterOwner->initialize(world, &assetScene->assets(), assetScene->renderAssets(),
                                        worldRuntime->service(), std::move(waterHeight),
                                        std::move(waterConfig), &waterError)) {
                HBN_LOG_WARN("game") << "water runtime initialization failed: " << waterError;
                waterOwner.reset();
                waterRuntime = nullptr;
            }
        }
#endif
        worldSystem = world.scheduler().add(
            hbn::FramePhase::Update, "game.world_runtime", {}, 0,
            [&worldRuntime, &hlodProxies, &vegetationRuntime, waterRuntime,
             &worldRuntimeErrorReported, worldPosition](hbn::World& target, float deltaSeconds) {
                (void)deltaSeconds;
                std::string worldError;
                if (!worldRuntime->update(target, worldPosition, &worldError) &&
                    !worldError.empty() && !worldRuntimeErrorReported) {
                    HBN_LOG_WARN("game") << "world streaming failed: " << worldError;
                    worldRuntimeErrorReported = true;
                }
#if defined(HBN_GAME_HAS_VEGETATION)
                if (vegetationRuntime != nullptr) {
                    std::string vegetationError;
                    if (!vegetationRuntime->update(target, worldPosition, deltaSeconds,
                                                   &vegetationError) &&
                        !vegetationError.empty() && !worldRuntimeErrorReported) {
                        HBN_LOG_WARN("game") << "vegetation update failed: " << vegetationError;
                        worldRuntimeErrorReported = true;
                    }
                }
#endif
#if defined(HBN_GAME_HAS_WATER)
                if (waterRuntime != nullptr) {
                    std::string waterError;
                    if (!waterRuntime->update(target, worldPosition, &waterError) &&
                        !waterError.empty() && !worldRuntimeErrorReported) {
                        HBN_LOG_WARN("game") << "water update failed: " << waterError;
                        worldRuntimeErrorReported = true;
                    }
                }
#endif
                if (hlodProxies != nullptr) {
                    const auto& settings = worldRuntime->manifest().streaming;
                    const float hlodRadius = static_cast<float>(std::max(0, settings.hlodRadius)) *
                                             worldRuntime->manifest().cellSize;
                    hbn::streaming::HlodCellActiveFn active = [runtime = worldRuntime.get()](
                                                                  const std::uint16_t slot) {
                        return runtime->service().state(slot) == hbn::streaming::CellState::Active;
                    };
                    std::string hlodError;
                    if (!hlodProxies->update(target, worldRuntime->service().partition(),
                                             worldRuntime->hlodAssets(), worldPosition, hlodRadius,
                                             active, &hlodError) &&
                        !hlodError.empty() && !worldRuntimeErrorReported) {
                        HBN_LOG_WARN("game") << "HLOD proxy update failed: " << hlodError;
                        worldRuntimeErrorReported = true;
                    }
                }
            });
        HBN_LOG_INFO("game") << "world runtime ready: " << worldFile
                             << " cells=" << worldRuntime->manifest().cells.size()
                             << " packaged=" << worldRuntime->packaged();
    }
#endif

    if (!sandboxPluginPaths.empty()) {
        std::vector<std::string> allowedAssetRoots = sandboxAssetRoots;
        if (allowedAssetRoots.empty() && !assetRoot.empty()) {
            allowedAssetRoots.push_back(assetRoot);
        }
        for (const std::string& sandboxPluginPath : sandboxPluginPaths) {
            auto sandboxAssetHandles =
                std::make_shared<std::unordered_map<std::uint64_t, hbn::asset::AssetHandle>>();
            auto sandboxNextAssetId = std::make_shared<std::uint64_t>(1);
            hbn::asset::AssetService* sandboxAssets = assetScene ? &assetScene->assets() : nullptr;

            hbn::plugin::sandbox::SandboxPluginRuntimeConfig runtimeConfig;
            runtimeConfig.hostExecutable =
                sandboxHostPath.empty()
                    ? (executableDirectory(argv[0]) / "hbn_plugin_host.exe").string()
                    : sandboxHostPath;
            runtimeConfig.pluginPath = sandboxPluginPath;
            runtimeConfig.allowedPluginRoots = sandboxPluginRoots;
            runtimeConfig.security = sandboxAppContainer
                                         ? hbn::platform::ChildProcessSecurity::AppContainer
                                         : hbn::platform::ChildProcessSecurity::RestrictedToken;
            runtimeConfig.networkCapabilities = sandboxNetworkCapabilities;
            runtimeConfig.logSink = [](const hbn::plugin::sandbox::SandboxLogEvent& event) {
                switch (event.level) {
                case hbn::plugin::sandbox::SandboxLogLevel::Trace:
                    HBN_LOG_TRACE("sandbox") << event.category << ": " << event.message;
                    break;
                case hbn::plugin::sandbox::SandboxLogLevel::Debug:
                    HBN_LOG_DEBUG("sandbox") << event.category << ": " << event.message;
                    break;
                case hbn::plugin::sandbox::SandboxLogLevel::Warn:
                    HBN_LOG_WARN("sandbox") << event.category << ": " << event.message;
                    break;
                case hbn::plugin::sandbox::SandboxLogLevel::Error:
                case hbn::plugin::sandbox::SandboxLogLevel::Fatal:
                    HBN_LOG_ERROR("sandbox") << event.category << ": " << event.message;
                    break;
                case hbn::plugin::sandbox::SandboxLogLevel::Info:
                    HBN_LOG_INFO("sandbox") << event.category << ": " << event.message;
                    break;
                }
            };
            runtimeConfig.assetBridge.allowedRoots = allowedAssetRoots;
            if (sandboxAssets != nullptr) {
                runtimeConfig.assetBridge.backend.load =
                    [sandboxAssets, assetRoot, sandboxAssetHandles,
                     sandboxNextAssetId](std::string_view location)
                    -> hbn::Result<hbn::plugin::sandbox::SandboxAssetRecord> {
                    const std::optional<hbn::asset::AssetInfo> info = sandboxAssets->find(location);
                    if (!info.has_value() || info->path.empty()) {
                        return hbn::Result<hbn::plugin::sandbox::SandboxAssetRecord>::failure(
                            "sandbox asset is not in the mounted asset service");
                    }
                    std::filesystem::path resolved = std::filesystem::path(info->path);
                    if (resolved.is_relative() && !assetRoot.empty()) {
                        resolved = std::filesystem::path(assetRoot) / resolved;
                    }
                    const auto canonical =
                        hbn::plugin::sandbox::canonicalizeSandboxFilePath(resolved.string());
                    if (!canonical.hasValue()) {
                        return hbn::Result<hbn::plugin::sandbox::SandboxAssetRecord>::failure(
                            canonical.error());
                    }
                    const hbn::asset::AssetHandle handle = sandboxAssets->load(location);
                    if (!handle.valid()) {
                        return hbn::Result<hbn::plugin::sandbox::SandboxAssetRecord>::failure(
                            "sandbox asset could not be loaded");
                    }
                    const std::uint64_t assetId = (*sandboxNextAssetId)++;
                    (*sandboxAssetHandles)[assetId] = handle;
                    return hbn::Result<hbn::plugin::sandbox::SandboxAssetRecord>::success(
                        hbn::plugin::sandbox::SandboxAssetRecord{assetId, canonical.value()});
                };
                runtimeConfig.assetBridge.backend.release =
                    [sandboxAssets, sandboxAssetHandles](std::uint64_t id) {
                        const auto it = sandboxAssetHandles->find(id);
                        if (it != sandboxAssetHandles->end()) {
                            sandboxAssets->release(it->second);
                            sandboxAssetHandles->erase(it);
                        }
                    };
            }

            auto runtime = std::make_unique<hbn::plugin::sandbox::SandboxPluginRuntime>();
            const auto started = runtime->start(world, std::move(runtimeConfig));
            if (!started) {
                std::fprintf(stderr, "sandbox plugin load failed: %s: %s\n",
                             sandboxPluginPath.c_str(), started.error().c_str());
                loop.shutdown();
                return 14;
            }
            HBN_LOG_INFO("game") << "sandbox plugin loaded: " << sandboxPluginPath
                                 << " pid=" << runtime->processId();
            sandboxPlugins.push_back(std::move(runtime));
        }
    }

    const bool gpuVfx = assetScene && assetScene->usesGpuVfx();
    const bool hasScene = !scenePath.empty() || !sceneAssetAddress.empty();
    const std::size_t expectedImages = (vfxEffect.empty() && !hasScene) || gpuVfx ? 1U : 3U;
    const bool sceneObjectsGood =
        expectSceneObjects < 0 || (assetScene && assetScene->renderObjectCount() ==
                                                     static_cast<std::size_t>(expectSceneObjects));
    const bool sceneGood =
        !expectScene ||
        (assetScene && assetScene->ready() && assetScene->meshCount() == 1 &&
         assetScene->materialCount() == 1 && assetScene->imageCount() == expectedImages &&
         assetScene->pendingCount() == 0 && sceneObjectsGood);

    cvarRegistry.addListener("r.shadows", [&renderDevice](const hbn::diagnostics::CvarInfo& info) {
        if (renderDevice) {
            renderDevice->setShadowsEnabled(info.value == "true");
        }
    });
    cvarRegistry.addListener("r.gpu_deformation",
                             [&renderDevice](const hbn::diagnostics::CvarInfo& info) {
                                 if (renderDevice) {
                                     renderDevice->setGpuDeformationEnabled(info.value == "true");
                                 }
                             });
    cvarRegistry.addListener("r.debug_view",
                             [&renderDevice](const hbn::diagnostics::CvarInfo& info) {
                                 if (renderDevice) {
                                     std::string viewError;
                                     if (!renderDevice->setDebugView(info.value, &viewError)) {
                                         HBN_LOG_WARN("game") << "debug view: " << viewError;
                                     }
                                 }
                             });
    cvarRegistry.addListener("time.scale", [&loop](const hbn::diagnostics::CvarInfo& info) {
        loop.time().setTimeScale(std::atof(info.value.c_str()));
    });
    cvarRegistry.addListener("time.paused", [&loop](const hbn::diagnostics::CvarInfo& info) {
        loop.time().setPaused(info.value == "true");
    });
    cvarRegistry.addListener("profile.enabled", [&loop](const hbn::diagnostics::CvarInfo& info) {
        loop.profiler().setEnabled(info.value == "true");
    });
    cvarRegistry.addListener("debugdraw.enabled",
                             [&renderDevice](const hbn::diagnostics::CvarInfo& info) {
                                 if (renderDevice) {
                                     renderDevice->setDebugDrawEnabled(info.value == "true");
                                 }
                             });
    cvarRegistry.addListener("debugdraw.depth_test",
                             [&world](const hbn::diagnostics::CvarInfo& info) {
                                 if (hbn::render::DebugDraw* draw = hbn::render::debugDraw(world)) {
                                     draw->setDepthTestEnabled(info.value == "true");
                                 }
                             });
    cvarRegistry.addListener("gpu.markers",
                             [&renderDevice](const hbn::diagnostics::CvarInfo& info) {
                                 if (renderDevice) {
                                     renderDevice->setGpuMarkersEnabled(info.value == "true");
                                 }
                             });
    cvarRegistry.addListener("r.pso.cache",
                             [&renderDevice](const hbn::diagnostics::CvarInfo& info) {
                                 if (renderDevice) {
                                     std::string psoError;
                                     if (!renderDevice->setPsoCacheEnabled(info.value == "true",
                                                                           &psoError)) {
                                         HBN_LOG_WARN("game") << "pso cache: " << psoError;
                                     }
                                 }
                             });
    cvarRegistry.addListener(
        "console.enabled", [&consoleEnabled, &gameConsole](const hbn::diagnostics::CvarInfo& info) {
            consoleEnabled = info.value == "true";
            if (!consoleEnabled) {
                gameConsole.setOpen(false);
            }
        });

    consoleService.registerCommand(
        hbn::diagnostics::ConsoleCommandDesc{
            "gpu.capture", "", "Request a RenderDoc capture of the next frame", "gpu", false},
        [&renderDevice](const std::span<const std::string_view> args) {
            if (!args.empty()) {
                return hbn::diagnostics::ConsoleResult{false, {}, "usage: gpu.capture"};
            }
            if (renderDevice == nullptr) {
                return hbn::diagnostics::ConsoleResult{
                    false, {}, "render device is not initialized"};
            }
            std::string captureError;
            if (!renderDevice->requestGpuCapture(&captureError)) {
                return hbn::diagnostics::ConsoleResult{false, {}, std::move(captureError)};
            }
            return hbn::diagnostics::ConsoleResult{true, "GPU capture requested", {}};
        });

    bool consoleGood = true;
    for (const std::string& command : consoleExecCommands) {
        const hbn::diagnostics::ConsoleResult result = gameConsole.execute(command);
        if (result.ok) {
            if (result.text.empty()) {
                std::printf("console: %s -> ok\n", command.c_str());
            } else {
                std::printf("console: %s\n%s\n", command.c_str(), result.text.c_str());
            }
        } else {
            std::fprintf(stderr, "console: %s failed: %s\n", command.c_str(), result.error.c_str());
            consoleGood = false;
        }
    }

#if defined(HBN_HAS_HBG) || defined(HBN_HAS_HDRP)
    std::unique_ptr<hbg::DebugUI> debugUi;
    if (renderDevice != nullptr) {
        debugUi = std::make_unique<hbg::DebugUI>();
        if (!debugUi->init(*renderDevice->resources(), *renderDevice->shaderLibrary())) {
            HBN_LOG_WARN("game") << "console UI initialization failed";
            debugUi.reset();
        } else {
            debugUi->setVisible(false);
            debugUi->setEditorPanel([&gameConsole]() { gameConsole.draw(); });
            renderDevice->setOverlayCallback(
                [&consoleEnabled, &gameConsole, &debugUi, &loop](const std::uint16_t width,
                                                                 const std::uint16_t height) {
                    if (!debugUi || !consoleEnabled || !gameConsole.open()) {
                        return;
                    }
                    const hbn::InputUiFrame uiFrame = loop.input().uiFrame();
                    gameConsole.feedInput(uiFrame);
                    hbg::WindowInput input;
                    input.mouseX = uiFrame.pointerX;
                    input.mouseY = uiFrame.pointerY;
                    input.mouseDown[0] = (uiFrame.buttons & hbn::kUiPointerLeft) != 0;
                    input.mouseDown[1] = (uiFrame.buttons & hbn::kUiPointerRight) != 0;
                    input.mouseDown[2] = (uiFrame.buttons & hbn::kUiPointerMiddle) != 0;
                    input.scrollX = uiFrame.wheelX;
                    input.scrollY = uiFrame.wheelY;
                    input.keyShift = uiFrame.keys[0x10];
                    input.keyCtrl = uiFrame.keys[0x11];
                    input.keyAlt = uiFrame.keys[0x12];
                    debugUi->beginFrame(input, width, height, loop.time().deltaTime());
                    debugUi->endFrame(width, height);
                });
        }
    }
#else
    (void)consoleEnabled;
#endif

    loop.setPreFrameCallback([&]() {
#if defined(HBN_HAS_HBG) || defined(HBN_HAS_HDRP)
        if (debugUi) {
            if (consoleEnabled) {
                if (loop.input().keyPressed(hbn::InputKey::Grave)) {
                    gameConsole.toggle();
                }
                if (gameConsole.open() && loop.input().keyPressed(hbn::InputKey::Escape)) {
                    gameConsole.setOpen(false);
                }
            } else {
                gameConsole.setOpen(false);
            }
            const bool capture = consoleEnabled && gameConsole.open();
            loop.input().setUiCapture(capture, capture, capture);
        }
#endif
        if (hbn::render::DebugDraw* debug = hbn::render::debugDraw(world)) {
            debug->beginFrame(hbn::render::DebugDraw::Clock::now());
        }
        if (pluginsEnabled) {
            pluginManager.beginFrame();
        }
        const float dt = static_cast<float>(loop.time().deltaTime());
        for (const auto& runtime : sandboxPlugins) {
            if (!runtime->ready()) {
                continue;
            }
            const auto ticked = runtime->beginFrame(dt);
            if (!ticked) {
                HBN_LOG_ERROR("game") << "sandbox plugin tick failed: " << runtime->pluginName()
                                      << ": " << ticked.error();
                runtime->terminate();
            }
        }
        if (scriptService != nullptr) {
            const hbn::InputSnapshot snapshot = loop.inputSnapshot();
            hbn::script::ScriptInputState input;
            input.available = snapshot.available;
            input.moveX = snapshot.move.x;
            input.moveY = snapshot.move.y;
            input.jumpPressed = snapshot.jumpPressed;
            input.jumpHeld = snapshot.jumpHeld;
            input.jumpReleased = snapshot.jumpReleased;
            input.firePressed = snapshot.firePressed;
            input.fireHeld = snapshot.fireHeld;
            input.fireReleased = snapshot.fireReleased;
            input.frame = snapshot.frame;
            scriptService->setInputState(input);
        }
    });
    loop.setPostFrameCallback([&]() {
        if (pluginsEnabled) {
            pluginManager.endFrame();
        }
    });

    const int loopResult = loop.run();
    for (const auto& runtime : sandboxPlugins) {
        if (runtime->ready()) {
            const auto stopped = runtime->stop();
            if (!stopped) {
                HBN_LOG_ERROR("game") << "sandbox plugin stop failed: " << runtime->pluginName()
                                      << ": " << stopped.error();
            }
        }
    }
    sandboxPlugins.clear();
    const std::uint32_t vfxParticles = assetScene ? assetScene->activeVfxParticles() : 0U;
    const std::uint32_t vfxGpuInstances = assetScene ? assetScene->activeVfxGpuInstances() : 0U;
    bool vfxGood = true;
    if (vfxExpectParticles > 0 && vfxParticles < static_cast<std::uint32_t>(vfxExpectParticles)) {
        std::fprintf(stderr, "vfx particle count too low: expected>=%d actual=%u\n",
                     vfxExpectParticles, vfxParticles);
        vfxGood = false;
    }
    if (vfxExpectGpu > 0 && vfxGpuInstances < static_cast<std::uint32_t>(vfxExpectGpu)) {
        std::fprintf(stderr, "vfx gpu instance count too low: expected>=%d actual=%u\n",
                     vfxExpectGpu, vfxGpuInstances);
        vfxGood = false;
    }
    if (assetScene && (!vfxEffect.empty() || !scenePath.empty() || !sceneAssetAddress.empty())) {
        HBN_LOG_INFO("game") << "vfx particles: " << vfxParticles
                             << " gpu_instances: " << vfxGpuInstances;
    }
    bool animationGood = true;
    if (assetScene && (expectAnimationSamples >= 0 || expectAnimationMotion >= 0.0)) {
        const std::size_t samples = assetScene->animationSamples();
        const float poseDelta = assetScene->animationPoseDelta();
        HBN_LOG_INFO("game") << "animation samples: " << samples
                             << " animators: " << assetScene->animationAnimators()
                             << " missing=" << assetScene->animationMissingClips()
                             << " pending=" << assetScene->animationPendingClips()
                             << " failed=" << assetScene->animationFailures()
                             << " motion=" << poseDelta
                             << " asset_updates=" << assetScene->assets().updateStats().updateCount
                             << " resolved=" << assetScene->sceneResolvedObjects();
        if (samples < static_cast<std::size_t>(expectAnimationSamples)) {
            std::fprintf(stderr, "animation sample count too low: expected>=%d actual=%zu\n",
                         expectAnimationSamples, samples);
            animationGood = false;
        }
        if (expectAnimationMotion >= 0.0 && poseDelta < static_cast<float>(expectAnimationMotion)) {
            std::fprintf(stderr, "animation motion too low: expected>=%f actual=%f\n",
                         expectAnimationMotion, poseDelta);
            animationGood = false;
        }
    }
    if (scriptWatchSystem != 0) {
        world.scheduler().remove(scriptWatchSystem);
    }
    if (scriptReloader) {
        scriptReloader->stop();
        scriptReloader.reset();
    }
    bool scriptGood = true;
    if (scriptSystem) {
        hbn::script::detachScriptSystems(world, scriptHandles);
        if (scriptExpectInstances >= 0 &&
            static_cast<int>(scriptSystem->activeCount()) != scriptExpectInstances) {
            std::fprintf(stderr, "script instance count mismatch: expected=%d actual=%zu\n",
                         scriptExpectInstances, scriptSystem->activeCount());
            scriptGood = false;
        }
        scriptSystem.reset();
    }
    if (scriptService) {
        scriptService->shutdown();
        scriptService.reset();
    }
#if defined(HBN_HAS_VIDEO)
    if (videoSystemId != 0) {
        world.scheduler().remove(videoSystemId);
    }
    if (videoSystem) {
        videoSystem->setRenderDevice(nullptr);
        videoSystem->setAudioService(nullptr);
        videoSystem->setAssetService(nullptr);
        videoSystem->reset();
        videoSystem.reset();
    }
#endif
    if (audioSystemId != 0) {
        world.scheduler().remove(audioSystemId);
    }
    if (audioSystem) {
        audioSystem->setOcclusionResolver({});
        audioSystem->setAssetService(nullptr);
        audioSystem->reset();
        audioSystem.reset();
    }
    audioOcclusion.reset();
    if (audioService) {
        audioService->shutdown();
    }
    if (renderSubmit) {
        renderSubmit.reset();
    }
    if (ecsBridge) {
        ecsBridge->shutdown();
        ecsBridge.reset();
    }
    if (vfxSystem != 0) {
        world.scheduler().remove(vfxSystem);
        vfxSystem = 0;
    }
    if (assetScene) {
        assetScene->shutdownVfx();
    }
#if defined(HBN_HAS_HBG) || defined(HBN_HAS_HDRP)
    if (renderDevice) {
        renderDevice->setOverlayCallback({});
    }
    if (debugUi) {
        if (renderDevice) {
            debugUi->shutdown(*renderDevice->resources());
        }
        debugUi.reset();
    }
#endif
    if (renderDevice) {
        loop.setPresentCallback({});
        renderDevice->shutdown();
        renderDevice.reset();
    }
    if (render && !screenshotPath.empty()) {
        std::error_code screenshotError;
        if (!std::filesystem::is_regular_file(screenshotPath, screenshotError)) {
            std::fprintf(stderr, "render screenshot was not written: %s\n", screenshotPath.c_str());
            vfxGood = false;
        }
    }
#if defined(HBN_GAME_HAS_STREAMING)
    bool worldGood = true;
    if (worldSystem != 0) {
        world.scheduler().remove(worldSystem);
    }
    if (worldResolveSystem != 0) {
        world.scheduler().remove(worldResolveSystem);
    }
    if (hlodProxies) {
        hlodProxies->shutdown(world);
        hlodProxies.reset();
    }
#if defined(HBN_GAME_HAS_VEGETATION)
    if (vegetationOwner && worldRuntime) {
        vegetationOwner->shutdown(world);
        vegetationOwner.reset();
        vegetationRuntime = nullptr;
    }
#endif
#if defined(HBN_GAME_HAS_WATER)
    if (waterOwner && worldRuntime) {
        waterOwner->shutdown(world);
        waterOwner.reset();
        waterRuntime = nullptr;
    }
#endif
#if defined(HBN_GAME_HAS_TERRAIN)
    terrainHeight.clear();
#endif
    worldResolve.reset();
    if (worldRuntime) {
        const std::size_t activeWorldCells = worldRuntime->service().activeCellCount();
        HBN_LOG_INFO("game") << "world active cells: " << activeWorldCells
                             << " loaded_bytes=" << worldRuntime->service().stats().loadedBytes;
        if (expectWorldCells >= 0 &&
            activeWorldCells < static_cast<std::size_t>(expectWorldCells)) {
            std::fprintf(stderr, "world active cell count too low: expected=%d actual=%zu\n",
                         expectWorldCells, activeWorldCells);
            worldGood = false;
        }
        std::string worldError;
        if (!worldRuntime->shutdown(world, &worldError)) {
            std::fprintf(stderr, "world runtime shutdown failed: %s\n", worldError.c_str());
            worldGood = false;
        }
        world.endFrame();
        worldRuntime.reset();
    }
#endif
    if (assetSystem != 0) {
        world.scheduler().remove(assetSystem);
    }
    if (assetScene) {
        assetScene->shutdown();
        if (!assetScene->leaks()) {
            std::fprintf(stderr, "asset scene leaked handles after shutdown\n");
            loop.shutdown();
            return 5;
        }
    }
    if (physicsSystem != 0) {
        world.scheduler().remove(physicsSystem);
    }
    physicsWorld.shutdown();
#if defined(HBN_HAS_PHYSICS2D)
    if (physics2DSystem != 0) {
        world.scheduler().remove(physics2DSystem);
    }
    physics2DWorld.shutdown();
#endif
    pluginManager.shutdown(false);
    hbn::plugin::PluginLibraryCache::instance().clear();
    loop.shutdown();
    if (loopResult != 0) {
        return loopResult;
    }
#if defined(HBN_GAME_HAS_STREAMING)
    if (!worldGood) {
        return 13;
    }
#endif
    if (!scriptGood) {
        return 9;
    }
    if (!vfxGood) {
        return 11;
    }
    if (!animationGood) {
        return 14;
    }
    if (!sceneGood) {
        std::fprintf(stderr, "asset scene counts do not match the sample package\n");
        return 6;
    }
    if (!consoleGood) {
        return 15;
    }
    return 0;
}
