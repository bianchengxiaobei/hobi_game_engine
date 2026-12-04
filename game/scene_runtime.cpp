#include "scene_runtime.hpp"

#include "input_plan.hpp"

#include <hbn/input/input.hpp>
#include <hbn/session/runtime.hpp>

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

namespace hbn::game {
namespace {

std::string jsonString(const std::string_view value) {
    std::string result;
    result.reserve(value.size() + 2);
    result.push_back('"');
    for (const char character : value) {
        const unsigned char byte = static_cast<unsigned char>(character);
        switch (byte) {
        case '"':
            result += "\\\"";
            break;
        case '\\':
            result += "\\\\";
            break;
        case '\b':
            result += "\\b";
            break;
        case '\f':
            result += "\\f";
            break;
        case '\n':
            result += "\\n";
            break;
        case '\r':
            result += "\\r";
            break;
        case '\t':
            result += "\\t";
            break;
        default:
            if (byte < 0x20U) {
                constexpr char kHex[] = "0123456789abcdef";
                result += "\\u00";
                result.push_back(kHex[byte >> 4U]);
                result.push_back(kHex[byte & 0x0FU]);
            } else {
                result.push_back(character);
            }
            break;
        }
    }
    result.push_back('"');
    return result;
}

std::string jsonBool(const bool value) { return value ? "true" : "false"; }

constexpr std::uint64_t kMaxInputTraceFrames = 10000;

struct InputActionTrack {
    std::string name;
    bool vector2 = false;
    std::uint64_t pressed = 0;
    std::uint64_t canceled = 0;
    float value = 0.0f;
    float axisX = 0.0f;
    float axisY = 0.0f;
};

struct InputReportData {
    bool requested = false;
    bool available = false;
    std::string asset;
    std::string source;
    std::string plan;
    std::size_t planLines = 0;
    std::size_t appliedLines = 0;
    std::uint64_t frames = 0;
    std::vector<InputActionTrack> tracks;
    std::vector<std::string> warnings;
    std::string trace;
    std::size_t traceLines = 0;
    bool traceTruncated = false;
};

void writeInputObject(std::ostream& stream, const InputReportData& input) {
    stream << "{\n";
    stream << "    \"available\": " << jsonBool(input.available) << ",\n";
    stream << "    \"asset\": " << jsonString(input.asset) << ",\n";
    stream << "    \"source\": " << jsonString(input.source) << ",\n";
    stream << "    \"plan\": " << jsonString(input.plan) << ",\n";
    stream << "    \"planLines\": " << input.planLines << ",\n";
    stream << "    \"appliedLines\": " << input.appliedLines << ",\n";
    stream << "    \"frames\": " << input.frames << ",\n";
    stream << "    \"actions\": [";
    for (std::size_t index = 0; index < input.tracks.size(); ++index) {
        const InputActionTrack& track = input.tracks[index];
        if (index != 0) {
            stream << ", ";
        }
        stream << "{\"name\": " << jsonString(track.name) << ", \"pressed\": " << track.pressed
               << ", \"canceled\": " << track.canceled << ", \"lastValue\": ";
        if (track.vector2) {
            stream << '[' << track.axisX << ", " << track.axisY << ']';
        } else {
            stream << track.value;
        }
        stream << '}';
    }
    stream << "],\n";
    stream << "    \"warnings\": [";
    for (std::size_t index = 0; index < input.warnings.size(); ++index) {
        if (index != 0) {
            stream << ", ";
        }
        stream << jsonString(input.warnings[index]);
    }
    stream << ']';
    if (!input.trace.empty()) {
        stream << ",\n    \"trace\": " << jsonString(input.trace);
        stream << ",\n    \"traceLines\": " << input.traceLines;
        stream << ",\n    \"traceTruncated\": " << jsonBool(input.traceTruncated);
    }
    stream << "\n  }";
}

void writeInputTraceLine(std::ostream& stream, const std::uint64_t frame,
                         const std::vector<InputActionTrack>& tracks,
                         const hbn::InputService& input) {
    stream << "{\"frame\": " << frame << ", \"actions\": [";
    for (std::size_t index = 0; index < tracks.size(); ++index) {
        const InputActionTrack& track = tracks[index];
        const hbn::InputActionState state = input.action(track.name);
        if (index != 0) {
            stream << ", ";
        }
        stream << "{\"name\": " << jsonString(track.name)
               << ", \"pressed\": " << jsonBool(state.pressed)
               << ", \"held\": " << jsonBool(state.held)
               << ", \"released\": " << jsonBool(state.released);
        if (track.vector2) {
            stream << ", \"axis\": [" << state.axis.x << ", " << state.axis.y << ']';
        } else {
            stream << ", \"value\": " << state.value;
        }
        stream << '}';
    }
    stream << "]}\n";
}

bool writeInputReport(const std::string& path, const InputReportData& input, std::string* error) {
    std::error_code filesystemError;
    const std::filesystem::path reportPath(path);
    if (!reportPath.parent_path().empty()) {
        std::filesystem::create_directories(reportPath.parent_path(), filesystemError);
        if (filesystemError) {
            if (error != nullptr) {
                *error = "cannot create input report directory: " + filesystemError.message();
            }
            return false;
        }
    }
    std::ofstream stream(reportPath, std::ios::binary | std::ios::trunc);
    if (!stream) {
        if (error != nullptr) {
            *error = "cannot open input report file: " + path;
        }
        return false;
    }
    stream << std::setprecision(10);
    stream << "{\n  \"schema\": 1,\n  \"input\": ";
    writeInputObject(stream, input);
    stream << "\n}\n";
    if (!stream) {
        if (error != nullptr) {
            *error = "failed to write input report file: " + path;
        }
        return false;
    }
    return true;
}

bool writeReport(const std::string& path, const SceneRuntimeOptions& options,
                 const hbn::session::RuntimeStats& stats, const std::size_t screenshotBytes,
                 const double elapsedMs, const bool ok, const std::vector<std::string>& errors,
                 const InputReportData* input, std::string* error) {
    std::error_code filesystemError;
    const std::filesystem::path reportPath(path);
    if (!reportPath.parent_path().empty()) {
        std::filesystem::create_directories(reportPath.parent_path(), filesystemError);
        if (filesystemError) {
            if (error != nullptr) {
                *error = "cannot create report directory: " + filesystemError.message();
            }
            return false;
        }
    }

    std::ofstream stream(reportPath, std::ios::binary | std::ios::trunc);
    if (!stream) {
        if (error != nullptr) {
            *error = "cannot open report file: " + path;
        }
        return false;
    }

    stream << std::setprecision(10);
    stream << "{\n";
    stream << "  \"schema\": 1,\n";
    stream << "  \"runtime\": \"scene\",\n";
    stream << "  \"scene\": " << jsonString(options.scene) << ",\n";
    stream << "  \"assetsRoot\": " << jsonString(options.assetsRoot) << ",\n";
    stream << "  \"package\": " << jsonString(options.package) << ",\n";
    stream << "  \"frames\": " << options.frames << ",\n";
    stream << "  \"fixedDelta\": " << options.fixedDelta << ",\n";
    stream << "  \"headless\": " << jsonBool(options.headless) << ",\n";
    stream << "  \"windowWidth\": " << options.width << ",\n";
    stream << "  \"windowHeight\": " << options.height << ",\n";

    stream << "  \"scripts\": {\n";
    stream << "    \"active\": " << stats.scriptsActive << ",\n";
    stream << "    \"failed\": " << stats.scriptsFailed << ",\n";
    stream << "    \"assembly\": " << jsonString(options.scriptAssembly) << "\n";
    stream << "  },\n";

    stream << "  \"physics\": {\n";
    stream << "    \"bodies\": " << stats.physicsBodies << "\n";
    stream << "  },\n";

    stream << "  \"render\": {\n";
    stream << "    \"objects\": " << stats.renderObjects << "\n";
    stream << "  },\n";

    stream << "  \"audio\": {\n";
    stream << "    \"voices\": " << stats.audioVoices << ",\n";
    stream << "    \"playing\": " << stats.audioPlaying << "\n";
    stream << "  },\n";

    stream << "  \"timeline\": {\n";
    stream << "    \"players\": " << stats.timelinePlayers << ",\n";
    stream << "    \"playing\": " << stats.timelinePlaying << "\n";
    stream << "  },\n";

    stream << "  \"vfx\": {\n";
    stream << "    \"particles\": " << stats.vfxParticles << "\n";
    stream << "  },\n";

    stream << "  \"nav\": {\n";
    stream << "    \"agents\": " << stats.navAgents << "\n";
    stream << "  },\n";

    stream << "  \"ai\": {\n";
    stream << "    \"behaviorTrees\": " << stats.behaviorTrees << "\n";
    stream << "  },\n";

    stream << "  \"streaming\": {\n";
    stream << "    \"cells\": " << stats.streamingCells << "\n";
    stream << "  },\n";

    stream << "  \"localization\": {\n";
    stream << "    \"locale\": " << jsonString(stats.locale) << ",\n";
    stream << "    \"enabled\": " << jsonBool(stats.features.localization) << "\n";
    stream << "  },\n";

    stream << "  \"features\": {\n";
    stream << "    \"audio\": " << jsonBool(stats.features.audio) << ",\n";
    stream << "    \"timeline\": " << jsonBool(stats.features.timeline) << ",\n";
    stream << "    \"ui\": " << jsonBool(stats.features.ui) << ",\n";
    stream << "    \"vfx\": " << jsonBool(stats.features.vfx) << ",\n";
    stream << "    \"nav\": " << jsonBool(stats.features.nav) << ",\n";
    stream << "    \"ai\": " << jsonBool(stats.features.ai) << ",\n";
    stream << "    \"streaming\": " << jsonBool(stats.features.streaming) << ",\n";
    stream << "    \"localization\": " << jsonBool(stats.features.localization) << "\n";
    stream << "  },\n";

    const bool screenshotWritten = !options.screenshot.empty() && screenshotBytes > 0;
    stream << "  \"screenshot\": {\n";
    stream << "    \"path\": " << jsonString(options.screenshot) << ",\n";
    stream << "    \"bytes\": " << screenshotBytes << ",\n";
    stream << "    \"written\": " << jsonBool(screenshotWritten) << "\n";
    stream << "  },\n";
    if (input != nullptr && input->requested) {
        stream << "  \"input\": ";
        writeInputObject(stream, *input);
        stream << ",\n";
    }

    stream << "  \"frame\": " << stats.frame << ",\n";
    stream << "  \"entities\": " << stats.entities << ",\n";
    stream << "  \"frameMs\": " << stats.frameMs << ",\n";
    stream << "  \"elapsedMs\": " << elapsedMs << ",\n";
    stream << "  \"ok\": " << jsonBool(ok) << ",\n";
    stream << "  \"report\": " << jsonString(path) << ",\n";
    stream << "  \"errors\": [";
    for (std::size_t index = 0; index < errors.size(); ++index) {
        if (index != 0) {
            stream << ", ";
        }
        stream << jsonString(errors[index]);
    }
    stream << "]\n";
    stream << "}\n";
    if (!stream) {
        if (error != nullptr) {
            *error = "failed to write report file: " + path;
        }
        return false;
    }
    return true;
}

int failUsage(const std::string& message) {
    std::fprintf(stderr, "%s\n", message.c_str());
    return 2;
}

} // namespace

int runSceneRuntime(const SceneRuntimeOptions& options) {
    if (options.scene.empty()) {
        return failUsage("scene runtime requires --scene");
    }
    if (!options.screenshot.empty() && options.headless) {
        return failUsage("scene runtime --screenshot requires --window");
    }

    hbn::session::RuntimeConfig config;
    config.scene = options.scene;
    config.assetsRoot = options.assetsRoot;
    config.package = options.package;
    config.scriptAssembly = options.scriptAssembly;
    config.scriptRuntimeConfig = options.scriptRuntimeConfig;
    config.scriptBootstrap = options.scriptBootstrap;
    config.inputAsset = options.inputAsset;
    config.inputOverrides = options.inputOverrides;
    config.language = options.language;
    config.languageSettings = options.languageSettings;
    config.languagesRoot = options.languagesRoot;
    if (!options.defaultLocale.empty()) {
        config.defaultLocale = options.defaultLocale;
    }
    config.headless = options.headless;
    config.realtime = options.realtime;
    config.enableAudio = options.audio;
    config.enableScripts = !options.scriptAssembly.empty();
    config.width = options.width;
    config.height = options.height;
    config.fixedDelta = options.fixedDelta;

    InputPlan inputPlan;
    InputReportData inputData;
    if (!options.inputPlan.empty()) {
        std::string planError;
        if (!parseInputPlanFile(options.inputPlan, inputPlan, &planError)) {
            std::fprintf(stderr, "scene runtime: %s\n", planError.c_str());
            return 1;
        }
        inputData.requested = true;
        inputData.asset = options.inputAsset.empty() ? "builtin" : options.inputAsset;
        inputData.source = "game";
        inputData.plan = options.inputPlan;
        inputData.planLines = inputPlan.lineCount;
        inputData.frames = options.frames;
        inputData.trace = options.inputTrace;
    }
    std::ofstream inputTraceStream;
    if (!options.inputTrace.empty()) {
        if (!inputData.requested) {
            return failUsage("scene runtime --input-trace requires --input-plan");
        }
        const std::filesystem::path tracePath(options.inputTrace);
        if (!tracePath.parent_path().empty()) {
            std::error_code traceError;
            std::filesystem::create_directories(tracePath.parent_path(), traceError);
            if (traceError) {
                std::fprintf(stderr, "scene runtime: cannot create input trace directory: %s\n",
                             traceError.message().c_str());
                return 1;
            }
        }
        inputTraceStream.open(tracePath, std::ios::binary | std::ios::trunc);
        if (!inputTraceStream) {
            std::fprintf(stderr, "scene runtime: cannot open input trace: %s\n",
                         tracePath.string().c_str());
            return 1;
        }
    }

    const auto start = std::chrono::steady_clock::now();
    hbn::session::RuntimeSession session;
    hbn::session::RuntimeStats stats;
    std::vector<std::string> errors;
    std::string failureCode;
    std::size_t screenshotBytes = 0;
    bool ok = true;

    std::string runtimeError;
    if (!session.initialize(config, &runtimeError)) {
        ok = false;
        failureCode = "runtime_error";
        errors.push_back(runtimeError);
    } else if (!session.loadScene(options.scene, &runtimeError)) {
        ok = false;
        failureCode = "scene_load_failed";
        errors.push_back(runtimeError);
    } else if (inputData.requested) {
        hbn::InputService* input = session.input();
        if (input == nullptr) {
            ok = false;
            failureCode = "input_unavailable";
            errors.push_back("input plan requires an available input service");
        } else {
            inputData.available = true;
            const std::vector<hbn::InputActionInfo> availableActions = input->actions();
            std::vector<InputPlanLine> scheduled;
            for (const InputPlanLine& line : inputPlan.lines) {
                if (line.player != 0) {
                    inputData.warnings.push_back(
                        "input plan line " + std::to_string(line.sourceLine) + ": player " +
                        std::to_string(line.player) + " is unavailable; skipped");
                    continue;
                }
                const auto found = std::find_if(availableActions.begin(), availableActions.end(),
                                                [&line](const hbn::InputActionInfo& action) {
                                                    return action.name == line.action;
                                                });
                if (found == availableActions.end()) {
                    const std::string message = "input plan line " +
                                                std::to_string(line.sourceLine) +
                                                ": unknown action '" + line.action + "'";
                    if (options.strictPlan) {
                        ok = false;
                        failureCode = "plan_invalid";
                        errors.push_back(message);
                        break;
                    }
                    inputData.warnings.push_back(message + "; skipped");
                    continue;
                }
                if (line.frame >= options.frames) {
                    const std::string message =
                        "input plan line " + std::to_string(line.sourceLine) + ": frame " +
                        std::to_string(line.frame) +
                        " is beyond --frames=" + std::to_string(options.frames);
                    if (options.strictPlan) {
                        ok = false;
                        failureCode = "plan_invalid";
                        errors.push_back(message);
                        break;
                    }
                    inputData.warnings.push_back(message + "; skipped");
                    continue;
                }

                scheduled.push_back(line);
                if (std::none_of(inputData.tracks.begin(), inputData.tracks.end(),
                                 [&line](const InputActionTrack& track) {
                                     return track.name == line.action;
                                 })) {
                    InputActionTrack track;
                    track.name = line.action;
                    track.vector2 = found->type == hbn::InputActionType::Value &&
                                    found->controlType == "Vector2";
                    inputData.tracks.push_back(std::move(track));
                }
            }

            if (ok) {
                for (std::uint64_t frame = 0; frame < options.frames; ++frame) {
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
                        ++inputData.appliedLines;
                    }
                    if (!session.step(static_cast<float>(options.fixedDelta), &runtimeError)) {
                        ok = false;
                        failureCode = "runtime_error";
                        errors.push_back(runtimeError);
                        break;
                    }
                    for (InputActionTrack& track : inputData.tracks) {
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
                    if (inputTraceStream.is_open()) {
                        if (inputData.traceLines < kMaxInputTraceFrames) {
                            writeInputTraceLine(inputTraceStream, frame, inputData.tracks, *input);
                            if (!inputTraceStream) {
                                ok = false;
                                failureCode = "io_error";
                                errors.push_back("failed to write input trace: " +
                                                 options.inputTrace);
                                break;
                            }
                            ++inputData.traceLines;
                        } else if (!inputData.traceTruncated) {
                            inputData.traceTruncated = true;
                            inputData.warnings.push_back("input trace truncated after " +
                                                         std::to_string(kMaxInputTraceFrames) +
                                                         " frames");
                        }
                    }
                }
            }
        }
    } else if (!session.runFrames(options.frames, &runtimeError)) {
        ok = false;
        failureCode = "runtime_error";
        errors.push_back(runtimeError);
    }

    if (ok) {
        stats = session.stats();
        if (!stats.lastError.empty()) {
            ok = false;
            failureCode = "runtime_error";
            errors.push_back(stats.lastError);
        }
        if (stats.scriptsFailed != 0) {
            ok = false;
            failureCode = "script_failed";
            errors.push_back(std::to_string(stats.scriptsFailed) + " script(s) failed");
        }
        if (options.expectScriptInstances >= 0 &&
            stats.scriptsActive != static_cast<std::size_t>(options.expectScriptInstances)) {
            ok = false;
            failureCode = "script_count_mismatch";
            errors.push_back("script instance count mismatch: expected=" +
                             std::to_string(options.expectScriptInstances) +
                             " actual=" + std::to_string(stats.scriptsActive));
        }
        if (options.expectSceneObjects >= 0 &&
            stats.renderObjects != static_cast<std::size_t>(options.expectSceneObjects)) {
            ok = false;
            failureCode = "scene_object_mismatch";
            errors.push_back("render object count mismatch: expected=" +
                             std::to_string(options.expectSceneObjects) +
                             " actual=" + std::to_string(stats.renderObjects));
        }
        if (ok && !options.screenshot.empty()) {
            if (!session.screenshot(options.screenshot, &runtimeError)) {
                ok = false;
                failureCode = "screenshot_unavailable";
                errors.push_back(runtimeError);
            } else {
                std::error_code sizeError;
                screenshotBytes = static_cast<std::size_t>(
                    std::filesystem::file_size(options.screenshot, sizeError));
                if (sizeError || screenshotBytes == 0) {
                    ok = false;
                    failureCode = "screenshot_failed";
                    errors.push_back("screenshot is empty: " + options.screenshot);
                    screenshotBytes = 0;
                }
            }
        }
        stats = session.stats();
    }

    session.shutdown();
    if (inputTraceStream.is_open()) {
        inputTraceStream.close();
        if (!inputTraceStream && ok) {
            ok = false;
            failureCode = "io_error";
            errors.push_back("failed to close input trace: " + options.inputTrace);
        }
    }
    const double elapsedMs =
        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();

    if (inputData.requested && !options.inputReport.empty()) {
        std::string inputReportError;
        if (!writeInputReport(options.inputReport, inputData, &inputReportError)) {
            ok = false;
            failureCode = "io_error";
            errors.push_back(inputReportError);
        }
    }

    std::string reportError;
    if (!options.reportJson.empty() &&
        !writeReport(options.reportJson, options, stats, screenshotBytes, elapsedMs, ok, errors,
                     inputData.requested ? &inputData : nullptr, &reportError)) {
        ok = false;
        failureCode = "io_error";
        errors.push_back(reportError);
    }

    for (const std::string& message : errors) {
        std::fprintf(stderr, "scene runtime: %s\n", message.c_str());
    }

    if (ok) {
        return 0;
    }
    if (failureCode == "screenshot_unavailable" || failureCode == "screenshot_failed") {
        return 77;
    }
    if (failureCode == "script_failed" || failureCode == "script_count_mismatch") {
        return 9;
    }
    if (failureCode == "scene_object_mismatch") {
        return 6;
    }
    return 1;
}

} // namespace hbn::game
