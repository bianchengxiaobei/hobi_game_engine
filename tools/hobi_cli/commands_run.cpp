#include "commands.hpp"
#include "input_plan.hpp"

#if defined(HBN_CLI_HAS_SESSION)
#include <hbn/input/input.hpp>
#include <hbn/session/runtime.hpp>
#endif

#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

namespace hobi::cli {
namespace {

Response relabel(Response response, const std::string& command) {
    if (JsonValue* value = mutableMember(response.json, "command"); value != nullptr) {
        *value = makeString(command);
    }
    return response;
}

bool hasManifest(const std::filesystem::path& root) {
    std::error_code error;
    return std::filesystem::is_directory(root, error) &&
           std::filesystem::is_regular_file(root / "manifest.bytes", error);
}

std::string detectAssetsRoot(const hbn::editor::ProjectConfig& project, const Options& options,
                             Response& error) {
    if (options.has("assets-root")) {
        const std::string value = options.value("assets-root");
        if (value.empty()) {
            error = failure("run", "invalid_argument", "--assets-root requires a path",
                            static_cast<int>(ExitCode::Usage));
            return {};
        }
        const std::filesystem::path root = project.resolve(value);
        std::error_code filesystemError;
        if (!std::filesystem::is_directory(root, filesystemError)) {
            error = failure("run", "asset_not_found", "asset root not found: " + root.string(),
                            static_cast<int>(ExitCode::NotFound));
            return {};
        }
        return root.string();
    }

    for (const std::string* configured : {&project.assets.root, &project.assets.cooked}) {
        if (configured->empty()) {
            continue;
        }
        const std::filesystem::path root = project.resolve(*configured);
        if (hasManifest(root)) {
            return root.string();
        }
    }
    return {};
}

bool resolveScriptPaths(const hbn::editor::ProjectConfig& project, const Options& options,
                        std::string& assembly, std::string& runtimeConfig, std::string& bootstrap,
                        Response& error) {
    std::string assemblyValue = project.scripts.assembly;
    if (assemblyValue.empty() && !project.scripts.project.empty() &&
        !project.scripts.output.empty()) {
        assemblyValue = (std::filesystem::path(project.scripts.output) /
                         (std::filesystem::path(project.scripts.project).stem().string() + ".dll"))
                            .string();
    }
    if (assemblyValue.empty()) {
        if (!project.scripts.project.empty()) {
            error = failure("run", "invalid_project",
                            "project configures scripts.project but not scripts.assembly/output",
                            static_cast<int>(ExitCode::Invalid));
            return false;
        }
        return true;
    }

    const std::filesystem::path assemblyPath = project.resolve(assemblyValue);
    std::error_code filesystemError;
    if (!std::filesystem::is_regular_file(assemblyPath, filesystemError)) {
        error =
            failure("run", "not_found",
                    "script assembly not found (run script build first): " + assemblyPath.string(),
                    static_cast<int>(ExitCode::NotFound));
        return false;
    }

    std::string runtimeValue = project.scripts.runtimeConfig;
    std::string bootstrapValue = project.scripts.bootstrap;
    bool toolchainLoaded = false;
    hbn::editor::ToolchainConfig toolchain;
    if (runtimeValue.empty() || bootstrapValue.empty()) {
        Response toolchainError;
        if (!loadToolchain(options, project, toolchain, toolchainLoaded, toolchainError)) {
            error = relabel(std::move(toolchainError), "run");
            return false;
        }
        if (!toolchainLoaded) {
            error = failure("run", "toolchain_not_found",
                            "script paths are missing and hobi_toolchain.json was not found",
                            static_cast<int>(ExitCode::Environment));
            return false;
        }
        if (runtimeValue.empty()) {
            runtimeValue = toolchain.scripting.runtimeConfig;
        }
        if (bootstrapValue.empty()) {
            bootstrapValue = toolchain.scripting.bootstrap;
        }
    }
    if (runtimeValue.empty() || bootstrapValue.empty()) {
        error =
            failure("run", "invalid_project", "script runtimeConfig/bootstrap are not configured",
                    static_cast<int>(ExitCode::Invalid));
        return false;
    }

    const std::filesystem::path runtimePath = project.resolve(runtimeValue);
    const std::filesystem::path bootstrapPath = project.resolve(bootstrapValue);
    if (!std::filesystem::is_regular_file(runtimePath, filesystemError)) {
        error =
            failure("run", "not_found", "script runtime config not found: " + runtimePath.string(),
                    static_cast<int>(ExitCode::NotFound));
        return false;
    }
    if (!std::filesystem::is_regular_file(bootstrapPath, filesystemError)) {
        error = failure("run", "not_found",
                        "script bootstrap assembly not found: " + bootstrapPath.string(),
                        static_cast<int>(ExitCode::NotFound));
        return false;
    }

    assembly = assemblyPath.string();
    runtimeConfig = runtimePath.string();
    bootstrap = bootstrapPath.string();
    return true;
}

bool writeReport(const std::filesystem::path& path, const JsonValue& report, std::string& error) {
    std::error_code filesystemError;
    const std::filesystem::path parent = path.parent_path();
    if (!parent.empty()) {
        std::filesystem::create_directories(parent, filesystemError);
        if (filesystemError) {
            error = "cannot create report directory: " + filesystemError.message();
            return false;
        }
    }
    std::ofstream stream(path, std::ios::binary | std::ios::trunc);
    if (!stream) {
        error = "cannot open report file: " + path.string();
        return false;
    }
    stream << serialize(report, true) << '\n';
    if (!stream) {
        error = "failed to write report file: " + path.string();
        return false;
    }
    return true;
}

JsonValue statsReport(const hbn::session::RuntimeStats& stats, const std::string& scene,
                      const std::string& assembly, const std::string& renderer,
                      const std::string& screenshot, const std::size_t screenshotBytes,
                      const bool headless, const std::uint32_t width, const std::uint32_t height,
                      const std::uint64_t requestedFrames, const double fixedDelta,
                      const double elapsedMs) {
    JsonValue report = makeObject();
    addMember(report, "schema", makeNumber(1));
    addMember(report, "scene", makeString(scene));
    addMember(report, "frames", makeNumber(static_cast<double>(requestedFrames)));
    addMember(report, "fixedDelta", makeNumber(fixedDelta));
    addMember(report, "headless", makeBool(headless));
    addMember(report, "windowWidth", makeNumber(width));
    addMember(report, "windowHeight", makeNumber(height));

    JsonValue scripts = makeObject();
    addMember(scripts, "active", makeNumber(static_cast<double>(stats.scriptsActive)));
    addMember(scripts, "failed", makeNumber(static_cast<double>(stats.scriptsFailed)));
    addMember(scripts, "assembly", makeString(assembly));
    addMember(report, "scripts", std::move(scripts));

    JsonValue physics = makeObject();
    addMember(physics, "bodies", makeNumber(static_cast<double>(stats.physicsBodies)));
    addMember(report, "physics", std::move(physics));

    JsonValue render = makeObject();
    addMember(render, "objects", makeNumber(static_cast<double>(stats.renderObjects)));
    addMember(render, "backend", makeString(renderer));
    addMember(report, "render", std::move(render));

    JsonValue audio = makeObject();
    addMember(audio, "voices", makeNumber(static_cast<double>(stats.audioVoices)));
    addMember(audio, "playing", makeNumber(static_cast<double>(stats.audioPlaying)));
    addMember(report, "audio", std::move(audio));

    JsonValue timeline = makeObject();
    addMember(timeline, "players", makeNumber(static_cast<double>(stats.timelinePlayers)));
    addMember(report, "timeline", std::move(timeline));

    JsonValue vfx = makeObject();
    addMember(vfx, "particles", makeNumber(static_cast<double>(stats.vfxParticles)));
    addMember(report, "vfx", std::move(vfx));

    JsonValue nav = makeObject();
    addMember(nav, "agents", makeNumber(static_cast<double>(stats.navAgents)));
    addMember(report, "nav", std::move(nav));

    JsonValue ai = makeObject();
    addMember(ai, "behaviorTrees", makeNumber(static_cast<double>(stats.behaviorTrees)));
    addMember(report, "ai", std::move(ai));

    JsonValue streaming = makeObject();
    addMember(streaming, "cells", makeNumber(static_cast<double>(stats.streamingCells)));
    addMember(report, "streaming", std::move(streaming));

    JsonValue features = makeObject();
    addMember(features, "audio", makeBool(stats.features.audio));
    addMember(features, "timeline", makeBool(stats.features.timeline));
    addMember(features, "ui", makeBool(stats.features.ui));
    addMember(features, "vfx", makeBool(stats.features.vfx));
    addMember(features, "nav", makeBool(stats.features.nav));
    addMember(features, "ai", makeBool(stats.features.ai));
    addMember(features, "streaming", makeBool(stats.features.streaming));
    addMember(report, "features", std::move(features));

    JsonValue screenshotValue = makeObject();
    addMember(screenshotValue, "path", makeString(screenshot));
    addMember(screenshotValue, "bytes", makeNumber(static_cast<double>(screenshotBytes)));
    addMember(screenshotValue, "written", makeBool(!screenshot.empty() && screenshotBytes > 0));
    addMember(report, "screenshot", std::move(screenshotValue));

    addMember(report, "frame", makeNumber(static_cast<double>(stats.frame)));
    addMember(report, "entities", makeNumber(static_cast<double>(stats.entities)));
    addMember(report, "frameMs", makeNumber(stats.frameMs));
    addMember(report, "elapsedMs", makeNumber(elapsedMs));
    return report;
}

struct InputActionTrack {
    std::string name;
    bool vector2 = false;
    std::uint64_t pressed = 0;
    std::uint64_t canceled = 0;
    float value = 0.0f;
    float axisX = 0.0f;
    float axisY = 0.0f;
};

JsonValue inputReportJson(const InputPlan& plan, const std::string& asset,
                          const std::string& source, const std::string& planPath,
                          const bool available, const std::uint64_t frames,
                          const std::size_t appliedLines,
                          const std::vector<InputActionTrack>& tracks,
                          const std::vector<std::string>& warnings) {
    JsonValue report = makeObject();
    addMember(report, "available", makeBool(available));
    addMember(report, "asset", makeString(asset));
    addMember(report, "source", makeString(source));
    addMember(report, "plan", makeString(planPath));
    addMember(report, "planLines", makeNumber(static_cast<double>(plan.lineCount)));
    addMember(report, "appliedLines", makeNumber(static_cast<double>(appliedLines)));
    addMember(report, "frames", makeNumber(static_cast<double>(frames)));

    JsonValue actions = makeArray();
    for (const InputActionTrack& track : tracks) {
        JsonValue action = makeObject();
        addMember(action, "name", makeString(track.name));
        addMember(action, "pressed", makeNumber(static_cast<double>(track.pressed)));
        addMember(action, "canceled", makeNumber(static_cast<double>(track.canceled)));
        if (track.vector2) {
            JsonValue axis = makeArray();
            addElement(axis, makeNumber(track.axisX));
            addElement(axis, makeNumber(track.axisY));
            addMember(action, "lastValue", std::move(axis));
        } else {
            addMember(action, "lastValue", makeNumber(track.value));
        }
        addElement(actions, std::move(action));
    }
    addMember(report, "actions", std::move(actions));

    JsonValue warningArray = makeArray();
    for (const std::string& warning : warnings) {
        addElement(warningArray, makeString(warning));
    }
    addMember(report, "warnings", std::move(warningArray));
    return report;
}

void addInputTraceReport(JsonValue& report, const std::filesystem::path& path,
                         const std::size_t lines, const bool truncated) {
    addMember(report, "trace", makeString(path.string()));
    addMember(report, "traceLines", makeNumber(static_cast<double>(lines)));
    addMember(report, "traceTruncated", makeBool(truncated));
}

#if defined(HBN_CLI_HAS_SESSION)
constexpr std::uint64_t kMaxInputTraceFrames = 10000;

JsonValue inputTraceFrameJson(const std::uint64_t frame,
                              const std::vector<InputActionTrack>& tracks,
                              const hbn::InputService& input) {
    JsonValue line = makeObject();
    addMember(line, "frame", makeNumber(static_cast<double>(frame)));
    JsonValue actions = makeArray();
    for (const InputActionTrack& track : tracks) {
        const hbn::InputActionState state = input.action(track.name);
        JsonValue action = makeObject();
        addMember(action, "name", makeString(track.name));
        addMember(action, "pressed", makeBool(state.pressed));
        addMember(action, "held", makeBool(state.held));
        addMember(action, "released", makeBool(state.released));
        if (track.vector2) {
            JsonValue axis = makeArray();
            addElement(axis, makeNumber(state.axis.x));
            addElement(axis, makeNumber(state.axis.y));
            addMember(action, "axis", std::move(axis));
        } else {
            addMember(action, "value", makeNumber(state.value));
        }
        addElement(actions, std::move(action));
    }
    addMember(line, "actions", std::move(actions));
    return line;
}

JsonValue dryRunReport(const std::string& scene, const std::string& assetsRoot,
                       const std::string& assembly, const std::string& screenshot,
                       const bool headless, const std::uint32_t width, const std::uint32_t height,
                       const std::uint64_t frames, const double fixedDelta,
                       const std::string& reportPath) {
    JsonValue report = makeObject();
    addMember(report, "schema", makeNumber(1));
    addMember(report, "executed", makeBool(false));
    addMember(report, "scene", makeString(scene));
    addMember(report, "assetsRoot", makeString(assetsRoot));
    addMember(report, "frames", makeNumber(static_cast<double>(frames)));
    addMember(report, "fixedDelta", makeNumber(fixedDelta));
    addMember(report, "headless", makeBool(headless));
    addMember(report, "windowWidth", makeNumber(width));
    addMember(report, "windowHeight", makeNumber(height));
    addMember(report, "screenshot", makeString(screenshot));
    addMember(report, "scriptAssembly", makeString(assembly));
    addMember(report, "report", makeString(reportPath));
    return report;
}
#endif

} // namespace

#if !defined(HBN_CLI_HAS_SESSION)
Response runRuntime(const Options&) {
    return failure("run", "unavailable",
                   "hbn_session is not enabled in this build (HBN_ENABLE_SESSION=OFF)",
                   static_cast<int>(ExitCode::Environment));
}
#else

Response runRuntime(const Options& options) {
    hbn::editor::ProjectConfig project;
    Response error;
    if (!loadProject(options, project, error)) {
        return relabel(std::move(error), "run");
    }

    std::string sceneValue = options.value("scene");
    if (sceneValue.empty()) {
        sceneValue = project.scene;
    }
    if (sceneValue.empty()) {
        return failure("run", "invalid_project", "project does not configure a scene",
                       static_cast<int>(ExitCode::Invalid));
    }
    const std::filesystem::path scenePath = project.resolve(sceneValue);
    std::error_code filesystemError;
    if (!std::filesystem::is_regular_file(scenePath, filesystemError)) {
        return failure("run", "scene_not_found", "scene file not found: " + scenePath.string(),
                       static_cast<int>(ExitCode::NotFound));
    }

    const std::string assetsRoot = detectAssetsRoot(project, options, error);
    if (!error.json.IsNull()) {
        return relabel(std::move(error), "run");
    }

    std::string scriptAssembly;
    std::string scriptRuntimeConfig;
    std::string scriptBootstrap;
    if (!resolveScriptPaths(project, options, scriptAssembly, scriptRuntimeConfig, scriptBootstrap,
                            error)) {
        return relabel(std::move(error), "run");
    }

    int frames = project.run.frames;
    if (options.has("frames")) {
        const std::optional<int> parsed = parseInt(options.value("frames"));
        if (!parsed.has_value() || *parsed < 0) {
            return failure("run", "invalid_argument", "--frames must be zero or greater",
                           static_cast<int>(ExitCode::Usage));
        }
        frames = *parsed;
    }

    double fixedDelta = project.run.fixedDelta;
    if (options.has("dt")) {
        const std::optional<double> parsed = parseNumber(options.value("dt"));
        if (!parsed.has_value() || !(*parsed > 0.0) || *parsed > 10.0) {
            return failure("run", "invalid_argument", "--dt must be in (0, 10]",
                           static_cast<int>(ExitCode::Usage));
        }
        fixedDelta = *parsed;
    }

    const bool inputPlanRequested = options.has("input-plan");
    InputPlan inputPlan;
    std::string inputPlanPath;
    if (inputPlanRequested) {
        const std::string planValue = options.value("input-plan");
        if (planValue.empty()) {
            return failure("run", "invalid_argument", "--input-plan requires a path",
                           static_cast<int>(ExitCode::Usage));
        }
        const std::filesystem::path planPath = project.resolve(planValue);
        std::error_code planError;
        if (!std::filesystem::is_regular_file(planPath, planError)) {
            return failure("run", "not_found", "input plan not found: " + planPath.string(),
                           static_cast<int>(ExitCode::NotFound));
        }
        std::string parseError;
        if (!parseInputPlanFile(planPath, inputPlan, &parseError)) {
            return failure("run", "plan_invalid", parseError, static_cast<int>(ExitCode::Invalid));
        }
        inputPlanPath = planPath.string();
    }

    const bool inputTraceRequested = options.has("input-trace");
    std::filesystem::path inputTracePath;
    if (inputTraceRequested) {
        if (!inputPlanRequested) {
            return failure("run", "invalid_argument", "--input-trace requires --input-plan",
                           static_cast<int>(ExitCode::Usage));
        }
        const std::string traceValue = options.value("input-trace");
        if (traceValue.empty()) {
            return failure("run", "invalid_argument", "--input-trace requires a path",
                           static_cast<int>(ExitCode::Usage));
        }
        inputTracePath = project.resolve(traceValue);
    }

    int width = project.run.width;
    int height = project.run.height;
    if (options.has("width")) {
        const std::optional<int> parsed = parseInt(options.value("width"));
        if (!parsed.has_value()) {
            return failure("run", "invalid_argument", "--width must be an integer",
                           static_cast<int>(ExitCode::Usage));
        }
        width = *parsed;
    }
    if (options.has("height")) {
        const std::optional<int> parsed = parseInt(options.value("height"));
        if (!parsed.has_value()) {
            return failure("run", "invalid_argument", "--height must be an integer",
                           static_cast<int>(ExitCode::Usage));
        }
        height = *parsed;
    }
    if (width <= 0 || width > 32768 || height <= 0 || height > 32768) {
        return failure("run", "invalid_argument", "--width/--height must be in [1, 32768]",
                       static_cast<int>(ExitCode::Usage));
    }

    const std::string screenshotValue = options.value("screenshot");
    const bool screenshotRequested = !screenshotValue.empty();
    const bool headless = options.flag("headless");
    if (headless && options.flag("window")) {
        return failure("run", "invalid_argument", "--headless and --window are mutually exclusive",
                       static_cast<int>(ExitCode::Usage));
    }
    const bool windowed = options.flag("window") || (screenshotRequested && !headless);

    std::filesystem::path screenshotPath;
    if (screenshotRequested) {
        screenshotPath = project.resolve(screenshotValue);
        const std::filesystem::path parent = screenshotPath.parent_path();
        if (!options.dryRun() && !parent.empty()) {
            std::filesystem::create_directories(parent, filesystemError);
            if (filesystemError) {
                return failure("run", "io_error",
                               "cannot create screenshot directory: " + filesystemError.message(),
                               static_cast<int>(ExitCode::Runtime));
            }
        }
    }

    std::string reportValue = options.value("report-json");
    if (reportValue.empty()) {
        reportValue = options.value("report");
    }
    if (reportValue.empty()) {
        reportValue =
            (std::filesystem::path(project.projectRoot) / "build" / "hobi_cli" / "run.json")
                .string();
    }
    const std::filesystem::path reportPath = project.resolve(reportValue);
    std::filesystem::path inputReportPath;
    if (inputPlanRequested) {
        std::string inputReportValue = options.value("input-report");
        if (inputReportValue.empty()) {
            inputReportValue = (std::filesystem::path(project.projectRoot) / "build" / "hobi_cli" /
                                "input-report.json")
                                   .string();
        }
        inputReportPath = project.resolve(inputReportValue);
    }

    hbn::editor::ToolchainConfig toolchain;
    bool toolchainLoaded = false;
    Response toolchainError;
    if (!loadToolchain(options, project, toolchain, toolchainLoaded, toolchainError)) {
        return relabel(std::move(toolchainError), "run");
    }
    const std::string renderer = toolchainLoaded ? toolchain.renderer : std::string{"unknown"};

    hbn::session::RuntimeConfig config;
    config.projectRoot = project.projectRoot;
    config.scene = scenePath.string();
    config.assetsRoot = assetsRoot;
    config.package = project.assets.package.empty() ? project.name : project.assets.package;
    config.scriptAssembly = scriptAssembly;
    config.scriptRuntimeConfig = scriptRuntimeConfig;
    config.scriptBootstrap = scriptBootstrap;
    config.headless = !windowed;
    config.width = static_cast<std::uint32_t>(width);
    config.height = static_cast<std::uint32_t>(height);
    config.fixedDelta = fixedDelta;
    config.enableScripts = !scriptAssembly.empty();

    std::string inputAssetSource = "builtin";
    const std::string inputAssetOption = options.value("input-asset");
    if (!inputAssetOption.empty()) {
        const std::filesystem::path resolved = project.resolve(inputAssetOption);
        std::error_code inputError;
        config.inputAsset = std::filesystem::is_regular_file(resolved, inputError)
                                ? resolved.string()
                                : inputAssetOption;
        inputAssetSource = "explicit";
    } else if (!project.input.cooked.empty() || !project.input.asset.empty()) {
        const std::string value =
            project.input.cooked.empty() ? project.input.asset : project.input.cooked;
        const std::filesystem::path resolved = project.resolve(value);
        std::error_code inputError;
        config.inputAsset =
            std::filesystem::is_regular_file(resolved, inputError) ? resolved.string() : value;
        inputAssetSource = "project";
    }
    const std::string inputOverridesOption = options.value("input-overrides");
    if (!inputOverridesOption.empty()) {
        config.inputOverrides = project.resolve(inputOverridesOption);
    } else if (!project.input.overrides.empty()) {
        config.inputOverrides = project.resolve(project.input.overrides);
    }

    if (options.dryRun()) {
        JsonValue result =
            dryRunReport(scenePath.string(), assetsRoot, scriptAssembly, screenshotPath.string(),
                         config.headless, config.width, config.height,
                         static_cast<std::uint64_t>(frames), fixedDelta, reportPath.string());
        addMember(result, "ok", makeBool(true));
        addMember(result, "errors", makeArray());
        if (inputPlanRequested) {
            JsonValue input = inputReportJson(
                inputPlan, config.inputAsset.empty() ? "builtin" : config.inputAsset,
                inputAssetSource, inputPlanPath, false, static_cast<std::uint64_t>(frames), 0, {},
                inputPlan.warnings);
            if (inputTraceRequested) {
                addInputTraceReport(input, inputTracePath, 0, false);
            }
            addMember(result, "input", std::move(input));
        }
        return success("run", std::move(result), "would run " + scenePath.string());
    }

    const auto start = std::chrono::steady_clock::now();
    hbn::session::RuntimeSession session;
    hbn::session::RuntimeStats stats;
    bool ok = true;
    std::string failureCode;
    std::string failureMessage;
    std::size_t screenshotBytes = 0;
    std::vector<InputActionTrack> inputTracks;
    std::vector<std::string> inputWarnings;
    std::size_t inputAppliedLines = 0;
    std::ofstream inputTraceStream;
    std::size_t inputTraceLines = 0;
    bool inputTraceTruncated = false;
    if (inputTraceRequested) {
        const std::filesystem::path parent = inputTracePath.parent_path();
        if (!parent.empty()) {
            std::filesystem::create_directories(parent, filesystemError);
            if (filesystemError) {
                return failure("run", "io_error",
                               "cannot create input trace directory: " + filesystemError.message(),
                               static_cast<int>(ExitCode::Runtime));
            }
        }
        inputTraceStream.open(inputTracePath, std::ios::binary | std::ios::trunc);
        if (!inputTraceStream) {
            return failure("run", "io_error",
                           "cannot open input trace file: " + inputTracePath.string(),
                           static_cast<int>(ExitCode::Runtime));
        }
    }

    std::string runtimeError;
    if (!session.initialize(config, &runtimeError)) {
        ok = false;
        failureCode = "runtime_error";
        failureMessage = runtimeError;
    } else if (!session.loadScene(scenePath.string(), &runtimeError)) {
        ok = false;
        failureCode = "runtime_error";
        failureMessage = runtimeError;
    } else if (inputPlanRequested) {
        hbn::InputService* input = session.input();
        if (input == nullptr) {
            ok = false;
            failureCode = "input_unavailable";
            failureMessage = "input plan requires an available input service";
        } else {
            const std::vector<hbn::InputActionInfo> availableActions = input->actions();
            std::vector<InputPlanLine> scheduled;
            for (const InputPlanLine& line : inputPlan.lines) {
                if (line.player != 0) {
                    inputWarnings.push_back("input plan line " + std::to_string(line.sourceLine) +
                                            ": player " + std::to_string(line.player) +
                                            " is unavailable; skipped");
                    continue;
                }
                const auto found = std::find_if(availableActions.begin(), availableActions.end(),
                                                [&line](const hbn::InputActionInfo& action) {
                                                    return action.name == line.action;
                                                });
                if (found == availableActions.end()) {
                    std::string message = "input plan line " + std::to_string(line.sourceLine) +
                                          ": unknown action '" + line.action + "'";
                    if (options.flag("strict-plan")) {
                        ok = false;
                        failureCode = "plan_invalid";
                        failureMessage = message;
                        break;
                    }
                    inputWarnings.push_back(message + "; skipped");
                    continue;
                }
                if (line.frame >= static_cast<std::uint64_t>(frames)) {
                    std::string message = "input plan line " + std::to_string(line.sourceLine) +
                                          ": frame " + std::to_string(line.frame) +
                                          " is beyond --frames=" + std::to_string(frames);
                    if (options.flag("strict-plan")) {
                        ok = false;
                        failureCode = "plan_invalid";
                        failureMessage = message;
                        break;
                    }
                    inputWarnings.push_back(message + "; skipped");
                    continue;
                }

                scheduled.push_back(line);
                if (std::none_of(inputTracks.begin(), inputTracks.end(),
                                 [&line](const InputActionTrack& track) {
                                     return track.name == line.action;
                                 })) {
                    InputActionTrack track;
                    track.name = line.action;
                    track.vector2 = found->type == hbn::InputActionType::Value &&
                                    found->controlType == "Vector2";
                    inputTracks.push_back(std::move(track));
                }
            }

            if (ok) {
                for (std::uint64_t frame = 0; frame < static_cast<std::uint64_t>(frames); ++frame) {
                    for (const InputPlanLine& line : scheduled) {
                        if (line.frame != frame) {
                            continue;
                        }
                        hbn::InputInjection injection;
                        injection.player = line.player;
                        injection.action = line.action;
                        injection.hasButton = line.hasButton;
                        injection.button = line.button;
                        injection.hasValue = line.hasValue;
                        injection.value = line.value;
                        injection.hasAxis = line.hasAxis;
                        injection.axis = {line.axisX, line.axisY};
                        input->queueInjection(injection);
                        ++inputAppliedLines;
                    }
                    if (!session.step(static_cast<float>(fixedDelta), &runtimeError)) {
                        ok = false;
                        failureCode = "runtime_error";
                        failureMessage = runtimeError;
                        break;
                    }
                    for (InputActionTrack& track : inputTracks) {
                        const hbn::InputActionState state = input->action(track.name);
                        if (state.pressed) {
                            ++track.pressed;
                        }
                        if (state.released) {
                            ++track.canceled;
                        }
                        track.value = state.value;
                        track.axisX = state.axis.x;
                        track.axisY = state.axis.y;
                    }
                    if (inputTraceRequested) {
                        if (inputTraceLines < kMaxInputTraceFrames) {
                            inputTraceStream
                                << serialize(inputTraceFrameJson(frame, inputTracks, *input))
                                << '\n';
                            if (!inputTraceStream) {
                                ok = false;
                                failureCode = "io_error";
                                failureMessage =
                                    "failed to write input trace: " + inputTracePath.string();
                                break;
                            }
                            ++inputTraceLines;
                        } else if (!inputTraceTruncated) {
                            inputTraceTruncated = true;
                            inputWarnings.push_back("input trace truncated after " +
                                                    std::to_string(kMaxInputTraceFrames) +
                                                    " frames");
                        }
                    }
                }
            }
        }
    } else if (!session.runFrames(static_cast<std::uint64_t>(frames), &runtimeError)) {
        ok = false;
        failureCode = "runtime_error";
        failureMessage = runtimeError;
    }

    if (ok) {
        stats = session.stats();
        if (!stats.lastError.empty()) {
            ok = false;
            failureCode = "runtime_error";
            failureMessage = stats.lastError;
        }
    }

    if (ok && screenshotRequested) {
        if (!session.screenshot(screenshotPath.string(), &runtimeError)) {
            ok = false;
            failureCode = "screenshot_unavailable";
            failureMessage = runtimeError;
        } else {
            std::error_code sizeError;
            screenshotBytes =
                static_cast<std::size_t>(std::filesystem::file_size(screenshotPath, sizeError));
            if (sizeError || screenshotBytes == 0) {
                ok = false;
                failureCode = "screenshot_failed";
                failureMessage = "screenshot is empty: " + screenshotPath.string();
            }
        }
    }

    if (ok) {
        stats = session.stats();
    }
    const bool inputServiceAvailable = session.input() != nullptr;
    session.shutdown();
    if (inputTraceStream.is_open()) {
        inputTraceStream.close();
        if (!inputTraceStream && ok) {
            ok = false;
            failureCode = "io_error";
            failureMessage = "failed to close input trace: " + inputTracePath.string();
        }
    }

    const double elapsedMs =
        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();

    JsonValue inputReport;
    if (inputPlanRequested) {
        inputReport = inputReportJson(
            inputPlan, config.inputAsset.empty() ? "builtin" : config.inputAsset, inputAssetSource,
            inputPlanPath, inputServiceAvailable, static_cast<std::uint64_t>(frames),
            inputAppliedLines, inputTracks, inputWarnings);
        if (inputTraceRequested) {
            addInputTraceReport(inputReport, inputTracePath, inputTraceLines, inputTraceTruncated);
        }
        JsonValue inputFile = makeObject();
        addMember(inputFile, "schema", makeNumber(1));
        addMember(inputFile, "input", inputReport);
        std::string inputReportError;
        if (!writeReport(inputReportPath, inputFile, inputReportError)) {
            ok = false;
            failureCode = "io_error";
            failureMessage = inputReportError;
        }
    }

    JsonValue report =
        statsReport(stats, scenePath.string(), scriptAssembly, renderer, screenshotPath.string(),
                    screenshotBytes, config.headless, config.width, config.height,
                    static_cast<std::uint64_t>(frames), fixedDelta, elapsedMs);
    if (inputPlanRequested) {
        addMember(report, "input", inputReport);
    }
    JsonValue errors = makeArray();
    if (!ok && !failureMessage.empty()) {
        addElement(errors, makeString(failureMessage));
    }
    if (!stats.lastError.empty() && stats.lastError != failureMessage) {
        addElement(errors, makeString(stats.lastError));
    }
    addMember(report, "ok", makeBool(ok && errors.array_value.empty()));
    addMember(report, "report", makeString(reportPath.string()));
    addMember(report, "errors", std::move(errors));

    std::string reportError;
    if (!writeReport(reportPath, report, reportError)) {
        ok = false;
        failureCode = "io_error";
        failureMessage = reportError;
    }

    JsonValue result = report;
    Response response =
        success("run", std::move(result), ok ? "ran " + scenePath.string() : "run failed");
    if (!ok) {
        int exitCode = exitCodeForError(failureCode);
        if (failureCode == "screenshot_unavailable" || failureCode == "screenshot_failed") {
            exitCode = static_cast<int>(ExitCode::ScreenshotUnavailable);
        }
        markFailure(response, failureCode.empty() ? "runtime_error" : failureCode,
                    failureMessage.empty() ? "run failed" : failureMessage, exitCode);
    }
    return response;
}
#endif

} // namespace hobi::cli
