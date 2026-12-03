#include <hbn/input/input.hpp>

#include <hbn/core/log.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <exception>
#include <filesystem>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#if defined(HBN_HAS_INSYS) && HBN_HAS_INSYS
#include <insys/actions/action_asset.h>
#include <insys/actions/action_state.h>
#include <insys/actions/value_type.h>
#include <insys/asset/asset_loader.h>
#include <insys/backend/glfw_backend.h>
#include <insys/backend/runtime.h>
#include <insys/low/event.h>
#include <insys/low/state_format.h>
#include <insys/system.h>
#include <insys/types.h>
#include <insys/update_type.h>
#if defined(_WIN32)
#include <insys/backend/xinput_backend.h>
#endif
#endif

namespace hbn {

#if defined(HBN_HAS_INSYS) && HBN_HAS_INSYS

namespace {

constexpr std::uint16_t keyToVirtualKey(insys::Key key) {
    using insys::Key;
    if (key >= Key::A && key <= Key::Z) {
        return static_cast<std::uint16_t>(0x41 + static_cast<int>(key) - static_cast<int>(Key::A));
    }
    if (key >= Key::Digit0 && key <= Key::Digit9) {
        return static_cast<std::uint16_t>(0x30 + static_cast<int>(key) -
                                          static_cast<int>(Key::Digit0));
    }
    if (key >= Key::F1 && key <= Key::F12) {
        return static_cast<std::uint16_t>(0x70 + static_cast<int>(key) - static_cast<int>(Key::F1));
    }
    if (key >= Key::Numpad0 && key <= Key::Numpad9) {
        return static_cast<std::uint16_t>(0x60 + static_cast<int>(key) -
                                          static_cast<int>(Key::Numpad0));
    }
    switch (key) {
    case Key::Space:
        return 0x20;
    case Key::Enter:
    case Key::NumpadEnter:
        return 0x0D;
    case Key::Escape:
        return 0x1B;
    case Key::Tab:
        return 0x09;
    case Key::Backspace:
        return 0x08;
    case Key::Delete:
        return 0x2E;
    case Key::Insert:
        return 0x2D;
    case Key::Home:
        return 0x24;
    case Key::End:
        return 0x23;
    case Key::PageUp:
        return 0x21;
    case Key::PageDown:
        return 0x22;
    case Key::ArrowUp:
        return 0x26;
    case Key::ArrowDown:
        return 0x28;
    case Key::ArrowLeft:
        return 0x25;
    case Key::ArrowRight:
        return 0x27;
    case Key::LeftShift:
    case Key::RightShift:
        return 0x10;
    case Key::LeftCtrl:
    case Key::RightCtrl:
        return 0x11;
    case Key::LeftAlt:
    case Key::RightAlt:
        return 0x12;
    case Key::LeftSuper:
    case Key::RightSuper:
        return 0x5B;
    case Key::Minus:
        return 0xBD;
    case Key::Equal:
        return 0xBB;
    case Key::LeftBracket:
        return 0xDB;
    case Key::RightBracket:
        return 0xDD;
    case Key::Backslash:
        return 0xDC;
    case Key::Semicolon:
        return 0xBA;
    case Key::Apostrophe:
        return 0xDE;
    case Key::Comma:
        return 0xBC;
    case Key::Period:
        return 0xBE;
    case Key::Slash:
        return 0xBF;
    case Key::Grave:
        return 0xC0;
    case Key::CapsLock:
        return 0x14;
    case Key::NumLock:
        return 0x90;
    case Key::ScrollLock:
        return 0x91;
    case Key::NumpadAdd:
        return 0x6B;
    case Key::NumpadSubtract:
        return 0x6D;
    case Key::NumpadMultiply:
        return 0x6A;
    case Key::NumpadDivide:
        return 0x6F;
    case Key::NumpadDecimal:
        return 0x6E;
    default:
        return 0;
    }
}

char asciiLower(char value) {
    return value >= 'A' && value <= 'Z' ? static_cast<char>(value - 'A' + 'a') : value;
}

bool equalsIgnoreCase(std::string_view left, std::string_view right) {
    if (left.size() != right.size()) {
        return false;
    }
    for (std::size_t index = 0; index < left.size(); ++index) {
        if (asciiLower(left[index]) != asciiLower(right[index])) {
            return false;
        }
    }
    return true;
}

struct ActionNameHash {
    using is_transparent = void;

    std::size_t operator()(std::string_view value) const noexcept {
        std::size_t hash = 2166136261u;
        for (const char character : value) {
            hash ^= static_cast<std::size_t>(static_cast<unsigned char>(asciiLower(character)));
            hash *= 16777619u;
        }
        return hash;
    }
};

struct ActionNameEqual {
    using is_transparent = void;

    bool operator()(std::string_view left, std::string_view right) const noexcept {
        return equalsIgnoreCase(left, right);
    }
};

InputActionType toInputActionType(insys::ActionType type) {
    switch (type) {
    case insys::ActionType::Value:
        return InputActionType::Value;
    case insys::ActionType::PassThrough:
        return InputActionType::PassThrough;
    case insys::ActionType::Button:
    default:
        return InputActionType::Button;
    }
}

bool isPointerPath(std::string_view path) {
    return path.starts_with("<Mouse>") || path.starts_with("<Pointer>") ||
           path.starts_with("<Touch>");
}

bool matchesActionFilter(std::string_view map, std::string_view action, std::string_view filter) {
    if (filter.empty() || equalsIgnoreCase(action, filter)) {
        return true;
    }
    const std::size_t slash = filter.find('/');
    return slash != std::string_view::npos && equalsIgnoreCase(map, filter.substr(0, slash)) &&
           equalsIgnoreCase(action, filter.substr(slash + 1));
}

insys::Key toInsysKey(InputKey key) noexcept {
    using Native = insys::Key;
    using Public = InputKey;
    if (key >= Public::A && key <= Public::Z) {
        return static_cast<Native>(static_cast<int>(key) - static_cast<int>(Public::A));
    }
    if (key >= Public::Digit0 && key <= Public::Digit9) {
        return static_cast<Native>(static_cast<int>(Native::Digit0) + static_cast<int>(key) -
                                   static_cast<int>(Public::Digit0));
    }
    if (key >= Public::F1 && key <= Public::F12) {
        return static_cast<Native>(static_cast<int>(Native::F1) + static_cast<int>(key) -
                                   static_cast<int>(Public::F1));
    }
    if (key >= Public::Numpad0 && key <= Public::Numpad9) {
        return static_cast<Native>(static_cast<int>(Native::Numpad0) + static_cast<int>(key) -
                                   static_cast<int>(Public::Numpad0));
    }
    switch (key) {
    case Public::Space:
        return Native::Space;
    case Public::Enter:
        return Native::Enter;
    case Public::Escape:
        return Native::Escape;
    case Public::Tab:
        return Native::Tab;
    case Public::CapsLock:
        return Native::CapsLock;
    case Public::LeftShift:
        return Native::LeftShift;
    case Public::RightShift:
        return Native::RightShift;
    case Public::LeftCtrl:
        return Native::LeftCtrl;
    case Public::RightCtrl:
        return Native::RightCtrl;
    case Public::LeftAlt:
        return Native::LeftAlt;
    case Public::RightAlt:
        return Native::RightAlt;
    case Public::LeftSuper:
        return Native::LeftSuper;
    case Public::RightSuper:
        return Native::RightSuper;
    case Public::Backspace:
        return Native::Backspace;
    case Public::Delete:
        return Native::Delete;
    case Public::Insert:
        return Native::Insert;
    case Public::Home:
        return Native::Home;
    case Public::End:
        return Native::End;
    case Public::PageUp:
        return Native::PageUp;
    case Public::PageDown:
        return Native::PageDown;
    case Public::ArrowUp:
        return Native::ArrowUp;
    case Public::ArrowDown:
        return Native::ArrowDown;
    case Public::ArrowLeft:
        return Native::ArrowLeft;
    case Public::ArrowRight:
        return Native::ArrowRight;
    case Public::Minus:
        return Native::Minus;
    case Public::Equal:
        return Native::Equal;
    case Public::LeftBracket:
        return Native::LeftBracket;
    case Public::RightBracket:
        return Native::RightBracket;
    case Public::Backslash:
        return Native::Backslash;
    case Public::Semicolon:
        return Native::Semicolon;
    case Public::Apostrophe:
        return Native::Apostrophe;
    case Public::Comma:
        return Native::Comma;
    case Public::Period:
        return Native::Period;
    case Public::Slash:
        return Native::Slash;
    case Public::Grave:
        return Native::Grave;
    case Public::NumpadAdd:
        return Native::NumpadAdd;
    case Public::NumpadSubtract:
        return Native::NumpadSubtract;
    case Public::NumpadMultiply:
        return Native::NumpadMultiply;
    case Public::NumpadDivide:
        return Native::NumpadDivide;
    case Public::NumpadDecimal:
        return Native::NumpadDecimal;
    case Public::NumpadEnter:
        return Native::NumpadEnter;
    case Public::ScrollLock:
        return Native::ScrollLock;
    case Public::NumLock:
        return Native::NumLock;
    case Public::PrintScreen:
    case Public::Pause:
    case Public::Unknown:
    case Public::Count:
    default:
        return Native::Count;
    }
}

const char* mouseButtonControlName(InputMouseButton button) noexcept {
    switch (button) {
    case InputMouseButton::Left:
        return "leftButton";
    case InputMouseButton::Right:
        return "rightButton";
    case InputMouseButton::Middle:
        return "middleButton";
    case InputMouseButton::X1:
        return "forwardButton";
    case InputMouseButton::X2:
        return "backButton";
    default:
        return nullptr;
    }
}

const char* gamepadButtonControlName(InputGamepadButton button) noexcept {
    switch (button) {
    case InputGamepadButton::South:
        return "buttonSouth";
    case InputGamepadButton::East:
        return "buttonEast";
    case InputGamepadButton::West:
        return "buttonWest";
    case InputGamepadButton::North:
        return "buttonNorth";
    case InputGamepadButton::LeftBumper:
        return "leftShoulder";
    case InputGamepadButton::RightBumper:
        return "rightShoulder";
    case InputGamepadButton::Back:
        return "select";
    case InputGamepadButton::Start:
        return "start";
    case InputGamepadButton::LeftStick:
        return "leftStickButton";
    case InputGamepadButton::RightStick:
        return "rightStickButton";
    default:
        return nullptr;
    }
}

constexpr std::size_t kMaxInputActionEvents = 64;

bool bytesLookLikeJson(std::span<const std::uint8_t> bytes) {
    std::size_t index = 0;
    if (bytes.size() >= 3 && bytes[0] == 0xEF && bytes[1] == 0xBB && bytes[2] == 0xBF) {
        index = 3;
    }
    while (index < bytes.size() && (bytes[index] == ' ' || bytes[index] == '\t' ||
                                    bytes[index] == '\r' || bytes[index] == '\n')) {
        ++index;
    }
    return index < bytes.size() && bytes[index] == '{';
}

bool loadActionAssetBytes(std::span<const std::uint8_t> bytes, InputActionAsset& asset,
                          std::string* error) {
    if (bytesLookLikeJson(bytes)) {
        const std::string_view text(reinterpret_cast<const char*>(bytes.data()), bytes.size());
        return InputActionAsset::loadFromJson(text, asset, error);
    }
    return InputActionAsset::loadFromBinary(bytes, asset, error);
}

bool loadBuiltInActionAsset(InputActionAsset& asset, std::string* error) {
    std::string loadError;
    if (!InputActionAsset::loadFromDefault(asset, &loadError)) {
        if (error != nullptr) {
            *error = "cannot load built-in input action asset: " + loadError;
        }
        return false;
    }
    return true;
}

std::string firstValidationError(const InputValidationReport& report) {
    for (const InputValidationIssue& issue : report.issues) {
        if (issue.severity == InputValidationIssue::Severity::Error) {
            return issue.path + ": " + issue.message;
        }
    }
    return "unknown validation error";
}

bool loadConfiguredActionAsset(const InputConfig& config, InputActionAsset& asset,
                               std::string& source, std::string* error) {
    std::string loadError;
    if (!config.actionAssetBytes.empty()) {
        source = "bytes";
        if (!loadActionAssetBytes(config.actionAssetBytes, asset, &loadError)) {
            if (error != nullptr) {
                *error = "cannot load input action asset from bytes: " + loadError;
            }
            return false;
        }
    } else if (!config.actionAssetPath.empty()) {
        source = config.actionAssetPath;
        if (!InputActionAsset::loadFromFile(config.actionAssetPath, asset, &loadError)) {
            std::error_code existsError;
            const bool exists = std::filesystem::exists(config.actionAssetPath, existsError);
            if (!exists && !existsError && !config.requireActionAsset) {
                HBN_LOG_WARN("input") << "input action asset '" << config.actionAssetPath
                                      << "' not found; using built-in asset";
                source = "builtin";
                if (!loadBuiltInActionAsset(asset, error)) {
                    return false;
                }
            } else if (config.requireActionAsset) {
                if (error != nullptr) {
                    *error = "required input action asset '" + config.actionAssetPath +
                             "': " + loadError;
                }
                return false;
            } else {
                if (error != nullptr) {
                    *error = "cannot load input action asset '" + config.actionAssetPath +
                             "': " + loadError;
                }
                return false;
            }
        }
    } else {
        if (config.requireActionAsset) {
            if (error != nullptr) {
                *error = "input action asset is required but neither path nor bytes were provided";
            }
            return false;
        }
        source = "builtin";
        if (!loadBuiltInActionAsset(asset, error)) {
            return false;
        }
    }

    const InputValidationReport report = asset.validate();
    if (!report.ok()) {
        if (error != nullptr) {
            *error = "input action asset '" + source +
                     "' validation failed: " + firstValidationError(report);
        }
        return false;
    }
    return true;
}

bool buildRuntimeActionAsset(const InputActionAsset& asset,
                             std::unique_ptr<insys::ActionAsset>& out, std::string* error) {
    std::vector<std::uint8_t> bytes;
    std::string bakeError;
    if (!asset.toBinary(bytes, &bakeError)) {
        if (error != nullptr) {
            *error = "cannot bake input action asset: " + bakeError;
        }
        return false;
    }
    try {
        const std::string_view binary(reinterpret_cast<const char*>(bytes.data()), bytes.size());
        out = std::make_unique<insys::ActionAsset>(
            insys::asset::AssetLoader::load_from_binary(binary));
        return true;
    } catch (const std::exception& exception) {
        if (error != nullptr) {
            *error = std::string("cannot create runtime input action asset: ") + exception.what();
        }
        return false;
    }
}

} // namespace

struct InputService::Impl {
    bool initialize(const InputConfig& config, void* nativeWindow, std::string* error) {
        const bool headless = nativeWindow == nullptr;
        if (headless && !config.enableInHeadless) {
            if (error != nullptr) {
                *error = "input requires a native window";
            }
            return false;
        }

        settings_.useRawInput = !headless && config.backends.rawInput;
        settings_.useXInput = !headless && config.backends.xinput;
        settings_.useHid = !headless && config.backends.hid;
        system_ = std::make_unique<insys::System>(runtime_, settings_);

        if (headless) {
            insys::DeviceDescription keyboardDescription;
            keyboardDescription.interfaceName = "Keyboard";
            keyboardDescription.deviceClass = "Keyboard";
            keyboardDescription.product = "Keyboard";
            keyboard_ = static_cast<insys::Keyboard*>(
                system_->manager().create_device("Keyboard", keyboardDescription));
            if (keyboard_ == nullptr) {
                shutdown();
                if (error != nullptr) {
                    *error = "headless input device setup failed";
                }
                return false;
            }
        } else {
            if (!backend_.initialize(static_cast<GLFWwindow*>(nativeWindow), runtime_,
                                     system_->manager())) {
                shutdown();
                if (error != nullptr) {
                    *error = "insys GLFW backend initialization failed";
                }
                return false;
            }
            keyboard_ =
                static_cast<insys::Keyboard*>(system_->manager().device_by_layout("Keyboard"));
#if defined(_WIN32)
            if (config.backends.xinput) {
                xinputBackend_ = std::make_unique<insys::backend::XInputBackend>();
                if (xinputBackend_->initialize(runtime_, system_->manager())) {
                    backend_.set_skip_xinput_gamepads(true);
                } else {
                    xinputBackend_.reset();
                }
            }
#endif
        }

        InputActionAsset configuredAsset;
        std::string assetSource;
        if (!loadConfiguredActionAsset(config, configuredAsset, assetSource, error)) {
            shutdown();
            return false;
        }
        if (!buildRuntimeActionAsset(configuredAsset, actions_, error)) {
            shutdown();
            return false;
        }
        actions_->enable(system_->manager());
        if (insys::ActionMap* uiMap = actions_->find_map("UI")) {
            uiMap->disable();
        }
        HBN_LOG_INFO("input") << "input action asset: " << assetSource;

        move_ = actions_->find_action("Move");
        jump_ = actions_->find_action("Jump");
        fire_ = actions_->find_action("Fire");
        if (keyboard_ == nullptr) {
            shutdown();
            if (error != nullptr) {
                *error = "input action setup failed";
            }
            return false;
        }

        rebuildActionLookup();
        connectActionEvents();
        keyBits_.fill(0);
        pendingText_.clear();
        injectedDirty_ = false;
        uiPointerCapture_ = false;
        uiKeyboardCapture_ = false;
        uiTextCapture_ = false;
        multiplayerWarned_ = false;
        eventCount_ = 0;
        eventOverflowWarned_ = false;
        frame_ = 0;
        initialized_ = true;
        captureRawState();
        logBackendStatus(config, headless);
        return true;
    }

    void shutdown() noexcept {
        initialized_ = false;
        if (actions_) {
            actions_->disable();
        }
#if defined(_WIN32)
        xinputBackend_.reset();
#endif
        backend_.shutdown();
        actions_.reset();
        system_.reset();
        actionByHandle_.clear();
        actionByName_.clear();
        actionPointerBound_.clear();
        actionUiMap_.clear();
        move_ = nullptr;
        jump_ = nullptr;
        fire_ = nullptr;
        keyboard_ = nullptr;
        rawMouse_ = {};
        rawGamepad_ = {};
        keyboardAvailable_ = false;
        keyBits_.fill(0);
        keyDown_.fill(0);
        keyPressed_.fill(0);
        keyReleased_.fill(0);
        pendingText_.clear();
        injectedDirty_ = false;
        initialized_ = false;
        uiPointerCapture_ = false;
        uiKeyboardCapture_ = false;
        uiTextCapture_ = false;
        multiplayerWarned_ = false;
        eventCount_ = 0;
        eventOverflowWarned_ = false;
        frame_ = 0;
    }

    void logBackendStatus(const InputConfig& config, bool headless) const {
        if (headless) {
            HBN_LOG_INFO("input") << "headless input initialized";
            return;
        }

        const bool rawAvailable = backend_.raw_input_enabled();
        const bool hidAvailable = backend_.hid_enabled();
        std::string unavailable;
        if (config.backends.rawInput && !rawAvailable) {
            unavailable += "raw input unavailable; ";
        }
        if (config.backends.hid && !hidAvailable) {
            unavailable += "HID backend unavailable; ";
        }
#if defined(_WIN32)
        const bool xinputAvailable = xinputBackend_ != nullptr;
        if (config.backends.xinput && !xinputAvailable) {
            unavailable += "XInput backend unavailable; ";
        }
#else
        const bool xinputAvailable = false;
        if (config.backends.xinput) {
            unavailable += "XInput is only available on Windows; ";
        }
#endif
        if (!unavailable.empty()) {
            unavailable.resize(unavailable.size() - 2);
            HBN_LOG_WARN("input") << unavailable;
        }
        HBN_LOG_INFO("input") << "backends raw=" << (rawAvailable ? "on" : "off")
                              << " xinput=" << (xinputAvailable ? "on" : "off")
                              << " hid=" << (hidAvailable ? "on" : "off");
    }

    void rebuildActionLookup() {
        actionByHandle_.clear();
        actionByName_.clear();
        actionPointerBound_.clear();
        actionUiMap_.clear();
        if (!actions_) {
            return;
        }

        int maxActionIndex = -1;
        std::size_t actionCount = 0;
        for (const insys::ActionMap& map : actions_->maps) {
            for (const insys::ActionDef& action : map.actions) {
                maxActionIndex = std::max(maxActionIndex, action.actionIndex);
                ++actionCount;
            }
        }
        if (maxActionIndex < 0) {
            return;
        }

        const std::size_t handleCount = static_cast<std::size_t>(maxActionIndex) + 1;
        actionByHandle_.assign(handleCount, nullptr);
        actionPointerBound_.assign(handleCount, 0);
        actionUiMap_.assign(handleCount, 0);
        actionByName_.reserve(actionCount * 2);

        for (insys::ActionMap& map : actions_->maps) {
            const bool uiMap = equalsIgnoreCase(map.name, "UI");
            for (insys::ActionDef& action : map.actions) {
                if (action.actionIndex < 0 ||
                    static_cast<std::size_t>(action.actionIndex) >= handleCount) {
                    continue;
                }
                const std::size_t index = static_cast<std::size_t>(action.actionIndex);
                InputActionHandle handle;
                handle.value = static_cast<std::uint32_t>(index) + 1;
                actionByHandle_[index] = &action;
                actionUiMap_[index] = uiMap ? 1 : 0;
                actionByName_.emplace(action.name, handle);
                if (action.id.valid()) {
                    actionByName_.emplace(action.id.to_string(), handle);
                }
                for (const insys::Binding& binding : map.bindings) {
                    if (!equalsIgnoreCase(binding.action, action.name)) {
                        continue;
                    }
                    if (isPointerPath(binding.effective_path())) {
                        actionPointerBound_[index] = 1;
                        break;
                    }
                }
            }
        }
    }

    bool shouldSuppressActionEvent(const insys::ActionDef& action) const {
        if (!uiKeyboardCapture_ && !uiTextCapture_ && !uiPointerCapture_) {
            return false;
        }
        if (action.actionIndex < 0) {
            return uiKeyboardCapture_ || uiTextCapture_;
        }
        const std::size_t index = static_cast<std::size_t>(action.actionIndex);
        if (index >= actionUiMap_.size()) {
            return uiKeyboardCapture_ || uiTextCapture_;
        }
        if (actionUiMap_[index] != 0) {
            return false;
        }
        return uiKeyboardCapture_ || uiTextCapture_ ||
               (uiPointerCapture_ && actionPointerBound_[index] != 0);
    }

    void enqueueActionEvent(InputActionEventType type, const insys::CallbackContext& context) {
        if (!initialized_ || context.action == nullptr ||
            shouldSuppressActionEvent(*context.action)) {
            return;
        }
        if (eventCount_ >= kMaxInputActionEvents) {
            if (!eventOverflowWarned_) {
                HBN_LOG_WARN("input") << "action event queue overflow; dropping events";
                eventOverflowWarned_ = true;
            }
            return;
        }

        InputActionEvent& event = eventStorage_[eventCount_++];
        event.type = type;
        event.action.assign(context.action->name);
        event.player = 0;
        event.value = 0.0f;
        event.axis = {};
        event.frame = frame_;

        if (context.state != nullptr) {
            switch (context.state->value_type(*context.action)) {
            case insys::ValueType::Vector2: {
                const insys::Vector2 value = context.read_value<insys::Vector2>();
                event.axis = InputVector2{value.x, value.y};
                break;
            }
            case insys::ValueType::Float:
                event.value = context.read_value<float>();
                break;
            case insys::ValueType::Int:
                event.value = static_cast<float>(context.read_value<std::int32_t>());
                break;
            case insys::ValueType::Double:
                event.value = static_cast<float>(context.read_value<double>());
                break;
            default:
                break;
            }
        }
    }

    void connectActionEvents() {
        if (!actions_) {
            return;
        }
        std::size_t maxActionNameLength = 0;
        for (insys::ActionMap& map : actions_->maps) {
            for (insys::ActionDef& action : map.actions) {
                maxActionNameLength = std::max(maxActionNameLength, action.name.size());
                action.started = [this](const insys::CallbackContext& context) {
                    enqueueActionEvent(InputActionEventType::Started, context);
                };
                action.performed = [this](const insys::CallbackContext& context) {
                    enqueueActionEvent(InputActionEventType::Performed, context);
                };
                action.canceled = [this](const insys::CallbackContext& context) {
                    enqueueActionEvent(InputActionEventType::Canceled, context);
                };
            }
        }
        for (InputActionEvent& event : eventStorage_) {
            event.action.reserve(maxActionNameLength);
        }
    }

    bool supportsPlayer(std::uint32_t player) const {
        if (player == 0) {
            return true;
        }
        if (!multiplayerWarned_) {
            HBN_LOG_WARN("input") << "only player 0 is enabled; player " << player
                                  << " is unavailable";
            multiplayerWarned_ = true;
        }
        return false;
    }

    InputActionHandle findAction(std::string_view actionName, std::uint32_t player) const {
        if (!initialized_ || actionName.empty() || !supportsPlayer(player)) {
            return {};
        }
        const auto found = actionByName_.find(actionName);
        return found != actionByName_.end() ? found->second : InputActionHandle{};
    }

    InputActionState queryAction(const insys::ActionDef* action) const {
        InputActionState result;
        if (!initialized_ || action == nullptr || action->state == nullptr) {
            return result;
        }
        if (action->mapIndex >= 0) {
            const std::size_t mapIndex = static_cast<std::size_t>(action->mapIndex);
            if (!actions_ || mapIndex >= actions_->maps.size() ||
                !actions_->maps[mapIndex].enabled()) {
                return result;
            }
        }

        const insys::ActionState& state = *action->state;
        const insys::ActionPhase phase = state.phase(*action);
        result.available = true;
        result.pressed =
            state.was_pressed_this_frame(*action) || state.was_performed_this_frame(*action);
        result.released = state.was_released_this_frame(*action);
        if (!result.released && state.manager != nullptr && action->actionIndex >= 0) {
            const insys::TriggerState* trigger = state.trigger_state(action->actionIndex);
            const std::uint32_t step = state.manager->update_step_count();
            result.released =
                step != 0 && trigger != nullptr && trigger->lastCanceledInUpdate == step;
        }
        result.held =
            phase == insys::ActionPhase::Started || phase == insys::ActionPhase::Performed;

        switch (state.value_type(*action)) {
        case insys::ValueType::Vector2: {
            const insys::Vector2 value = state.read_value<insys::Vector2>(*action);
            result.axis = InputVector2{value.x, value.y};
            break;
        }
        case insys::ValueType::Float:
            result.value = state.read_value<float>(*action);
            break;
        case insys::ValueType::Int:
            result.value = static_cast<float>(state.read_value<std::int32_t>(*action));
            break;
        case insys::ValueType::Double:
            result.value = static_cast<float>(state.read_value<double>(*action));
            break;
        default:
            break;
        }

        if (action->actionIndex >= 0) {
            const std::size_t index = static_cast<std::size_t>(action->actionIndex);
            if (index < actionPointerBound_.size()) {
                const bool gameplayAction = actionUiMap_[index] == 0;
                const bool pointerBlocked = uiPointerCapture_ && actionPointerBound_[index] != 0;
                const bool keyboardBlocked = uiKeyboardCapture_ || uiTextCapture_;
                if (gameplayAction && (pointerBlocked || keyboardBlocked)) {
                    result.pressed = false;
                    result.held = false;
                    result.released = false;
                    result.value = 0.0f;
                    result.axis = {};
                }
            }
        }
        return result;
    }

    InputActionState action(InputActionHandle handle) const {
        if (!initialized_ || handle.value == 0) {
            return {};
        }
        const std::size_t index = static_cast<std::size_t>(handle.value - 1);
        if (index >= actionByHandle_.size()) {
            return {};
        }
        return queryAction(actionByHandle_[index]);
    }

    std::vector<InputActionInfo> actions() const {
        std::vector<InputActionInfo> result;
        if (!initialized_ || !actions_) {
            return result;
        }
        for (const insys::ActionMap& map : actions_->maps) {
            for (const insys::ActionDef& action : map.actions) {
                InputActionInfo info;
                info.map = map.name;
                info.name = action.name;
                info.type = toInputActionType(action.type);
                info.controlType = action.expectedControlType;
                result.push_back(std::move(info));
            }
        }
        return result;
    }

    std::vector<InputBindingInfo> bindings(std::string_view actionName) const {
        std::vector<InputBindingInfo> result;
        if (!initialized_ || !actions_) {
            return result;
        }
        const insys::ActionState* state = actions_->state();
        for (const insys::ActionMap& map : actions_->maps) {
            for (std::size_t index = 0; index < map.bindings.size(); ++index) {
                const insys::Binding& binding = map.bindings[index];
                if (!matchesActionFilter(map.name, binding.action, actionName)) {
                    continue;
                }
                InputBindingInfo info;
                info.map = map.name;
                info.action = binding.action;
                info.id = binding.id.to_string();
                info.index = state != nullptr ? state->binding_global_index(map.mapIndex,
                                                                            static_cast<int>(index))
                                              : -1;
                info.path = std::string(binding.effective_path());
                info.defaultPath = binding.path;
                info.groups = binding.groups;
                info.processors = std::string(binding.effective_processors());
                info.interactions = std::string(binding.effective_interactions());
                info.composite = binding.isComposite;
                info.partOfComposite = binding.isPartOfComposite;
                result.push_back(std::move(info));
            }
        }
        return result;
    }

    void captureRawState() {
        InputMouseState mouseState;
        InputGamepadState gamepadState;

        if (system_ != nullptr) {
            if (auto* mouse =
                    static_cast<insys::Mouse*>(system_->manager().device_by_layout("Mouse"));
                mouse != nullptr) {
                const std::uint8_t* current = mouse->current_state();
                if (current != nullptr) {
                    mouseState.available = true;
                    if (mouse->position() != nullptr) {
                        const insys::Vector2 value = mouse->position()->read_vector2(current);
                        mouseState.position = InputVector2{value.x, value.y};
                    }
                    if (mouse->delta() != nullptr) {
                        const insys::Vector2 value = mouse->delta()->read_vector2(current);
                        mouseState.delta = InputVector2{value.x, value.y};
                    }
                    if (mouse->scroll() != nullptr) {
                        const insys::Vector2 value = mouse->scroll()->read_vector2(current);
                        mouseState.wheelX = value.x;
                        mouseState.wheelY = value.y;
                    }
                    for (std::size_t index = 0; index < kInputMouseButtonCount; ++index) {
                        const char* controlName =
                            mouseButtonControlName(static_cast<InputMouseButton>(index));
                        if (controlName == nullptr) {
                            continue;
                        }
                        const insys::Control* control = mouse->find_control(controlName);
                        if (control != nullptr) {
                            mouseState.down[index] = control->read_bool(current);
                        }
                    }
                }
            }

            if (auto* pad =
                    static_cast<insys::Gamepad*>(system_->manager().device_by_layout("Gamepad"));
                pad != nullptr) {
                const std::uint8_t* current = pad->current_state();
                if (current != nullptr) {
                    gamepadState.available = true;
                    for (std::size_t index = 0; index < kInputGamepadButtonCount; ++index) {
                        const char* controlName =
                            gamepadButtonControlName(static_cast<InputGamepadButton>(index));
                        if (controlName == nullptr) {
                            continue;
                        }
                        const insys::Control* control = pad->find_control(controlName);
                        if (control != nullptr) {
                            gamepadState.down[index] = control->read_bool(current);
                        }
                    }

                    if (const insys::Control* dpad = pad->dpad(); dpad != nullptr) {
                        const insys::Vector2 value = dpad->read_vector2(current);
                        constexpr float kDpadThreshold = 0.5f;
                        gamepadState.down[static_cast<std::size_t>(InputGamepadButton::DPadUp)] =
                            value.y > kDpadThreshold;
                        gamepadState.down[static_cast<std::size_t>(InputGamepadButton::DPadDown)] =
                            value.y < -kDpadThreshold;
                        gamepadState.down[static_cast<std::size_t>(InputGamepadButton::DPadLeft)] =
                            value.x < -kDpadThreshold;
                        gamepadState.down[static_cast<std::size_t>(InputGamepadButton::DPadRight)] =
                            value.x > kDpadThreshold;
                    }

                    if (pad->left_stick() != nullptr) {
                        const insys::Vector2 value = pad->left_stick()->read_vector2(current);
                        gamepadState.axes[static_cast<std::size_t>(InputGamepadAxis::LeftX)] =
                            value.x;
                        gamepadState.axes[static_cast<std::size_t>(InputGamepadAxis::LeftY)] =
                            value.y;
                    }
                    if (pad->right_stick() != nullptr) {
                        const insys::Vector2 value = pad->right_stick()->read_vector2(current);
                        gamepadState.axes[static_cast<std::size_t>(InputGamepadAxis::RightX)] =
                            value.x;
                        gamepadState.axes[static_cast<std::size_t>(InputGamepadAxis::RightY)] =
                            value.y;
                    }
                    if (pad->left_trigger() != nullptr) {
                        gamepadState.axes[static_cast<std::size_t>(InputGamepadAxis::LeftTrigger)] =
                            pad->left_trigger()->read_float(current);
                    }
                    if (pad->right_trigger() != nullptr) {
                        gamepadState
                            .axes[static_cast<std::size_t>(InputGamepadAxis::RightTrigger)] =
                            pad->right_trigger()->read_float(current);
                    }
                }
            }
        }

        for (std::size_t index = 0; index < kInputMouseButtonCount; ++index) {
            mouseState.pressed[index] = mouseState.down[index] && !rawMouse_.down[index];
            mouseState.released[index] = !mouseState.down[index] && rawMouse_.down[index];
        }
        for (std::size_t index = 0; index < kInputGamepadButtonCount; ++index) {
            gamepadState.pressed[index] = gamepadState.down[index] && !rawGamepad_.down[index];
            gamepadState.released[index] = !gamepadState.down[index] && rawGamepad_.down[index];
        }
        rawMouse_ = mouseState;
        rawGamepad_ = gamepadState;

        const auto previousKeys = keyDown_;
        keyDown_.fill(0);
        keyPressed_.fill(0);
        keyReleased_.fill(0);
        const bool keyboardAvailable =
            keyboard_ != nullptr && keyboard_->current_state() != nullptr;
        keyboardAvailable_ = keyboardAvailable;
        if (keyboardAvailable) {
            const std::uint8_t* current = keyboard_->current_state();
            for (std::size_t index = 0; index < keyDown_.size(); ++index) {
                const insys::Key native = toInsysKey(static_cast<InputKey>(index));
                if (native == insys::Key::Count) {
                    continue;
                }
                const insys::Control* control = keyboard_->key_control(native);
                if (control == nullptr) {
                    continue;
                }
                const bool down = control->read_bool(current);
                keyDown_[index] = down ? 1 : 0;
                keyPressed_[index] = down && previousKeys[index] == 0 ? 1 : 0;
                keyReleased_[index] = !down && previousKeys[index] != 0 ? 1 : 0;
            }
        }
    }

    InputMouseState mouse(std::uint32_t player) const {
        if (!initialized_ || !supportsPlayer(player)) {
            return {};
        }
        return rawMouse_;
    }

    InputKeyboardState keyboard(std::uint32_t player) const {
        InputKeyboardState result;
        if (!initialized_ || !supportsPlayer(player)) {
            return result;
        }
        result.available = keyboardAvailable_;
        return result;
    }

    InputGamepadState gamepad(std::uint32_t player) const {
        if (!initialized_ || !supportsPlayer(player)) {
            return {};
        }
        return rawGamepad_;
    }

    bool keyDown(InputKey key) const {
        const std::size_t index = static_cast<std::size_t>(key);
        return initialized_ && keyboardAvailable_ && index < keyDown_.size() &&
               keyDown_[index] != 0;
    }

    bool keyPressed(InputKey key) const {
        const std::size_t index = static_cast<std::size_t>(key);
        return initialized_ && keyboardAvailable_ && index < keyPressed_.size() &&
               keyPressed_[index] != 0;
    }

    bool keyReleased(InputKey key) const {
        const std::size_t index = static_cast<std::size_t>(key);
        return initialized_ && keyboardAvailable_ && index < keyReleased_.size() &&
               keyReleased_[index] != 0;
    }

    bool gamepadButtonDown(InputGamepadButton button, std::uint32_t player) const {
        const InputGamepadState state = gamepad(player);
        const std::size_t index = static_cast<std::size_t>(button);
        return state.available && index < kInputGamepadButtonCount && state.down[index];
    }

    float gamepadAxis(InputGamepadAxis axis, std::uint32_t player) const {
        const InputGamepadState state = gamepad(player);
        const std::size_t index = static_cast<std::size_t>(axis);
        return state.available && index < kInputGamepadAxisCount ? state.axes[index] : 0.0f;
    }

    bool focused() const {
        return initialized_ && runtime_.focus_state() == insys::FocusState::Normal;
    }

    std::span<const InputActionEvent> events() const {
        return std::span<const InputActionEvent>(eventStorage_.data(), eventCount_);
    }

    void update(double deltaTime) {
        if (!initialized_) {
            return;
        }
        eventCount_ = 0;
        ++frame_;
        (void)deltaTime;
        if (injectedDirty_) {
            const auto event = insys::low::make_state_event(
                insys::kFormatKeyboard, keyBits_.data(),
                static_cast<std::uint32_t>(keyBits_.size()), keyboard_->deviceId, runtime_.now());
            system_->manager().queue_event(
                reinterpret_cast<const insys::low::Event*>(event.data()));
            injectedDirty_ = false;
        }
        backend_.poll();
#if defined(_WIN32)
        if (xinputBackend_) {
            xinputBackend_->poll();
        }
#endif
        system_->update(insys::UpdateType::Dynamic);
        captureRawState();
        pendingText_.assign(system_->manager().pending_text().begin(),
                            system_->manager().pending_text().end());
        system_->manager().clear_pending_text();
    }

    bool injectKey(char key, bool down) {
        if (!initialized_ || keyboard_ == nullptr) {
            return false;
        }
        insys::Key mapped{};
        switch (key) {
        case 'w':
        case 'W':
            mapped = insys::Key::W;
            break;
        case 'a':
        case 'A':
            mapped = insys::Key::A;
            break;
        case 's':
        case 'S':
            mapped = insys::Key::S;
            break;
        case 'd':
        case 'D':
            mapped = insys::Key::D;
            break;
        case ' ':
            mapped = insys::Key::Space;
            break;
        default:
            return false;
        }
        const std::uint32_t bit = static_cast<std::uint32_t>(mapped);
        const std::uint8_t mask = static_cast<std::uint8_t>(1u << (bit % 8));
        if (down) {
            keyBits_[bit / 8] |= mask;
        } else {
            keyBits_[bit / 8] &= static_cast<std::uint8_t>(~mask);
        }
        injectedDirty_ = true;
        return true;
    }

    InputSnapshot snapshot() const {
        InputSnapshot result;
        result.available = initialized_;
        result.frame = frame_;
        if (!initialized_) {
            return result;
        }

        const InputActionState move = queryAction(move_);
        const InputActionState jump = queryAction(jump_);
        const InputActionState fire = queryAction(fire_);
        result.move = move.axis;
        result.jumpPressed = jump.pressed;
        result.jumpHeld = jump.held;
        result.jumpReleased = jump.released;
        result.firePressed = fire.pressed;
        result.fireHeld = fire.held;
        result.fireReleased = fire.released;
        return result;
    }

    InputUiFrame uiFrame() {
        InputUiFrame frame;
        frame.available = initialized_;
        if (!initialized_) {
            return frame;
        }

        auto& manager = system_->manager();
        if (runtime_.focus_state() != insys::FocusState::Normal) {
            frame.pointerAvailable = false;
            pendingText_.clear();
            return frame;
        }

        if (auto* mouse = static_cast<insys::Mouse*>(manager.device_by_layout("Mouse"))) {
            const std::uint8_t* state = mouse->current_state();
            if (state != nullptr && mouse->position() != nullptr) {
                const insys::Vector2 position = mouse->position()->read_vector2(state);
                frame.pointerAvailable = true;
                frame.pointerX = position.x;
                frame.pointerY = position.y;
                if (mouse->left_button() != nullptr && mouse->left_button()->read_bool(state)) {
                    frame.buttons |= kUiPointerLeft;
                }
                if (mouse->right_button() != nullptr && mouse->right_button()->read_bool(state)) {
                    frame.buttons |= kUiPointerRight;
                }
                if (mouse->middle_button() != nullptr && mouse->middle_button()->read_bool(state)) {
                    frame.buttons |= kUiPointerMiddle;
                }
                if (mouse->scroll() != nullptr) {
                    const insys::Vector2 scroll = mouse->scroll()->read_vector2(state);
                    frame.wheelX = scroll.x;
                    frame.wheelY = scroll.y;
                }
            }
        }

        if (auto* keyboard = static_cast<insys::Keyboard*>(manager.device_by_layout("Keyboard"))) {
            const std::uint8_t* state = keyboard->current_state();
            if (state != nullptr) {
                for (std::size_t index = 0; index < insys::kKeyCount; ++index) {
                    const auto key = static_cast<insys::Key>(index);
                    const insys::Control* control = keyboard->key_control(key);
                    if (control == nullptr || !control->read_bool(state)) {
                        continue;
                    }
                    const std::uint16_t virtualKey = keyToVirtualKey(key);
                    if (virtualKey != 0 && virtualKey < kUiKeyCount) {
                        frame.keys[virtualKey] = true;
                    }
                }
            }
        }

        if (auto* pad = static_cast<insys::Gamepad*>(manager.device_by_layout("Gamepad"))) {
            const std::uint8_t* state = pad->current_state();
            if (state != nullptr) {
                insys::Vector2 navigation;
                if (pad->dpad() != nullptr) {
                    navigation = pad->dpad()->read_vector2(state);
                }
                if (navigation.length() < 0.1f && pad->left_stick() != nullptr) {
                    navigation = pad->left_stick()->read_vector2(state);
                }
                if (navigation.length() >= 0.5f) {
                    if (std::abs(navigation.x) > std::abs(navigation.y)) {
                        frame.keys[navigation.x > 0.0f ? 0x27 : 0x25] = true;
                    } else {
                        frame.keys[navigation.y > 0.0f ? 0x26 : 0x28] = true;
                    }
                }
                if (pad->button("buttonSouth") != nullptr &&
                    pad->button("buttonSouth")->read_bool(state)) {
                    frame.keys[0x0D] = true;
                }
                if (pad->button("buttonEast") != nullptr &&
                    pad->button("buttonEast")->read_bool(state)) {
                    frame.keys[0x1B] = true;
                }
            }
        }

        for (const char32_t character : pendingText_) {
            if (character == U'\r' || character == U'\n') {
                continue;
            }
            if (character < 0x20 && character != U'\t') {
                continue;
            }
            frame.text.push_back(character);
        }
        pendingText_.clear();
        return frame;
    }

    void setUiCapture(bool pointer, bool keyboard, bool text) {
        uiPointerCapture_ = pointer;
        uiKeyboardCapture_ = keyboard;
        uiTextCapture_ = text;
    }

    insys::backend::Runtime runtime_;
    insys::Settings settings_;
    std::unique_ptr<insys::System> system_;
    insys::backend::GlfwBackend backend_;
#if defined(_WIN32)
    std::unique_ptr<insys::backend::XInputBackend> xinputBackend_;
#endif
    std::unique_ptr<insys::ActionAsset> actions_;
    std::vector<insys::ActionDef*> actionByHandle_;
    std::unordered_map<std::string, InputActionHandle, ActionNameHash, ActionNameEqual>
        actionByName_;
    std::vector<std::uint8_t> actionPointerBound_;
    std::vector<std::uint8_t> actionUiMap_;
    insys::ActionDef* move_ = nullptr;
    insys::ActionDef* jump_ = nullptr;
    insys::ActionDef* fire_ = nullptr;
    insys::Keyboard* keyboard_ = nullptr;
    InputMouseState rawMouse_;
    InputGamepadState rawGamepad_;
    std::array<InputActionEvent, kMaxInputActionEvents> eventStorage_{};
    std::size_t eventCount_ = 0;
    bool eventOverflowWarned_ = false;
    std::array<std::uint8_t, static_cast<std::size_t>(InputKey::Count)> keyDown_{};
    std::array<std::uint8_t, static_cast<std::size_t>(InputKey::Count)> keyPressed_{};
    std::array<std::uint8_t, static_cast<std::size_t>(InputKey::Count)> keyReleased_{};
    bool keyboardAvailable_ = false;
    std::array<std::uint8_t, (insys::kKeyCount + 7) / 8> keyBits_{};
    std::vector<char32_t> pendingText_;
    bool injectedDirty_ = false;
    bool initialized_ = false;
    bool uiPointerCapture_ = false;
    bool uiKeyboardCapture_ = false;
    bool uiTextCapture_ = false;
    mutable bool multiplayerWarned_ = false;
    std::uint64_t frame_ = 0;
};

#else

struct InputService::Impl {
    bool initialize(const InputConfig& config, void* nativeWindow, std::string* error) {
        (void)config;
        (void)nativeWindow;
        if (error != nullptr) {
            *error = "insys input backend is unavailable";
        }
        return false;
    }

    void shutdown() noexcept {}
    void update(double deltaTime) { (void)deltaTime; }
    bool injectKey(char key, bool down) {
        (void)key;
        (void)down;
        return false;
    }
    InputSnapshot snapshot() const { return InputSnapshot{}; }
    InputUiFrame uiFrame() { return InputUiFrame{}; }
    InputActionHandle findAction(std::string_view actionName, std::uint32_t player) const {
        (void)actionName;
        (void)player;
        return {};
    }
    InputActionState action(InputActionHandle handle) const {
        (void)handle;
        return {};
    }
    std::vector<InputActionInfo> actions() const { return {}; }
    std::vector<InputBindingInfo> bindings(std::string_view actionName) const {
        (void)actionName;
        return {};
    }
    InputMouseState mouse(std::uint32_t player) const {
        (void)player;
        return {};
    }
    InputKeyboardState keyboard(std::uint32_t player) const {
        (void)player;
        return {};
    }
    InputGamepadState gamepad(std::uint32_t player) const {
        (void)player;
        return {};
    }
    bool keyDown(InputKey key) const {
        (void)key;
        return false;
    }
    bool keyPressed(InputKey key) const {
        (void)key;
        return false;
    }
    bool keyReleased(InputKey key) const {
        (void)key;
        return false;
    }
    bool gamepadButtonDown(InputGamepadButton button, std::uint32_t player) const {
        (void)button;
        (void)player;
        return false;
    }
    float gamepadAxis(InputGamepadAxis axis, std::uint32_t player) const {
        (void)axis;
        (void)player;
        return 0.0f;
    }
    bool focused() const { return false; }
    std::span<const InputActionEvent> events() const { return {}; }
    void setUiCapture(bool pointer, bool keyboard, bool text) {
        (void)pointer;
        (void)keyboard;
        (void)text;
    }

    bool initialized_ = false;
    bool uiPointerCapture_ = false;
    bool uiKeyboardCapture_ = false;
    bool uiTextCapture_ = false;
};

#endif

InputService::InputService() : impl_(std::make_unique<Impl>()) {}

InputService::~InputService() { shutdown(); }

bool InputService::initialize(void* nativeWindow, std::string* error) {
    return initialize(InputConfig{}, nativeWindow, error);
}

void InputService::shutdown() { impl_->shutdown(); }

bool InputService::initialized() const noexcept { return impl_->initialized_; }

void InputService::update(double deltaTime) { impl_->update(deltaTime); }

InputSnapshot InputService::snapshot() const { return impl_->snapshot(); }

InputUiFrame InputService::uiFrame() { return impl_->uiFrame(); }

bool InputService::injectKey(char key, bool down) { return impl_->injectKey(key, down); }

void InputService::setUiCapture(bool pointer, bool keyboard, bool text) {
    impl_->setUiCapture(pointer, keyboard, text);
}

bool InputService::uiCapturesPointer() const noexcept { return impl_->uiPointerCapture_; }

bool InputService::uiCapturesKeyboard() const noexcept { return impl_->uiKeyboardCapture_; }

bool InputService::uiCapturesText() const noexcept { return impl_->uiTextCapture_; }

bool InputService::initialize(const InputConfig& config, void* nativeWindow, std::string* error) {
    shutdown();
    return impl_->initialize(config, nativeWindow, error);
}

InputActionHandle InputService::findAction(std::string_view actionName,
                                           std::uint32_t player) const {
    return impl_->findAction(actionName, player);
}

InputActionState InputService::action(std::string_view actionName, std::uint32_t player) const {
    return impl_->action(impl_->findAction(actionName, player));
}

InputActionState InputService::action(InputActionHandle handle) const {
    return impl_->action(handle);
}

float InputService::axis1D(std::string_view actionName, std::uint32_t player) const {
    return action(actionName, player).value;
}

InputVector2 InputService::axis2D(std::string_view actionName, std::uint32_t player) const {
    return action(actionName, player).axis;
}

bool InputService::button(std::string_view actionName, std::uint32_t player) const {
    return action(actionName, player).held;
}

bool InputService::buttonPressed(std::string_view actionName, std::uint32_t player) const {
    return action(actionName, player).pressed;
}

bool InputService::buttonReleased(std::string_view actionName, std::uint32_t player) const {
    return action(actionName, player).released;
}

std::vector<InputActionInfo> InputService::actions() const { return impl_->actions(); }

std::vector<InputBindingInfo> InputService::bindings(std::string_view actionName) const {
    return impl_->bindings(actionName);
}

InputMouseState InputService::mouse(std::uint32_t player) const { return impl_->mouse(player); }

InputKeyboardState InputService::keyboard(std::uint32_t player) const {
    return impl_->keyboard(player);
}

InputGamepadState InputService::gamepad(std::uint32_t player) const {
    return impl_->gamepad(player);
}

bool InputService::keyDown(InputKey key) const { return impl_->keyDown(key); }

bool InputService::keyPressed(InputKey key) const { return impl_->keyPressed(key); }

bool InputService::keyReleased(InputKey key) const { return impl_->keyReleased(key); }

bool InputService::gamepadButtonDown(InputGamepadButton button, std::uint32_t player) const {
    return impl_->gamepadButtonDown(button, player);
}

float InputService::gamepadAxis(InputGamepadAxis axis, std::uint32_t player) const {
    return impl_->gamepadAxis(axis, player);
}

std::span<const InputActionEvent> InputService::events() const { return impl_->events(); }

bool InputService::setActionMapEnabled(std::string_view mapName, bool enabled,
                                       std::uint32_t player) {
    (void)mapName;
    (void)enabled;
    (void)player;
    return false;
}

bool InputService::switchActionMap(std::string_view mapName, std::uint32_t player) {
    (void)mapName;
    (void)player;
    return false;
}

std::string InputService::currentActionMap(std::uint32_t player) const {
    (void)player;
    return {};
}

bool InputService::setControlScheme(std::string_view schemeName, std::uint32_t player) {
    (void)schemeName;
    (void)player;
    return false;
}

std::uint32_t InputService::localPlayerCount() const { return impl_->initialized_ ? 1u : 0u; }

bool InputService::startRebind(const InputRebindRequest& request, std::string* error) {
    (void)request;
    if (error != nullptr) {
        *error = "input rebinding is not implemented yet";
    }
    return false;
}

InputRebindResult InputService::pollRebind() { return {}; }

void InputService::cancelRebind() {}

bool InputService::resetBinding(std::string_view action, std::string_view bindingId,
                                std::string* error) {
    (void)action;
    (void)bindingId;
    if (error != nullptr) {
        *error = "input rebinding is not implemented yet";
    }
    return false;
}

bool InputService::resetAllBindings(std::string* error) {
    if (error != nullptr) {
        *error = "input rebinding is not implemented yet";
    }
    return false;
}

bool InputService::saveBindingOverrides(std::string* error) {
    if (error != nullptr) {
        *error = "input binding overrides are not implemented yet";
    }
    return false;
}

bool InputService::loadBindingOverrides(std::string* error) {
    if (error != nullptr) {
        *error = "input binding overrides are not implemented yet";
    }
    return false;
}

void InputService::queueInjection(const InputInjection& injection) { (void)injection; }

void InputService::queueInjection(std::span<const InputInjection> injections) { (void)injections; }

bool InputService::focused() const { return impl_->focused(); }

} // namespace hbn
