#include "commands.hpp"
#include "input_plan.hpp"

#include <hbn/editor/editor_project.hpp>
#include <hbn/input/input.hpp>
#include <hbn/input/input_actions.hpp>

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>
#include <utility>

namespace hbn::editor {

bool ProjectConfig::load(std::string_view, std::string* error) {
    if (error != nullptr) {
        *error = "project loading is not used by the input command test";
    }
    return false;
}

std::string ProjectConfig::resolve(std::string_view path) const { return std::string(path); }

} // namespace hbn::editor

namespace hobi::cli {

bool findProjectFile(const Options&, std::filesystem::path&, Response& error) {
    error = failure("input", "project_not_found", "no project in input command test",
                    static_cast<int>(ExitCode::NotFound));
    return false;
}

} // namespace hobi::cli

namespace {

using hobi::cli::JsonValue;
using hobi::cli::Options;
using hobi::cli::Response;

bool hasCommand(const Response& response, std::string_view command) {
    const JsonValue* value = response.json.Find("command");
    return value != nullptr && value->IsString() && value->string_value == command;
}

const JsonValue* resultOf(const Response& response) { return response.json.Find("result"); }

bool check(const bool condition, const char* message) {
    if (!condition) {
        std::fprintf(stderr, "cli input commands: %s\n", message);
    }
    return condition;
}

bool checkError(const Response& response, std::string_view code, int exitCode) {
    const JsonValue* error = response.json.Find("error");
    if (error == nullptr || !error->IsObject() || response.exitCode != exitCode) {
        return false;
    }
    const JsonValue* errorCode = error->Find("code");
    return errorCode != nullptr && errorCode->IsString() && errorCode->string_value == code;
}

} // namespace

int main() {
#if !defined(HBN_CLI_HAS_INSYS)
    std::puts("cli input commands: skipped (insys unavailable)");
    return 0;
#endif
    {
        Options options;
        options.positionals = {"input", "actions"};
        const Response response = hobi::cli::runInput(options);
        const JsonValue* result = resultOf(response);
        if (!check(response.ok && hasCommand(response, "input.actions"), "actions failed") ||
            result == nullptr) {
            return 1;
        }
        const JsonValue* source = result->Find("source");
        const JsonValue* maps = result->Find("maps");
        const JsonValue* schemes = result->Find("schemes");
        if (!check(source != nullptr && source->string_value == "builtin", "builtin source") ||
            !check(maps != nullptr && maps->IsArray() && maps->array_value.size() == 2,
                   "builtin maps") ||
            !check(schemes != nullptr && schemes->IsArray() && schemes->array_value.size() == 2,
                   "builtin schemes")) {
            return 1;
        }
        const std::string json = hobi::cli::serialize(response.json);
        if (!check(json.find("\"Jump\"") != std::string::npos, "missing Jump action") ||
            !check(json.find("\"controlType\":\"Vector2\"") != std::string::npos,
                   "missing Move control type")) {
            return 1;
        }
    }

    {
        Options options;
        options.positionals = {"input", "bindings"};
        options.values["action"] = "Jump";
        const Response response = hobi::cli::runInput(options);
        const JsonValue* result = resultOf(response);
        const JsonValue* bindings = result != nullptr ? result->Find("bindings") : nullptr;
        if (!check(response.ok && hasCommand(response, "input.bindings"), "bindings failed") ||
            !check(bindings != nullptr && bindings->IsArray() && bindings->array_value.size() == 2,
                   "builtin Jump bindings")) {
            return 1;
        }
        const std::string json = hobi::cli::serialize(response.json);
        if (!check(json.find("\"overridden\":false") != std::string::npos,
                   "bindings overridden field")) {
            return 1;
        }
    }

    {
        Options options;
        options.positionals = {"input", "actions"};
        options.values["asset"] = HBN_INPUT_TEST_FIXTURE;
        const Response response = hobi::cli::runInput(options);
        const JsonValue* result = resultOf(response);
        const JsonValue* name = result != nullptr ? result->Find("name") : nullptr;
        if (!check(response.ok && hasCommand(response, "input.actions"),
                   "explicit actions failed") ||
            !check(name != nullptr && name->string_value == "hbn-input-test",
                   "explicit asset name")) {
            return 1;
        }
        const std::string json = hobi::cli::serialize(response.json);
        if (!check(json.find("\"source\":\"explicit\"") != std::string::npos, "explicit source")) {
            return 1;
        }
    }

    {
        Options options;
        options.positionals = {"input", "bindings"};
        options.values["asset"] = HBN_INPUT_TEST_FIXTURE;
        options.values["action"] = "Jump";
        const Response response = hobi::cli::runInput(options);
        const JsonValue* result = resultOf(response);
        const JsonValue* bindings = result != nullptr ? result->Find("bindings") : nullptr;
        if (!check(bindings != nullptr && bindings->IsArray() && bindings->array_value.size() == 2,
                   "explicit Jump bindings")) {
            return 1;
        }
    }

    {
        const std::filesystem::path output =
            std::filesystem::temp_directory_path() / "hbn_cli_input_bake.insysb";
        std::error_code code;
        std::filesystem::remove(output, code);

        Options options;
        options.positionals = {"input", "bake"};
        options.values["asset"] = HBN_INPUT_TEST_FIXTURE;
        options.values["output"] = output.string();
        options.flags.insert("verify");
        const Response first = hobi::cli::runInput(options);
        if (!first.ok) {
            std::fprintf(stderr, "cli input commands: bake error: %s\n",
                         hobi::cli::serialize(first.json).c_str());
        }
        const JsonValue* firstResult = resultOf(first);
        const JsonValue* verified =
            firstResult != nullptr ? firstResult->Find("verified") : nullptr;
        if (!check(first.ok && hasCommand(first, "input.bake"), "bake failed") ||
            !check(std::filesystem::is_regular_file(output, code), "bake output missing") ||
            !check(verified != nullptr && verified->bool_value, "bake verify")) {
            return 1;
        }
        const std::string firstBytes = hobi::cli::readTextFile(output);

        const Response second = hobi::cli::runInput(options);
        const std::string secondBytes = hobi::cli::readTextFile(output);
        if (!check(second.ok && firstBytes == secondBytes, "bake is not deterministic")) {
            return 1;
        }

        const std::filesystem::path dryRunOutput =
            std::filesystem::temp_directory_path() / "hbn_cli_input_bake_dry_run.insysb";
        std::filesystem::remove(dryRunOutput, code);
        Options dryRunOptions = options;
        dryRunOptions.values["output"] = dryRunOutput.string();
        dryRunOptions.flags.insert("dry-run");
        const Response dryRun = hobi::cli::runInput(dryRunOptions);
        const bool dryRunExists = std::filesystem::is_regular_file(dryRunOutput, code);
        std::filesystem::remove(output, code);
        std::filesystem::remove(dryRunOutput, code);
        if (!check(dryRun.ok && !dryRunExists, "bake dry-run wrote an output")) {
            return 1;
        }
    }

    {
        const std::filesystem::path overrides =
            std::filesystem::temp_directory_path() / "hbn_cli_input_rebind.bindings.json";
        std::error_code code;
        std::filesystem::remove(overrides, code);

        hbn::InputActionAsset asset;
        std::string error;
        if (!check(hbn::InputActionAsset::loadFromFile(HBN_INPUT_TEST_FIXTURE, asset, &error),
                   "fixture load for rebind")) {
            return 1;
        }
        std::string jumpIndex;
        std::string jumpId;
        for (const hbn::InputBindingInfo& binding : asset.bindings("Jump")) {
            if (binding.defaultPath == "<Keyboard>/space") {
                jumpIndex = std::to_string(binding.index);
                jumpId = binding.id;
                break;
            }
        }
        if (!check(!jumpIndex.empty() && !jumpId.empty(), "fixture Jump binding")) {
            return 1;
        }

        Options options;
        options.positionals = {"input", "rebind"};
        options.values["asset"] = HBN_INPUT_TEST_FIXTURE;
        options.values["overrides"] = overrides.string();
        options.values["action"] = "Jump";
        options.values["binding-index"] = jumpIndex;
        options.values["path"] = "<Keyboard>/j";
        options.flags.insert("dry-run");
        const Response dryRun = hobi::cli::runInput(options);
        const bool dryRunExists = std::filesystem::is_regular_file(overrides, code);
        if (!check(dryRun.ok && !dryRunExists, "rebind dry-run wrote overrides")) {
            return 1;
        }

        options.flags.erase("dry-run");
        const Response rebind = hobi::cli::runInput(options);
        if (!check(rebind.ok && hasCommand(rebind, "input.rebind"), "rebind failed") ||
            !check(std::filesystem::is_regular_file(overrides, code), "rebind output missing")) {
            return 1;
        }
        const std::string overridesText = hobi::cli::readTextFile(overrides);
        if (!check(overridesText.find("<Keyboard>/j") != std::string::npos,
                   "rebind path missing")) {
            return 1;
        }

        Options readOptions;
        readOptions.positionals = {"input", "overrides"};
        readOptions.values["asset"] = HBN_INPUT_TEST_FIXTURE;
        readOptions.values["overrides"] = overrides.string();
        const Response read = hobi::cli::runInput(readOptions);
        const std::string readJson = hobi::cli::serialize(read.json);
        if (!check(read.ok && readJson.find("\"overridden\":true") != std::string::npos,
                   "overrides read failed")) {
            return 1;
        }

        Options invalidOptions = options;
        invalidOptions.values["path"] = "Broken";
        const Response invalid = hobi::cli::runInput(invalidOptions);
        if (!check(checkError(invalid, "invalid_binding",
                              static_cast<int>(hobi::cli::ExitCode::Invalid)),
                   "invalid rebind path")) {
            return 1;
        }

        Options singleReset;
        singleReset.positionals = {"input", "reset"};
        singleReset.values["asset"] = HBN_INPUT_TEST_FIXTURE;
        singleReset.values["overrides"] = overrides.string();
        singleReset.values["action"] = "Jump";
        singleReset.values["binding"] = jumpId;
        const Response resetSingle = hobi::cli::runInput(singleReset);
        if (!check(resetSingle.ok && hasCommand(resetSingle, "input.reset"),
                   "reset single failed")) {
            return 1;
        }

        Options resetOptions;
        resetOptions.positionals = {"input", "reset"};
        resetOptions.values["asset"] = HBN_INPUT_TEST_FIXTURE;
        resetOptions.values["overrides"] = overrides.string();
        resetOptions.flags.insert("all");
        const Response reset = hobi::cli::runInput(resetOptions);
        const bool remains = std::filesystem::is_regular_file(overrides, code);
        std::filesystem::remove(overrides, code);
        if (!check(reset.ok && !remains, "reset all failed")) {
            return 1;
        }
    }

    {
        Options options;
        options.positionals = {"input", "validate"};
        const Response response = hobi::cli::runInput(options);
        const JsonValue* result = resultOf(response);
        const JsonValue* errors = result != nullptr ? result->Find("errors") : nullptr;
        const JsonValue* warnings = result != nullptr ? result->Find("warnings") : nullptr;
        if (!check(response.ok && hasCommand(response, "input.validate"), "validate builtin") ||
            !check(errors != nullptr && errors->IsArray() && errors->array_value.empty(),
                   "validate builtin errors") ||
            !check(warnings != nullptr && warnings->IsArray(), "validate builtin warnings")) {
            return 1;
        }
    }

    {
        const std::filesystem::path invalidAsset =
            std::filesystem::temp_directory_path() / "hbn_cli_input_invalid_022.json";
        {
            std::ofstream stream(invalidAsset, std::ios::binary);
            stream << "{";
        }
        Options options;
        options.positionals = {"input", "validate"};
        options.values["asset"] = invalidAsset.string();
        const Response response = hobi::cli::runInput(options);
        std::error_code code;
        std::filesystem::remove(invalidAsset, code);
        if (!check(checkError(response, "invalid_asset",
                              static_cast<int>(hobi::cli::ExitCode::Invalid)),
                   "invalid asset error")) {
            return 1;
        }
    }

    {
        const std::filesystem::path overridesAsset =
            std::filesystem::temp_directory_path() / "hbn_cli_input_valid.bindings.json";
        {
            std::ofstream stream(overridesAsset, std::ios::binary);
            stream << R"({"bindings":[]})";
        }
        Options options;
        options.positionals = {"input", "validate"};
        options.values["asset"] = overridesAsset.string();
        const Response response = hobi::cli::runInput(options);
        std::error_code code;
        std::filesystem::remove(overridesAsset, code);
        const JsonValue* result = resultOf(response);
        const JsonValue* source = result != nullptr ? result->Find("source") : nullptr;
        const JsonValue* baseAsset = result != nullptr ? result->Find("baseAsset") : nullptr;
        if (!check(response.ok && hasCommand(response, "input.validate"),
                   "validate overrides asset") ||
            !check(source != nullptr && source->string_value == "overrides",
                   "overrides asset source") ||
            !check(baseAsset != nullptr, "overrides base asset")) {
            return 1;
        }
    }

    {
        Options options;
        options.positionals = {"input", "doctor"};
        const Response response = hobi::cli::runInput(options);
        const JsonValue* result = resultOf(response);
        const JsonValue* insys = result != nullptr ? result->Find("insys") : nullptr;
        const JsonValue* asset = result != nullptr ? result->Find("asset") : nullptr;
        const JsonValue* exists = asset != nullptr ? asset->Find("exists") : nullptr;
        if (!check(response.ok && hasCommand(response, "input.doctor"), "doctor failed") ||
            !check(insys != nullptr && insys->bool_value, "doctor insys") ||
            !check(exists != nullptr && exists->bool_value, "doctor asset exists")) {
            return 1;
        }
        const JsonValue* focus = result != nullptr ? result->Find("focus") : nullptr;
        const JsonValue* focused = focus != nullptr ? focus->Find("focused") : nullptr;
        if (!check(focus != nullptr && focused != nullptr, "doctor focus")) {
            return 1;
        }
    }

    {
        Options options;
        options.positionals = {"input", "actions"};
        options.values["asset"] = "definitely-missing-input.insys.json";
        const Response response = hobi::cli::runInput(options);
        if (!check(checkError(response, "asset_not_found",
                              static_cast<int>(hobi::cli::ExitCode::NotFound)),
                   "missing asset error")) {
            return 1;
        }
    }

    {
        Options options;
        options.positionals = {"input", "bindings"};
        options.values["action"] = "Missing";
        const Response response = hobi::cli::runInput(options);
        if (!check(checkError(response, "action_not_found",
                              static_cast<int>(hobi::cli::ExitCode::Invalid)),
                   "missing action error")) {
            return 1;
        }
    }

    {
        const std::filesystem::path planPath =
            std::filesystem::temp_directory_path() / "hbn_cli_input_plan.jsonl";
        {
            std::ofstream stream(planPath, std::ios::binary);
            stream << "# comment\n"
                   << "{\"frame\":0,\"action\":\"Move\",\"axis\":[0,1]}\n"
                   << "\n"
                   << "{\"frame\":2,\"action\":\"Jump\",\"button\":true}\n"
                   << "{\"frame\":3,\"action\":\"Fire\",\"value\":1}\n";
        }
        hobi::cli::InputPlan plan;
        std::string parseError;
        const bool parsed = hobi::cli::parseInputPlanFile(planPath, plan, &parseError);
        std::error_code code;
        std::filesystem::remove(planPath, code);
        if (!check(parsed && plan.lineCount == 3 && plan.lines.size() == 3, "input plan parse") ||
            !check(plan.lines[0].hasAxis && plan.lines[0].axisY == 1.0f, "input plan axis") ||
            !check(plan.lines[1].hasButton && plan.lines[1].button, "input plan button") ||
            !check(plan.lines[2].hasValue && plan.lines[2].value == 1.0f, "input plan value")) {
            if (!parseError.empty()) {
                std::fprintf(stderr, "cli input commands: plan error: %s\n", parseError.c_str());
            }
            return 1;
        }
    }

    std::puts("cli input commands: ok");
    return 0;
}
