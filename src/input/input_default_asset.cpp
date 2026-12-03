#include <hbn/input/input_actions.hpp>

#include <string_view>

namespace hbn {
namespace {

constexpr std::string_view kDefaultInputActionAssetJson = R"json({
  "version": 1,
  "name": "hbn-default",
  "maps": [
    {
      "name": "Player",
      "id": "30000000000000000000000000000001",
      "actions": [
        { "name": "Move", "id": "30000000000000000000000000000010", "type": "value", "control": "Vector2" },
        { "name": "Look", "id": "30000000000000000000000000000011", "type": "value", "control": "Vector2" },
        { "name": "Jump", "id": "30000000000000000000000000000012", "type": "button" },
        { "name": "Fire", "id": "30000000000000000000000000000013", "type": "button" },
        { "name": "Interact", "id": "30000000000000000000000000000014", "type": "button" },
        { "name": "Cancel", "id": "30000000000000000000000000000015", "type": "button" },
        { "name": "Pause", "id": "30000000000000000000000000000016", "type": "button" },
        { "name": "Sprint", "id": "30000000000000000000000000000017", "type": "button" }
      ],
      "bindings": [
        {
          "action": "Move",
          "id": "40000000000000000000000000000001",
          "composite": "2DVector(mode=0)",
          "groups": "Keyboard&Mouse",
          "parts": {
            "up": "<Keyboard>/w",
            "down": "<Keyboard>/s",
            "left": "<Keyboard>/a",
            "right": "<Keyboard>/d"
          }
        },
        { "action": "Move", "id": "40000000000000000000000000000002", "path": "<Gamepad>/leftStick", "groups": "Gamepad" },
        { "action": "Look", "id": "40000000000000000000000000000003", "path": "<Mouse>/delta", "groups": "Keyboard&Mouse", "processors": "ScaleVector2(x=0.1,y=0.1)" },
        { "action": "Look", "id": "40000000000000000000000000000004", "path": "<Gamepad>/rightStick", "groups": "Gamepad", "processors": "StickDeadzone(min=0.15,max=0.95)" },
        { "action": "Jump", "id": "40000000000000000000000000000005", "path": "<Keyboard>/space", "groups": "Keyboard&Mouse" },
        { "action": "Jump", "id": "40000000000000000000000000000006", "path": "<Gamepad>/buttonSouth", "groups": "Gamepad" },
        { "action": "Fire", "id": "40000000000000000000000000000007", "path": "<Mouse>/leftButton", "groups": "Keyboard&Mouse" },
        { "action": "Fire", "id": "40000000000000000000000000000008", "path": "<Gamepad>/rightTrigger", "groups": "Gamepad", "processors": "AxisDeadzone(min=0.2,max=0.9)" },
        { "action": "Interact", "id": "40000000000000000000000000000009", "path": "<Keyboard>/e", "groups": "Keyboard&Mouse" },
        { "action": "Interact", "id": "4000000000000000000000000000000a", "path": "<Gamepad>/buttonWest", "groups": "Gamepad" },
        { "action": "Cancel", "id": "4000000000000000000000000000000b", "path": "<Keyboard>/escape", "groups": "Keyboard&Mouse" },
        { "action": "Cancel", "id": "4000000000000000000000000000000c", "path": "<Gamepad>/buttonEast", "groups": "Gamepad" },
        { "action": "Pause", "id": "4000000000000000000000000000000d", "path": "<Keyboard>/escape", "groups": "Keyboard&Mouse" },
        { "action": "Pause", "id": "4000000000000000000000000000000e", "path": "<Gamepad>/start", "groups": "Gamepad" },
        { "action": "Sprint", "id": "4000000000000000000000000000000f", "path": "<Keyboard>/leftShift", "groups": "Keyboard&Mouse" },
        { "action": "Sprint", "id": "40000000000000000000000000000010", "path": "<Gamepad>/leftShoulder", "groups": "Gamepad" }
      ]
    },
    {
      "name": "UI",
      "id": "30000000000000000000000000000002",
      "actions": [
        { "name": "Navigate", "id": "30000000000000000000000000000020", "type": "value", "control": "Vector2" },
        { "name": "Submit", "id": "30000000000000000000000000000021", "type": "button" },
        { "name": "Cancel", "id": "30000000000000000000000000000022", "type": "button" }
      ],
      "bindings": [
        {
          "action": "Navigate",
          "id": "50000000000000000000000000000001",
          "composite": "2DVector(mode=0)",
          "groups": "Keyboard&Mouse",
          "parts": {
            "up": "<Keyboard>/upArrow",
            "down": "<Keyboard>/downArrow",
            "left": "<Keyboard>/leftArrow",
            "right": "<Keyboard>/rightArrow"
          }
        },
        { "action": "Navigate", "id": "50000000000000000000000000000002", "path": "<Gamepad>/leftStick", "groups": "Gamepad" },
        { "action": "Submit", "id": "50000000000000000000000000000003", "path": "<Keyboard>/enter", "groups": "Keyboard&Mouse" },
        { "action": "Submit", "id": "50000000000000000000000000000004", "path": "<Gamepad>/buttonSouth", "groups": "Gamepad" },
        { "action": "Cancel", "id": "50000000000000000000000000000005", "path": "<Keyboard>/escape", "groups": "Keyboard&Mouse" },
        { "action": "Cancel", "id": "50000000000000000000000000000006", "path": "<Gamepad>/buttonEast", "groups": "Gamepad" }
      ]
    }
  ],
  "schemes": [
    { "name": "Keyboard&Mouse", "id": "60000000000000000000000000000001", "bindingGroup": "Keyboard&Mouse", "devices": ["Keyboard", "Mouse"] },
    { "name": "Gamepad", "id": "60000000000000000000000000000002", "bindingGroup": "Gamepad", "devices": ["Gamepad"] }
  ]
})json";

} // namespace

bool InputActionAsset::loadFromDefault(InputActionAsset& out, std::string* error) {
    return loadFromJson(kDefaultInputActionAssetJson, out, error);
}

} // namespace hbn
