#include <cerrno>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <string>

#include "AnimRetarget.h"

namespace {

void printUsage() {
    std::cout << "Usage: hbn_anim_retarget --source-clip <clip> --source-skeleton <json>\n"
                 "    --source-avatar <json> --target-skeleton <json> --target-avatar <json>\n"
                 "    --output <clip.ab> [--skeleton-output <json>] [--manifest <json>]\n"
                 "    [--fps 30] [--human-scale 0] [--root-mode hips] [--no-verify]\n"
                 "       hbn_anim_retarget --validate <manifest>\n"
                 "\n"
                 "  --source-clip      Source .ab or .anim clip\n"
                 "  --skeleton-output  Write the baked target skeleton JSON\n"
                 "  --manifest         Write a retarget manifest with hashes/report\n"
                 "  --fps              Output sample rate (default 30)\n"
                 "  --human-scale      Target scale; 0 uses target/source hips height\n"
                 "  --root-mode        hips or mass-center\n"
                 "  --no-verify        Skip decode/sample verification\n"
                 "  --validate         Verify a manifest, its hashes, and the baked clip\n";
}

bool parseFloat(const char* text, float& output) {
    errno = 0;
    char* end = nullptr;
    const float value = std::strtof(text, &end);
    if (errno != 0 || end == text || *end != '\0' || !std::isfinite(value)) {
        return false;
    }
    output = value;
    return true;
}

bool parseInt(const char* text, int& output) {
    errno = 0;
    char* end = nullptr;
    const long value = std::strtol(text, &end, 10);
    if (errno != 0 || end == text || *end != '\0' || value <= 0 || value > 100000) {
        return false;
    }
    output = static_cast<int>(value);
    return true;
}

} // namespace

int main(int argc, char** argv) {
    hbn::anim_retarget::RetargetFileOptions options;
    std::string manifestToValidate;
    for (int index = 1; index < argc; ++index) {
        const std::string argument = argv[index];
        if (argument == "--help" || argument == "-h") {
            printUsage();
            return 0;
        }
        if (argument == "--verify") {
            options.verify = true;
            continue;
        }
        if (argument == "--no-verify") {
            options.verify = false;
            continue;
        }
        if (index + 1 >= argc) {
            std::cerr << "missing value for " << argument << "\n";
            return 1;
        }
        const char* value = argv[++index];
        if (argument == "--source-clip") {
            options.sourceClip = value;
        } else if (argument == "--source-skeleton") {
            options.sourceSkeleton = value;
        } else if (argument == "--source-avatar") {
            options.sourceAvatar = value;
        } else if (argument == "--target-skeleton") {
            options.targetSkeleton = value;
        } else if (argument == "--target-avatar") {
            options.targetAvatar = value;
        } else if (argument == "--output") {
            options.output = value;
        } else if (argument == "--skeleton-output" || argument == "--skeleton-out") {
            options.skeletonOutput = value;
        } else if (argument == "--manifest") {
            options.manifest = value;
        } else if (argument == "--validate") {
            manifestToValidate = value;
        } else if (argument == "--fps") {
            if (!parseInt(value, options.settings.fps)) {
                std::cerr << "invalid --fps: " << value << "\n";
                return 1;
            }
        } else if (argument == "--human-scale") {
            if (!parseFloat(value, options.settings.humanScale) ||
                options.settings.humanScale < 0.0f) {
                std::cerr << "invalid --human-scale: " << value << "\n";
                return 1;
            }
        } else if (argument == "--root-mode") {
            const std::string mode = value;
            if (mode == "hips") {
                options.settings.rootMode = anim::HumanoidRootMode::Hips;
            } else if (mode == "mass-center" || mode == "mass_center") {
                options.settings.rootMode = anim::HumanoidRootMode::MassCenter;
            } else {
                std::cerr << "invalid --root-mode: " << value << "\n";
                return 1;
            }
        } else {
            std::cerr << "unknown argument: " << argument << "\n";
            return 1;
        }
    }

    hbn::anim_retarget::RetargetReport report;
    std::string error;
    if (!manifestToValidate.empty()) {
        if (!hbn::anim_retarget::validateManifest(manifestToValidate, report, error)) {
            std::cerr << "hbn_anim_retarget: " << error << "\n";
            return 1;
        }
        std::cout << "validated " << report.sampleCount << " samples, " << report.boneCount
                  << " bones; max translation " << report.maxTranslationError << ", max rotation "
                  << report.maxRotationErrorDegrees << " deg, max scale " << report.maxScaleError
                  << "\n";
        return 0;
    }

    if (!hbn::anim_retarget::retargetFile(options, report, error)) {
        std::cerr << "hbn_anim_retarget: " << error << "\n";
        return 1;
    }

    std::cout << "retargeted " << report.sampleCount << " samples, " << report.boneCount
              << " bones -> " << options.output << "\n";
    if (!options.skeletonOutput.empty()) {
        std::cout << "skeleton -> " << options.skeletonOutput << "\n";
    }
    if (!options.manifest.empty()) {
        std::cout << "manifest -> " << options.manifest << "\n";
    }
    if (options.verify) {
        std::cout << "verified: max translation " << report.maxTranslationError << ", max rotation "
                  << report.maxRotationErrorDegrees << " deg, max scale " << report.maxScaleError
                  << "\n";
    }
    return 0;
}
