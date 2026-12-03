#include "lang_pack.hpp"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <string_view>

namespace {

void printUsage() {
    std::fprintf(
        stdout,
        "usage: hbn_lang_pack --base-package=<dir> --resources=<json> --locale=<tag> "
        "--output=<languages-dir> [options]\n"
        "options:\n"
        "  --source-root=<dir>        root for relative source paths (default: resources dir)\n"
        "  --package=<name>           language package name (default: hbn_lang_<tag>)\n"
        "  --name=<display-name>      locale display name (default: catalog or locale tag)\n"
        "  --catalog=<json>           locale catalog (default: resources-dir/catalog.json)\n"
        "  --l10n=<json>              translation table (default: resources-dir/<locale>.json)\n"
        "  --version=<version>        package version (default: 1.0.0)\n"
        "  --engine=<range>           locale.json engine constraint\n"
        "  --fallback=<tag>           fallback locale (default: zh-Hans for non-default)\n"
        "  --default-locale=<tag>     languages.json default locale (default: zh-Hans)\n"
        "  --font=<address>           font address for locale.json (repeatable)\n"
        "  --base-url=<url>           languages.json pack URL; {locale} is replaced\n"
        "  --languages-json=<file>    languages.json path (default: output parent)\n"
        "  --target=<target>          Parcel target (default: windows)\n"
        "  --jobs=<count>             import/pack jobs (default: 1)\n"
        "  --force                    replace an existing languages/<tag> directory\n");
}

bool parseUInt(std::string_view text, std::uint32_t& value) {
    if (text.empty()) {
        return false;
    }
    std::uint64_t result = 0;
    for (const char character : text) {
        if (character < '0' || character > '9') {
            return false;
        }
        result = result * 10U + static_cast<std::uint64_t>(character - '0');
        if (result > UINT32_MAX) {
            return false;
        }
    }
    value = static_cast<std::uint32_t>(result);
    return true;
}

} // namespace

int main(int argc, char** argv) {
    hbn::lang_pack::BuildOptions options;
    for (int index = 1; index < argc; ++index) {
        const std::string_view argument(argv[index]);
        if (argument == "--help" || argument == "-h") {
            printUsage();
            return 0;
        }
        if (argument == "--force") {
            options.force = true;
        } else if (argument.starts_with("--base-package=")) {
            options.basePackage = std::string(argument.substr(15));
        } else if (argument.starts_with("--base=")) {
            options.basePackage = std::string(argument.substr(7));
        } else if (argument.starts_with("--resources=")) {
            options.resourcesFile = std::string(argument.substr(12));
        } else if (argument.starts_with("--source-root=")) {
            options.sourceRoot = std::string(argument.substr(14));
        } else if (argument.starts_with("--output=")) {
            options.outputRoot = std::string(argument.substr(9));
        } else if (argument.starts_with("--locale=")) {
            options.locale = std::string(argument.substr(9));
        } else if (argument.starts_with("--package=")) {
            options.packageName = std::string(argument.substr(10));
        } else if (argument.starts_with("--name=")) {
            options.name = std::string(argument.substr(7));
        } else if (argument.starts_with("--catalog=")) {
            options.catalogFile = std::string(argument.substr(10));
        } else if (argument.starts_with("--l10n=")) {
            options.l10nFile = std::string(argument.substr(7));
        } else if (argument.starts_with("--version=")) {
            options.version = std::string(argument.substr(10));
        } else if (argument.starts_with("--engine=")) {
            options.engine = std::string(argument.substr(9));
        } else if (argument.starts_with("--fallback=")) {
            options.fallback = std::string(argument.substr(11));
        } else if (argument.starts_with("--default-locale=")) {
            options.defaultLocale = std::string(argument.substr(17));
        } else if (argument.starts_with("--font=")) {
            options.fonts.emplace_back(argument.substr(7));
        } else if (argument.starts_with("--base-url=")) {
            options.baseUrl = std::string(argument.substr(11));
        } else if (argument.starts_with("--languages-json=")) {
            options.languagesManifest = std::string(argument.substr(17));
        } else if (argument.starts_with("--target=")) {
            options.target = std::string(argument.substr(9));
        } else if (argument.starts_with("--jobs=")) {
            if (!parseUInt(argument.substr(7), options.jobs)) {
                std::fprintf(stderr, "invalid --jobs value\n");
                return 2;
            }
        } else {
            std::fprintf(stderr, "unknown argument: %s\n", argv[index]);
            return 2;
        }
    }

    hbn::lang_pack::BuildReport report;
    std::string error;
    if (!hbn::lang_pack::buildLanguagePack(options, report, &error)) {
        std::fprintf(stderr, "hbn_lang_pack: %s\n", error.c_str());
        return 1;
    }
    std::printf("built %s -> %s (%zu assets, %llu bytes)\n", report.packageName.c_str(),
                report.assetsRoot.string().c_str(), report.assets.size(),
                static_cast<unsigned long long>(report.packSize));
    return 0;
}