#include "scene_runtime.hpp"

#include <hbn/session/runtime.hpp>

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

bool writeReport(const std::string& path, const SceneRuntimeOptions& options,
                 const hbn::session::RuntimeStats& stats, const std::size_t screenshotBytes,
                 const double elapsedMs, const bool ok, const std::vector<std::string>& errors,
                 std::string* error) {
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
    stream << "    \"players\": " << stats.timelinePlayers << "\n";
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

    stream << "  \"features\": {\n";
    stream << "    \"audio\": " << jsonBool(stats.features.audio) << ",\n";
    stream << "    \"timeline\": " << jsonBool(stats.features.timeline) << ",\n";
    stream << "    \"ui\": " << jsonBool(stats.features.ui) << ",\n";
    stream << "    \"vfx\": " << jsonBool(stats.features.vfx) << ",\n";
    stream << "    \"nav\": " << jsonBool(stats.features.nav) << ",\n";
    stream << "    \"ai\": " << jsonBool(stats.features.ai) << ",\n";
    stream << "    \"streaming\": " << jsonBool(stats.features.streaming) << "\n";
    stream << "  },\n";

    const bool screenshotWritten = !options.screenshot.empty() && screenshotBytes > 0;
    stream << "  \"screenshot\": {\n";
    stream << "    \"path\": " << jsonString(options.screenshot) << ",\n";
    stream << "    \"bytes\": " << screenshotBytes << ",\n";
    stream << "    \"written\": " << jsonBool(screenshotWritten) << "\n";
    stream << "  },\n";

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
    config.headless = options.headless;
    config.realtime = options.realtime;
    config.enableAudio = options.audio;
    config.enableScripts = !options.scriptAssembly.empty();
    config.width = options.width;
    config.height = options.height;
    config.fixedDelta = options.fixedDelta;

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
    } else if (!session.runFrames(options.frames, &runtimeError)) {
        ok = false;
        failureCode = "runtime_error";
        errors.push_back(runtimeError);
    } else {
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
    const double elapsedMs =
        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();

    std::string reportError;
    if (!options.reportJson.empty() &&
        !writeReport(options.reportJson, options, stats, screenshotBytes, elapsedMs, ok, errors,
                     &reportError)) {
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
