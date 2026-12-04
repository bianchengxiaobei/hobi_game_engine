#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN

#include <doctest/doctest.h>

#include <hbn/input/input.hpp>

#include <array>
#include <cstdint>
#include <filesystem>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace {

const hbn::InputActionInfo* findAction(const std::vector<hbn::InputActionInfo>& actions,
                                       std::string_view name) {
    for (const hbn::InputActionInfo& action : actions) {
        if (action.name == name) {
            return &action;
        }
    }
    return nullptr;
}

const hbn::InputBindingInfo* findBinding(const std::vector<hbn::InputBindingInfo>& bindings,
                                         std::string_view defaultPath) {
    for (const hbn::InputBindingInfo& binding : bindings) {
        if (binding.defaultPath == defaultPath) {
            return &binding;
        }
    }
    return nullptr;
}

bool hasIssue(const hbn::InputValidationReport& report, std::string_view code,
              hbn::InputValidationIssue::Severity severity) {
    for (const hbn::InputValidationIssue& issue : report.issues) {
        if (issue.code == code && issue.severity == severity) {
            return true;
        }
    }
    return false;
}

hbn::InputActionAsset loadFixture(std::string* error) {
    hbn::InputActionAsset asset;
    REQUIRE(hbn::InputActionAsset::loadFromFile(HBN_INPUT_TEST_FIXTURE, asset, error));
    return asset;
}

void removeFile(const std::filesystem::path& path) {
    std::error_code error;
    std::filesystem::remove(path, error);
}

std::vector<std::uint8_t> bytesOf(std::string_view text) {
    return std::vector<std::uint8_t>(text.begin(), text.end());
}

} // namespace

TEST_CASE("input action asset loads actions bindings and schemes") {
    std::string error;
    hbn::InputActionAsset asset = loadFixture(&error);
    CHECK(error.empty());
    CHECK(asset.name() == "hbn-input-test");

    const std::vector<hbn::InputActionInfo> actions = asset.actions();
    REQUIRE(actions.size() == 8);
    const hbn::InputActionInfo* move = findAction(actions, "Move");
    REQUIRE(move != nullptr);
    CHECK(move->map == "Player");
    CHECK(move->type == hbn::InputActionType::Value);
    CHECK(move->controlType == "Vector2");
    const hbn::InputActionInfo* jump = findAction(actions, "Jump");
    REQUIRE(jump != nullptr);
    CHECK(jump->type == hbn::InputActionType::Button);
    CHECK(jump->controlType.empty());

    const std::vector<hbn::InputBindingInfo> allBindings = asset.bindings();
    CHECK(allBindings.size() == 20);
    const std::vector<hbn::InputBindingInfo> jumpBindings = asset.bindings("Jump");
    REQUIRE(jumpBindings.size() == 2);
    const hbn::InputBindingInfo* keyboardJump = findBinding(jumpBindings, "<Keyboard>/space");
    REQUIRE(keyboardJump != nullptr);
    CHECK(keyboardJump->map == "Player");
    CHECK(keyboardJump->action == "Jump");
    CHECK(keyboardJump->id.size() == 32);
    CHECK(keyboardJump->index >= 0);
    CHECK(keyboardJump->path == "<Keyboard>/space");
    CHECK(keyboardJump->groups == "Keyboard&Mouse");
    CHECK_FALSE(keyboardJump->composite);
    CHECK_FALSE(keyboardJump->partOfComposite);

    const std::vector<hbn::InputBindingInfo> moveBindings = asset.bindings("Move");
    REQUIRE(moveBindings.size() == 6);
    CHECK(moveBindings.front().composite);
    CHECK(moveBindings.front().path == "2DVector(mode=0)");
    CHECK(moveBindings[1].partOfComposite);
    CHECK(moveBindings[1].defaultPath == "<Keyboard>/w");
    CHECK(asset.bindings("Player/Jump").size() == 2);

    const std::vector<hbn::InputControlSchemeInfo> schemes = asset.schemes();
    REQUIRE(schemes.size() == 2);
    CHECK(schemes[0].name == "Keyboard&Mouse");
    CHECK(schemes[0].devices.size() == 2);
    CHECK(schemes[1].bindingGroup == "Gamepad");

    const hbn::InputValidationReport report = asset.validate();
    CHECK(report.ok());
    CHECK(report.schema == 1);
}

TEST_CASE("input default action asset loads with stable ids") {
    std::string error;
    hbn::InputActionAsset asset;
    REQUIRE_MESSAGE(hbn::InputActionAsset::loadFromDefault(asset, &error), error);
    CHECK(asset.name() == "hbn-default");
    CHECK(asset.actions().size() == 11);
    CHECK(asset.bindings().size() == 30);
    CHECK(asset.schemes().size() == 2);
    CHECK(asset.validate().ok());

    const std::vector<hbn::InputBindingInfo> jumpBindings = asset.bindings("Player/Jump");
    REQUIRE(jumpBindings.size() == 2);
    const hbn::InputBindingInfo* keyboardJump = findBinding(jumpBindings, "<Keyboard>/space");
    REQUIRE(keyboardJump != nullptr);
    CHECK(keyboardJump->groups == "Keyboard&Mouse");

    hbn::InputActionAsset reloaded;
    REQUIRE_MESSAGE(hbn::InputActionAsset::loadFromDefault(reloaded, &error), error);
    const std::vector<hbn::InputBindingInfo> reloadedJump = reloaded.bindings("Player/Jump");
    const hbn::InputBindingInfo* reloadedKeyboardJump =
        findBinding(reloadedJump, "<Keyboard>/space");
    REQUIRE(reloadedKeyboardJump != nullptr);
    CHECK(reloadedKeyboardJump->id == keyboardJump->id);
    CHECK(reloaded.bindings("UI/Submit").size() == 2);
}

TEST_CASE("input action asset roundtrips json binary and files") {
    std::string error;
    hbn::InputActionAsset asset = loadFixture(&error);
    REQUIRE(error.empty());

    std::string json;
    REQUIRE(asset.toJson(json, &error));
    CHECK(json.find("\"Jump\"") != std::string::npos);
    hbn::InputActionAsset fromJson;
    REQUIRE(hbn::InputActionAsset::loadFromJson(json, fromJson, &error));
    CHECK(fromJson.actions().size() == asset.actions().size());
    CHECK(fromJson.bindings().size() == asset.bindings().size());

    std::vector<std::uint8_t> binary;
    REQUIRE(asset.toBinary(binary, &error));
    CHECK(binary.size() > 32);
    hbn::InputActionAsset fromBinary;
    REQUIRE(hbn::InputActionAsset::loadFromBinary(binary, fromBinary, &error));
    CHECK(fromBinary.actions().size() == asset.actions().size());
    CHECK(fromBinary.schemes().size() == asset.schemes().size());

    const std::filesystem::path jsonPath =
        std::filesystem::temp_directory_path() / "hbn_input_asset_roundtrip.json";
    const std::filesystem::path binaryPath =
        std::filesystem::temp_directory_path() / "hbn_input_asset_roundtrip.insysb";
    removeFile(jsonPath);
    removeFile(binaryPath);

    REQUIRE(asset.saveJson(jsonPath.string(), &error));
    hbn::InputActionAsset fromJsonFile;
    REQUIRE(hbn::InputActionAsset::loadFromFile(jsonPath.string(), fromJsonFile, &error));
    CHECK(fromJsonFile.actions().size() == asset.actions().size());

    REQUIRE(asset.saveBinary(binaryPath.string(), &error));
    hbn::InputActionAsset fromBinaryFile;
    REQUIRE(hbn::InputActionAsset::loadFromFile(binaryPath.string(), fromBinaryFile, &error));
    CHECK(fromBinaryFile.actions().size() == asset.actions().size());
    CHECK(fromBinaryFile.bindings().size() == asset.bindings().size());

    removeFile(jsonPath);
    removeFile(binaryPath);
}

TEST_CASE("input action asset rejects invalid json and assets") {
    hbn::InputActionAsset asset;
    std::string error;
    CHECK_FALSE(hbn::InputActionAsset::loadFromJson("{", asset, &error));
    CHECK_FALSE(error.empty());

    error.clear();
    const std::vector<std::uint8_t> badBinary{0x01, 0x02, 0x03};
    CHECK_FALSE(hbn::InputActionAsset::loadFromBinary(badBinary, asset, &error));
    CHECK_FALSE(error.empty());

    error.clear();
    const char* duplicateAction = R"({
      "version": 1,
      "maps": [{
        "name": "Player",
        "actions": [{"name": "Jump"}, {"name": "Jump"}],
        "bindings": []
      }]
    })";
    CHECK_FALSE(hbn::InputActionAsset::loadFromJson(duplicateAction, asset, &error));
    CHECK_FALSE(error.empty());

    error.clear();
    const char* missingProcessor = R"({
      "version": 1,
      "maps": [{
        "name": "Player",
        "actions": [{"name": "Jump"}],
        "bindings": [{
          "action": "Jump",
          "path": "<Keyboard>/space",
          "processors": "NoSuchProcessor"
        }]
      }]
    })";
    CHECK_FALSE(hbn::InputActionAsset::loadFromJson(missingProcessor, asset, &error));
    CHECK_FALSE(error.empty());

    error.clear();
    const char* invalidPath = R"({
      "version": 1,
      "maps": [{
        "name": "Player",
        "actions": [{"name": "Jump"}],
        "bindings": [{"action": "Jump", "path": "Broken"}]
      }]
    })";
    REQUIRE(hbn::InputActionAsset::loadFromJson(invalidPath, asset, &error));
    const hbn::InputValidationReport report = asset.validate();
    CHECK_FALSE(report.ok());
    CHECK(hasIssue(report, "binding.path.invalid", hbn::InputValidationIssue::Severity::Error));
}

TEST_CASE("input action asset applies and saves binding overrides") {
    std::string error;
    hbn::InputActionAsset asset = loadFixture(&error);
    REQUIRE(error.empty());

    const std::vector<hbn::InputBindingInfo> initialJumpBindings = asset.bindings("Jump");
    const hbn::InputBindingInfo* keyboardJump =
        findBinding(initialJumpBindings, "<Keyboard>/space");
    REQUIRE(keyboardJump != nullptr);
    const std::string bindingId = keyboardJump->id;

    REQUIRE(asset.setBindingOverride("Jump", bindingId, "<Keyboard>/j", &error));
    const std::vector<hbn::InputBindingInfo> changed = asset.bindings("Jump");
    const hbn::InputBindingInfo* changedJump = findBinding(changed, "<Keyboard>/space");
    REQUIRE(changedJump != nullptr);
    CHECK(changedJump->path == "<Keyboard>/j");
    CHECK(changedJump->defaultPath == "<Keyboard>/space");

    std::string overrides;
    REQUIRE(asset.saveOverrides(overrides, &error));
    CHECK(overrides.find(bindingId) != std::string::npos);
    CHECK(overrides.find("<Keyboard>/j") != std::string::npos);

    hbn::InputActionAsset reloaded = loadFixture(&error);
    std::vector<std::string> warnings;
    REQUIRE(reloaded.loadOverrides(overrides, &warnings, &error));
    CHECK(warnings.empty());
    const std::vector<hbn::InputBindingInfo> reloadedBindings = reloaded.bindings("Jump");
    const hbn::InputBindingInfo* reloadedJump = findBinding(reloadedBindings, "<Keyboard>/space");
    REQUIRE(reloadedJump != nullptr);
    CHECK(reloadedJump->path == "<Keyboard>/j");

    std::vector<std::string> unknownWarnings;
    REQUIRE(reloaded.loadOverrides(
        R"({"bindings":[{"action":"Player/Missing","path":"<Keyboard>/x"}]})", &unknownWarnings,
        &error));
    CHECK(unknownWarnings.size() == 1);

    CHECK_FALSE(reloaded.loadOverrides(R"({"bindings":[{"action":"Player/Jump","typo":1}]})",
                                       nullptr, &error));
    CHECK_FALSE(error.empty());

    REQUIRE(reloaded.resetBindingOverride("Jump", bindingId, &error));
    const std::vector<hbn::InputBindingInfo> resetBindings = reloaded.bindings("Jump");
    const hbn::InputBindingInfo* resetJump = findBinding(resetBindings, "<Keyboard>/space");
    REQUIRE(resetJump != nullptr);
    CHECK(resetJump->path == "<Keyboard>/space");

    error.clear();
    CHECK_FALSE(asset.setBindingOverride("Jump", "not-a-guid", "<Keyboard>/j", &error));
    CHECK_FALSE(error.empty());
    CHECK_FALSE(asset.setBindingOverride("Jump", bindingId, "Broken", &error));
}

TEST_CASE("input service reports safe defaults before initialization") {
    hbn::InputService service;
    CHECK_FALSE(service.initialized());
    CHECK(service.actions().empty());
    CHECK(service.bindings().empty());
    CHECK(service.events().empty());
    CHECK(service.localPlayerCount() == 0);
    CHECK_FALSE(service.action("Jump").available);
    CHECK_FALSE(service.mouse().available);
    CHECK_FALSE(service.keyboard().available);
    CHECK_FALSE(service.gamepad().available);
    CHECK_FALSE(service.focused());

    std::string error;
    hbn::InputConfig config;
    CHECK_FALSE(service.initialize(config, nullptr, &error));
    CHECK_FALSE(error.empty());
}

TEST_CASE("input service initializes headless config and injects keys") {
    hbn::InputService service;
    hbn::InputConfig config;
    config.enableInHeadless = true;
    config.backends.rawInput = false;
    config.backends.xinput = false;
    config.backends.hid = false;

    std::string error;
    REQUIRE_MESSAGE(service.initialize(config, nullptr, &error), error);
    CHECK(service.initialized());
    CHECK(service.localPlayerCount() == 1);
    CHECK(service.snapshot().available);
    CHECK(service.focused());
    CHECK(service.keyboard().available);
    CHECK_FALSE(service.mouse().available);
    CHECK_FALSE(service.gamepad().available);
    CHECK_FALSE(service.gamepadButtonDown(hbn::InputGamepadButton::South));
    CHECK(service.gamepadAxis(hbn::InputGamepadAxis::LeftX) == doctest::Approx(0.0f));
    CHECK_FALSE(service.keyDown(hbn::InputKey::W));

    REQUIRE(service.injectKey('w', true));
    service.update(1.0 / 60.0);
    const hbn::InputSnapshot pressed = service.snapshot();
    CHECK(pressed.move.x == doctest::Approx(0.0f));
    CHECK(pressed.move.y == doctest::Approx(1.0f));
    CHECK(service.keyDown(hbn::InputKey::W));
    CHECK(service.keyPressed(hbn::InputKey::W));
    CHECK_FALSE(service.keyPressed(hbn::InputKey::A));
    CHECK_FALSE(service.keyDown(hbn::InputKey::Unknown));

    service.update(1.0 / 60.0);
    CHECK(service.keyDown(hbn::InputKey::W));
    CHECK_FALSE(service.keyPressed(hbn::InputKey::W));

    REQUIRE(service.injectKey('w', false));
    service.update(1.0 / 60.0);
    const hbn::InputSnapshot released = service.snapshot();
    CHECK(released.move.x == doctest::Approx(0.0f));
    CHECK(released.move.y == doctest::Approx(0.0f));
    CHECK_FALSE(service.keyDown(hbn::InputKey::W));
    CHECK(service.keyReleased(hbn::InputKey::W));

    service.shutdown();
    CHECK_FALSE(service.initialized());
}

TEST_CASE("input service queries actions bindings and legacy snapshots") {
    hbn::InputService service;
    hbn::InputConfig config;
    config.enableInHeadless = true;
    config.backends.rawInput = false;
    config.backends.xinput = false;
    config.backends.hid = false;

    std::string error;
    REQUIRE_MESSAGE(service.initialize(config, nullptr, &error), error);

    const std::vector<hbn::InputActionInfo> actions = service.actions();
    REQUIRE(actions.size() == 11);
    const hbn::InputActionInfo* moveAction = findAction(actions, "Move");
    const hbn::InputActionInfo* jumpAction = findAction(actions, "Jump");
    REQUIRE(moveAction != nullptr);
    REQUIRE(jumpAction != nullptr);
    const hbn::InputActionHandle submitHandle = service.findAction("Submit");
    REQUIRE(static_cast<bool>(submitHandle));
    CHECK_FALSE(service.action(submitHandle).available);
    CHECK(moveAction->map == "Player");
    CHECK(moveAction->type == hbn::InputActionType::Value);
    CHECK(moveAction->controlType == "Vector2");
    CHECK(jumpAction->type == hbn::InputActionType::Button);
    CHECK(jumpAction->controlType.empty());

    const std::vector<hbn::InputBindingInfo> allBindings = service.bindings();
    REQUIRE(allBindings.size() == 30);
    const std::vector<hbn::InputBindingInfo> moveBindings = service.bindings("Move");
    REQUIRE(moveBindings.size() == 6);
    CHECK(moveBindings.front().composite);
    CHECK(moveBindings[1].partOfComposite);
    CHECK(moveBindings[1].defaultPath == "<Keyboard>/w");
    CHECK(moveBindings[1].index >= 0);
    const std::vector<hbn::InputBindingInfo> jumpBindings = service.bindings("Player/Jump");
    REQUIRE(jumpBindings.size() == 2);
    CHECK(jumpBindings.front().path == "<Keyboard>/space");
    CHECK(jumpBindings.front().id.size() == 32);

    const hbn::InputActionHandle moveHandle = service.findAction("Move");
    REQUIRE(static_cast<bool>(moveHandle));
    CHECK(service.findAction("move") == moveHandle);
    CHECK_FALSE(service.findAction("Missing"));
    CHECK_FALSE(service.findAction("Move", 1));
    CHECK(service.action("Move").available);
    CHECK_FALSE(service.action(hbn::InputActionHandle{999}).available);
    CHECK(service.action("Fire").available);

    REQUIRE(service.injectKey('w', true));
    service.update(1.0 / 60.0);
    const hbn::InputActionState move = service.action(moveHandle);
    CHECK(move.available);
    CHECK(move.axis.y == doctest::Approx(1.0f));
    CHECK(service.axis2D("Move").y == doctest::Approx(1.0f));
    CHECK(service.snapshot().move.y == move.axis.y);

    service.setUiCapture(false, true, false);
    const hbn::InputActionState capturedMove = service.action(moveHandle);
    CHECK(capturedMove.available);
    CHECK(capturedMove.axis.y == doctest::Approx(0.0f));
    CHECK(service.snapshot().move.y == doctest::Approx(0.0f));
    service.setUiCapture(false, false, false);

    REQUIRE(service.injectKey('w', false));
    service.update(1.0 / 60.0);
    REQUIRE(service.injectKey(' ', true));
    service.update(1.0 / 60.0);
    const hbn::InputActionState jump = service.action("Jump");
    CHECK(jump.available);
    CHECK(jump.pressed);
    CHECK(jump.held);
    CHECK(jump.value == doctest::Approx(1.0f));
    CHECK(service.button("Jump"));
    CHECK(service.buttonPressed("Jump"));
    CHECK(service.snapshot().jumpPressed == jump.pressed);

    service.setUiCapture(false, true, false);
    const hbn::InputActionState capturedJump = service.action("Jump");
    CHECK(capturedJump.available);
    CHECK_FALSE(capturedJump.pressed);
    CHECK_FALSE(capturedJump.held);
    CHECK(capturedJump.value == doctest::Approx(0.0f));
    CHECK_FALSE(service.snapshot().jumpHeld);
    service.setUiCapture(false, false, false);

    REQUIRE(service.injectKey(' ', false));
    service.update(1.0 / 60.0);
    const hbn::InputActionState released = service.action("Jump");
    CHECK(released.available);
    CHECK_FALSE(released.pressed);
    CHECK_FALSE(released.held);
    CHECK(released.released);
    CHECK(released.value == doctest::Approx(0.0f));
    CHECK(service.buttonReleased("Jump"));
    CHECK(service.snapshot().jumpReleased == released.released);

    service.shutdown();
}

TEST_CASE("input service queues action events and suppresses gameplay under UI capture") {
    hbn::InputService service;
    hbn::InputConfig config;
    config.enableInHeadless = true;
    config.backends.rawInput = false;
    config.backends.xinput = false;
    config.backends.hid = false;

    std::string error;
    REQUIRE_MESSAGE(service.initialize(config, nullptr, &error), error);
    CHECK(service.events().empty());

    REQUIRE(service.injectKey('w', true));
    service.update(1.0 / 60.0);
    const std::span<const hbn::InputActionEvent> movePressed = service.events();
    REQUIRE(movePressed.size() == 2);
    CHECK(movePressed[0].type == hbn::InputActionEventType::Started);
    CHECK(movePressed[0].action == "Move");
    CHECK(movePressed[0].axis.y == doctest::Approx(1.0f));
    CHECK(movePressed[1].type == hbn::InputActionEventType::Performed);
    CHECK(movePressed[1].action == "Move");
    CHECK(movePressed[1].axis.y == doctest::Approx(1.0f));
    REQUIRE(service.injectKey('w', false));
    service.update(1.0 / 60.0);
    const std::span<const hbn::InputActionEvent> moveReleased = service.events();
    REQUIRE(moveReleased.size() == 1);
    CHECK(moveReleased[0].type == hbn::InputActionEventType::Canceled);
    CHECK(moveReleased[0].action == "Move");

    REQUIRE(service.injectKey(' ', true));
    service.update(1.0 / 60.0);
    const std::span<const hbn::InputActionEvent> pressed = service.events();
    REQUIRE(pressed.size() == 2);
    CHECK(pressed[0].type == hbn::InputActionEventType::Started);
    CHECK(pressed[0].action == "Jump");
    CHECK(pressed[0].player == 0);
    CHECK(pressed[0].frame == service.snapshot().frame);
    CHECK(pressed[0].value == doctest::Approx(1.0f));
    CHECK(pressed[1].type == hbn::InputActionEventType::Performed);
    CHECK(pressed[1].action == "Jump");
    CHECK(pressed[1].value == doctest::Approx(1.0f));

    REQUIRE(service.injectKey(' ', false));
    service.update(1.0 / 60.0);
    const std::span<const hbn::InputActionEvent> released = service.events();
    REQUIRE(released.size() == 1);
    CHECK(released[0].type == hbn::InputActionEventType::Canceled);
    CHECK(released[0].action == "Jump");
    CHECK(released[0].value == doctest::Approx(0.0f));

    service.setUiCapture(false, true, false);
    REQUIRE(service.injectKey(' ', true));
    service.update(1.0 / 60.0);
    CHECK(service.events().empty());
    REQUIRE(service.injectKey(' ', false));
    service.update(1.0 / 60.0);
    CHECK(service.events().empty());
    service.setUiCapture(false, false, false);

    service.update(1.0 / 60.0);
    CHECK(service.events().empty());

    service.shutdown();
}

TEST_CASE("input service switches action maps and enables them") {
    hbn::InputService service;
    hbn::InputConfig config;
    config.enableInHeadless = true;
    config.backends.rawInput = false;
    config.backends.xinput = false;
    config.backends.hid = false;

    std::string error;
    REQUIRE_MESSAGE(service.initialize(config, nullptr, &error), error);
    CHECK(service.currentActionMap() == "Player");

    const hbn::InputActionHandle submitHandle = service.findAction("Submit");
    REQUIRE(static_cast<bool>(submitHandle));
    CHECK_FALSE(service.action(submitHandle).available);

    REQUIRE(service.switchActionMap("UI"));
    CHECK(service.currentActionMap() == "UI");
    CHECK(service.action(submitHandle).available);
    CHECK_FALSE(service.action("Move").available);

    REQUIRE(service.switchActionMap("player"));
    CHECK(service.currentActionMap() == "Player");
    CHECK(service.action("Move").available);
    CHECK_FALSE(service.action(submitHandle).available);
    CHECK_FALSE(service.switchActionMap("Missing"));
    CHECK(service.currentActionMap() == "Player");

    REQUIRE(service.setActionMapEnabled("Player", false));
    CHECK(service.currentActionMap().empty());
    CHECK_FALSE(service.action("Move").available);
    REQUIRE(service.setActionMapEnabled("Player", true));
    CHECK(service.currentActionMap() == "Player");
    CHECK(service.action("Move").available);

    service.shutdown();
}

TEST_CASE("input service applies control scheme binding filters") {
    hbn::InputService service;
    hbn::InputConfig config;
    config.enableInHeadless = true;
    config.backends.rawInput = false;
    config.backends.xinput = false;
    config.backends.hid = false;

    std::string error;
    REQUIRE_MESSAGE(service.initialize(config, nullptr, &error), error);

    REQUIRE(service.setControlScheme("Keyboard&Mouse"));
    REQUIRE(service.injectKey('w', true));
    service.update(1.0 / 60.0);
    CHECK(service.axis2D("Move").y == doctest::Approx(1.0f));
    REQUIRE(service.injectKey('w', false));
    service.update(1.0 / 60.0);

    REQUIRE(service.setControlScheme("Gamepad"));
    REQUIRE(service.injectKey('w', true));
    service.update(1.0 / 60.0);
    CHECK(service.axis2D("Move").y == doctest::Approx(0.0f));
    REQUIRE(service.injectKey('w', false));
    service.update(1.0 / 60.0);

    REQUIRE(service.setControlScheme("Keyboard&Mouse"));
    REQUIRE(service.injectKey('w', true));
    service.update(1.0 / 60.0);
    CHECK(service.axis2D("Move").y == doctest::Approx(1.0f));
    REQUIRE(service.injectKey('w', false));
    service.update(1.0 / 60.0);

    CHECK_FALSE(service.setControlScheme("Missing"));

    service.shutdown();
}

TEST_CASE("input service routes gamepads to independent local players") {
    hbn::InputService service;
    hbn::InputConfig config;
    config.enableInHeadless = true;
    config.backends.rawInput = false;
    config.backends.xinput = false;
    config.backends.hid = false;
    config.localPlayers = 2;

    std::string error;
    REQUIRE_MESSAGE(service.initialize(config, nullptr, &error), error);
    CHECK(service.localPlayerCount() == 2);
    CHECK(service.findAction("Move", 1));
    CHECK(service.action("Move", 1).available);
    CHECK(service.currentActionMap(1) == "Player");
    CHECK(service.gamepad(0).available);
    CHECK(service.gamepad(1).available);

    const std::size_t south = static_cast<std::size_t>(hbn::InputGamepadButton::South);
    hbn::InputGamepadState first;
    first.available = true;
    first.down[south] = true;
    REQUIRE(service.injectGamepadState(first, 0));
    service.update(1.0 / 60.0);
    CHECK(service.button("Jump", 0));
    CHECK_FALSE(service.button("Jump", 1));

    hbn::InputGamepadState second;
    second.available = true;
    second.down[south] = true;
    REQUIRE(service.injectGamepadState(second, 1));
    service.update(1.0 / 60.0);
    CHECK(service.button("Jump", 0));
    CHECK(service.button("Jump", 1));

    first.down[south] = false;
    REQUIRE(service.injectGamepadState(first, 0));
    service.update(1.0 / 60.0);
    CHECK_FALSE(service.button("Jump", 0));
    CHECK(service.button("Jump", 1));

    second.down[south] = false;
    REQUIRE(service.injectGamepadState(second, 1));
    service.update(1.0 / 60.0);
    CHECK_FALSE(service.button("Jump", 0));
    CHECK_FALSE(service.button("Jump", 1));

    CHECK(service.switchActionMap("UI", 1));
    CHECK(service.currentActionMap(1) == "UI");
    CHECK(service.currentActionMap(0) == "Player");
    CHECK(service.switchActionMap("Player", 1));
    CHECK_FALSE(service.findAction("Missing", 2));
    CHECK_FALSE(service.setActionMapEnabled("Player", true, 2));

    service.shutdown();
}
TEST_CASE("input service applies persistent button injections") {
    hbn::InputService service;
    hbn::InputConfig config;
    config.enableInHeadless = true;
    config.backends.rawInput = false;
    config.backends.xinput = false;
    config.backends.hid = false;

    std::string error;
    REQUIRE_MESSAGE(service.initialize(config, nullptr, &error), error);

    hbn::InputInjection jump;
    jump.action = "Jump";
    jump.hasValue = true;
    jump.value = 1.0f;
    service.queueInjection(jump);
    service.update(1.0 / 60.0);
    const hbn::InputActionState jumpDown = service.action("Jump");
    CHECK(jumpDown.available);
    CHECK(jumpDown.pressed);
    CHECK(jumpDown.held);
    CHECK_FALSE(jumpDown.released);
    CHECK(jumpDown.value == doctest::Approx(1.0f));
    CHECK(service.snapshot().jumpPressed);
    CHECK(service.snapshot().jumpHeld);

    service.update(1.0 / 60.0);
    CHECK_FALSE(service.action("Jump").pressed);
    CHECK(service.action("Jump").held);
    CHECK(service.snapshot().jumpHeld);

    service.queueInjection(jump);
    service.update(1.0 / 60.0);
    CHECK_FALSE(service.action("Jump").pressed);
    CHECK(service.action("Jump").held);

    jump.value = 0.0f;
    service.queueInjection(jump);
    service.update(1.0 / 60.0);
    const hbn::InputActionState jumpUp = service.action("Jump");
    CHECK_FALSE(jumpUp.held);
    CHECK(jumpUp.released);
    CHECK(jumpUp.value == doctest::Approx(0.0f));
    CHECK(service.snapshot().jumpReleased);

    service.update(1.0 / 60.0);
    CHECK_FALSE(service.action("Jump").released);

    hbn::InputInjection fire;
    fire.action = "Fire";
    fire.hasButton = true;
    fire.button = true;
    service.queueInjection(fire);
    service.update(1.0 / 60.0);
    const hbn::InputActionState fireDown = service.action("Fire");
    CHECK(fireDown.pressed);
    CHECK(fireDown.held);
    CHECK(fireDown.value == doctest::Approx(1.0f));

    fire.button = false;
    service.queueInjection(fire);
    service.update(1.0 / 60.0);
    CHECK(service.action("Fire").released);
    CHECK_FALSE(service.action("Fire").held);

    service.shutdown();
}

TEST_CASE("input service injects axes in batches and ignores unknown players") {
    hbn::InputService service;
    hbn::InputConfig config;
    config.enableInHeadless = true;
    config.backends.rawInput = false;
    config.backends.xinput = false;
    config.backends.hid = false;

    std::string error;
    REQUIRE_MESSAGE(service.initialize(config, nullptr, &error), error);

    std::array<hbn::InputInjection, 2> batch;
    batch[0].action = "Move";
    batch[0].hasAxis = true;
    batch[0].axis = hbn::InputVector2{0.0f, 1.0f};
    batch[1].action = "Jump";
    batch[1].hasButton = true;
    batch[1].button = true;
    service.queueInjection(std::span<const hbn::InputInjection>(batch));
    service.update(1.0 / 60.0);
    CHECK(service.axis2D("Move").y == doctest::Approx(1.0f));
    CHECK(service.action("Jump").held);

    service.update(1.0 / 60.0);
    CHECK(service.axis2D("Move").y == doctest::Approx(1.0f));
    CHECK_FALSE(service.action("Jump").pressed);
    CHECK(service.action("Jump").held);

    batch[0].axis = hbn::InputVector2{};
    batch[1].button = false;
    service.queueInjection(std::span<const hbn::InputInjection>(batch));
    service.update(1.0 / 60.0);
    CHECK(service.axis2D("Move").y == doctest::Approx(0.0f));
    CHECK(service.action("Jump").released);

    hbn::InputInjection unknown;
    unknown.action = "NoSuchAction";
    unknown.hasButton = true;
    unknown.button = true;
    service.queueInjection(unknown);
    service.update(1.0 / 60.0);

    hbn::InputInjection otherPlayer;
    otherPlayer.player = 1;
    otherPlayer.action = "Jump";
    otherPlayer.hasButton = true;
    otherPlayer.button = true;
    service.queueInjection(otherPlayer);
    service.update(1.0 / 60.0);
    CHECK_FALSE(service.action("Jump").held);

    service.shutdown();
}

TEST_CASE("input service loads configured action asset path") {
    hbn::InputService service;
    hbn::InputConfig config;
    config.enableInHeadless = true;
    config.backends.rawInput = false;
    config.backends.xinput = false;
    config.backends.hid = false;
    config.actionAssetPath = HBN_INPUT_TEST_FIXTURE;

    std::string error;
    REQUIRE_MESSAGE(service.initialize(config, nullptr, &error), error);
    CHECK(service.actions().size() == 8);
    CHECK(service.bindings().size() == 20);
    CHECK(service.findAction("Sprint"));

    REQUIRE(service.injectKey(' ', true));
    service.update(1.0 / 60.0);
    CHECK(service.action("Jump").pressed);
    CHECK(service.button("Jump"));

    service.shutdown();
}

TEST_CASE("input service prefers bytes over path and falls back to builtin asset") {
    std::string error;
    hbn::InputActionAsset source;
    REQUIRE_MESSAGE(hbn::InputActionAsset::loadFromFile(HBN_INPUT_TEST_FIXTURE, source, &error),
                    error);
    std::vector<std::uint8_t> bytes;
    REQUIRE_MESSAGE(source.toBinary(bytes, &error), error);

    hbn::InputService bytesService;
    hbn::InputConfig bytesConfig;
    bytesConfig.enableInHeadless = true;
    bytesConfig.backends.rawInput = false;
    bytesConfig.backends.xinput = false;
    bytesConfig.backends.hid = false;
    bytesConfig.actionAssetBytes = bytes;
    bytesConfig.actionAssetPath = "does-not-exist.insysb";
    REQUIRE_MESSAGE(bytesService.initialize(bytesConfig, nullptr, &error), error);
    CHECK(bytesService.actions().size() == 8);
    bytesService.shutdown();

    std::string json;
    REQUIRE_MESSAGE(source.toJson(json, &error), error);
    hbn::InputService jsonBytesService;
    hbn::InputConfig jsonBytesConfig;
    jsonBytesConfig.enableInHeadless = true;
    jsonBytesConfig.backends.rawInput = false;
    jsonBytesConfig.backends.xinput = false;
    jsonBytesConfig.backends.hid = false;
    jsonBytesConfig.actionAssetBytes = bytesOf(json);
    REQUIRE_MESSAGE(jsonBytesService.initialize(jsonBytesConfig, nullptr, &error), error);
    CHECK(jsonBytesService.actions().size() == 8);
    jsonBytesService.shutdown();

    const std::filesystem::path missingPath =
        std::filesystem::temp_directory_path() / "hbn_input_missing_asset_014.insys.json";
    removeFile(missingPath);

    hbn::InputService fallbackService;
    hbn::InputConfig fallbackConfig;
    fallbackConfig.enableInHeadless = true;
    fallbackConfig.backends.rawInput = false;
    fallbackConfig.backends.xinput = false;
    fallbackConfig.backends.hid = false;
    fallbackConfig.actionAssetPath = missingPath.string();
    REQUIRE_MESSAGE(fallbackService.initialize(fallbackConfig, nullptr, &error), error);
    CHECK(fallbackService.actions().size() == 11);
    CHECK(fallbackService.findAction("Move"));
    fallbackService.shutdown();
}

TEST_CASE("input service rejects missing required and corrupt action assets") {
    const std::filesystem::path missingPath =
        std::filesystem::temp_directory_path() / "hbn_input_missing_required_014.insys.json";
    removeFile(missingPath);

    hbn::InputService requiredService;
    hbn::InputConfig requiredConfig;
    requiredConfig.enableInHeadless = true;
    requiredConfig.backends.rawInput = false;
    requiredConfig.backends.xinput = false;
    requiredConfig.backends.hid = false;
    requiredConfig.actionAssetPath = missingPath.string();
    requiredConfig.requireActionAsset = true;
    std::string error;
    CHECK_FALSE(requiredService.initialize(requiredConfig, nullptr, &error));
    CHECK(error.find(missingPath.string()) != std::string::npos);

    hbn::InputService noSourceService;
    hbn::InputConfig noSourceConfig;
    noSourceConfig.enableInHeadless = true;
    noSourceConfig.backends.rawInput = false;
    noSourceConfig.backends.xinput = false;
    noSourceConfig.backends.hid = false;
    noSourceConfig.requireActionAsset = true;
    error.clear();
    CHECK_FALSE(noSourceService.initialize(noSourceConfig, nullptr, &error));
    CHECK_FALSE(error.empty());

    hbn::InputService corruptService;
    hbn::InputConfig corruptConfig;
    corruptConfig.enableInHeadless = true;
    corruptConfig.backends.rawInput = false;
    corruptConfig.backends.xinput = false;
    corruptConfig.backends.hid = false;
    corruptConfig.actionAssetBytes = bytesOf("{");
    error.clear();
    CHECK_FALSE(corruptService.initialize(corruptConfig, nullptr, &error));
    CHECK_FALSE(error.empty());

    const std::string invalidPath = R"({
      "version": 1,
      "maps": [{
        "name": "Player",
        "actions": [{"name": "Jump"}],
        "bindings": [{"action": "Jump", "path": "Broken"}]
      }]
    })";
    hbn::InputService invalidService;
    hbn::InputConfig invalidConfig;
    invalidConfig.enableInHeadless = true;
    invalidConfig.backends.rawInput = false;
    invalidConfig.backends.xinput = false;
    invalidConfig.backends.hid = false;
    invalidConfig.actionAssetBytes = bytesOf(invalidPath);
    error.clear();
    CHECK_FALSE(invalidService.initialize(invalidConfig, nullptr, &error));
    CHECK(error.find("validation failed") != std::string::npos);
}

TEST_CASE("input action asset reports validation warnings without failing") {
    const char* json = R"({
      "version": 1,
      "maps": [{
        "name": "Player",
        "actions": [{"name": "Jump"}],
        "bindings": []
      }],
      "schemes": [{
        "name": "Gamepad",
        "devices": ["Gamepad"]
      }]
    })";
    hbn::InputActionAsset asset;
    std::string error;
    REQUIRE(hbn::InputActionAsset::loadFromJson(json, asset, &error));

    const hbn::InputValidationReport report = asset.validate();
    CHECK(report.ok());
    CHECK(hasIssue(report, "action.unbound", hbn::InputValidationIssue::Severity::Warning));
    CHECK(hasIssue(report, "scheme.binding_group.missing",
                   hbn::InputValidationIssue::Severity::Warning));
}

TEST_CASE("input service rebinds saves reloads and resets overrides") {
    const std::filesystem::path overrides =
        std::filesystem::temp_directory_path() / "hbn_input_rebind_overrides.bindings.json";
    removeFile(overrides);

    hbn::InputConfig config;
    config.enableInHeadless = true;
    config.bindingOverridesPath = overrides.string();

    hbn::InputService service;
    std::string error;
    REQUIRE(service.initialize(config, nullptr, &error));

    const std::vector<hbn::InputBindingInfo> jumpBindings = service.bindings("Jump");
    const hbn::InputBindingInfo* keyboardJump = findBinding(jumpBindings, "<Keyboard>/space");
    REQUIRE(keyboardJump != nullptr);

    hbn::InputRebindRequest request;
    request.action = "Jump";
    request.bindingId = keyboardJump->id;
    REQUIRE(service.startRebind(request, &error));
    CHECK(service.pollRebind().status == hbn::InputRebindStatus::Waiting);

    REQUIRE(service.injectKey('w', true));
    service.update(1.0 / 60.0);
    const hbn::InputRebindResult rebound = service.pollRebind();
    CHECK(rebound.status == hbn::InputRebindStatus::Completed);
    CHECK(rebound.action == "Jump");
    CHECK(rebound.path == "<Keyboard>/w");
    CHECK(!rebound.conflicts.empty());

    REQUIRE(service.startRebind(request, &error));
    service.cancelRebind();
    CHECK(service.pollRebind().status == hbn::InputRebindStatus::Canceled);

    REQUIRE(service.saveBindingOverrides(&error));
    CHECK(std::filesystem::is_regular_file(overrides));

    service.shutdown();
    hbn::InputService reloaded;
    REQUIRE(reloaded.initialize(config, nullptr, &error));
    REQUIRE(reloaded.loadBindingOverrides(&error));
    const std::vector<hbn::InputBindingInfo> persistedBindings = reloaded.bindings("Jump");
    const hbn::InputBindingInfo* persisted = findBinding(persistedBindings, "<Keyboard>/space");
    REQUIRE(persisted != nullptr);
    CHECK(persisted->path == "<Keyboard>/w");

    REQUIRE(reloaded.resetAllBindings(&error));
    CHECK(findBinding(reloaded.bindings("Jump"), "<Keyboard>/space") != nullptr);
    reloaded.shutdown();
    removeFile(overrides);
}

TEST_CASE("input service records saves loads and replays low-level trace") {
    hbn::InputConfig config;
    config.enableInHeadless = true;
    config.backends.rawInput = false;
    config.backends.xinput = false;
    config.backends.hid = false;

    hbn::InputService service;
    std::string error;
    REQUIRE_MESSAGE(service.initialize(config, nullptr, &error), error);
    REQUIRE(service.startInputTrace(&error));
    CHECK(service.inputTraceInfo().recording);

    REQUIRE(service.injectKey(' ', true));
    service.update(1.0 / 60.0);
    const hbn::InputTraceInfo recorded = service.inputTraceInfo();
    CHECK(recorded.events > 0);
    CHECK(recorded.bytes > 0);
    service.stopInputTrace();
    CHECK_FALSE(service.inputTraceInfo().recording);

    const std::filesystem::path trace =
        std::filesystem::temp_directory_path() / "hbn_input_trace_test.hbntrace";
    REQUIRE_MESSAGE(service.saveInputTrace(trace.string(), &error), error);
    CHECK(std::filesystem::is_regular_file(trace));

    REQUIRE(service.injectKey(' ', false));
    service.update(1.0 / 60.0);
    CHECK_FALSE(service.button("Jump"));

    REQUIRE_MESSAGE(service.loadInputTrace(trace.string(), &error), error);
    CHECK(service.inputTraceInfo().events > 0);
    REQUIRE_MESSAGE(service.replayInputTrace(1.0, &error), error);
    service.update(1.0 / 60.0);
    CHECK(service.button("Jump"));

    service.shutdown();
    removeFile(trace);
}