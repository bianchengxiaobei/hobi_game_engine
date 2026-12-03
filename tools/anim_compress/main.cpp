#include <cerrno>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <string>

#include "AnimCompress.h"

namespace {

void printUsage() {
    std::cout << "Usage:\n"
                 "  hbn_anim_compress --input <clip.ab> --output <clip.abh> [--epsilon 0.001]\n"
                 "      [--chunk-size 16384] [--no-verify] [--no-adaptive-epsilon]\n"
                 "  hbn_anim_compress --decompress --input <clip.abh> --output <clip.ab>\n"
                 "  hbn_anim_compress --info --input <clip.abh>\n"
                 "\n"
                 "  --epsilon     Maximum per-curve component error (default 0.001)\n"
                 "  --chunk-size  Chunk payload bytes, 0 disables (default 16384)\n"
                 "  --no-verify   Skip the post-reduction error check\n"
                 "  --no-adaptive-epsilon  Fail instead of retrying with a smaller epsilon\n"
                 "  --decompress  Restore the embedded .ab payload\n"
                 "  --info        Print header/statistics only\n";
}

bool parseFloat(const char* text, float& output) {
    errno = 0;
    char* end = nullptr;
    const float value = std::strtof(text, &end);
    if (errno != 0 || end == text || *end != '\0' || !std::isfinite(value))
        return false;
    output = value;
    return true;
}

bool parseSize(const char* text, std::size_t& output) {
    errno = 0;
    char* end = nullptr;
    const unsigned long long value = std::strtoull(text, &end, 10);
    if (errno != 0 || end == text || *end != '\0' ||
        value > static_cast<unsigned long long>(std::numeric_limits<std::size_t>::max()))
        return false;
    output = static_cast<std::size_t>(value);
    return true;
}

} // namespace

int main(int argc, char** argv) {
    std::string input;
    std::string output;
    hbn::anim_compress::CompressSettings settings;
    bool decompress = false;
    bool info = false;

    for (int index = 1; index < argc; ++index) {
        const std::string argument = argv[index];
        if (argument == "--help" || argument == "-h") {
            printUsage();
            return 0;
        }
        if (argument == "--decompress") {
            decompress = true;
            continue;
        }
        if (argument == "--info") {
            info = true;
            continue;
        }
        if (argument == "--no-verify") {
            settings.verify = false;
            continue;
        }
        if (argument == "--verify") {
            settings.verify = true;
            continue;
        }
        if (argument == "--no-adaptive-epsilon") {
            settings.adaptiveEpsilon = false;
            continue;
        }
        if (index + 1 >= argc) {
            std::cerr << "missing value for " << argument << "\n";
            return 1;
        }
        const char* value = argv[++index];
        if (argument == "--input" || argument == "-i") {
            input = value;
        } else if (argument == "--output" || argument == "-o") {
            output = value;
        } else if (argument == "--epsilon") {
            if (!parseFloat(value, settings.epsilon) || settings.epsilon <= 0.0f) {
                std::cerr << "invalid --epsilon: " << value << "\n";
                return 1;
            }
        } else if (argument == "--chunk-size") {
            if (!parseSize(value, settings.chunkBytes)) {
                std::cerr << "invalid --chunk-size: " << value << "\n";
                return 1;
            }
        } else {
            std::cerr << "unknown argument: " << argument << "\n";
            return 1;
        }
    }

    if (input.empty()) {
        std::cerr << "hbn_anim_compress: --input is required\n";
        return 1;
    }

    if (info) {
        hbn::anim_compress::AbhInfo details;
        std::string error;
        if (!hbn::anim_compress::readInfo(input, details, error)) {
            std::cerr << "hbn_anim_compress: " << error << "\n";
            return 1;
        }
        std::cout << "source bytes " << details.sourceBytes << ", payload bytes "
                  << details.payloadBytes << ", keys " << details.originalKeys << " -> "
                  << details.reducedKeys << ", chunks " << details.chunkCount << ", epsilon "
                  << details.epsilon << "\n";
        return 0;
    }

    if (output.empty()) {
        std::cerr << "hbn_anim_compress: --output is required\n";
        return 1;
    }

    hbn::anim_compress::CompressReport report;
    std::string error;
    if (decompress) {
        if (!hbn::anim_compress::decompressFile(input, output, report, error)) {
            std::cerr << "hbn_anim_compress: " << error << "\n";
            return 1;
        }
        std::cout << "decompressed " << report.payloadBytes << " bytes -> " << output << "\n";
        return 0;
    }

    if (!hbn::anim_compress::compressFile(input, output, settings, report, error)) {
        std::cerr << "hbn_anim_compress: " << error << "\n";
        return 1;
    }
    std::cout << "compressed " << report.sourceBytes << " -> " << report.payloadBytes
              << " bytes, keys " << report.originalKeys << " -> " << report.reducedKeys
              << ", chunks " << report.chunkCount << ", max error " << report.maxError
              << ", epsilon " << report.epsilon << " (requested " << report.requestedEpsilon
              << ", attempts " << report.attempts << ") -> " << output << "\n";
    return 0;
}
