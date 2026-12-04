#pragma once

#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace hbn {

struct InputVector2 {
    float x = 0.0f;
    float y = 0.0f;
};

enum class InputActionType : std::uint8_t { Button, Value, PassThrough };
enum class InputActionPhase : std::uint8_t { Disabled, Waiting, Started, Performed, Canceled };

struct InputActionState {
    bool available = false;
    bool pressed = false;
    bool held = false;
    bool released = false;
    float value = 0.0f;
    InputVector2 axis{};
};

struct InputActionInfo {
    std::string map;
    std::string name;
    InputActionType type = InputActionType::Button;
    std::string controlType;
};

struct InputBindingInfo {
    std::string map;
    std::string action;
    std::string id;
    int index = -1;
    std::string path;
    std::string defaultPath;
    std::string groups;
    std::string processors;
    std::string interactions;
    bool composite = false;
    bool partOfComposite = false;
};

struct InputControlSchemeInfo {
    std::string name;
    std::string bindingGroup;
    std::vector<std::string> devices;
    bool optional = false;
};

struct InputValidationIssue {
    enum class Severity : std::uint8_t { Warning, Error };
    Severity severity = Severity::Error;
    std::string code;
    std::string path;
    std::string message;
};

struct InputValidationReport {
    bool ok() const noexcept {
        for (const InputValidationIssue& issue : issues) {
            if (issue.severity == InputValidationIssue::Severity::Error) {
                return false;
            }
        }
        return true;
    }

    int schema = 1;
    std::vector<InputValidationIssue> issues;
};

class InputActionAsset {
  public:
    InputActionAsset();
    ~InputActionAsset();
    InputActionAsset(InputActionAsset&&) noexcept;
    InputActionAsset& operator=(InputActionAsset&&) noexcept;
    InputActionAsset(const InputActionAsset&) = delete;
    InputActionAsset& operator=(const InputActionAsset&) = delete;

    static bool loadFromFile(std::string_view path, InputActionAsset& out,
                             std::string* error = nullptr);
    static bool loadFromJson(std::string_view json, InputActionAsset& out,
                             std::string* error = nullptr);
    static bool loadFromBinary(std::span<const std::uint8_t> bytes, InputActionAsset& out,
                               std::string* error = nullptr);
    static bool loadFromDefault(InputActionAsset& out, std::string* error = nullptr);

    bool saveJson(std::string_view path, std::string* error = nullptr) const;
    bool saveBinary(std::string_view path, std::string* error = nullptr) const;
    bool toJson(std::string& out, std::string* error = nullptr) const;
    bool toBinary(std::vector<std::uint8_t>& out, std::string* error = nullptr) const;

    std::string name() const;
    std::vector<InputActionInfo> actions() const;
    std::vector<InputBindingInfo> bindings(std::string_view action = {}) const;
    std::vector<InputControlSchemeInfo> schemes() const;
    InputValidationReport validate() const;

    bool setBindingOverride(std::string_view action, std::string_view bindingId,
                            std::string_view path, std::string* error = nullptr);
    bool setBindingOverride(std::string_view action, std::string_view bindingId,
                            std::string_view path, std::string_view processors,
                            std::string_view interactions, std::string* error = nullptr);
    bool resetBindingOverride(std::string_view action, std::string_view bindingId,
                              std::string* error = nullptr);
    bool saveOverrides(std::string& out, std::string* error = nullptr) const;
    bool loadOverrides(std::string_view json, std::vector<std::string>* warnings = nullptr,
                       std::string* error = nullptr);
    bool applyIdsFrom(const InputActionAsset& source, std::string* error = nullptr);

    struct Impl;

  private:
    std::unique_ptr<Impl> impl_;
};

} // namespace hbn
