#include "audit.hpp"
#include "commands.hpp"

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <iostream>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

constexpr std::string_view kUsage =
    "usage: hobi_cli <group> <command> [args] [--json] [--project path] [--dry-run]\n"
    "                [--audit-log path]\n"
    "\n"
    "groups:\n"
    "  schema\n"
    "  project new|info|validate|doctor\n"
    "  scene new|info|describe|validate|save\n"
    "  entity create|destroy|duplicate|reparent|rename|transform|enable|get|list\n"
    "  component schema|list|get|set|add|remove\n"
    "  batch <file.jsonl> [--dry-run] [--continue-on-error] [--save-on-error]\n"
    "  script build [--config Release] [--output dir]\n"
    "  animator set-float|set-bool|trigger|state --entity id [--name name] [--value value]\n"
    "           [--layer N] [--scene path]\n"
    "  input actions|bindings|validate|bake|overrides|rebind|reset|doctor|schema\n"
    "  asset import [--source dir] [--source-file path]... [--output dir] [--db path]\n"
    "               [--target target] [--jobs N] [--force] [--dry-run]\n"
    "  asset pack [--config pack.json] [--cooked dir] [--output dir]\n"
    "             [--package name] [--version version] [--target target]\n"
    "             [--compression none|lz4|zstd] [--block-size N] [--jobs N]\n"
    "             [--clean] [--verify-output]\n"
    "  asset sync [--config pack.json] [--force] [--clean] [--verify-output]\n"
    "  asset verify --root dir\n"
    "  package build [--output dir] [--game exe] [--packager exe] [--config Release]\n"
    "                [--pack-config path] [--script-class type] [--run]\n"
    "                [--languages dir] [--languages-json file] [--base-l10n file]\n"
    "                [--default-locale tag] [--language tag] [--language-settings path]\n"
    "                [--languages-root dir] [--world path]\n"
    "  package run [--dir dir] [--frames N] [--screenshot path] [--report-json path]\n"
    "              [--input-plan path] [--input-report path] [--input-trace path]\n"
    "              [--strict-plan] [--window|--headless] [--no-audio] [--default-locale tag]\n"
    "              [--language tag] [--language-settings path] [--languages-root dir]\n"
    "  package verify [--dir dir]\n"
    "  release [--version v] [--config Release] [--output dir] [--zip]\n"
    "          [--frames N] [--screenshot path] [--window|--headless]\n"
    "          [--languages dir] [--languages-json file] [--base-l10n file]\n"
    "          [--default-locale tag] [--language tag] [--language-settings path]\n"
    "          [--languages-root dir] [--remote-manifest url] [--base-url url]\n"
    "  run [--scene path] [--frames N] [--screenshot path] [--report-json path]"
    " [--window|--headless]\n"
    "      [--input-asset path] [--input-plan path] [--input-report path]\n"
    "      [--input-trace path] [--strict-plan]\n";

bool isBooleanFlag(const std::string_view key) {
    static const std::set<std::string, std::less<>> flags{"json",
                                                          "dry-run",
                                                          "continue-on-error",
                                                          "save-on-error",
                                                          "force",
                                                          "help",
                                                          "headless",
                                                          "window",
                                                          "no-audio",
                                                          "run",
                                                          "zip",
                                                          "shader-build-force",
                                                          "clean",
                                                          "verify-output",
                                                          "strict",
                                                          "verify",
                                                          "canonicalize-ids",
                                                          "strict-plan",
                                                          "all"};
    return flags.find(key) != flags.end();
}

hobi::cli::Options parseOptions(const int argc, char** argv) {
    hobi::cli::Options options;
    if (argc > 0 && argv[0] != nullptr) {
        options.executable = argv[0];
    }

    bool positionalOnly = false;
    for (int index = 1; index < argc; ++index) {
        std::string argument = argv[index] != nullptr ? argv[index] : "";
        if (positionalOnly) {
            options.positionals.push_back(std::move(argument));
            continue;
        }
        if (argument == "--") {
            positionalOnly = true;
            continue;
        }
        if (argument.size() < 2U || argument[0] != '-' || argument[1] != '-') {
            options.positionals.push_back(std::move(argument));
            continue;
        }

        std::string key = argument.substr(2);
        const std::size_t equals = key.find('=');
        if (equals != std::string::npos) {
            const std::string value = key.substr(equals + 1);
            key.resize(equals);
            options.values[key] = value;
            options.repeated.emplace_back(key, value);
            continue;
        }

        if (isBooleanFlag(key)) {
            options.flags.insert(std::move(key));
            continue;
        }
        if (index + 1 < argc) {
            const std::string value = argv[++index] != nullptr ? argv[index] : "";
            options.values[key] = value;
            options.repeated.emplace_back(key, value);
        } else {
            options.flags.insert(std::move(key));
        }
    }
    return options;
}

bool dataCommand(const std::string_view command) {
    return command == "schema" || command.ends_with(".get") || command.ends_with(".list") ||
           command.ends_with(".describe") || command.ends_with(".schema") ||
           command.ends_with(".info") || command.ends_with(".doctor") ||
           command.ends_with(".validate") || command.ends_with(".actions") ||
           command.ends_with(".bindings") || command.ends_with(".overrides");
}

void printErrorText(const hobi::cli::Response& response) {
    const parcel::assets::JsonValue* error = response.json.Find("error");
    if (error == nullptr || !error->IsObject()) {
        std::cerr << "error\n";
        return;
    }
    const parcel::assets::JsonValue* code = error->Find("code");
    const parcel::assets::JsonValue* message = error->Find("message");
    std::cerr << "error";
    if (code != nullptr && code->IsString()) {
        std::cerr << " [" << code->string_value << "]";
    }
    if (message != nullptr && message->IsString()) {
        std::cerr << ": " << message->string_value;
    }
    std::cerr << '\n';
}

void printResponse(const hobi::cli::Options& options, const hobi::cli::Response& response,
                   const std::string_view commandName) {
    if (options.json()) {
        std::cout << hobi::cli::serialize(response.json) << '\n';
    } else if (!response.ok) {
        printErrorText(response);
    } else if (!response.text.empty() && !dataCommand(commandName)) {
        std::cout << response.text << '\n';
    } else {
        std::cout << hobi::cli::serialize(response.json, true) << '\n';
    }
}

} // namespace

int main(const int argc, char** argv) {
    hobi::cli::Options options = parseOptions(argc, argv);
    if (options.flag("help")) {
        std::cout << kUsage;
        return 0;
    }

    if (options.positionals.empty()) {
        std::cerr << kUsage;
        return static_cast<int>(hobi::cli::ExitCode::Usage);
    }

    std::vector<std::string> rawArguments;
    rawArguments.reserve(static_cast<std::size_t>(argc));
    for (int index = 0; index < argc; ++index) {
        rawArguments.emplace_back(argv[index] != nullptr ? argv[index] : "");
    }

    std::optional<hobi::cli::AuditLog> audit;
    if (options.has("audit-log")) {
        audit.emplace();
        std::string auditError;
        if (!audit->open(options.value("audit-log"), &auditError)) {
            hobi::cli::Response failure =
                hobi::cli::failure("audit", "audit_unavailable", std::move(auditError),
                                   static_cast<int>(hobi::cli::ExitCode::Environment));
            printResponse(options, failure, "audit");
            return failure.exitCode;
        }
    }
    const auto commandStart = std::chrono::steady_clock::now();

    const std::string& group = options.positionals.front();
    hobi::cli::Response response;
    if (group == "schema") {
        response = hobi::cli::runSchema(options);
    } else if (group == "project") {
        response = hobi::cli::runProject(options);
    } else if (group == "scene") {
        response = hobi::cli::runScene(options);
    } else if (group == "entity") {
        response = hobi::cli::runEntity(options);
    } else if (group == "component") {
        response = hobi::cli::runComponent(options);
    } else if (group == "batch") {
        response = hobi::cli::runBatch(options);
    } else if (group == "script") {
        response = hobi::cli::runScript(options);
    } else if (group == "animator") {
        response = hobi::cli::runAnimator(options);
    } else if (group == "asset") {
        response = hobi::cli::runAsset(options);
    } else if (group == "input") {
        response = hobi::cli::runInput(options);
    } else if (group == "package") {
        response = hobi::cli::runPackage(options);
    } else if (group == "release") {
        response = hobi::cli::runRelease(options);
    } else if (group == "run") {
        response = hobi::cli::runRuntime(options);
    } else {
        response = hobi::cli::failure(group, "unknown_command", "unknown command group: " + group,
                                      static_cast<int>(hobi::cli::ExitCode::Usage));
    }

    if (response.json.IsNull()) {
        response = hobi::cli::failure(group, "invalid_response", "command produced no response",
                                      static_cast<int>(hobi::cli::ExitCode::Runtime));
    }

    std::string commandName = group;
    if (const parcel::assets::JsonValue* value = response.json.Find("command");
        value != nullptr && value->IsString()) {
        commandName = value->string_value;
    }

    if (audit.has_value()) {
        const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - commandStart);
        std::error_code cwdError;
        const std::filesystem::path cwd = std::filesystem::current_path(cwdError);
        std::string auditError;
        if (!audit->write(commandName, rawArguments, options, response,
                          static_cast<std::int64_t>(elapsed.count()),
                          cwdError ? std::string{} : cwd.string(), &auditError)) {
            std::cerr << "audit log write failed: " << auditError << '\n';
            hobi::cli::markFailure(response, "audit_write_failed", std::move(auditError),
                                   static_cast<int>(hobi::cli::ExitCode::Environment));
            response.exitCode = static_cast<int>(hobi::cli::ExitCode::Environment);
        }
    }

    printResponse(options, response, commandName);
    return response.exitCode;
}
