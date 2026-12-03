#include "commands.hpp"

#include <iostream>
#include <set>
#include <string>
#include <string_view>

namespace {

constexpr std::string_view kUsage =
    "usage: hobi_cli <group> <command> [args] [--json] [--project path] [--dry-run]\n"
    "\n"
    "groups:\n"
    "  schema\n"
    "  project new|info|validate|doctor\n"
    "  scene new|info|describe|validate|save\n"
    "  entity create|destroy|duplicate|reparent|rename|transform|enable|get|list\n"
    "  component schema|list|get|set|add|remove\n"
    "  batch <file.jsonl> [--dry-run] [--continue-on-error] [--save-on-error]\n"
    "  script build [--config Release] [--output dir]\n"
    "  run [--scene path] [--frames N] [--screenshot path] [--report-json path]"
    " [--window|--headless]\n";

bool isBooleanFlag(const std::string_view key) {
    static const std::set<std::string, std::less<>> flags{
        "json",  "dry-run", "continue-on-error", "save-on-error",
        "force", "help",    "headless",          "window"};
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
            continue;
        }

        if (isBooleanFlag(key)) {
            options.flags.insert(std::move(key));
            continue;
        }
        if (index + 1 < argc) {
            options.values[key] = argv[++index] != nullptr ? argv[index] : "";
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
           command.ends_with(".validate");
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

    if (options.json()) {
        std::cout << hobi::cli::serialize(response.json) << '\n';
    } else if (!response.ok) {
        printErrorText(response);
    } else if (!response.text.empty() && !dataCommand(commandName)) {
        std::cout << response.text << '\n';
    } else {
        std::cout << hobi::cli::serialize(response.json, true) << '\n';
    }
    return response.exitCode;
}
