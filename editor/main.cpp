#include "animator_editor_window.hpp"
#include "app/debug_ui.h"
#include "app/window.h"
#include "asset_import_window.hpp"
#include "avatar_mask_editor_window.hpp"
#include "clip_editor_window.hpp"
#include "csharp_ui_host.hpp"
#include "editor_variant_window.hpp"
#include "localization_panel_ui.hpp"
#include "material_editor_window.hpp"
#include "profiler_window.hpp"
#include "sprite_editor_window.hpp"
#include "timeline_editor_window.hpp"
#include "vfx_editor_window.hpp"

#include "core/log.h"
#include "render/scene/render_scene.h"
#include <GLFW/glfw3.h>
#include <imgui.h>
#include <imgui_internal.h>
#include <parcel/assets/json.hpp>

#include <hbn/asset/asset.hpp>
#include <hbn/asset/asset_variant.hpp>
#include <hbn/asset/render_assets.hpp>
#include <hbn/audio/audio.hpp>
#include <hbn/core/frame_profiler.hpp>
#include <hbn/core/jobs.hpp>
#include <hbn/diagnostics/console.hpp>
#include <hbn/diagnostics/cvar.hpp>
#include <hbn/diagnostics/debug_cvars.hpp>
#include <hbn/editor/editor_asset_browser.hpp>
#include <hbn/editor/editor_asset_drop.hpp>
#include <hbn/editor/editor_asset_import.hpp>
#include <hbn/editor/editor_command_service.hpp>
#include <hbn/editor/editor_command_stack.hpp>
#include <hbn/editor/editor_console.hpp>
#include <hbn/editor/editor_console_batch.hpp>
#include <hbn/editor/editor_console_commands.hpp>
#include <hbn/editor/editor_entity_ops.hpp>
#include <hbn/editor/editor_hierarchy.hpp>
#include <hbn/editor/editor_hlod_bake_panel.hpp>
#include <hbn/editor/editor_input_panel.hpp>
#include <hbn/editor/editor_inspector.hpp>
#include <hbn/editor/editor_localization.hpp>
#include <hbn/editor/editor_localization_project.hpp>
#include <hbn/editor/editor_pack_panel.hpp>
#include <hbn/editor/editor_pie.hpp>
#include <hbn/editor/editor_plugin_panel.hpp>
#include <hbn/editor/editor_prefab_panel.hpp>
#include <hbn/editor/editor_profiler.hpp>
#include <hbn/editor/editor_project.hpp>
#include <hbn/editor/editor_scene_snapshot.hpp>
#include <hbn/editor/editor_settings.hpp>
#include <hbn/editor/editor_viewport.hpp>
#if defined(HBN_EDITOR_HAS_WATER)
#include <hbn/editor/editor_water_panel.hpp>
#endif
#include <hbn/editor/script_build_panel.hpp>
#include <hbn/editor/sprite_default_assets.hpp>
#include <hbn/input/input.hpp>
#include <hbn/physics/physics.hpp>
#if defined(HBN_HAS_PHYSICS2D)
#include <hbn/physics2d/physics2d.hpp>
#endif
#include <hbn/platform/paths.hpp>
#include <hbn/platform/platform.hpp>
#include <hbn/platform/process_memory.hpp>
#include <hbn/plugin/plugin_library_cache.hpp>
#include <hbn/plugin/plugin_manager.hpp>
#include <hbn/plugin/sandbox_plugin_runtime.hpp>
#include <hbn/render/debug_draw.hpp>
#include <hbn/render/render_device.hpp>
#include <hbn/render/transform.hpp>
#include <hbn/scene/animator_controller.hpp>
#include <hbn/scene/components.hpp>
#include <hbn/scene/planar_light_resolve.hpp>
#include <hbn/scene/sprite_geometry.hpp>
#include <hbn/scene/sprite_resolve.hpp>
#if defined(HBN_EDITOR_HAS_STREAMING)
#include <hbn/scene/scene_loader.hpp>
#include <hbn/streaming/asset_cell_source.hpp>
#include <hbn/streaming/local_cell_source.hpp>
#include <hbn/streaming/world_partition_cell_editor.hpp>
#include <hbn/streaming/world_partition_panel.hpp>
#endif
#if defined(HBN_EDITOR_HAS_VEGETATION)
#include <hbn/vegetation/vegetation_density_editor.hpp>
#include <hbn/vegetation/vegetation_runtime.hpp>
#endif
#if defined(HBN_EDITOR_HAS_TERRAIN)
#include <hbn/terrain/terrain_editor.hpp>
#include <hbn/terrain/terrain_height_sampler.hpp>
#include <hbn/terrain/terrain_loader.hpp>
#endif
#if defined(HBN_EDITOR_HAS_AI)
#include <hbn/ai/ai.hpp>
#endif
#if defined(HBN_EDITOR_HAS_NAV)
#include <hbn/nav/nav.hpp>
#include <hbn/nav/scene_geometry.hpp>
#endif
#if defined(HBN_HAS_VFX)
#include <hbn/vfx/vfx.hpp>
#include <hbn/vfx/vfx_asset.hpp>
#endif
#include <hbn/script_csharp/script_service.hpp>
#include <hbn/script_csharp/script_system.hpp>
#include <hbn/session/script_runtime_bindings.hpp>
#if defined(HBN_HAS_VIDEO)
#include <hbn/video/video.hpp>
#endif
#include <hbn/world/world.hpp>

#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <charconv>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <limits>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace {

using hbn::editor::tr;
using hbn::editor::trId;

constexpr float kEditorToolbarHeight = 132.0F;

struct EditorUiStore {
    std::unordered_map<std::string, std::string> texts;
    std::unordered_map<std::string, std::string> values;
    std::unordered_map<std::string, std::string> modelValues;
    std::unordered_map<std::string, std::function<void()>> actions;
    std::vector<std::pair<std::string, std::function<void(std::string)>>> delegated;
    std::string hoveredElement;
    bool selectionBoxVisible = false;
    float selectionBoxLeft = 0.0F;
    float selectionBoxTop = 0.0F;
    float selectionBoxWidth = 0.0F;
    float selectionBoxHeight = 0.0F;

    void setText(std::string_view id, std::string text) {
        texts[std::string(id)] = std::move(text);
    }

    bool setValue(std::string_view id, std::string value) {
        values[std::string(id)] = std::move(value);
        return true;
    }

    void syncModelValue(std::string_view id, std::string value) {
        const std::string key(id);
        if (modelValues.find(key) != modelValues.end()) {
            return;
        }
        modelValues.emplace(key, value);
        values[key] = std::move(value);
    }

    void clearModelValues(std::string_view prefix) {
        for (auto it = modelValues.begin(); it != modelValues.end();) {
            if (it->first.starts_with(prefix)) {
                values.erase(it->first);
                it = modelValues.erase(it);
            } else {
                ++it;
            }
        }
    }

    [[nodiscard]] const std::string& text(std::string_view id) const {
        static const std::string empty;
        const auto found = texts.find(std::string(id));
        return found != texts.end() ? found->second : empty;
    }

    [[nodiscard]] std::string value(std::string_view id) const {
        const auto found = values.find(std::string(id));
        return found != values.end() ? found->second : std::string{};
    }

    std::string& valueRef(std::string_view id) { return values[std::string(id)]; }

    bool onClick(std::string_view id, std::function<void()> action) {
        actions[std::string(id)] = std::move(action);
        return true;
    }

    bool onClickDelegated(std::string_view parent, std::function<void(std::string)> action) {
        delegated.emplace_back(std::string(parent), std::move(action));
        return true;
    }

    bool invoke(std::string_view id) {
        const auto found = actions.find(std::string(id));
        if (found == actions.end()) {
            return false;
        }
        found->second();
        return true;
    }

    void clickElement(std::string_view id) {
        for (auto& [parent, callback] : delegated) {
            bool matches = id.starts_with(parent);
            if (parent == "asset-list") {
                matches = id.starts_with("asset-") && !id.starts_with("asset-dep-");
            } else if (parent == "asset-dependencies") {
                matches = id.starts_with("asset-dep-");
            } else if (parent == "script-types") {
                matches = id.starts_with("script-type-");
            }
            if (matches) {
                callback(std::string(id));
                return;
            }
        }
    }

    [[nodiscard]] bool textInputFocused() const {
        return ImGui::GetCurrentContext() != nullptr && ImGui::GetIO().WantTextInput;
    }

    void setStyle(std::string_view id, std::string_view property, std::string_view value) {
        if (id != "selection-box") {
            return;
        }
        if (property == "display") {
            selectionBoxVisible = value == "block";
            return;
        }
        const auto parse = [](std::string_view text) {
            float result = 0.0F;
            const auto parsed = std::from_chars(text.data(), text.data() + text.size(), result);
            return parsed.ec == std::errc{} ? result : 0.0F;
        };
        if (property == "left") {
            selectionBoxLeft = parse(value);
        } else if (property == "top") {
            selectionBoxTop = parse(value);
        } else if (property == "width") {
            selectionBoxWidth = parse(value);
        } else if (property == "height") {
            selectionBoxHeight = parse(value);
        }
    }

    [[nodiscard]] std::string elementIdAtPoint(float, float) const { return hoveredElement; }
};

std::string jsonEscape(std::string_view text) {
    std::string result;
    result.reserve(text.size() + 8);
    for (const char character : text) {
        switch (character) {
        case '"':
            result += "\\\"";
            break;
        case '\\':
            result += "\\\\";
            break;
        case '\n':
            result += "\\n";
            break;
        case '\r':
            result += "\\r";
            break;
        case '\t':
            result += "\\t";
            break;
        default:
            result += character;
            break;
        }
    }
    return result;
}

std::string jsonStringArray(const std::vector<std::string>& values) {
    std::string result = "[";
    for (std::size_t index = 0; index < values.size(); ++index) {
        if (index != 0) {
            result += ",";
        }
        result += "\"";
        result += jsonEscape(values[index]);
        result += "\"";
    }
    result += "]";
    return result;
}

int editorInputTextCallback(ImGuiInputTextCallbackData* data) {
    if (data->EventFlag == ImGuiInputTextFlags_CallbackResize) {
        auto* text = static_cast<std::string*>(data->UserData);
        text->resize(static_cast<std::size_t>(data->BufTextLen));
        data->Buf = text->data();
    }
    return 0;
}

bool editorInputText(EditorUiStore& ui, std::string_view id, const float width = 0.0F,
                     const ImGuiInputTextFlags flags = 0) {
    std::string& text = ui.valueRef(id);
    if (text.capacity() < text.size() + 32) {
        text.reserve(text.size() + 64);
    }
    if (width > 0.0F) {
        ImGui::SetNextItemWidth(width);
    }
    ImGui::PushID(id.data(), id.data() + id.size());
    ImGui::InputText("##value", text.data(), text.capacity() + 1,
                     flags | ImGuiInputTextFlags_CallbackResize, editorInputTextCallback, &text);
    ImGui::PopID();
    const std::size_t length = std::strlen(text.c_str());
    if (text.size() != length) {
        text.resize(length);
    }
    return true;
}

bool editorButton(EditorUiStore& ui, std::string_view id, const char* label) {
    ImGui::PushID(id.data(), id.data() + id.size());
    const bool clicked = ImGui::Button(tr(label));
    ImGui::PopID();
    if (clicked) {
        ui.invoke(id);
    }
    return clicked;
}

bool editorField(EditorUiStore& ui, std::string_view id, const char* label,
                 const float width = 120.0F) {
    if (label != nullptr) {
        ImGui::TextUnformatted(tr(label));
        ImGui::SameLine();
    }
    return editorInputText(ui, id, width);
}

bool editorCombo(EditorUiStore& ui, std::string_view id, const char* const* items, const int count,
                 const float width = 180.0F) {
    const std::string current = ui.value(id);
    int index = 0;
    for (int item = 0; item < count; ++item) {
        if (current == items[item]) {
            index = item;
            break;
        }
    }
    if (width > 0.0F) {
        ImGui::SetNextItemWidth(width);
    }
    std::vector<std::string> labels;
    std::vector<const char*> labelPointers;
    labels.reserve(static_cast<std::size_t>(count));
    labelPointers.reserve(static_cast<std::size_t>(count));
    for (int item = 0; item < count; ++item) {
        labels.emplace_back(tr(items[item]));
    }
    for (const std::string& label : labels) {
        labelPointers.push_back(label.c_str());
    }
    ImGui::PushID(id.data(), id.data() + id.size());
    const bool changed = ImGui::Combo("##value", &index, labelPointers.data(), count);
    ImGui::PopID();
    if (changed) {
        ui.setValue(id, items[index]);
    }
    return changed;
}

bool containsNoCase(const std::string_view text, const std::string_view needle) {
    if (needle.empty()) {
        return true;
    }
    const auto lower = [](const char value) {
        return static_cast<char>(std::tolower(static_cast<unsigned char>(value)));
    };
    return std::search(text.begin(), text.end(), needle.begin(), needle.end(),
                       [&](const char left, const char right) {
                           return lower(left) == lower(right);
                       }) != text.end();
}

void drawCSharpPanel(EditorUiStore& ui, const parcel::assets::JsonValue& panel,
                     hbn::editor::EditorAssetBrowser& assetBrowser,
                     const hbn::editor::EditorHierarchy& hierarchy) {
    const auto dispatch = [&](const std::string& id) {
        if (!ui.invoke(id)) {
            ui.clickElement(id);
        }
    };
    const parcel::assets::JsonValue* title = panel.Find("title");
    if (title != nullptr && title->IsString()) {
        ImGui::TextUnformatted(tr(title->string_value.c_str()));
        ImGui::Separator();
    }
    const parcel::assets::JsonValue* sections = panel.Find("sections");
    if (sections == nullptr || !sections->IsArray()) {
        ImGui::TextUnformatted(tr("(empty C# panel)"));
        return;
    }
    int sectionIndex = 0;
    for (const parcel::assets::JsonValue& section : sections->array_value) {
        ImGui::PushID(sectionIndex++);
        const parcel::assets::JsonValue* sectionTitle = section.Find("title");
        const char* sectionLabel = sectionTitle != nullptr && sectionTitle->IsString() &&
                                           !sectionTitle->string_value.empty()
                                       ? sectionTitle->string_value.c_str()
                                       : "Section";
        if (ImGui::CollapsingHeader(tr(sectionLabel), ImGuiTreeNodeFlags_DefaultOpen)) {
            const parcel::assets::JsonValue* rows = section.Find("rows");
            if (rows != nullptr && rows->IsArray()) {
                int rowIndex = 0;
                for (const parcel::assets::JsonValue& row : rows->array_value) {
                    ImGui::PushID(rowIndex++);
                    const parcel::assets::JsonValue* kind = row.Find("kind");
                    const parcel::assets::JsonValue* text = row.Find("text");
                    const parcel::assets::JsonValue* id = row.Find("id");
                    const parcel::assets::JsonValue* label = row.Find("label");
                    if (kind != nullptr && kind->IsString() && kind->string_value == "button" &&
                        id != nullptr && id->IsString() && label != nullptr && label->IsString()) {
                        if (ImGui::Button(tr(label->string_value.c_str()))) {
                            dispatch(id->string_value);
                        }
                    } else if (kind != nullptr && kind->IsString() &&
                               kind->string_value == "selectable" && id != nullptr &&
                               id->IsString() && label != nullptr && label->IsString()) {
                        int depth = 0;
                        if (const parcel::assets::JsonValue* depthValue = row.Find("depth");
                            depthValue != nullptr && depthValue->IsNumber()) {
                            depth = static_cast<int>(depthValue->number_value);
                        }
                        bool selected = false;
                        if (const parcel::assets::JsonValue* selectedValue = row.Find("selected");
                            selectedValue != nullptr && selectedValue->IsBool()) {
                            selected = selectedValue->bool_value;
                        }
                        ImGui::SetCursorPosX(ImGui::GetCursorPosX() +
                                             static_cast<float>(depth) * 12.0F);
                        if (ImGui::Selectable(tr(label->string_value.c_str()), selected)) {
                            dispatch(id->string_value);
                        }
                    } else if (kind != nullptr && kind->IsString() &&
                               kind->string_value == "input" && id != nullptr && id->IsString() &&
                               label != nullptr && label->IsString()) {
                        if (const parcel::assets::JsonValue* value = row.Find("value");
                            value != nullptr && value->IsString()) {
                            ui.syncModelValue(id->string_value, value->string_value);
                        }
                        if (!label->string_value.empty()) {
                            ImGui::TextUnformatted(tr(label->string_value.c_str()));
                            ImGui::SameLine();
                        }
                        editorInputText(ui, id->string_value, 180.0F);
                    } else if (kind != nullptr && kind->IsString() &&
                               kind->string_value == "checkbox" && id != nullptr &&
                               id->IsString() && label != nullptr && label->IsString()) {
                        if (const parcel::assets::JsonValue* checkedValue = row.Find("checked");
                            checkedValue != nullptr && checkedValue->IsBool()) {
                            ui.syncModelValue(id->string_value,
                                              checkedValue->bool_value ? "1" : "0");
                        }
                        bool checked = ui.value(id->string_value) == "1";
                        if (ImGui::Checkbox(tr(label->string_value.c_str()), &checked)) {
                            ui.setValue(id->string_value, checked ? "1" : "0");
                        }
                    } else if (kind != nullptr && kind->IsString() &&
                               kind->string_value == "hidden" && id != nullptr && id->IsString()) {
                        if (const parcel::assets::JsonValue* value = row.Find("value");
                            value != nullptr && value->IsString()) {
                            ui.syncModelValue(id->string_value, value->string_value);
                        }
                    } else if (kind != nullptr && kind->IsString() &&
                               kind->string_value == "vec2" && label != nullptr &&
                               label->IsString()) {
                        const parcel::assets::JsonValue* idX = row.Find("idX");
                        const parcel::assets::JsonValue* idY = row.Find("idY");
                        const parcel::assets::JsonValue* x = row.Find("x");
                        const parcel::assets::JsonValue* y = row.Find("y");
                        if (idX == nullptr || idY == nullptr || !idX->IsString() ||
                            !idY->IsString() || x == nullptr || y == nullptr || !x->IsString() ||
                            !y->IsString()) {
                            ImGui::TextUnformatted(tr("(invalid vec2 row)"));
                        } else {
                            ui.syncModelValue(idX->string_value, x->string_value);
                            ui.syncModelValue(idY->string_value, y->string_value);
                            ImGui::TextUnformatted(tr(label->string_value.c_str()));
                            ImGui::SameLine();
                            editorInputText(ui, idX->string_value, 60.0F);
                            ImGui::SameLine();
                            editorInputText(ui, idY->string_value, 60.0F);
                        }
                    } else if (kind != nullptr && kind->IsString() &&
                               kind->string_value == "vec3" && label != nullptr &&
                               label->IsString()) {
                        const parcel::assets::JsonValue* idX = row.Find("idX");
                        const parcel::assets::JsonValue* idY = row.Find("idY");
                        const parcel::assets::JsonValue* idZ = row.Find("idZ");
                        const parcel::assets::JsonValue* x = row.Find("x");
                        const parcel::assets::JsonValue* y = row.Find("y");
                        const parcel::assets::JsonValue* z = row.Find("z");
                        if (idX == nullptr || idY == nullptr || idZ == nullptr ||
                            !idX->IsString() || !idY->IsString() || !idZ->IsString() ||
                            x == nullptr || y == nullptr || z == nullptr || !x->IsString() ||
                            !y->IsString() || !z->IsString()) {
                            ImGui::TextUnformatted(tr("(invalid vec3 row)"));
                        } else {
                            ui.syncModelValue(idX->string_value, x->string_value);
                            ui.syncModelValue(idY->string_value, y->string_value);
                            ui.syncModelValue(idZ->string_value, z->string_value);
                            ImGui::TextUnformatted(tr(label->string_value.c_str()));
                            ImGui::SameLine();
                            editorInputText(ui, idX->string_value, 60.0F);
                            ImGui::SameLine();
                            editorInputText(ui, idY->string_value, 60.0F);
                            ImGui::SameLine();
                            editorInputText(ui, idZ->string_value, 60.0F);
                        }
                    } else if (kind != nullptr && kind->IsString() &&
                               kind->string_value == "select" && id != nullptr && id->IsString() &&
                               label != nullptr && label->IsString()) {
                        const parcel::assets::JsonValue* value = row.Find("value");
                        const parcel::assets::JsonValue* options = row.Find("options");
                        if (value != nullptr && value->IsString()) {
                            ui.syncModelValue(id->string_value, value->string_value);
                        }
                        const std::string current = ui.value(id->string_value);
                        if (!label->string_value.empty()) {
                            ImGui::TextUnformatted(tr(label->string_value.c_str()));
                            ImGui::SameLine();
                        }
                        ImGui::SetNextItemWidth(180.0F);
                        if (ImGui::BeginCombo("##select", tr(current.c_str()))) {
                            if (options != nullptr && options->IsArray()) {
                                for (const parcel::assets::JsonValue& option :
                                     options->array_value) {
                                    if (!option.IsString()) {
                                        continue;
                                    }
                                    const bool selected = option.string_value == current;
                                    const std::string optionLabel = tr(option.string_value.c_str());
                                    if (ImGui::Selectable(optionLabel.c_str(), selected)) {
                                        ui.setValue(id->string_value, option.string_value);
                                    }
                                    if (selected) {
                                        ImGui::SetItemDefaultFocus();
                                    }
                                }
                            }
                            ImGui::EndCombo();
                        }
                    } else if (kind != nullptr && kind->IsString() &&
                               kind->string_value == "entity" && id != nullptr && id->IsString() &&
                               label != nullptr && label->IsString()) {
                        if (const parcel::assets::JsonValue* value = row.Find("value");
                            value != nullptr && value->IsString()) {
                            ui.syncModelValue(id->string_value, value->string_value);
                        }
                        const std::string current = ui.value(id->string_value);
                        std::uint64_t currentId = 0;
                        if (!current.empty()) {
                            const auto [end, error] = std::from_chars(
                                current.data(), current.data() + current.size(), currentId);
                            if (error != std::errc{} || end != current.data() + current.size()) {
                                currentId = 0;
                            }
                        }
                        const std::vector<hbn::editor::EditorHierarchyItem> items =
                            hierarchy.items();
                        std::string preview = "(none)";
                        if (currentId != 0) {
                            const auto found = std::find_if(items.begin(), items.end(),
                                                            [currentId](const auto& item) {
                                                                return item.id.value == currentId;
                                                            });
                            preview = found != items.end() ? found->name + " [" + current + "]"
                                                           : "missing [" + current + "]";
                        }
                        if (!label->string_value.empty()) {
                            ImGui::TextUnformatted(tr(label->string_value.c_str()));
                            ImGui::SameLine();
                        }
                        ImGui::SetNextItemWidth(220.0F);
                        if (ImGui::BeginCombo("##entity",
                                              currentId == 0 ? tr("(none)") : preview.c_str())) {
                            if (ImGui::Selectable(tr("(none)"), currentId == 0)) {
                                ui.setValue(id->string_value, "0");
                            }
                            for (const hbn::editor::EditorHierarchyItem& item : items) {
                                const std::string itemId = std::to_string(item.id.value);
                                const std::string itemLabel =
                                    std::string(static_cast<std::size_t>(item.depth) * 2, ' ') +
                                    item.name + " [" + itemId + "]";
                                const bool selected = item.id.value == currentId;
                                if (ImGui::Selectable(itemLabel.c_str(), selected)) {
                                    ui.setValue(id->string_value, itemId);
                                }
                                if (selected) {
                                    ImGui::SetItemDefaultFocus();
                                }
                            }
                            ImGui::EndCombo();
                        }
                    } else if (kind != nullptr && kind->IsString() &&
                               kind->string_value == "asset" && id != nullptr && id->IsString() &&
                               label != nullptr && label->IsString()) {
                        const parcel::assets::JsonValue* value = row.Find("value");
                        const parcel::assets::JsonValue* assetType = row.Find("assetType");
                        if (value != nullptr && value->IsString()) {
                            ui.syncModelValue(id->string_value, value->string_value);
                        }
                        if (!label->string_value.empty()) {
                            ImGui::TextUnformatted(tr(label->string_value.c_str()));
                            ImGui::SameLine();
                        }
                        editorInputText(ui, id->string_value, 170.0F);
                        ImGui::SameLine();
                        if (ImGui::Button(tr("Pick..."))) {
                            ImGui::OpenPopup("##asset-picker");
                        }
                        if (ImGui::BeginPopup("##asset-picker")) {
                            static char assetFilter[128]{};
                            if (ImGui::IsWindowAppearing()) {
                                assetFilter[0] = '\0';
                                ImGui::SetKeyboardFocusHere();
                            }
                            ImGui::SetNextItemWidth(-1.0F);
                            ImGui::InputTextWithHint("##asset-picker-filter", tr("Search assets"),
                                                     assetFilter, sizeof(assetFilter));
                            const std::string_view query(assetFilter);
                            const std::string wantedType =
                                assetType != nullptr && assetType->IsString()
                                    ? assetType->string_value
                                    : std::string{};
                            const std::vector<hbn::editor::EditorAssetView> assets =
                                assetBrowser.items();
                            int shown = 0;
                            for (const hbn::editor::EditorAssetView& asset : assets) {
                                if (!wantedType.empty() && asset.type != wantedType) {
                                    continue;
                                }
                                if (!containsNoCase(asset.address, query) &&
                                    !containsNoCase(asset.path, query) &&
                                    !containsNoCase(asset.type, query)) {
                                    continue;
                                }
                                if (shown >= 96) {
                                    ImGui::TextDisabled(tr("... more assets hidden"));
                                    break;
                                }
                                ++shown;
                                if (ImGui::Selectable(asset.address.c_str())) {
                                    ui.setValue(id->string_value, asset.guid.toHex());
                                    ImGui::CloseCurrentPopup();
                                }
                            }
                            if (shown == 0) {
                                ImGui::TextDisabled(tr("No matching assets"));
                            }
                            ImGui::EndPopup();
                        }
                    } else if (text != nullptr && text->IsString()) {
                        ImGui::TextWrapped("%s", tr(text->string_value.c_str()));
                    }
                    ImGui::PopID();
                }
            }
        }
        ImGui::PopID();
    }
}

template <typename T> bool entityHasComponent(hbn::World& world, const entt::entity entity) {
    return entity != entt::null && world.registry().try_get<T>(entity) != nullptr;
}

struct ComponentProbe {
    const char* type;
    const char* label;
    bool (*has)(hbn::World&, entt::entity);
};

const ComponentProbe kComponentProbes[] = {
    {"Camera", "Camera", &entityHasComponent<hbn::Camera>},
    {"Light", "Light", &entityHasComponent<hbn::Light>},
    {"MeshRenderer", "MeshRenderer", &entityHasComponent<hbn::MeshRenderer>},
    {"SpriteRenderer", "SpriteRenderer", &entityHasComponent<hbn::SpriteRenderer>},
    {"SpriteMask", "SpriteMask", &entityHasComponent<hbn::SpriteMask>},
    {"PlanarLight", "Planar Light", &entityHasComponent<hbn::PlanarLight>},
    {"PlanarShadowCaster", "Planar Shadow Caster", &entityHasComponent<hbn::PlanarShadowCaster>},
    {"PlanarLightSettings", "Planar Light Settings", &entityHasComponent<hbn::PlanarLightSettings>},
    {"Script", "Script", &entityHasComponent<hbn::Script>},
    {"AudioSource", "AudioSource", &entityHasComponent<hbn::AudioSource>},
    {"VideoPlayer", "VideoPlayer", &entityHasComponent<hbn::VideoPlayer>},
    {"AudioListener", "AudioListener", &entityHasComponent<hbn::AudioListener>},
    {"AudioReverbZone", "AudioReverbZone", &entityHasComponent<hbn::AudioReverbZone>},
    {"Decal", "Decal", &entityHasComponent<hbn::Decal>},
    {"ReflectionProbe", "ReflectionProbe", &entityHasComponent<hbn::ReflectionProbe>},
    {"LocalFogVolume", "LocalFog", &entityHasComponent<hbn::LocalFogVolume>},
    {"RigidBody", "RigidBody", &entityHasComponent<hbn::RigidBody>},
    {"Collider", "Collider", &entityHasComponent<hbn::Collider>},
    {"CompoundCollider", "CompoundCollider", &entityHasComponent<hbn::CompoundCollider>},
    {"CharacterController", "CharacterController", &entityHasComponent<hbn::CharacterController>},
    {"NavAgent", "NavAgent", &entityHasComponent<hbn::NavAgent>},
    {"NavMeshVolume", "NavMeshVolume", &entityHasComponent<hbn::NavMeshVolume>},
    {"BehaviorTreeAgent", "BehaviorTree", &entityHasComponent<hbn::BehaviorTreeAgent>},
    {"Joint", "Joint", &entityHasComponent<hbn::Joint>},
    {"RigidBody2D", "RigidBody2D", &entityHasComponent<hbn::RigidBody2D>},
    {"Collider2D", "Collider2D", &entityHasComponent<hbn::Collider2D>},
    {"Joint2D", "Joint2D", &entityHasComponent<hbn::Joint2D>},
    {"WheeledVehicle2D", "WheeledVehicle2D", &entityHasComponent<hbn::WheeledVehicle2D>},
    {"WheeledVehicle", "WheeledVehicle", &entityHasComponent<hbn::WheeledVehicle>},
    {"Ragdoll", "Ragdoll", &entityHasComponent<hbn::Ragdoll>},
    {"AnimationPlayer", "Animation", &entityHasComponent<hbn::AnimationPlayer>},
    {"AnimationBlendTree", "BlendTree", &entityHasComponent<hbn::AnimationBlendTree>},
    {"AnimationLOD", "AnimationLOD", &entityHasComponent<hbn::AnimationLOD>},
    {"AnimationRig", "AnimationRig", &entityHasComponent<hbn::AnimationRig>},
    {"AnimationFootIK", "FootIK", &entityHasComponent<hbn::AnimationFootIK>},
    {"AnimationHandIK", "HandIK", &entityHasComponent<hbn::AnimationHandIK>},
    {"AnimationLookAtIK", "LookAtIK", &entityHasComponent<hbn::AnimationLookAtIK>},
    {"MorphWeights", "Morph", &entityHasComponent<hbn::MorphWeights>},
#if defined(HBN_HAS_VFX)
    {"VfxEmitter", "VfxEmitter", &entityHasComponent<hbn::vfx::VfxEmitter>},
#endif
};

struct Options {
    int width = 1100;
    int height = 720;
    int frames = 0;
    std::string projectFile;
    std::string scriptProject;
    std::string scriptOutput;
    std::string runtimeConfig;
    std::string bootstrap;
    std::string scriptAssembly;
    std::string scriptClass;
    std::string sceneFile;
    std::string worldFile;
    std::string packager;
    std::string gameExe;
    std::string assetsRoot;
    std::string sourceRoot;
    std::string localizationRoot;
    std::string langPackTool;
    std::string languageOutput;
    std::string package = "hbn_sample";
    std::string packageVersion = "1.0.0";
    std::string packageOutput;
    std::string spriteEditorScreenshot;
    std::string spriteEditorSheet;
    std::string timelineEditorScreenshot;
    std::string timelineEditorAsset;
    bool timelineEditorPreview = false;
    std::string animatorEditorAsset;
    std::string animatorEditorScreenshot;
    std::string clipEditorAsset;
    std::string clipEditorScreenshot;
    bool clipEditorDemo = false;
    std::string avatarMaskEditorAsset;
    std::string avatarMaskEditorScreenshot;
    std::string vfxEditorAsset;
    bool vfxEditorViewportPreview = false;
    bool vfxEditorViewportIsolate = false;
    std::string editorUiAssembly;
    std::string editorUiHostAssembly;
    std::string editorUiRuntimeConfig;
    std::string editorLanguage;
    std::string editorL10nPath;
    std::string editorFont;
    std::vector<std::string> pluginPaths;
    std::string pluginManifest;
    std::vector<std::string> sandboxPluginPaths;
    std::vector<std::string> sandboxPluginRoots;
    std::vector<std::string> sandboxAssetRoots;
    std::vector<hbn::platform::ChildProcessNetworkCapability> sandboxNetworkCapabilities;
    std::string sandboxHostPath;
    bool sandboxAppContainer = false;
    std::string navMeshFile;
    bool pluginsEnabled = true;
    bool pieOnStart = false;
    int pieCycles = 0;
    int expectAiTrees = -1;
    bool saveSceneOnExit = false;
    bool scriptWatch = false;
    bool spriteEditorDemo = false;
};

bool parseOptions(int argc, char** argv, Options& options) {
    for (int index = 1; index < argc; ++index) {
        const std::string_view argument(argv[index]);
        if (argument == "--project") {
            if (index + 1 >= argc || argv[index + 1] == nullptr || argv[index + 1][0] == '\0') {
                std::fprintf(stderr, "--project requires a directory or hobi.project.json path\n");
                return false;
            }
            options.projectFile = std::string(argv[++index]);
        } else if (argument.starts_with("--project=")) {
            options.projectFile = std::string(argument.substr(10));
        } else if (argument.starts_with("--script-project=")) {
            options.scriptProject = std::string(argument.substr(17));
        } else if (argument.starts_with("--script-output-dir=")) {
            options.scriptOutput = std::string(argument.substr(20));
        } else if (argument.starts_with("--script-runtime-config=")) {
            options.runtimeConfig = std::string(argument.substr(24));
        } else if (argument.starts_with("--script-bootstrap=")) {
            options.bootstrap = std::string(argument.substr(19));
        } else if (argument.starts_with("--script-assembly=")) {
            options.scriptAssembly = std::string(argument.substr(18));
        } else if (argument.starts_with("--script-class=")) {
            options.scriptClass = std::string(argument.substr(15));
        } else if (argument.starts_with("--scene-file=")) {
            options.sceneFile = std::string(argument.substr(13));
        } else if (argument.starts_with("--navmesh=")) {
            options.navMeshFile = std::string(argument.substr(10));
        } else if (argument.starts_with("--world-file=")) {
            options.worldFile = std::string(argument.substr(13));
        } else if (argument.starts_with("--packager=")) {
            options.packager = std::string(argument.substr(11));
        } else if (argument.starts_with("--game-exe=")) {
            options.gameExe = std::string(argument.substr(11));
        } else if (argument.starts_with("--assets-root=")) {
            options.assetsRoot = std::string(argument.substr(14));
        } else if (argument.starts_with("--source-root=")) {
            options.sourceRoot = std::string(argument.substr(14));
        } else if (argument.starts_with("--localization-root=")) {
            options.localizationRoot = std::string(argument.substr(20));
        } else if (argument.starts_with("--lang-pack=")) {
            options.langPackTool = std::string(argument.substr(12));
        } else if (argument.starts_with("--language-output=")) {
            options.languageOutput = std::string(argument.substr(18));
        } else if (argument.starts_with("--editor-ui-assembly=")) {
            options.editorUiAssembly = std::string(argument.substr(21));
        } else if (argument.starts_with("--editor-ui-host-assembly=")) {
            options.editorUiHostAssembly = std::string(argument.substr(26));
        } else if (argument.starts_with("--editor-ui-runtime-config=")) {
            options.editorUiRuntimeConfig = std::string(argument.substr(27));
        } else if (argument.starts_with("--editor-language=")) {
            options.editorLanguage = std::string(argument.substr(18));
        } else if (argument.starts_with("--editor-l10n=")) {
            options.editorL10nPath = std::string(argument.substr(14));
        } else if (argument.starts_with("--editor-font=")) {
            options.editorFont = std::string(argument.substr(14));
        } else if (argument.starts_with("--plugin=")) {
            options.pluginPaths.emplace_back(argument.substr(9));
        } else if (argument.starts_with("--plugin-manifest=")) {
            options.pluginManifest = std::string(argument.substr(18));
        } else if (argument.starts_with("--sandbox-plugin=")) {
            options.sandboxPluginPaths.emplace_back(argument.substr(17));
        } else if (argument.starts_with("--sandbox-plugin-root=")) {
            options.sandboxPluginRoots.emplace_back(argument.substr(22));
        } else if (argument.starts_with("--sandbox-asset-root=")) {
            options.sandboxAssetRoots.emplace_back(argument.substr(21));
        } else if (argument.starts_with("--sandbox-host=")) {
            options.sandboxHostPath = std::string(argument.substr(15));
        } else if (argument.starts_with("--sandbox-network=")) {
            const std::optional<hbn::platform::ChildProcessNetworkCapability> capability =
                hbn::platform::parseChildProcessNetworkCapability(argument.substr(18));
            if (!capability.has_value()) {
                std::fprintf(stderr, "unknown sandbox network capability: %s\n",
                             std::string(argument.substr(18)).c_str());
                return false;
            }
            options.sandboxNetworkCapabilities.push_back(*capability);
        } else if (argument == "--sandbox-appcontainer") {
            options.sandboxAppContainer = true;
        } else if (argument == "--no-plugins") {
            options.pluginsEnabled = false;
        } else if (argument.starts_with("--sprite-editor-screenshot=")) {
            options.spriteEditorScreenshot = std::string(argument.substr(27));
        } else if (argument.starts_with("--sprite-editor-sheet=")) {
            options.spriteEditorSheet = std::string(argument.substr(22));
        } else if (argument == "--sprite-editor-demo") {
            options.spriteEditorDemo = true;
        } else if (argument.starts_with("--timeline-editor-screenshot=")) {
            options.timelineEditorScreenshot = std::string(argument.substr(29));
        } else if (argument.starts_with("--timeline-editor-asset=")) {
            options.timelineEditorAsset = std::string(argument.substr(24));
        } else if (argument == "--timeline-editor-preview") {
            options.timelineEditorPreview = true;
        } else if (argument.starts_with("--animator-editor-asset=")) {
            options.animatorEditorAsset = std::string(argument.substr(24));
        } else if (argument.starts_with("--animator-editor-screenshot=")) {
            options.animatorEditorScreenshot = std::string(argument.substr(29));
        } else if (argument.starts_with("--clip-editor-asset=")) {
            options.clipEditorAsset = std::string(argument.substr(20));
        } else if (argument.starts_with("--clip-editor-screenshot=")) {
            options.clipEditorScreenshot = std::string(argument.substr(25));
        } else if (argument == "--clip-editor-demo") {
            options.clipEditorDemo = true;
        } else if (argument.starts_with("--avatar-mask-editor-asset=")) {
            options.avatarMaskEditorAsset = std::string(argument.substr(27));
        } else if (argument.starts_with("--avatar-mask-editor-screenshot=")) {
            options.avatarMaskEditorScreenshot = std::string(argument.substr(32));
        } else if (argument.starts_with("--vfx-editor-asset=")) {
            options.vfxEditorAsset = std::string(argument.substr(19));
        } else if (argument == "--vfx-editor-viewport-preview") {
            options.vfxEditorViewportPreview = true;
        } else if (argument == "--vfx-editor-viewport-isolate") {
            options.vfxEditorViewportIsolate = true;
        } else if (argument.starts_with("--package=")) {
            options.package = std::string(argument.substr(10));
        } else if (argument.starts_with("--package-version=")) {
            options.packageVersion = std::string(argument.substr(18));
        } else if (argument.starts_with("--package-output=")) {
            options.packageOutput = std::string(argument.substr(17));
        } else if (argument == "--pie") {
            options.pieOnStart = true;
        } else if (argument.starts_with("--pie-cycles=")) {
            options.pieCycles = std::max(std::atoi(argument.substr(13).data()), 0);
        } else if (argument.starts_with("--expect-ai-trees=")) {
            options.expectAiTrees = std::atoi(argument.substr(18).data());
        } else if (argument == "--save-scene") {
            options.saveSceneOnExit = true;
        } else if (argument == "--script-watch") {
            options.scriptWatch = true;
        } else if (argument.starts_with("--frames=")) {
            options.frames = std::max(std::atoi(argument.substr(9).data()), 0);
        } else if (argument.starts_with("--width=")) {
            options.width = std::max(std::atoi(argument.substr(8).data()), 320);
        } else if (argument.starts_with("--height=")) {
            options.height = std::max(std::atoi(argument.substr(9).data()), 240);
        } else {
            std::fprintf(stderr, "unknown editor argument: %s\n", argv[index]);
            return false;
        }
    }
    if (!options.sandboxPluginPaths.empty() && !options.pluginsEnabled) {
        std::fprintf(stderr, "--sandbox-plugin cannot be combined with --no-plugins\n");
        return false;
    }
    if (!options.sandboxPluginRoots.empty() && options.sandboxPluginPaths.empty()) {
        std::fprintf(stderr, "--sandbox-plugin-root requires --sandbox-plugin\n");
        return false;
    }
    if (!options.sandboxNetworkCapabilities.empty() && !options.sandboxAppContainer) {
        std::fprintf(stderr, "--sandbox-network requires --sandbox-appcontainer\n");
        return false;
    }
    return true;
}

bool editorLanguageUsesCjk(std::string_view language) {
    return language.size() >= 2 && (language[0] == 'z' || language[0] == 'Z') &&
           (language[1] == 'h' || language[1] == 'H');
}

std::filesystem::path editorExecutableDirectory(const char* argv0) {
    std::error_code error;
    std::filesystem::path directory = std::filesystem::current_path(error);
    if (error) {
        directory.clear();
    }
    const std::filesystem::path executable = std::filesystem::absolute(argv0, error);
    if (!error) {
        directory = executable.parent_path();
    }
    return directory;
}

std::string findEditorCjkFont(const Options& options, std::string_view executableDirectory) {
    std::vector<std::filesystem::path> candidates;
    if (!options.editorFont.empty()) {
        candidates.emplace_back(options.editorFont);
    }

    const char* builtInFonts[] = {
        "NotoSansSC-Regular.otf",  "NotoSansSC-Regular.ttf",      "NotoSansCJKsc-Regular.otf",
        "NotoSansCJK-Regular.ttc", "SourceHanSansSC-Regular.otf",
    };
    const std::filesystem::path executableFonts =
        std::filesystem::path(std::string(executableDirectory)) / "fonts";
    for (const char* name : builtInFonts) {
        candidates.push_back(executableFonts / name);
    }
    std::error_code workingError;
    const std::filesystem::path workingFonts =
        std::filesystem::current_path(workingError) / "editor" / "fonts";
    if (!workingError) {
        for (const char* name : builtInFonts) {
            candidates.push_back(workingFonts / name);
        }
    }

    const std::string systemFont = hbn::platform::systemCjkFontPath();
    if (!systemFont.empty()) {
        candidates.emplace_back(systemFont);
    }

    for (const std::filesystem::path& candidate : candidates) {
        std::error_code error;
        if (std::filesystem::is_regular_file(candidate, error) && !error) {
            return candidate.string();
        }
    }
    return {};
}

bool applyEditorFont(std::string_view fontPath, std::string* error) {
    if (fontPath.empty()) {
        if (error != nullptr) {
            *error = "editor CJK font path is empty";
        }
        return false;
    }
    if (ImGui::GetCurrentContext() == nullptr) {
        if (error != nullptr) {
            *error = "ImGui context is not initialized";
        }
        return false;
    }

    ImGuiIO& io = ImGui::GetIO();
    if (io.Fonts == nullptr) {
        if (error != nullptr) {
            *error = "ImGui font atlas is not initialized";
        }
        return false;
    }
    const std::string path(fontPath);
    ImFont* font = io.Fonts->AddFontFromFileTTF(path.c_str(), 16.0F, nullptr,
                                                io.Fonts->GetGlyphRangesChineseSimplifiedCommon());
    if (font == nullptr) {
        if (error != nullptr) {
            *error = "could not load editor font: " + path;
        }
        return false;
    }
    io.FontDefault = font;
    return true;
}

std::vector<std::byte> readScriptAssembly(const std::string& path, std::string* error) {
    std::ifstream input(path, std::ios::binary);
    if (!input) {
        if (error != nullptr) {
            *error = "could not read script assembly: " + path;
        }
        return {};
    }
    std::vector<char> chars;
    chars.assign(std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>());
    std::vector<std::byte> bytes(chars.size());
    for (std::size_t index = 0; index < chars.size(); ++index) {
        bytes[index] = static_cast<std::byte>(chars[index]);
    }
    return bytes;
}
float dot3(const hbn::Vec3& left, const hbn::Vec3& right) {
    return left.x * right.x + left.y * right.y + left.z * right.z;
}

hbn::Vec3 cross3(const hbn::Vec3& left, const hbn::Vec3& right) {
    return {left.y * right.z - left.z * right.y, left.z * right.x - left.x * right.z,
            left.x * right.y - left.y * right.x};
}

hbn::Vec3 normalize3(const hbn::Vec3& value) {
    const float length = std::sqrt(dot3(value, value));
    if (!(length > 1.0e-6F)) {
        return {0.0F, 0.0F, 0.0F};
    }
    return {value.x / length, value.y / length, value.z / length};
}
hbg::Mat4 editorGizmoMatrix(const hbn::Vec3 origin, const hbn::Vec3 direction) {
    constexpr float halfLength = 0.70F;
    constexpr float halfThickness = 0.10F;
    hbn::Vec3 axis = normalize3(direction);
    if (axis.x == 0.0F && axis.y == 0.0F && axis.z == 0.0F) {
        axis = {1.0F, 0.0F, 0.0F};
    }
    const hbn::Vec3 up =
        std::abs(axis.y) > 0.9F ? hbn::Vec3{1.0F, 0.0F, 0.0F} : hbn::Vec3{0.0F, 1.0F, 0.0F};
    const hbn::Vec3 side = normalize3(cross3(up, axis));
    const hbn::Vec3 other = cross3(axis, side);
    hbg::Mat4 matrix = hbg::Mat4::identity();
    matrix.values[0] = axis.x * (halfLength * 2.0F);
    matrix.values[1] = axis.y * (halfLength * 2.0F);
    matrix.values[2] = axis.z * (halfLength * 2.0F);
    matrix.values[4] = side.x * (halfThickness * 2.0F);
    matrix.values[5] = side.y * (halfThickness * 2.0F);
    matrix.values[6] = side.z * (halfThickness * 2.0F);
    matrix.values[8] = other.x * (halfThickness * 2.0F);
    matrix.values[9] = other.y * (halfThickness * 2.0F);
    matrix.values[10] = other.z * (halfThickness * 2.0F);
    matrix.values[12] = origin.x + axis.x * halfLength;
    matrix.values[13] = origin.y + axis.y * halfLength;
    matrix.values[14] = origin.z + axis.z * halfLength;
    return matrix;
}

hbg::Bounds editorGizmoBounds(const hbn::Vec3 origin, const hbn::Vec3 direction) {
    const hbg::Bounds unitCube{hbg::Vec3(-0.5F, -0.5F, -0.5F), hbg::Vec3(0.5F, 0.5F, 0.5F)};
    return hbg::transformBounds(editorGizmoMatrix(origin, direction), unitCube);
}

hbg::Mat4 editorJointMatrix(const hbn::Vec3 start, const hbn::Vec3 end,
                            const float thickness = 0.035F) {
    const hbn::Vec3 delta{end.x - start.x, end.y - start.y, end.z - start.z};
    const float length = std::sqrt(dot3(delta, delta));
    const hbn::Vec3 axis = length > 1.0e-6F ? normalize3(delta) : hbn::Vec3{1.0F, 0.0F, 0.0F};
    const hbn::Vec3 up =
        std::abs(axis.y) > 0.9F ? hbn::Vec3{1.0F, 0.0F, 0.0F} : hbn::Vec3{0.0F, 1.0F, 0.0F};
    const hbn::Vec3 side = normalize3(cross3(up, axis));
    const hbn::Vec3 other = cross3(axis, side);
    hbg::Mat4 matrix = hbg::Mat4::identity();
    matrix.values[0] = axis.x * length;
    matrix.values[1] = axis.y * length;
    matrix.values[2] = axis.z * length;
    matrix.values[4] = side.x * thickness;
    matrix.values[5] = side.y * thickness;
    matrix.values[6] = side.z * thickness;
    matrix.values[8] = other.x * thickness;
    matrix.values[9] = other.y * thickness;
    matrix.values[10] = other.z * thickness;
    matrix.values[12] = (start.x + end.x) * 0.5F;
    matrix.values[13] = (start.y + end.y) * 0.5F;
    matrix.values[14] = (start.z + end.z) * 0.5F;
    return matrix;
}
hbg::Mat4 editorPointMatrix(const hbn::Vec3 position, const float size = 0.06F) {
    hbg::Mat4 matrix = hbg::Mat4::identity();
    matrix.values[0] = size;
    matrix.values[5] = size;
    matrix.values[10] = size;
    matrix.values[12] = position.x;
    matrix.values[13] = position.y;
    matrix.values[14] = position.z;
    return matrix;
}

hbg::Mat4 editorLocalMatrix(const hbn::LocalTransform& transform) {
    hbn::Quat rotation = transform.rotation;
    const float lengthSquared = rotation.x * rotation.x + rotation.y * rotation.y +
                                rotation.z * rotation.z + rotation.w * rotation.w;
    if (lengthSquared > 1.0e-12F) {
        const float inverseLength = 1.0F / std::sqrt(lengthSquared);
        rotation.x *= inverseLength;
        rotation.y *= inverseLength;
        rotation.z *= inverseLength;
        rotation.w *= inverseLength;
    } else {
        rotation = hbn::Quat::identity();
    }
    const float x = rotation.x;
    const float y = rotation.y;
    const float z = rotation.z;
    const float w = rotation.w;
    const float xx = x * x;
    const float yy = y * y;
    const float zz = z * z;
    const float xy = x * y;
    const float xz = x * z;
    const float yz = y * z;
    const float xw = x * w;
    const float yw = y * w;
    const float zw = z * w;
    hbg::Mat4 matrix = hbg::Mat4::identity();
    matrix.values[0] = (1.0F - 2.0F * (yy + zz)) * transform.scale.x;
    matrix.values[1] = (2.0F * (xy + zw)) * transform.scale.x;
    matrix.values[2] = (2.0F * (xz - yw)) * transform.scale.x;
    matrix.values[4] = (2.0F * (xy - zw)) * transform.scale.y;
    matrix.values[5] = (1.0F - 2.0F * (xx + zz)) * transform.scale.y;
    matrix.values[6] = (2.0F * (yz + xw)) * transform.scale.y;
    matrix.values[8] = (2.0F * (xz + yw)) * transform.scale.z;
    matrix.values[9] = (2.0F * (yz - xw)) * transform.scale.z;
    matrix.values[10] = (1.0F - 2.0F * (xx + yy)) * transform.scale.z;
    matrix.values[12] = transform.position.x;
    matrix.values[13] = transform.position.y;
    matrix.values[14] = transform.position.z;
    return matrix;
}

hbg::Mat4 editorEntityWorldMatrix(hbn::World& world, const entt::entity entity) {
    std::unordered_set<entt::entity> visiting;
    std::function<hbg::Mat4(entt::entity)> build = [&](const entt::entity current) {
        if (current == entt::null || !world.registry().valid(current) ||
            !visiting.insert(current).second) {
            return hbg::Mat4::identity();
        }
        hbg::Mat4 result = hbg::Mat4::identity();
        if (const auto* transform = world.registry().try_get<hbn::LocalTransform>(current)) {
            result = editorLocalMatrix(*transform);
        }
        if (const auto* parent = world.registry().try_get<hbn::Parent>(current)) {
            if (parent->value != entt::null) {
                result = build(parent->value) * result;
            }
        }
        visiting.erase(current);
        return result;
    };
    return build(entity);
}

void appendEditorSelectionBounds(hbg::render::RenderScene& scene,
                                 std::vector<hbg::render::RenderObject>& objects,
                                 const hbg::Bounds& bounds) {
    if (!bounds.valid() || scene.meshes.size() <= 1) {
        return;
    }
    const hbg::Vec3 extent{bounds.max.x - bounds.min.x, bounds.max.y - bounds.min.y,
                           bounds.max.z - bounds.min.z};
    const float largest = std::max(extent.x, std::max(extent.y, extent.z));
    const float thickness = std::max(largest * 0.01F, 0.01F);
    const hbg::Vec3 center{(bounds.min.x + bounds.max.x) * 0.5F,
                           (bounds.min.y + bounds.max.y) * 0.5F,
                           (bounds.min.z + bounds.max.z) * 0.5F};
    const auto add = [&](const hbg::Vec3 position, const hbg::Vec3 scale) {
        hbg::Mat4 matrix = hbg::Mat4::identity();
        matrix.values[0] = scale.x;
        matrix.values[5] = scale.y;
        matrix.values[10] = scale.z;
        matrix.values[12] = position.x;
        matrix.values[13] = position.y;
        matrix.values[14] = position.z;
        hbg::render::RenderObject object;
        object.name = "selection-bounds";
        object.meshIndex = 1;
        object.world = matrix;
        object.prevWorld = matrix;
        object.worldBounds = hbg::transformBounds(matrix, scene.meshes[1].bounds);
        object.shadowCastingMode = hbg::render::ShadowCastingMode::Off;
        objects.push_back(std::move(object));
    };
    for (const float x : {bounds.min.x, bounds.max.x}) {
        for (const float y : {bounds.min.y, bounds.max.y}) {
            add({x, y, center.z}, {thickness, thickness, extent.z});
        }
    }
    for (const float x : {bounds.min.x, bounds.max.x}) {
        for (const float z : {bounds.min.z, bounds.max.z}) {
            add({x, center.y, z}, {thickness, extent.y, thickness});
        }
    }
    for (const float y : {bounds.min.y, bounds.max.y}) {
        for (const float z : {bounds.min.z, bounds.max.z}) {
            add({center.x, y, z}, {extent.x, thickness, thickness});
        }
    }
}

void appendEditorWorldAxes(hbn::render::DebugDraw& debugDraw) {
    constexpr float kAxisLength = 1.5F;
    const hbn::Vec3 origin{};
    debugDraw.line(origin, {kAxisLength, 0.0F, 0.0F}, {0.95F, 0.20F, 0.20F, 1.0F}, 0.0F, false);
    debugDraw.line(origin, {0.0F, kAxisLength, 0.0F}, {0.30F, 0.90F, 0.30F, 1.0F}, 0.0F, false);
    debugDraw.line(origin, {0.0F, 0.0F, kAxisLength}, {0.25F, 0.45F, 1.0F, 1.0F}, 0.0F, false);
}

void appendEditorBounds(hbn::render::DebugDraw& debugDraw, const hbg::Bounds& bounds) {
    if (!bounds.valid()) {
        return;
    }
    hbg::Mat4 transform = hbg::Mat4::identity();
    transform.values[12] = (bounds.min.x + bounds.max.x) * 0.5F;
    transform.values[13] = (bounds.min.y + bounds.max.y) * 0.5F;
    transform.values[14] = (bounds.min.z + bounds.max.z) * 0.5F;
    const hbn::Vec3 halfExtent{(bounds.max.x - bounds.min.x) * 0.5F,
                               (bounds.max.y - bounds.min.y) * 0.5F,
                               (bounds.max.z - bounds.min.z) * 0.5F};
    debugDraw.box(transform, halfExtent, {1.0F, 0.62F, 0.18F, 1.0F});
}

void appendEditorCameraFrustum(hbn::render::DebugDraw& debugDraw, const hbg::Mat4& world,
                               const hbn::Camera& camera) {
    const float nearClip = std::max(camera.nearClip, 0.01F);
    const float farClip = std::max(camera.farClip, nearClip + 0.01F);
    float nearHalfWidth = 0.0F;
    float nearHalfHeight = 0.0F;
    float farHalfWidth = 0.0F;
    float farHalfHeight = 0.0F;
    if (camera.projection == hbn::CameraProjection::Perspective) {
        const float tangent = std::tan(std::max(camera.yfov, 0.01F) * 0.5F);
        nearHalfHeight = tangent * nearClip;
        nearHalfWidth = nearHalfHeight * camera.aspect;
        farHalfHeight = tangent * farClip;
        farHalfWidth = farHalfHeight * camera.aspect;
    } else {
        nearHalfWidth = camera.xmag;
        nearHalfHeight = camera.ymag;
        farHalfWidth = camera.xmag;
        farHalfHeight = camera.ymag;
    }
    const hbn::Vec3 nearCorners[4] = {
        {-nearHalfWidth, -nearHalfHeight, -nearClip},
        {nearHalfWidth, -nearHalfHeight, -nearClip},
        {nearHalfWidth, nearHalfHeight, -nearClip},
        {-nearHalfWidth, nearHalfHeight, -nearClip},
    };
    const hbn::Vec3 farCorners[4] = {
        {-farHalfWidth, -farHalfHeight, -farClip},
        {farHalfWidth, -farHalfHeight, -farClip},
        {farHalfWidth, farHalfHeight, -farClip},
        {-farHalfWidth, farHalfHeight, -farClip},
    };
    const hbn::Vec4 color{1.0F, 0.85F, 0.20F, 0.85F};
    for (int index = 0; index < 4; ++index) {
        const int next = (index + 1) % 4;
        const hbn::Vec3 nearA = hbg::transformPoint(world, nearCorners[index]);
        const hbn::Vec3 nearB = hbg::transformPoint(world, nearCorners[next]);
        const hbn::Vec3 farA = hbg::transformPoint(world, farCorners[index]);
        const hbn::Vec3 farB = hbg::transformPoint(world, farCorners[next]);
        debugDraw.line(nearA, nearB, color, 0.0F, false);
        debugDraw.line(farA, farB, color, 0.0F, false);
        debugDraw.line(nearA, farA, color, 0.0F, false);
    }
}

void appendPlanarCircle(hbn::render::DebugDraw& debugDraw, const hbg::Mat4& world,
                        const float radius, const hbn::Vec4& color, const int segments = 48) {
    if (!(radius > 0.0F) || segments < 3) {
        return;
    }
    constexpr float kTwoPi = 6.28318530717958647692F;
    for (int index = 0; index < segments; ++index) {
        const float a = kTwoPi * static_cast<float>(index) / static_cast<float>(segments);
        const float b = kTwoPi * static_cast<float>(index + 1) / static_cast<float>(segments);
        const hbn::Vec3 from =
            hbg::transformPoint(world, hbg::Vec3{std::cos(a) * radius, std::sin(a) * radius, 0.0F});
        const hbn::Vec3 to =
            hbg::transformPoint(world, hbg::Vec3{std::cos(b) * radius, std::sin(b) * radius, 0.0F});
        debugDraw.line(from, to, color, 0.0F, false);
    }
}

void appendPlanarPath(hbn::render::DebugDraw& debugDraw, const hbg::Mat4& world,
                      const std::vector<hbn::Vec2>& path, const hbn::Vec4& color) {
    if (path.size() < 2) {
        return;
    }
    for (std::size_t index = 0; index < path.size(); ++index) {
        const hbn::Vec2& from = path[index];
        const hbn::Vec2& to = path[(index + 1) % path.size()];
        debugDraw.line(hbg::transformPoint(world, hbg::Vec3{from.x, from.y, 0.0F}),
                       hbg::transformPoint(world, hbg::Vec3{to.x, to.y, 0.0F}), color, 0.0F, false);
    }
}

void appendPlanarRect(hbn::render::DebugDraw& debugDraw, const hbg::Mat4& world,
                      const hbn::Vec2& size, const hbn::Vec4& color) {
    if (!(size.x > 0.0F) || !(size.y > 0.0F)) {
        return;
    }
    const std::vector<hbn::Vec2> path{{-size.x * 0.5F, -size.y * 0.5F},
                                      {size.x * 0.5F, -size.y * 0.5F},
                                      {size.x * 0.5F, size.y * 0.5F},
                                      {-size.x * 0.5F, size.y * 0.5F}};
    appendPlanarPath(debugDraw, world, path, color);
}

void appendEditorPlanarGizmos(hbn::render::DebugDraw& debugDraw, hbn::World& world) {
    constexpr float kDegreesToRadians = 0.01745329251994329577F;
    for (const entt::entity entity : world.registry().view<const hbn::PlanarLight>()) {
        const auto* light = world.registry().try_get<hbn::PlanarLight>(entity);
        if (light == nullptr || world.registry().try_get<hbn::LocalTransform>(entity) == nullptr) {
            continue;
        }
        const hbg::Mat4 matrix = editorEntityWorldMatrix(world, entity);
        const float alpha = light->enabled ? 0.75F : 0.3F;
        const hbn::Vec4 color{1.0F, 0.75F, 0.2F, alpha};
        if (light->shape == hbn::PlanarLightShape::Point) {
            appendPlanarCircle(debugDraw, matrix, light->pointOuterRadius, color);
            appendPlanarCircle(debugDraw, matrix, light->pointInnerRadius, color, 32);
            const float inner = light->pointInnerAngle * kDegreesToRadians;
            const float outer = light->pointOuterAngle * kDegreesToRadians;
            const hbn::Vec3 origin = hbg::transformPoint(matrix, hbg::Vec3{0.0F, 0.0F, 0.0F});
            debugDraw.line(origin,
                           hbg::transformPoint(
                               matrix, hbg::Vec3{std::cos(inner) * light->pointOuterRadius,
                                                 std::sin(inner) * light->pointOuterRadius, 0.0F}),
                           color, 0.0F, false);
            debugDraw.line(origin,
                           hbg::transformPoint(
                               matrix, hbg::Vec3{std::cos(outer) * light->pointOuterRadius,
                                                 std::sin(outer) * light->pointOuterRadius, 0.0F}),
                           color, 0.0F, false);
            if (outer - inner < 6.2831853F) {
                constexpr int kArcSegments = 24;
                for (int index = 0; index < kArcSegments; ++index) {
                    const float a = inner + (outer - inner) * static_cast<float>(index) /
                                                static_cast<float>(kArcSegments);
                    const float b = inner + (outer - inner) * static_cast<float>(index + 1) /
                                                static_cast<float>(kArcSegments);
                    debugDraw.line(
                        hbg::transformPoint(matrix,
                                            hbg::Vec3{std::cos(a) * light->pointOuterRadius,
                                                      std::sin(a) * light->pointOuterRadius, 0.0F}),
                        hbg::transformPoint(matrix,
                                            hbg::Vec3{std::cos(b) * light->pointOuterRadius,
                                                      std::sin(b) * light->pointOuterRadius, 0.0F}),
                        color, 0.0F, false);
                }
            }
        } else if (light->shape == hbn::PlanarLightShape::Freeform) {
            appendPlanarPath(debugDraw, matrix, light->shapePath, color);
        } else if (light->shape == hbn::PlanarLightShape::Sprite) {
            if (!light->shapePath.empty()) {
                appendPlanarPath(debugDraw, matrix, light->shapePath, color);
            } else if (const auto* renderer =
                           world.registry().try_get<hbn::SpriteRenderer>(entity)) {
                appendPlanarRect(debugDraw, matrix, renderer->size, color);
            }
        }
    }
    for (const entt::entity entity : world.registry().view<const hbn::PlanarShadowCaster>()) {
        const auto* caster = world.registry().try_get<hbn::PlanarShadowCaster>(entity);
        if (caster == nullptr || world.registry().try_get<hbn::LocalTransform>(entity) == nullptr) {
            continue;
        }
        const hbg::Mat4 matrix = editorEntityWorldMatrix(world, entity);
        const hbn::Vec4 color{0.35F, 0.75F, 1.0F, caster->enabled ? 0.8F : 0.3F};
        if (!caster->shapePath.empty()) {
            appendPlanarPath(debugDraw, matrix, caster->shapePath, color);
        } else if (const auto* renderer = world.registry().try_get<hbn::SpriteRenderer>(entity)) {
            appendPlanarRect(debugDraw, matrix, renderer->size, color);
        }
    }
}

std::vector<std::byte> readBinaryFile(const std::string& path, std::string* error) {
    std::ifstream input(path, std::ios::binary);
    if (!input) {
        if (error != nullptr) {
            *error = "could not read scene file: " + path;
        }
        return {};
    }
    std::vector<char> chars;
    chars.assign(std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>());
    std::vector<std::byte> bytes(chars.size());
    for (std::size_t index = 0; index < chars.size(); ++index) {
        bytes[index] = static_cast<std::byte>(chars[index]);
    }
    return bytes;
}

bool writeBinaryFile(const std::string& path, const std::vector<std::byte>& bytes,
                     std::string* error) {
    std::ofstream output(path, std::ios::binary | std::ios::trunc);
    if (!output) {
        if (error != nullptr) {
            *error = "could not write scene file: " + path;
        }
        return false;
    }
    output.write(reinterpret_cast<const char*>(bytes.data()),
                 static_cast<std::streamsize>(bytes.size()));
    if (!output) {
        if (error != nullptr) {
            *error = "failed writing scene file: " + path;
        }
        return false;
    }
    return true;
}
#if defined(HBN_EDITOR_HAS_STREAMING) && defined(HBN_EDITOR_HAS_NAV)
class PieNavCellProvider final : public hbn::streaming::ICellContentProvider {
  public:
    PieNavCellProvider(hbn::nav::NavMeshService& navMesh, std::string sceneRoot,
                       hbn::asset::AssetService* assets = nullptr)
        : navMesh_(navMesh), sceneRoot_(std::move(sceneRoot)), assets_(assets) {}

    void onCellActivating(hbn::World&, const hbn::streaming::CellDesc& cell,
                          hbn::CommandBuffer&) override {
        addCell(cell);
    }

    void onCellDeactivating(hbn::World&, const hbn::streaming::CellDesc& cell,
                            hbn::CommandBuffer&) override {
        removeCell(cell.slot);
    }

  private:
    struct TileKey {
        int x = 0;
        int y = 0;
        unsigned layer = 0;
    };

    static std::uint32_t readU32(const std::vector<std::byte>& bytes, const std::size_t offset) {
        if (offset + 4 > bytes.size()) {
            return 0;
        }
        return static_cast<std::uint32_t>(bytes[offset]) |
               (static_cast<std::uint32_t>(bytes[offset + 1]) << 8U) |
               (static_cast<std::uint32_t>(bytes[offset + 2]) << 16U) |
               (static_cast<std::uint32_t>(bytes[offset + 3]) << 24U);
    }

    void addCell(const hbn::streaming::CellDesc& cell) {
        if (cell.scene.empty()) {
            return;
        }
        removeCell(cell.slot);
        std::filesystem::path path(cell.scene);
        if (path.is_relative() && !sceneRoot_.empty()) {
            path = std::filesystem::path(sceneRoot_) / path;
        }
        path.replace_extension(".hbnnav");
        std::string error;
        std::vector<std::byte> bytes = readBinaryFile(path.string(), &error);
        if (bytes.size() < 64 && assets_ != nullptr) {
            std::filesystem::path address = cell.scene;
            address.replace_extension(".hbnnav");
            std::unique_ptr<hbn::asset::RawAssetReader> reader =
                assets_->openRaw(address.generic_string(), &error);
            if (reader != nullptr && reader->valid()) {
                constexpr std::uint64_t kMaxNavAssetBytes = 64ULL * 1024ULL * 1024ULL;
                const std::uint64_t size = reader->size();
                if (size > kMaxNavAssetBytes) {
                    return;
                }
                bytes.resize(static_cast<std::size_t>(size));
                if (!bytes.empty() &&
                    !reader->read(0, std::span<std::byte>(bytes.data(), bytes.size()), &error)) {
                    bytes.clear();
                }
            }
        }
        if (bytes.size() < 64) {
            return;
        }
        const std::uint32_t version = readU32(bytes, 8);
        const std::size_t tileOffset = version >= 2 ? 64 : 48;
        if (tileOffset + 12 > bytes.size()) {
            return;
        }
        const std::uint32_t tileX = readU32(bytes, tileOffset);
        const std::uint32_t tileY = readU32(bytes, tileOffset + 4);
        const std::uint32_t tileLayer = readU32(bytes, tileOffset + 8);
        if (!navMesh_.addTile(bytes, &error)) {
            std::fprintf(stderr, "PIE navmesh cell %u load failed: %s\n",
                         static_cast<unsigned>(cell.slot), error.c_str());
            return;
        }
        tiles_.insert_or_assign(cell.slot, TileKey{static_cast<int>(tileX), static_cast<int>(tileY),
                                                   static_cast<unsigned>(tileLayer)});
    }

    void removeCell(const std::uint16_t slot) {
        const auto found = tiles_.find(slot);
        if (found == tiles_.end()) {
            return;
        }
        (void)navMesh_.removeTile(found->second.x, found->second.y, found->second.layer);
        tiles_.erase(found);
    }

    hbn::nav::NavMeshService& navMesh_;
    std::string sceneRoot_;
    hbn::asset::AssetService* assets_ = nullptr;
    std::unordered_map<std::uint16_t, TileKey> tiles_;
};
#endif

struct EditorGuidHash {
    std::size_t operator()(const hbn::asset::AssetGuid& guid) const noexcept {
        std::size_t hash = 1469598103934665603ull;
        for (const std::uint8_t byte : guid.bytes) {
            hash ^= byte;
            hash *= 1099511628211ull;
        }
        return hash;
    }
};

struct EditorPreviewAssetEntry {
    hbn::asset::AssetHandle handle{};
    hbn::asset::AssetKind kind = hbn::asset::AssetKind::Raw;
    bool submitted = false;
    bool failed = false;
};

struct EditorPreviewSpriteEntry {
    hbn::asset::AssetHandle handle{};
    bool submitted = false;
    bool failed = false;
};

struct EditorPreviewPendingReload {
    hbn::asset::AssetGuid guid{};
    hbn::asset::AssetKind kind = hbn::asset::AssetKind::Raw;
    hbn::asset::AssetHandle handle{};
};

struct EditorPreviewAssets {
    hbn::asset::RenderAssetRegistry registry;
    std::vector<EditorPreviewAssetEntry> entries;
    std::unordered_map<hbn::asset::AssetGuid, EditorPreviewSpriteEntry, EditorGuidHash>
        previewSprites;
    std::vector<hbn::asset::AssetGuid> materialGuids;
    std::vector<EditorPreviewPendingReload> pendingReloads;
    std::unordered_set<hbn::asset::AssetGuid, EditorGuidHash> dirtyImages;
    std::unordered_set<hbn::asset::AssetGuid, EditorGuidHash> dirtyMaterials;
    std::size_t copiedImages = 0;
    std::size_t copiedMaterials = 0;
    std::size_t copiedMeshes = 0;
    std::uint32_t meshOffset = 0;
    std::uint32_t materialOffset = 0;
    std::uint32_t imageOffset = 0;
    std::unordered_map<std::string, std::uint32_t> overrideMeshes;
    std::string error;
    bool initialized = false;

    void initialize(hbn::asset::AssetService& service, const std::uint32_t primitiveMeshes,
                    const std::uint32_t primitiveMaterials, const std::uint32_t primitiveImages) {
        release(service);
        meshOffset = primitiveMeshes;
        materialOffset = primitiveMaterials;
        imageOffset = primitiveImages;
        initialized = true;
        for (const hbn::asset::AssetInfo& info : service.assets()) {
            hbn::asset::AssetKind kind = hbn::asset::AssetKind::Raw;
            if (info.type == "MaterialAsset") {
                kind = hbn::asset::AssetKind::Material;
            } else if (info.type == "MeshAsset") {
                kind = hbn::asset::AssetKind::Mesh;
            } else {
                continue;
            }
            const hbn::asset::AssetHandle handle = service.load(info.address, kind);
            if (!handle.valid()) {
                if (error.empty()) {
                    error = "failed to queue preview asset: " + info.address;
                }
                continue;
            }
            entries.push_back(EditorPreviewAssetEntry{handle, kind, false, false});
        }
    }

    bool ensureSprite(hbn::asset::AssetService& service, const hbn::asset::AssetGuid guid,
                      std::string* errorMessage = nullptr) {
        if (!initialized || !guid.valid()) {
            return false;
        }
        auto& entry = previewSprites[guid];
        if (entry.failed) {
            return false;
        }
        if (!entry.handle.valid()) {
            const std::optional<hbn::asset::AssetInfo> info = service.findByGuid(guid);
            if (!info.has_value()) {
                entry.failed = true;
                if (errorMessage != nullptr) {
                    *errorMessage = "sprite asset is not in the manifest";
                }
                return false;
            }
            entry.handle = service.load(info->address, hbn::asset::AssetKind::Sprite);
            if (!entry.handle.valid()) {
                entry.failed = true;
                if (errorMessage != nullptr) {
                    *errorMessage = "sprite asset could not be loaded";
                }
                return false;
            }
        }
        return true;
    }

    const hbn::asset::SpriteView* spriteView(const hbn::asset::AssetGuid guid) const {
        return registry.sprite(guid);
    }

    bool requestReloads(hbn::asset::AssetService& service,
                        const std::vector<hbn::editor::EditorReloadedAssetView>& assets,
                        std::string* errorMessage = nullptr) {
        if (!initialized) {
            return true;
        }
        for (const hbn::editor::EditorReloadedAssetView& asset : assets) {
            hbn::asset::AssetKind kind = hbn::asset::AssetKind::Raw;
            if (asset.type == "TextureAsset") {
                kind = hbn::asset::AssetKind::Texture;
            } else if (asset.type == "MaterialAsset") {
                kind = hbn::asset::AssetKind::Material;
            } else if (asset.type == "SpriteAsset") {
                kind = hbn::asset::AssetKind::Sprite;
            } else {
                continue;
            }
            if (kind == hbn::asset::AssetKind::Texture &&
                !registry.imageIndex(asset.guid).has_value()) {
                continue;
            }
            if (kind == hbn::asset::AssetKind::Material &&
                !registry.materialIndex(asset.guid).has_value()) {
                continue;
            }
            if (kind == hbn::asset::AssetKind::Sprite && registry.sprite(asset.guid) == nullptr) {
                continue;
            }
            bool pending = false;
            for (const EditorPreviewPendingReload& entry : pendingReloads) {
                pending = pending || (entry.guid == asset.guid && entry.kind == kind);
            }
            if (pending) {
                continue;
            }
            const std::optional<hbn::asset::AssetInfo> info = service.findByGuid(asset.guid);
            if (!info.has_value()) {
                if (errorMessage != nullptr) {
                    *errorMessage = "reloaded asset is not in the manifest";
                }
                return false;
            }
            const hbn::asset::AssetHandle handle = service.load(info->address, kind);
            if (!handle.valid()) {
                if (errorMessage != nullptr) {
                    *errorMessage = "failed to queue reloaded asset: " + info->address;
                }
                return false;
            }
            pendingReloads.push_back(EditorPreviewPendingReload{asset.guid, kind, handle});
        }
        return true;
    }

    void pollReloads(hbn::asset::AssetService& service) {
        for (auto iterator = pendingReloads.begin(); iterator != pendingReloads.end();) {
            const hbn::asset::AssetGuid guid = iterator->guid;
            const hbn::asset::AssetKind kind = iterator->kind;
            const hbn::asset::AssetHandle handle = iterator->handle;
            const hbn::asset::AssetState state = service.state(handle);
            if (state == hbn::asset::AssetState::Loading) {
                ++iterator;
                continue;
            }
            std::string localError;
            bool applied = false;
            if (state == hbn::asset::AssetState::Ready) {
                if (kind == hbn::asset::AssetKind::Texture) {
                    applied = registry.reloadTexture(service, handle, &localError);
                    if (applied) {
                        dirtyImages.insert(guid);
                    }
                } else if (kind == hbn::asset::AssetKind::Material) {
                    EditorPreviewAssetEntry* entry = nullptr;
                    for (EditorPreviewAssetEntry& candidate : entries) {
                        if (candidate.kind == hbn::asset::AssetKind::Material &&
                            candidate.handle.guid == guid) {
                            entry = &candidate;
                            break;
                        }
                    }
                    if (entry == nullptr) {
                        localError = "reloaded material is not registered";
                    } else {
                        applied = registry.reloadMaterial(service, handle, &localError);
                        if (applied) {
                            service.release(entry->handle);
                            entry->handle = handle;
                            entry->submitted = true;
                            dirtyMaterials.insert(guid);
                        }
                    }
                } else if (kind == hbn::asset::AssetKind::Sprite) {
                    const auto entry = previewSprites.find(guid);
                    if (entry == previewSprites.end()) {
                        localError = "reloaded sprite is not registered";
                    } else {
                        applied = registry.reloadSprite(service, handle, &localError);
                        if (applied) {
                            service.release(entry->second.handle);
                            entry->second.handle = handle;
                            entry->second.submitted = true;
                        }
                    }
                }
            } else {
                localError = "reloaded asset failed to load";
            }
            if (!applied) {
                service.release(handle);
                if (error.empty()) {
                    error = localError.empty() ? "asset reload failed" : std::move(localError);
                }
            } else if (kind == hbn::asset::AssetKind::Texture) {
                service.release(handle);
            }
            iterator = pendingReloads.erase(iterator);
        }
    }

    void update(hbn::asset::AssetService& service, hbg::render::RenderScene& scene) {
        if (!initialized) {
            return;
        }
        std::string localError;

        for (auto& [guid, entry] : previewSprites) {
            (void)guid;
            if (entry.failed || !entry.handle.valid() || entry.submitted) {
                continue;
            }
            const hbn::asset::AssetState state = service.state(entry.handle);
            if (state == hbn::asset::AssetState::Failed ||
                state == hbn::asset::AssetState::Invalid) {
                entry.failed = true;
                if (error.empty()) {
                    error = "preview sprite failed to load";
                }
                continue;
            }
            if (state != hbn::asset::AssetState::Ready) {
                continue;
            }
            std::string spriteError;
            if (!registry.addSpriteAsync(service, entry.handle, 0, &spriteError)) {
                entry.failed = true;
                if (!spriteError.empty()) {
                    error = std::move(spriteError);
                }
                continue;
            }
            entry.submitted = true;
        }

        if (!registry.update(&localError) && !localError.empty()) {
            error = std::move(localError);
        }

        bool materialsComplete = true;
        for (EditorPreviewAssetEntry& entry : entries) {
            if (entry.kind != hbn::asset::AssetKind::Material) {
                continue;
            }
            if (entry.failed) {
                materialsComplete = false;
                continue;
            }
            if (!entry.submitted) {
                const hbn::asset::AssetState state = service.state(entry.handle);
                if (state == hbn::asset::AssetState::Failed ||
                    state == hbn::asset::AssetState::Invalid) {
                    entry.failed = true;
                    materialsComplete = false;
                    if (error.empty()) {
                        error = "preview material failed to load";
                    }
                    continue;
                }
                if (state != hbn::asset::AssetState::Ready) {
                    materialsComplete = false;
                    continue;
                }
                std::string materialError;
                if (!registry.addMaterialAsync(service, entry.handle, 0, &materialError)) {
                    entry.failed = true;
                    materialsComplete = false;
                    if (!materialError.empty()) {
                        error = std::move(materialError);
                    }
                    continue;
                }
                entry.submitted = true;
                materialGuids.push_back(entry.handle.guid);
            }
        }
        materialsComplete = materialsComplete && registry.pendingCount() == 0;

        if (materialsComplete) {
            for (EditorPreviewAssetEntry& entry : entries) {
                if (entry.kind != hbn::asset::AssetKind::Mesh || entry.failed || entry.submitted) {
                    continue;
                }
                const hbn::asset::AssetState state = service.state(entry.handle);
                if (state == hbn::asset::AssetState::Failed ||
                    state == hbn::asset::AssetState::Invalid) {
                    entry.failed = true;
                    if (error.empty()) {
                        error = "preview mesh failed to load";
                    }
                    continue;
                }
                if (state != hbn::asset::AssetState::Ready) {
                    continue;
                }
                std::string meshError;
                if (!registry.addMesh(service, entry.handle, materialGuids, &meshError)) {
                    entry.failed = true;
                    if (!meshError.empty()) {
                        error = std::move(meshError);
                    }
                    continue;
                }
                entry.submitted = true;
            }
        }

        pollReloads(service);
        copyTo(scene);
    }

    void clearSprites() {
        if (hbg::render::RenderScene* source = registry.scene(); source != nullptr) {
            source->sprites.clear();
        }
    }

    void copySpritesTo(hbg::render::RenderScene& scene) const {
        const hbg::render::RenderScene* source = registry.scene();
        if (source == nullptr) {
            return;
        }
        for (const hbg::render::Sprite& sprite : source->sprites) {
            if (sprite.imageIndex < 0) {
                continue;
            }
            const int imageIndex = sprite.imageIndex + static_cast<int>(imageOffset);
            if (imageIndex < 0 || static_cast<std::size_t>(imageIndex) >= scene.images.size()) {
                continue;
            }
            hbg::render::Sprite copy = sprite;
            copy.imageIndex = imageIndex;
            if (copy.normalImageIndex >= 0) {
                const int normalIndex = copy.normalImageIndex + static_cast<int>(imageOffset);
                copy.normalImageIndex =
                    normalIndex < static_cast<int>(scene.images.size()) ? normalIndex : -1;
            }
            scene.sprites.push_back(copy);
        }
    }

    void copyPlanarTo(hbg::render::RenderScene& scene) const {
        scene.planarLightStyles = {};
        scene.planarLights.clear();
        scene.planarLightVertices.clear();
        scene.planarLightIndices.clear();
        scene.planarShadowCasters.clear();
        scene.planarShadowPoints.clear();

        const hbg::render::RenderScene* source = registry.scene();
        if (source == nullptr) {
            return;
        }
        scene.planarLightStyles = source->planarLightStyles;
        scene.planarLights = source->planarLights;
        const auto offsetImage = [this, &scene](int& imageIndex) {
            if (imageIndex < 0) {
                return;
            }
            const int offsetIndex = imageIndex + static_cast<int>(imageOffset);
            imageIndex =
                offsetIndex >= 0 && static_cast<std::size_t>(offsetIndex) < scene.images.size()
                    ? offsetIndex
                    : -1;
        };
        for (hbg::render::PlanarLight& light : scene.planarLights) {
            offsetImage(light.cookieImageIndex);
        }
        scene.planarLightVertices = source->planarLightVertices;
        scene.planarLightIndices = source->planarLightIndices;
        scene.planarShadowCasters = source->planarShadowCasters;
        for (hbg::render::PlanarShadowCaster& caster : scene.planarShadowCasters) {
            offsetImage(caster.imageIndex);
        }
        scene.planarShadowPoints = source->planarShadowPoints;
    }

    void copyTo(hbg::render::RenderScene& scene) {
        const hbg::render::RenderScene* source = registry.scene();
        if (source == nullptr) {
            return;
        }
        bool changed = false;
        while (copiedImages < source->images.size()) {
            const std::size_t index = copiedImages++;
            scene.images.push_back(source->images[index]);
            if (index < source->imageIds.size()) {
                scene.imageIds.push_back(source->imageIds[index]);
            } else {
                scene.imageIds.push_back(scene.imageIds.size() + 1);
            }
            changed = true;
        }
        while (copiedMaterials < source->materials.size()) {
            const std::size_t index = copiedMaterials++;
            hbg::asset::Material material = source->materials[index];
            const auto adjust = [this](hbg::asset::TextureRef& ref) {
                if (ref.imageIndex >= 0) {
                    ref.imageIndex += static_cast<int>(imageOffset);
                }
            };
            adjust(material.baseColorTexture);
            adjust(material.metallicRoughnessTexture);
            adjust(material.normalTexture);
            adjust(material.occlusionTexture);
            adjust(material.emissiveTexture);
            scene.materials.push_back(std::move(material));
            if (index < source->materialIds.size()) {
                scene.materialIds.push_back(source->materialIds[index]);
            } else {
                scene.materialIds.push_back(scene.materialIds.size() + 1);
            }
            changed = true;
        }
        while (copiedMeshes < source->meshes.size()) {
            const std::size_t index = copiedMeshes++;
            hbg::asset::Mesh mesh = source->meshes[index];
            for (hbg::asset::SubMesh& submesh : mesh.submeshes) {
                if (submesh.materialIndex < source->materials.size()) {
                    submesh.materialIndex += materialOffset;
                } else if (!scene.materials.empty()) {
                    submesh.materialIndex = 0;
                }
            }
            scene.meshes.push_back(std::move(mesh));
            if (index < source->meshIds.size()) {
                scene.meshIds.push_back(source->meshIds[index]);
            } else {
                scene.meshIds.push_back(scene.meshIds.size() + 1);
            }
            changed = true;
        }
        for (auto iterator = dirtyImages.begin(); iterator != dirtyImages.end();) {
            const std::optional<std::uint32_t> index = registry.imageIndex(*iterator);
            if (index.has_value() && *index < copiedImages) {
                const std::size_t destination = imageOffset + *index;
                if (destination < scene.images.size()) {
                    scene.images[destination] = source->images[*index];
                    if (*index < source->imageIds.size() && destination < scene.imageIds.size()) {
                        scene.imageIds[destination] = source->imageIds[*index];
                    }
                    if (destination < scene.imageRevisions.size()) {
                        ++scene.imageRevisions[destination];
                    }
                    changed = true;
                }
            }
            iterator = dirtyImages.erase(iterator);
        }
        for (auto iterator = dirtyMaterials.begin(); iterator != dirtyMaterials.end();) {
            const std::optional<std::uint32_t> index = registry.materialIndex(*iterator);
            if (index.has_value() && *index < copiedMaterials) {
                const std::size_t destination = materialOffset + *index;
                if (destination < scene.materials.size()) {
                    hbg::asset::Material material = source->materials[*index];
                    const auto adjust = [this](hbg::asset::TextureRef& ref) {
                        if (ref.imageIndex >= 0) {
                            ref.imageIndex += static_cast<int>(imageOffset);
                        }
                    };
                    adjust(material.baseColorTexture);
                    adjust(material.metallicRoughnessTexture);
                    adjust(material.normalTexture);
                    adjust(material.occlusionTexture);
                    adjust(material.emissiveTexture);
                    scene.materials[destination] = std::move(material);
                    if (*index < source->materialIds.size() &&
                        destination < scene.materialIds.size()) {
                        scene.materialIds[destination] = source->materialIds[*index];
                    }
                    changed = true;
                }
            }
            iterator = dirtyMaterials.erase(iterator);
        }
        if (changed) {
            ++scene.assetRevision;
        }
    }

    std::optional<std::uint32_t> meshIndex(const hbn::asset::AssetGuid guid) const {
        const std::optional<std::uint32_t> index = registry.meshIndex(guid);
        if (!index.has_value() || *index >= copiedMeshes) {
            return std::nullopt;
        }
        return meshOffset + *index;
    }

    std::optional<std::uint32_t> materialIndex(const hbn::asset::AssetGuid guid) const {
        const std::optional<std::uint32_t> index = registry.materialIndex(guid);
        if (!index.has_value() || *index >= copiedMaterials) {
            return std::nullopt;
        }
        return materialOffset + *index;
    }

    std::optional<std::uint32_t> overrideMesh(hbg::render::RenderScene& scene,
                                              const std::uint32_t baseMeshIndex,
                                              const std::vector<hbn::asset::AssetGuid>& materials,
                                              const std::vector<std::int32_t>& submeshMaterials) {
        if (materials.empty() || baseMeshIndex >= scene.meshes.size()) {
            return std::nullopt;
        }
        std::vector<std::uint32_t> materialIndices;
        materialIndices.reserve(materials.size());
        for (const hbn::asset::AssetGuid guid : materials) {
            const std::optional<std::uint32_t> index = materialIndex(guid);
            if (!index.has_value()) {
                return std::nullopt;
            }
            materialIndices.push_back(*index);
        }
        hbg::asset::Mesh mesh = scene.meshes[baseMeshIndex];
        if (mesh.submeshes.empty()) {
            return std::nullopt;
        }
        std::string key = std::to_string(baseMeshIndex);
        for (std::size_t index = 0; index < mesh.submeshes.size(); ++index) {
            std::size_t slot = 0;
            if (index < submeshMaterials.size()) {
                const std::int32_t selected = submeshMaterials[index];
                if (selected < 0 || static_cast<std::size_t>(selected) >= materialIndices.size()) {
                    return std::nullopt;
                }
                slot = static_cast<std::size_t>(selected);
            } else if (index < materialIndices.size()) {
                slot = index;
            } else if (materialIndices.size() != 1) {
                return std::nullopt;
            }
            const std::uint32_t materialIndexValue = materialIndices[slot];
            mesh.submeshes[index].materialIndex = static_cast<std::int32_t>(materialIndexValue);
            key += ":";
            key += std::to_string(materialIndexValue);
        }
        const auto cached = overrideMeshes.find(key);
        if (cached != overrideMeshes.end() && cached->second < scene.meshes.size()) {
            return cached->second;
        }
        scene.meshes.push_back(std::move(mesh));
        ++scene.assetRevision;
        const std::uint32_t result = static_cast<std::uint32_t>(scene.meshes.size() - 1);
        overrideMeshes.emplace(std::move(key), result);
        return result;
    }

    void release(hbn::asset::AssetService& service) {
        for (const EditorPreviewAssetEntry& entry : entries) {
            if (entry.handle.valid()) {
                service.release(entry.handle);
            }
        }
        for (const auto& [guid, entry] : previewSprites) {
            (void)guid;
            if (entry.handle.valid()) {
                service.release(entry.handle);
            }
        }
        for (const EditorPreviewPendingReload& pending : pendingReloads) {
            if (pending.handle.valid()) {
                service.release(pending.handle);
            }
        }
        pendingReloads.clear();
        dirtyImages.clear();
        dirtyMaterials.clear();
        previewSprites.clear();
        entries.clear();
        materialGuids.clear();
        registry.clear();
        copiedImages = 0;
        copiedMaterials = 0;
        copiedMeshes = 0;
        overrideMeshes.clear();
        initialized = false;
        error.clear();
    }
};

#if defined(HBN_EDITOR_HAS_NAV)
struct EditorNavBakeResult {
    std::vector<hbn::nav::NavMeshBuildResult> tiles;
    std::size_t bytes = 0;
    std::uint64_t sourceHash = 0;
    std::string error;
};

struct EditorNavBakeInput {
    std::vector<float> vertices;
    std::vector<std::int32_t> indices;
    hbn::nav::NavMeshBuildSettings settings;
    bool split = false;
};

bool runEditorNavBake(EditorNavBakeInput input, std::atomic<bool>& cancelled,
                      std::atomic<float>& progress, EditorNavBakeResult& result) {
    result = {};
    const hbn::nav::NavBakeProgressCallback report = [&cancelled, &progress](const float value) {
        progress.store(std::clamp(value, 0.0f, 1.0f), std::memory_order_relaxed);
        return !cancelled.load(std::memory_order_relaxed);
    };
    if (input.split) {
        if (!hbn::nav::buildNavMeshTiles(input.vertices, input.indices, input.settings,
                                         result.tiles, &result.error, {}, report)) {
            result.tiles.clear();
            return false;
        }
    } else {
        hbn::nav::NavMeshBuildResult tile;
        if (!hbn::nav::buildNavMesh(input.vertices, input.indices, input.settings, tile,
                                    &result.error, {}, report)) {
            result.tiles.clear();
            return false;
        }
        result.tiles.push_back(std::move(tile));
    }
    for (const hbn::nav::NavMeshBuildResult& tile : result.tiles) {
        result.bytes += tile.bytes.size();
        result.sourceHash = tile.sourceHash;
    }
    if (result.tiles.empty()) {
        result.error = "navmesh bake produced no tiles";
        return false;
    }
    return true;
}

class EditorNavBakeJob {
  public:
    EditorNavBakeJob() = default;
    ~EditorNavBakeJob() { stop(); }

    EditorNavBakeJob(const EditorNavBakeJob&) = delete;
    EditorNavBakeJob& operator=(const EditorNavBakeJob&) = delete;

    bool start(EditorNavBakeInput input) {
        if (running_.load(std::memory_order_acquire)) {
            return false;
        }
        stop();
        cancelled_.store(false, std::memory_order_relaxed);
        finished_.store(false, std::memory_order_relaxed);
        progress_.store(0.0f, std::memory_order_relaxed);
        running_.store(true, std::memory_order_release);
        thread_ = std::thread([this, input = std::move(input)]() mutable {
            EditorNavBakeResult result;
            (void)runEditorNavBake(std::move(input), cancelled_, progress_, result);
            {
                std::lock_guard<std::mutex> lock(mutex_);
                result_ = std::move(result);
            }
            finished_.store(true, std::memory_order_release);
            running_.store(false, std::memory_order_release);
        });
        return true;
    }

    void cancel() { cancelled_.store(true, std::memory_order_relaxed); }

    void reset() {
        stop();
        std::lock_guard<std::mutex> lock(mutex_);
        result_ = {};
        cancelled_.store(false, std::memory_order_relaxed);
        finished_.store(false, std::memory_order_relaxed);
        running_.store(false, std::memory_order_relaxed);
        progress_.store(0.0F, std::memory_order_relaxed);
    }

    bool running() const { return running_.load(std::memory_order_acquire); }
    bool finished() const { return finished_.load(std::memory_order_acquire); }
    float progress() const { return progress_.load(std::memory_order_relaxed); }

    bool take(EditorNavBakeResult& result) {
        if (!finished()) {
            return false;
        }
        if (thread_.joinable()) {
            thread_.join();
        }
        std::lock_guard<std::mutex> lock(mutex_);
        result = std::move(result_);
        result_ = {};
        finished_.store(false, std::memory_order_release);
        return true;
    }

  private:
    void stop() {
        cancel();
        if (thread_.joinable()) {
            thread_.join();
        }
    }

    std::thread thread_;
    std::mutex mutex_;
    std::atomic<bool> cancelled_{false};
    std::atomic<bool> running_{false};
    std::atomic<bool> finished_{false};
    std::atomic<float> progress_{0.0F};
    EditorNavBakeResult result_;
};

bool collectEditorNavGeometry(hbn::World& world, EditorPreviewAssets& previewAssets,
                              std::vector<float>& vertices, std::vector<std::int32_t>& indices,
                              std::string& error) {
    vertices.clear();
    indices.clear();
    bool includeRender = false;
    bool includeCollision = false;
    bool hasVolume = false;
    bool hasClipBounds = false;
    hbn::Vec3 clipMin{std::numeric_limits<float>::max(), std::numeric_limits<float>::max(),
                      std::numeric_limits<float>::max()};
    hbn::Vec3 clipMax{std::numeric_limits<float>::lowest(), std::numeric_limits<float>::lowest(),
                      std::numeric_limits<float>::lowest()};
    for (const entt::entity entity : world.registry().view<const hbn::NavMeshVolume>()) {
        const auto& volume = world.registry().get<hbn::NavMeshVolume>(entity);
        if (!volume.enabled) {
            continue;
        }
        hasVolume = true;
        includeRender = includeRender || volume.source != hbn::NavMeshVolumeSource::Collision;
        includeCollision = includeCollision || volume.source != hbn::NavMeshVolumeSource::Render;
        if (volume.extents.x <= 0.0F || volume.extents.y <= 0.0F || volume.extents.z <= 0.0F) {
            continue;
        }
        hasClipBounds = true;
        clipMin.x = std::min(clipMin.x, volume.center.x - volume.extents.x);
        clipMin.y = std::min(clipMin.y, volume.center.y - volume.extents.y);
        clipMin.z = std::min(clipMin.z, volume.center.z - volume.extents.z);
        clipMax.x = std::max(clipMax.x, volume.center.x + volume.extents.x);
        clipMax.y = std::max(clipMax.y, volume.center.y + volume.extents.y);
        clipMax.z = std::max(clipMax.z, volume.center.z + volume.extents.z);
    }
    if (!hasVolume) {
        includeRender = true;
        includeCollision = true;
    }

    if (includeRender) {
        for (const entt::entity entity :
             world.registry().view<const hbn::MeshRenderer, const hbn::LocalTransform>()) {
            const hbn::MeshRenderer& renderer = world.registry().get<hbn::MeshRenderer>(entity);
            if (!renderer.mesh.valid()) {
                continue;
            }
            std::vector<hbn::asset::ProceduralVertex> meshVertices;
            std::vector<std::uint32_t> meshIndices;
            if (!previewAssets.registry.copyMesh(renderer.mesh, meshVertices, meshIndices,
                                                 &error)) {
                if (error.empty()) {
                    error = "mesh is not available in the preview registry";
                }
                return false;
            }
            if (meshVertices.empty() || meshIndices.empty()) {
                continue;
            }
            const hbg::Mat4 worldMatrix = editorEntityWorldMatrix(world, entity);
            const std::uint32_t base = static_cast<std::uint32_t>(vertices.size() / 3);
            for (const hbn::asset::ProceduralVertex& vertex : meshVertices) {
                const hbn::Vec3 position =
                    hbg::transformPoint(worldMatrix, hbg::Vec3{vertex.position.x, vertex.position.y,
                                                               vertex.position.z});
                vertices.push_back(position.x);
                vertices.push_back(position.y);
                vertices.push_back(position.z);
            }
            for (const std::uint32_t index : meshIndices) {
                if (index >= meshVertices.size()) {
                    error = "mesh index is out of range";
                    return false;
                }
                indices.push_back(static_cast<std::int32_t>(base + index));
            }
        }
    }

    if (includeCollision) {
        std::vector<float> collisionVertices;
        std::vector<std::int32_t> collisionIndices;
        if (!hbn::nav::collectNavCollisionGeometry(world, {}, collisionVertices, collisionIndices,
                                                   &error)) {
            return false;
        }
        const std::uint32_t base = static_cast<std::uint32_t>(vertices.size() / 3);
        vertices.insert(vertices.end(), collisionVertices.begin(), collisionVertices.end());
        indices.reserve(indices.size() + collisionIndices.size());
        for (const std::int32_t index : collisionIndices) {
            indices.push_back(static_cast<std::int32_t>(base) + index);
        }
    }

    if (hasClipBounds &&
        !hbn::nav::clipNavGeometryToBounds(vertices, indices, clipMin, clipMax, &error)) {
        return false;
    }

    if (vertices.empty() || indices.empty()) {
        error = "scene has no render or collision geometry available for navmesh baking";
        return false;
    }
    return true;
}
#endif

std::string entityName(hbn::World& world, const hbn::PersistentId id) {
    const entt::entity entity = world.lookup(id);
    if (entity == entt::null) {
        return "no selection";
    }
    const auto* name = world.registry().try_get<hbn::Name>(entity);
    return name != nullptr ? name->value : "<entity>";
}

std::string formatFloat(const float value) {
    char buffer[32]{};
    std::snprintf(buffer, sizeof(buffer), "%.3f", value);
    return buffer;
}

std::string lightTypeName(const hbn::LightType type) {
    switch (type) {
    case hbn::LightType::Directional:
        return "Directional";
    case hbn::LightType::Point:
        return "Point";
    case hbn::LightType::Spot:
        return "Spot";
    case hbn::LightType::Area:
        return "Area";
    }
    return "Point";
}

std::string audioBusName(const hbn::AudioBus bus) {
    switch (bus) {
    case hbn::AudioBus::Master:
        return "Master";
    case hbn::AudioBus::Music:
        return "Music";
    case hbn::AudioBus::Sfx:
        return "Sfx";
    case hbn::AudioBus::Voice:
        return "Voice";
    }
    return "Sfx";
}

std::string audioRolloffName(const hbn::AudioRolloffMode mode) {
    switch (mode) {
    case hbn::AudioRolloffMode::Logarithmic:
        return "Logarithmic";
    case hbn::AudioRolloffMode::Linear:
        return "Linear";
    }
    return "Logarithmic";
}

std::string audioReverbPresetName(const hbn::AudioReverbPreset preset) {
    switch (preset) {
    case hbn::AudioReverbPreset::Off:
        return "Off";
    case hbn::AudioReverbPreset::Generic:
        return "Generic";
    case hbn::AudioReverbPreset::Room:
        return "Room";
    case hbn::AudioReverbPreset::Hall:
        return "Hall";
    case hbn::AudioReverbPreset::Cave:
        return "Cave";
    case hbn::AudioReverbPreset::Outdoor:
        return "Outdoor";
    }
    return "Generic";
}

std::string animationFadeModeName(const hbn::AnimationFadeMode mode) {
    switch (mode) {
    case hbn::AnimationFadeMode::FixedSpeed:
        return "Fixed Speed";
    case hbn::AnimationFadeMode::FixedDuration:
        return "Fixed Duration";
    case hbn::AnimationFadeMode::FromStart:
        return "From Start";
    case hbn::AnimationFadeMode::NormalizedSpeed:
        return "Normalized Speed";
    case hbn::AnimationFadeMode::NormalizedDuration:
        return "Normalized Duration";
    case hbn::AnimationFadeMode::NormalizedFromStart:
        return "Normalized From Start";
    }
    return "Fixed Speed";
}

std::string animationSequenceModeName(const hbn::AnimationSequenceMode mode) {
    switch (mode) {
    case hbn::AnimationSequenceMode::Single:
        return "Single";
    case hbn::AnimationSequenceMode::Once:
        return "Once";
    case hbn::AnimationSequenceMode::Loop:
        return "Loop";
    }
    return "Single";
}

std::string animationBlendModeName(const hbn::AnimationBlendMode mode) {
    switch (mode) {
    case hbn::AnimationBlendMode::Linear1D:
        return "Linear 1D";
    case hbn::AnimationBlendMode::Directional2D:
        return "Directional 2D";
    case hbn::AnimationBlendMode::Cartesian2D:
        return "Cartesian 2D";
    }
    return "Linear 1D";
}

std::string navAgentAvoidanceName(const hbn::NavAgentAvoidance avoidance) {
    switch (avoidance) {
    case hbn::NavAgentAvoidance::None:
        return "None";
    case hbn::NavAgentAvoidance::Steering:
        return "Steering";
    case hbn::NavAgentAvoidance::Crowd:
        return "Crowd";
    }
    return "Steering";
}

std::string navMeshVolumeSourceName(const hbn::NavMeshVolumeSource source) {
    switch (source) {
    case hbn::NavMeshVolumeSource::Render:
        return "Render";
    case hbn::NavMeshVolumeSource::Collision:
        return "Collision";
    case hbn::NavMeshVolumeSource::Both:
        return "Both";
    }
    return "Both";
}

std::string motionTypeName(const hbn::MotionType type) {
    switch (type) {
    case hbn::MotionType::Static:
        return "Static";
    case hbn::MotionType::Kinematic:
        return "Kinematic";
    case hbn::MotionType::Dynamic:
        return "Dynamic";
    }
    return "Dynamic";
}

std::string rigidBodyInterpolationName(const hbn::RigidBodyInterpolation interpolation) {
    switch (interpolation) {
    case hbn::RigidBodyInterpolation::None:
        return "None";
    case hbn::RigidBodyInterpolation::Interpolate:
        return "Interpolate";
    case hbn::RigidBodyInterpolation::Extrapolate:
        return "Extrapolate";
    }
    return "None";
}

std::string colliderShapeName(const hbn::ColliderShape shape) {
    switch (shape) {
    case hbn::ColliderShape::Box:
        return "Box";
    case hbn::ColliderShape::Sphere:
        return "Sphere";
    case hbn::ColliderShape::Capsule:
        return "Capsule";
    case hbn::ColliderShape::Mesh:
        return "Mesh";
    case hbn::ColliderShape::ConvexHull:
        return "ConvexHull";
    }
    return "Box";
}

std::string collider2DShapeName(const hbn::Collider2DShape shape) {
    switch (shape) {
    case hbn::Collider2DShape::Box:
        return "Box";
    case hbn::Collider2DShape::Circle:
        return "Circle";
    case hbn::Collider2DShape::Capsule:
        return "Capsule";
    case hbn::Collider2DShape::Polygon:
        return "Polygon";
    case hbn::Collider2DShape::Edge:
        return "Edge";
    case hbn::Collider2DShape::Sprite:
        return "Sprite";
    }
    return "Box";
}

std::string joint2DKindName(const hbn::Joint2DKind kind) {
    switch (kind) {
    case hbn::Joint2DKind::Distance:
        return "Distance";
    case hbn::Joint2DKind::Revolute:
        return "Revolute";
    case hbn::Joint2DKind::Prismatic:
        return "Prismatic";
    case hbn::Joint2DKind::Weld:
        return "Weld";
    case hbn::Joint2DKind::Wheel:
        return "Wheel";
    }
    return "Distance";
}

std::string jointKindName(const hbn::JointKind kind) {
    switch (kind) {
    case hbn::JointKind::Fixed:
        return "Fixed";
    case hbn::JointKind::Hinge:
        return "Hinge";
    case hbn::JointKind::Distance:
        return "Distance";
    }
    return "Fixed";
}

std::string cameraStatus(const hbn::editor::EditorViewportCamera& camera) {
    char buffer[256]{};
    const hbn::Vec3 position = camera.position();
    const hbn::Vec3 target = camera.target();
    std::snprintf(buffer, sizeof(buffer),
                  "camera=(%.2f, %.2f, %.2f) target=(%.2f, %.2f, %.2f) distance=%.2f", position.x,
                  position.y, position.z, target.x, target.y, target.z, camera.distance());
    return buffer;
}

bool parseFloat(std::string_view text, float& value) {
    while (!text.empty() && std::isspace(static_cast<unsigned char>(text.front())) != 0) {
        text.remove_prefix(1);
    }
    while (!text.empty() && std::isspace(static_cast<unsigned char>(text.back())) != 0) {
        text.remove_suffix(1);
    }
    if (text.empty()) {
        return false;
    }
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
    return error == std::errc{} && end == text.data() + text.size();
}

bool parseBoolText(std::string_view text, bool& value) {
    if (text == "1" || text == "true") {
        value = true;
        return true;
    }
    if (text == "0" || text == "false") {
        value = false;
        return true;
    }
    return false;
}

const char* spriteDrawModeName(const hbn::SpriteDrawMode mode) {
    switch (mode) {
    case hbn::SpriteDrawMode::Simple:
        return "Simple";
    case hbn::SpriteDrawMode::Sliced:
        return "Sliced";
    case hbn::SpriteDrawMode::Tiled:
        return "Tiled";
    }
    return "Simple";
}

const char* spriteTileModeName(const hbn::SpriteTileMode mode) {
    return mode == hbn::SpriteTileMode::Adaptive ? "Adaptive" : "Continuous";
}

const char* spriteSortPointName(const hbn::SpriteSortPoint point) {
    return point == hbn::SpriteSortPoint::Pivot ? "Pivot" : "Center";
}

const char* spriteMaskInteractionName(const hbn::SpriteMaskInteraction interaction) {
    switch (interaction) {
    case hbn::SpriteMaskInteraction::VisibleInside:
        return "Inside";
    case hbn::SpriteMaskInteraction::VisibleOutside:
        return "Outside";
    case hbn::SpriteMaskInteraction::None:
        break;
    }
    return "None";
}

bool parseSpriteMaskInteraction(const std::string_view text,
                                hbn::SpriteMaskInteraction& interaction) {
    if (text == "None" || text == "0") {
        interaction = hbn::SpriteMaskInteraction::None;
        return true;
    }
    if (text == "Inside" || text == "VisibleInside" || text == "1") {
        interaction = hbn::SpriteMaskInteraction::VisibleInside;
        return true;
    }
    if (text == "Outside" || text == "VisibleOutside" || text == "2") {
        interaction = hbn::SpriteMaskInteraction::VisibleOutside;
        return true;
    }
    return false;
}

bool parseSpriteDrawMode(const std::string_view text, hbn::SpriteDrawMode& mode) {
    if (text == "Simple" || text == "0") {
        mode = hbn::SpriteDrawMode::Simple;
        return true;
    }
    if (text == "Sliced" || text == "1") {
        mode = hbn::SpriteDrawMode::Sliced;
        return true;
    }
    if (text == "Tiled" || text == "2") {
        mode = hbn::SpriteDrawMode::Tiled;
        return true;
    }
    return false;
}

bool parseSpriteTileMode(const std::string_view text, hbn::SpriteTileMode& mode) {
    if (text == "Continuous" || text == "0") {
        mode = hbn::SpriteTileMode::Continuous;
        return true;
    }
    if (text == "Adaptive" || text == "1") {
        mode = hbn::SpriteTileMode::Adaptive;
        return true;
    }
    return false;
}

bool parseSpriteSortPoint(const std::string_view text, hbn::SpriteSortPoint& point) {
    if (text == "Center" || text == "0") {
        point = hbn::SpriteSortPoint::Center;
        return true;
    }
    if (text == "Pivot" || text == "1") {
        point = hbn::SpriteSortPoint::Pivot;
        return true;
    }
    return false;
}

template <typename T> bool parseIntegerText(std::string_view text, T& value) {
    const auto [end, parseError] = std::from_chars(text.data(), text.data() + text.size(), value);
    return parseError == std::errc{} && end == text.data() + text.size();
}

bool parseFloatList(std::string_view text, std::vector<float>& values) {
    values.clear();
    std::size_t index = 0;
    while (index < text.size()) {
        while (index < text.size() && (std::isspace(static_cast<unsigned char>(text[index])) != 0 ||
                                       text[index] == ',' || text[index] == ';')) {
            ++index;
        }
        if (index >= text.size()) {
            break;
        }
        std::size_t end = index;
        while (end < text.size() && std::isspace(static_cast<unsigned char>(text[end])) == 0 &&
               text[end] != ',' && text[end] != ';') {
            ++end;
        }
        float value = 0.0F;
        if (!parseFloat(text.substr(index, end - index), value)) {
            values.clear();
            return false;
        }
        values.push_back(value);
        index = end;
    }
    return true;
}

bool parseBlackboardText(std::string_view text, std::vector<hbn::BlackboardValue>& values) {
    values.clear();
    const auto trim = [](std::string_view value) {
        while (!value.empty() && std::isspace(static_cast<unsigned char>(value.front())) != 0) {
            value.remove_prefix(1);
        }
        while (!value.empty() && std::isspace(static_cast<unsigned char>(value.back())) != 0) {
            value.remove_suffix(1);
        }
        return value;
    };
    std::size_t begin = 0;
    while (begin <= text.size()) {
        const std::size_t end = text.find(';', begin);
        const std::string_view entry =
            end == std::string_view::npos ? text.substr(begin) : text.substr(begin, end - begin);
        const std::string_view trimmed = trim(entry);
        if (!trimmed.empty()) {
            const std::size_t equals = trimmed.find('=');
            if (equals == std::string_view::npos) {
                return false;
            }
            const std::string_view name = trim(trimmed.substr(0, equals));
            const std::string_view raw = trim(trimmed.substr(equals + 1));
            if (name.empty()) {
                return false;
            }
            hbn::BlackboardValue value;
            value.name = std::string(name);
            if (raw == "true" || raw == "false") {
                value.type = hbn::BlackboardValueType::Bool;
                value.boolValue = raw == "true";
            } else if (std::int64_t integer = 0; parseIntegerText(raw, integer)) {
                value.type = hbn::BlackboardValueType::Int;
                value.intValue = integer;
            } else {
                std::vector<float> floats;
                if (raw.find(',') != std::string_view::npos && parseFloatList(raw, floats) &&
                    floats.size() == 3) {
                    value.type = hbn::BlackboardValueType::Vec3;
                    value.vec3Value = {floats[0], floats[1], floats[2]};
                } else if (float scalar = 0.0F; parseFloat(raw, scalar)) {
                    value.type = hbn::BlackboardValueType::Float;
                    value.floatValue = scalar;
                } else {
                    value.type = hbn::BlackboardValueType::String;
                    value.stringValue = std::string(raw);
                }
            }
            values.push_back(std::move(value));
        }
        if (end == std::string_view::npos) {
            break;
        }
        begin = end + 1;
    }
    return true;
}
std::string formatFloatList(const std::vector<float>& values) {
    std::string result;
    for (const float value : values) {
        if (!result.empty()) {
            result += " ";
        }
        result += formatFloat(value);
    }
    return result;
}

std::string formatTextList(const std::vector<std::string>& values) {
    std::string result;
    for (const std::string& value : values) {
        if (!result.empty()) {
            result += ", ";
        }
        result += value;
    }
    return result;
}

std::string formatBlackboard(const std::vector<hbn::BlackboardValue>& values) {
    std::string result;
    for (const auto& value : values) {
        if (!result.empty()) {
            result += " ; ";
        }
        result += value.name;
        result += "=";
        switch (value.type) {
        case hbn::BlackboardValueType::Bool:
            result += value.boolValue ? "true" : "false";
            break;
        case hbn::BlackboardValueType::Int:
            result += std::to_string(value.intValue);
            break;
        case hbn::BlackboardValueType::Float:
            result += formatFloat(value.floatValue);
            break;
        case hbn::BlackboardValueType::String:
            result += value.stringValue;
            break;
        case hbn::BlackboardValueType::Vec3:
            result += formatFloat(value.vec3Value.x) + "," + formatFloat(value.vec3Value.y) + "," +
                      formatFloat(value.vec3Value.z);
            break;
        }
    }
    return result;
}

std::string
formatVehicle2DWheels(const std::vector<hbn::editor::EditorWheeledVehicle2DWheelSettings>& wheels) {
    std::string result;
    for (const auto& wheel : wheels) {
        if (!result.empty()) {
            result += " ; ";
        }
        result += std::to_string(wheel.wheel) + " " + formatFloat(wheel.anchorA.x) + " " +
                  formatFloat(wheel.anchorA.y) + " " + formatFloat(wheel.anchorB.x) + " " +
                  formatFloat(wheel.anchorB.y) + " " + formatFloat(wheel.axis.x) + " " +
                  formatFloat(wheel.axis.y) + " " + formatFloat(wheel.frequency) + " " +
                  formatFloat(wheel.damping) + " " + (wheel.enableLimit ? "1" : "0") + " " +
                  formatFloat(wheel.minLimit) + " " + formatFloat(wheel.maxLimit) + " " +
                  (wheel.enableMotor ? "1" : "0") + " " + formatFloat(wheel.maxMotorTorque) + " " +
                  (wheel.drive ? "1" : "0");
    }
    return result;
}

bool parseVehicle2DWheels(std::string_view text,
                          std::vector<hbn::editor::EditorWheeledVehicle2DWheelSettings>& wheels) {
    wheels.clear();
    bool any = false;
    std::size_t begin = 0;
    while (begin <= text.size()) {
        const std::size_t end = text.find(';', begin);
        const std::string_view raw =
            end == std::string_view::npos ? text.substr(begin) : text.substr(begin, end - begin);
        const std::size_t first = raw.find_first_not_of(" \t\r\n");
        if (first != std::string_view::npos) {
            const std::size_t split = raw.find_first_of(" \t\r\n", first);
            if (split == std::string_view::npos) {
                return false;
            }
            std::uint64_t wheelId = 0;
            std::vector<float> values;
            if (!parseIntegerText(raw.substr(first, split - first), wheelId) ||
                !parseFloatList(raw.substr(split + 1), values) || values.size() != 14) {
                return false;
            }
            hbn::editor::EditorWheeledVehicle2DWheelSettings wheel;
            wheel.wheel = wheelId;
            wheel.anchorA = {values[0], values[1]};
            wheel.anchorB = {values[2], values[3]};
            wheel.axis = {values[4], values[5]};
            wheel.frequency = values[6];
            wheel.damping = values[7];
            wheel.enableLimit = values[8] != 0.0F;
            wheel.minLimit = values[9];
            wheel.maxLimit = values[10];
            wheel.enableMotor = values[11] != 0.0F;
            wheel.maxMotorTorque = values[12];
            wheel.drive = values[13] != 0.0F;
            wheels.push_back(wheel);
            any = true;
        }
        if (end == std::string_view::npos) {
            break;
        }
        begin = end + 1;
    }
    return any;
}

std::string
formatVehicleWheels(const std::vector<hbn::editor::EditorVehicleWheelSettings>& wheels) {
    std::string result;
    for (const auto& wheel : wheels) {
        if (!result.empty()) {
            result += " ; ";
        }
        result += formatFloat(wheel.position.x) + " " + formatFloat(wheel.position.y) + " " +
                  formatFloat(wheel.position.z) + " " + formatFloat(wheel.radius) + " " +
                  formatFloat(wheel.width) + " " + formatFloat(wheel.suspensionMinLength) + " " +
                  formatFloat(wheel.suspensionMaxLength) + " " + (wheel.steerable ? "1" : "0") +
                  " " + formatFloat(wheel.maxSteerAngle) + " " + formatFloat(wheel.brakeTorque) +
                  " " + formatFloat(wheel.handbrakeTorque) + " " +
                  formatFloat(wheel.suspensionFrequency) + " " +
                  formatFloat(wheel.suspensionDamping) + " " + formatFloat(wheel.tireFriction);
    }
    return result;
}

bool parseVehicleWheels(std::string_view text,
                        std::vector<hbn::editor::EditorVehicleWheelSettings>& wheels) {
    wheels.clear();
    bool any = false;
    std::size_t begin = 0;
    while (begin <= text.size()) {
        const std::size_t end = text.find(';', begin);
        const std::string_view segment =
            end == std::string_view::npos ? text.substr(begin) : text.substr(begin, end - begin);
        std::vector<float> values;
        if (!parseFloatList(segment, values)) {
            return false;
        }
        if (!values.empty()) {
            if (values.size() != 8 && values.size() != 14) {
                return false;
            }
            hbn::editor::EditorVehicleWheelSettings wheel;
            wheel.position = {values[0], values[1], values[2]};
            wheel.radius = values[3];
            wheel.width = values[4];
            wheel.suspensionMinLength = values[5];
            wheel.suspensionMaxLength = values[6];
            wheel.steerable = values[7] != 0.0F;
            if (values.size() == 14) {
                wheel.maxSteerAngle = values[8];
                wheel.brakeTorque = values[9];
                wheel.handbrakeTorque = values[10];
                wheel.suspensionFrequency = values[11];
                wheel.suspensionDamping = values[12];
                wheel.tireFriction = values[13];
            }
            wheels.push_back(wheel);
            any = true;
        }
        if (end == std::string_view::npos) {
            break;
        }
        begin = end + 1;
    }
    return any;
}

std::string formatCompoundParts(const std::vector<hbn::editor::EditorCompoundPartSettings>& parts) {
    std::string result;
    for (const auto& part : parts) {
        if (!result.empty()) {
            result += " ; ";
        }
        result += std::to_string(static_cast<int>(part.shape)) + " " + formatFloat(part.center.x) +
                  " " + formatFloat(part.center.y) + " " + formatFloat(part.center.z) + " " +
                  formatFloat(part.rotationDegrees.x) + " " + formatFloat(part.rotationDegrees.y) +
                  " " + formatFloat(part.rotationDegrees.z) + " " + formatFloat(part.size.x) + " " +
                  formatFloat(part.size.y) + " " + formatFloat(part.size.z);
    }
    return result;
}

bool parseCompoundParts(std::string_view text,
                        std::vector<hbn::editor::EditorCompoundPartSettings>& parts) {
    parts.clear();
    std::size_t begin = 0;
    while (begin <= text.size()) {
        const std::size_t end = text.find(';', begin);
        const std::string_view segment =
            end == std::string_view::npos ? text.substr(begin) : text.substr(begin, end - begin);
        std::vector<float> values;
        if (!parseFloatList(segment, values)) {
            return false;
        }
        if (!values.empty()) {
            if (values.size() != 10) {
                return false;
            }
            int shape = 0;
            if (values[0] < 0.0F || values[0] > 2.0F) {
                return false;
            }
            shape = static_cast<int>(values[0]);
            if (static_cast<float>(shape) != values[0]) {
                return false;
            }
            hbn::editor::EditorCompoundPartSettings part;
            part.shape = static_cast<hbn::CompoundPartShape>(shape);
            part.center = {values[1], values[2], values[3]};
            part.rotationDegrees = {values[4], values[5], values[6]};
            part.size = {values[7], values[8], values[9]};
            parts.push_back(part);
        }
        if (end == std::string_view::npos) {
            break;
        }
        begin = end + 1;
    }
    return true;
}

std::string formatCollider2DPoints(const std::vector<hbn::Vec2>& points) {
    std::string result;
    for (const hbn::Vec2 point : points) {
        if (!result.empty()) {
            result += " ; ";
        }
        result += formatFloat(point.x) + " " + formatFloat(point.y);
    }
    return result;
}

bool parseCollider2DPoints(std::string_view text, std::vector<hbn::Vec2>& points) {
    points.clear();
    std::size_t begin = 0;
    while (begin <= text.size()) {
        const std::size_t end = text.find(';', begin);
        const std::string_view segment =
            end == std::string_view::npos ? text.substr(begin) : text.substr(begin, end - begin);
        std::vector<float> values;
        if (!parseFloatList(segment, values)) {
            return false;
        }
        if (!values.empty()) {
            if (values.size() != 2) {
                return false;
            }
            points.push_back({values[0], values[1]});
        }
        if (end == std::string_view::npos) {
            break;
        }
        begin = end + 1;
    }
    return true;
}

std::string
formatVehicleTorqueCurve(const std::vector<hbn::editor::EditorVehicleTorquePoint>& points) {
    std::string result;
    for (const auto& point : points) {
        if (!result.empty()) {
            result += " ; ";
        }
        result += formatFloat(point.rpm) + " " + formatFloat(point.torqueRatio);
    }
    return result;
}

bool parseVehicleTorqueCurve(std::string_view text,
                             std::vector<hbn::editor::EditorVehicleTorquePoint>& points) {
    std::vector<float> values;
    if (!parseFloatList(text, values) || values.size() % 2 != 0) {
        return false;
    }
    points.clear();
    points.reserve(values.size() / 2);
    for (std::size_t index = 0; index < values.size(); index += 2) {
        points.push_back({values[index], values[index + 1]});
    }
    return true;
}

std::string formatBlendSamples(const std::vector<hbn::AnimationBlendSample>& samples) {
    std::string result;
    for (const hbn::AnimationBlendSample& sample : samples) {
        if (!result.empty()) {
            result += " ; ";
        }
        result += std::to_string(sample.clipIndex) + " " + formatFloat(sample.x) + " " +
                  formatFloat(sample.y);
    }
    return result;
}

bool parseBlendSamples(std::string_view text, std::vector<hbn::AnimationBlendSample>& samples) {
    std::vector<float> values;
    if (!parseFloatList(text, values) || values.size() % 3 != 0) {
        return false;
    }
    samples.clear();
    samples.reserve(values.size() / 3);
    for (std::size_t index = 0; index < values.size(); index += 3) {
        const float clip = values[index];
        if (!std::isfinite(clip) || clip < 0.0F || std::floor(clip) != clip ||
            clip > static_cast<float>(std::numeric_limits<std::int32_t>::max()) ||
            !std::isfinite(values[index + 1]) || !std::isfinite(values[index + 2])) {
            samples.clear();
            return false;
        }
        hbn::AnimationBlendSample sample;
        sample.clipIndex = static_cast<std::int32_t>(clip);
        sample.x = values[index + 1];
        sample.y = values[index + 2];
        samples.push_back(sample);
    }
    return true;
}

std::string formatIKTarget(const hbn::AnimationIKTarget& target) {
    return std::to_string(static_cast<int>(target.space)) + ":" +
           std::to_string(target.entity.value) + ":" + formatFloat(target.position.x) + " " +
           formatFloat(target.position.y) + " " + formatFloat(target.position.z) + " " +
           formatFloat(target.rotation.x) + " " + formatFloat(target.rotation.y) + " " +
           formatFloat(target.rotation.z) + " " + formatFloat(target.rotation.w) + " " +
           formatFloat(target.positionWeight) + " " + formatFloat(target.rotationWeight);
}

bool parseIKTarget(std::string_view text, hbn::AnimationIKTarget& target) {
    const std::size_t first = text.find(':');
    if (first == std::string_view::npos) {
        return false;
    }
    const std::size_t second = text.find(':', first + 1);
    if (second == std::string_view::npos) {
        return false;
    }
    int space = 0;
    std::uint64_t entity = 0;
    const auto [spaceEnd, spaceError] = std::from_chars(text.data(), text.data() + first, space);
    const auto [entityEnd, entityError] =
        std::from_chars(text.data() + first + 1, text.data() + second, entity);
    if (spaceError != std::errc{} || spaceEnd != text.data() + first ||
        entityError != std::errc{} || entityEnd != text.data() + second || space < 0 ||
        space > static_cast<int>(hbn::AnimationIKSpace::Entity)) {
        return false;
    }
    std::vector<float> values;
    if (!parseFloatList(text.substr(second + 1), values) || values.size() != 9) {
        return false;
    }
    target.space = static_cast<hbn::AnimationIKSpace>(space);
    target.entity = hbn::PersistentId(entity);
    target.position = hbn::Vec3{values[0], values[1], values[2]};
    target.rotation = hbn::Quat{values[3], values[4], values[5], values[6]};
    target.positionWeight = values[7];
    target.rotationWeight = values[8];
    return true;
}

std::string formatRigBones(const std::vector<hbn::AnimationBoneBinding>& bones) {
    std::string result;
    for (const hbn::AnimationBoneBinding& bone : bones) {
        if (!result.empty()) {
            result += " ; ";
        }
        result += std::to_string(static_cast<int>(bone.role)) + ":" + bone.bone;
    }
    return result;
}

bool parseRigBones(std::string_view text, std::vector<hbn::AnimationBoneBinding>& bones) {
    bones.clear();
    while (!text.empty()) {
        const std::size_t separator = text.find(';');
        const std::string_view item = text.substr(0, separator);
        const std::size_t colon = item.find(':');
        if (colon == std::string_view::npos) {
            bones.clear();
            return false;
        }
        int role = 0;
        const auto [end, parseError] = std::from_chars(item.data(), item.data() + colon, role);
        if (parseError != std::errc{} || end != item.data() + colon || role < 0 ||
            role > static_cast<int>(hbn::AnimationBoneRole::RightFoot)) {
            bones.clear();
            return false;
        }
        std::string_view name = item.substr(colon + 1);
        while (!name.empty() && std::isspace(static_cast<unsigned char>(name.front())) != 0) {
            name.remove_prefix(1);
        }
        while (!name.empty() && std::isspace(static_cast<unsigned char>(name.back())) != 0) {
            name.remove_suffix(1);
        }
        bones.push_back(hbn::AnimationBoneBinding{static_cast<hbn::AnimationBoneRole>(role),
                                                  std::string(name)});
        if (separator == std::string_view::npos) {
            break;
        }
        text.remove_prefix(separator + 1);
    }
    return true;
}

std::string formatRagdollBones(const std::vector<hbn::editor::EditorRagdollBoneSettings>& bones) {
    std::string result;
    for (const auto& bone : bones) {
        if (!result.empty()) {
            result += " ; ";
        }
        result += std::to_string(bone.entity) + " " + std::to_string(bone.parent) + " " +
                  formatFloat(bone.anchor.x) + " " + formatFloat(bone.anchor.y) + " " +
                  formatFloat(bone.anchor.z) + " " + formatFloat(bone.radius) + " " +
                  formatFloat(bone.halfHeight) + " " + formatFloat(bone.mass);
    }
    return result;
}

std::string
formatRagdollBonesJson(const std::vector<hbn::editor::EditorRagdollBoneSettings>& bones) {
    std::string result = "[";
    for (std::size_t index = 0; index < bones.size(); ++index) {
        const hbn::editor::EditorRagdollBoneSettings& bone = bones[index];
        if (index != 0) {
            result += ',';
        }
        result += "{\"entity\":" + std::to_string(bone.entity) +
                  ",\"parent\":" + std::to_string(bone.parent) + ",\"anchorX\":\"" +
                  formatFloat(bone.anchor.x) + "\",\"anchorY\":\"" + formatFloat(bone.anchor.y) +
                  "\",\"anchorZ\":\"" + formatFloat(bone.anchor.z) + "\",\"radius\":\"" +
                  formatFloat(bone.radius) + "\",\"halfHeight\":\"" + formatFloat(bone.halfHeight) +
                  "\",\"mass\":\"" + formatFloat(bone.mass) + "\"}";
    }
    result += ']';
    return result;
}

bool parseRagdollBones(std::string_view text,
                       std::vector<hbn::editor::EditorRagdollBoneSettings>& bones) {
    bones.clear();
    std::size_t index = 0;
    while (index < text.size()) {
        while (index < text.size() && (std::isspace(static_cast<unsigned char>(text[index])) != 0 ||
                                       text[index] == ',' || text[index] == ';')) {
            ++index;
        }
        if (index >= text.size()) {
            break;
        }
        std::vector<std::string_view> tokens;
        for (int token = 0; token < 8; ++token) {
            while (index < text.size() &&
                   std::isspace(static_cast<unsigned char>(text[index])) != 0) {
                ++index;
            }
            std::size_t end = index;
            while (end < text.size() && std::isspace(static_cast<unsigned char>(text[end])) == 0 &&
                   text[end] != ';' && text[end] != ',') {
                ++end;
            }
            if (end == index) {
                bones.clear();
                return false;
            }
            tokens.push_back(text.substr(index, end - index));
            index = end;
        }
        hbn::editor::EditorRagdollBoneSettings bone;
        std::int64_t parent = 0;
        if (!parseIntegerText(tokens[0], bone.entity) || !parseIntegerText(tokens[1], parent) ||
            parent < 0 || !parseFloat(tokens[2], bone.anchor.x) ||
            !parseFloat(tokens[3], bone.anchor.y) || !parseFloat(tokens[4], bone.anchor.z) ||
            !parseFloat(tokens[5], bone.radius) || !parseFloat(tokens[6], bone.halfHeight) ||
            !parseFloat(tokens[7], bone.mass)) {
            bones.clear();
            return false;
        }
        bone.parent = static_cast<std::uint64_t>(parent);
        bones.push_back(bone);
    }
    return !bones.empty();
}

bool parseIntegerList(std::string_view text, std::vector<std::int32_t>& values) {
    values.clear();
    std::size_t index = 0;
    while (index < text.size()) {
        while (index < text.size() && (std::isspace(static_cast<unsigned char>(text[index])) != 0 ||
                                       text[index] == ',' || text[index] == ';')) {
            ++index;
        }
        const std::size_t begin = index;
        while (index < text.size() && std::isspace(static_cast<unsigned char>(text[index])) == 0 &&
               text[index] != ',' && text[index] != ';') {
            ++index;
        }
        if (begin == index) {
            break;
        }
        std::int32_t value = 0;
        if (!parseIntegerText(text.substr(begin, index - begin), value)) {
            return false;
        }
        values.push_back(value);
    }
    return true;
}

std::string integerListText(const std::vector<std::int32_t>& values) {
    std::string result;
    for (const std::int32_t value : values) {
        if (!result.empty()) {
            result += " ";
        }
        result += std::to_string(value);
    }
    return result;
}

bool parseAssetGuid(std::string_view text, hbn::asset::AssetGuid& guid) {
    while (!text.empty() && std::isspace(static_cast<unsigned char>(text.front())) != 0) {
        text.remove_prefix(1);
    }
    while (!text.empty() && std::isspace(static_cast<unsigned char>(text.back())) != 0) {
        text.remove_suffix(1);
    }
    guid = {};
    if (text.empty()) {
        return true;
    }
    if (text.size() != 32) {
        return false;
    }
    const auto nibble = [](const char value) -> int {
        if (value >= '0' && value <= '9') {
            return value - '0';
        }
        if (value >= 'a' && value <= 'f') {
            return value - 'a' + 10;
        }
        if (value >= 'A' && value <= 'F') {
            return value - 'A' + 10;
        }
        return -1;
    };
    for (std::size_t index = 0; index < guid.bytes.size(); ++index) {
        const int high = nibble(text[index * 2]);
        const int low = nibble(text[index * 2 + 1]);
        if (high < 0 || low < 0) {
            guid = {};
            return false;
        }
        guid.bytes[index] = static_cast<std::uint8_t>((high << 4) | low);
    }
    return true;
}

bool parseAssetGuidList(std::string_view text, std::vector<hbn::asset::AssetGuid>& guids) {
    guids.clear();
    std::size_t index = 0;
    while (index < text.size()) {
        while (index < text.size() && (std::isspace(static_cast<unsigned char>(text[index])) != 0 ||
                                       text[index] == ',' || text[index] == ';')) {
            ++index;
        }
        const std::size_t begin = index;
        while (index < text.size() && std::isspace(static_cast<unsigned char>(text[index])) == 0 &&
               text[index] != ',' && text[index] != ';') {
            ++index;
        }
        if (begin == index) {
            break;
        }
        hbn::asset::AssetGuid guid;
        if (!parseAssetGuid(text.substr(begin, index - begin), guid)) {
            return false;
        }
        if (guid.valid()) {
            guids.push_back(guid);
        }
    }
    return true;
}

std::string assetGuidListText(const std::vector<hbn::asset::AssetGuid>& guids) {
    std::string result;
    for (const hbn::asset::AssetGuid guid : guids) {
        if (!result.empty()) {
            result += " ";
        }
        result += guid.toHex();
    }
    return result;
}

std::string scriptPropertyTypeName(const hbn::ScriptPropertyType type) {
    switch (type) {
    case hbn::ScriptPropertyType::Bool:
        return "bool";
    case hbn::ScriptPropertyType::Int:
        return "int";
    case hbn::ScriptPropertyType::Float:
        return "float";
    case hbn::ScriptPropertyType::String:
        return "string";
    case hbn::ScriptPropertyType::Vec2:
        return "vec2";
    case hbn::ScriptPropertyType::Vec3:
        return "vec3";
    case hbn::ScriptPropertyType::Vec4:
        return "vec4";
    case hbn::ScriptPropertyType::Guid:
        return "guid";
    }
    return "unknown";
}

bool scriptPropertyTypeFromText(const std::string_view text, hbn::ScriptPropertyType& type) {
    if (text == "bool") {
        type = hbn::ScriptPropertyType::Bool;
    } else if (text == "int") {
        type = hbn::ScriptPropertyType::Int;
    } else if (text == "float") {
        type = hbn::ScriptPropertyType::Float;
    } else if (text == "string") {
        type = hbn::ScriptPropertyType::String;
    } else if (text == "vec2") {
        type = hbn::ScriptPropertyType::Vec2;
    } else if (text == "vec3") {
        type = hbn::ScriptPropertyType::Vec3;
    } else if (text == "vec4") {
        type = hbn::ScriptPropertyType::Vec4;
    } else if (text == "guid") {
        type = hbn::ScriptPropertyType::Guid;
    } else {
        return false;
    }
    return true;
}

std::string scriptPropertyValueText(const hbn::ScriptProperty& property) {
    switch (property.type) {
    case hbn::ScriptPropertyType::Bool:
        return property.boolValue ? "1" : "0";
    case hbn::ScriptPropertyType::Int:
        return std::to_string(property.intValue);
    case hbn::ScriptPropertyType::Float:
        return formatFloat(property.floatValue);
    case hbn::ScriptPropertyType::String:
        return property.stringValue;
    case hbn::ScriptPropertyType::Vec2:
        return formatFloat(property.vec2Value.x) + " " + formatFloat(property.vec2Value.y);
    case hbn::ScriptPropertyType::Vec3:
        return formatFloat(property.vec3Value.x) + " " + formatFloat(property.vec3Value.y) + " " +
               formatFloat(property.vec3Value.z);
    case hbn::ScriptPropertyType::Vec4:
        return formatFloat(property.vec4Value.x) + " " + formatFloat(property.vec4Value.y) + " " +
               formatFloat(property.vec4Value.z) + " " + formatFloat(property.vec4Value.w);
    case hbn::ScriptPropertyType::Guid:
        return property.guidValue.toHex();
    }
    return {};
}

bool assetIndexFromElement(std::string_view elementId, std::size_t& index) {
    constexpr std::string_view prefix = "asset-";
    if (!elementId.starts_with(prefix) || elementId.starts_with("asset-dep-")) {
        return false;
    }
    elementId.remove_prefix(prefix.size());
    const auto parsed =
        std::from_chars(elementId.data(), elementId.data() + elementId.size(), index);
    return parsed.ec == std::errc{} && parsed.ptr == elementId.data() + elementId.size();
}
hbn::PersistentId hierarchyIdFromElement(std::string_view elementId) {
    constexpr std::string_view prefix = "hierarchy-";
    if (!elementId.starts_with(prefix)) {
        return hbn::PersistentId::invalid();
    }
    elementId.remove_prefix(prefix.size());
    hbn::PersistentId::Value value = 0;
    const auto result =
        std::from_chars(elementId.data(), elementId.data() + elementId.size(), value);
    if (result.ec != std::errc{} || result.ptr != elementId.data() + elementId.size()) {
        return hbn::PersistentId::invalid();
    }
    return hbn::PersistentId(value);
}
std::string buildLog(const hbn::editor::EditorConsole& console,
                     const hbn::editor::ScriptBuildPanel& panel) {
    std::string text;
    for (const hbn::editor::EditorLogEntry& entry : console.entries()) {
        switch (entry.severity) {
        case hbn::editor::EditorLogSeverity::Error:
            text += "[error] ";
            break;
        case hbn::editor::EditorLogSeverity::Warning:
            text += "[warn] ";
            break;
        default:
            break;
        }
        text += entry.text;
        text += '\n';
    }
    if (text.empty()) {
        if (!panel.lastBuild().output.empty()) {
            text = panel.lastBuild().output;
        } else if (!panel.status().output.empty()) {
            text = panel.status().output;
        } else {
            text = panel.lastBuild().success ? "build succeeded" : "not built";
        }
    }
    constexpr std::size_t kMaxLog = 12000;
    if (text.size() > kMaxLog) {
        text = text.substr(text.size() - kMaxLog);
    }
    return text;
}

hbg::asset::Mesh makeEditorCube(const std::uint32_t materialIndex = 0) {
    hbg::asset::Mesh mesh;
    mesh.name = "editor_cube";
    mesh.vertices.resize(8);
    mesh.vertices[0].position = hbg::Vec3(-0.5f, -0.5f, -0.5f);
    mesh.vertices[1].position = hbg::Vec3(0.5f, -0.5f, -0.5f);
    mesh.vertices[2].position = hbg::Vec3(0.5f, 0.5f, -0.5f);
    mesh.vertices[3].position = hbg::Vec3(-0.5f, 0.5f, -0.5f);
    mesh.vertices[4].position = hbg::Vec3(-0.5f, -0.5f, 0.5f);
    mesh.vertices[5].position = hbg::Vec3(0.5f, -0.5f, 0.5f);
    mesh.vertices[6].position = hbg::Vec3(0.5f, 0.5f, 0.5f);
    mesh.vertices[7].position = hbg::Vec3(-0.5f, 0.5f, 0.5f);
    mesh.indices = {0, 1, 2, 0, 2, 3, 4, 6, 5, 4, 7, 6, 0, 4, 5, 0, 5, 1,
                    3, 2, 6, 3, 6, 7, 0, 3, 7, 0, 7, 4, 1, 5, 6, 1, 6, 2};
    for (hbg::asset::MeshVertex& vertex : mesh.vertices) {
        vertex.tangent = hbg::Vec4(1.0f, 0.0f, 0.0f, 1.0f);
        vertex.texcoord0 = hbg::Vec2(0.5f, 0.5f);
        vertex.texcoord1 = hbg::Vec2(vertex.position.x + 0.5f, vertex.position.y + 0.5f);
    }
    mesh.hasTangents = true;
    mesh.hasUv0 = true;
    mesh.hasUv1 = true;
    mesh.bounds.min = hbg::Vec3(-0.5f, -0.5f, -0.5f);
    mesh.bounds.max = hbg::Vec3(0.5f, 0.5f, 0.5f);
    hbg::asset::SubMesh submesh;
    submesh.indexCount = static_cast<std::uint32_t>(mesh.indices.size());
    submesh.materialIndex = materialIndex;
    submesh.bounds = mesh.bounds;
    mesh.submeshes.push_back(submesh);
    return mesh;
}

hbg::asset::Mesh makeEditorGrid() {
    constexpr float halfExtent = 10.0F;
    constexpr float lineHalfWidth = 0.012F;
    constexpr float height = -0.5F;
    hbg::asset::Mesh mesh;
    mesh.name = "editor_grid";
    for (int line = -10; line <= 10; ++line) {
        for (int axis = 0; axis < 2; ++axis) {
            const float coordinate = static_cast<float>(line);
            const hbg::Vec3 corners[4] = {
                axis == 0 ? hbg::Vec3(-halfExtent, height, coordinate - lineHalfWidth)
                          : hbg::Vec3(coordinate - lineHalfWidth, height, -halfExtent),
                axis == 0 ? hbg::Vec3(halfExtent, height, coordinate - lineHalfWidth)
                          : hbg::Vec3(coordinate - lineHalfWidth, height, halfExtent),
                axis == 0 ? hbg::Vec3(halfExtent, height, coordinate + lineHalfWidth)
                          : hbg::Vec3(coordinate + lineHalfWidth, height, halfExtent),
                axis == 0 ? hbg::Vec3(-halfExtent, height, coordinate + lineHalfWidth)
                          : hbg::Vec3(coordinate + lineHalfWidth, height, -halfExtent)};
            const std::uint32_t base = static_cast<std::uint32_t>(mesh.vertices.size());
            for (const hbg::Vec3& corner : corners) {
                hbg::asset::MeshVertex vertex;
                vertex.position = corner;
                vertex.normal = hbg::Vec3(0.0F, 1.0F, 0.0F);
                vertex.tangent = hbg::Vec4(1.0F, 0.0F, 0.0F, 1.0F);
                mesh.vertices.push_back(vertex);
            }
            mesh.indices.push_back(base);
            mesh.indices.push_back(base + 1);
            mesh.indices.push_back(base + 2);
            mesh.indices.push_back(base);
            mesh.indices.push_back(base + 2);
            mesh.indices.push_back(base + 3);
        }
    }
    mesh.hasTangents = true;
    mesh.bounds.min = hbg::Vec3(-halfExtent, height - 0.01F, -halfExtent);
    mesh.bounds.max = hbg::Vec3(halfExtent, height + 0.01F, halfExtent);
    hbg::asset::SubMesh submesh;
    submesh.indexCount = static_cast<std::uint32_t>(mesh.indices.size());
    submesh.materialIndex = 5;
    submesh.bounds = mesh.bounds;
    mesh.submeshes.push_back(submesh);
    return mesh;
}

struct EditorKeyEvent {
    int key = 0;
    bool down = false;
    bool repeat = false;
};

struct EditorInputCapture {
    std::vector<EditorKeyEvent> keys;
    std::vector<std::uint32_t> chars;
};

EditorInputCapture g_inputCapture;

hbn::script::ScriptInputState pieScriptInputState(const hbn::InputSnapshot& snapshot) {
    hbn::script::ScriptInputState state;
    state.available = snapshot.available;
    state.moveX = snapshot.move.x;
    state.moveY = snapshot.move.y;
    state.jumpPressed = snapshot.jumpPressed;
    state.jumpHeld = snapshot.jumpHeld;
    state.jumpReleased = snapshot.jumpReleased;
    state.firePressed = snapshot.firePressed;
    state.fireHeld = snapshot.fireHeld;
    state.fireReleased = snapshot.fireReleased;
    state.frame = snapshot.frame;
    return state;
}

void onKeyEvent(GLFWwindow*, const int key, int, const int action, int) {
    if (action == GLFW_PRESS || action == GLFW_REPEAT) {
        g_inputCapture.keys.push_back(EditorKeyEvent{key, true, action == GLFW_REPEAT});
    } else if (action == GLFW_RELEASE) {
        g_inputCapture.keys.push_back(EditorKeyEvent{key, false, false});
    }
}

void onCharEvent(GLFWwindow*, const unsigned int codepoint) {
    g_inputCapture.chars.push_back(codepoint);
}

ImGuiKey editorImGuiKey(const int key) {
    if (key >= GLFW_KEY_A && key <= GLFW_KEY_Z) {
        return static_cast<ImGuiKey>(ImGuiKey_A + key - GLFW_KEY_A);
    }
    if (key >= GLFW_KEY_0 && key <= GLFW_KEY_9) {
        return static_cast<ImGuiKey>(ImGuiKey_0 + key - GLFW_KEY_0);
    }
    if (key >= GLFW_KEY_F1 && key <= GLFW_KEY_F12) {
        return static_cast<ImGuiKey>(ImGuiKey_F1 + key - GLFW_KEY_F1);
    }
    switch (key) {
    case GLFW_KEY_TAB:
        return ImGuiKey_Tab;
    case GLFW_KEY_LEFT:
        return ImGuiKey_LeftArrow;
    case GLFW_KEY_RIGHT:
        return ImGuiKey_RightArrow;
    case GLFW_KEY_UP:
        return ImGuiKey_UpArrow;
    case GLFW_KEY_DOWN:
        return ImGuiKey_DownArrow;
    case GLFW_KEY_PAGE_UP:
        return ImGuiKey_PageUp;
    case GLFW_KEY_PAGE_DOWN:
        return ImGuiKey_PageDown;
    case GLFW_KEY_HOME:
        return ImGuiKey_Home;
    case GLFW_KEY_END:
        return ImGuiKey_End;
    case GLFW_KEY_INSERT:
        return ImGuiKey_Insert;
    case GLFW_KEY_DELETE:
        return ImGuiKey_Delete;
    case GLFW_KEY_BACKSPACE:
        return ImGuiKey_Backspace;
    case GLFW_KEY_SPACE:
        return ImGuiKey_Space;
    case GLFW_KEY_ENTER:
    case GLFW_KEY_KP_ENTER:
        return ImGuiKey_Enter;
    case GLFW_KEY_ESCAPE:
        return ImGuiKey_Escape;
    case GLFW_KEY_APOSTROPHE:
        return ImGuiKey_Apostrophe;
    case GLFW_KEY_COMMA:
        return ImGuiKey_Comma;
    case GLFW_KEY_MINUS:
        return ImGuiKey_Minus;
    case GLFW_KEY_PERIOD:
        return ImGuiKey_Period;
    case GLFW_KEY_SLASH:
        return ImGuiKey_Slash;
    case GLFW_KEY_SEMICOLON:
        return ImGuiKey_Semicolon;
    case GLFW_KEY_EQUAL:
        return ImGuiKey_Equal;
    case GLFW_KEY_LEFT_BRACKET:
        return ImGuiKey_LeftBracket;
    case GLFW_KEY_BACKSLASH:
        return ImGuiKey_Backslash;
    case GLFW_KEY_RIGHT_BRACKET:
        return ImGuiKey_RightBracket;
    case GLFW_KEY_GRAVE_ACCENT:
        return ImGuiKey_GraveAccent;
    default:
        return ImGuiKey_None;
    }
}

std::optional<std::string> editorInputPathForGlfwKey(const int key) {
    if (key >= GLFW_KEY_A && key <= GLFW_KEY_Z) {
        return "<Keyboard>/" + std::string(1, static_cast<char>('a' + key - GLFW_KEY_A));
    }
    if (key >= GLFW_KEY_0 && key <= GLFW_KEY_9) {
        return "<Keyboard>/" + std::string(1, static_cast<char>('0' + key - GLFW_KEY_0));
    }
    if (key >= GLFW_KEY_F1 && key <= GLFW_KEY_F12) {
        return "<Keyboard>/f" + std::to_string(key - GLFW_KEY_F1 + 1);
    }
    switch (key) {
    case GLFW_KEY_SPACE:
        return "<Keyboard>/space";
    case GLFW_KEY_ESCAPE:
        return "<Keyboard>/escape";
    case GLFW_KEY_ENTER:
    case GLFW_KEY_KP_ENTER:
        return "<Keyboard>/enter";
    case GLFW_KEY_TAB:
        return "<Keyboard>/tab";
    case GLFW_KEY_BACKSPACE:
        return "<Keyboard>/backspace";
    case GLFW_KEY_INSERT:
        return "<Keyboard>/insert";
    case GLFW_KEY_DELETE:
        return "<Keyboard>/delete";
    case GLFW_KEY_HOME:
        return "<Keyboard>/home";
    case GLFW_KEY_END:
        return "<Keyboard>/end";
    case GLFW_KEY_PAGE_UP:
        return "<Keyboard>/pageUp";
    case GLFW_KEY_PAGE_DOWN:
        return "<Keyboard>/pageDown";
    case GLFW_KEY_LEFT:
        return "<Keyboard>/leftArrow";
    case GLFW_KEY_RIGHT:
        return "<Keyboard>/rightArrow";
    case GLFW_KEY_UP:
        return "<Keyboard>/upArrow";
    case GLFW_KEY_DOWN:
        return "<Keyboard>/downArrow";
    case GLFW_KEY_LEFT_SHIFT:
        return "<Keyboard>/leftShift";
    case GLFW_KEY_RIGHT_SHIFT:
        return "<Keyboard>/rightShift";
    case GLFW_KEY_LEFT_CONTROL:
        return "<Keyboard>/leftCtrl";
    case GLFW_KEY_RIGHT_CONTROL:
        return "<Keyboard>/rightCtrl";
    case GLFW_KEY_LEFT_ALT:
        return "<Keyboard>/leftAlt";
    case GLFW_KEY_RIGHT_ALT:
        return "<Keyboard>/rightAlt";
    default:
        return std::nullopt;
    }
}

enum class EditorShortcut {
    None,
    Undo,
    Redo,
    Duplicate,
    DeleteEntity,
    Focus,
    Play,
    Stop,
    SaveScene,
    OpenScene,
    SelectMode,
    MoveMode,
    RotateMode,
    ScaleMode,
    ToggleSpace,
    SelectAll,
    CaptureGpu
};

enum class GizmoMode { Select, Translate, Rotate, Scale };
enum class GizmoSpace { World, Local };

struct GizmoStartTransform {
    hbn::PersistentId id{};
    hbn::editor::EditorTransform transform;
};

EditorShortcut editorShortcut(const EditorKeyEvent& event, const hbg::WindowInput& input) {
    if (!event.down || event.repeat) {
        return EditorShortcut::None;
    }
    if (input.keyCtrl) {
        if (event.key == GLFW_KEY_Z) {
            return input.keyShift ? EditorShortcut::Redo : EditorShortcut::Undo;
        }
        if (event.key == GLFW_KEY_Y) {
            return EditorShortcut::Redo;
        }
        if (event.key == GLFW_KEY_D) {
            return EditorShortcut::Duplicate;
        }
        if (event.key == GLFW_KEY_S) {
            return EditorShortcut::SaveScene;
        }
        if (event.key == GLFW_KEY_O) {
            return EditorShortcut::OpenScene;
        }
        if (event.key == GLFW_KEY_A) {
            return EditorShortcut::SelectAll;
        }
        if (event.key == GLFW_KEY_F11) {
            return EditorShortcut::CaptureGpu;
        }
        return EditorShortcut::None;
    }
    switch (event.key) {
    case GLFW_KEY_DELETE:
        return EditorShortcut::DeleteEntity;
    case GLFW_KEY_F:
        return EditorShortcut::Focus;
    case GLFW_KEY_F5:
        return input.keyShift ? EditorShortcut::Stop : EditorShortcut::Play;
    case GLFW_KEY_ESCAPE:
        return EditorShortcut::Stop;
    case GLFW_KEY_Q:
        return EditorShortcut::SelectMode;
    case GLFW_KEY_W:
        return EditorShortcut::MoveMode;
    case GLFW_KEY_E:
        return EditorShortcut::RotateMode;
    case GLFW_KEY_R:
        return EditorShortcut::ScaleMode;
    case GLFW_KEY_L:
        return EditorShortcut::ToggleSpace;
    default:
        return EditorShortcut::None;
    }
}

} // namespace

int main(int argc, char** argv) {
    Options options;
    if (!parseOptions(argc, argv, options)) {
        return 1;
    }

    hbn::editor::ProjectConfig projectConfig;
    hbn::editor::EditorAssetImportConfig assetImportConfig;
    bool assetImportConfigured = false;
    bool projectLoaded = false;
    if (!options.projectFile.empty()) {
        std::string projectError;
        if (!projectConfig.load(options.projectFile, &projectError)) {
            std::fprintf(stderr, "editor project failed: %s\n", projectError.c_str());
        } else {
            projectLoaded = true;
            std::fprintf(stderr, "editor project loaded: %s\n", projectConfig.projectFile.c_str());

            hbn::editor::ToolchainConfig toolchain;
            bool toolchainLoaded = false;
            std::string toolchainError;
            if (!projectConfig.engine.toolchain.empty()) {
                toolchainLoaded = toolchain.load(
                    projectConfig.resolve(projectConfig.engine.toolchain), &toolchainError);
            } else {
                toolchainLoaded =
                    hbn::editor::ToolchainConfig::discover(argv[0], toolchain, &toolchainError);
                if (!toolchainLoaded && !projectConfig.projectRoot.empty()) {
                    const std::filesystem::path adjacent =
                        std::filesystem::path(projectConfig.projectRoot) / "hobi_toolchain.json";
                    std::error_code adjacentError;
                    if (std::filesystem::is_regular_file(adjacent, adjacentError)) {
                        toolchainLoaded = toolchain.load(adjacent.string(), &toolchainError);
                    }
                }
            }
            if (!toolchainLoaded && !projectConfig.engine.toolchain.empty()) {
                std::fprintf(stderr, "editor toolchain failed: %s\n", toolchainError.c_str());
            } else if (toolchainLoaded) {
                std::fprintf(stderr, "editor toolchain loaded: %s\n",
                             toolchain.toolchainFile.c_str());
            }

            const auto fillIfEmpty = [](std::string& target, const std::string& value) {
                if (target.empty() && !value.empty()) {
                    target = value;
                }
            };

            const std::string cooked = projectConfig.resolve(projectConfig.assets.cooked);
            const std::string root = projectConfig.assets.root.empty()
                                         ? cooked
                                         : projectConfig.resolve(projectConfig.assets.root);
            fillIfEmpty(options.assetsRoot, root);
            fillIfEmpty(options.sourceRoot, projectConfig.resolve(projectConfig.assets.source));
            if (options.sceneFile.empty() && !projectConfig.scene.empty()) {
                options.sceneFile = projectConfig.resolve(projectConfig.scene);
            }
            if (options.package == "hbn_sample") {
                fillIfEmpty(options.package, projectConfig.assets.package);
                fillIfEmpty(options.package, projectConfig.name);
            }
            if (options.packageVersion == "1.0.0") {
                fillIfEmpty(options.packageVersion, projectConfig.assets.version);
                fillIfEmpty(options.packageVersion, projectConfig.version);
            }
            if (options.packageOutput.empty() && !projectConfig.package.output.empty()) {
                options.packageOutput = projectConfig.resolve(projectConfig.package.output);
            }

            fillIfEmpty(options.scriptProject,
                        projectConfig.resolve(projectConfig.scripts.project));
            fillIfEmpty(options.scriptOutput, projectConfig.resolve(projectConfig.scripts.output));
            const std::string configuredAssembly =
                projectConfig.resolve(projectConfig.scripts.assembly);
            if (!configuredAssembly.empty()) {
                std::error_code assemblyError;
                if (std::filesystem::is_regular_file(configuredAssembly, assemblyError)) {
                    fillIfEmpty(options.scriptAssembly, configuredAssembly);
                }
            }
            fillIfEmpty(options.runtimeConfig,
                        projectConfig.resolve(projectConfig.scripts.runtimeConfig));
            fillIfEmpty(options.bootstrap, projectConfig.resolve(projectConfig.scripts.bootstrap));
            if (toolchainLoaded) {
                fillIfEmpty(options.packager, toolchain.packager);
                fillIfEmpty(options.gameExe, toolchain.game);
                fillIfEmpty(options.runtimeConfig, toolchain.scripting.runtimeConfig);
                fillIfEmpty(options.bootstrap, toolchain.scripting.bootstrap);
            }
            if (options.scriptAssembly.empty() && !options.scriptProject.empty() &&
                !options.scriptOutput.empty()) {
                const std::filesystem::path candidate =
                    std::filesystem::path(options.scriptOutput) /
                    (std::filesystem::path(options.scriptProject).stem().string() + ".dll");
                std::error_code scriptError;
                if (std::filesystem::is_regular_file(candidate, scriptError)) {
                    options.scriptAssembly = candidate.string();
                }
            }

            assetImportConfig.projectRoot = projectConfig.projectRoot;
            assetImportConfig.sourceRoot = projectConfig.assets.source;
            assetImportConfig.cookedRoot = projectConfig.assets.cooked;
            assetImportConfig.database = projectConfig.assets.database;
            assetImportConfig.importRules = projectConfig.assets.importRules;
            assetImportConfig.packConfig = projectConfig.parcel.packConfig.config.empty()
                                               ? projectConfig.assets.packConfig
                                               : projectConfig.parcel.packConfig.config;
            assetImportConfig.target = projectConfig.parcel.importConfig.target;
            assetImportConfig.jobs =
                static_cast<std::uint32_t>(std::max(1, projectConfig.parcel.importConfig.jobs));
            assetImportConfig.variants = projectConfig.assets.variants;
            assetImportConfig.variantGroups = projectConfig.assets.variantGroups;
            assetImportConfigured =
                !assetImportConfig.sourceRoot.empty() && !assetImportConfig.cookedRoot.empty();
        }
    }
    if (options.packageOutput.empty()) {
        options.packageOutput = "build/package/" + options.package;
    }
    if (!assetImportConfigured && !options.sourceRoot.empty() && !options.assetsRoot.empty()) {
        std::error_code projectRootError;
        assetImportConfig.projectRoot = std::filesystem::current_path(projectRootError).string();
        assetImportConfig.sourceRoot = options.sourceRoot;
        assetImportConfig.cookedRoot = options.assetsRoot;
        assetImportConfig.database =
            (std::filesystem::path(options.assetsRoot) / "import.db").string();
        assetImportConfig.packConfig =
            (std::filesystem::path(options.assetsRoot) / "pack.json").string();
        assetImportConfigured = true;
    }

    hbg::log::init();
    const std::filesystem::path executableDirectory = editorExecutableDirectory(argv[0]);
    std::error_code settingsPathError;
    const std::filesystem::path settingsPath =
        std::filesystem::current_path(settingsPathError) / "editor-settings.ini";
    const std::string settingsPathString =
        settingsPathError ? std::string("editor-settings.ini") : settingsPath.string();

    hbn::editor::EditorSettings editorSettings;
    bool settingsFound = false;
    std::string settingsError;
    if (!hbn::editor::loadEditorSettings(settingsPathString, editorSettings, &settingsFound,
                                         &settingsError)) {
        std::fprintf(stderr, "editor settings unavailable: %s\n", settingsError.c_str());
    }
    const hbn::editor::EditorLanguageResolution language = hbn::editor::resolveEditorLanguage(
        options.editorLanguage, editorSettings, settingsFound, hbn::platform::systemLocale());
    std::string startupLanguage = language.language;
    bool persistLanguage = language.persist;
    bool startupLanguageUsable = true;
    std::string startupFontPath;
    if (editorLanguageUsesCjk(startupLanguage)) {
        startupFontPath = findEditorCjkFont(options, executableDirectory.string());
        if (startupFontPath.empty()) {
            std::fprintf(stderr, "editor CJK font unavailable; falling back to English\n");
            startupLanguage = "en";
            startupLanguageUsable = false;
        }
    }
    std::string languageError;
    if (!hbn::editor::setEditorLanguage(startupLanguage, options.editorL10nPath, &languageError)) {
        std::fprintf(stderr, "editor localization unavailable: %s\n", languageError.c_str());
        startupLanguageUsable = false;
        startupFontPath.clear();
        std::string fallbackError;
        hbn::editor::setEditorLanguage("en", options.editorL10nPath, &fallbackError);
    }
    std::string editorWindowTitle = tr("hobi_new editor");
    if (projectLoaded) {
        editorWindowTitle += " - ";
        editorWindowTitle +=
            projectConfig.name.empty() ? std::string("project") : projectConfig.name;
        if (!projectConfig.scene.empty()) {
            editorWindowTitle += " - ";
            editorWindowTitle += std::filesystem::path(projectConfig.scene).filename().string();
        }
    }
    std::string jobsError;
    if (!hbn::jobs::initializeFromEnvironment(&jobsError)) {
        std::fprintf(stderr, "job system initialization failed: %s\n", jobsError.c_str());
        hbg::log::shutdown();
        return 1;
    }
    struct JobsShutdown {
        ~JobsShutdown() { hbn::jobs::shutdown(); }
    };
    const JobsShutdown jobsShutdown;
    (void)jobsShutdown;
    hbg::Window window;
    hbg::WindowDesc windowDesc;
    windowDesc.width = options.width;
    windowDesc.height = options.height;
    windowDesc.title = editorWindowTitle;
    if (!window.init(windowDesc)) {
        hbg::log::shutdown();
        std::fprintf(stderr, "editor window initialization failed\n");
        return 77;
    }

    glfwSetKeyCallback(window.glfwWindow(), onKeyEvent);
    glfwSetCharCallback(window.glfwWindow(), onCharEvent);

    hbn::editor::EditorViewportCamera viewportCamera;
    GizmoMode gizmoMode = GizmoMode::Translate;
    GizmoSpace gizmoSpace = GizmoSpace::World;
    bool showPhysics2DGizmos = true;
    [[maybe_unused]] bool physics2DContinuous = true;
    bool showDebugDraw = true;
    bool debugDrawDepthTest = true;
    double editorTimeScale = 1.0;
    bool editorPaused = false;
    bool multiSelectEnabled = false;
    bool additiveSelection = false;
    constexpr std::uint64_t kEditorPrimitiveIdBase = 1ull << 40;
    hbg::render::RenderScene scene;
    hbg::render::Camera camera;
    camera.name = "editor-camera";
    float editorViewportAspect =
        static_cast<float>(window.width()) / static_cast<float>(std::max(1, window.height()));
    camera.aspect = editorViewportAspect;
    auto updateEditorCamera = [&]() {
        const hbn::Vec3 position = viewportCamera.position();
        const hbn::Vec3 target = viewportCamera.target();
        camera.world = hbg::inverse(hbg::lookAtRH(hbg::Vec3(position.x, position.y, position.z),
                                                  hbg::Vec3(target.x, target.y, target.z),
                                                  hbg::Vec3(0.0F, 1.0F, 0.0F)));
        camera.aspect = editorViewportAspect;
        if (!scene.cameras.empty()) {
            camera.clearColor = scene.cameras.front().clearColor;
            scene.cameras.front() = camera;
        }
    };
    updateEditorCamera();
    scene.cameras.push_back(camera);
    hbg::render::Light light;
    light.name = "editor-sun";
    light.type = hbg::render::LightType::Directional;
    light.castShadows = false;
    scene.lights.push_back(light);

    scene.meshes.push_back(makeEditorCube(0));
    scene.meshIds.push_back(kEditorPrimitiveIdBase + 1);
    hbg::asset::Material material;
    material.name = "editor_unlit";
    material.type = hbg::asset::MaterialType::Unlit;
    material.baseColorFactor = hbg::Vec4(0.20f, 0.65f, 0.95f, 1.0f);
    scene.materials.push_back(std::move(material));
    scene.materialIds.push_back(kEditorPrimitiveIdBase + 1);
    scene.meshes.push_back(makeEditorCube(1));
    scene.meshIds.push_back(kEditorPrimitiveIdBase + 2);
    hbg::asset::Material selectedMaterial;
    selectedMaterial.name = "editor_selected";
    selectedMaterial.type = hbg::asset::MaterialType::Unlit;
    selectedMaterial.baseColorFactor = hbg::Vec4(1.0f, 0.62f, 0.18f, 1.0f);
    scene.materials.push_back(std::move(selectedMaterial));
    scene.materialIds.push_back(kEditorPrimitiveIdBase + 2);
    scene.meshes.push_back(makeEditorCube(2));
    scene.meshIds.push_back(kEditorPrimitiveIdBase + 3);
    hbg::asset::Material gizmoXMaterial;
    gizmoXMaterial.name = "editor_gizmo_x";
    gizmoXMaterial.type = hbg::asset::MaterialType::Unlit;
    gizmoXMaterial.baseColorFactor = hbg::Vec4(0.95f, 0.20f, 0.20f, 1.0f);
    scene.materials.push_back(std::move(gizmoXMaterial));
    scene.materialIds.push_back(kEditorPrimitiveIdBase + 3);
    scene.meshes.push_back(makeEditorCube(3));
    scene.meshIds.push_back(kEditorPrimitiveIdBase + 4);
    hbg::asset::Material gizmoYMaterial;
    gizmoYMaterial.name = "editor_gizmo_y";
    gizmoYMaterial.type = hbg::asset::MaterialType::Unlit;
    gizmoYMaterial.baseColorFactor = hbg::Vec4(0.30f, 0.90f, 0.30f, 1.0f);
    scene.materials.push_back(std::move(gizmoYMaterial));
    scene.materialIds.push_back(kEditorPrimitiveIdBase + 4);
    scene.meshes.push_back(makeEditorCube(4));
    scene.meshIds.push_back(kEditorPrimitiveIdBase + 5);
    hbg::asset::Material gizmoZMaterial;
    gizmoZMaterial.name = "editor_gizmo_z";
    gizmoZMaterial.type = hbg::asset::MaterialType::Unlit;
    gizmoZMaterial.baseColorFactor = hbg::Vec4(0.25f, 0.45f, 1.0f, 1.0f);
    scene.materials.push_back(std::move(gizmoZMaterial));
    scene.materialIds.push_back(kEditorPrimitiveIdBase + 5);
    scene.meshes.push_back(makeEditorGrid());
    scene.meshIds.push_back(kEditorPrimitiveIdBase + 6);
    hbg::asset::Material gridMaterial;
    gridMaterial.name = "editor_grid";
    gridMaterial.type = hbg::asset::MaterialType::Unlit;
    gridMaterial.baseColorFactor = hbg::Vec4(0.30f, 0.34f, 0.40f, 1.0f);
    scene.materials.push_back(std::move(gridMaterial));
    scene.materialIds.push_back(kEditorPrimitiveIdBase + 6);
    hbg::render::RenderObject object;
    object.name = "PlayerCube";
    object.meshIndex = 0;
    object.world = hbg::Mat4::identity();
    object.prevWorld = object.world;
    object.worldBounds = scene.meshes.front().bounds;
    scene.objects.push_back(object);
    scene.bounds = scene.meshes.front().bounds;

    hbn::render::RenderDeviceConfig deviceConfig;
    deviceConfig.nativeWindow = window.nativeHandle();
    deviceConfig.width = static_cast<std::uint16_t>(window.width());
    deviceConfig.height = static_cast<std::uint16_t>(window.height());
    deviceConfig.vsync = false;
    if (const hbn::Result<std::string> data = hbn::platform::userDataDirectory("hobi_new");
        data.hasValue()) {
        deviceConfig.psoCacheDirectory =
            (std::filesystem::path(data.value()) / "cache" / "pso").string();
    }
    hbn::render::RenderDevice device;
    std::string error;
    if (!device.initialize(deviceConfig, scene, &error)) {
        window.shutdown();
        hbg::log::shutdown();
        std::fprintf(stderr, "editor render initialization failed: %s\n", error.c_str());
        return 77;
    }

    hbn::audio::AudioService editorAudio;
    if (!editorAudio.initialize(&error)) {
        std::fprintf(stderr, "editor audio unavailable: %s\n", error.c_str());
    }

    EditorUiStore ui;
    ui.setValue("scene-path",
                options.sceneFile.empty() ? "editor_scene.hbnscene" : options.sceneFile);
    ui.setValue("prefab-path", "prefab.hbnprefab");
    ui.setValue("component-type", "Camera");
    ui.setValue("new-script-property-type", "bool");
    hbn::script::ScriptService service;
    bool serviceReady = false;
    if (!options.runtimeConfig.empty() && !options.bootstrap.empty()) {
        hbn::script::ScriptServiceConfig serviceConfig;
        serviceConfig.runtimeConfigPath = options.runtimeConfig;
        serviceConfig.bootstrapAssemblyPath = options.bootstrap;
        serviceReady = service.initialize(serviceConfig, &error);
        if (!serviceReady) {
            std::fprintf(stderr, "editor script service failed: %s\n", error.c_str());
        }
    }
    if (serviceReady && !options.scriptAssembly.empty()) {
        const std::vector<std::byte> assembly = readScriptAssembly(options.scriptAssembly, &error);
        if (assembly.empty() || !service.loadProject(assembly, &error)) {
            std::fprintf(stderr, "editor script assembly failed: %s\n", error.c_str());
        }
    }

    hbn::InputService pieInput;
    bool pieInputReady = false;
    {
        hbn::InputConfig inputConfig;
        inputConfig.enableInHeadless = true;
        inputConfig.requireActionAsset = false;
        inputConfig.localPlayers =
            static_cast<std::uint32_t>(std::max(projectConfig.input.players, 1));
        if (!projectConfig.input.defaultMap.empty()) {
            inputConfig.defaultActionMap = projectConfig.input.defaultMap;
        }
        if (!projectConfig.input.cooked.empty()) {
            inputConfig.actionAssetPath = projectConfig.resolve(projectConfig.input.cooked);
        } else if (!projectConfig.input.asset.empty()) {
            inputConfig.actionAssetPath = projectConfig.resolve(projectConfig.input.asset);
        }
        if (!projectConfig.input.overrides.empty()) {
            inputConfig.bindingOverridesPath = projectConfig.resolve(projectConfig.input.overrides);
        }
        std::string inputError;
        pieInputReady = pieInput.initialize(inputConfig, nullptr, &inputError);
        if (!pieInputReady) {
            std::fprintf(stderr, "PIE input unavailable: %s\n", inputError.c_str());
        }
    }

    hbn::editor::EditorInputPanel inputPanel;
    std::string inputPanelMessage;
    std::string selectedInputAction;
    [[maybe_unused]] int inputCaptureMouseDelay = 0;
    {
        std::string inputAssetPath;
        if (!projectConfig.input.cooked.empty()) {
            inputAssetPath = projectConfig.resolve(projectConfig.input.cooked);
        } else if (!projectConfig.input.asset.empty()) {
            inputAssetPath = projectConfig.resolve(projectConfig.input.asset);
        }
        std::string inputOverridesPath;
        if (!projectConfig.input.overrides.empty()) {
            inputOverridesPath = projectConfig.resolve(projectConfig.input.overrides);
        } else if (!projectConfig.projectRoot.empty()) {
            inputOverridesPath =
                (std::filesystem::path(projectConfig.projectRoot) / "user/input/bindings.json")
                    .string();
        } else {
            inputOverridesPath = "input-overrides.json";
        }
        std::string inputPanelError;
        if (!inputPanel.load(inputAssetPath, inputOverridesPath, &inputPanelError)) {
            inputPanelMessage = "Input panel: " + inputPanelError;
            std::fprintf(stderr, "editor input panel unavailable: %s\n", inputPanelError.c_str());
        }
    }

    hbn::World editorWorld;
    hbn::render::installDebugDraw(editorWorld);
    hbn::plugin::PluginManager editorPlugins(editorWorld);
    std::vector<std::unique_ptr<hbn::plugin::sandbox::SandboxPluginRuntime>> editorSandboxPlugins;
    std::string pluginStartupMessage;
    hbn::PersistentId rootId;
    hbn::PersistentId initialSelection;
    std::string startupSceneMessage;
    bool sceneLoaded = false;
    if (!options.sceneFile.empty() && std::filesystem::exists(options.sceneFile)) {
        std::string sceneError;
        const std::vector<std::byte> sceneBytes = readBinaryFile(options.sceneFile, &sceneError);
        if (!sceneBytes.empty() &&
            hbn::editor::EditorSceneSnapshot::restore(sceneBytes, editorWorld, &sceneError)) {
            sceneLoaded = true;
        } else {
            startupSceneMessage = "scene load failed: " + sceneError;
            std::fprintf(stderr, "editor scene load failed: %s\n", sceneError.c_str());
        }
    } else if (!options.sceneFile.empty()) {
        startupSceneMessage = "scene file not found; using demo scene";
    }
    if (sceneLoaded) {
        std::fprintf(stderr, "editor scene loaded: %s\n", options.sceneFile.c_str());
        for (const entt::entity entity : editorWorld.registry().view<const hbn::PersistentId>()) {
            const hbn::PersistentId id = editorWorld.persistentId(entity);
            if (!id.valid()) {
                continue;
            }
            const auto* parent = editorWorld.registry().try_get<hbn::Parent>(entity);
            const bool isRoot = parent == nullptr || parent->value == entt::null ||
                                !editorWorld.registry().valid(parent->value);
            if (isRoot && (!rootId.valid() || id.value < rootId.value)) {
                rootId = id;
            }
            if (!initialSelection.valid() || id.value < initialSelection.value) {
                initialSelection = id;
            }
        }
        if (!rootId.valid()) {
            rootId = initialSelection;
        }
    } else {
        rootId = editorWorld.commands().create({}, [&editorWorld](const entt::entity entity) {
            editorWorld.registry().emplace<hbn::Name>(entity, hbn::Name{"Scene"});
        });
        editorWorld.endFrame(0.0F);
        initialSelection = editorWorld.commands().create(
            rootId, [&editorWorld, &options](const entt::entity entity) {
                editorWorld.registry().emplace<hbn::Name>(entity, hbn::Name{"Player"});
                editorWorld.registry().emplace<hbn::LocalTransform>(entity, hbn::LocalTransform{});
                if (!options.scriptClass.empty()) {
                    hbn::Script script;
                    script.className = options.scriptClass;
                    editorWorld.registry().emplace<hbn::Script>(entity, std::move(script));
                }
            });
        editorWorld.endFrame(0.0F);
    }

#if defined(HBN_EDITOR_HAS_NAV)
    std::unique_ptr<hbn::nav::NavMeshService> editorNavMesh;
    std::vector<hbn::Vec3> editorNavLines;
    std::vector<hbn::nav::NavTileInfo> editorNavTiles;
    if (!options.navMeshFile.empty()) {
        std::string navError;
        const std::vector<std::byte> navBytes = readBinaryFile(options.navMeshFile, &navError);
        editorNavMesh = std::make_unique<hbn::nav::NavMeshService>();
        if (navBytes.empty() || !editorNavMesh->load(navBytes, &navError) ||
            !editorNavMesh->debugLines(editorNavLines)) {
            editorNavMesh.reset();
            editorNavLines.clear();
            editorNavTiles.clear();
            std::fprintf(stderr, "editor navmesh load failed: %s\n", navError.c_str());
        } else {
            editorNavTiles = editorNavMesh->tiles();
        }
    }
#endif

    if (options.pluginsEnabled) {
        if (!options.pluginManifest.empty()) {
            const auto discovered = editorPlugins.discover(options.pluginManifest);
            if (!discovered) {
                pluginStartupMessage = "plugin manifest failed: " + discovered.error();
            } else {
                const auto loaded = editorPlugins.loadEnabled();
                if (!loaded) {
                    pluginStartupMessage = "plugin load failed: " + loaded.error();
                }
            }
        }
        for (const std::string& pluginPath : options.pluginPaths) {
            const auto loaded = editorPlugins.load(pluginPath);
            if (!loaded) {
                pluginStartupMessage = "plugin load failed: " + pluginPath + ": " + loaded.error();
            }
        }
        editorWorld.flushStructural();
    }

    hbn::editor::EditorHierarchy hierarchy(editorWorld);
    if (initialSelection.valid()) {
        (void)hierarchy.select(initialSelection);
    }
    hbn::editor::EditorInspector inspector(editorWorld);
    const auto selectedGizmoOrigin = [&]() {
        hbn::Vec3 origin{};
        std::size_t count = 0;
        for (const hbn::PersistentId id : hierarchy.selection()) {
            hbn::editor::EditorTransform transform;
            if (!inspector.read(id, transform)) {
                continue;
            }
            origin.x += transform.position.x;
            origin.y += transform.position.y;
            origin.z += transform.position.z;
            ++count;
        }
        if (count == 0) {
            return origin;
        }
        const float inverseCount = 1.0F / static_cast<float>(count);
        origin.x *= inverseCount;
        origin.y *= inverseCount;
        origin.z *= inverseCount;
        return origin;
    };
    hbn::editor::EditorCommandStack history;
    hbn::editor::EditorEntityOps entityOps(editorWorld);
    hbn::editor::EditorAssetDrop assetDrop(editorWorld);
    hbn::editor::EditorPrefabPanel prefabPanel;
#if defined(HBN_EDITOR_HAS_TERRAIN)
    hbn::terrain::TerrainHeightSampler pieTerrainHeight;
    hbn::terrain::TerrainEditor terrainEditor;
    std::array<char, 512> terrainEditorPath{};
    std::array<char, 512> terrainEditorSavePath{};
    std::string terrainEditorStatus;
    [[maybe_unused]] float terrainPaintX = 0.0f;
    [[maybe_unused]] float terrainPaintZ = 0.0f;
    bool terrainViewportPaint = false;
    bool terrainViewportPainting = false;
    bool terrainBrushValid = false;
#endif
#if defined(HBN_EDITOR_HAS_STREAMING)
    hbn::streaming::WorldPartitionPanel worldPartitionPanel;
    hbn::streaming::WorldPartitionCellEditor worldCellEditor;
    std::uint16_t worldPartitionSelectedSlot = 0;
    std::string worldPartitionStatus;
    std::string worldCellStatus;
    std::unique_ptr<hbn::streaming::StreamingService> pieStreaming;
    std::unique_ptr<hbn::streaming::ICellSceneSource> pieCellSource;
#if defined(HBN_EDITOR_HAS_VEGETATION)
    std::unique_ptr<hbn::vegetation::VegetationRuntime> pieVegetation;
    std::string pieVegetationStatus;
    hbn::vegetation::VegetationDensityEditor vegetationDensityEditor;
    std::array<char, 512> vegetationDensityPath{};
    std::array<char, 512> vegetationDensitySavePath{};
    std::string vegetationDensityStatus;
    int vegetationDensityLayer = 0;
    int vegetationDensityWidth = 1024;
    int vegetationDensityHeight = 1024;
    float vegetationPaintU = 0.5f;
    float vegetationPaintV = 0.5f;
    bool vegetationViewportPaint = false;
    bool vegetationViewportErase = false;
    bool vegetationViewportPainting = false;
    bool vegetationBrushValid = false;
    float vegetationDensityOriginX = 0.0f;
    float vegetationDensityOriginZ = 0.0f;
    float vegetationDensityExtent = 128.0f;
#endif
    hbn::scene::SceneLoader pieCellLoader;
    std::string pieStreamingStatus;
    std::string worldStreamingControlStatus;
    bool pieStreamingErrorReported = false;
    const auto worldSceneRoot = [&]() -> std::string {
        const std::filesystem::path worldPath(options.worldFile);
        return worldPath.has_parent_path() ? worldPath.parent_path().string() : ".";
    };
    if (!options.worldFile.empty()) {
        std::string worldError;
        const std::vector<std::byte> worldBytes = readBinaryFile(options.worldFile, &worldError);
        if (worldBytes.empty()) {
            worldPartitionStatus = worldError;
        } else if (!worldPartitionPanel.loadManifestBytes(worldBytes, &worldError)) {
            worldPartitionStatus = worldError;
        } else {
            worldPartitionStatus =
                "loaded " + std::to_string(worldPartitionPanel.rows().size()) + " cells";
            if (!worldPartitionPanel.rows().empty()) {
                worldPartitionSelectedSlot = worldPartitionPanel.rows().front().slot;
            }
        }
    }
#endif
    hbn::editor::EditorPieSession pie;
    std::unique_ptr<hbn::plugin::PluginManager> piePlugins;
    hbn::editor::EditorPluginPanel pluginPanel;
    hbn::editor::EditorSpriteEditorWindow spriteEditorWindow;
    hbn::editor::EditorVfxEditorWindow vfxEditorWindow;
    hbn::editor::EditorTimelineWindow timelineEditorWindow;
    hbn::editor::AnimatorEditorWindow animatorEditorWindow;
    hbn::editor::ClipEditorWindow clipEditorWindow;
    hbn::editor::AvatarMaskEditorWindow avatarMaskEditorWindow;
    hbn::editor::MaterialEditorWindow materialEditorWindow;
    const auto timelineFiles = hbn::platform::createFileSystem();
    timelineEditorWindow.setFileSystem(timelineFiles.get());
    animatorEditorWindow.setFileSystem(timelineFiles.get());
    clipEditorWindow.setFileSystem(timelineFiles.get());
    avatarMaskEditorWindow.setFileSystem(timelineFiles.get());
    avatarMaskEditorWindow.setTargetAnimator(&animatorEditorWindow.document(), 0);
    materialEditorWindow.setFileSystem(timelineFiles.get());
    vfxEditorWindow.setAssetRoot(options.assetsRoot);
    vfxEditorWindow.setApplyToSelectionCallback(
        [&](const std::string& sourcePath, std::string* error) {
            if (!hierarchy.selected().valid()) {
                if (error != nullptr) {
                    *error = "select an entity with a VfxEmitter first";
                }
                return false;
            }
            return assetDrop.assignVfxAsset(hierarchy.selected(), options.assetsRoot, sourcePath,
                                            error);
        });
    const auto setActiveWorld = [&](hbn::World& world) {
        hierarchy.setWorld(world);
        inspector.setWorld(world);
        entityOps.setWorld(world);
        assetDrop.setWorld(world);
    };
    const auto activeWorld = [&]() -> hbn::World& {
#if defined(HBN_EDITOR_HAS_STREAMING)
        if (hbn::World* cellWorld = worldCellEditor.world(); cellWorld != nullptr) {
            return *cellWorld;
        }
#endif
        hbn::World* prefabWorld = prefabPanel.editWorld();
        return prefabWorld != nullptr ? *prefabWorld : editorWorld;
    };
    timelineEditorWindow.setRecordSampler(
        [&](hbn::editor::TimelineRecordingSession& session, const double time, std::string* error) {
            const hbn::PersistentId selected = hierarchy.selected();
            if (!selected.valid()) {
                if (error != nullptr) {
                    *error = "select an entity with a LocalTransform before recording";
                }
                return false;
            }
            return hbn::editor::recordLocalTransform(activeWorld(), selected, time, session, error);
        });
    const auto activeRoot = [&]() -> hbn::PersistentId {
#if defined(HBN_EDITOR_HAS_STREAMING)
        if (worldCellEditor.editing()) {
            return worldCellEditor.root();
        }
#endif
        return prefabPanel.editing() ? prefabPanel.editRoot() : rootId;
    };
    const auto activePluginManager = [&]() -> hbn::plugin::PluginManager& {
        return piePlugins ? *piePlugins : editorPlugins;
    };
    const auto pluginStateName = [](hbn::plugin::PluginState state) -> const char* {
        switch (state) {
        case hbn::plugin::PluginState::Unloaded:
            return "Unloaded";
        case hbn::plugin::PluginState::Loading:
            return "Loading";
        case hbn::plugin::PluginState::Active:
            return "Active";
        case hbn::plugin::PluginState::Suspended:
            return "Suspended";
        case hbn::plugin::PluginState::Quiescing:
            return "Quiescing";
        case hbn::plugin::PluginState::Failed:
            return "Failed";
        }
        return "Unknown";
    };
    hbn::editor::EditorPluginActions pluginActions;
    pluginActions.refresh = [&activePluginManager, &pluginStateName, &editorSandboxPlugins]() {
        std::vector<hbn::editor::EditorPluginView> views;
        for (const hbn::plugin::PluginStatus& status : activePluginManager().statuses()) {
            hbn::editor::EditorPluginView view;
            view.name = status.info.name;
            view.version = status.info.version;
            view.path = status.info.path;
            view.state = pluginStateName(status.state);
            view.lastError = status.lastError;
            view.apiVersion = status.info.apiVersion;
            view.entities = status.stats.entities;
            view.componentTypes = status.stats.componentTypes;
            view.componentBytes = status.stats.componentBytes;
            view.systems = status.stats.systems;
            view.assets = status.stats.assets;
            view.assetTypes = status.stats.assetTypes;
            view.maxEntities = status.limits.maxEntities;
            view.maxComponentTypes = status.limits.maxComponentTypes;
            view.maxComponentBytes = status.limits.maxComponentBytes;
            view.maxSystems = status.limits.maxSystems;
            view.maxAssets = status.limits.maxAssets;
            view.maxSystemUpdateMs = status.limits.maxSystemUpdateMs;
            view.maxConsecutiveOverBudget = status.limits.maxConsecutiveOverBudget;
            view.componentAllocations.reserve(status.componentAllocations.size());
            for (const hbn::plugin::ForeignComponentAllocation& allocation :
                 status.componentAllocations) {
                view.componentAllocations.push_back(
                    {allocation.name, allocation.count, allocation.bytes});
            }
            view.leakedAllocations.reserve(status.leakedAllocations.size());
            for (const hbn::plugin::ForeignComponentAllocation& allocation :
                 status.leakedAllocations) {
                view.leakedAllocations.push_back(
                    {allocation.name, allocation.count, allocation.bytes});
            }
            view.enabled = status.enabled;
            view.quarantined = status.quarantined;
            view.hostRefs = status.hostRefs;
            view.sticky = status.sticky;
            view.libraryLoaded = status.libraryLoaded;
            view.canReload =
                !status.quarantined && (status.state == hbn::plugin::PluginState::Active ||
                                        status.state == hbn::plugin::PluginState::Suspended ||
                                        status.state == hbn::plugin::PluginState::Failed);
            views.push_back(std::move(view));
        }
        for (const auto& runtime : editorSandboxPlugins) {
            hbn::editor::EditorPluginView view;
            view.name = runtime->pluginName();
            view.path = runtime->pluginPath();
            switch (runtime->state()) {
            case hbn::plugin::sandbox::SandboxHostState::Stopped:
                view.state = "Unloaded";
                break;
            case hbn::plugin::sandbox::SandboxHostState::Starting:
            case hbn::plugin::sandbox::SandboxHostState::Running:
                view.state = runtime->ready() ? "Active" : "Loading";
                break;
            case hbn::plugin::sandbox::SandboxHostState::Stopping:
                view.state = "Quiescing";
                break;
            case hbn::plugin::sandbox::SandboxHostState::Failed:
                view.state = "Failed";
                break;
            }
            view.lastError = runtime->lastError();
            view.assets = runtime->assetCount();
            view.enabled = runtime->ready();
            view.canReload = true;
            views.push_back(std::move(view));
        }
        return views;
    };
    const auto findSandboxPlugin =
        [&editorSandboxPlugins](
            std::string_view name) -> hbn::plugin::sandbox::SandboxPluginRuntime* {
        for (const auto& runtime : editorSandboxPlugins) {
            if (runtime->pluginName() == name || runtime->pluginPath() == name) {
                return runtime.get();
            }
        }
        return nullptr;
    };
    pluginActions.load = [&activePluginManager, &findSandboxPlugin](std::string_view name,
                                                                    std::string* error) {
        if (hbn::plugin::sandbox::SandboxPluginRuntime* runtime = findSandboxPlugin(name)) {
            if (runtime->ready()) {
                return true;
            }
            const hbn::Result<void> restarted = runtime->restart();
            if (!restarted.hasValue()) {
                if (error != nullptr) {
                    *error = restarted.error();
                }
                return false;
            }
            return true;
        }
        std::string path(name);
        for (const hbn::plugin::PluginStatus& status : activePluginManager().statuses()) {
            if (status.info.name == name && !status.info.path.empty()) {
                path = status.info.path;
                break;
            }
        }
        if (!activePluginManager().requestLoad(path)) {
            if (error != nullptr) {
                *error = "load request rejected";
            }
            return false;
        }
        return true;
    };
    pluginActions.unload = [&activePluginManager, &findSandboxPlugin](std::string_view name,
                                                                      std::string* error) {
        if (hbn::plugin::sandbox::SandboxPluginRuntime* runtime = findSandboxPlugin(name)) {
            const hbn::Result<void> stopped = runtime->stop();
            if (!stopped.hasValue()) {
                if (error != nullptr) {
                    *error = stopped.error();
                }
                return false;
            }
            return true;
        }
        if (!activePluginManager().requestUnload(name)) {
            if (error != nullptr) {
                *error = "unknown plugin";
            }
            return false;
        }
        return true;
    };
    pluginActions.reload = [&activePluginManager, &findSandboxPlugin](std::string_view name,
                                                                      std::string* error) {
        if (hbn::plugin::sandbox::SandboxPluginRuntime* runtime = findSandboxPlugin(name)) {
            const hbn::Result<void> restarted = runtime->restart();
            if (!restarted.hasValue()) {
                if (error != nullptr) {
                    *error = restarted.error();
                }
                return false;
            }
            return true;
        }
        if (!activePluginManager().requestReload(name)) {
            if (error != nullptr) {
                *error = "unknown plugin";
            }
            return false;
        }
        return true;
    };
    pluginActions.setEnabled = [&activePluginManager, &findSandboxPlugin](
                                   std::string_view name, bool enabled, std::string* error) {
        if (hbn::plugin::sandbox::SandboxPluginRuntime* runtime = findSandboxPlugin(name)) {
            if (!enabled) {
                const hbn::Result<void> stopped = runtime->stop();
                if (!stopped.hasValue()) {
                    if (error != nullptr) {
                        *error = stopped.error();
                    }
                    return false;
                }
                return true;
            }
            if (runtime->ready()) {
                return true;
            }
            const hbn::Result<void> restarted = runtime->restart();
            if (!restarted.hasValue()) {
                if (error != nullptr) {
                    *error = restarted.error();
                }
                return false;
            }
            return true;
        }
        if (!activePluginManager().requestSetEnabled(name, enabled)) {
            if (error != nullptr) {
                *error = "unknown plugin";
            }
            return false;
        }
        return true;
    };
    pluginPanel.setActions(std::move(pluginActions));
    pluginPanel.refresh();
    hbn::script::ScriptUpdateSystem* pieScripts = nullptr;
#if defined(HBN_HAS_VIDEO)
    std::unique_ptr<hbn::video::VideoSystem> pieVideo;
#endif
    hbn::physics::PhysicsWorld* piePhysics = nullptr;
#if defined(HBN_HAS_PHYSICS2D)
    hbn::physics2d::Physics2DWorld* piePhysics2D = nullptr;
#endif
#if defined(HBN_EDITOR_HAS_NAV)
    std::unique_ptr<hbn::nav::NavMeshService> pieNavMesh;
    std::unique_ptr<hbn::nav::NavAgentSystem> pieNavAgents;
#if defined(HBN_EDITOR_HAS_STREAMING)
    std::unique_ptr<PieNavCellProvider> pieNavCellProvider;
#endif
#endif
#if defined(HBN_EDITOR_HAS_AI)
    std::unique_ptr<hbn::ai::BehaviorTreeService> pieBehaviorTrees;
#endif
    if (serviceReady) {
        hbn::session::ScriptRuntimeBindings hostBindings;
        hostBindings.debugDraw = [&pie](const hbn::script::ScriptDebugDrawRequest& request) {
            hbn::World* active = pie.playWorld();
            if (active == nullptr) {
                return false;
            }
            hbn::render::DebugDraw* draw = hbn::render::debugDraw(*active);
            if (draw == nullptr) {
                return false;
            }
            if (request.shape == hbn::script::ScriptDebugDrawShape::Line) {
                draw->line(request.from, request.to, request.color, request.duration,
                           request.depthTest);
            } else {
                const int segments = request.segments > 0 ? request.segments : 16;
                draw->sphere(request.center, request.radius, request.color,
                             static_cast<std::uint32_t>(segments), request.duration,
                             request.depthTest);
            }
            return true;
        };
#if defined(HBN_HAS_VIDEO)
        hostBindings.videoStatus = [&pieVideo, &pie](const hbn::PersistentId id,
                                                     hbn::script::ScriptVideoStatus& status) {
            if (!pieVideo || !pie.active() || pie.playWorld() == nullptr) {
                return false;
            }
            const entt::entity entity = pie.playWorld()->lookup(id);
            if (entity == entt::null ||
                pie.playWorld()->registry().try_get<hbn::VideoPlayer>(entity) == nullptr) {
                return false;
            }
            const hbn::video::VideoPlayerStatus player = pieVideo->playerStatus(id);
            status.time = player.time;
            status.duration = player.duration;
            status.playing = player.playing;
            status.paused = player.paused;
            status.ended = player.finished;
            return true;
        };
#endif
        hostBindings.physicsRaycast = [&piePhysics](
                                          const hbn::Vec3 origin, const hbn::Vec3 direction,
                                          const float maxDistance, const std::uint32_t layerMask,
                                          const hbn::PersistentId ignore,
                                          hbn::script::ScriptPhysicsRaycastHit& hit) {
            if (!piePhysics) {
                return false;
            }
            hbn::physics::PhysicsRaycastHit result;
            if (!piePhysics->raycast(origin, direction, maxDistance, layerMask, ignore, &result)) {
                return false;
            }
            hit.target = result.target;
            hit.point = result.point;
            hit.normal = result.normal;
            hit.distance = result.distance;
            return true;
        };
        hostBindings.physicsApply =
            [&piePhysics](const hbn::PersistentId target,
                          const hbn::script::ScriptPhysicsOperation operation,
                          const hbn::Vec3 value, const bool hasPoint, const hbn::Vec3 point) {
                if (!piePhysics) {
                    return false;
                }
                switch (operation) {
                case hbn::script::ScriptPhysicsOperation::AddForce:
                    return hasPoint ? piePhysics->addForce(target, value, point)
                                    : piePhysics->addForce(target, value);
                case hbn::script::ScriptPhysicsOperation::AddTorque:
                    return piePhysics->addTorque(target, value);
                case hbn::script::ScriptPhysicsOperation::AddImpulse:
                    return hasPoint ? piePhysics->addImpulse(target, value, point)
                                    : piePhysics->addImpulse(target, value);
                case hbn::script::ScriptPhysicsOperation::AddAngularImpulse:
                    return piePhysics->addAngularImpulse(target, value);
                case hbn::script::ScriptPhysicsOperation::SetLinearVelocity:
                    return piePhysics->setLinearVelocity(target, value);
                case hbn::script::ScriptPhysicsOperation::SetAngularVelocity:
                    return piePhysics->setAngularVelocity(target, value);
                }
                return false;
            };
        hostBindings.physicsVelocity = [&piePhysics](const hbn::PersistentId target,
                                                     const hbn::script::ScriptPhysicsRead operation,
                                                     hbn::Vec3& velocity) {
            if (!piePhysics) {
                return false;
            }
            switch (operation) {
            case hbn::script::ScriptPhysicsRead::LinearVelocity:
                return piePhysics->tryLinearVelocity(target, velocity);
            case hbn::script::ScriptPhysicsRead::AngularVelocity:
                return piePhysics->tryAngularVelocity(target, velocity);
            }
            return false;
        };
#if defined(HBN_HAS_PHYSICS2D)
        hostBindings.physics2DOverlap =
            [&piePhysics2D](const hbn::Vec2 center, const float radius,
                            const std::uint32_t layerMask, const hbn::PersistentId ignore,
                            std::vector<hbn::PersistentId>& targets, const std::size_t maxResults) {
                return piePhysics2D && piePhysics2D->overlapCircle(center, radius, layerMask,
                                                                   ignore, targets, maxResults);
            };
        hostBindings.physics2DRaycast =
            [&piePhysics2D](const hbn::Vec2 origin, const hbn::Vec2 direction,
                            const float maxDistance, const std::uint32_t layerMask,
                            const hbn::PersistentId ignore,
                            hbn::script::ScriptPhysics2DRaycastHit& hit) {
                if (!piePhysics2D) {
                    return false;
                }
                hbn::physics2d::Physics2DRaycastHit result;
                if (!piePhysics2D->raycast(origin, direction, maxDistance, layerMask, ignore,
                                           &result)) {
                    return false;
                }
                hit.target = result.target;
                hit.point = result.point;
                hit.normal = result.normal;
                hit.distance = result.distance;
                return true;
            };
        hostBindings.physics2DApply =
            [&piePhysics2D](const hbn::PersistentId target,
                            const hbn::script::ScriptPhysics2DOperation operation,
                            const hbn::Vec2 value) {
                if (!piePhysics2D) {
                    return false;
                }
                switch (operation) {
                case hbn::script::ScriptPhysics2DOperation::AddForce:
                    return piePhysics2D->applyForce(target, value);
                case hbn::script::ScriptPhysics2DOperation::AddImpulse:
                    return piePhysics2D->applyLinearImpulse(target, value);
                case hbn::script::ScriptPhysics2DOperation::SetLinearVelocity:
                    return piePhysics2D->setLinearVelocity(target, value);
                case hbn::script::ScriptPhysics2DOperation::AddTorque:
                    return piePhysics2D->addTorque(target, value.x);
                case hbn::script::ScriptPhysics2DOperation::AddAngularImpulse:
                    return piePhysics2D->addAngularImpulse(target, value.x);
                case hbn::script::ScriptPhysics2DOperation::SetAngularVelocity:
                    return piePhysics2D->setAngularVelocity(target, value.x);
                case hbn::script::ScriptPhysics2DOperation::SetContinuousCollision:
                    return piePhysics2D->setContinuousCollision(value.x != 0.0F);
                case hbn::script::ScriptPhysics2DOperation::GetContinuousCollision:
                    return piePhysics2D->continuousCollision();
                case hbn::script::ScriptPhysics2DOperation::SetGravity:
                    return piePhysics2D->setGravity(value);
                }
                return false;
            };
        hostBindings.physics2DApplyV2 =
            [&piePhysics2D](const hbn::PersistentId target,
                            const hbn::script::ScriptPhysics2DOperation operation,
                            const hbn::Vec2 value, const bool hasPoint, const hbn::Vec2 point) {
                if (!piePhysics2D) {
                    return false;
                }
                switch (operation) {
                case hbn::script::ScriptPhysics2DOperation::AddForce:
                    return hasPoint ? piePhysics2D->applyForce(target, value, point)
                                    : piePhysics2D->applyForce(target, value);
                case hbn::script::ScriptPhysics2DOperation::AddImpulse:
                    return hasPoint ? piePhysics2D->applyLinearImpulse(target, value, point)
                                    : piePhysics2D->applyLinearImpulse(target, value);
                case hbn::script::ScriptPhysics2DOperation::SetLinearVelocity:
                    return piePhysics2D->setLinearVelocity(target, value);
                case hbn::script::ScriptPhysics2DOperation::AddTorque:
                    return piePhysics2D->addTorque(target, value.x);
                case hbn::script::ScriptPhysics2DOperation::AddAngularImpulse:
                    return piePhysics2D->addAngularImpulse(target, value.x);
                case hbn::script::ScriptPhysics2DOperation::SetAngularVelocity:
                    return piePhysics2D->setAngularVelocity(target, value.x);
                }
                return false;
            };
        hostBindings.physics2DVelocity = [&piePhysics2D](const hbn::PersistentId target,
                                                         hbn::Vec2& velocity) {
            return piePhysics2D && piePhysics2D->linearVelocity(target, velocity);
        };
        hostBindings.physics2DAngularVelocity = [&piePhysics2D](const hbn::PersistentId target,
                                                                float& velocity) {
            return piePhysics2D && piePhysics2D->tryAngularVelocity(target, velocity);
        };
        hostBindings.physics2DLayerCollision = [&piePhysics2D](const std::uint32_t layerA,
                                                               const std::uint32_t layerB,
                                                               const bool enabled) {
            return piePhysics2D && piePhysics2D->setLayerCollision(layerA, layerB, enabled);
        };
        hostBindings.physics2DLayerCollisionQuery = [&piePhysics2D](const std::uint32_t layerA,
                                                                    const std::uint32_t layerB) {
            return piePhysics2D && piePhysics2D->layerCollision(layerA, layerB);
        };
        hostBindings.physics2DVehicle =
            [&piePhysics2D](const hbn::PersistentId vehicle, const hbn::PersistentId chassis,
                            const std::vector<hbn::script::ScriptPhysics2DVehicleWheel>& wheels,
                            const float motorSpeed, const float maxMotorTorque,
                            const hbn::script::ScriptPhysics2DVehicleOperation operation) {
                if (!piePhysics2D) {
                    return false;
                }
                switch (operation) {
                case hbn::script::ScriptPhysics2DVehicleOperation::Create: {
                    hbn::physics2d::Physics2DVehicleConfig config;
                    config.motorSpeed = motorSpeed;
                    config.wheels.reserve(wheels.size());
                    for (const hbn::script::ScriptPhysics2DVehicleWheel& source : wheels) {
                        hbn::physics2d::Physics2DVehicleWheel wheel;
                        wheel.wheel = source.wheel;
                        wheel.anchorA = source.anchorA;
                        wheel.anchorB = source.anchorB;
                        wheel.axis = source.axis;
                        wheel.frequency = source.frequency;
                        wheel.damping = source.damping;
                        wheel.enableLimit = source.enableLimit;
                        wheel.minLimit = source.minLimit;
                        wheel.maxLimit = source.maxLimit;
                        wheel.enableMotor = source.enableMotor;
                        wheel.maxMotorTorque = source.maxMotorTorque;
                        wheel.drive = source.drive;
                        config.wheels.push_back(wheel);
                    }
                    return piePhysics2D->createVehicle(vehicle, chassis, config);
                }
                case hbn::script::ScriptPhysics2DVehicleOperation::SetMotor:
                    return piePhysics2D->setVehicleMotor(vehicle, motorSpeed, maxMotorTorque);
                case hbn::script::ScriptPhysics2DVehicleOperation::Has:
                    return piePhysics2D->hasVehicle(vehicle);
                case hbn::script::ScriptPhysics2DVehicleOperation::Destroy:
                    return piePhysics2D->destroyVehicle(vehicle);
                }
                return false;
            };
        hostBindings.physics2DJoint =
            [&piePhysics2D](const hbn::PersistentId joint, const hbn::PersistentId first,
                            const hbn::PersistentId second,
                            const hbn::script::ScriptPhysics2DJointOperation operation,
                            const hbn::script::ScriptPhysics2DJointSettings& settings) {
                if (!piePhysics2D) {
                    return false;
                }
                switch (operation) {
                case hbn::script::ScriptPhysics2DJointOperation::Create: {
                    hbn::physics2d::Physics2DJointConfig config;
                    switch (settings.type) {
                    case hbn::script::ScriptPhysics2DJointType::Distance:
                        config.type = hbn::physics2d::Physics2DJointType::Distance;
                        break;
                    case hbn::script::ScriptPhysics2DJointType::Revolute:
                        config.type = hbn::physics2d::Physics2DJointType::Revolute;
                        break;
                    case hbn::script::ScriptPhysics2DJointType::Prismatic:
                        config.type = hbn::physics2d::Physics2DJointType::Prismatic;
                        break;
                    case hbn::script::ScriptPhysics2DJointType::Weld:
                        config.type = hbn::physics2d::Physics2DJointType::Weld;
                        break;
                    case hbn::script::ScriptPhysics2DJointType::Wheel:
                        config.type = hbn::physics2d::Physics2DJointType::Wheel;
                        break;
                    }
                    config.anchorA = settings.anchorA;
                    config.anchorB = settings.anchorB;
                    config.axis = settings.axis;
                    config.length = settings.length;
                    config.enableLimit = settings.enableLimit;
                    config.minLimit = settings.minLimit;
                    config.maxLimit = settings.maxLimit;
                    config.enableMotor = settings.enableMotor;
                    config.motorSpeed = settings.motorSpeed;
                    config.maxMotorForce = settings.maxMotorForce;
                    config.frequency = settings.frequency;
                    config.damping = settings.damping;
                    config.collideConnected = settings.collideConnected;
                    return piePhysics2D->createJoint(joint, first, second, config);
                }
                case hbn::script::ScriptPhysics2DJointOperation::Destroy:
                    return piePhysics2D->destroyJoint(joint);
                case hbn::script::ScriptPhysics2DJointOperation::Has:
                    return piePhysics2D->hasJoint(joint);
                case hbn::script::ScriptPhysics2DJointOperation::SetMotor:
                    return piePhysics2D->setJointMotor(joint, settings.enableMotor,
                                                       settings.motorSpeed, settings.maxMotorForce);
                case hbn::script::ScriptPhysics2DJointOperation::SetLimits:
                    return piePhysics2D->setJointLimits(joint, settings.enableLimit,
                                                        settings.minLimit, settings.maxLimit);
                }
                return false;
            };
        hostBindings.physics2DContactCount = [&piePhysics2D]() {
            return piePhysics2D ? piePhysics2D->contacts().size() : std::size_t{0};
        };
        hostBindings.physics2DContact =
            [&piePhysics2D](const std::size_t index, hbn::script::ScriptPhysics2DContact& contact) {
                if (!piePhysics2D) {
                    return false;
                }
                const auto& contacts = piePhysics2D->contacts();
                if (index >= contacts.size()) {
                    return false;
                }
                const hbn::physics2d::Physics2DContact& source = contacts[index];
                contact.first = source.first;
                contact.second = source.second;
                contact.point = source.point;
                contact.normal = source.normal;
                contact.penetration = source.penetration;
                contact.normalImpulse = source.normalImpulse;
                contact.sensor = source.sensor;
                return true;
            };
        hostBindings.physics2DContactEventCount = [&piePhysics2D]() {
            return piePhysics2D ? piePhysics2D->contactEvents().size() : std::size_t{0};
        };
        hostBindings.physics2DContactEvent =
            [&piePhysics2D](const std::size_t index,
                            hbn::script::ScriptPhysics2DContactEvent& event) {
                if (!piePhysics2D) {
                    return false;
                }
                const auto& events = piePhysics2D->contactEvents();
                if (index >= events.size()) {
                    return false;
                }
                const hbn::physics2d::Physics2DContactEvent& source = events[index];
                event.contact.first = source.contact.first;
                event.contact.second = source.contact.second;
                event.contact.point = source.contact.point;
                event.contact.normal = source.contact.normal;
                event.contact.penetration = source.contact.penetration;
                event.contact.normalImpulse = source.contact.normalImpulse;
                event.contact.sensor = source.contact.sensor;
                event.phase = static_cast<hbn::script::ScriptPhysics2DContactPhase>(source.phase);
                return true;
            };
        hostBindings.physics2DCharacter =
            [&piePhysics2D, &pie](const hbn::PersistentId target,
                                  const hbn::script::ScriptPhysics2DCharacterOperation operation,
                                  const hbn::Vec2 value, const float deltaSeconds,
                                  const hbn::script::ScriptPhysics2DCharacterSettings& settings,
                                  hbn::script::ScriptPhysics2DCharacterState& state) {
                if (!piePhysics2D || !pie.active() || pie.playWorld() == nullptr) {
                    return false;
                }
                hbn::World& currentWorld = *pie.playWorld();
                switch (operation) {
                case hbn::script::ScriptPhysics2DCharacterOperation::Move: {
                    hbn::physics2d::Physics2DCharacterSettings nativeSettings;
                    nativeSettings.radius = settings.radius;
                    nativeSettings.height = settings.height;
                    nativeSettings.maxSlopeAngle = settings.maxSlopeAngle;
                    nativeSettings.mask = settings.mask;
                    nativeSettings.useGravity = settings.useGravity;
                    hbn::physics2d::Physics2DCharacterState nativeState;
                    if (!piePhysics2D->moveCharacter(currentWorld, target, value, deltaSeconds,
                                                     nativeSettings, &nativeState)) {
                        return false;
                    }
                    state.position = nativeState.position;
                    state.velocity = nativeState.velocity;
                    state.groundNormal = nativeState.groundNormal;
                    state.groundVelocity = nativeState.groundVelocity;
                    state.grounded = nativeState.grounded;
                    state.steepGround = nativeState.steepGround;
                    return true;
                }
                case hbn::script::ScriptPhysics2DCharacterOperation::Teleport:
                    if (!piePhysics2D->teleportCharacter(currentWorld, target, value)) {
                        return false;
                    }
                    state.position = value;
                    state.grounded = false;
                    state.steepGround = false;
                    return true;
                }
                return false;
            };
#endif
        hostBindings.joint = [&piePhysics](const hbn::PersistentId joint,
                                           const hbn::PersistentId first,
                                           const hbn::PersistentId second,
                                           const hbn::script::ScriptJointOperation operation,
                                           const hbn::script::ScriptJointSettings& settings) {
            if (!piePhysics) {
                return false;
            }
            switch (operation) {
            case hbn::script::ScriptJointOperation::Create: {
                hbn::physics::JointConfig config;
                switch (settings.type) {
                case hbn::script::ScriptJointType::Fixed:
                    config.type = hbn::physics::JointType::Fixed;
                    break;
                case hbn::script::ScriptJointType::Hinge:
                    config.type = hbn::physics::JointType::Hinge;
                    break;
                case hbn::script::ScriptJointType::Distance:
                    config.type = hbn::physics::JointType::Distance;
                    break;
                }
                config.anchorA = settings.anchorA;
                config.anchorB = settings.anchorB;
                config.axis = settings.axis;
                config.minDistance = settings.minDistance;
                config.maxDistance = settings.maxDistance;
                config.minAngle = settings.minAngle;
                config.maxAngle = settings.maxAngle;
                return piePhysics->createJoint(joint, first, second, config);
            }
            case hbn::script::ScriptJointOperation::Destroy:
                return piePhysics->destroyJoint(joint);
            case hbn::script::ScriptJointOperation::Has:
                return piePhysics->hasJoint(joint);
            }
            return false;
        };
        hostBindings.ragdoll = [&pie, &editorWorld](const hbn::script::ScriptRagdollConfig& source,
                                                    const bool destroy) {
            hbn::World* world = pie.active() ? pie.playWorld() : &editorWorld;
            if (world == nullptr) {
                return false;
            }
            hbn::physics::RagdollConfig config;
            config.layer = source.layer;
            config.mask = source.mask;
            config.useGravity = source.useGravity;
            config.bones.reserve(source.bones.size());
            for (const hbn::script::ScriptRagdollBone& bone : source.bones) {
                config.bones.push_back({bone.entity, bone.parent, bone.anchor, bone.radius,
                                        bone.halfHeight, bone.mass});
            }
            return destroy ? hbn::physics::destroyRagdoll(*world, config)
                           : hbn::physics::createRagdoll(*world, config);
        };

        hostBindings.vehicle =
            [&piePhysics](const hbn::PersistentId vehicle, const hbn::PersistentId chassis,
                          const hbn::script::ScriptVehicleOperation operation,
                          const hbn::script::ScriptVehicleConfig& source, const float forward,
                          const float right, const float brake, const bool handbrake) {
                if (!piePhysics) {
                    return false;
                }
                switch (operation) {
                case hbn::script::ScriptVehicleOperation::Create: {
                    hbn::physics::VehicleConfig config;
                    config.up = source.up;
                    config.forward = source.forward;
                    config.maxPitchRollAngle = source.maxPitchRollAngle;
                    config.maxEngineTorque = source.maxEngineTorque;
                    config.engineIdleRPM = source.engineIdleRPM;
                    config.engineMaxRPM = source.engineMaxRPM;
                    config.differentialTorqueSplit = source.differentialTorqueSplit;
                    config.antiRollBarStiffness = source.antiRollBarStiffness;
                    config.engineTorqueCurve.reserve(source.engineTorqueCurve.size());
                    for (const hbn::script::ScriptVehicleTorquePoint& point :
                         source.engineTorqueCurve) {
                        config.engineTorqueCurve.push_back({point.rpm, point.torqueRatio});
                    }
                    config.wheels.reserve(source.wheels.size());
                    for (const hbn::script::ScriptVehicleWheel& wheel : source.wheels) {
                        hbn::physics::VehicleWheelConfig target;
                        target.position = wheel.position;
                        target.radius = wheel.radius;
                        target.width = wheel.width;
                        target.suspensionMinLength = wheel.suspensionMinLength;
                        target.suspensionMaxLength = wheel.suspensionMaxLength;
                        target.steerable = wheel.steerable != 0;
                        target.maxSteerAngle = wheel.maxSteerAngle;
                        target.brakeTorque = wheel.brakeTorque;
                        target.handbrakeTorque = wheel.handbrakeTorque;
                        target.suspensionFrequency = wheel.suspensionFrequency;
                        target.suspensionDamping = wheel.suspensionDamping;
                        target.tireFriction = wheel.tireFriction;
                        config.wheels.push_back(target);
                    }
                    return piePhysics->createVehicle(vehicle, chassis, config);
                }
                case hbn::script::ScriptVehicleOperation::Destroy:
                    return piePhysics->destroyVehicle(vehicle);
                case hbn::script::ScriptVehicleOperation::Has:
                    return piePhysics->hasVehicle(vehicle);
                case hbn::script::ScriptVehicleOperation::Input:
                    return piePhysics->setVehicleInput(vehicle, forward, right, brake, handbrake);
                }
                return false;
            };

        hostBindings.character =
            [&piePhysics](const hbn::PersistentId target,
                          const hbn::script::ScriptCharacterOperation operation,
                          const hbn::Vec3 value, const hbn::Quat rotation, const float deltaSeconds,
                          const hbn::script::ScriptCharacterSettings& settings,
                          hbn::script::ScriptCharacterState& state) {
                if (!piePhysics) {
                    return false;
                }
                switch (operation) {
                case hbn::script::ScriptCharacterOperation::Create: {
                    hbn::physics::CharacterConfig config;
                    config.radius = settings.radius;
                    config.height = settings.height;
                    config.mass = settings.mass;
                    config.maxStrength = settings.maxStrength;
                    config.maxSlopeAngle = settings.maxSlopeAngle;
                    config.mask = settings.mask;
                    config.useGravity = settings.useGravity;
                    return piePhysics->createCharacter(target, value, rotation, config);
                }
                case hbn::script::ScriptCharacterOperation::Move: {
                    hbn::physics::CharacterState physicsState;
                    if (!piePhysics->moveCharacter(target, value, deltaSeconds, &physicsState)) {
                        return false;
                    }
                    state.position = physicsState.position;
                    state.rotation = physicsState.rotation;
                    state.velocity = physicsState.velocity;
                    state.groundNormal = physicsState.groundNormal;
                    state.groundVelocity = physicsState.groundVelocity;
                    state.grounded = physicsState.grounded;
                    state.steepGround = physicsState.steepGround;
                    return true;
                }
                case hbn::script::ScriptCharacterOperation::Teleport:
                    return piePhysics->teleportCharacter(target, value, rotation);
                case hbn::script::ScriptCharacterOperation::Destroy:
                    return piePhysics->destroyCharacter(target);
                case hbn::script::ScriptCharacterOperation::State: {
                    hbn::physics::CharacterState physicsState;
                    if (!piePhysics->characterState(target, physicsState)) {
                        return false;
                    }
                    state.position = physicsState.position;
                    state.rotation = physicsState.rotation;
                    state.velocity = physicsState.velocity;
                    state.groundNormal = physicsState.groundNormal;
                    state.groundVelocity = physicsState.groundVelocity;
                    state.grounded = physicsState.grounded;
                    state.steepGround = physicsState.steepGround;
                    return true;
                }
                }
                return false;
            };
        hostBindings.apply(service);
    }
    bool pieScriptErrorReported = false;
    std::vector<hbn::PersistentId> previewEntityIds;
    bool assetDropPreviewVisible = false;
    hbn::Vec3 assetDropPreviewPoint{};
    EditorPreviewAssets previewAssets;
    previewAssets.imageOffset = static_cast<std::uint32_t>(scene.images.size());
    hbn::scene::PlanarLightResolveSystem previewPlanarLights;
    bool previewPlanarErrorReported = false;
    hbn::asset::AssetService* previewAssetService = nullptr;
#if defined(HBN_HAS_VFX)
    hbn::vfx::VfxSystem editorVfx;
    editorVfx.setAssetRoot(options.assetsRoot);
    bool editorVfxErrorReported = false;
    hbn::World viewportVfxPreviewWorld;
    hbn::vfx::VfxSystem viewportVfxPreview;
    viewportVfxPreview.setAssetRoot(options.assetsRoot);
    hbn::PersistentId viewportVfxPreviewEntity;
    vfxEditorWindow.setReloadGpuCallback([&](std::string* error) {
        std::string gpuPath;
        if (!hbn::vfx::resolveVfxCompanionPath(vfxEditorWindow.editor().sourcePath(),
                                               vfxEditorWindow.editor().metadata().gpuAssetPath,
                                               options.assetsRoot, gpuPath)) {
            if (error != nullptr) {
                *error = "vfx GPU companion is missing";
            }
            return false;
        }
        return viewportVfxPreview.reloadGpuAsset(device, gpuPath, error);
    });
#endif
    float editorVfxDeltaSeconds = 0.0F;
    std::vector<hbg::Bounds> editorSelectedBounds;
    const auto syncEditorScene = [&]() {
        scene.objects.clear();
        scene.sprites.clear();
        scene.planarLightStyles = {};
        scene.planarLights.clear();
        scene.planarLightVertices.clear();
        scene.planarLightIndices.clear();
        scene.planarShadowCasters.clear();
        scene.planarShadowPoints.clear();
        previewEntityIds.clear();
        hbn::World& preview = pie.active() ? *pie.playWorld()
                                           : (timelineEditorWindow.previewActive()
                                                  ? *timelineEditorWindow.previewWorld()
                                                  : activeWorld());
        std::string previewTransformError;
        (void)hbn::render::updateLocalToWorld(preview.registry(), &previewTransformError);
        std::unordered_map<entt::entity, hbg::Mat4> worldMatrices;
        std::unordered_set<entt::entity> resolving;
        std::function<hbg::Mat4(entt::entity)> worldOf = [&](const entt::entity entity) {
            const auto cached = worldMatrices.find(entity);
            if (cached != worldMatrices.end()) {
                return cached->second;
            }
            const auto* transform = preview.registry().try_get<hbn::LocalTransform>(entity);
            if (transform == nullptr || !resolving.insert(entity).second) {
                return hbg::Mat4::identity();
            }
            hbg::Mat4 world = editorLocalMatrix(*transform);
            const auto* parent = preview.registry().try_get<hbn::Parent>(entity);
            if (parent != nullptr && parent->value != entt::null) {
                world = worldOf(parent->value) * world;
            }
            resolving.erase(entity);
            worldMatrices.emplace(entity, world);
            return world;
        };
        const auto appendDebugPoint = [&](const hbn::Vec3 point, const std::uint32_t meshIndex,
                                          const float size, const char* name) {
            hbg::render::RenderObject debugPoint;
            debugPoint.name = name;
            debugPoint.meshIndex = meshIndex;
            debugPoint.world = editorPointMatrix(point, size);
            debugPoint.prevWorld = debugPoint.world;
            debugPoint.worldBounds =
                hbg::transformBounds(debugPoint.world, scene.meshes[meshIndex].bounds);
            scene.objects.push_back(debugPoint);
        };
        const auto appendDebugLine = [&](const hbn::Vec3 start, const hbn::Vec3 end,
                                         const std::uint32_t meshIndex, const char* name) {
            hbg::render::RenderObject debugLine;
            debugLine.name = name;
            debugLine.meshIndex = meshIndex;
            debugLine.world = editorJointMatrix(start, end, 0.012F);
            debugLine.prevWorld = debugLine.world;
            debugLine.worldBounds =
                hbg::transformBounds(debugLine.world, scene.meshes[meshIndex].bounds);
            scene.objects.push_back(debugLine);
        };
        std::vector<hbg::Bounds>& selectedBounds = editorSelectedBounds;
        selectedBounds.clear();
        for (const entt::entity entity : preview.registry().view<const hbn::LocalTransform>()) {
            const hbn::PersistentId id = preview.persistentId(entity);
            const auto* transform = preview.registry().try_get<hbn::LocalTransform>(entity);
            if (!id.valid() || transform == nullptr) {
                continue;
            }
            const hbg::Mat4 world = worldOf(entity);
            bool spriteResolved = false;
            hbg::Bounds spriteBounds;
            const auto* spriteRenderer = preview.registry().try_get<hbn::SpriteRenderer>(entity);
            if (preview.registry().try_get<hbn::SpriteMask>(entity) != nullptr) {
                continue;
            }
            if (spriteRenderer != nullptr && spriteRenderer->sprite.valid()) {
                if (previewAssetService != nullptr) {
                    (void)previewAssets.ensureSprite(*previewAssetService, spriteRenderer->sprite);
                }
                const hbn::asset::SpriteView* view =
                    previewAssets.spriteView(spriteRenderer->sprite);
                if (view != nullptr && view->valid && view->textureWidth > 0 &&
                    view->textureHeight > 0) {
                    const std::uint32_t imageIndex = view->imageIndex + previewAssets.imageOffset;
                    if (imageIndex < scene.images.size()) {
                        const hbn::scene::SpriteLighting lighting =
                            hbn::scene::resolveSpriteLighting(*view, *spriteRenderer);
                        int normalImageIndex = -1;
                        if (lighting.normalImageIndex >= 0) {
                            const int offsetIndex = lighting.normalImageIndex +
                                                    static_cast<int>(previewAssets.imageOffset);
                            if (offsetIndex >= 0 &&
                                static_cast<std::size_t>(offsetIndex) < scene.images.size()) {
                                normalImageIndex = offsetIndex;
                            }
                        }
                        const hbn::scene::SpriteGeometry geometry =
                            hbn::scene::buildSpriteGeometry(*view, *spriteRenderer);
                        if (!geometry.quads.empty()) {
                            const hbg::Vec3 sortPosition =
                                hbg::transformPoint(world, hbg::Vec3{geometry.sortOffset.x,
                                                                     geometry.sortOffset.y, 0.0F});
                            hbg::Vec3 minimum{std::numeric_limits<float>::max(),
                                              std::numeric_limits<float>::max(),
                                              std::numeric_limits<float>::max()};
                            hbg::Vec3 maximum{-std::numeric_limits<float>::max(),
                                              -std::numeric_limits<float>::max(),
                                              -std::numeric_limits<float>::max()};
                            for (const hbn::scene::SpriteGeometryQuad& quad : geometry.quads) {
                                if (quad.rect.z <= 0.0F || quad.rect.w <= 0.0F) {
                                    continue;
                                }
                                hbg::render::Sprite sprite;
                                sprite.imageIndex = static_cast<int>(imageIndex);
                                sprite.uvRect = hbg::Vec4{quad.uvRect.x, quad.uvRect.y,
                                                          quad.uvRect.z, quad.uvRect.w};
                                sprite.size = hbg::Vec2{quad.rect.z, quad.rect.w};
                                sprite.pivot = hbg::Vec2{-quad.rect.x / quad.rect.z,
                                                         -quad.rect.y / quad.rect.w};
                                sprite.color =
                                    hbg::Vec4{spriteRenderer->color.x, spriteRenderer->color.y,
                                              spriteRenderer->color.z, spriteRenderer->color.w};
                                sprite.world = world;
                                sprite.sortingLayer = spriteRenderer->sortingLayer;
                                sprite.sortingOrder = spriteRenderer->sortingOrder;
                                sprite.rendererPriority = spriteRenderer->rendererPriority;
                                sprite.alphaClip = spriteRenderer->alphaClip;
                                sprite.alphaCutoff = spriteRenderer->alphaCutoff;
                                sprite.customSortPosition = true;
                                sprite.sortPosition = sortPosition;
                                sprite.lit = lighting.lit;
                                sprite.lightLayerMask = spriteRenderer->lightLayerMask;
                                sprite.normalImageIndex = normalImageIndex;
                                sprite.normalMapStrength = lighting.normalMapStrength;

                                const float x0 = quad.rect.x;
                                const float x1 = quad.rect.x + quad.rect.z;
                                const float y0 = quad.rect.y;
                                const float y1 = quad.rect.y + quad.rect.w;
                                const hbg::Vec3 corners[4] = {
                                    hbg::transformPoint(world, hbg::Vec3{x0, y0, 0.0F}),
                                    hbg::transformPoint(world, hbg::Vec3{x1, y0, 0.0F}),
                                    hbg::transformPoint(world, hbg::Vec3{x1, y1, 0.0F}),
                                    hbg::transformPoint(world, hbg::Vec3{x0, y1, 0.0F}),
                                };
                                hbg::Vec3 quadMinimum{std::numeric_limits<float>::max(),
                                                      std::numeric_limits<float>::max(),
                                                      std::numeric_limits<float>::max()};
                                hbg::Vec3 quadMaximum{-std::numeric_limits<float>::max(),
                                                      -std::numeric_limits<float>::max(),
                                                      -std::numeric_limits<float>::max()};
                                for (const hbg::Vec3& corner : corners) {
                                    quadMinimum.x = std::min(quadMinimum.x, corner.x);
                                    quadMinimum.y = std::min(quadMinimum.y, corner.y);
                                    quadMinimum.z = std::min(quadMinimum.z, corner.z);
                                    quadMaximum.x = std::max(quadMaximum.x, corner.x);
                                    quadMaximum.y = std::max(quadMaximum.y, corner.y);
                                    quadMaximum.z = std::max(quadMaximum.z, corner.z);
                                }
                                sprite.worldBounds.min = quadMinimum;
                                sprite.worldBounds.max = quadMaximum;
                                minimum.x = std::min(minimum.x, quadMinimum.x);
                                minimum.y = std::min(minimum.y, quadMinimum.y);
                                minimum.z = std::min(minimum.z, quadMinimum.z);
                                maximum.x = std::max(maximum.x, quadMaximum.x);
                                maximum.y = std::max(maximum.y, quadMaximum.y);
                                maximum.z = std::max(maximum.z, quadMaximum.z);
                                scene.sprites.push_back(sprite);
                            }
                            if (minimum.x <= maximum.x) {
                                spriteBounds.min = minimum;
                                spriteBounds.max = maximum;
                                spriteResolved = true;
                            }
                        }
                    }
                }
            }
            hbg::render::RenderObject object;
            const auto* name = preview.registry().try_get<hbn::Name>(entity);
            object.name = name != nullptr ? name->value : "Entity";
            const auto* renderer = preview.registry().try_get<hbn::MeshRenderer>(entity);
            if (renderer != nullptr) {
                const std::optional<std::uint32_t> meshIndex =
                    previewAssets.meshIndex(renderer->mesh);
                if (meshIndex.has_value() && *meshIndex < scene.meshes.size()) {
                    std::uint32_t resolvedMesh = *meshIndex;
                    if (!renderer->materials.empty()) {
                        const std::optional<std::uint32_t> override = previewAssets.overrideMesh(
                            scene, *meshIndex, renderer->materials, renderer->submeshMaterials);
                        if (override.has_value()) {
                            resolvedMesh = *override;
                        }
                    }
                    object.meshIndex = resolvedMesh;
                    object.world = world;
                    object.prevWorld = world;
                    object.worldBounds =
                        hbg::transformBounds(world, scene.meshes[resolvedMesh].bounds);
                    object.shadowCastingMode = renderer->castShadows
                                                   ? hbg::render::ShadowCastingMode::On
                                                   : hbg::render::ShadowCastingMode::Off;
                    object.receiveShadows = renderer->receiveShadows;
                    object.sortingLayer = renderer->sortingLayer;
                    object.sortingOrder = renderer->sortingOrder;
                    object.rendererPriority = renderer->rendererPriority;
                    object.lightLayerMask = renderer->lightLayerMask;
                    scene.objects.push_back(object);
                    previewEntityIds.push_back(id);
                    if (hierarchy.isSelected(id)) {
                        selectedBounds.push_back(object.worldBounds);
                    }
                    continue;
                }
            }
            if (spriteResolved) {
                previewEntityIds.push_back(id);
                if (hierarchy.isSelected(id)) {
                    selectedBounds.push_back(spriteBounds);
                }
                continue;
            }
            if (renderer == nullptr) {
                if (hierarchy.isSelected(id)) {
                    selectedBounds.push_back(
                        hbg::transformBounds(world, scene.meshes.front().bounds));
                }
                continue;
            }
            object.meshIndex = hierarchy.isSelected(id) ? 1 : 0;
            object.world = world;
            object.prevWorld = world;
            object.worldBounds = hbg::transformBounds(world, scene.meshes.front().bounds);
            scene.objects.push_back(object);
            previewEntityIds.push_back(id);
            if (hierarchy.isSelected(id)) {
                selectedBounds.push_back(object.worldBounds);
            }
        }
        if (previewAssetService != nullptr && previewAssets.registry.scene() != nullptr) {
            std::string planarError;
            if (!previewPlanarLights.update(preview, *previewAssetService, previewAssets.registry,
                                            &planarError)) {
                if (!planarError.empty() && !previewPlanarErrorReported) {
                    previewPlanarErrorReported = true;
                    std::fprintf(stderr, "editor planar light resolve failed: %s\n",
                                 planarError.c_str());
                }
            } else {
                previewPlanarErrorReported = false;
            }
            previewAssets.copyTo(scene);
            previewAssets.copyPlanarTo(scene);
        }
        if (showPhysics2DGizmos) {
            if (!pie.active()) {
                const auto appendLocalPolyline = [&](const hbg::Mat4& world,
                                                     const std::vector<hbn::Vec2>& points,
                                                     const bool closed,
                                                     const std::uint32_t meshIndex) {
                    if (points.size() < 2U) {
                        return;
                    }
                    for (std::size_t index = 0; index < points.size(); ++index) {
                        const std::size_t next = index + 1U;
                        if (next >= points.size() && !closed) {
                            break;
                        }
                        const hbn::Vec2& current = points[index];
                        const hbn::Vec2& following = points[next % points.size()];
                        appendDebugLine(
                            hbg::transformPoint(world, hbn::Vec3{current.x, current.y, 0.02F}),
                            hbg::transformPoint(world, hbn::Vec3{following.x, following.y, 0.02F}),
                            meshIndex, "editor-collider2d");
                    }
                };
                const auto appendLocalCircle = [&](const hbg::Mat4& world, const hbn::Vec2 center,
                                                   const float radius,
                                                   const std::uint32_t meshIndex) {
                    constexpr int kSegments = 24;
                    constexpr float kPi = 3.14159265358979323846F;
                    std::vector<hbn::Vec2> points;
                    points.reserve(static_cast<std::size_t>(kSegments));
                    for (int segment = 0; segment < kSegments; ++segment) {
                        const float angle = static_cast<float>(segment) /
                                            static_cast<float>(kSegments) * kPi * 2.0F;
                        points.push_back({center.x + std::cos(angle) * radius,
                                          center.y + std::sin(angle) * radius});
                    }
                    appendLocalPolyline(world, points, true, meshIndex);
                };
                for (const entt::entity entity : preview.registry().view<const hbn::Collider2D>()) {
                    const auto* collider = preview.registry().try_get<hbn::Collider2D>(entity);
                    if (collider == nullptr || !collider->enabled) {
                        continue;
                    }
                    const hbn::PersistentId id = preview.persistentId(entity);
                    if (!id.valid()) {
                        continue;
                    }
                    const hbg::Mat4 world = worldOf(entity);
                    const std::uint32_t meshIndex =
                        hierarchy.isSelected(id) ? 1U : (collider->trigger ? 3U : 4U);
                    switch (collider->shape) {
                    case hbn::Collider2DShape::Box: {
                        const hbn::Vec2 half{collider->size.x * 0.5F, collider->size.y * 0.5F};
                        const std::vector<hbn::Vec2> points{
                            {collider->offset.x - half.x, collider->offset.y - half.y},
                            {collider->offset.x + half.x, collider->offset.y - half.y},
                            {collider->offset.x + half.x, collider->offset.y + half.y},
                            {collider->offset.x - half.x, collider->offset.y + half.y}};
                        appendLocalPolyline(world, points, true, meshIndex);
                        break;
                    }
                    case hbn::Collider2DShape::Circle:
                        appendLocalCircle(world, collider->offset, collider->radius, meshIndex);
                        break;
                    case hbn::Collider2DShape::Capsule: {
                        const float radius = collider->radius;
                        const float halfHeight = std::max(collider->size.y * 0.5F - radius, 0.0F);
                        const hbn::Vec2 first{collider->offset.x, collider->offset.y - halfHeight};
                        const hbn::Vec2 second{collider->offset.x, collider->offset.y + halfHeight};
                        appendLocalPolyline(world, {first, second}, false, meshIndex);
                        appendLocalCircle(world, first, radius, meshIndex);
                        appendLocalCircle(world, second, radius, meshIndex);
                        break;
                    }
                    case hbn::Collider2DShape::Polygon:
                    case hbn::Collider2DShape::Edge: {
                        std::vector<hbn::Vec2> points = collider->points;
                        for (hbn::Vec2& point : points) {
                            point.x += collider->offset.x;
                            point.y += collider->offset.y;
                        }
                        appendLocalPolyline(world, points,
                                            collider->shape == hbn::Collider2DShape::Polygon,
                                            meshIndex);
                        break;
                    }
                    case hbn::Collider2DShape::Sprite:
                        break;
                    }
                }
            }
            for (const entt::entity entity : preview.registry().view<const hbn::Joint2D>()) {
                const auto* joint = preview.registry().try_get<hbn::Joint2D>(entity);
                if (joint == nullptr || !joint->enabled || !joint->connected.valid() ||
                    preview.lookup(joint->connected) == entt::null) {
                    continue;
                }
                if (preview.registry().try_get<hbn::LocalTransform>(entity) == nullptr) {
                    continue;
                }
                const entt::entity secondEntity = preview.lookup(joint->connected);
                if (preview.registry().try_get<hbn::LocalTransform>(secondEntity) == nullptr) {
                    continue;
                }
                const hbg::Mat4 firstWorld = worldOf(entity);
                const hbg::Mat4 secondWorld = worldOf(secondEntity);
                hbn::Vec3 start = hbg::transformPoint(
                    firstWorld, hbg::Vec3{joint->anchorA.x, joint->anchorA.y, 0.0F});
                hbn::Vec3 end = hbg::transformPoint(
                    secondWorld, hbg::Vec3{joint->anchorB.x, joint->anchorB.y, 0.0F});
                if (dot3({end.x - start.x, end.y - start.y, end.z - start.z},
                         {end.x - start.x, end.y - start.y, end.z - start.z}) < 1.0e-6F) {
                    const hbn::Vec3 localAxis{joint->axis.x, joint->axis.y, 0.0F};
                    end = hbg::transformPoint(firstWorld,
                                              hbg::Vec3{joint->anchorA.x + localAxis.x,
                                                        joint->anchorA.y + localAxis.y, 0.0F});
                }
                const bool selectedJoint = hierarchy.isSelected(preview.persistentId(entity));
                const std::uint32_t debugMesh = selectedJoint ? 1U : 4U;
                hbg::render::RenderObject debugJoint;
                debugJoint.name = "editor-joint2d";
                debugJoint.meshIndex = debugMesh;
                debugJoint.world = editorJointMatrix(start, end);
                debugJoint.prevWorld = debugJoint.world;
                debugJoint.worldBounds =
                    hbg::transformBounds(debugJoint.world, scene.meshes[debugMesh].bounds);
                scene.objects.push_back(debugJoint);
                appendDebugPoint(start, debugMesh, 0.07F, "editor-joint2d-anchor-a");
                appendDebugPoint(end, debugMesh, 0.07F, "editor-joint2d-anchor-b");
            }
        }
        if (showPhysics2DGizmos) {
            for (const entt::entity entity :
                 preview.registry().view<const hbn::WheeledVehicle2D>()) {
                const auto* vehicle = preview.registry().try_get<hbn::WheeledVehicle2D>(entity);
                if (vehicle == nullptr || !vehicle->enabled ||
                    preview.registry().try_get<hbn::LocalTransform>(entity) == nullptr) {
                    continue;
                }
                const hbg::Mat4 chassisWorld = worldOf(entity);
                for (const hbn::WheeledVehicle2DWheel& wheel : vehicle->wheels) {
                    if (!wheel.wheel.valid()) {
                        continue;
                    }
                    const entt::entity wheelEntity = preview.lookup(wheel.wheel);
                    if (wheelEntity == entt::null ||
                        preview.registry().try_get<hbn::LocalTransform>(wheelEntity) == nullptr) {
                        continue;
                    }
                    const hbg::Mat4 wheelWorld = worldOf(wheelEntity);
                    const hbn::Vec3 start = hbg::transformPoint(
                        chassisWorld, hbg::Vec3{wheel.anchorA.x, wheel.anchorA.y, 0.0F});
                    const hbn::Vec3 end = hbg::transformPoint(
                        wheelWorld, hbg::Vec3{wheel.anchorB.x, wheel.anchorB.y, 0.0F});
                    const bool selectedVehicle = hierarchy.isSelected(preview.persistentId(entity));
                    const std::uint32_t debugMesh = selectedVehicle ? 1U : 4U;
                    hbg::render::RenderObject debugWheel;
                    debugWheel.name = "editor-wheeled-vehicle2d";
                    debugWheel.meshIndex = debugMesh;
                    debugWheel.world = editorJointMatrix(start, end, 0.025F);
                    debugWheel.prevWorld = debugWheel.world;
                    debugWheel.worldBounds =
                        hbg::transformBounds(debugWheel.world, scene.meshes[debugMesh].bounds);
                    scene.objects.push_back(debugWheel);
                    appendDebugPoint(start, debugMesh, 0.05F, "editor-wheeled-vehicle2d-anchor");
                    appendDebugPoint(end, debugMesh, 0.05F, "editor-wheeled-vehicle2d-wheel");

                    const hbn::Vec3 axisEnd = hbg::transformPoint(
                        chassisWorld, hbg::Vec3{wheel.anchorA.x + wheel.axis.x * 0.35F,
                                                wheel.anchorA.y + wheel.axis.y * 0.35F, 0.0F});
                    hbg::render::RenderObject debugAxis = debugWheel;
                    debugAxis.name = "editor-wheeled-vehicle2d-axis";
                    debugAxis.world = editorJointMatrix(start, axisEnd, 0.02F);
                    debugAxis.prevWorld = debugAxis.world;
                    debugAxis.worldBounds =
                        hbg::transformBounds(debugAxis.world, scene.meshes[debugMesh].bounds);
                    scene.objects.push_back(debugAxis);
                }
            }
        }
#if defined(HBN_HAS_PHYSICS2D)
        if (showPhysics2DGizmos && pie.active() && piePhysics2D) {
            for (const hbn::physics2d::Physics2DJointDebug& joint : piePhysics2D->joints()) {
                if (!joint.runtime) {
                    continue;
                }
                hbn::Vec3 start{joint.anchorA.x, joint.anchorA.y, 0.0F};
                hbn::Vec3 end{joint.anchorB.x, joint.anchorB.y, 0.0F};
                if (dot3({end.x - start.x, end.y - start.y, end.z - start.z},
                         {end.x - start.x, end.y - start.y, end.z - start.z}) < 1.0e-6F) {
                    hbn::Vec3 axis{joint.axis.x, joint.axis.y, 0.0F};
                    const float axisLength = std::sqrt(axis.x * axis.x + axis.y * axis.y);
                    if (!(axisLength > 1.0e-6F)) {
                        axis = {1.0F, 0.0F, 0.0F};
                    } else {
                        axis.x /= axisLength;
                        axis.y /= axisLength;
                    }
                    const float length = joint.length > 1.0e-4F ? joint.length : 0.35F;
                    end = {start.x + axis.x * length, start.y + axis.y * length, 0.0F};
                }
                const bool selectedRuntime =
                    hierarchy.isSelected(joint.first) || hierarchy.isSelected(joint.second);
                const std::uint32_t debugMesh = selectedRuntime ? 1U : 2U;
                hbg::render::RenderObject debugJoint;
                debugJoint.name = "editor-joint2d-runtime";
                debugJoint.meshIndex = debugMesh;
                debugJoint.world = editorJointMatrix(start, end);
                debugJoint.prevWorld = debugJoint.world;
                debugJoint.worldBounds =
                    hbg::transformBounds(debugJoint.world, scene.meshes[debugMesh].bounds);
                scene.objects.push_back(debugJoint);
                appendDebugPoint(start, debugMesh, 0.07F, "editor-joint2d-runtime-anchor-a");
                appendDebugPoint(end, debugMesh, 0.07F, "editor-joint2d-runtime-anchor-b");
            }
            const auto appendShapeSegment = [&](const hbn::Vec3 start, const hbn::Vec3 end,
                                                const std::uint32_t meshIndex) {
                hbg::render::RenderObject debugShape;
                debugShape.name = "editor-collider2d-runtime";
                debugShape.meshIndex = meshIndex;
                debugShape.world = editorJointMatrix(start, end, 0.012F);
                debugShape.prevWorld = debugShape.world;
                debugShape.worldBounds =
                    hbg::transformBounds(debugShape.world, scene.meshes[meshIndex].bounds);
                scene.objects.push_back(debugShape);
            };
            const auto appendShapeCircle = [&](const hbn::Vec2 center, const float radius,
                                               const std::uint32_t meshIndex) {
                constexpr int kSegments = 24;
                constexpr float kPi = 3.14159265358979323846F;
                for (int segment = 0; segment < kSegments; ++segment) {
                    const float first =
                        static_cast<float>(segment) / static_cast<float>(kSegments) * kPi * 2.0F;
                    const float second = static_cast<float>(segment + 1) /
                                         static_cast<float>(kSegments) * kPi * 2.0F;
                    appendShapeSegment({center.x + std::cos(first) * radius,
                                        center.y + std::sin(first) * radius, 0.02F},
                                       {center.x + std::cos(second) * radius,
                                        center.y + std::sin(second) * radius, 0.02F},
                                       meshIndex);
                }
            };
            for (const hbn::physics2d::Physics2DShapeDebug& shape : piePhysics2D->debugShapes()) {
                const std::uint32_t shapeMesh =
                    hierarchy.isSelected(shape.owner) ? 1U : (shape.sensor ? 3U : 4U);
                switch (shape.kind) {
                case hbn::physics2d::Physics2DShapeKind::Circle:
                    appendShapeCircle(shape.center, shape.radius, shapeMesh);
                    break;
                case hbn::physics2d::Physics2DShapeKind::Capsule:
                    appendShapeSegment({shape.point1.x, shape.point1.y, 0.02F},
                                       {shape.point2.x, shape.point2.y, 0.02F}, shapeMesh);
                    appendShapeCircle(shape.point1, shape.radius, shapeMesh);
                    appendShapeCircle(shape.point2, shape.radius, shapeMesh);
                    break;
                case hbn::physics2d::Physics2DShapeKind::Segment:
                    appendShapeSegment({shape.point1.x, shape.point1.y, 0.02F},
                                       {shape.point2.x, shape.point2.y, 0.02F}, shapeMesh);
                    break;
                case hbn::physics2d::Physics2DShapeKind::Polygon:
                    for (std::size_t vertex = 0; vertex < shape.points.size(); ++vertex) {
                        const hbn::Vec2& current = shape.points[vertex];
                        const hbn::Vec2& next = shape.points[(vertex + 1U) % shape.points.size()];
                        appendShapeSegment({current.x, current.y, 0.02F}, {next.x, next.y, 0.02F},
                                           shapeMesh);
                    }
                    break;
                }
            }
        }
#endif
        if (!pie.active()) {
            for (const hbg::Bounds& bounds : selectedBounds) {
                appendEditorSelectionBounds(scene, scene.objects, bounds);
            }
        }
        if (!pie.active() && gizmoMode != GizmoMode::Select) {
            hbn::editor::EditorTransform selectedTransform;
            if (inspector.read(hierarchy.selected(), selectedTransform)) {
                for (int axis = 0; axis < 3; ++axis) {
                    hbn::Vec3 direction{axis == 0 ? 1.0F : 0.0F, axis == 1 ? 1.0F : 0.0F,
                                        axis == 2 ? 1.0F : 0.0F};
                    if (gizmoSpace == GizmoSpace::Local) {
                        direction =
                            hbn::editor::rotateVector(selectedTransform.rotation, direction);
                    }
                    const hbn::Vec3 gizmoOrigin = selectedGizmoOrigin();
                    const hbg::Mat4 gizmoWorld = editorGizmoMatrix(gizmoOrigin, direction);
                    const hbg::Bounds bounds = editorGizmoBounds(gizmoOrigin, direction);
                    hbg::render::RenderObject gizmo;
                    gizmo.name = axis == 0 ? "gizmo-x" : (axis == 1 ? "gizmo-y" : "gizmo-z");
                    gizmo.meshIndex = static_cast<std::uint32_t>(2 + axis);
                    gizmo.world = gizmoWorld;
                    gizmo.prevWorld = gizmoWorld;
                    gizmo.worldBounds = bounds;
                    scene.objects.push_back(gizmo);
                }
            }
        }
        hbg::render::RenderObject grid;
        grid.name = "editor-grid";
        grid.meshIndex = 5;
        grid.world = hbg::Mat4::identity();
        grid.prevWorld = grid.world;
        grid.worldBounds = scene.meshes[5].bounds;
        scene.objects.push_back(grid);
        if (assetDropPreviewVisible) {
            hbg::render::RenderObject dropPreview;
            dropPreview.name = "asset-drop-preview";
            dropPreview.meshIndex = 2;
            dropPreview.world = hbg::Mat4::identity();
            dropPreview.world.values[12] = assetDropPreviewPoint.x;
            dropPreview.world.values[13] = assetDropPreviewPoint.y;
            dropPreview.world.values[14] = assetDropPreviewPoint.z;
            dropPreview.prevWorld = dropPreview.world;
            dropPreview.worldBounds = scene.meshes.front().bounds;
            dropPreview.worldBounds.min.x += assetDropPreviewPoint.x;
            dropPreview.worldBounds.min.y += assetDropPreviewPoint.y;
            dropPreview.worldBounds.min.z += assetDropPreviewPoint.z;
            dropPreview.worldBounds.max.x += assetDropPreviewPoint.x;
            dropPreview.worldBounds.max.y += assetDropPreviewPoint.y;
            dropPreview.worldBounds.max.z += assetDropPreviewPoint.z;
            scene.objects.push_back(dropPreview);
        }
#if defined(HBN_HAS_VFX)
        const bool viewportVfxActive = vfxEditorWindow.viewportPreviewActive();
        if (viewportVfxActive) {
            if (!viewportVfxPreviewEntity.valid()) {
                viewportVfxPreviewEntity =
                    viewportVfxPreviewWorld.commands().create({}, [&](const entt::entity entity) {
                        viewportVfxPreviewWorld.registry().emplace<hbn::Name>(
                            entity, hbn::Name{"VFX Preview"});
                        hbn::LocalTransform previewTransform;
                        previewTransform.position.y = 1.0F;
                        viewportVfxPreviewWorld.registry().emplace<hbn::LocalTransform>(
                            entity, previewTransform);
                        viewportVfxPreviewWorld.registry().emplace<hbn::vfx::VfxEmitter>(
                            entity, hbn::vfx::VfxEmitter{});
                    });
                viewportVfxPreviewWorld.endFrame(0.0F);
            }
            const entt::entity previewEntity =
                viewportVfxPreviewWorld.lookup(viewportVfxPreviewEntity);
            if (auto* transform =
                    viewportVfxPreviewWorld.registry().try_get<hbn::LocalTransform>(previewEntity);
                transform != nullptr) {
                transform->position = viewportCamera.target();
            }
            if (auto* emitter =
                    viewportVfxPreviewWorld.registry().try_get<hbn::vfx::VfxEmitter>(previewEntity);
                emitter != nullptr) {
                emitter->effect = vfxEditorWindow.editor().effect();
                emitter->playing = true;
                emitter->playRate = 1.0F;
                std::string gpuPath;
                if (!hbn::vfx::resolveVfxCompanionPath(
                        vfxEditorWindow.editor().sourcePath(),
                        vfxEditorWindow.editor().metadata().gpuAssetPath, options.assetsRoot,
                        gpuPath)) {
                    gpuPath.clear();
                }
                emitter->assetPath = std::move(gpuPath);
            }
        } else if (viewportVfxPreviewEntity.valid()) {
            viewportVfxPreviewWorld.commands().destroy(viewportVfxPreviewEntity);
            viewportVfxPreviewWorld.endFrame(0.0F);
            viewportVfxPreviewEntity = hbn::PersistentId::invalid();
            viewportVfxPreview.reset();
            previewAssets.clearSprites();
        }
        if (previewAssets.registry.scene() != nullptr) {
            hbn::vfx::VfxCameraBasis basis;
            basis.right =
                hbn::Vec3{camera.world.values[0], camera.world.values[1], camera.world.values[2]};
            basis.up =
                hbn::Vec3{camera.world.values[4], camera.world.values[5], camera.world.values[6]};
            basis.forward =
                hbn::Vec3{camera.world.values[8], camera.world.values[9], camera.world.values[10]};
            editorVfx.setCameraBasis(basis);
            viewportVfxPreview.setCameraBasis(basis);
            if (editorVfxDeltaSeconds > 0.0F) {
                previewAssets.clearSprites();
                std::string vfxError;
                if (!editorVfx.update(preview, previewAssets.registry, &device,
                                      editorVfxDeltaSeconds, &vfxError) &&
                    !vfxError.empty() && !editorVfxErrorReported) {
                    editorVfxErrorReported = true;
                    std::fprintf(stderr, "editor vfx update failed: %s\n", vfxError.c_str());
                }
                if (viewportVfxActive) {
                    std::string previewError;
                    if (!viewportVfxPreview.update(viewportVfxPreviewWorld, previewAssets.registry,
                                                   &device, editorVfxDeltaSeconds, &previewError) &&
                        !previewError.empty() && !editorVfxErrorReported) {
                        editorVfxErrorReported = true;
                        std::fprintf(stderr, "editor VFX viewport preview failed: %s\n",
                                     previewError.c_str());
                    }
                }
                previewAssets.copyTo(scene);
                editorVfxDeltaSeconds = 0.0F;
            }
            previewAssets.copySpritesTo(scene);
        }
        if (viewportVfxActive && vfxEditorWindow.viewportPreviewIsolate()) {
            scene.objects.clear();
            previewEntityIds.clear();
        }
#endif
        scene.recomputeBounds();
    };
    syncEditorScene();

    const auto emitEditorDebugDraw = [&]() {
        if (!showDebugDraw) {
            return;
        }
        hbn::World& world =
            pie.active() && pie.playWorld() != nullptr ? *pie.playWorld() : activeWorld();
        hbn::render::DebugDraw* debugLines = hbn::render::debugDraw(world);
        if (debugLines == nullptr) {
            hbn::render::installDebugDraw(world);
            debugLines = hbn::render::debugDraw(world);
        }
        if (debugLines == nullptr) {
            return;
        }
        appendEditorWorldAxes(*debugLines);
        if (!pie.active()) {
            for (const hbg::Bounds& bounds : editorSelectedBounds) {
                appendEditorBounds(*debugLines, bounds);
            }
        }
        for (const entt::entity entity : world.registry().view<const hbn::Camera>()) {
            if (world.registry().try_get<hbn::Disabled>(entity) != nullptr ||
                world.registry().try_get<hbn::LocalTransform>(entity) == nullptr) {
                continue;
            }
            const auto* camera = world.registry().try_get<hbn::Camera>(entity);
            if (camera != nullptr) {
                appendEditorCameraFrustum(*debugLines, editorEntityWorldMatrix(world, entity),
                                          *camera);
            }
        }
        appendEditorPlanarGizmos(*debugLines, world);
    };

    hbn::script::ScriptCompileConfig compileConfig;
    compileConfig.projectPath = options.scriptProject;
    compileConfig.outputDirectory = options.scriptOutput;
    hbn::editor::EditorConsole console;
    hbn::diagnostics::CvarRegistry cvarRegistry;
    hbn::diagnostics::ConsoleService consoleService;
    hbn::diagnostics::FirstBatchCvarDefaults cvarDefaults;
    cvarDefaults.consoleEnabled = true;
    std::string cvarError;
    if (!hbn::diagnostics::registerFirstBatchCvars(cvarRegistry, cvarDefaults, &cvarError)) {
        std::fprintf(stderr, "editor cvar registration failed: %s\n", cvarError.c_str());
    }
    if (!hbn::diagnostics::registerCvarConsoleCommands(consoleService, cvarRegistry)) {
        std::fprintf(stderr, "editor cvar console commands unavailable\n");
    }
    cvarRegistry.addListener("r.shadows", [&device](const hbn::diagnostics::CvarInfo& info) {
        device.setShadowsEnabled(info.value == "true");
    });
    cvarRegistry.addListener("r.gpu_deformation",
                             [&device](const hbn::diagnostics::CvarInfo& info) {
                                 device.setGpuDeformationEnabled(info.value == "true");
                             });
    cvarRegistry.addListener("r.debug_view", [&device](const hbn::diagnostics::CvarInfo& info) {
        std::string viewError;
        if (!device.setDebugView(info.value, &viewError)) {
            std::fprintf(stderr, "editor debug view: %s\n", viewError.c_str());
        }
    });
    cvarRegistry.addListener("time.scale",
                             [&editorTimeScale](const hbn::diagnostics::CvarInfo& info) {
                                 editorTimeScale = std::atof(info.value.c_str());
                             });
    cvarRegistry.addListener("time.paused",
                             [&editorPaused](const hbn::diagnostics::CvarInfo& info) {
                                 editorPaused = info.value == "true";
                             });
    cvarRegistry.addListener("debugdraw.enabled",
                             [&showDebugDraw](const hbn::diagnostics::CvarInfo& info) {
                                 showDebugDraw = info.value == "true";
                             });
    cvarRegistry.addListener("debugdraw.depth_test",
                             [&debugDrawDepthTest](const hbn::diagnostics::CvarInfo& info) {
                                 debugDrawDepthTest = info.value == "true";
                             });
    cvarRegistry.addListener("gpu.markers", [&device](const hbn::diagnostics::CvarInfo& info) {
        device.setGpuMarkersEnabled(info.value == "true");
    });
    cvarRegistry.addListener("r.pso.cache", [&device](const hbn::diagnostics::CvarInfo& info) {
        std::string psoError;
        if (!device.setPsoCacheEnabled(info.value == "true", &psoError)) {
            std::fprintf(stderr, "editor pso cache: %s\n", psoError.c_str());
        }
    });
    hbn::editor::EditorCommandService editorCommandService;
    hbn::editor::EditorConsoleCommands editorConsoleCommands(consoleService, editorCommandService,
                                                             history);
    hbn::editor::EditorConsoleCommandContext consoleCommandContext;
    consoleCommandContext.activeWorld = [&]() -> hbn::World* { return &activeWorld(); };
    consoleCommandContext.assets = [&]() -> hbn::asset::AssetService* {
        return previewAssetService;
    };
    consoleCommandContext.pieActive = [&] { return pie.active(); };
    editorConsoleCommands.setContext(std::move(consoleCommandContext));
    if (!editorConsoleCommands.registerCommands()) {
        ui.setText("status", "editor console commands unavailable");
    }
    std::array<char, 1024> consoleCommandInput{};
    std::array<char, 64 * 1024> consoleBatchInput{};
    std::array<char, 128> consoleFilterInput{};
    std::string consoleCommandStatus;
    std::string consoleBatchStatus;
    bool consoleBatchContinueOnError = false;
    std::string gpuCaptureStatus;
    const auto captureGpuFrame = [&device, &gpuCaptureStatus](std::string* error) {
        std::string captureError;
        if (!device.requestGpuCapture(&captureError)) {
            gpuCaptureStatus = tr("GPU capture failed: ") + captureError;
            if (error != nullptr) {
                *error = captureError;
            }
            return false;
        }
        gpuCaptureStatus = tr("GPU capture requested for the next frame.");
        if (error != nullptr) {
            error->clear();
        }
        return true;
    };
    if (!consoleService.registerCommand(
            hbn::diagnostics::ConsoleCommandDesc{
                "gpu.capture", "", "Request a RenderDoc capture of the next frame", "gpu", false},
            [&captureGpuFrame](const std::span<const std::string_view> args) {
                if (!args.empty()) {
                    return hbn::diagnostics::ConsoleResult{false, {}, "usage: gpu.capture"};
                }
                std::string captureError;
                if (!captureGpuFrame(&captureError)) {
                    return hbn::diagnostics::ConsoleResult{false, {}, std::move(captureError)};
                }
                return hbn::diagnostics::ConsoleResult{true, "GPU capture requested", {}};
            })) {
        ui.setText("status", "GPU capture command unavailable");
    }
    int consoleHistoryIndex = -1;
    hbn::editor::ScriptBuildPanel panel(console, service, compileConfig);
    std::unique_ptr<hbn::editor::EditorAssetImport> assetImport;
    hbn::editor::EditorAssetImportWindow assetImportWindow;
    if (assetImportConfigured) {
        assetImport = std::make_unique<hbn::editor::EditorAssetImport>(console, assetImportConfig);
        std::string importError;
        if (!assetImport->initialize(&importError) && !importError.empty()) {
            std::fprintf(stderr, "editor asset import failed: %s\n", importError.c_str());
        }
    }
    hbn::editor::EditorPackConfig packConfig;
    packConfig.packagerPath = options.packager;
    packConfig.gamePath = options.gameExe;
    packConfig.assetsRoot = options.assetsRoot;
    packConfig.outputDirectory = options.packageOutput;
    packConfig.package = options.package;
    packConfig.version = options.packageVersion;
    packConfig.scriptAssembly = options.scriptAssembly;
    packConfig.scriptRuntimeConfig = options.runtimeConfig;
    packConfig.scriptBootstrap = options.bootstrap;
    packConfig.scriptClass = options.scriptClass;
    hbn::editor::EditorPackPanel packPanel(console, std::move(packConfig));
    ui.setValue("package-output", packPanel.config().outputDirectory);
    hbn::editor::EditorHlodBakeConfig hlodBakeConfig;
    hlodBakeConfig.worldBakePath = "hbn_world_bake";
    hlodBakeConfig.scenePath = options.sceneFile;
    hlodBakeConfig.outputDirectory = "build/world_bake";
    hbn::editor::EditorHlodBakePanel hlodBakePanel(console, std::move(hlodBakeConfig));
    ui.setValue("hlod-bake-tool", hlodBakePanel.config().worldBakePath);
    ui.setValue("hlod-bake-scene", hlodBakePanel.config().scenePath);
    ui.setValue("hlod-bake-output", hlodBakePanel.config().outputDirectory);
    ui.setValue("hlod-bake-name", hlodBakePanel.config().name);
    ui.setValue("hlod-bake-grid-x", "32");
    ui.setValue("hlod-bake-grid-z", "32");
    ui.setValue("hlod-bake-cell-size", "128");
    ui.setValue("hlod-bake-mesh-dir", "");
    std::string hlodBakeStatus;
#if defined(HBN_EDITOR_HAS_WATER)
    hbn::editor::EditorWaterPanel waterPanel;
    waterPanel.create("Water");
    ui.setValue("water-panel-path", "");
    ui.setValue("water-save-path", "");
    ui.setValue("water-new-name", "Water");
    ui.setValue("water-new-center-x", "0");
    ui.setValue("water-new-center-z", "0");
    ui.setValue("water-new-extent-x", "10");
    ui.setValue("water-new-extent-z", "10");
    ui.setValue("water-new-surface", "0");
    std::string waterStatus;
    bool waterViewportPreview = true;
    bool waterViewportEdit = true;
    bool waterTerrainSnap = false;
    bool waterViewportDragging = false;
    std::size_t waterDragVolume = 0;
    float waterDragOffsetX = 0.0F;
    float waterDragOffsetZ = 0.0F;
    bool waterViewportCreate = false;
    bool waterViewportCreating = false;
    float waterCreateStartX = 0.0F;
    float waterCreateStartZ = 0.0F;
    float waterCreateCurrentX = 0.0F;
    float waterCreateCurrentZ = 0.0F;
#endif
    const auto refreshPackageStatus = [&]() {
        ui.setText("package-status",
                   packPanel.configured()
                       ? "package ready: " + packPanel.config().package
                       : "packaging not configured (--packager/--game-exe/--assets-root)");
    };
    refreshPackageStatus();

    std::error_code localizationPathError;
    const std::filesystem::path editorSourceRoot =
        options.sourceRoot.empty() ? std::filesystem::current_path(localizationPathError)
                                   : std::filesystem::path(options.sourceRoot);
    const std::string localizationRoot = !options.localizationRoot.empty()
                                             ? options.localizationRoot
                                             : (editorSourceRoot / "localization").string();
    const std::string localizationRmlRoot =
        !options.sourceRoot.empty()
            ? options.sourceRoot
            : (!options.assetsRoot.empty()
                   ? options.assetsRoot
                   : std::filesystem::current_path(localizationPathError).string());
    hbn::editor::LocalizationProject localizationProject;
    hbn::editor::LocalizationPanelState localizationPanelState;
    {
        std::string localizationError;
        if (!localizationProject.load(localizationRoot, &localizationError)) {
            localizationPanelState.status = std::move(localizationError);
        } else {
            std::string scanError;
            if (!localizationProject.scanRmlUsage(localizationRmlRoot, &scanError)) {
                localizationPanelState.status = "loaded; " + scanError;
            } else if (!localizationProject.loadResources(localizationRmlRoot, &scanError)) {
                localizationPanelState.status = "loaded; " + scanError;
            } else {
                localizationPanelState.status = tr("localization loaded");
            }
        }
    }
    hbn::editor::LocalizationPanelConfig localizationPanelConfig{
        .localizationRoot = localizationRoot,
        .rmlRoot = localizationRmlRoot,
        .basePackage = options.assetsRoot,
        .languageOutput = options.languageOutput.empty() ? (editorSourceRoot / "languages").string()
                                                         : options.languageOutput,
        .languagePackTool =
            options.langPackTool.empty() ? std::string("hbn_lang_pack") : options.langPackTool,
    };

    hbn::asset::AssetConfig assetConfig;
    assetConfig.root = options.assetsRoot;
    assetConfig.packageName = options.package;
    assetConfig.workerThreads = 1;
    assetConfig.frameBudgetMs = 2.0;
    hbn::editor::EditorAssetBrowser assetBrowser(console, assetConfig);
    localizationPanelConfig.assetExists = [&assetBrowser](std::string_view address) {
        return assetBrowser.initialized() && assetBrowser.assets().find(address).has_value();
    };
    localizationPanelConfig.runBuild = [&console](const std::string& command) {
        hbn::editor::LocalizationBuildResult result;
        std::unique_ptr<hbn::platform::IProcess> process = hbn::platform::createProcess();
        if (!process) {
            result.started = false;
            result.error = "platform process service is unavailable";
            return result;
        }
        hbn::platform::ProcessDesc desc;
        desc.commandLine = command;
        const hbn::Result<hbn::platform::ProcessOutput> captured = process->runCapture(desc);
        if (!captured) {
            result.started = false;
            result.error = captured.error();
            return result;
        }
        result.exitCode = captured.value().exitCode;
        result.output = captured.value().output;
        console.append(hbn::editor::EditorLogSeverity::Info, "language pack build");
        if (!result.output.empty()) {
            console.appendOutput(result.output);
        }
        if (result.exitCode != 0) {
            result.error =
                "language pack build exited with code " + std::to_string(result.exitCode);
            console.append(hbn::editor::EditorLogSeverity::Error, result.error);
        }
        return result;
    };
    localizationPanelConfig.previewResource =
        [&console, localizationRmlRoot](const hbn::editor::LocalizationResourceRow& row,
                                        std::string* error) {
            std::string source = row.defaultSource;
            if (source.empty()) {
                for (const std::string& candidate : row.sources) {
                    if (!candidate.empty()) {
                        source = candidate;
                        break;
                    }
                }
            }
            if (source.empty()) {
                if (error != nullptr) {
                    *error = "resource has no source file";
                }
                return false;
            }
            std::filesystem::path path(source);
            if (path.is_relative()) {
                path = std::filesystem::path(localizationRmlRoot) / path;
            }
            if (!std::filesystem::is_regular_file(path)) {
                if (error != nullptr) {
                    *error = "resource source file is missing: " + path.string();
                }
                return false;
            }
            std::unique_ptr<hbn::platform::IProcess> process = hbn::platform::createProcess();
            if (!process) {
                if (error != nullptr) {
                    *error = "platform process service is unavailable";
                }
                return false;
            }
            hbn::platform::ProcessDesc desc;
#if defined(_WIN32)
            desc.commandLine = "cmd /c start \"\" \"" + path.string() + "\"";
#elif defined(__APPLE__)
            desc.commandLine = "open \"" + path.string() + "\"";
#else
            desc.commandLine = "xdg-open \"" + path.string() + "\"";
#endif
            const hbn::Result<int> opened = process->run(desc);
            if (!opened) {
                if (error != nullptr) {
                    *error = opened.error();
                }
                return false;
            }
            console.append(hbn::editor::EditorLogSeverity::Info,
                           "resource preview opened: " + path.string());
            return true;
        };
    std::vector<hbn::editor::EditorDependencyNode> assetDependencyNodes;
    if (!options.assetsRoot.empty()) {
        std::string assetError;
        if (!assetBrowser.initialize(&assetError)) {
            std::fprintf(stderr, "editor asset browser failed: %s\n", assetError.c_str());
        } else if (!options.sourceRoot.empty()) {
            assetBrowser.addSourceSpriteSheets(options.sourceRoot);
        }
    }
    hbn::asset::AssetCatalogService variantCatalog;
    hbn::asset::AssetVariantService variantService;
    hbn::editor::EditorVariantWindow variantWindow;
    std::string variantCatalogPath;
    bool variantCatalogLoaded = false;
    if (assetBrowser.initialized()) {
        previewAssetService = &assetBrowser.assets();
        previewAssets.initialize(assetBrowser.assets(),
                                 static_cast<std::uint32_t>(scene.meshes.size()),
                                 static_cast<std::uint32_t>(scene.materials.size()),
                                 static_cast<std::uint32_t>(scene.images.size()));
        const std::filesystem::path catalogCandidate =
            std::filesystem::path(options.assetsRoot) / "asset_catalog.json";
        std::error_code catalogError;
        if (!options.assetsRoot.empty() &&
            std::filesystem::is_regular_file(catalogCandidate, catalogError)) {
            std::string loadError;
            variantCatalogLoaded =
                variantCatalog.load(assetBrowser.assets(), catalogCandidate.string(), &loadError);
            if (!variantCatalogLoaded) {
                std::fprintf(stderr, "editor variant catalog failed: %s\n", loadError.c_str());
            }
        }
        if (variantCatalogLoaded) {
            std::string initializeError;
            if (!variantService.initialize(assetBrowser.assets(), previewAssets.registry,
                                           variantCatalog, &initializeError)) {
                std::fprintf(stderr, "editor variant service failed: %s\n",
                             initializeError.c_str());
            }
            variantCatalogPath = catalogCandidate.string();
            std::map<std::string, std::size_t> variantCounts;
            for (const hbn::asset::AssetVariantSet& set : variantCatalog.assets()) {
                variantCounts.emplace(set.logical.toHex(), set.variants.size());
            }
            assetBrowser.setVariantCounts(std::move(variantCounts));
        }
    }
    timelineEditorWindow.setPreviewSource(
        [&]() -> hbn::World& { return activeWorld(); },
        [&]() -> hbn::asset::AssetService* { return previewAssetService; }, options.assetsRoot);
    std::unordered_set<std::string> failedPreviewAudioClips;
    bool previewAudioWasActive = false;
    variantWindow.bindProject(projectLoaded ? &projectConfig : nullptr, projectConfig.projectFile);
    variantWindow.bindRuntime(&variantCatalog, variantCatalogLoaded ? &variantService : nullptr);
    if (assetImport != nullptr) {
        assetImport->setReloadCallback(
            [&previewAssetService, &previewAssets, &assetBrowser, &variantCatalog,
             &variantCatalogLoaded, &variantCatalogPath, import = assetImport.get()](
                const std::vector<std::string>& changedSources, std::string* error) {
                if (previewAssetService == nullptr) {
                    return true;
                }
                if (!previewAssetService->reloadManifest(error)) {
                    return false;
                }
                if (variantCatalogLoaded && !variantCatalogPath.empty()) {
                    if (!variantCatalog.reload(error)) {
                        return false;
                    }
                    std::map<std::string, std::size_t> variantCounts;
                    for (const hbn::asset::AssetVariantSet& set : variantCatalog.assets()) {
                        variantCounts.emplace(set.logical.toHex(), set.variants.size());
                    }
                    assetBrowser.setVariantCounts(std::move(variantCounts));
                }
                return previewAssets.requestReloads(
                    *previewAssetService, import->assetsForSources(changedSources), error);
            });
    }
    if (!options.sandboxPluginPaths.empty()) {
        std::vector<std::string> allowedAssetRoots = options.sandboxAssetRoots;
        if (allowedAssetRoots.empty() && !options.assetsRoot.empty()) {
            allowedAssetRoots.push_back(options.assetsRoot);
        }
        for (const std::string& sandboxPluginPath : options.sandboxPluginPaths) {
            auto sandboxAssetHandles =
                std::make_shared<std::unordered_map<std::uint64_t, hbn::asset::AssetHandle>>();
            auto sandboxNextAssetId = std::make_shared<std::uint64_t>(1);
            hbn::asset::AssetService* sandboxAssets = previewAssetService;

            hbn::plugin::sandbox::SandboxPluginRuntimeConfig sandboxConfig;
            sandboxConfig.hostExecutable =
                options.sandboxHostPath.empty()
                    ? (executableDirectory / "hbn_plugin_host.exe").string()
                    : options.sandboxHostPath;
            sandboxConfig.pluginPath = sandboxPluginPath;
            sandboxConfig.allowedPluginRoots = options.sandboxPluginRoots;
            sandboxConfig.security = options.sandboxAppContainer
                                         ? hbn::platform::ChildProcessSecurity::AppContainer
                                         : hbn::platform::ChildProcessSecurity::RestrictedToken;
            sandboxConfig.networkCapabilities = options.sandboxNetworkCapabilities;
            sandboxConfig.logSink = [](const hbn::plugin::sandbox::SandboxLogEvent& event) {
                const char* level = "info";
                switch (event.level) {
                case hbn::plugin::sandbox::SandboxLogLevel::Trace:
                    level = "trace";
                    break;
                case hbn::plugin::sandbox::SandboxLogLevel::Debug:
                    level = "debug";
                    break;
                case hbn::plugin::sandbox::SandboxLogLevel::Info:
                    level = "info";
                    break;
                case hbn::plugin::sandbox::SandboxLogLevel::Warn:
                    level = "warn";
                    break;
                case hbn::plugin::sandbox::SandboxLogLevel::Error:
                    level = "error";
                    break;
                case hbn::plugin::sandbox::SandboxLogLevel::Fatal:
                    level = "fatal";
                    break;
                }
                std::fprintf(stderr, "[sandbox:%s] %s: %s\n", level, event.category.c_str(),
                             event.message.c_str());
            };
            sandboxConfig.assetBridge.allowedRoots = allowedAssetRoots;
            if (sandboxAssets != nullptr) {
                sandboxConfig.assetBridge.backend.load =
                    [sandboxAssets, assetRoot = options.assetsRoot, sandboxAssetHandles,
                     sandboxNextAssetId](std::string_view location)
                    -> hbn::Result<hbn::plugin::sandbox::SandboxAssetRecord> {
                    const std::optional<hbn::asset::AssetInfo> info = sandboxAssets->find(location);
                    if (!info.has_value() || info->path.empty()) {
                        return hbn::Result<hbn::plugin::sandbox::SandboxAssetRecord>::failure(
                            "sandbox asset is not in the mounted asset service");
                    }
                    std::filesystem::path resolved = std::filesystem::path(info->path);
                    if (resolved.is_relative() && !assetRoot.empty()) {
                        resolved = std::filesystem::path(assetRoot) / resolved;
                    }
                    const auto canonical =
                        hbn::plugin::sandbox::canonicalizeSandboxFilePath(resolved.string());
                    if (!canonical.hasValue()) {
                        return hbn::Result<hbn::plugin::sandbox::SandboxAssetRecord>::failure(
                            canonical.error());
                    }
                    const hbn::asset::AssetHandle handle = sandboxAssets->load(location);
                    if (!handle.valid()) {
                        return hbn::Result<hbn::plugin::sandbox::SandboxAssetRecord>::failure(
                            "sandbox asset could not be loaded");
                    }
                    const std::uint64_t assetId = (*sandboxNextAssetId)++;
                    (*sandboxAssetHandles)[assetId] = handle;
                    return hbn::Result<hbn::plugin::sandbox::SandboxAssetRecord>::success(
                        hbn::plugin::sandbox::SandboxAssetRecord{assetId, canonical.value()});
                };
                sandboxConfig.assetBridge.backend.release =
                    [sandboxAssets, sandboxAssetHandles](std::uint64_t id) {
                        const auto it = sandboxAssetHandles->find(id);
                        if (it != sandboxAssetHandles->end()) {
                            sandboxAssets->release(it->second);
                            sandboxAssetHandles->erase(it);
                        }
                    };
            }

            auto sandboxRuntime = std::make_unique<hbn::plugin::sandbox::SandboxPluginRuntime>();
            const auto sandboxStarted =
                sandboxRuntime->start(editorWorld, std::move(sandboxConfig));
            if (!sandboxStarted) {
                const std::string message = "sandbox plugin load failed: " + sandboxPluginPath +
                                            ": " + sandboxStarted.error();
                std::fprintf(stderr, "%s\n", message.c_str());
                pluginStartupMessage = message;
                continue;
            }
            std::fprintf(stderr, "editor sandbox plugin loaded: %s pid=%u\n",
                         sandboxPluginPath.c_str(), sandboxRuntime->processId());
            editorSandboxPlugins.push_back(std::move(sandboxRuntime));
        }
    }
#if defined(HBN_EDITOR_HAS_AI)
    std::unique_ptr<hbn::ai::BehaviorTreeService> editorBehaviorTree;
    std::vector<hbn::ai::BehaviorTreeDebugNode> editorBtNodes;
    hbn::PersistentId editorBtLoaded{};
    std::string editorBtStatus = "BT: select a BehaviorTreeAgent";
#endif
#if defined(HBN_EDITOR_HAS_NAV)
    std::string editorNavBakeStatus = "NavMesh: no bake";
    std::string editorNavBakeOutput = "navmesh.hbnnav";
    std::uint64_t editorNavBakeHash = 0;
    std::size_t editorNavBakeBytes = 0;
    std::size_t editorNavBakeTiles = 0;
    bool editorNavBakeSplit = false;
    float editorNavBakeProgress = 0.0F;
    EditorNavBakeJob editorNavBakeJob;
    std::string editorNavBakePendingOutput;
    bool editorNavBakePendingSplit = false;
    bool editorNavShowMissingTiles = true;
    const auto finishEditorNavBake = [&](EditorNavBakeResult result) {
        editorNavBakeProgress = result.tiles.empty() ? 0.0F : 1.0F;
        if (result.tiles.empty()) {
            ui.setText("nav-bake-status", "NavMesh bake failed: " + result.error);
            ui.setText("nav-bake-hash", "-");
            return;
        }
        std::string writeError;
        bool written = true;
        if (editorNavBakePendingSplit) {
            const std::filesystem::path directory(editorNavBakePendingOutput);
            std::error_code fsError;
            std::filesystem::create_directories(directory, fsError);
            if (fsError) {
                writeError = "output directory: " + fsError.message();
                written = false;
            }
            for (const hbn::nav::NavMeshBuildResult& tile : result.tiles) {
                if (!written) {
                    break;
                }
                std::string name =
                    "tile_" + std::to_string(tile.tileX) + "_" + std::to_string(tile.tileY);
                if (tile.tileLayer != 0) {
                    name += "_" + std::to_string(tile.tileLayer);
                }
                name += ".hbnnav";
                written = writeBinaryFile((directory / name).string(), tile.bytes, &writeError);
            }
        } else {
            written = writeBinaryFile(editorNavBakePendingOutput, result.tiles.front().bytes,
                                      &writeError);
        }
        if (!written) {
            editorNavBakeProgress = 0.0F;
            ui.setText("nav-bake-status", "NavMesh write failed: " + writeError);
            return;
        }
        editorNavMesh = std::make_unique<hbn::nav::NavMeshService>();
        std::string loadError;
        bool loaded = editorNavMesh->load(result.tiles.front().bytes, &loadError);
        for (std::size_t index = 1; loaded && index < result.tiles.size(); ++index) {
            loaded = editorNavMesh->addTile(result.tiles[index].bytes, &loadError);
        }
        editorNavLines.clear();
        editorNavTiles.clear();
        if (loaded) {
            (void)editorNavMesh->debugLines(editorNavLines);
            editorNavTiles = editorNavMesh->tiles();
        } else {
            editorNavMesh.reset();
        }
        editorNavBakeHash = result.sourceHash;
        editorNavBakeBytes = result.bytes;
        editorNavBakeTiles = result.tiles.size();
        std::ostringstream status;
        status << "NavMesh baked: " << editorNavBakeTiles << " tile(s), " << editorNavBakeBytes
               << " bytes, sourceHash=" << std::hex << editorNavBakeHash;
        ui.setText("nav-bake-status", status.str());
        ui.setText("nav-bake-hash", status.str());
        ui.setText("inspector-message", status.str());
    };
#endif
#if defined(HBN_EDITOR_HAS_AI)
    if (previewAssetService != nullptr) {
        editorBehaviorTree = std::make_unique<hbn::ai::BehaviorTreeService>();
        std::string btError;
        if (!editorBehaviorTree->initialize(editorWorld, previewAssetService, &btError)) {
            editorBehaviorTree.reset();
            editorBtStatus = "BT unavailable: " + btError;
        }
    } else {
        editorBtStatus = "BT unavailable: set --assets-root";
    }
#endif
    const auto refreshAssets = [&]() {
        ui.setText("vfx-asset-info", "vfx asset: select a .vfx.json");
        if (!assetBrowser.initialized()) {
            ui.setText("asset-status", options.assetsRoot.empty()
                                           ? "assets unavailable: set --assets-root"
                                           : "assets unavailable: " + assetBrowser.error());
            return;
        }
        const std::vector<hbn::editor::EditorAssetView> items = assetBrowser.items();
        std::string status = "assets " + std::to_string(items.size()) + "/" +
                             std::to_string(assetBrowser.totalCount());
        if (!assetBrowser.selectedAddress().empty()) {
            status += " selected " + assetBrowser.selectedAddress();
        }
        ui.setText("asset-status", status);
        const auto selected = assetBrowser.selected();
        assetDependencyNodes.clear();
        if (!selected.has_value()) {
            ui.setText("asset-dependencies", "dependencies: select an asset");
        } else {
            assetDependencyNodes = assetBrowser.dependencyTree(selected->address);
            ui.setText("asset-dependencies",
                       assetDependencyNodes.empty()
                           ? "dependencies: none"
                           : "dependencies: " + std::to_string(assetDependencyNodes.size()));
            if (selected->address.ends_with(".animator.json")) {
                std::ifstream file(selected->path, std::ios::binary);
                const std::string text((std::istreambuf_iterator<char>(file)),
                                       std::istreambuf_iterator<char>());
                hbn::scene::AnimatorControllerAsset controller;
                std::string parseError;
                if (!text.empty() &&
                    hbn::scene::parseAnimatorController(text, controller, &parseError)) {
                    ui.setText("asset-status",
                               status + " | animator: params=" +
                                   std::to_string(controller.graph.parameters.size()) +
                                   " layers=" + std::to_string(controller.graph.layers.size()) +
                                   " clips=" + std::to_string(controller.clips.size()));
                } else {
                    ui.setText("asset-status", status + " | animator invalid: " + parseError);
                }
            }
#if defined(HBN_HAS_VFX)
            if (selected->type == "VfxEffectAsset") {
                hbn::vfx::VfxEffectDesc effect;
                hbn::vfx::VfxEffectAssetMetadata metadata;
                std::string vfxError;
                if (hbn::vfx::loadVfxEffectAssetFile(selected->path, effect, metadata, &vfxError)) {
                    std::string info =
                        "vfx: " + (effect.name.empty() ? std::string("(unnamed)") : effect.name) +
                        " rate=" + formatFloat(effect.emissionRate) +
                        " life=" + formatFloat(effect.lifetime) +
                        " max=" + std::to_string(effect.maxParticles) +
                        " duration=" + formatFloat(effect.duration);
                    if (!metadata.gpuAssetPath.empty()) {
                        info += " gpu=" + metadata.gpuAssetPath;
                    }
                    ui.setText("vfx-asset-info", info);
                } else {
                    ui.setText("vfx-asset-info", "vfx invalid: " + vfxError);
                }
            }
#endif
        }
    };
    refreshAssets();
    const auto openSpriteEditorAsset = [&](const hbn::editor::EditorAssetView& item) {
        std::string error;
        if (item.type == "TextureAsset") {
            std::string textureAddress = item.address;
            if (std::filesystem::path(textureAddress).extension().empty() &&
                !options.sourceRoot.empty()) {
                for (const char* extension : {".png", ".tga", ".jpg", ".jpeg", ".bmp"}) {
                    const std::filesystem::path candidate =
                        std::filesystem::path(options.sourceRoot) / (textureAddress + extension);
                    std::error_code fsError;
                    if (std::filesystem::is_regular_file(candidate, fsError)) {
                        textureAddress += extension;
                        break;
                    }
                }
            }
            std::filesystem::path relative(item.address);
            relative.replace_extension(".spritesheet");
            const std::filesystem::path savePath =
                options.sourceRoot.empty() ? relative
                                           : std::filesystem::path(options.sourceRoot) / relative;
            if (!spriteEditorWindow.openTexture(textureAddress, savePath.string(), 0, 0, &error)) {
                std::fprintf(stderr, "sprite editor open failed: %s\n", error.c_str());
            }
            return;
        }
        if (item.type == "SpriteSheetAsset") {
            if (!spriteEditorWindow.openSheetFile(item.path, &error)) {
                std::fprintf(stderr, "sprite editor open failed: %s\n", error.c_str());
            }
            return;
        }
        if (item.sheet.empty()) {
            return;
        }
        std::vector<std::filesystem::path> candidates;
        if (!options.sourceRoot.empty()) {
            candidates.push_back(std::filesystem::path(options.sourceRoot) / item.sheet);
        }
        candidates.push_back(std::filesystem::path(item.sheet));
        for (const std::filesystem::path& candidate : candidates) {
            std::error_code fsError;
            if (!std::filesystem::is_regular_file(candidate, fsError)) {
                continue;
            }
            if (spriteEditorWindow.openSheetFile(candidate.string(), &error)) {
                return;
            }
            std::fprintf(stderr, "sprite editor open failed: %s\n", error.c_str());
            return;
        }
        if (!spriteEditorWindow.openSheetFile(candidates.front().string(), &error)) {
            std::fprintf(stderr, "sprite editor open failed: %s\n", error.c_str());
        }
    };
    const auto openVfxEditorAsset = [&](const hbn::editor::EditorAssetView& item) {
        std::string error;
        if (item.type != "VfxEffectAsset") {
            ui.setText("asset-status", "VFX Editor requires a .vfx.json asset");
            return;
        }
        if (!vfxEditorWindow.openFile(item.path, &error)) {
            ui.setText("asset-status", "VFX Editor failed: " + error);
            return;
        }
        ui.setText("asset-status", "VFX Editor opened: " + item.address);
    };
    const auto openAnimatorEditorAsset = [&](const hbn::editor::EditorAssetView& item) {
        std::string error;
        if (timelineFiles == nullptr ||
            !animatorEditorWindow.openFile(item.path, *timelineFiles, &error)) {
            ui.setText("asset-status", "Animator Editor failed: " + error);
            return;
        }
        animatorEditorWindow.setVisible(true);
        ui.setText("asset-status", "Animator Editor opened: " + item.address);
    };
    const auto openClipEditorAsset = [&](const hbn::editor::EditorAssetView& item) {
        std::string error;
        if (timelineFiles == nullptr ||
            !clipEditorWindow.openFile(item.path, *timelineFiles, &error)) {
            ui.setText("asset-status", "Clip Editor failed: " + error);
            return;
        }
        clipEditorWindow.setVisible(true);
        ui.setText("asset-status", "Clip Editor opened: " + item.address);
    };
    const auto openAvatarMaskEditorAsset = [&](const hbn::editor::EditorAssetView& item) {
        std::string error;
        if (timelineFiles == nullptr ||
            !avatarMaskEditorWindow.openFile(item.path, *timelineFiles, &error)) {
            ui.setText("asset-status", "Avatar Mask Editor failed: " + error);
            return;
        }
        avatarMaskEditorWindow.setVisible(true);
        ui.setText("asset-status", "Avatar Mask Editor opened: " + item.address);
    };
    const auto openTimelineEditorAsset = [&](const hbn::editor::EditorAssetView& item) {
        std::string error;
        if (timelineFiles == nullptr) {
            ui.setText("asset-status", "Timeline Editor failed: file system unavailable");
            return;
        }
        std::filesystem::path path(item.path);
        std::error_code fsError;
        if ((path.empty() || !std::filesystem::is_regular_file(path, fsError)) &&
            !options.sourceRoot.empty()) {
            path = std::filesystem::path(options.sourceRoot) / item.address;
        }
        if (!timelineEditorWindow.openFile(path.string(), *timelineFiles, &error)) {
            ui.setText("asset-status", "Timeline Editor failed: " + error);
            return;
        }
        timelineEditorWindow.setVisible(true);
        ui.setText("asset-status", "Timeline Editor opened: " + item.address);
    };
    const auto createDefaultSprite = [&](const hbn::editor::DefaultSpriteKind kind) {
        if (options.sourceRoot.empty()) {
            ui.setText("asset-status", "cannot create sprite: --source-root is not configured");
            return;
        }
        hbn::editor::DefaultSpriteAssetOptions createOptions;
        hbn::editor::DefaultSpriteAssetResult result;
        std::string error;
        if (!hbn::editor::createDefaultSpriteAsset(options.sourceRoot, kind, createOptions, &result,
                                                   &error)) {
            ui.setText("asset-status", "default sprite failed: " + error);
            return;
        }

        std::string address = result.sheetFile;
        std::error_code fsError;
        const std::filesystem::path relative =
            std::filesystem::relative(result.sheetPath, options.sourceRoot, fsError);
        if (!fsError) {
            address = relative.generic_string();
        }
        if (assetBrowser.initialized()) {
            assetBrowser.addSourceSpriteSheets(options.sourceRoot);
            assetBrowser.select(address);
        }
        refreshAssets();
        if (!spriteEditorWindow.openSheetFile(result.sheetPath, &error)) {
            ui.setText("asset-status", "sprite created but editor failed: " + error);
            return;
        }
        ui.setText("asset-status", "created default sprite: " + address);
    };
    if (!ui.onClick("open-sprite-editor", [&]() {
            const auto selected = assetBrowser.selected();
            if (!selected.has_value()) {
                return;
            }
            openSpriteEditorAsset(*selected);
        })) {
        std::fprintf(stderr, "editor sprite editor handler failed\n");
    }
    if (!ui.onClick("open-vfx-editor", [&]() {
            const auto selected = assetBrowser.selected();
            if (!selected.has_value()) {
                ui.setText("asset-status", "select a .vfx.json asset first");
                return;
            }
            openVfxEditorAsset(*selected);
        })) {
        std::fprintf(stderr, "editor VFX editor handler failed\n");
    }
    if (!ui.onClick("open-animator-editor", [&]() {
            const auto selected = assetBrowser.selected();
            if (!selected.has_value()) {
                ui.setText("asset-status", "select an animator asset first");
                return;
            }
            openAnimatorEditorAsset(*selected);
        })) {
        std::fprintf(stderr, "editor Animator editor handler failed\n");
    }
    if (!ui.onClick("open-clip-editor", [&]() {
            const auto selected = assetBrowser.selected();
            if (!selected.has_value()) {
                ui.setText("asset-status", "select an animation clip first");
                return;
            }
            openClipEditorAsset(*selected);
        })) {
        std::fprintf(stderr, "editor Clip editor handler failed\n");
    }
    if (!ui.onClick("open-avatar-mask-editor", [&]() {
            const auto selected = assetBrowser.selected();
            if (!selected.has_value()) {
                ui.setText("asset-status", "select an avatar mask first");
                return;
            }
            openAvatarMaskEditorAsset(*selected);
        })) {
        std::fprintf(stderr, "editor Avatar Mask editor handler failed\n");
    }
    if (!ui.onClick("apply-asset-filter", [&]() {
            assetBrowser.setFilter(ui.value("asset-filter"));
            refreshAssets();
        })) {
        std::fprintf(stderr, "editor asset filter handler failed\n");
    }
    if (!ui.onClickDelegated("asset-list", [&](std::string elementId) {
            constexpr std::string_view prefix = "asset-";
            if (!elementId.starts_with(prefix)) {
                return;
            }
            elementId.erase(0, prefix.size());
            std::size_t index = 0;
            const auto parsed =
                std::from_chars(elementId.data(), elementId.data() + elementId.size(), index);
            const std::vector<hbn::editor::EditorAssetView> items = assetBrowser.items();
            if (parsed.ec != std::errc{} || parsed.ptr != elementId.data() + elementId.size() ||
                index >= items.size()) {
                return;
            }
            if (assetBrowser.select(items[index].address)) {
                refreshAssets();
            }
        })) {
        std::fprintf(stderr, "editor asset list handler failed\n");
    }
    if (!ui.onClickDelegated("asset-dependencies", [&](std::string elementId) {
            constexpr std::string_view prefix = "asset-dep-";
            if (!elementId.starts_with(prefix)) {
                return;
            }
            elementId.erase(0, prefix.size());
            std::size_t index = 0;
            const auto parsed =
                std::from_chars(elementId.data(), elementId.data() + elementId.size(), index);
            if (parsed.ec != std::errc{} || parsed.ptr != elementId.data() + elementId.size() ||
                index >= assetDependencyNodes.size()) {
                return;
            }
            if (assetBrowser.select(assetDependencyNodes[index].address)) {
                refreshAssets();
            }
        })) {
        std::fprintf(stderr, "editor asset dependencies handler failed\n");
    }
    const auto refreshWatchStatus = [&]() {
        ui.setText("watch-status", panel.watching() ? "watching scripts" : "watch off");
    };
    const auto startScriptWatch = [&]() {
        if (!serviceReady) {
            ui.setText("status", "script service unavailable");
            return;
        }
        hbn::script::ScriptHotReloadConfig watchConfig;
        watchConfig.compile = compileConfig;
        watchConfig.pollInterval = std::chrono::milliseconds(250);
        std::string watchError;
        if (!panel.startWatch(watchConfig, &watchError)) {
            ui.setText("status", "watch failed: " + watchError);
            ui.setText("inspector-message", "watch failed: " + watchError);
            refreshWatchStatus();
            return;
        }
        refreshWatchStatus();
        ui.setText("log", buildLog(console, panel));
        ui.setText("status", "watching scripts");
    };
    refreshWatchStatus();
    bool panelsDirty = false;
    std::string inspectorFocusSection;
    const auto refreshGizmoState = [&]() {
        const char* modeName = gizmoMode == GizmoMode::Select      ? "select"
                               : gizmoMode == GizmoMode::Translate ? "move"
                               : gizmoMode == GizmoMode::Rotate    ? "rotate"
                                                                   : "scale";
        ui.setText("gizmo-mode", std::string("gizmo: ") + modeName + " " +
                                     (gizmoSpace == GizmoSpace::World ? "world" : "local"));
    };
    const auto setGizmoMode = [&](const GizmoMode mode) {
        gizmoMode = mode;
        refreshGizmoState();
    };
    const auto setGizmoSpace = [&](const GizmoSpace space) {
        gizmoSpace = space;
        ui.setText("gizmo-space", space == GizmoSpace::World ? "World" : "Local");
        refreshGizmoState();
    };
    setGizmoMode(GizmoMode::Translate);
    setGizmoSpace(GizmoSpace::World);
    const auto refreshMultiState = [&]() {
        ui.setText("multi-select", multiSelectEnabled ? "Multi: on" : "Multi: off");
    };
    refreshMultiState();
    if (!ui.onClick("multi-select", [&]() {
            multiSelectEnabled = !multiSelectEnabled;
            refreshMultiState();
            ui.setText("status",
                       multiSelectEnabled ? "multi-select enabled" : "multi-select disabled");
        })) {
        std::fprintf(stderr, "editor multi-select handler failed\n");
    }
    auto refreshStats = [&]() {
        hbn::World& world = activeWorld();
        const std::size_t transforms = world.registry().view<const hbn::LocalTransform>().size();
        const std::size_t scripts = world.registry().view<const hbn::Script>().size();
        const std::size_t entities = world.registry().view<const hbn::PersistentId>().size();
        const std::size_t pieScriptCount = pieScripts ? pieScripts->activeCount() : 0;
        char buffer[256]{};
        std::snprintf(
            buffer, sizeof(buffer),
            "entities=%zu transforms=%zu scripts=%zu objects=%zu pieScripts=%zu opaque=%llu",
            entities, transforms, scripts, scene.objects.size(), pieScriptCount,
            static_cast<unsigned long long>(device.lastFrameStats().opaqueInstances));
        ui.setText("stats", buffer);
    };
    auto refreshPanels = [&]() {
        const hbn::PersistentId selected = hierarchy.selected();
        ui.setText("inspector-title", entityName(activeWorld(), selected));
        char selectionBuffer[64]{};
        std::snprintf(selectionBuffer, sizeof(selectionBuffer), "%zu selected",
                      hierarchy.selection().size());
        ui.setText("selection-count", selectionBuffer);
        char idBuffer[64]{};
        std::snprintf(idBuffer, sizeof(idBuffer), "id=%llu",
                      static_cast<unsigned long long>(selected.value));
        ui.setText("inspector-id", idBuffer);
        hbn::editor::EditorTransform transform;
        const bool hasTransform = inspector.read(selected, transform);
        ui.setValue("position-x", hasTransform ? formatFloat(transform.position.x) : "");
        ui.setValue("position-y", hasTransform ? formatFloat(transform.position.y) : "");
        ui.setValue("position-z", hasTransform ? formatFloat(transform.position.z) : "");
        const hbn::Vec3 rotation =
            hasTransform ? hbn::editor::quaternionToEulerDegrees(transform.rotation) : hbn::Vec3{};
        ui.setValue("rotation-x", hasTransform ? formatFloat(rotation.x) : "");
        ui.setValue("rotation-y", hasTransform ? formatFloat(rotation.y) : "");
        ui.setValue("rotation-z", hasTransform ? formatFloat(rotation.z) : "");
        ui.setValue("scale-x", hasTransform ? formatFloat(transform.scale.x) : "");
        ui.setValue("scale-y", hasTransform ? formatFloat(transform.scale.y) : "");
        ui.setValue("scale-z", hasTransform ? formatFloat(transform.scale.z) : "");
        hbn::editor::EditorMetadata metadata;
        const bool hasMetadata = inspector.readMetadata(selected, metadata);
        ui.setValue("entity-name", hasMetadata ? metadata.name : "");
        ui.setValue("entity-layer", hasMetadata ? std::to_string(metadata.layer) : "0");
        ui.setValue("entity-disabled", hasMetadata ? (metadata.disabled ? "1" : "0") : "0");
        hbn::editor::EditorScriptSettings script;
        const bool hasScript = inspector.readScript(selected, script);
        ui.setValue("script-class", hasScript && script.present ? script.className : "");
        ui.setValue("script-enabled",
                    hasScript && script.present ? (script.enabled ? "1" : "0") : "1");
        std::vector<hbn::ScriptProperty> scriptProperties;
        (void)inspector.readScriptProperties(selected, scriptProperties);
        for (std::size_t index = 0; index < scriptProperties.size(); ++index) {
            ui.setValue("script-prop-" + std::to_string(index),
                        scriptPropertyValueText(scriptProperties[index]));
        }
        hbn::editor::EditorMeshRendererSettings renderer;
        const bool hasRenderer = inspector.readMeshRenderer(selected, renderer);
        ui.setValue("mesh-guid", hasRenderer && renderer.present ? renderer.mesh.toHex() : "");
        ui.setValue("mesh-materials", assetGuidListText(renderer.materials));
        ui.setValue("mesh-submesh-materials", integerListText(renderer.submeshMaterials));
        ui.setValue("mesh-cast-shadows",
                    hasRenderer && renderer.present ? (renderer.castShadows ? "1" : "0") : "1");
        ui.setValue("mesh-receive-shadows",
                    hasRenderer && renderer.present ? (renderer.receiveShadows ? "1" : "0") : "1");
        ui.setValue("mesh-sorting-layer",
                    hasRenderer ? std::to_string(renderer.sortingLayer) : "0");
        ui.setValue("mesh-sorting-order",
                    hasRenderer ? std::to_string(renderer.sortingOrder) : "0");
        ui.setValue("mesh-light-layer",
                    hasRenderer ? std::to_string(renderer.lightLayerMask) : "65535");
        hbn::editor::EditorSpriteRendererSettings spriteSettings;
        const bool hasSprite = inspector.readSpriteRenderer(selected, spriteSettings);
        ui.setValue("sprite-guid",
                    hasSprite && spriteSettings.present ? spriteSettings.sprite.toHex() : "");
        ui.setValue("sprite-color-r", formatFloat(spriteSettings.color.x));
        ui.setValue("sprite-color-g", formatFloat(spriteSettings.color.y));
        ui.setValue("sprite-color-b", formatFloat(spriteSettings.color.z));
        ui.setValue("sprite-color-a", formatFloat(spriteSettings.color.w));
        ui.setValue("sprite-flip-x", spriteSettings.flipX ? "1" : "0");
        ui.setValue("sprite-flip-y", spriteSettings.flipY ? "1" : "0");
        ui.setValue("sprite-alpha-clip", spriteSettings.alphaClip ? "1" : "0");
        ui.setValue("sprite-alpha-cutoff", formatFloat(spriteSettings.alphaCutoff));
        ui.setValue("sprite-sorting-layer", std::to_string(spriteSettings.sortingLayer));
        ui.setValue("sprite-sorting-order", std::to_string(spriteSettings.sortingOrder));
        ui.setValue("sprite-renderer-priority", std::to_string(spriteSettings.rendererPriority));
        ui.setValue("sprite-light-layer", std::to_string(spriteSettings.lightLayerMask));
        ui.setValue("sprite-cast-shadows", spriteSettings.castShadows ? "1" : "0");
        ui.setValue("sprite-receive-shadows", spriteSettings.receiveShadows ? "1" : "0");
        ui.setValue("sprite-size-x", formatFloat(spriteSettings.size.x));
        ui.setValue("sprite-size-y", formatFloat(spriteSettings.size.y));
        ui.setValue("sprite-draw-mode", spriteDrawModeName(spriteSettings.drawMode));
        ui.setValue("sprite-tile-mode", spriteTileModeName(spriteSettings.tileMode));
        ui.setValue("sprite-sort-point", spriteSortPointName(spriteSettings.sortPoint));
        ui.setValue("sprite-mask-interaction",
                    spriteMaskInteractionName(spriteSettings.maskInteraction));
        hbn::editor::EditorSpriteMaskSettings spriteMaskSettings;
        const bool hasSpriteMask = inspector.readSpriteMask(selected, spriteMaskSettings);
        ui.setValue("sprite-mask-guid", hasSpriteMask && spriteMaskSettings.present
                                            ? spriteMaskSettings.sprite.toHex()
                                            : "");
        ui.setValue("sprite-mask-cutoff", formatFloat(spriteMaskSettings.alphaCutoff));
        ui.setValue("sprite-mask-front", std::to_string(spriteMaskSettings.frontRange));
        ui.setValue("sprite-mask-back", std::to_string(spriteMaskSettings.backRange));
        ui.setValue("sprite-mask-enabled", spriteMaskSettings.enabled ? "1" : "0");
        hbn::editor::EditorPlanarLightSettings planarLight;
        const bool hasPlanarLight = inspector.readPlanarLight(selected, planarLight);
        ui.setValue("planar-present", hasPlanarLight && planarLight.present ? "1" : "0");
        ui.setValue("planar-shape", std::to_string(static_cast<int>(planarLight.shape)));
        ui.setValue("planar-color-r", formatFloat(planarLight.color.x));
        ui.setValue("planar-color-g", formatFloat(planarLight.color.y));
        ui.setValue("planar-color-b", formatFloat(planarLight.color.z));
        ui.setValue("planar-color-a", formatFloat(planarLight.color.w));
        ui.setValue("planar-intensity", formatFloat(planarLight.intensity));
        ui.setValue("planar-falloff-intensity", formatFloat(planarLight.falloffIntensity));
        ui.setValue("planar-falloff-distance", formatFloat(planarLight.falloffDistance));
        ui.setValue("planar-inner-radius", formatFloat(planarLight.pointInnerRadius));
        ui.setValue("planar-outer-radius", formatFloat(planarLight.pointOuterRadius));
        ui.setValue("planar-inner-angle", formatFloat(planarLight.pointInnerAngle));
        ui.setValue("planar-outer-angle", formatFloat(planarLight.pointOuterAngle));
        ui.setValue("planar-shape-path", formatCollider2DPoints(planarLight.shapePath));
        ui.setValue("planar-cookie",
                    hasPlanarLight && planarLight.present ? planarLight.cookie.toHex() : "");
        ui.setValue("planar-blend-style", std::to_string(planarLight.blendStyle));
        ui.setValue("planar-light-order", std::to_string(planarLight.lightOrder));
        ui.setValue("planar-overlap",
                    std::to_string(static_cast<int>(planarLight.overlapOperation)));
        ui.setValue("planar-normal-map", planarLight.useNormalMap ? "1" : "0");
        ui.setValue("planar-normal-distance", formatFloat(planarLight.normalMapDistance));
        ui.setValue("planar-shadows", planarLight.shadowsEnabled ? "1" : "0");
        ui.setValue("planar-shadow-intensity", formatFloat(planarLight.shadowIntensity));
        ui.setValue("planar-shadow-softness", formatFloat(planarLight.shadowSoftness));
        ui.setValue("planar-shadow-softness-falloff",
                    formatFloat(planarLight.shadowSoftnessFalloff));
        ui.setValue("planar-volume", planarLight.volumetricEnabled ? "1" : "0");
        ui.setValue("planar-volume-intensity", formatFloat(planarLight.volumeIntensity));
        ui.setValue("planar-volume-shadows", planarLight.volumetricShadows ? "1" : "0");
        ui.setValue("planar-shadow-volume-intensity",
                    formatFloat(planarLight.shadowVolumeIntensity));
        ui.setValue("planar-target-layers", integerListText(planarLight.targetSortingLayers));
        ui.setValue("planar-light-layer", std::to_string(planarLight.lightLayerMask));
        ui.setValue("planar-enabled", planarLight.enabled ? "1" : "0");
        hbn::editor::EditorPlanarShadowCasterSettings planarCaster;
        const bool hasPlanarCaster = inspector.readPlanarShadowCaster(selected, planarCaster);
        ui.setValue("planar-caster-present", hasPlanarCaster && planarCaster.present ? "1" : "0");
        ui.setValue("planar-caster-sprite",
                    hasPlanarCaster && planarCaster.present ? planarCaster.sprite.toHex() : "");
        ui.setValue("planar-caster-path", formatCollider2DPoints(planarCaster.shapePath));
        ui.setValue("planar-caster-cutoff", formatFloat(planarCaster.alphaCutoff));
        ui.setValue("planar-caster-casts", planarCaster.castsShadows ? "1" : "0");
        ui.setValue("planar-caster-self", planarCaster.selfShadows ? "1" : "0");
        ui.setValue("planar-caster-target-layers",
                    integerListText(planarCaster.targetSortingLayers));
        ui.setValue("planar-caster-light-layer", std::to_string(planarCaster.lightLayerMask));
        ui.setValue("planar-caster-enabled", planarCaster.enabled ? "1" : "0");
        hbn::editor::EditorPlanarStylesSettings planarStyles;
        const bool hasPlanarStyles = inspector.readPlanarStyles(selected, planarStyles);
        ui.setValue("planar-styles-present", hasPlanarStyles && planarStyles.present ? "1" : "0");
        for (int index = 0; index < static_cast<int>(hbn::kMaxPlanarLightStyles); ++index) {
            const auto& style = planarStyles.styles[static_cast<std::size_t>(index)];
            const std::string prefix = "planar-style-" + std::to_string(index);
            ui.setValue(prefix + "-enabled", style.enabled ? "1" : "0");
            ui.setValue(prefix + "-blend", std::to_string(static_cast<int>(style.blendMode)));
            ui.setValue(prefix + "-mask", std::to_string(static_cast<int>(style.maskChannel)));
        }
        hbn::editor::EditorCameraSettings cameraSettings;
        const bool hasCamera = inspector.readCamera(selected, cameraSettings);
        ui.setValue("camera-present", hasCamera && cameraSettings.present ? "1" : "0");
        ui.setValue("camera-projection",
                    hasCamera && cameraSettings.projection == hbn::CameraProjection::Orthographic
                        ? "1"
                        : "0");
        ui.setValue("camera-yfov", formatFloat(cameraSettings.yfovDegrees));
        ui.setValue("camera-near", formatFloat(cameraSettings.nearClip));
        ui.setValue("camera-far", formatFloat(cameraSettings.farClip));
        ui.setValue("camera-xmag", formatFloat(cameraSettings.xmag));
        ui.setValue("camera-ymag", formatFloat(cameraSettings.ymag));
        ui.setValue("camera-priority", std::to_string(cameraSettings.priority));
        ui.setValue("camera-culling-mask", std::to_string(cameraSettings.cullingMask));
        ui.setValue("camera-clear-r", formatFloat(cameraSettings.clearColor.x));
        ui.setValue("camera-clear-g", formatFloat(cameraSettings.clearColor.y));
        ui.setValue("camera-clear-b", formatFloat(cameraSettings.clearColor.z));
        ui.setValue("camera-clear-a", formatFloat(cameraSettings.clearColor.w));
        hbn::editor::EditorLightSettings lightSettings;
        const bool hasLight = inspector.readLight(selected, lightSettings);
        ui.setValue("light-present", hasLight && lightSettings.present ? "1" : "0");
        ui.setValue("light-type", std::to_string(static_cast<int>(lightSettings.type)));
        ui.setValue("light-color-r", formatFloat(lightSettings.color.x));
        ui.setValue("light-color-g", formatFloat(lightSettings.color.y));
        ui.setValue("light-color-b", formatFloat(lightSettings.color.z));
        ui.setValue("light-intensity", formatFloat(lightSettings.intensity));
        ui.setValue("light-range", formatFloat(lightSettings.range));
        ui.setValue("light-inner-cone", formatFloat(lightSettings.innerConeDegrees));
        ui.setValue("light-outer-cone", formatFloat(lightSettings.outerConeDegrees));
        ui.setValue("light-cast-shadows", hasLight && lightSettings.present
                                              ? (lightSettings.castShadows ? "1" : "0")
                                              : "0");
        ui.setValue("light-layer-mask",
                    hasLight ? std::to_string(lightSettings.lightLayerMask) : "65535");
        hbn::editor::EditorAudioSourceSettings audioSettings;
        const bool hasAudio = inspector.readAudioSource(selected, audioSettings);
        ui.setValue("audio-present", hasAudio && audioSettings.present ? "1" : "0");
        ui.setValue("audio-clip",
                    hasAudio && audioSettings.present ? audioSettings.clip.toHex() : "");
        ui.setValue("audio-bus", std::to_string(static_cast<int>(audioSettings.bus)));
        ui.setValue("audio-priority", std::to_string(audioSettings.priority));
        ui.setValue("audio-volume", formatFloat(audioSettings.volume));
        ui.setValue("audio-pitch", formatFloat(audioSettings.pitch));
        ui.setValue("audio-loop",
                    hasAudio && audioSettings.present ? (audioSettings.loop ? "1" : "0") : "0");
        ui.setValue("audio-play-on-awake", hasAudio && audioSettings.present
                                               ? (audioSettings.playOnAwake ? "1" : "0")
                                               : "1");
        ui.setValue("audio-spatial",
                    hasAudio && audioSettings.present ? (audioSettings.spatial ? "1" : "0") : "1");
        ui.setValue("audio-min-distance", formatFloat(audioSettings.minDistance));
        ui.setValue("audio-max-distance", formatFloat(audioSettings.maxDistance));
        ui.setValue("audio-rolloff", std::to_string(static_cast<int>(audioSettings.rolloff)));
        hbn::editor::EditorVideoPlayerSettings videoSettings;
        const bool hasVideo = inspector.readVideoPlayer(selected, videoSettings);
        ui.setValue("video-present", hasVideo && videoSettings.present ? "1" : "0");
        ui.setValue("video-clip",
                    hasVideo && videoSettings.present ? videoSettings.clip.toHex() : "");
        ui.setValue("video-asset-path", videoSettings.assetPath);
        ui.setValue("video-subtitle-path", videoSettings.subtitlePath);
        ui.setValue("video-awake", hasVideo && videoSettings.present
                                       ? (videoSettings.playOnAwake ? "1" : "0")
                                       : "1");
        ui.setValue("video-paused",
                    hasVideo && videoSettings.present ? (videoSettings.paused ? "1" : "0") : "0");
        ui.setValue("video-loop",
                    hasVideo && videoSettings.present ? (videoSettings.loop ? "1" : "0") : "0");
        ui.setValue("video-muted",
                    hasVideo && videoSettings.present ? (videoSettings.muted ? "1" : "0") : "0");
        ui.setValue("video-mute-embedded", hasVideo && videoSettings.present
                                               ? (videoSettings.muteEmbeddedAudio ? "1" : "0")
                                               : "0");
        ui.setValue("video-subtitles", hasVideo && videoSettings.present
                                           ? (videoSettings.subtitlesEnabled ? "1" : "0")
                                           : "1");
        ui.setValue("video-volume", formatFloat(videoSettings.volume));
        ui.setValue("video-speed", formatFloat(videoSettings.playbackSpeed));
        ui.setValue("video-render-mode",
                    std::to_string(static_cast<int>(videoSettings.renderMode)));
        ui.setValue("video-aspect-mode",
                    std::to_string(static_cast<int>(videoSettings.aspectMode)));
        ui.setValue("video-surface-x", formatFloat(videoSettings.surfaceSize.x));
        ui.setValue("video-surface-y", formatFloat(videoSettings.surfaceSize.y));
        ui.setValue("video-double-sided", hasVideo && videoSettings.present
                                              ? (videoSettings.doubleSided ? "1" : "0")
                                              : "0");
        ui.setValue("video-post-process", hasVideo && videoSettings.present
                                              ? (videoSettings.receiveScenePostProcess ? "1" : "0")
                                              : "1");
        ui.setValue("video-sort-layer", std::to_string(videoSettings.sortingLayer));
        ui.setValue("video-sort-order", std::to_string(videoSettings.sortingOrder));
        ui.setValue("video-render-priority", std::to_string(videoSettings.rendererPriority));
        hbn::editor::EditorDecalSettings decalSettings;
        const bool hasDecal = inspector.readDecal(selected, decalSettings);
        ui.setValue("decal-present", hasDecal && decalSettings.present ? "1" : "0");
        ui.setValue("decal-enabled",
                    hasDecal && decalSettings.present ? (decalSettings.enabled ? "1" : "0") : "1");
        ui.setValue("decal-layer-mask", std::to_string(decalSettings.layerMask));
        ui.setValue("decal-channel-mask", std::to_string(decalSettings.channelMask));
        ui.setValue("decal-albedo",
                    hasDecal && decalSettings.present ? decalSettings.albedo.toHex() : "");
        ui.setValue("decal-position-x", formatFloat(decalSettings.position.x));
        ui.setValue("decal-position-y", formatFloat(decalSettings.position.y));
        ui.setValue("decal-position-z", formatFloat(decalSettings.position.z));
        ui.setValue("decal-rotation-x", formatFloat(decalSettings.rotation.x));
        ui.setValue("decal-rotation-y", formatFloat(decalSettings.rotation.y));
        ui.setValue("decal-rotation-z", formatFloat(decalSettings.rotation.z));
        ui.setValue("decal-size-x", formatFloat(decalSettings.size.x));
        ui.setValue("decal-size-y", formatFloat(decalSettings.size.y));
        ui.setValue("decal-size-z", formatFloat(decalSettings.size.z));
        ui.setValue("decal-color-r", formatFloat(decalSettings.baseColor.x));
        ui.setValue("decal-color-g", formatFloat(decalSettings.baseColor.y));
        ui.setValue("decal-color-b", formatFloat(decalSettings.baseColor.z));
        ui.setValue("decal-color-a", formatFloat(decalSettings.baseColor.w));
        ui.setValue("decal-opacity", formatFloat(decalSettings.opacity));
        hbn::editor::EditorReflectionProbeSettings probeSettings;
        const bool hasProbe = inspector.readReflectionProbe(selected, probeSettings);
        ui.setValue("probe-present", hasProbe && probeSettings.present ? "1" : "0");
        ui.setValue("probe-enabled",
                    hasProbe && probeSettings.present ? (probeSettings.enabled ? "1" : "0") : "1");
        ui.setValue("probe-image",
                    hasProbe && probeSettings.present ? probeSettings.image.toHex() : "");
        ui.setValue("probe-position-x", formatFloat(probeSettings.position.x));
        ui.setValue("probe-position-y", formatFloat(probeSettings.position.y));
        ui.setValue("probe-position-z", formatFloat(probeSettings.position.z));
        ui.setValue("probe-rotation-x", formatFloat(probeSettings.rotation.x));
        ui.setValue("probe-rotation-y", formatFloat(probeSettings.rotation.y));
        ui.setValue("probe-rotation-z", formatFloat(probeSettings.rotation.z));
        ui.setValue("probe-extents-x", formatFloat(probeSettings.boxExtents.x));
        ui.setValue("probe-extents-y", formatFloat(probeSettings.boxExtents.y));
        ui.setValue("probe-extents-z", formatFloat(probeSettings.boxExtents.z));
        ui.setValue("probe-blend", formatFloat(probeSettings.blendDistance));
        ui.setValue("probe-intensity", formatFloat(probeSettings.intensity));
        hbn::editor::EditorLocalFogSettings fogSettings;
        const bool hasFog = inspector.readLocalFog(selected, fogSettings);
        ui.setValue("fog-present", hasFog && fogSettings.present ? "1" : "0");
        ui.setValue("fog-enabled",
                    hasFog && fogSettings.present ? (fogSettings.enabled ? "1" : "0") : "1");
        ui.setValue("fog-shape", std::to_string(static_cast<int>(fogSettings.shape)));
        ui.setValue("fog-falloff", std::to_string(static_cast<int>(fogSettings.falloff)));
        ui.setValue("fog-center-x", formatFloat(fogSettings.center.x));
        ui.setValue("fog-center-y", formatFloat(fogSettings.center.y));
        ui.setValue("fog-center-z", formatFloat(fogSettings.center.z));
        ui.setValue("fog-rotation-x", formatFloat(fogSettings.rotation.x));
        ui.setValue("fog-rotation-y", formatFloat(fogSettings.rotation.y));
        ui.setValue("fog-rotation-z", formatFloat(fogSettings.rotation.z));
        ui.setValue("fog-size-x", formatFloat(fogSettings.size.x));
        ui.setValue("fog-size-y", formatFloat(fogSettings.size.y));
        ui.setValue("fog-size-z", formatFloat(fogSettings.size.z));
        ui.setValue("fog-albedo-r", formatFloat(fogSettings.albedo.x));
        ui.setValue("fog-albedo-g", formatFloat(fogSettings.albedo.y));
        ui.setValue("fog-albedo-b", formatFloat(fogSettings.albedo.z));
        ui.setValue("fog-mean-free-path", formatFloat(fogSettings.meanFreePath));
        ui.setValue("fog-anisotropy", formatFloat(fogSettings.anisotropy));
        ui.setValue("fog-fade-start", formatFloat(fogSettings.distanceFadeStart));
        ui.setValue("fog-fade-end", formatFloat(fogSettings.distanceFadeEnd));
        ui.setValue("fog-mask", hasFog && fogSettings.present ? fogSettings.mask.toHex() : "");
        ui.setValue("fog-mask-intensity", formatFloat(fogSettings.maskIntensity));
        hbn::editor::EditorRigidBodySettings bodySettings;
        const bool hasBody = inspector.readRigidBody(selected, bodySettings);
        ui.setValue("rb-present", hasBody && bodySettings.present ? "1" : "0");
        ui.setValue("rb-motion-type", std::to_string(static_cast<int>(bodySettings.motionType)));
        ui.setValue("rb-interpolation",
                    std::to_string(static_cast<int>(bodySettings.interpolation)));
        ui.setValue("rb-mass", formatFloat(bodySettings.mass));
        ui.setValue("rb-drag", formatFloat(bodySettings.drag));
        ui.setValue("rb-angular-drag", formatFloat(bodySettings.angularDrag));
        ui.setValue("rb-gravity",
                    hasBody && bodySettings.present ? (bodySettings.useGravity ? "1" : "0") : "1");
        ui.setValue("rb-constraints", std::to_string(bodySettings.constraints));
        hbn::editor::EditorColliderSettings colliderSettings;
        const bool hasCollider = inspector.readCollider(selected, colliderSettings);
        ui.setValue("collider-present", hasCollider && colliderSettings.present ? "1" : "0");
        ui.setValue("collider-shape", std::to_string(static_cast<int>(colliderSettings.shape)));
        ui.setValue("collider-trigger", hasCollider && colliderSettings.present
                                            ? (colliderSettings.trigger ? "1" : "0")
                                            : "0");
        ui.setValue("collider-double-sided", hasCollider && colliderSettings.present
                                                 ? (colliderSettings.doubleSided ? "1" : "0")
                                                 : "0");
        ui.setValue("collider-size-x", formatFloat(colliderSettings.size.x));
        ui.setValue("collider-size-y", formatFloat(colliderSettings.size.y));
        ui.setValue("collider-size-z", formatFloat(colliderSettings.size.z));
        ui.setValue("collider-center-x", formatFloat(colliderSettings.center.x));
        ui.setValue("collider-center-y", formatFloat(colliderSettings.center.y));
        ui.setValue("collider-center-z", formatFloat(colliderSettings.center.z));
        ui.setValue("collider-friction", formatFloat(colliderSettings.friction));
        ui.setValue("collider-restitution", formatFloat(colliderSettings.restitution));
        ui.setValue("collider-layer", std::to_string(colliderSettings.layer));
        ui.setValue("collider-mask", std::to_string(colliderSettings.mask));
        hbn::editor::EditorCompoundColliderSettings compoundSettings;
        const bool hasCompound = inspector.readCompoundCollider(selected, compoundSettings);
        ui.setValue("compound-present", hasCompound && compoundSettings.present ? "1" : "0");
        ui.setValue("compound-trigger", hasCompound && compoundSettings.present
                                            ? (compoundSettings.trigger ? "1" : "0")
                                            : "0");
        ui.setValue("compound-friction", formatFloat(compoundSettings.friction));
        ui.setValue("compound-restitution", formatFloat(compoundSettings.restitution));
        ui.setValue("compound-layer", std::to_string(compoundSettings.layer));
        ui.setValue("compound-mask", std::to_string(compoundSettings.mask));
        ui.setValue("compound-parts", formatCompoundParts(compoundSettings.parts));
        hbn::editor::EditorCharacterControllerSettings characterSettings;
        const bool hasCharacter = inspector.readCharacterController(selected, characterSettings);
        ui.setValue("character-present", hasCharacter && characterSettings.present ? "1" : "0");
        ui.setValue("character-gravity", hasCharacter && characterSettings.present
                                             ? (characterSettings.useGravity ? "1" : "0")
                                             : "1");
        ui.setValue("character-mask", std::to_string(characterSettings.mask));
        ui.setValue("character-radius", formatFloat(characterSettings.radius));
        ui.setValue("character-height", formatFloat(characterSettings.height));
        ui.setValue("character-mass", formatFloat(characterSettings.mass));
        ui.setValue("character-max-strength", formatFloat(characterSettings.maxStrength));
        ui.setValue("character-max-slope", formatFloat(characterSettings.maxSlopeAngle));
        const entt::entity selectedEntity = editorWorld.lookup(selected);
        const auto* navAgent = selectedEntity != entt::null
                                   ? editorWorld.registry().try_get<hbn::NavAgent>(selectedEntity)
                                   : nullptr;
        ui.setValue("navagent-present", navAgent != nullptr ? "1" : "0");
        ui.setValue("navagent-type",
                    std::to_string(navAgent != nullptr ? navAgent->agentType : 0U));
        ui.setValue("navagent-radius", formatFloat(navAgent != nullptr ? navAgent->radius : 0.4F));
        ui.setValue("navagent-height", formatFloat(navAgent != nullptr ? navAgent->height : 1.8F));
        ui.setValue("navagent-speed", formatFloat(navAgent != nullptr ? navAgent->speed : 3.5F));
        ui.setValue("navagent-stopping",
                    formatFloat(navAgent != nullptr ? navAgent->stoppingDistance : 0.5F));
        ui.setValue("navagent-avoidance",
                    std::to_string(navAgent != nullptr
                                       ? static_cast<int>(navAgent->avoidance)
                                       : static_cast<int>(hbn::NavAgentAvoidance::Steering)));
        ui.setValue("navagent-area-mask",
                    std::to_string(navAgent != nullptr ? navAgent->areaMask : 0xffffffffU));
        ui.setValue("navagent-enabled", navAgent != nullptr && navAgent->enabled ? "1" : "0");
        const auto* navVolume =
            selectedEntity != entt::null
                ? editorWorld.registry().try_get<hbn::NavMeshVolume>(selectedEntity)
                : nullptr;
        ui.setValue("navvolume-present", navVolume != nullptr ? "1" : "0");
        ui.setValue("navvolume-center-x",
                    formatFloat(navVolume != nullptr ? navVolume->center.x : 0.0F));
        ui.setValue("navvolume-center-y",
                    formatFloat(navVolume != nullptr ? navVolume->center.y : 0.0F));
        ui.setValue("navvolume-center-z",
                    formatFloat(navVolume != nullptr ? navVolume->center.z : 0.0F));
        ui.setValue("navvolume-extent-x",
                    formatFloat(navVolume != nullptr ? navVolume->extents.x : 8.0F));
        ui.setValue("navvolume-extent-y",
                    formatFloat(navVolume != nullptr ? navVolume->extents.y : 4.0F));
        ui.setValue("navvolume-extent-z",
                    formatFloat(navVolume != nullptr ? navVolume->extents.z : 8.0F));
        ui.setValue("navvolume-area", std::to_string(navVolume != nullptr ? navVolume->area : 0));
        ui.setValue("navvolume-source",
                    std::to_string(navVolume != nullptr
                                       ? static_cast<int>(navVolume->source)
                                       : static_cast<int>(hbn::NavMeshVolumeSource::Both)));
        ui.setValue("navvolume-enabled", navVolume != nullptr && navVolume->enabled ? "1" : "0");
        const auto* behaviorTree =
            selectedEntity != entt::null
                ? editorWorld.registry().try_get<hbn::BehaviorTreeAgent>(selectedEntity)
                : nullptr;
        ui.setValue("bt-present", behaviorTree != nullptr ? "1" : "0");
        ui.setValue("bt-tick",
                    formatFloat(behaviorTree != nullptr ? behaviorTree->tickInterval : 0.1F));
        ui.setValue("bt-enabled", behaviorTree != nullptr && behaviorTree->enabled ? "1" : "0");
        ui.setValue("bt-asset",
                    behaviorTree != nullptr ? behaviorTree->asset.toHex() : std::string());
        ui.setValue("bt-board", behaviorTree != nullptr ? formatBlackboard(behaviorTree->blackboard)
                                                        : std::string());
#if defined(HBN_EDITOR_HAS_AI)
        if (editorBtLoaded.valid() &&
            (selectedEntity == entt::null ||
             editorBtLoaded != editorWorld.persistentId(selectedEntity))) {
            editorBtNodes.clear();
            editorBtStatus = "BT: load tree to inspect nodes";
            editorBtLoaded = hbn::PersistentId::invalid();
        }
        ui.setValue("bt-debug", editorBtStatus);
#endif
        hbn::editor::EditorJointSettings jointSettings;
        const bool hasJoint = inspector.readJoint(selected, jointSettings);
        ui.setValue("joint-present", hasJoint && jointSettings.present ? "1" : "0");
        ui.setValue("joint-connected", std::to_string(jointSettings.connected));
        ui.setValue("joint-kind", std::to_string(static_cast<int>(jointSettings.kind)));
        ui.setValue("joint-anchor-a-x", formatFloat(jointSettings.anchorA.x));
        ui.setValue("joint-anchor-a-y", formatFloat(jointSettings.anchorA.y));
        ui.setValue("joint-anchor-a-z", formatFloat(jointSettings.anchorA.z));
        ui.setValue("joint-anchor-b-x", formatFloat(jointSettings.anchorB.x));
        ui.setValue("joint-anchor-b-y", formatFloat(jointSettings.anchorB.y));
        ui.setValue("joint-anchor-b-z", formatFloat(jointSettings.anchorB.z));
        ui.setValue("joint-axis-x", formatFloat(jointSettings.axis.x));
        ui.setValue("joint-axis-y", formatFloat(jointSettings.axis.y));
        ui.setValue("joint-axis-z", formatFloat(jointSettings.axis.z));
        ui.setValue("joint-min-distance", formatFloat(jointSettings.minDistance));
        ui.setValue("joint-max-distance", formatFloat(jointSettings.maxDistance));
        ui.setValue("joint-min-angle", formatFloat(jointSettings.minAngle));
        ui.setValue("joint-max-angle", formatFloat(jointSettings.maxAngle));
        hbn::editor::EditorRigidBody2DSettings body2DSettings;
        const bool hasBody2D = inspector.readRigidBody2D(selected, body2DSettings);
        ui.setValue("rb2-present", hasBody2D && body2DSettings.present ? "1" : "0");
        ui.setValue("rb2-motion-type", std::to_string(static_cast<int>(body2DSettings.motionType)));
        ui.setValue("rb2-mass", formatFloat(body2DSettings.mass));
        ui.setValue("rb2-gravity", formatFloat(body2DSettings.gravityScale));
        ui.setValue("rb2-linear-drag", formatFloat(body2DSettings.linearDamping));
        ui.setValue("rb2-angular-drag", formatFloat(body2DSettings.angularDamping));
        ui.setValue("rb2-fixed-rotation", hasBody2D && body2DSettings.present
                                              ? (body2DSettings.fixedRotation ? "1" : "0")
                                              : "0");
        ui.setValue("rb2-continuous", hasBody2D && body2DSettings.present
                                          ? (body2DSettings.continuous ? "1" : "0")
                                          : "0");
        ui.setValue("rb2-enabled", hasBody2D && body2DSettings.present
                                       ? (body2DSettings.enabled ? "1" : "0")
                                       : "1");
        hbn::editor::EditorCollider2DSettings collider2DSettings;
        const bool hasCollider2D = inspector.readCollider2D(selected, collider2DSettings);
        ui.setValue("collider2-present", hasCollider2D && collider2DSettings.present ? "1" : "0");
        ui.setValue("collider2-shape", std::to_string(static_cast<int>(collider2DSettings.shape)));
        ui.setValue("collider2-size-x", formatFloat(collider2DSettings.size.x));
        ui.setValue("collider2-size-y", formatFloat(collider2DSettings.size.y));
        ui.setValue("collider2-radius", formatFloat(collider2DSettings.radius));
        ui.setValue("collider2-offset-x", formatFloat(collider2DSettings.offset.x));
        ui.setValue("collider2-offset-y", formatFloat(collider2DSettings.offset.y));
        ui.setValue("collider2-points", formatCollider2DPoints(collider2DSettings.points));
        ui.setValue("collider2-trigger", hasCollider2D && collider2DSettings.present
                                             ? (collider2DSettings.trigger ? "1" : "0")
                                             : "0");
        ui.setValue("collider2-one-way", hasCollider2D && collider2DSettings.present
                                             ? (collider2DSettings.oneWay ? "1" : "0")
                                             : "0");
        ui.setValue("collider2-enabled", hasCollider2D && collider2DSettings.present
                                             ? (collider2DSettings.enabled ? "1" : "0")
                                             : "1");
        ui.setValue("collider2-friction", formatFloat(collider2DSettings.friction));
        ui.setValue("collider2-restitution", formatFloat(collider2DSettings.restitution));
        ui.setValue("collider2-layer", std::to_string(collider2DSettings.layer));
        ui.setValue("collider2-mask", std::to_string(collider2DSettings.mask));
        hbn::editor::EditorJoint2DSettings joint2DSettings;
        const bool hasJoint2D = inspector.readJoint2D(selected, joint2DSettings);
        ui.setValue("joint2-present", hasJoint2D && joint2DSettings.present ? "1" : "0");
        ui.setValue("joint2-connected", std::to_string(joint2DSettings.connected));
        ui.setValue("joint2-kind", std::to_string(static_cast<int>(joint2DSettings.kind)));
        ui.setValue("joint2-anchor-a-x", formatFloat(joint2DSettings.anchorA.x));
        ui.setValue("joint2-anchor-a-y", formatFloat(joint2DSettings.anchorA.y));
        ui.setValue("joint2-anchor-b-x", formatFloat(joint2DSettings.anchorB.x));
        ui.setValue("joint2-anchor-b-y", formatFloat(joint2DSettings.anchorB.y));
        ui.setValue("joint2-axis-x", formatFloat(joint2DSettings.axis.x));
        ui.setValue("joint2-axis-y", formatFloat(joint2DSettings.axis.y));
        ui.setValue("joint2-length", formatFloat(joint2DSettings.length));
        ui.setValue("joint2-enable-limit", hasJoint2D && joint2DSettings.present
                                               ? (joint2DSettings.enableLimit ? "1" : "0")
                                               : "0");
        ui.setValue("joint2-min-limit", formatFloat(joint2DSettings.minLimit));
        ui.setValue("joint2-max-limit", formatFloat(joint2DSettings.maxLimit));
        ui.setValue("joint2-enable-motor", hasJoint2D && joint2DSettings.present
                                               ? (joint2DSettings.enableMotor ? "1" : "0")
                                               : "0");
        ui.setValue("joint2-motor-speed", formatFloat(joint2DSettings.motorSpeed));
        ui.setValue("joint2-max-motor-force", formatFloat(joint2DSettings.maxMotorForce));
        ui.setValue("joint2-frequency", formatFloat(joint2DSettings.frequency));
        ui.setValue("joint2-damping", formatFloat(joint2DSettings.damping));
        ui.setValue("joint2-collide-connected", hasJoint2D && joint2DSettings.present
                                                    ? (joint2DSettings.collideConnected ? "1" : "0")
                                                    : "0");
        ui.setValue("joint2-enabled", hasJoint2D && joint2DSettings.present
                                          ? (joint2DSettings.enabled ? "1" : "0")
                                          : "1");
        hbn::editor::EditorWheeledVehicle2DSettings vehicle2DSettings;
        const bool hasVehicle2D = inspector.readWheeledVehicle2D(selected, vehicle2DSettings);
        ui.setValue("vehicle2-present", hasVehicle2D && vehicle2DSettings.present ? "1" : "0");
        ui.setValue("vehicle2-motor-speed", formatFloat(vehicle2DSettings.motorSpeed));
        ui.setValue("vehicle2-enabled", hasVehicle2D && vehicle2DSettings.present
                                            ? (vehicle2DSettings.enabled ? "1" : "0")
                                            : "1");
        ui.setValue("vehicle2-wheels", formatVehicle2DWheels(vehicle2DSettings.wheels));
        hbn::editor::EditorWheeledVehicleSettings vehicleSettings;
        const bool hasVehicle = inspector.readWheeledVehicle(selected, vehicleSettings);
        ui.setValue("vehicle-present", hasVehicle && vehicleSettings.present ? "1" : "0");
        ui.setValue("vehicle-chassis", std::to_string(vehicleSettings.chassis));
        ui.setValue("vehicle-up-x", formatFloat(vehicleSettings.up.x));
        ui.setValue("vehicle-up-y", formatFloat(vehicleSettings.up.y));
        ui.setValue("vehicle-up-z", formatFloat(vehicleSettings.up.z));
        ui.setValue("vehicle-forward-x", formatFloat(vehicleSettings.forward.x));
        ui.setValue("vehicle-forward-y", formatFloat(vehicleSettings.forward.y));
        ui.setValue("vehicle-forward-z", formatFloat(vehicleSettings.forward.z));
        ui.setValue("vehicle-max-pitch", formatFloat(vehicleSettings.maxPitchRollAngle));
        ui.setValue("vehicle-max-torque", formatFloat(vehicleSettings.maxEngineTorque));
        ui.setValue("vehicle-engine-idle", formatFloat(vehicleSettings.engineIdleRPM));
        ui.setValue("vehicle-engine-max", formatFloat(vehicleSettings.engineMaxRPM));
        ui.setValue("vehicle-diff-split", formatFloat(vehicleSettings.differentialTorqueSplit));
        ui.setValue("vehicle-arb-stiffness", formatFloat(vehicleSettings.antiRollBarStiffness));
        ui.setValue("vehicle-torque-curve",
                    formatVehicleTorqueCurve(vehicleSettings.engineTorqueCurve));
        ui.setValue("vehicle-wheels", formatVehicleWheels(vehicleSettings.wheels));
        hbn::editor::EditorRagdollSettings ragdollSettings;
        const bool hasRagdoll = inspector.readRagdoll(selected, ragdollSettings);
        ui.setValue("ragdoll-present", hasRagdoll && ragdollSettings.present ? "1" : "0");
        ui.setValue("ragdoll-active",
                    hasRagdoll && ragdollSettings.present && ragdollSettings.active ? "1" : "0");
        ui.setValue("ragdoll-gravity",
                    hasRagdoll && ragdollSettings.present && ragdollSettings.useGravity ? "1"
                                                                                        : "0");
        ui.setValue("ragdoll-layer", std::to_string(ragdollSettings.layer));
        ui.setValue("ragdoll-mask", std::to_string(ragdollSettings.mask));
        ui.setValue("ragdoll-bones", formatRagdollBones(ragdollSettings.bones));
        hbn::editor::EditorAnimationSettings animationSettings;
        const bool hasAnimation = inspector.readAnimation(selected, animationSettings);
        ui.setValue("animation-present", hasAnimation && animationSettings.present ? "1" : "0");
        ui.setValue("animation-playing", hasAnimation && animationSettings.present
                                             ? (animationSettings.playing ? "1" : "0")
                                             : "1");
        ui.setValue("animation-root-motion", hasAnimation && animationSettings.present
                                                 ? (animationSettings.applyRootMotion ? "1" : "0")
                                                 : "0");
        ui.setText("animation-clip-count", "clips: " + std::to_string(animationSettings.clipCount));
        ui.setValue("animation-clip-index", std::to_string(animationSettings.clipIndex));
        ui.setValue("animation-speed", formatFloat(animationSettings.speed));
        ui.setValue("animation-time", formatFloat(animationSettings.time));
        ui.setValue("animation-fade-duration", formatFloat(animationSettings.fadeDuration));
        ui.setValue("animation-fade-mode",
                    std::to_string(static_cast<int>(animationSettings.fadeMode)));
        ui.setValue("animation-sequence-mode",
                    std::to_string(static_cast<int>(animationSettings.sequenceMode)));
        hbn::editor::EditorAnimationBlendTreeSettings blendTreeSettings;
        const bool hasBlendTree = inspector.readAnimationBlendTree(selected, blendTreeSettings);
        ui.setValue("blend-tree-present", hasBlendTree && blendTreeSettings.present ? "1" : "0");
        ui.setValue("blend-tree-enabled",
                    hasBlendTree && blendTreeSettings.present && blendTreeSettings.enabled ? "1"
                                                                                           : "0");
        ui.setValue("blend-tree-mode", std::to_string(static_cast<int>(blendTreeSettings.mode)));
        ui.setValue("blend-tree-param-x", formatFloat(blendTreeSettings.parameterX));
        ui.setValue("blend-tree-param-y", formatFloat(blendTreeSettings.parameterY));
        ui.setValue("blend-tree-sync",
                    hasBlendTree && blendTreeSettings.present && blendTreeSettings.synchronizePhase
                        ? "1"
                        : "0");
        ui.setValue("blend-tree-samples", formatBlendSamples(blendTreeSettings.samples));
        hbn::editor::EditorAnimationIKSettings ikSettings;
        (void)inspector.readAnimationIK(selected, ikSettings);
        ui.setValue("ik-rig-present", ikSettings.rigPresent ? "1" : "0");
        ui.setValue("ik-rig-bones", formatRigBones(ikSettings.rig.bones));
        ui.setValue("ik-foot-present", ikSettings.footPresent ? "1" : "0");
        ui.setValue("ik-foot-enabled", ikSettings.foot.enabled ? "1" : "0");
        ui.setValue("ik-foot-ground", ikSettings.foot.useGroundQuery ? "1" : "0");
        ui.setValue("ik-foot-left", formatIKTarget(ikSettings.foot.left));
        ui.setValue("ik-foot-right", formatIKTarget(ikSettings.foot.right));
        ui.setValue("ik-foot-mask", std::to_string(ikSettings.foot.groundLayerMask));
        ui.setValue("ik-foot-step", formatFloat(ikSettings.foot.maxStepHeight));
        ui.setValue("ik-foot-offset", formatFloat(ikSettings.foot.footOffset));
        ui.setValue("ik-foot-hip", formatFloat(ikSettings.foot.hipOffset));
        ui.setValue("ik-foot-weight", formatFloat(ikSettings.foot.weight));
        ui.setValue("ik-hand-present", ikSettings.handPresent ? "1" : "0");
        ui.setValue("ik-hand-enabled", ikSettings.hand.enabled ? "1" : "0");
        ui.setValue("ik-hand-left", formatIKTarget(ikSettings.hand.left));
        ui.setValue("ik-hand-right", formatIKTarget(ikSettings.hand.right));
        ui.setValue("ik-hand-weight", formatFloat(ikSettings.hand.weight));
        ui.setValue("ik-lookat-present", ikSettings.lookAtPresent ? "1" : "0");
        ui.setValue("ik-lookat-enabled", ikSettings.lookAt.enabled ? "1" : "0");
        ui.setValue("ik-lookat-target", formatIKTarget(ikSettings.lookAt.target));
        ui.setValue("ik-lookat-body", formatFloat(ikSettings.lookAt.bodyWeight));
        ui.setValue("ik-lookat-head", formatFloat(ikSettings.lookAt.headWeight));
        ui.setValue("ik-lookat-eyes", formatFloat(ikSettings.lookAt.eyesWeight));
        ui.setValue("ik-lookat-clamp", formatFloat(ikSettings.lookAt.clampWeight));
        ui.setValue("ik-lookat-yaw", formatFloat(ikSettings.lookAt.maxYawDegrees));
        ui.setValue("ik-lookat-pitch", formatFloat(ikSettings.lookAt.maxPitchDegrees));
        hbn::editor::EditorAnimationLODSettings lodSettings;
        const bool hasLOD = inspector.readAnimationLOD(selected, lodSettings);
        ui.setValue("lod-present", hasLOD && lodSettings.present ? "1" : "0");
        ui.setValue("lod-enabled",
                    hasLOD && lodSettings.present && lodSettings.lod.enabled ? "1" : "0");
        ui.setValue("lod-full", formatFloat(lodSettings.lod.fullRateDistance));
        ui.setValue("lod-half", formatFloat(lodSettings.lod.halfRateDistance));
        ui.setValue("lod-low", formatFloat(lodSettings.lod.lowRateDistance));
        ui.setValue("lod-cull", formatFloat(lodSettings.lod.cullDistance));
        ui.setValue("lod-stride", std::to_string(lodSettings.lod.maxUpdateStride));
        hbn::editor::EditorMorphSettings morphSettings;
        const bool hasMorph = inspector.readMorph(selected, morphSettings);
        ui.setValue("morph-present", hasMorph && morphSettings.present ? "1" : "0");
        ui.setValue("morph-weights", formatFloatList(morphSettings.weights));
        std::string targets = "targets: ";
        if (morphSettings.targetNames.empty()) {
            targets += "none";
        } else {
            for (std::size_t index = 0; index < morphSettings.targetNames.size(); ++index) {
                if (index != 0) {
                    targets += ", ";
                }
                targets += morphSettings.targetNames[index];
            }
        }
        ui.setText("morph-targets", targets);
        hbn::editor::EditorAudioListenerSettings listenerSettings;
        const bool hasListener = inspector.readAudioListener(selected, listenerSettings);
        ui.setValue("listener-present", hasListener && listenerSettings.present ? "1" : "0");
        ui.setValue("listener-enabled", hasListener && listenerSettings.present
                                            ? (listenerSettings.enabled ? "1" : "0")
                                            : "1");
        hbn::editor::EditorAudioReverbSettings reverbSettings;
        const bool hasReverb = inspector.readAudioReverb(selected, reverbSettings);
        ui.setValue("reverb-present", hasReverb && reverbSettings.present ? "1" : "0");
        ui.setValue("reverb-enabled", hasReverb && reverbSettings.present
                                          ? (reverbSettings.enabled ? "1" : "0")
                                          : "1");
        ui.setValue("reverb-preset", std::to_string(static_cast<int>(reverbSettings.preset)));
        ui.setValue("reverb-priority", std::to_string(reverbSettings.priority));
        ui.setValue("reverb-transition", formatFloat(reverbSettings.transitionSeconds));
        ui.setValue("reverb-extents-x", formatFloat(reverbSettings.halfExtents.x));
        ui.setValue("reverb-extents-y", formatFloat(reverbSettings.halfExtents.y));
        ui.setValue("reverb-extents-z", formatFloat(reverbSettings.halfExtents.z));
        hbn::editor::EditorVfxEmitterSettings vfxSettings;
        const bool hasVfx = inspector.readVfxEmitter(selected, vfxSettings);
        ui.setValue("vfx-present", hasVfx && vfxSettings.present ? "1" : "0");
        ui.setValue("vfx-name", hasVfx && vfxSettings.present ? vfxSettings.effectName : "");
        ui.setValue("vfx-asset", hasVfx && vfxSettings.present ? vfxSettings.assetPath : "");
        ui.setValue("vfx-emission-rate", formatFloat(vfxSettings.emissionRate));
        ui.setValue("vfx-lifetime", formatFloat(vfxSettings.lifetime));
        ui.setValue("vfx-start-speed", formatFloat(vfxSettings.startSpeed));
        ui.setValue("vfx-gravity-x", formatFloat(vfxSettings.gravity.x));
        ui.setValue("vfx-gravity-y", formatFloat(vfxSettings.gravity.y));
        ui.setValue("vfx-gravity-z", formatFloat(vfxSettings.gravity.z));
        ui.setValue("vfx-size", formatFloat(vfxSettings.size));
        ui.setValue("vfx-duration", formatFloat(vfxSettings.duration));
        ui.setValue("vfx-looping", vfxSettings.looping ? "1" : "0");
        ui.setValue("vfx-max-particles", std::to_string(vfxSettings.maxParticles));
        ui.setValue("vfx-seed", std::to_string(vfxSettings.seed));
        ui.setValue("vfx-color-r", formatFloat(vfxSettings.color.x));
        ui.setValue("vfx-color-g", formatFloat(vfxSettings.color.y));
        ui.setValue("vfx-color-b", formatFloat(vfxSettings.color.z));
        ui.setValue("vfx-color-a", formatFloat(vfxSettings.color.w));
        ui.setValue("vfx-color-start-r", formatFloat(vfxSettings.colorStart.x));
        ui.setValue("vfx-color-start-g", formatFloat(vfxSettings.colorStart.y));
        ui.setValue("vfx-color-start-b", formatFloat(vfxSettings.colorStart.z));
        ui.setValue("vfx-color-start-a", formatFloat(vfxSettings.colorStart.w));
        ui.setValue("vfx-color-end-r", formatFloat(vfxSettings.colorEnd.x));
        ui.setValue("vfx-color-end-g", formatFloat(vfxSettings.colorEnd.y));
        ui.setValue("vfx-color-end-b", formatFloat(vfxSettings.colorEnd.z));
        ui.setValue("vfx-color-end-a", formatFloat(vfxSettings.colorEnd.w));
        ui.setValue("vfx-size-start", formatFloat(vfxSettings.sizeStart));
        ui.setValue("vfx-size-end", formatFloat(vfxSettings.sizeEnd));
        ui.setValue("vfx-alpha-start", formatFloat(vfxSettings.alphaStart));
        ui.setValue("vfx-alpha-end", formatFloat(vfxSettings.alphaEnd));
        ui.setValue("vfx-emission-start", formatFloat(vfxSettings.emissionStart));
        ui.setValue("vfx-emission-end", formatFloat(vfxSettings.emissionEnd));
        ui.setValue("vfx-soft", vfxSettings.softParticles ? "1" : "0");
        ui.setValue("vfx-soft-distance", formatFloat(vfxSettings.softDistance));
        ui.setValue("vfx-unlit", vfxSettings.unlit ? "1" : "0");
        ui.setValue("vfx-playing", vfxSettings.playing ? "1" : "0");
        ui.setValue("vfx-play-on-awake", vfxSettings.playOnAwake ? "1" : "0");
        ui.setValue("vfx-play-rate", formatFloat(vfxSettings.playRate));
        ui.setValue("vfx-gpu-effect-desc", vfxSettings.gpuUseEffectDesc ? "1" : "0");
        ui.setValue("vfx-sorting-layer", std::to_string(vfxSettings.sortingLayer));
        ui.setValue("vfx-sorting-order", std::to_string(vfxSettings.sortingOrder));
        ui.setValue("vfx-renderer-priority", std::to_string(vfxSettings.rendererPriority));
        ui.clearModelValues("csharp-");
    };
    refreshPanels();
    refreshStats();
    auto refreshCameraStatus = [&]() { ui.setText("camera-status", cameraStatus(viewportCamera)); };
    refreshCameraStatus();
    const auto stepCamera = [&](const float yaw, const float zoom) {
        viewportCamera.orbit(yaw, 0.0f);
        viewportCamera.zoom(zoom);
        updateEditorCamera();
        refreshCameraStatus();
    };
    if (!ui.onClick("orbit-left", [&]() { stepCamera(-0.25f, 1.0f); })) {
        std::fprintf(stderr, "editor orbit-left handler failed\n");
    }
    if (!ui.onClick("orbit-right", [&]() { stepCamera(0.25f, 1.0f); })) {
        std::fprintf(stderr, "editor orbit-right handler failed\n");
    }
    if (!ui.onClick("zoom-in", [&]() { stepCamera(0.0f, 0.85f); })) {
        std::fprintf(stderr, "editor zoom-in handler failed\n");
    }
    if (!ui.onClick("zoom-out", [&]() { stepCamera(0.0f, 1.15f); })) {
        std::fprintf(stderr, "editor zoom-out handler failed\n");
    }
    if (!ui.onClick("mode-select", [&]() { setGizmoMode(GizmoMode::Select); })) {
        std::fprintf(stderr, "editor mode-select handler failed\n");
    }
    if (!ui.onClick("mode-move", [&]() { setGizmoMode(GizmoMode::Translate); })) {
        std::fprintf(stderr, "editor mode-move handler failed\n");
    }
    if (!ui.onClick("mode-rotate", [&]() { setGizmoMode(GizmoMode::Rotate); })) {
        std::fprintf(stderr, "editor mode-rotate handler failed\n");
    }
    if (!ui.onClick("mode-scale", [&]() { setGizmoMode(GizmoMode::Scale); })) {
        std::fprintf(stderr, "editor mode-scale handler failed\n");
    }
    if (!ui.onClick("gizmo-space", [&]() {
            setGizmoSpace(gizmoSpace == GizmoSpace::World ? GizmoSpace::Local : GizmoSpace::World);
        })) {
        std::fprintf(stderr, "editor gizmo-space handler failed\n");
    }
    auto focusSelected = [&]() {
        hbn::editor::EditorTransform transform;
        if (!inspector.read(hierarchy.selected(), transform)) {
            ui.setText("inspector-message", "selection has no LocalTransform");
            return;
        }
        viewportCamera.setTarget(transform.position);
        updateEditorCamera();
        refreshCameraStatus();
        ui.setText("inspector-message", "camera focused");
        ui.setText("status", "camera focused");
    };
    if (!ui.onClick("preview-camera", [&]() {
            hbn::editor::EditorCameraSettings settings;
            if (!inspector.readCamera(hierarchy.selected(), settings) || !settings.present) {
                ui.setText("inspector-message", "selected entity has no Camera component");
                return;
            }
            const entt::entity entity = activeWorld().lookup(hierarchy.selected());
            if (entity == entt::null ||
                activeWorld().registry().try_get<hbn::LocalTransform>(entity) == nullptr) {
                ui.setText("inspector-message", "selected camera has no LocalTransform");
                return;
            }
            const hbg::Mat4 world = editorEntityWorldMatrix(activeWorld(), entity);
            const hbn::Vec3 position{world.values[12], world.values[13], world.values[14]};
            hbn::Vec3 forward{-world.values[8], -world.values[9], -world.values[10]};
            const float length =
                std::sqrt(forward.x * forward.x + forward.y * forward.y + forward.z * forward.z);
            if (!(length > 1.0e-5F)) {
                forward = {0.0F, 0.0F, -1.0F};
            } else {
                forward.x /= length;
                forward.y /= length;
                forward.z /= length;
            }
            const hbn::Vec3 target{position.x + forward.x * 10.0F, position.y + forward.y * 10.0F,
                                   position.z + forward.z * 10.0F};
            viewportCamera.setView(position, target);
            camera.yfov =
                std::clamp(settings.yfovDegrees, 1.0F, 179.0F) * 3.14159265358979323846F / 180.0F;
            updateEditorCamera();
            refreshCameraStatus();
            ui.setText("inspector-message", "viewport aligned to selected camera");
            ui.setText("status", "viewport aligned to selected camera");
        })) {
        std::fprintf(stderr, "editor preview-camera handler failed\n");
    }
    if (!ui.onClick("focus-selected", focusSelected)) {
        std::fprintf(stderr, "editor focus handler failed\n");
    }
    auto refreshPieStatus = [&]() {
        if (prefabPanel.editing()) {
            ui.setText("pie-status", "prefab edit mode");
            return;
        }
        if (!pie.active()) {
            ui.setText("pie-status", "edit mode");
            return;
        }
        const std::size_t scriptCount = pieScripts ? pieScripts->activeCount() : 0;
        ui.setText("pie-status", "PIE active: independent play World (" +
                                     std::to_string(scriptCount) + " scripts)");
    };
    refreshPieStatus();
    auto stopPie = [&]() {
        previewPlanarLights.reset();
        if (piePlugins) {
            piePlugins->shutdown(true);
            piePlugins.reset();
        }
#if defined(HBN_HAS_VIDEO)
        if (pieVideo) {
            pieVideo->setRenderDevice(nullptr);
            pieVideo->setAssetService(nullptr);
            pieVideo->reset();
            pieVideo.reset();
        }
#endif
#if defined(HBN_EDITOR_HAS_AI)
        if (serviceReady) {
            service.setBehaviorTreeCallbacks({});
        }
        if (pieBehaviorTrees) {
            pieBehaviorTrees->setScriptNodeCallback({});
            pieBehaviorTrees->shutdown();
        }
        pieBehaviorTrees.reset();
#endif
#if defined(HBN_EDITOR_HAS_NAV)
#if defined(HBN_EDITOR_HAS_STREAMING)
        if (pieStreaming && pieNavCellProvider) {
            (void)pieStreaming->unregisterProvider("nav");
        }
        pieNavCellProvider.reset();
#endif
        pieNavAgents.reset();
        if (pieNavMesh) {
            pieNavMesh->unload();
        }
        pieNavMesh.reset();
#endif
#if defined(HBN_HAS_VFX)
        editorVfx.reset();
        previewAssets.clearSprites();
#endif
#if defined(HBN_EDITOR_HAS_VEGETATION)
        if (pieVegetation && pie.playWorld() != nullptr) {
            pieVegetation->shutdown(*pie.playWorld());
        }
        pieVegetation.reset();
        pieVegetationStatus.clear();
#endif
#if defined(HBN_EDITOR_HAS_TERRAIN)
        pieTerrainHeight.clear();
#endif
#if defined(HBN_EDITOR_HAS_STREAMING)
        if (pieStreaming && pie.playWorld() != nullptr) {
            (void)pieStreaming->unloadAll(*pie.playWorld());
            pie.playWorld()->endFrame();
        }
        pieStreaming.reset();
        pieCellSource.reset();
        pieStreamingStatus.clear();
        worldStreamingControlStatus.clear();
        pieStreamingErrorReported = false;
        worldPartitionPanel.clearRuntimeState();
#endif
        if (serviceReady) {
            service.setInputState(hbn::script::ScriptInputState{});
        }
        pie.stop();
        piePhysics = nullptr;
#if defined(HBN_HAS_PHYSICS2D)
        piePhysics2D = nullptr;
#endif
        pieScripts = nullptr;
        if (serviceReady) {
            service.setWorld(nullptr);
        }
        editorPlugins.resumeAll();
        pluginPanel.refresh();
        pieScriptErrorReported = false;
        syncEditorScene();
    };
    auto startPie = [&]() {
        if (prefabPanel.editing()) {
            ui.setText("inspector-message", "exit prefab edit before starting PIE");
            return;
        }
#if defined(HBN_EDITOR_HAS_STREAMING)
        if (worldCellEditor.editing()) {
            ui.setText("inspector-message", "exit cell edit before starting PIE");
            return;
        }
#endif
        if (pie.active()) {
            ui.setText("inspector-message", "PIE is already active");
            return;
        }
        if (!options.scriptClass.empty() && !serviceReady) {
            ui.setText("inspector-message", "PIE start failed: script service unavailable");
            return;
        }
        std::string pieError;
        previewPlanarLights.reset();
        if (options.pluginsEnabled) {
            editorPlugins.suspendAll();
        }
#if defined(HBN_EDITOR_HAS_NAV)
        pieNavMesh = std::make_unique<hbn::nav::NavMeshService>();
        if (!options.navMeshFile.empty()) {
            std::string navError;
            const std::vector<std::byte> navBytes = readBinaryFile(options.navMeshFile, &navError);
            if (navBytes.empty() || !pieNavMesh->load(navBytes, &navError)) {
                pieNavMesh.reset();
                pieNavAgents.reset();
                ui.setText("inspector-message", "PIE navmesh load failed: " + navError);
                return;
            }
        }
        pieNavAgents = std::make_unique<hbn::nav::NavAgentSystem>(*pieNavMesh);
#endif
        hbn::editor::EditorPieConfig pieConfig;
        pieConfig.projectRoot = projectConfig.projectRoot;
        pieConfig.assetsRoot = options.assetsRoot;
        pieConfig.scene = options.sceneFile;
        pieConfig.assets = previewAssetService;
        pieConfig.input = pieInputReady ? &pieInput : nullptr;
        pieConfig.scripts = serviceReady ? &service : nullptr;
#if defined(HBN_EDITOR_HAS_NAV)
        pieConfig.navMesh = pieNavMesh.get();
        pieConfig.navAgents = pieNavAgents.get();
#endif
        pieConfig.headless = options.pieCycles > 0;
        pieConfig.realtime = !pieConfig.headless;
        pieConfig.width = 640;
        pieConfig.height = 360;
        if (!pie.start(editorWorld, pieConfig, &pieError)) {
            if (options.pluginsEnabled) {
                editorPlugins.resumeAll();
            }
            ui.setText("inspector-message", "PIE start failed: " + pieError);
            return;
        }
        piePhysics = pie.physics();
#if defined(HBN_HAS_PHYSICS2D)
        piePhysics2D = pie.physics2D();
        if (piePhysics2D != nullptr) {
            piePhysics2D->setContinuousCollision(physics2DContinuous);
        }
#endif
        pieScripts = pie.scriptSystem();
        if (options.pluginsEnabled) {
            const std::vector<std::string> pluginPaths = editorPlugins.enabledPaths();
            if (!pluginPaths.empty()) {
                piePlugins = std::make_unique<hbn::plugin::PluginManager>(*pie.playWorld());
                for (const std::string& pluginPath : pluginPaths) {
                    const auto loaded = piePlugins->load(pluginPath);
                    if (!loaded) {
                        piePlugins->shutdown(true);
                        piePlugins.reset();
                        stopPie();
                        std::fprintf(stderr, "PIE plugin load failed: %s\n",
                                     loaded.error().c_str());
                        ui.setText("inspector-message",
                                   "PIE plugin load failed: " + loaded.error());
                        return;
                    }
                }
                pluginPanel.refresh();
            }
        }
#if defined(HBN_HAS_VFX)
        editorVfx.reset();
        previewAssets.clearSprites();
#endif
#if defined(HBN_EDITOR_HAS_AI)
        pieBehaviorTrees = std::make_unique<hbn::ai::BehaviorTreeService>();
        if (!pieBehaviorTrees->initialize(*pie.playWorld(), previewAssetService, &pieError)) {
            pieBehaviorTrees.reset();
            stopPie();
            syncEditorScene();
            ui.setText("inspector-message", "PIE behavior tree initialization failed: " + pieError);
            return;
        }
        {
            std::size_t loadedTrees = 0;
            std::size_t failedTrees = 0;
            for (const entt::entity entity :
                 pie.playWorld()->registry().view<const hbn::BehaviorTreeAgent>()) {
                const auto& agent = pie.playWorld()->registry().get<hbn::BehaviorTreeAgent>(entity);
                if (!agent.enabled || !agent.asset.valid()) {
                    continue;
                }
                std::string treeError;
                if (pieBehaviorTrees->loadTree(pie.playWorld()->persistentId(entity), agent.asset,
                                               &treeError)) {
                    ++loadedTrees;
                } else {
                    ++failedTrees;
                    std::fprintf(stderr, "PIE behavior tree load failed: %s\n", treeError.c_str());
                }
            }
            std::fprintf(stderr, "PIE AI ready: %zu trees, %zu failed\n", loadedTrees, failedTrees);
            if (options.expectAiTrees >= 0 &&
                loadedTrees != static_cast<std::size_t>(options.expectAiTrees)) {
                stopPie();
                syncEditorScene();
                ui.setText("inspector-message",
                           "PIE expected " + std::to_string(options.expectAiTrees) +
                               " behavior trees, loaded " + std::to_string(loadedTrees));
                return;
            }
            if (serviceReady) {
                pieBehaviorTrees->setScriptNodeCallback(
                    [&service](const hbn::PersistentId entity, const std::string_view nodeName) {
                        return static_cast<hbn::ai::BehaviorTreeStatus>(
                            service.invokeBehaviorTreeNode(entity, nodeName));
                    });
            }
        }
#endif
#if defined(HBN_EDITOR_HAS_AI)
        if (serviceReady) {
            service.setBehaviorTreeCallbacks(hbn::script::ScriptBehaviorTreeCallbacks{
                [&pieBehaviorTrees](const hbn::PersistentId id, const std::string_view key,
                                    const hbn::script::ScriptBlackboardValue& value) {
                    if (!pieBehaviorTrees) {
                        return false;
                    }
                    hbn::BlackboardValue native;
                    native.name = std::string(key);
                    native.type = static_cast<hbn::BlackboardValueType>(value.type);
                    native.boolValue = value.boolValue;
                    native.intValue = value.intValue;
                    native.floatValue = value.floatValue;
                    native.stringValue = value.stringValue;
                    native.vec3Value = value.vec3Value;
                    return pieBehaviorTrees->setBlackboard(id, key, native);
                },
                [&pieBehaviorTrees](const hbn::PersistentId id, const std::string_view key,
                                    hbn::script::ScriptBlackboardValue& value) {
                    if (!pieBehaviorTrees) {
                        return false;
                    }
                    hbn::BlackboardValue native;
                    if (!pieBehaviorTrees->getBlackboard(id, key, native)) {
                        return false;
                    }
                    value.type = static_cast<hbn::script::ScriptBlackboardType>(native.type);
                    value.boolValue = native.boolValue;
                    value.intValue = native.intValue;
                    value.floatValue = native.floatValue;
                    value.stringValue = native.stringValue;
                    value.vec3Value = native.vec3Value;
                    return true;
                },
                [&pieBehaviorTrees](const hbn::PersistentId id) {
                    return pieBehaviorTrees != nullptr && pieBehaviorTrees->restartTree(id);
                },
                [&pieBehaviorTrees](const hbn::PersistentId id) {
                    return pieBehaviorTrees != nullptr && pieBehaviorTrees->haltTree(id);
                },
                {},
                {},
                [&pieBehaviorTrees](const hbn::PersistentId id) {
                    return pieBehaviorTrees != nullptr
                               ? static_cast<int>(pieBehaviorTrees->status(id))
                               : 0;
                }});
        }
#endif
#if defined(HBN_HAS_VIDEO)
        pieVideo = std::make_unique<hbn::video::VideoSystem>();
        pieVideo->setAssetService(previewAssetService);
        pieVideo->setRenderDevice(&device);
#endif
        if (!pie.initializeScripts(&pieError)) {
            stopPie();
            std::fprintf(stderr, "PIE script start failed: %s\n", pieError.c_str());
            ui.setText("inspector-message", "PIE start failed: " + pieError);
            return;
        }
#if defined(HBN_EDITOR_HAS_STREAMING)
#if defined(HBN_EDITOR_HAS_VEGETATION)
        if (pieVegetation && pie.playWorld() != nullptr) {
            pieVegetation->shutdown(*pie.playWorld());
        }
        pieVegetation.reset();
        pieVegetationStatus.clear();
#endif
        pieStreaming.reset();
        pieCellSource.reset();
        pieStreamingStatus.clear();
        worldStreamingControlStatus.clear();
        pieStreamingErrorReported = false;
#if defined(HBN_EDITOR_HAS_TERRAIN)
        pieTerrainHeight.clear();
#endif
        if (worldPartitionPanel.loaded() && !worldPartitionPanel.rows().empty()) {
            const auto& manifest = worldPartitionPanel.manifest();
            const auto& streaming = manifest.streaming;
            bool packagedCells = false;
            for (const auto& row : worldPartitionPanel.rows()) {
                if (std::filesystem::path(row.scene).extension() == ".prca") {
                    packagedCells = true;
                    break;
                }
            }
            std::unique_ptr<hbn::streaming::ICellSceneSource> cellSource;
            if (packagedCells && assetBrowser.initialized()) {
                cellSource =
                    std::make_unique<hbn::streaming::AssetCellSceneSource>(assetBrowser.assets());
            } else if (!packagedCells) {
                cellSource =
                    std::make_unique<hbn::streaming::LocalCellSceneSource>(worldSceneRoot());
            }

            hbn::streaming::StreamingServiceConfig streamConfig;
            streamConfig.plan.loadRadius =
                static_cast<float>(streaming.loadRadius) * manifest.cellSize;
            streamConfig.plan.unloadRadius =
                static_cast<float>(streaming.unloadRadius) * manifest.cellSize;
            streamConfig.maxLoadsPerUpdate = std::max(1U, streaming.maxRequestsPerFrame);
            streamConfig.maxUnloadsPerUpdate = std::max(1U, streaming.maxRequestsPerFrame);
            streamConfig.maxPollsPerUpdate = 8;
            auto streamService = std::make_unique<hbn::streaming::StreamingService>();
            std::string streamError;
            if (cellSource == nullptr) {
                pieStreamingStatus =
                    "PIE streaming unavailable: packaged cells need an initialized asset root";
            } else if (!streamService->configure(worldPartitionPanel.partition(), streamConfig,
                                                 &streamError)) {
                pieStreamingStatus = "PIE streaming unavailable: " + streamError;
            } else {
                pieStreaming = std::move(streamService);
                pieCellSource = std::move(cellSource);
#if defined(HBN_EDITOR_HAS_NAV)
                pieNavCellProvider = std::make_unique<PieNavCellProvider>(
                    *pieNavMesh, worldSceneRoot(), previewAssetService);
                if (!pieStreaming->registerProvider("nav", pieNavCellProvider.get())) {
                    pieNavCellProvider.reset();
                    pieStreamingStatus = "PIE navmesh cell provider registration failed";
                } else {
                    pieStreamingStatus = packagedCells ? "PIE streaming packaged cells"
                                                       : "PIE streaming local cells";
                }
#else
                pieStreamingStatus =
                    packagedCells ? "PIE streaming packaged cells" : "PIE streaming local cells";
#endif
            }
#if defined(HBN_EDITOR_HAS_TERRAIN)
            const auto& terrainPartition = worldPartitionPanel.partition();
            for (const hbn::streaming::WorldPartitionPanelRow& row : worldPartitionPanel.rows()) {
                if (row.terrain.empty()) {
                    continue;
                }
                std::string terrainError;
                if (!hbn::terrain::loadTerrainHeightChunk(
                        previewAssetService, packagedCells, worldSceneRoot(), row.terrain,
                        terrainPartition.cellMin(row.coord), pieTerrainHeight, &terrainError)) {
                    pieStreamingStatus = "PIE terrain unavailable: " + terrainError;
                }
            }
#endif
        }
#if defined(HBN_EDITOR_HAS_VEGETATION)
        pieVegetation.reset();
        pieVegetationStatus.clear();
        if (pieStreaming && pie.playWorld() != nullptr && previewAssetService != nullptr) {
            pieVegetation = std::make_unique<hbn::vegetation::VegetationRuntime>();
            hbn::vegetation::VegetationRuntimeConfig vegetationConfig;
            vegetationConfig.densityWidth = 1024;
            vegetationConfig.densityHeight = 1024;
            vegetationConfig.render.maxVisibleInstances = 100'000;
#if defined(HBN_HAS_HBG)
            vegetationConfig.render.instancing = true;
            vegetationConfig.render.lodFadeSeconds = 0.25f;
            vegetationConfig.render.wind = true;
#endif
            std::string vegetationError;
#if defined(HBN_EDITOR_HAS_TERRAIN)
            hbn::vegetation::VegetationHeightSampler heightSampler = [&pieTerrainHeight](float x,
                                                                                         float z) {
                return pieTerrainHeight.sampleHeightWorld(hbn::Vec3{x, 0.0f, z});
            };
#else
            hbn::vegetation::VegetationHeightSampler heightSampler;
#endif
            if (pieVegetation->initialize(
                    *pie.playWorld(), *previewAssetService, previewAssets.registry, *pieStreaming,
                    std::move(heightSampler), vegetationConfig, &vegetationError)) {
                pieVegetationStatus = "PIE vegetation ready";
            } else {
                pieVegetationStatus = "PIE vegetation unavailable: " + vegetationError;
                pieVegetation.reset();
            }
        }
#endif
#endif
        refreshPieStatus();
        syncEditorScene();
        std::fprintf(stderr, "PIE started: %zu scripts\n",
                     pieScripts ? pieScripts->activeCount() : 0);
        ui.setText("status", "PIE started");
        ui.setText("inspector-message", "PIE play World cloned");
    };
    if (options.pieCycles > 0) {
        for (int cycle = 0; cycle < options.pieCycles; ++cycle) {
            if (pie.active()) {
                stopPie();
            }
            startPie();
            if (!pie.active()) {
                std::fprintf(stderr, "PIE cycle %d failed to start\n", cycle + 1);
                return 1;
            }
            stopPie();
            std::fprintf(stderr, "PIE cycle %d passed\n", cycle + 1);
        }
        std::fprintf(stderr, "PIE cycles passed: %d\n", options.pieCycles);
        return 0;
    }
    if (!ui.onClick("play", startPie)) {
        std::fprintf(stderr, "editor play handler failed\n");
    }
    if (!ui.onClick("stop", [&]() {
            stopPie();
            refreshPieStatus();
            ui.setText("status", "PIE stopped");
            ui.setText("inspector-message", "PIE stopped");
        })) {
        std::fprintf(stderr, "editor stop handler failed\n");
    }
    auto saveScene = [&]() {
        if (prefabPanel.editing()) {
            ui.setText("inspector-message", "exit prefab edit before saving the scene");
            return;
        }
#if defined(HBN_EDITOR_HAS_STREAMING)
        if (worldCellEditor.editing()) {
            ui.setText("inspector-message", "exit cell edit before saving the scene");
            return;
        }
#endif
        std::string sceneFile = ui.value("scene-path");
        if (sceneFile.empty()) {
            ui.setText("inspector-message", "scene path is required");
            return;
        }
        options.sceneFile = sceneFile;
        std::vector<std::byte> bytes;
        std::string saveError;
        if (!hbn::editor::EditorSceneSnapshot::capture(editorWorld, bytes, &saveError) ||
            !writeBinaryFile(options.sceneFile, bytes, &saveError)) {
            ui.setText("inspector-message", saveError);
            return;
        }
        ui.setText("status", "scene saved: " + options.sceneFile);
        ui.setText("inspector-message", "scene saved");
    };
    auto loadScene = [&]() {
        if (prefabPanel.editing()) {
            ui.setText("inspector-message", "exit prefab edit before loading a scene");
            return;
        }
#if defined(HBN_EDITOR_HAS_STREAMING)
        if (worldCellEditor.editing()) {
            ui.setText("inspector-message", "exit cell edit before loading a scene");
            return;
        }
#endif
        std::string sceneFile = ui.value("scene-path");
        if (sceneFile.empty()) {
            ui.setText("inspector-message", "scene path is required");
            return;
        }
        options.sceneFile = sceneFile;
        if (pie.active()) {
            stopPie();
            refreshPieStatus();
        }
        std::string loadError;
        const std::vector<std::byte> bytes = readBinaryFile(options.sceneFile, &loadError);
        if (bytes.empty() ||
            !hbn::editor::EditorSceneSnapshot::restore(bytes, editorWorld, &loadError)) {
            ui.setText("inspector-message", loadError);
            return;
        }
        history.clear();
        hierarchy.setFilter("");
        previewPlanarLights.reset();
#if defined(HBN_HAS_VFX)
        editorVfx.reset();
        previewAssets.clearSprites();
#endif
        rootId = hbn::PersistentId::invalid();
        hbn::PersistentId selection;
        for (const entt::entity entity : editorWorld.registry().view<const hbn::PersistentId>()) {
            const hbn::PersistentId id = editorWorld.persistentId(entity);
            if (!id.valid()) {
                continue;
            }
            const auto* parent = editorWorld.registry().try_get<hbn::Parent>(entity);
            const bool isRoot = parent == nullptr || parent->value == entt::null ||
                                !editorWorld.registry().valid(parent->value);
            if (isRoot && (!rootId.valid() || id.value < rootId.value)) {
                rootId = id;
            }
            if (!selection.valid() || id.value < selection.value) {
                selection = id;
            }
        }
        if (!rootId.valid()) {
            rootId = selection;
        }
        if (!selection.valid()) {
            selection = rootId;
        }
        if (selection.valid()) {
            (void)hierarchy.select(selection);
        }
        panelsDirty = true;
        syncEditorScene();
        refreshPieStatus();
        ui.setText("status", "scene loaded: " + options.sceneFile);
        ui.setText("inspector-message", "scene loaded");
    };
    if (!ui.onClick("save-scene", saveScene)) {
        std::fprintf(stderr, "editor save-scene handler failed\n");
    }
    if (!ui.onClick("load-scene", loadScene)) {
        std::fprintf(stderr, "editor load-scene handler failed\n");
    }
    const auto captureScene = [&]() {
        std::vector<std::byte> bytes;
        std::string captureError;
        if (!hbn::editor::EditorSceneSnapshot::capture(activeWorld(), bytes, &captureError)) {
            return std::vector<std::byte>{};
        }
        return bytes;
    };
    const auto pushSceneSnapshot = [&](const std::vector<std::byte>& before) {
        if (before.empty()) {
            return false;
        }
        const std::vector<std::byte> after = captureScene();
        if (after.empty()) {
            return false;
        }
        history.push(hbn::editor::EditorCommand{
            [&, before]() {
                std::string restoreError;
                if (!hbn::editor::EditorSceneSnapshot::restore(before, activeWorld(),
                                                               &restoreError)) {
                    ui.setText("inspector-message", restoreError);
                }
            },
            [&, after]() {
                std::string restoreError;
                if (!hbn::editor::EditorSceneSnapshot::restore(after, activeWorld(),
                                                               &restoreError)) {
                    ui.setText("inspector-message", restoreError);
                }
            }});
        return true;
    };
    const auto normalizeSelection = [&]() {
        const hbn::PersistentId selected = hierarchy.selected();
        hbn::PersistentId root = activeRoot();
        if (!prefabPanel.editing() && (!root.valid() || activeWorld().lookup(root) == entt::null)) {
            rootId = hbn::PersistentId::invalid();
            for (const entt::entity entity :
                 editorWorld.registry().view<const hbn::PersistentId>()) {
                const hbn::PersistentId id = editorWorld.persistentId(entity);
                if (!id.valid()) {
                    continue;
                }
                const auto* parent = editorWorld.registry().try_get<hbn::Parent>(entity);
                const bool isRoot = parent == nullptr || parent->value == entt::null ||
                                    !editorWorld.registry().valid(parent->value);
                if (isRoot && (!rootId.valid() || id.value < rootId.value)) {
                    rootId = id;
                }
            }
            root = rootId;
        }
        if (!selected.valid() || activeWorld().lookup(selected) == entt::null) {
            if (root.valid() && activeWorld().lookup(root) != entt::null) {
                (void)hierarchy.select(root);
            } else {
                const auto items = hierarchy.items();
                if (!items.empty()) {
                    (void)hierarchy.select(items.front().id);
                }
            }
        }
        panelsDirty = true;
    };
    if (!ui.onClick("new-scene", [&]() {
            if (pie.active()) {
                ui.setText("inspector-message", "stop PIE before creating a new scene");
                return;
            }
            if (prefabPanel.editing()) {
                ui.setText("inspector-message", "exit prefab edit before creating a new scene");
                return;
            }
#if defined(HBN_EDITOR_HAS_STREAMING)
            if (worldCellEditor.editing()) {
                ui.setText("inspector-message", "exit cell edit before creating a new scene");
                return;
            }
#endif
            const std::vector<std::byte> before = captureScene();
            std::vector<hbn::PersistentId> roots;
            for (const entt::entity entity :
                 editorWorld.registry().view<const hbn::PersistentId>()) {
                const hbn::PersistentId id = editorWorld.persistentId(entity);
                if (!id.valid()) {
                    continue;
                }
                const auto* parent = editorWorld.registry().try_get<hbn::Parent>(entity);
                if (parent == nullptr || parent->value == entt::null ||
                    !editorWorld.registry().valid(parent->value)) {
                    roots.push_back(id);
                }
            }
            std::string resetError;
            for (const hbn::PersistentId id : roots) {
                if (editorWorld.lookup(id) != entt::null) {
                    std::string destroyError;
                    if (!entityOps.destroy(id, &destroyError) && resetError.empty()) {
                        resetError = destroyError;
                    }
                }
            }
            history.clear();
            rootId = editorWorld.commands().create({}, [&editorWorld](const entt::entity entity) {
                editorWorld.registry().emplace<hbn::Name>(entity, hbn::Name{"Scene"});
            });
            editorWorld.endFrame(0.0F);
            const hbn::PersistentId player =
                editorWorld.commands().create(rootId, [&editorWorld](const entt::entity entity) {
                    editorWorld.registry().emplace<hbn::Name>(entity, hbn::Name{"Player"});
                    editorWorld.registry().emplace<hbn::LocalTransform>(entity,
                                                                        hbn::LocalTransform{});
                });
            editorWorld.endFrame(0.0F);
            hierarchy.setFilter("");
            (void)hierarchy.select(player);
            viewportCamera.setTarget({});
            viewportCamera.setDistance(3.0F);
            (void)pushSceneSnapshot(before);
            panelsDirty = true;
            syncEditorScene();
            refreshStats();
            refreshPieStatus();
            ui.setText("inspector-message", resetError.empty()
                                                ? "new scene created"
                                                : "new scene created: " + resetError);
            ui.setText("status", "new scene created");
        })) {
        std::fprintf(stderr, "editor new-scene handler failed\n");
    }
    if (!ui.onClick("add-asset", [&]() {
            if (pie.active()) {
                ui.setText("inspector-message", "stop PIE before adding assets");
                return;
            }
            const auto asset = assetBrowser.selected();
            if (!asset.has_value()) {
                ui.setText("asset-status", "select an asset first");
                return;
            }
            const hbn::PersistentId parent =
                hierarchy.selected().valid() ? hierarchy.selected() : activeRoot();
            const std::vector<std::byte> before = captureScene();
            std::string dropError;
            hbn::PersistentId id = hbn::PersistentId::invalid();
            std::string addedMessage;
            if (asset->type == "PrefabAsset") {
                id = assetDrop.addPrefab(*asset, parent, &dropError);
                addedMessage = "prefab asset added";
            } else if (asset->type == "SpriteAsset") {
                id = assetDrop.addSprite(*asset, parent, &dropError);
                addedMessage = "sprite asset added";
            } else if (asset->type == "VfxEffectAsset") {
                id = assetDrop.addVfx(*asset, parent, &dropError);
                addedMessage = "vfx effect asset added";
            } else {
                id = assetDrop.addMesh(*asset, parent, &dropError);
                addedMessage = "mesh asset added";
            }
            if (!id.valid()) {
                ui.setText("asset-status", "asset add failed: " + dropError);
                return;
            }
            (void)hierarchy.select(id);
            (void)pushSceneSnapshot(before);
            panelsDirty = true;
            ui.setText("asset-status", addedMessage + ": " + asset->address);
            ui.setText("inspector-message", addedMessage);
            ui.setText("status", addedMessage);
        })) {
        std::fprintf(stderr, "editor add-asset handler failed\n");
    }
    if (!ui.onClick("create-prefab", [&]() {
            if (prefabPanel.editing()) {
                ui.setText("inspector-message", "exit prefab edit before creating a prefab");
                return;
            }
            if (pie.active()) {
                ui.setText("inspector-message", "stop PIE before creating a prefab");
                return;
            }
            const hbn::PersistentId selected = hierarchy.selected();
            if (!selected.valid()) {
                ui.setText("inspector-message", "select an entity for the prefab root");
                return;
            }
            std::string prefabError;
            if (!prefabPanel.createFromSelection(editorWorld, selected, &prefabError)) {
                ui.setText("status", "prefab creation failed: " + prefabError);
                ui.setText("inspector-message", "prefab creation failed: " + prefabError);
                return;
            }
            const std::string message =
                "prefab created (" + std::to_string(prefabPanel.entityCount()) + " entities)";
            ui.setText("status", message);
            ui.setText("inspector-message", message);
        })) {
        std::fprintf(stderr, "editor create-prefab handler failed\n");
    }
    if (!ui.onClick("instantiate-prefab", [&]() {
            if (prefabPanel.editing()) {
                ui.setText("inspector-message", "exit prefab edit before instantiating");
                return;
            }
            if (pie.active()) {
                ui.setText("inspector-message", "stop PIE before instantiating a prefab");
                return;
            }
            if (!prefabPanel.hasPrefab()) {
                ui.setText("inspector-message", "create a prefab first");
                return;
            }
            const hbn::PersistentId parent =
                hierarchy.selected().valid() ? hierarchy.selected() : activeRoot();
            const std::vector<std::byte> before = captureScene();
            std::string prefabError;
            hbn::PersistentId root;
            if (!prefabPanel.instantiate(editorWorld, parent, {}, &prefabError, &root)) {
                ui.setText("status", "prefab instantiate failed: " + prefabError);
                ui.setText("inspector-message", "prefab instantiate failed: " + prefabError);
                return;
            }
            (void)hierarchy.select(root);
            (void)pushSceneSnapshot(before);
            panelsDirty = true;
            ui.setText("status", "prefab instantiated");
            ui.setText("inspector-message", "prefab instantiated");
        })) {
        std::fprintf(stderr, "editor instantiate-prefab handler failed\n");
    }
    if (!ui.onClick("save-prefab", [&]() {
            const std::string path = ui.value("prefab-path");
            std::string prefabError;
            if (path.empty()) {
                ui.setText("inspector-message", "prefab path is empty");
                return;
            }
            if (!prefabPanel.save(path, &prefabError)) {
                ui.setText("status", "prefab save failed: " + prefabError);
                ui.setText("inspector-message", "prefab save failed: " + prefabError);
                return;
            }
            ui.setText("status", "prefab saved: " + path);
            ui.setText("inspector-message", "prefab saved");
        })) {
        std::fprintf(stderr, "editor save-prefab handler failed\n");
    }
    if (!ui.onClick("load-prefab", [&]() {
            if (prefabPanel.editing()) {
                ui.setText("inspector-message", "exit prefab edit before loading a prefab");
                return;
            }
            const std::string path = ui.value("prefab-path");
            std::string prefabError;
            if (path.empty()) {
                ui.setText("inspector-message", "prefab path is empty");
                return;
            }
            if (!prefabPanel.load(path, &prefabError)) {
                ui.setText("status", "prefab load failed: " + prefabError);
                ui.setText("inspector-message", "prefab load failed: " + prefabError);
                return;
            }
            const std::string message =
                "prefab loaded (" + std::to_string(prefabPanel.entityCount()) + " entities)";
            ui.setText("status", message);
            ui.setText("inspector-message", message);
        })) {
        std::fprintf(stderr, "editor load-prefab handler failed\n");
    }
    if (!ui.onClick("edit-prefab", [&]() {
            if (prefabPanel.editing()) {
                ui.setText("inspector-message", "already editing the prefab");
                return;
            }
#if defined(HBN_EDITOR_HAS_STREAMING)
            if (worldCellEditor.editing()) {
                ui.setText("inspector-message", "exit cell edit before editing a prefab");
                return;
            }
#endif
            if (!prefabPanel.hasPrefab()) {
                ui.setText("inspector-message", "create or load a prefab first");
                return;
            }
            if (pie.active()) {
                stopPie();
                refreshPieStatus();
            }
            std::string prefabError;
            if (!prefabPanel.beginEdit(&prefabError)) {
                ui.setText("inspector-message", "prefab edit failed: " + prefabError);
                return;
            }
            hbn::World* prefabWorld = prefabPanel.editWorld();
            if (prefabWorld == nullptr) {
                prefabPanel.endEdit();
                ui.setText("inspector-message", "prefab edit failed: no prefab world");
                return;
            }
            setActiveWorld(*prefabWorld);
            ui.setValue("hierarchy-filter", "");
            history.clear();
            const hbn::PersistentId root = prefabPanel.editRoot();
            if (root.valid()) {
                (void)hierarchy.select(root);
            }
            panelsDirty = true;
            syncEditorScene();
            refreshStats();
            refreshPieStatus();
            ui.setText("status", "prefab edit mode");
            ui.setText("inspector-message", "editing prefab world");
        })) {
        std::fprintf(stderr, "editor edit-prefab handler failed\n");
    }
    if (!ui.onClick("exit-prefab", [&]() {
            if (!prefabPanel.editing()) {
                ui.setText("inspector-message", "not editing a prefab");
                return;
            }
            prefabPanel.endEdit();
            setActiveWorld(editorWorld);
            ui.setValue("hierarchy-filter", "");
            history.clear();
            if (rootId.valid() && editorWorld.lookup(rootId) != entt::null) {
                (void)hierarchy.select(activeRoot());
            } else {
                normalizeSelection();
            }
            panelsDirty = true;
            syncEditorScene();
            refreshStats();
            refreshPieStatus();
            ui.setText("status", "prefab edit exited");
            ui.setText("inspector-message", "back to scene edit mode");
        })) {
        std::fprintf(stderr, "editor exit-prefab handler failed\n");
    }
#if defined(HBN_EDITOR_HAS_STREAMING)
    if (!ui.onClick("world-open-cell", [&]() {
            if (worldCellEditor.editing()) {
                ui.setText("inspector-message", "close the current cell before opening another");
                return;
            }
            if (prefabPanel.editing()) {
                ui.setText("inspector-message", "exit prefab edit before opening a cell");
                return;
            }
            if (!worldPartitionPanel.loaded()) {
                ui.setText("inspector-message", "load a .hbnworld with --world-file first");
                return;
            }
            if (worldPartitionSelectedSlot == 0) {
                ui.setText("inspector-message", "select a cell to open");
                return;
            }
            if (pie.active()) {
                stopPie();
                refreshPieStatus();
            }
            std::string cellError;
            if (!worldCellEditor.open(worldPartitionPanel, worldPartitionSelectedSlot,
                                      worldSceneRoot(), &cellError, previewAssetService)) {
                worldCellStatus = cellError;
                ui.setText("status", "cell open failed: " + cellError);
                ui.setText("inspector-message", "cell open failed: " + cellError);
                return;
            }
            hbn::World* cellWorld = worldCellEditor.world();
            if (cellWorld == nullptr) {
                worldCellEditor.close();
                ui.setText("inspector-message", "cell open failed: no edit world");
                return;
            }
            setActiveWorld(*cellWorld);
            ui.setValue("hierarchy-filter", "");
            history.clear();
            const hbn::PersistentId cellRoot = worldCellEditor.root();
            if (cellRoot.valid() && cellWorld->lookup(cellRoot) != entt::null) {
                (void)hierarchy.select(cellRoot);
            } else {
                normalizeSelection();
            }
            panelsDirty = true;
            syncEditorScene();
            refreshStats();
            refreshPieStatus();
            worldCellStatus = "editing " + worldCellEditor.path();
            if (worldCellEditor.packaged()) {
                worldCellStatus += " (packaged source; save writes .hbns)";
            }
            ui.setText("status", "cell edit mode");
            ui.setText("inspector-message", "editing isolated cell world");
        })) {
        std::fprintf(stderr, "editor world-open-cell handler failed\n");
    }
    if (!ui.onClick("world-save-cell", [&]() {
            if (!worldCellEditor.editing()) {
                ui.setText("inspector-message", "no cell is open");
                return;
            }
            std::string cellError;
            if (!worldCellEditor.save(&cellError)) {
                worldCellStatus = cellError;
                ui.setText("status", "cell save failed: " + cellError);
                ui.setText("inspector-message", "cell save failed: " + cellError);
                return;
            }
            worldCellStatus = "saved " + worldCellEditor.path();
            ui.setText("status", "cell saved: " + worldCellEditor.path());
            ui.setText("inspector-message", "cell saved");
        })) {
        std::fprintf(stderr, "editor world-save-cell handler failed\n");
    }
    if (!ui.onClick("world-close-cell", [&]() {
            if (!worldCellEditor.editing()) {
                ui.setText("inspector-message", "no cell is open");
                return;
            }
            worldCellEditor.close();
            setActiveWorld(editorWorld);
            ui.setValue("hierarchy-filter", "");
            history.clear();
            if (rootId.valid() && editorWorld.lookup(rootId) != entt::null) {
                (void)hierarchy.select(rootId);
            } else {
                normalizeSelection();
            }
            panelsDirty = true;
            syncEditorScene();
            refreshStats();
            refreshPieStatus();
            worldCellStatus = "cell edit closed";
            ui.setText("status", "cell edit closed");
            ui.setText("inspector-message", "back to scene edit mode");
        })) {
        std::fprintf(stderr, "editor world-close-cell handler failed\n");
    }
    if (!ui.onClick("world-toggle-pin", [&]() {
            if (!pieStreaming) {
                ui.setText("inspector-message", "start PIE with --world-file to pin cells");
                return;
            }
            if (worldPartitionSelectedSlot == 0) {
                ui.setText("inspector-message", "select a cell to pin");
                return;
            }
            const bool pinned = pieStreaming->isPinned(worldPartitionSelectedSlot);
            if (!pieStreaming->setPinned(worldPartitionSelectedSlot, !pinned)) {
                worldStreamingControlStatus =
                    "pin failed for slot " + std::to_string(worldPartitionSelectedSlot);
                return;
            }
            worldPartitionPanel.refresh(*pieStreaming);
            worldStreamingControlStatus = std::string(pinned ? "unpinned slot " : "pinned slot ") +
                                          std::to_string(worldPartitionSelectedSlot);
            ui.setText("status", worldStreamingControlStatus);
        })) {
        std::fprintf(stderr, "editor world-toggle-pin handler failed\n");
    }
    if (!ui.onClick("world-force-load-cell", [&]() {
            if (!pieStreaming) {
                ui.setText("inspector-message", "start PIE with --world-file to load cells");
                return;
            }
            if (worldPartitionSelectedSlot == 0) {
                ui.setText("inspector-message", "select a cell to load");
                return;
            }
            if (!pieStreaming->forceLoad(worldPartitionSelectedSlot)) {
                worldStreamingControlStatus =
                    "force load failed for slot " + std::to_string(worldPartitionSelectedSlot);
                return;
            }
            worldStreamingControlStatus =
                "queued force load for slot " + std::to_string(worldPartitionSelectedSlot);
            ui.setText("status", worldStreamingControlStatus);
        })) {
        std::fprintf(stderr, "editor world-force-load-cell handler failed\n");
    }
    if (!ui.onClick("world-force-unload-cell", [&]() {
            if (!pieStreaming) {
                ui.setText("inspector-message", "start PIE with --world-file to unload cells");
                return;
            }
            if (worldPartitionSelectedSlot == 0) {
                ui.setText("inspector-message", "select a cell to unload");
                return;
            }
            (void)pieStreaming->setPinned(worldPartitionSelectedSlot, false);
            if (!pieStreaming->forceUnload(worldPartitionSelectedSlot)) {
                worldStreamingControlStatus =
                    "force unload failed for slot " + std::to_string(worldPartitionSelectedSlot);
                return;
            }
            worldPartitionPanel.refresh(*pieStreaming);
            worldStreamingControlStatus =
                "queued force unload for slot " + std::to_string(worldPartitionSelectedSlot);
            ui.setText("status", worldStreamingControlStatus);
        })) {
        std::fprintf(stderr, "editor world-force-unload-cell handler failed\n");
    }
#endif
    if (!ui.onClick("apply-prefab-instance", [&]() {
            if (prefabPanel.editing()) {
                ui.setText("inspector-message", "exit prefab edit before applying an instance");
                return;
            }
            if (pie.active()) {
                ui.setText("inspector-message", "stop PIE before applying a prefab instance");
                return;
            }
            const hbn::PersistentId selected = hierarchy.selected();
            if (!selected.valid()) {
                ui.setText("inspector-message", "select a prefab instance root");
                return;
            }
            std::vector<std::byte> before;
            std::string prefabError;
            if (!prefabPanel.capture(before, &prefabError)) {
                ui.setText("inspector-message", "prefab capture failed: " + prefabError);
                return;
            }
            hbn::scene::PrefabOverrideStats stats;
            if (!prefabPanel.applyInstanceOverrides(editorWorld, selected, &stats, &prefabError)) {
                ui.setText("inspector-message", "prefab apply failed: " + prefabError);
                return;
            }
            std::vector<std::byte> after;
            if (!prefabPanel.capture(after, &prefabError)) {
                ui.setText("inspector-message", "prefab capture failed: " + prefabError);
                return;
            }
            history.push(
                hbn::editor::EditorCommand{[&, before]() {
                                               std::string restoreError;
                                               if (!prefabPanel.restore(before, &restoreError)) {
                                                   ui.setText("inspector-message", restoreError);
                                               }
                                           },
                                           [&, after]() {
                                               std::string restoreError;
                                               if (!prefabPanel.restore(after, &restoreError)) {
                                                   ui.setText("inspector-message", restoreError);
                                               }
                                           }});
            const std::string message =
                "applied " + std::to_string(stats.components) + " components from " +
                std::to_string(stats.entities) + " instance entities and " +
                std::to_string(stats.nestedComponents) + " nested components";
            ui.setText("status", message);
            ui.setText("inspector-message", message + "; save prefab to persist");
        })) {
        std::fprintf(stderr, "editor apply-prefab-instance handler failed\n");
    }
    if (!ui.onClick("revert-prefab-instance", [&]() {
            if (prefabPanel.editing()) {
                ui.setText("inspector-message", "exit prefab edit before reverting an instance");
                return;
            }
            if (pie.active()) {
                ui.setText("inspector-message", "stop PIE before reverting a prefab instance");
                return;
            }
            const hbn::PersistentId selected = hierarchy.selected();
            if (!selected.valid()) {
                ui.setText("inspector-message", "select a prefab instance root");
                return;
            }
            const std::vector<std::byte> before = captureScene();
            hbn::scene::PrefabOverrideStats stats;
            std::string prefabError;
            if (!prefabPanel.revertInstanceOverrides(editorWorld, selected, &stats, &prefabError)) {
                ui.setText("inspector-message", "prefab revert failed: " + prefabError);
                return;
            }
            (void)pushSceneSnapshot(before);
            panelsDirty = true;
            syncEditorScene();
            refreshStats();
            const std::string message =
                "reverted " + std::to_string(stats.components) + " components on " +
                std::to_string(stats.entities) + " instance entities and " +
                std::to_string(stats.nestedComponents) + " nested components";
            ui.setText("status", message);
            ui.setText("inspector-message", message);
        })) {
        std::fprintf(stderr, "editor revert-prefab-instance handler failed\n");
    }
    if (!ui.onClick("rebuild-prefab-instance", [&]() {
            if (prefabPanel.editing()) {
                ui.setText("inspector-message", "exit prefab edit before rebuilding an instance");
                return;
            }
            if (pie.active()) {
                ui.setText("inspector-message", "stop PIE before rebuilding a prefab instance");
                return;
            }
            const hbn::PersistentId selected = hierarchy.selected();
            if (!selected.valid()) {
                ui.setText("inspector-message", "select a prefab instance root");
                return;
            }
            const std::vector<std::byte> before = captureScene();
            hbn::PersistentId rebuiltRoot;
            hbn::scene::PrefabInstanceStats stats;
            std::string prefabError;
            if (!prefabPanel.rebuildInstance(editorWorld, selected, &rebuiltRoot, &stats,
                                             &prefabError)) {
                ui.setText("inspector-message", "prefab rebuild failed: " + prefabError);
                return;
            }
            if (rebuiltRoot.valid()) {
                (void)hierarchy.select(rebuiltRoot);
            }
            (void)pushSceneSnapshot(before);
            panelsDirty = true;
            syncEditorScene();
            refreshStats();
            const std::string message =
                "rebuilt prefab instance (" + std::to_string(stats.entities) + " entities)";
            ui.setText("status", message);
            ui.setText("inspector-message", message);
        })) {
        std::fprintf(stderr, "editor rebuild-prefab-instance handler failed\n");
    }
    if (!ui.onClick("refresh-nested", [&]() {
            if (pie.active()) {
                ui.setText("inspector-message", "stop PIE before refreshing nested prefabs");
                return;
            }
            const hbn::PersistentId selected = hierarchy.selected();
            if (!selected.valid()) {
                ui.setText("inspector-message", "select a prefab instance or root");
                return;
            }
            if (options.assetsRoot.empty()) {
                ui.setText("inspector-message",
                           "assets root is required to refresh nested prefabs");
                return;
            }
            const std::vector<std::byte> before = captureScene();
            hbn::editor::EditorPrefabRefreshStats stats;
            std::string prefabError;
            if (!prefabPanel.refreshNested(activeWorld(), selected, options.assetsRoot, &stats,
                                           &prefabError)) {
                ui.setText("inspector-message", "nested prefab refresh failed: " + prefabError);
                return;
            }
            (void)pushSceneSnapshot(before);
            panelsDirty = true;
            syncEditorScene();
            refreshStats();
            const std::string message = "refreshed " + std::to_string(stats.nested) +
                                        " nested prefabs (" + std::to_string(stats.entities) +
                                        " entities)";
            ui.setText("status", message);
            ui.setText("inspector-message", message);
        })) {
        std::fprintf(stderr, "editor refresh-nested handler failed\n");
    }
    if (!ui.onClick("add-entity", [&]() {
            if (pie.active()) {
                ui.setText("inspector-message", "stop PIE before adding entities");
                return;
            }
            const std::vector<std::byte> before = captureScene();
            const hbn::PersistentId id = entityOps.addEntity(hierarchy.selected(), "Entity");
            if (!id.valid()) {
                ui.setText("inspector-message", "entity creation failed");
                return;
            }
            (void)hierarchy.select(id);
            (void)pushSceneSnapshot(before);
            panelsDirty = true;
            ui.setText("inspector-message", "entity created");
            ui.setText("status", "entity created");
        })) {
        std::fprintf(stderr, "editor add-entity handler failed\n");
    }
    const auto selectAll = [&]() {
        const auto items = hierarchy.items();
        if (items.empty()) {
            ui.setText("inspector-message", "no entities to select");
            return;
        }
        (void)hierarchy.select(items.front().id);
        for (std::size_t index = 1; index < items.size(); ++index) {
            (void)hierarchy.toggleSelect(items[index].id);
        }
        panelsDirty = true;
        ui.setText("status", "all entities selected");
        ui.setText("inspector-message", std::to_string(items.size()) + " entities selected");
    };
    auto deleteSelected = [&]() {
        if (pie.active()) {
            ui.setText("inspector-message", "stop PIE before deleting entities");
            return;
        }
        const std::vector<hbn::PersistentId> selection = hierarchy.selection();
        if (selection.empty()) {
            ui.setText("inspector-message", "nothing selected");
            return;
        }
        const hbn::PersistentId root = activeRoot();
        if (std::find(selection.begin(), selection.end(), root) != selection.end()) {
            ui.setText("inspector-message", "cannot delete the active root");
            return;
        }
        const std::vector<std::byte> before = captureScene();
        std::size_t deleted = 0;
        std::string deleteError;
        for (const hbn::PersistentId id : selection) {
            if (activeWorld().lookup(id) == entt::null) {
                continue;
            }
            std::string currentError;
            if (entityOps.destroy(id, &currentError)) {
                ++deleted;
            } else {
                deleteError = currentError;
            }
        }
        if (deleted == 0) {
            ui.setText("inspector-message",
                       deleteError.empty() ? "entity deletion failed" : deleteError);
            return;
        }
        (void)hierarchy.select(activeRoot());
        (void)pushSceneSnapshot(before);
        panelsDirty = true;
        const std::string message =
            deleted == 1 ? "entity deleted" : std::to_string(deleted) + " entities deleted";
        ui.setText("inspector-message", message);
        ui.setText("status", message);
    };
    if (!ui.onClick("delete-entity", deleteSelected)) {
        std::fprintf(stderr, "editor delete-entity handler failed\n");
    }
    auto duplicateSelected = [&]() {
        if (pie.active()) {
            ui.setText("inspector-message", "stop PIE before duplicating entities");
            return;
        }
        const std::vector<hbn::PersistentId> selection = hierarchy.selection();
        if (selection.empty()) {
            ui.setText("inspector-message", "nothing selected");
            return;
        }
        const std::vector<std::byte> before = captureScene();
        std::vector<hbn::PersistentId> copies;
        std::string duplicateError;
        for (const hbn::PersistentId id : selection) {
            if (activeWorld().lookup(id) == entt::null) {
                continue;
            }
            std::string currentError;
            const hbn::PersistentId copy = entityOps.duplicate(id, &currentError);
            if (copy.valid()) {
                copies.push_back(copy);
            } else {
                duplicateError = currentError;
            }
        }
        if (copies.empty()) {
            ui.setText("inspector-message",
                       duplicateError.empty() ? "entity duplication failed" : duplicateError);
            return;
        }
        (void)hierarchy.select(copies.front());
        for (std::size_t index = 1; index < copies.size(); ++index) {
            (void)hierarchy.toggleSelect(copies[index]);
        }
        (void)pushSceneSnapshot(before);
        panelsDirty = true;
        const std::string message = copies.size() == 1
                                        ? "entity duplicated"
                                        : std::to_string(copies.size()) + " entities duplicated";
        ui.setText("inspector-message", message);
        ui.setText("status", message);
    };
    if (!ui.onClick("duplicate-entity", duplicateSelected)) {
        std::fprintf(stderr, "editor duplicate-entity handler failed\n");
    }
    if (!ui.onClick("expand-all", [&]() {
            hierarchy.expandAll();
            panelsDirty = true;
            ui.setText("status", "hierarchy expanded");
        })) {
        std::fprintf(stderr, "editor expand-all handler failed\n");
    }
    if (!ui.onClick("collapse-all", [&]() {
            hierarchy.collapseAll();
            panelsDirty = true;
            ui.setText("status", "hierarchy collapsed");
        })) {
        std::fprintf(stderr, "editor collapse-all handler failed\n");
    }
    if (!ui.onClick("apply-hierarchy-filter", [&]() {
            std::string filter = ui.value("hierarchy-filter");
            const auto first = filter.find_first_not_of(" \t");
            const auto last = filter.find_last_not_of(" \t");
            filter =
                first == std::string::npos ? std::string{} : filter.substr(first, last - first + 1);
            hierarchy.setFilter(filter);
            panelsDirty = true;
            ui.setText("status",
                       filter.empty() ? "hierarchy filter cleared" : "hierarchy filtered");
        })) {
        std::fprintf(stderr, "editor hierarchy filter handler failed\n");
    }
    const auto moveSelected = [&](const int delta) {
        if (pie.active()) {
            ui.setText("inspector-message", "stop PIE before reordering entities");
            return;
        }
        const hbn::PersistentId selected = hierarchy.selected();
        std::string moveError;
        if (!entityOps.moveSibling(selected, delta, &moveError)) {
            ui.setText("inspector-message", moveError);
            return;
        }
        history.push(hbn::editor::EditorCommand{
            [&entityOps, selected, delta]() {
                std::string undoError;
                (void)entityOps.moveSibling(selected, -delta, &undoError);
            },
            [&entityOps, selected, delta]() {
                std::string redoError;
                (void)entityOps.moveSibling(selected, delta, &redoError);
            }});
        panelsDirty = true;
        ui.setText("inspector-message", "entity reordered");
        ui.setText("status", "entity reordered");
    };
    if (!ui.onClick("move-up", [&]() { moveSelected(-1); })) {
        std::fprintf(stderr, "editor move-up handler failed\n");
    }
    if (!ui.onClick("move-down", [&]() { moveSelected(1); })) {
        std::fprintf(stderr, "editor move-down handler failed\n");
    }
    if (!ui.onClickDelegated("script-types", [&](std::string elementId) {
            constexpr std::string_view prefix = "script-type-";
            if (!elementId.starts_with(prefix) || !serviceReady) {
                return;
            }
            std::uint64_t index = 0;
            const std::string_view value(elementId.data() + prefix.size(),
                                         elementId.size() - prefix.size());
            const auto [end, parseError] =
                std::from_chars(value.data(), value.data() + value.size(), index);
            if (parseError != std::errc{} || end != value.data() + value.size() ||
                index >= service.typeCount()) {
                return;
            }
            const std::string typeName = service.typeName(static_cast<std::size_t>(index));
            if (ui.setValue("script-class", typeName)) {
                ui.setText("inspector-message", "script class selected");
            }
        })) {
        std::fprintf(stderr, "editor script type handler failed\n");
    }
    if (!ui.onClickDelegated("hierarchy", [&](std::string elementId) {
            constexpr std::string_view disabledPrefix = "hierarchy-disabled-";
            if (elementId.starts_with(disabledPrefix)) {
                const std::string_view value(elementId.data() + disabledPrefix.size(),
                                             elementId.size() - disabledPrefix.size());
                std::uint64_t raw = 0;
                const auto [end, error] =
                    std::from_chars(value.data(), value.data() + value.size(), raw);
                if (error != std::errc{} || end != value.data() + value.size()) {
                    return;
                }
                if (pie.active()) {
                    ui.setText("inspector-message",
                               "stop PIE before changing entity enabled state");
                    return;
                }
                const hbn::PersistentId id(raw);
                const entt::entity target = activeWorld().lookup(id);
                if (target == entt::null) {
                    return;
                }
                const bool enabled =
                    activeWorld().registry().try_get<hbn::Disabled>(target) != nullptr;
                const std::vector<std::byte> before = captureScene();
                std::string enableError;
                if (!entityOps.setEnabled(id, enabled, &enableError)) {
                    ui.setText("inspector-message", enableError);
                    return;
                }
                (void)pushSceneSnapshot(before);
                panelsDirty = true;
                ui.setText("inspector-message", enabled ? "entity enabled" : "entity disabled");
                return;
            }
            constexpr std::string_view togglePrefix = "hierarchy-toggle-";
            if (elementId.starts_with(togglePrefix)) {
                const std::string_view value(elementId.data() + togglePrefix.size(),
                                             elementId.size() - togglePrefix.size());
                std::uint64_t raw = 0;
                const auto [end, error] =
                    std::from_chars(value.data(), value.data() + value.size(), raw);
                if (error == std::errc{} && end == value.data() + value.size()) {
                    (void)hierarchy.toggleExpanded(hbn::PersistentId(raw));
                    panelsDirty = true;
                }
                return;
            }
            constexpr std::string_view prefix = "hierarchy-";
            if (!elementId.starts_with(prefix)) {
                return;
            }
            const std::string_view value(elementId.data() + prefix.size(),
                                         elementId.size() - prefix.size());
            std::uint64_t raw = 0;
            const auto [end, error] =
                std::from_chars(value.data(), value.data() + value.size(), raw);
            if (error != std::errc{} || end != value.data() + value.size()) {
                return;
            }
            const hbn::PersistentId id(raw);
            const bool changed =
                multiSelectEnabled ? hierarchy.toggleSelect(id) : hierarchy.select(id);
            if (changed) {
                panelsDirty = true;
                ui.setText("inspector-message", "");
            }
        })) {
        std::fprintf(stderr, "editor hierarchy click handler failed\n");
    }
    if (!ui.onClick("apply-transform", [&]() {
            hbn::editor::EditorTransform transform;
            const auto readField = [&](std::string_view field, float& value) {
                return parseFloat(ui.value(field), value);
            };
            hbn::Vec3 rotation{};
            if (!readField("position-x", transform.position.x) ||
                !readField("position-y", transform.position.y) ||
                !readField("position-z", transform.position.z) ||
                !readField("rotation-x", rotation.x) || !readField("rotation-y", rotation.y) ||
                !readField("rotation-z", rotation.z) || !readField("scale-x", transform.scale.x) ||
                !readField("scale-y", transform.scale.y) ||
                !readField("scale-z", transform.scale.z)) {
                ui.setText("inspector-message", "invalid numeric field");
                return;
            }
            transform.rotation = hbn::editor::eulerDegreesToQuaternion(rotation);
            const hbn::PersistentId target = hierarchy.selected();
            hbn::editor::EditorTransform previous;
            if (!inspector.read(target, previous)) {
                ui.setText("inspector-message", "entity has no LocalTransform");
                return;
            }
            const std::vector<std::byte> before = captureScene();
            std::string applyError;
            if (!inspector.apply(target, transform, &applyError)) {
                ui.setText("inspector-message", applyError);
                return;
            }
            if (!pushSceneSnapshot(before)) {
                history.push(
                    hbn::editor::EditorCommand{[&inspector, target, previous]() {
                                                   std::string error;
                                                   (void)inspector.apply(target, previous, &error);
                                               },
                                               [&inspector, target, transform]() {
                                                   std::string error;
                                                   (void)inspector.apply(target, transform, &error);
                                               }});
            }
            ui.setText("inspector-message", "transform applied");
            ui.setText("status", "transform applied");
            panelsDirty = true;
        })) {
        std::fprintf(stderr, "editor transform handler failed\n");
    }
    if (!ui.onClick("apply-csharp-transform", [&]() {
            ui.setValue("position-x", ui.value("csharp-position-x"));
            ui.setValue("position-y", ui.value("csharp-position-y"));
            ui.setValue("position-z", ui.value("csharp-position-z"));
            ui.setValue("rotation-x", ui.value("csharp-rotation-x"));
            ui.setValue("rotation-y", ui.value("csharp-rotation-y"));
            ui.setValue("rotation-z", ui.value("csharp-rotation-z"));
            ui.setValue("scale-x", ui.value("csharp-scale-x"));
            ui.setValue("scale-y", ui.value("csharp-scale-y"));
            ui.setValue("scale-z", ui.value("csharp-scale-z"));
            if (!ui.invoke("apply-transform")) {
                ui.setText("inspector-message", "C# transform action unavailable");
            }
        })) {
        std::fprintf(stderr, "editor C# transform handler failed\n");
    }
    if (!ui.onClick("apply-csharp-mesh-renderer", [&]() {
            ui.setValue("mesh-guid", ui.value("csharp-mesh-guid"));
            ui.setValue("mesh-materials", ui.value("csharp-mesh-materials"));
            ui.setValue("mesh-submesh-materials", ui.value("csharp-mesh-submesh-materials"));
            ui.setValue("mesh-cast-shadows", ui.value("csharp-mesh-cast-shadows"));
            ui.setValue("mesh-receive-shadows", ui.value("csharp-mesh-receive-shadows"));
            ui.setValue("mesh-sorting-layer", ui.value("csharp-mesh-sorting-layer"));
            ui.setValue("mesh-sorting-order", ui.value("csharp-mesh-sorting-order"));
            ui.setValue("mesh-light-layer", ui.value("csharp-mesh-light-layer"));
            if (!ui.invoke("apply-mesh-renderer")) {
                ui.setText("inspector-message", "C# MeshRenderer action unavailable");
            }
        })) {
        std::fprintf(stderr, "editor C# MeshRenderer handler failed\n");
    }
    if (!ui.onClick("apply-csharp-sprite-renderer", [&]() {
            ui.setValue("sprite-guid", ui.value("csharp-sprite-guid"));
            ui.setValue("sprite-color-r", ui.value("csharp-sprite-color-r"));
            ui.setValue("sprite-color-g", ui.value("csharp-sprite-color-g"));
            ui.setValue("sprite-color-b", ui.value("csharp-sprite-color-b"));
            ui.setValue("sprite-color-a", ui.value("csharp-sprite-color-a"));
            ui.setValue("sprite-flip-x", ui.value("csharp-sprite-flip-x"));
            ui.setValue("sprite-flip-y", ui.value("csharp-sprite-flip-y"));
            ui.setValue("sprite-alpha-clip", ui.value("csharp-sprite-alpha-clip"));
            ui.setValue("sprite-alpha-cutoff", ui.value("csharp-sprite-alpha-cutoff"));
            ui.setValue("sprite-mask-interaction", ui.value("csharp-sprite-mask-interaction"));
            ui.setValue("sprite-sorting-layer", ui.value("csharp-sprite-sorting-layer"));
            ui.setValue("sprite-sorting-order", ui.value("csharp-sprite-sorting-order"));
            ui.setValue("sprite-renderer-priority", ui.value("csharp-sprite-renderer-priority"));
            ui.setValue("sprite-light-layer", ui.value("csharp-sprite-light-layer"));
            ui.setValue("sprite-cast-shadows", ui.value("csharp-sprite-cast-shadows"));
            ui.setValue("sprite-receive-shadows", ui.value("csharp-sprite-receive-shadows"));
            ui.setValue("sprite-size-x", ui.value("csharp-sprite-size-x"));
            ui.setValue("sprite-size-y", ui.value("csharp-sprite-size-y"));
            ui.setValue("sprite-draw-mode", ui.value("csharp-sprite-draw-mode"));
            ui.setValue("sprite-tile-mode", ui.value("csharp-sprite-tile-mode"));
            ui.setValue("sprite-sort-point", ui.value("csharp-sprite-sort-point"));
            if (!ui.invoke("apply-sprite-renderer")) {
                ui.setText("inspector-message", "C# SpriteRenderer action unavailable");
            }
        })) {
        std::fprintf(stderr, "editor C# SpriteRenderer handler failed\n");
    }
    if (!ui.onClick("apply-csharp-sprite-mask", [&]() {
            ui.setValue("sprite-mask-guid", ui.value("csharp-sprite-mask-sprite"));
            ui.setValue("sprite-mask-cutoff", ui.value("csharp-sprite-mask-cutoff"));
            ui.setValue("sprite-mask-front", ui.value("csharp-sprite-mask-front"));
            ui.setValue("sprite-mask-back", ui.value("csharp-sprite-mask-back"));
            ui.setValue("sprite-mask-enabled", ui.value("csharp-sprite-mask-enabled"));
            if (!ui.invoke("apply-sprite-mask")) {
                ui.setText("inspector-message", "C# sprite mask action unavailable");
            }
        })) {
        std::fprintf(stderr, "editor C# sprite mask handler failed\n");
    }

    if (!ui.onClick("csharp-mesh-material-from-asset", [&]() {
            const auto asset = assetBrowser.selected();
            if (!asset.has_value() || asset->type != "MaterialAsset") {
                ui.setText("inspector-message",
                           "select a MaterialAsset in the asset browser first");
                return;
            }
            std::vector<hbn::asset::AssetGuid> materials;
            if (!parseAssetGuidList(ui.value("csharp-mesh-materials"), materials)) {
                ui.setText("inspector-message", "current C# material list is invalid");
                return;
            }
            if (std::find(materials.begin(), materials.end(), asset->guid) == materials.end()) {
                materials.push_back(asset->guid);
            }
            ui.setValue("csharp-mesh-materials", assetGuidListText(materials));
            ui.setText("inspector-message", "C# material list updated from selected asset");
        })) {
        std::fprintf(stderr, "editor C# mesh-material-from-asset handler failed\n");
    }
    if (!ui.onClick("apply-csharp-camera", [&]() {
            ui.setValue("camera-present", "1");
            ui.setValue("camera-projection",
                        ui.value("csharp-camera-projection") == "Orthographic" ? "1" : "0");
            ui.setValue("camera-yfov", ui.value("csharp-camera-yfov"));
            ui.setValue("camera-near", ui.value("csharp-camera-near"));
            ui.setValue("camera-far", ui.value("csharp-camera-far"));
            ui.setValue("camera-xmag", ui.value("csharp-camera-xmag"));
            ui.setValue("camera-ymag", ui.value("csharp-camera-ymag"));
            ui.setValue("camera-priority", ui.value("csharp-camera-priority"));
            ui.setValue("camera-culling-mask", ui.value("csharp-camera-culling-mask"));
            ui.setValue("camera-clear-r", ui.value("csharp-camera-clear-r"));
            ui.setValue("camera-clear-g", ui.value("csharp-camera-clear-g"));
            ui.setValue("camera-clear-b", ui.value("csharp-camera-clear-b"));
            ui.setValue("camera-clear-a", ui.value("csharp-camera-clear-a"));
            if (!ui.invoke("apply-camera")) {
                ui.setText("inspector-message", "C# camera action unavailable");
            }
        })) {
        std::fprintf(stderr, "editor C# camera handler failed\n");
    }
    if (!ui.onClick("apply-csharp-light", [&]() {
            const std::string type = ui.value("csharp-light-type");
            const int lightType = type == "Directional" ? 0
                                  : type == "Spot"      ? 2
                                  : type == "Area"      ? 3
                                                        : 1;
            ui.setValue("light-present", "1");
            ui.setValue("light-type", std::to_string(lightType));
            ui.setValue("light-color-r", ui.value("csharp-light-color-r"));
            ui.setValue("light-color-g", ui.value("csharp-light-color-g"));
            ui.setValue("light-color-b", ui.value("csharp-light-color-b"));
            ui.setValue("light-intensity", ui.value("csharp-light-intensity"));
            ui.setValue("light-range", ui.value("csharp-light-range"));
            ui.setValue("light-inner-cone", ui.value("csharp-light-inner-cone"));
            ui.setValue("light-outer-cone", ui.value("csharp-light-outer-cone"));
            ui.setValue("light-cast-shadows", ui.value("csharp-light-cast-shadows"));
            ui.setValue("light-layer-mask", ui.value("csharp-light-layer-mask"));
            if (!ui.invoke("apply-light")) {
                ui.setText("inspector-message", "C# light action unavailable");
            }
        })) {
        std::fprintf(stderr, "editor C# light handler failed\n");
    }
    if (!ui.onClick("apply-csharp-audio-source", [&]() {
            const std::string busName = ui.value("csharp-audio-bus");
            const int bus = busName == "Master"  ? 0
                            : busName == "Music" ? 1
                            : busName == "Voice" ? 3
                                                 : 2;
            const int rolloff = ui.value("csharp-audio-rolloff") == "Linear" ? 1 : 0;
            ui.setValue("audio-present", "1");
            ui.setValue("audio-clip", ui.value("csharp-audio-clip"));
            ui.setValue("audio-bus", std::to_string(bus));
            ui.setValue("audio-priority", ui.value("csharp-audio-priority"));
            ui.setValue("audio-volume", ui.value("csharp-audio-volume"));
            ui.setValue("audio-pitch", ui.value("csharp-audio-pitch"));
            ui.setValue("audio-loop", ui.value("csharp-audio-loop"));
            ui.setValue("audio-play-on-awake", ui.value("csharp-audio-play-on-awake"));
            ui.setValue("audio-spatial", ui.value("csharp-audio-spatial"));
            ui.setValue("audio-min-distance", ui.value("csharp-audio-min-distance"));
            ui.setValue("audio-max-distance", ui.value("csharp-audio-max-distance"));
            ui.setValue("audio-rolloff", std::to_string(rolloff));
            if (!ui.invoke("apply-audio-source")) {
                ui.setText("inspector-message", "C# audio action unavailable");
            }
        })) {
        std::fprintf(stderr, "editor C# audio source handler failed\n");
    }
    if (!ui.onClick("apply-csharp-audio-listener", [&]() {
            ui.setValue("listener-present", "1");
            ui.setValue("listener-enabled", ui.value("csharp-listener-enabled"));
            if (!ui.invoke("apply-audio-listener")) {
                ui.setText("inspector-message", "C# audio listener action unavailable");
            }
        })) {
        std::fprintf(stderr, "editor C# audio listener handler failed\n");
    }
    if (!ui.onClick("apply-csharp-audio-reverb", [&]() {
            const std::string presetName = ui.value("csharp-reverb-preset");
            const int preset = presetName == "Off"       ? 0
                               : presetName == "Room"    ? 2
                               : presetName == "Hall"    ? 3
                               : presetName == "Cave"    ? 4
                               : presetName == "Outdoor" ? 5
                                                         : 1;
            ui.setValue("reverb-present", "1");
            ui.setValue("reverb-enabled", ui.value("csharp-reverb-enabled"));
            ui.setValue("reverb-preset", std::to_string(preset));
            ui.setValue("reverb-priority", ui.value("csharp-reverb-priority"));
            ui.setValue("reverb-transition", ui.value("csharp-reverb-transition"));
            ui.setValue("reverb-extents-x", ui.value("csharp-reverb-extent-x"));
            ui.setValue("reverb-extents-y", ui.value("csharp-reverb-extent-y"));
            ui.setValue("reverb-extents-z", ui.value("csharp-reverb-extent-z"));
            if (!ui.invoke("apply-audio-reverb")) {
                ui.setText("inspector-message", "C# audio reverb action unavailable");
            }
        })) {
        std::fprintf(stderr, "editor C# audio reverb handler failed\n");
    }
    if (!ui.onClick("apply-csharp-video-player", [&]() {
            const int renderMode = ui.value("csharp-video-render-mode") == "Fullscreen" ? 0 : 1;
            const std::string aspectName = ui.value("csharp-video-aspect-mode");
            const int aspectMode = aspectName == "Cover" ? 1 : aspectName == "Stretch" ? 2 : 0;
            ui.setValue("video-present", "1");
            ui.setValue("video-asset-path", ui.value("csharp-video-asset-path"));
            ui.setValue("video-subtitle-path", ui.value("csharp-video-subtitle-path"));
            ui.setValue("video-clip", ui.value("csharp-video-clip"));
            ui.setValue("video-awake", ui.value("csharp-video-awake"));
            ui.setValue("video-paused", ui.value("csharp-video-paused"));
            ui.setValue("video-loop", ui.value("csharp-video-loop"));
            ui.setValue("video-muted", ui.value("csharp-video-muted"));
            ui.setValue("video-mute-embedded", ui.value("csharp-video-mute-embedded"));
            ui.setValue("video-subtitles", ui.value("csharp-video-subtitles"));
            ui.setValue("video-volume", ui.value("csharp-video-volume"));
            ui.setValue("video-speed", ui.value("csharp-video-speed"));
            ui.setValue("video-render-mode", std::to_string(renderMode));
            ui.setValue("video-aspect-mode", std::to_string(aspectMode));
            ui.setValue("video-surface-x", ui.value("csharp-video-surface-x"));
            ui.setValue("video-surface-y", ui.value("csharp-video-surface-y"));
            ui.setValue("video-double-sided", ui.value("csharp-video-double-sided"));
            ui.setValue("video-post-process", ui.value("csharp-video-post-process"));
            ui.setValue("video-sort-layer", ui.value("csharp-video-sort-layer"));
            ui.setValue("video-sort-order", ui.value("csharp-video-sort-order"));
            ui.setValue("video-render-priority", ui.value("csharp-video-render-priority"));
            if (!ui.invoke("apply-video-player")) {
                ui.setText("inspector-message", "C# video player action unavailable");
            }
        })) {
        std::fprintf(stderr, "editor C# video player handler failed\n");
    }
    if (!ui.onClick("apply-csharp-decal", [&]() {
            ui.setValue("decal-present", "1");
            ui.setValue("decal-enabled", ui.value("csharp-decal-enabled"));
            ui.setValue("decal-albedo", ui.value("csharp-decal-albedo"));
            ui.setValue("decal-position-x", ui.value("csharp-decal-position-x"));
            ui.setValue("decal-position-y", ui.value("csharp-decal-position-y"));
            ui.setValue("decal-position-z", ui.value("csharp-decal-position-z"));
            ui.setValue("decal-rotation-x", ui.value("csharp-decal-rotation-x"));
            ui.setValue("decal-rotation-y", ui.value("csharp-decal-rotation-y"));
            ui.setValue("decal-rotation-z", ui.value("csharp-decal-rotation-z"));
            ui.setValue("decal-size-x", ui.value("csharp-decal-size-x"));
            ui.setValue("decal-size-y", ui.value("csharp-decal-size-y"));
            ui.setValue("decal-size-z", ui.value("csharp-decal-size-z"));
            ui.setValue("decal-color-r", ui.value("csharp-decal-color-r"));
            ui.setValue("decal-color-g", ui.value("csharp-decal-color-g"));
            ui.setValue("decal-color-b", ui.value("csharp-decal-color-b"));
            ui.setValue("decal-color-a", ui.value("csharp-decal-color-a"));
            ui.setValue("decal-opacity", ui.value("csharp-decal-opacity"));
            ui.setValue("decal-layer-mask", ui.value("csharp-decal-layer-mask"));
            ui.setValue("decal-channel-mask", ui.value("csharp-decal-channel-mask"));
            if (!ui.invoke("apply-decal")) {
                ui.setText("inspector-message", "C# decal action unavailable");
            }
        })) {
        std::fprintf(stderr, "editor C# decal handler failed\n");
    }
    if (!ui.onClick("apply-csharp-reflection-probe", [&]() {
            ui.setValue("probe-present", "1");
            ui.setValue("probe-enabled", ui.value("csharp-probe-enabled"));
            ui.setValue("probe-image", ui.value("csharp-probe-image"));
            ui.setValue("probe-position-x", ui.value("csharp-probe-position-x"));
            ui.setValue("probe-position-y", ui.value("csharp-probe-position-y"));
            ui.setValue("probe-position-z", ui.value("csharp-probe-position-z"));
            ui.setValue("probe-rotation-x", ui.value("csharp-probe-rotation-x"));
            ui.setValue("probe-rotation-y", ui.value("csharp-probe-rotation-y"));
            ui.setValue("probe-rotation-z", ui.value("csharp-probe-rotation-z"));
            ui.setValue("probe-extents-x", ui.value("csharp-probe-extent-x"));
            ui.setValue("probe-extents-y", ui.value("csharp-probe-extent-y"));
            ui.setValue("probe-extents-z", ui.value("csharp-probe-extent-z"));
            ui.setValue("probe-blend", ui.value("csharp-probe-blend"));
            ui.setValue("probe-intensity", ui.value("csharp-probe-intensity"));
            if (!ui.invoke("apply-reflection-probe")) {
                ui.setText("inspector-message", "C# reflection probe action unavailable");
            }
        })) {
        std::fprintf(stderr, "editor C# reflection probe handler failed\n");
    }
    if (!ui.onClick("apply-csharp-local-fog", [&]() {
            const int shape = ui.value("csharp-fog-shape") == "Sphere" ? 1 : 0;
            const int falloff = ui.value("csharp-fog-falloff") == "Exponential" ? 1 : 0;
            ui.setValue("fog-present", "1");
            ui.setValue("fog-enabled", ui.value("csharp-fog-enabled"));
            ui.setValue("fog-shape", std::to_string(shape));
            ui.setValue("fog-falloff", std::to_string(falloff));
            ui.setValue("fog-center-x", ui.value("csharp-fog-center-x"));
            ui.setValue("fog-center-y", ui.value("csharp-fog-center-y"));
            ui.setValue("fog-center-z", ui.value("csharp-fog-center-z"));
            ui.setValue("fog-rotation-x", ui.value("csharp-fog-rotation-x"));
            ui.setValue("fog-rotation-y", ui.value("csharp-fog-rotation-y"));
            ui.setValue("fog-rotation-z", ui.value("csharp-fog-rotation-z"));
            ui.setValue("fog-size-x", ui.value("csharp-fog-size-x"));
            ui.setValue("fog-size-y", ui.value("csharp-fog-size-y"));
            ui.setValue("fog-size-z", ui.value("csharp-fog-size-z"));
            ui.setValue("fog-albedo-r", ui.value("csharp-fog-albedo-r"));
            ui.setValue("fog-albedo-g", ui.value("csharp-fog-albedo-g"));
            ui.setValue("fog-albedo-b", ui.value("csharp-fog-albedo-b"));
            ui.setValue("fog-mean-free-path", ui.value("csharp-fog-mean-free-path"));
            ui.setValue("fog-anisotropy", ui.value("csharp-fog-anisotropy"));
            ui.setValue("fog-fade-start", ui.value("csharp-fog-fade-start"));
            ui.setValue("fog-fade-end", ui.value("csharp-fog-fade-end"));
            ui.setValue("fog-mask", ui.value("csharp-fog-mask"));
            ui.setValue("fog-mask-intensity", ui.value("csharp-fog-mask-intensity"));
            if (!ui.invoke("apply-local-fog")) {
                ui.setText("inspector-message", "C# local fog action unavailable");
            }
        })) {
        std::fprintf(stderr, "editor C# local fog handler failed\n");
    }
    if (!ui.onClick("apply-csharp-morph", [&]() {
            ui.setValue("morph-present", "1");
            ui.setValue("morph-weights", ui.value("csharp-morph-weights"));
            if (!ui.invoke("apply-morph")) {
                ui.setText("inspector-message", "C# morph action unavailable");
            }
        })) {
        std::fprintf(stderr, "editor C# morph handler failed\n");
    }
    if (!ui.onClick("apply-csharp-animation", [&]() {
            const std::string fadeName = ui.value("csharp-animation-fade-mode");
            const int fadeMode = fadeName == "Fixed Duration"          ? 1
                                 : fadeName == "From Start"            ? 2
                                 : fadeName == "Normalized Speed"      ? 3
                                 : fadeName == "Normalized Duration"   ? 4
                                 : fadeName == "Normalized From Start" ? 5
                                                                       : 0;
            const std::string sequenceName = ui.value("csharp-animation-sequence-mode");
            const int sequenceMode = sequenceName == "Once" ? 1 : sequenceName == "Loop" ? 2 : 0;
            ui.setValue("animation-present", "1");
            ui.setValue("animation-playing", ui.value("csharp-animation-playing"));
            ui.setValue("animation-root-motion", ui.value("csharp-animation-root-motion"));
            ui.setValue("animation-clip-index", ui.value("csharp-animation-clip-index"));
            ui.setValue("animation-speed", ui.value("csharp-animation-speed"));
            ui.setValue("animation-time", ui.value("csharp-animation-time"));
            ui.setValue("animation-fade-duration", ui.value("csharp-animation-fade-duration"));
            ui.setValue("animation-fade-mode", std::to_string(fadeMode));
            ui.setValue("animation-sequence-mode", std::to_string(sequenceMode));
            if (!ui.invoke("apply-animation")) {
                ui.setText("inspector-message", "C# animation action unavailable");
            }
        })) {
        std::fprintf(stderr, "editor C# animation handler failed\n");
    }
    if (!ui.onClick("apply-csharp-blend-tree", [&]() {
            const std::string modeName = ui.value("csharp-blend-tree-mode");
            const int mode = modeName == "Directional 2D" ? 1 : modeName == "Cartesian 2D" ? 2 : 0;
            ui.setValue("blend-tree-present", "1");
            ui.setValue("blend-tree-enabled", ui.value("csharp-blend-tree-enabled"));
            ui.setValue("blend-tree-sync", ui.value("csharp-blend-tree-sync"));
            ui.setValue("blend-tree-mode", std::to_string(mode));
            ui.setValue("blend-tree-param-x", ui.value("csharp-blend-tree-param-x"));
            ui.setValue("blend-tree-param-y", ui.value("csharp-blend-tree-param-y"));
            ui.setValue("blend-tree-samples", ui.value("csharp-blend-tree-samples"));
            if (!ui.invoke("apply-blend-tree")) {
                ui.setText("inspector-message", "C# blend tree action unavailable");
            }
        })) {
        std::fprintf(stderr, "editor C# blend tree handler failed\n");
    }
    if (!ui.onClick("apply-csharp-animation-ik", [&]() {
            ui.setValue("ik-rig-present", ui.value("csharp-ik-rig-present"));
            ui.setValue("ik-rig-bones", ui.value("csharp-ik-rig-bones"));
            ui.setValue("ik-foot-present", ui.value("csharp-ik-foot-present"));
            ui.setValue("ik-foot-enabled", ui.value("csharp-ik-foot-enabled"));
            ui.setValue("ik-foot-ground", ui.value("csharp-ik-foot-ground"));
            ui.setValue("ik-foot-left", ui.value("csharp-ik-foot-left"));
            ui.setValue("ik-foot-right", ui.value("csharp-ik-foot-right"));
            ui.setValue("ik-foot-mask", ui.value("csharp-ik-foot-mask"));
            ui.setValue("ik-foot-step", ui.value("csharp-ik-foot-step"));
            ui.setValue("ik-foot-offset", ui.value("csharp-ik-foot-offset"));
            ui.setValue("ik-foot-hip", ui.value("csharp-ik-foot-hip"));
            ui.setValue("ik-foot-weight", ui.value("csharp-ik-foot-weight"));
            ui.setValue("ik-hand-present", ui.value("csharp-ik-hand-present"));
            ui.setValue("ik-hand-enabled", ui.value("csharp-ik-hand-enabled"));
            ui.setValue("ik-hand-left", ui.value("csharp-ik-hand-left"));
            ui.setValue("ik-hand-right", ui.value("csharp-ik-hand-right"));
            ui.setValue("ik-hand-weight", ui.value("csharp-ik-hand-weight"));
            ui.setValue("ik-lookat-present", ui.value("csharp-ik-lookat-present"));
            ui.setValue("ik-lookat-enabled", ui.value("csharp-ik-lookat-enabled"));
            ui.setValue("ik-lookat-target", ui.value("csharp-ik-lookat-target"));
            ui.setValue("ik-lookat-body", ui.value("csharp-ik-lookat-body"));
            ui.setValue("ik-lookat-head", ui.value("csharp-ik-lookat-head"));
            ui.setValue("ik-lookat-eyes", ui.value("csharp-ik-lookat-eyes"));
            ui.setValue("ik-lookat-clamp", ui.value("csharp-ik-lookat-clamp"));
            ui.setValue("ik-lookat-yaw", ui.value("csharp-ik-lookat-yaw"));
            ui.setValue("ik-lookat-pitch", ui.value("csharp-ik-lookat-pitch"));
            if (!ui.invoke("apply-animation-ik")) {
                ui.setText("inspector-message", "C# animation IK action unavailable");
            }
        })) {
        std::fprintf(stderr, "editor C# animation IK handler failed\n");
    }
    if (!ui.onClick("apply-csharp-animation-lod", [&]() {
            ui.setValue("lod-present", "1");
            ui.setValue("lod-enabled", ui.value("csharp-lod-enabled"));
            ui.setValue("lod-full", ui.value("csharp-lod-full"));
            ui.setValue("lod-half", ui.value("csharp-lod-half"));
            ui.setValue("lod-low", ui.value("csharp-lod-low"));
            ui.setValue("lod-cull", ui.value("csharp-lod-cull"));
            ui.setValue("lod-stride", ui.value("csharp-lod-stride"));
            if (!ui.invoke("apply-animation-lod")) {
                ui.setText("inspector-message", "C# animation LOD action unavailable");
            }
        })) {
        std::fprintf(stderr, "editor C# animation LOD handler failed\n");
    }
    if (!ui.onClick("apply-csharp-rigidbody", [&]() {
            const std::string motion = ui.value("csharp-rb-motion-type");
            const int motionType = motion == "Static" ? 0 : motion == "Kinematic" ? 1 : 2;
            const std::string interpolation = ui.value("csharp-rb-interpolation");
            const int interpolationType = interpolation == "Interpolate"   ? 1
                                          : interpolation == "Extrapolate" ? 2
                                                                           : 0;
            ui.setValue("rb-present", "1");
            ui.setValue("rb-motion-type", std::to_string(motionType));
            ui.setValue("rb-interpolation", std::to_string(interpolationType));
            ui.setValue("rb-mass", ui.value("csharp-rb-mass"));
            ui.setValue("rb-drag", ui.value("csharp-rb-drag"));
            ui.setValue("rb-angular-drag", ui.value("csharp-rb-angular-drag"));
            ui.setValue("rb-gravity", ui.value("csharp-rb-gravity"));
            ui.setValue("rb-constraints", ui.value("csharp-rb-constraints"));
            if (!ui.invoke("apply-rigidbody")) {
                ui.setText("inspector-message", "C# rigidbody action unavailable");
            }
        })) {
        std::fprintf(stderr, "editor C# rigidbody handler failed\n");
    }
    if (!ui.onClick("apply-csharp-collider", [&]() {
            const std::string shapeName = ui.value("csharp-collider-shape");
            const int shape = shapeName == "Sphere"       ? 1
                              : shapeName == "Capsule"    ? 2
                              : shapeName == "Mesh"       ? 3
                              : shapeName == "ConvexHull" ? 4
                                                          : 0;
            ui.setValue("collider-present", "1");
            ui.setValue("collider-shape", std::to_string(shape));
            ui.setValue("collider-size-x", ui.value("csharp-collider-size-x"));
            ui.setValue("collider-size-y", ui.value("csharp-collider-size-y"));
            ui.setValue("collider-size-z", ui.value("csharp-collider-size-z"));
            ui.setValue("collider-center-x", ui.value("csharp-collider-center-x"));
            ui.setValue("collider-center-y", ui.value("csharp-collider-center-y"));
            ui.setValue("collider-center-z", ui.value("csharp-collider-center-z"));
            ui.setValue("collider-trigger", ui.value("csharp-collider-trigger"));
            ui.setValue("collider-double-sided", ui.value("csharp-collider-double-sided"));
            ui.setValue("collider-friction", ui.value("csharp-collider-friction"));
            ui.setValue("collider-restitution", ui.value("csharp-collider-restitution"));
            ui.setValue("collider-layer", ui.value("csharp-collider-layer"));
            ui.setValue("collider-mask", ui.value("csharp-collider-mask"));
            if (!ui.invoke("apply-collider")) {
                ui.setText("inspector-message", "C# collider action unavailable");
            }
        })) {
        std::fprintf(stderr, "editor C# collider handler failed\n");
    }
    if (!ui.onClick("apply-csharp-compound", [&]() {
            ui.setValue("compound-present", "1");
            ui.setValue("compound-trigger", ui.value("csharp-compound-trigger"));
            ui.setValue("compound-friction", ui.value("csharp-compound-friction"));
            ui.setValue("compound-restitution", ui.value("csharp-compound-restitution"));
            ui.setValue("compound-layer", ui.value("csharp-compound-layer"));
            ui.setValue("compound-mask", ui.value("csharp-compound-mask"));
            ui.setValue("compound-parts", ui.value("csharp-compound-parts"));
            if (!ui.invoke("apply-compound")) {
                ui.setText("inspector-message", "C# compound collider action unavailable");
            }
        })) {
        std::fprintf(stderr, "editor C# compound collider handler failed\n");
    }
    if (!ui.onClick("apply-csharp-joint", [&]() {
            const std::string kindName = ui.value("csharp-joint-kind");
            const int kind = kindName == "Hinge" ? 1 : kindName == "Distance" ? 2 : 0;
            ui.setValue("joint-present", "1");
            ui.setValue("joint-connected", ui.value("csharp-joint-connected"));
            ui.setValue("joint-kind", std::to_string(kind));
            ui.setValue("joint-anchor-a-x", ui.value("csharp-joint-anchor-a-x"));
            ui.setValue("joint-anchor-a-y", ui.value("csharp-joint-anchor-a-y"));
            ui.setValue("joint-anchor-a-z", ui.value("csharp-joint-anchor-a-z"));
            ui.setValue("joint-anchor-b-x", ui.value("csharp-joint-anchor-b-x"));
            ui.setValue("joint-anchor-b-y", ui.value("csharp-joint-anchor-b-y"));
            ui.setValue("joint-anchor-b-z", ui.value("csharp-joint-anchor-b-z"));
            ui.setValue("joint-axis-x", ui.value("csharp-joint-axis-x"));
            ui.setValue("joint-axis-y", ui.value("csharp-joint-axis-y"));
            ui.setValue("joint-axis-z", ui.value("csharp-joint-axis-z"));
            ui.setValue("joint-min-distance", ui.value("csharp-joint-min-distance"));
            ui.setValue("joint-max-distance", ui.value("csharp-joint-max-distance"));
            ui.setValue("joint-min-angle", ui.value("csharp-joint-min-angle"));
            ui.setValue("joint-max-angle", ui.value("csharp-joint-max-angle"));
            if (!ui.invoke("apply-joint")) {
                ui.setText("inspector-message", "C# joint action unavailable");
            }
        })) {
        std::fprintf(stderr, "editor C# joint handler failed\n");
    }
    if (!ui.onClick("apply-csharp-character-controller", [&]() {
            ui.setValue("character-present", "1");
            ui.setValue("character-radius", ui.value("csharp-character-radius"));
            ui.setValue("character-height", ui.value("csharp-character-height"));
            ui.setValue("character-mass", ui.value("csharp-character-mass"));
            ui.setValue("character-max-strength", ui.value("csharp-character-max-strength"));
            ui.setValue("character-max-slope", ui.value("csharp-character-max-slope"));
            ui.setValue("character-mask", ui.value("csharp-character-mask"));
            ui.setValue("character-gravity", ui.value("csharp-character-gravity"));
            if (!ui.invoke("apply-character-controller")) {
                ui.setText("inspector-message", "C# character controller action unavailable");
            }
        })) {
        std::fprintf(stderr, "editor C# character controller handler failed\n");
    }
    if (!ui.onClick("apply-csharp-navagent", [&]() {
            const std::string avoidanceName = ui.value("csharp-nav-agent-avoidance");
            const int avoidance = avoidanceName == "None" ? 0 : avoidanceName == "Crowd" ? 2 : 1;
            ui.setValue("navagent-present", "1");
            ui.setValue("navagent-type", ui.value("csharp-nav-agent-type"));
            ui.setValue("navagent-radius", ui.value("csharp-nav-agent-radius"));
            ui.setValue("navagent-height", ui.value("csharp-nav-agent-height"));
            ui.setValue("navagent-speed", ui.value("csharp-nav-agent-speed"));
            ui.setValue("navagent-stopping", ui.value("csharp-nav-agent-stopping"));
            ui.setValue("navagent-avoidance", std::to_string(avoidance));
            ui.setValue("navagent-area-mask", ui.value("csharp-nav-agent-area-mask"));
            ui.setValue("navagent-enabled", ui.value("csharp-nav-agent-enabled"));
            if (!ui.invoke("apply-navagent")) {
                ui.setText("inspector-message", "C# nav agent action unavailable");
            }
        })) {
        std::fprintf(stderr, "editor C# nav agent handler failed\n");
    }
    if (!ui.onClick("apply-csharp-navvolume", [&]() {
            const std::string sourceName = ui.value("csharp-nav-volume-source");
            const int source = sourceName == "Render" ? 0 : sourceName == "Collision" ? 1 : 2;
            ui.setValue("navvolume-present", "1");
            ui.setValue("navvolume-center-x", ui.value("csharp-nav-volume-center-x"));
            ui.setValue("navvolume-center-y", ui.value("csharp-nav-volume-center-y"));
            ui.setValue("navvolume-center-z", ui.value("csharp-nav-volume-center-z"));
            ui.setValue("navvolume-extent-x", ui.value("csharp-nav-volume-extent-x"));
            ui.setValue("navvolume-extent-y", ui.value("csharp-nav-volume-extent-y"));
            ui.setValue("navvolume-extent-z", ui.value("csharp-nav-volume-extent-z"));
            ui.setValue("navvolume-area", ui.value("csharp-nav-volume-area"));
            ui.setValue("navvolume-source", std::to_string(source));
            ui.setValue("navvolume-enabled", ui.value("csharp-nav-volume-enabled"));
            if (!ui.invoke("apply-navvolume")) {
                ui.setText("inspector-message", "C# navmesh volume action unavailable");
            }
        })) {
        std::fprintf(stderr, "editor C# navmesh volume handler failed\n");
    }
    if (!ui.onClick("apply-csharp-behavior-tree", [&]() {
            ui.setValue("bt-present", "1");
            ui.setValue("bt-enabled", ui.value("csharp-behavior-tree-enabled"));
            ui.setValue("bt-tick", ui.value("csharp-behavior-tree-tick"));
            if (!ui.invoke("apply-behavior-tree")) {
                ui.setText("inspector-message", "C# behavior tree action unavailable");
            }
        })) {
        std::fprintf(stderr, "editor C# behavior tree handler failed\n");
    }
    if (!ui.onClick("apply-csharp-wheeled-vehicle", [&]() {
            ui.setValue("vehicle-present", "1");
            ui.setValue("vehicle-chassis", ui.value("csharp-vehicle-chassis"));
            ui.setValue("vehicle-up-x", ui.value("csharp-vehicle-up-x"));
            ui.setValue("vehicle-up-y", ui.value("csharp-vehicle-up-y"));
            ui.setValue("vehicle-up-z", ui.value("csharp-vehicle-up-z"));
            ui.setValue("vehicle-forward-x", ui.value("csharp-vehicle-forward-x"));
            ui.setValue("vehicle-forward-y", ui.value("csharp-vehicle-forward-y"));
            ui.setValue("vehicle-forward-z", ui.value("csharp-vehicle-forward-z"));
            ui.setValue("vehicle-max-pitch", ui.value("csharp-vehicle-max-pitch"));
            ui.setValue("vehicle-max-torque", ui.value("csharp-vehicle-max-torque"));
            ui.setValue("vehicle-engine-idle", ui.value("csharp-vehicle-engine-idle"));
            ui.setValue("vehicle-engine-max", ui.value("csharp-vehicle-engine-max"));
            ui.setValue("vehicle-diff-split", ui.value("csharp-vehicle-diff-split"));
            ui.setValue("vehicle-arb-stiffness", ui.value("csharp-vehicle-arb-stiffness"));
            ui.setValue("vehicle-torque-curve", ui.value("csharp-vehicle-torque-curve"));
            ui.setValue("vehicle-wheels", ui.value("csharp-vehicle-wheels"));
            if (!ui.invoke("apply-wheeled-vehicle")) {
                ui.setText("inspector-message", "C# wheeled vehicle action unavailable");
            }
        })) {
        std::fprintf(stderr, "editor C# wheeled vehicle handler failed\n");
    }
    if (!ui.onClick("apply-csharp-ragdoll", [&]() {
            ui.setValue("ragdoll-present", "1");
            ui.setValue("ragdoll-active", ui.value("csharp-ragdoll-active"));
            ui.setValue("ragdoll-gravity", ui.value("csharp-ragdoll-gravity"));
            ui.setValue("ragdoll-layer", ui.value("csharp-ragdoll-layer"));
            ui.setValue("ragdoll-mask", ui.value("csharp-ragdoll-mask"));
            int boneCount = 0;
            if (!parseIntegerText(ui.value("csharp-ragdoll-bone-count"), boneCount) ||
                boneCount < 0 || boneCount > 1024) {
                ui.setText("inspector-message", "invalid C# ragdoll bone count");
                return;
            }
            std::vector<hbn::editor::EditorRagdollBoneSettings> bones;
            bones.reserve(static_cast<std::size_t>(boneCount));
            for (int index = 0; index < boneCount; ++index) {
                const std::string prefix = "csharp-ragdoll-bone-" + std::to_string(index);
                hbn::editor::EditorRagdollBoneSettings bone;
                if (!parseIntegerText(ui.value(prefix + "-entity"), bone.entity) ||
                    !parseIntegerText(ui.value(prefix + "-parent"), bone.parent) ||
                    !parseFloat(ui.value(prefix + "-anchor-x"), bone.anchor.x) ||
                    !parseFloat(ui.value(prefix + "-anchor-y"), bone.anchor.y) ||
                    !parseFloat(ui.value(prefix + "-anchor-z"), bone.anchor.z) ||
                    !parseFloat(ui.value(prefix + "-radius"), bone.radius) ||
                    !parseFloat(ui.value(prefix + "-half-height"), bone.halfHeight) ||
                    !parseFloat(ui.value(prefix + "-mass"), bone.mass)) {
                    ui.setText("inspector-message", "invalid C# ragdoll bone value");
                    return;
                }
                bones.push_back(bone);
            }
            ui.setValue("ragdoll-bones", formatRagdollBones(bones));
            if (!ui.invoke("apply-ragdoll")) {
                ui.setText("inspector-message", "C# ragdoll action unavailable");
            }
        })) {
        std::fprintf(stderr, "editor C# ragdoll handler failed\n");
    }
    if (!ui.onClick("csharp-vfx-from-asset", [&]() {
            const auto asset = assetBrowser.selected();
            if (!asset.has_value() || asset->type != "VfxEffectAsset") {
                ui.setText("inspector-message",
                           "select a VfxEffectAsset in the asset browser first");
                return;
            }
            ui.setValue("csharp-vfx-asset-path", asset->address);
            ui.setText("inspector-message", "C# VFX effect asset path updated");
        })) {
        std::fprintf(stderr, "editor C# vfx asset handler failed\n");
    }
    if (!ui.onClick("apply-csharp-vfx-emitter", [&]() {
            ui.setValue("vfx-present", "1");
            ui.setValue("vfx-name", ui.value("csharp-vfx-effect-name"));
            ui.setValue("vfx-asset", ui.value("csharp-vfx-asset-path"));
            ui.setValue("vfx-emission-rate", ui.value("csharp-vfx-emission-rate"));
            ui.setValue("vfx-lifetime", ui.value("csharp-vfx-lifetime"));
            ui.setValue("vfx-start-speed", ui.value("csharp-vfx-start-speed"));
            ui.setValue("vfx-gravity-x", ui.value("csharp-vfx-gravity-x"));
            ui.setValue("vfx-gravity-y", ui.value("csharp-vfx-gravity-y"));
            ui.setValue("vfx-gravity-z", ui.value("csharp-vfx-gravity-z"));
            ui.setValue("vfx-size", ui.value("csharp-vfx-size"));
            ui.setValue("vfx-duration", ui.value("csharp-vfx-duration"));
            ui.setValue("vfx-looping", ui.value("csharp-vfx-looping"));
            ui.setValue("vfx-max-particles", ui.value("csharp-vfx-max-particles"));
            ui.setValue("vfx-seed", ui.value("csharp-vfx-seed"));
            ui.setValue("vfx-color-r", ui.value("csharp-vfx-color-r"));
            ui.setValue("vfx-color-g", ui.value("csharp-vfx-color-g"));
            ui.setValue("vfx-color-b", ui.value("csharp-vfx-color-b"));
            ui.setValue("vfx-color-a", ui.value("csharp-vfx-color-a"));
            ui.setValue("vfx-color-start-r", ui.value("csharp-vfx-color-start-r"));
            ui.setValue("vfx-color-start-g", ui.value("csharp-vfx-color-start-g"));
            ui.setValue("vfx-color-start-b", ui.value("csharp-vfx-color-start-b"));
            ui.setValue("vfx-color-start-a", ui.value("csharp-vfx-color-start-a"));
            ui.setValue("vfx-color-end-r", ui.value("csharp-vfx-color-end-r"));
            ui.setValue("vfx-color-end-g", ui.value("csharp-vfx-color-end-g"));
            ui.setValue("vfx-color-end-b", ui.value("csharp-vfx-color-end-b"));
            ui.setValue("vfx-color-end-a", ui.value("csharp-vfx-color-end-a"));
            ui.setValue("vfx-size-start", ui.value("csharp-vfx-size-start"));
            ui.setValue("vfx-size-end", ui.value("csharp-vfx-size-end"));
            ui.setValue("vfx-alpha-start", ui.value("csharp-vfx-alpha-start"));
            ui.setValue("vfx-alpha-end", ui.value("csharp-vfx-alpha-end"));
            ui.setValue("vfx-emission-start", ui.value("csharp-vfx-emission-start"));
            ui.setValue("vfx-emission-end", ui.value("csharp-vfx-emission-end"));
            ui.setValue("vfx-soft", ui.value("csharp-vfx-soft"));
            ui.setValue("vfx-soft-distance", ui.value("csharp-vfx-soft-distance"));
            ui.setValue("vfx-unlit", ui.value("csharp-vfx-unlit"));
            ui.setValue("vfx-playing", ui.value("csharp-vfx-playing"));
            ui.setValue("vfx-play-on-awake", ui.value("csharp-vfx-play-on-awake"));
            ui.setValue("vfx-play-rate", ui.value("csharp-vfx-play-rate"));
            ui.setValue("vfx-gpu-effect-desc", ui.value("csharp-vfx-gpu-desc"));
            ui.setValue("vfx-sorting-layer", ui.value("csharp-vfx-sorting-layer"));
            ui.setValue("vfx-sorting-order", ui.value("csharp-vfx-sorting-order"));
            ui.setValue("vfx-renderer-priority", ui.value("csharp-vfx-renderer-priority"));
            if (!ui.invoke("apply-vfx-emitter")) {
                ui.setText("inspector-message", "C# vfx action unavailable");
            }
        })) {
        std::fprintf(stderr, "editor C# vfx emitter handler failed\n");
    }
    if (!ui.onClick("apply-csharp-rigidbody2d", [&]() {
            const std::string motion = ui.value("csharp-rb2-motion-type");
            const int motionType = motion == "Static" ? 0 : motion == "Kinematic" ? 1 : 2;
            ui.setValue("rb2-present", "1");
            ui.setValue("rb2-motion-type", std::to_string(motionType));
            ui.setValue("rb2-mass", ui.value("csharp-rb2-mass"));
            ui.setValue("rb2-gravity", ui.value("csharp-rb2-gravity"));
            ui.setValue("rb2-linear-drag", ui.value("csharp-rb2-linear-drag"));
            ui.setValue("rb2-angular-drag", ui.value("csharp-rb2-angular-drag"));
            ui.setValue("rb2-fixed-rotation", ui.value("csharp-rb2-fixed-rotation"));
            ui.setValue("rb2-enabled", ui.value("csharp-rb2-enabled"));
            if (!ui.invoke("apply-rigidbody2d")) {
                ui.setText("inspector-message", "C# rigidbody2d action unavailable");
            }
        })) {
        std::fprintf(stderr, "editor C# rigidbody2d handler failed\n");
    }
    if (!ui.onClick("apply-csharp-collider2d", [&]() {
            const std::string shapeName = ui.value("csharp-collider2-shape");
            const int shape = shapeName == "Circle"    ? 1
                              : shapeName == "Capsule" ? 2
                              : shapeName == "Polygon" ? 3
                              : shapeName == "Edge"    ? 4
                              : shapeName == "Sprite"  ? 5
                                                       : 0;
            ui.setValue("collider2-present", "1");
            ui.setValue("collider2-shape", std::to_string(shape));
            ui.setValue("collider2-size-x", ui.value("csharp-collider2-size-x"));
            ui.setValue("collider2-size-y", ui.value("csharp-collider2-size-y"));
            ui.setValue("collider2-radius", ui.value("csharp-collider2-radius"));
            ui.setValue("collider2-offset-x", ui.value("csharp-collider2-offset-x"));
            ui.setValue("collider2-offset-y", ui.value("csharp-collider2-offset-y"));
            ui.setValue("collider2-points", ui.value("csharp-collider2-points"));
            ui.setValue("collider2-trigger", ui.value("csharp-collider2-trigger"));
            ui.setValue("collider2-enabled", ui.value("csharp-collider2-enabled"));
            ui.setValue("collider2-friction", ui.value("csharp-collider2-friction"));
            ui.setValue("collider2-restitution", ui.value("csharp-collider2-restitution"));
            ui.setValue("collider2-layer", ui.value("csharp-collider2-layer"));
            ui.setValue("collider2-mask", ui.value("csharp-collider2-mask"));
            if (!ui.invoke("apply-collider2d")) {
                ui.setText("inspector-message", "C# collider2d action unavailable");
            }
        })) {
        std::fprintf(stderr, "editor C# collider2d handler failed\n");
    }
    if (!ui.onClick("apply-csharp-joint2d", [&]() {
            const std::string kindName = ui.value("csharp-joint2-kind");
            const int kind = kindName == "Revolute"    ? 1
                             : kindName == "Prismatic" ? 2
                             : kindName == "Weld"      ? 3
                             : kindName == "Wheel"     ? 4
                                                       : 0;
            ui.setValue("joint2-present", "1");
            ui.setValue("joint2-connected", ui.value("csharp-joint2-connected"));
            ui.setValue("joint2-kind", std::to_string(kind));
            ui.setValue("joint2-anchor-a-x", ui.value("csharp-joint2-anchor-a-x"));
            ui.setValue("joint2-anchor-a-y", ui.value("csharp-joint2-anchor-a-y"));
            ui.setValue("joint2-anchor-b-x", ui.value("csharp-joint2-anchor-b-x"));
            ui.setValue("joint2-anchor-b-y", ui.value("csharp-joint2-anchor-b-y"));
            ui.setValue("joint2-axis-x", ui.value("csharp-joint2-axis-x"));
            ui.setValue("joint2-axis-y", ui.value("csharp-joint2-axis-y"));
            ui.setValue("joint2-length", ui.value("csharp-joint2-length"));
            ui.setValue("joint2-enable-limit", ui.value("csharp-joint2-enable-limit"));
            ui.setValue("joint2-min-limit", ui.value("csharp-joint2-min-limit"));
            ui.setValue("joint2-max-limit", ui.value("csharp-joint2-max-limit"));
            ui.setValue("joint2-enable-motor", ui.value("csharp-joint2-enable-motor"));
            ui.setValue("joint2-motor-speed", ui.value("csharp-joint2-motor-speed"));
            ui.setValue("joint2-max-motor-force", ui.value("csharp-joint2-max-motor-force"));
            ui.setValue("joint2-frequency", ui.value("csharp-joint2-frequency"));
            ui.setValue("joint2-damping", ui.value("csharp-joint2-damping"));
            ui.setValue("joint2-collide-connected", ui.value("csharp-joint2-collide-connected"));
            ui.setValue("joint2-enabled", ui.value("csharp-joint2-enabled"));
            if (!ui.invoke("apply-joint2d")) {
                ui.setText("inspector-message", "C# joint2d action unavailable");
            }
        })) {
        std::fprintf(stderr, "editor C# joint2d handler failed\n");
    }
    if (!ui.onClick("add-transform", [&]() {
            const std::vector<std::byte> before = captureScene();
            std::string addError;
            if (!inspector.addTransform(hierarchy.selected(), hbn::editor::EditorTransform{},
                                        &addError)) {
                ui.setText("inspector-message", addError);
                return;
            }
            (void)pushSceneSnapshot(before);
            panelsDirty = true;
            ui.setText("inspector-message", "LocalTransform added");
            ui.setText("status", "LocalTransform added");
        })) {
        std::fprintf(stderr, "editor add-transform handler failed\n");
    }
    if (!ui.onClick("remove-transform", [&]() {
            const std::vector<std::byte> before = captureScene();
            std::string removeError;
            if (!inspector.removeTransform(hierarchy.selected(), &removeError)) {
                ui.setText("inspector-message", removeError);
                return;
            }
            (void)pushSceneSnapshot(before);
            panelsDirty = true;
            ui.setText("inspector-message", "LocalTransform removed");
            ui.setText("status", "LocalTransform removed");
        })) {
        std::fprintf(stderr, "editor remove-transform handler failed\n");
    }
    if (!ui.onClick("apply-properties", [&]() {
            std::string name = ui.value("entity-name");
            const auto first = name.find_first_not_of(" \t");
            const auto last = name.find_last_not_of(" \t");
            name =
                first == std::string::npos ? std::string{} : name.substr(first, last - first + 1);
            if (name.empty()) {
                ui.setText("inspector-message", "entity name must not be empty");
                return;
            }
            const std::string layerText = ui.value("entity-layer");
            std::uint32_t layer = 0;
            const auto [layerEnd, layerError] =
                std::from_chars(layerText.data(), layerText.data() + layerText.size(), layer);
            if (layerError != std::errc{} || layerEnd != layerText.data() + layerText.size()) {
                ui.setText("inspector-message", "invalid layer value");
                return;
            }
            const std::string disabledText = ui.value("entity-disabled");
            bool disabled = false;
            if (disabledText == "1" || disabledText == "true") {
                disabled = true;
            } else if (disabledText != "0" && disabledText != "false") {
                ui.setText("inspector-message", "disabled must be 0 or 1");
                return;
            }
            const std::vector<std::byte> before = captureScene();
            std::string propertyError;
            if (!inspector.applyMetadata(hierarchy.selected(),
                                         hbn::editor::EditorMetadata{name, layer, disabled},
                                         &propertyError)) {
                ui.setText("inspector-message", propertyError);
                return;
            }
            (void)pushSceneSnapshot(before);
            ui.setText("inspector-message", "properties applied");
            ui.setText("status", "properties applied");
            panelsDirty = true;
        })) {
        std::fprintf(stderr, "editor properties handler failed\n");
    }
    if (!ui.onClick("apply-entity-csharp", [&]() {
            hbn::editor::EditorMetadata metadata;
            if (!inspector.readMetadata(hierarchy.selected(), metadata)) {
                ui.setText("inspector-message", "select an entity first");
                return;
            }
            std::string name = ui.value("entity-name");
            const auto first = name.find_first_not_of(" \t");
            const auto last = name.find_last_not_of(" \t");
            name =
                first == std::string::npos ? std::string{} : name.substr(first, last - first + 1);
            if (name.empty()) {
                ui.setText("inspector-message", "entity name must not be empty");
                return;
            }
            metadata.name = name;
            metadata.disabled =
                ui.value("entity-disabled") == "1" || ui.value("entity-disabled") == "true";
            const std::vector<std::byte> before = captureScene();
            std::string error;
            if (!inspector.applyMetadata(hierarchy.selected(), metadata, &error)) {
                ui.setText("inspector-message", error);
                return;
            }
            (void)pushSceneSnapshot(before);
            panelsDirty = true;
            ui.setText("inspector-message", "entity updated from C# Tools");
            ui.setText("status", "entity updated from C# Tools");
        })) {
        std::fprintf(stderr, "editor C# entity handler failed\n");
    }
    if (!ui.onClick("apply-script", [&]() {
            std::string className = ui.value("script-class");
            const auto first = className.find_first_not_of(" \t");
            const auto last = className.find_last_not_of(" \t");
            className = first == std::string::npos ? std::string{}
                                                   : className.substr(first, last - first + 1);
            const std::string enabledText = ui.value("script-enabled");
            bool enabled = true;
            if (enabledText == "0" || enabledText == "false") {
                enabled = false;
            } else if (enabledText != "1" && enabledText != "true") {
                ui.setText("inspector-message", "script enabled must be 0 or 1");
                return;
            }
            const std::vector<std::byte> before = captureScene();
            std::string scriptError;
            hbn::editor::EditorScriptSettings script;
            script.className = className;
            script.enabled = enabled;
            if (!inspector.applyScript(hierarchy.selected(), script, &scriptError)) {
                ui.setText("inspector-message", scriptError);
                return;
            }
            (void)pushSceneSnapshot(before);
            ui.setText("inspector-message",
                       className.empty() ? "script component removed" : "script component updated");
            ui.setText("status", "script updated");
            panelsDirty = true;
        })) {
        std::fprintf(stderr, "editor script handler failed\n");
    }
    if (!ui.onClick("apply-csharp-script", [&]() {
            ui.setValue("script-class", ui.value("csharp-script-class"));
            ui.setValue("script-enabled", ui.value("csharp-script-enabled"));
            if (!ui.invoke("apply-script")) {
                ui.setText("inspector-message", "C# script action unavailable");
            }
        })) {
        std::fprintf(stderr, "editor C# script handler failed\n");
    }
    if (!ui.onClick("apply-csharp-script-properties", [&]() {
            std::vector<hbn::ScriptProperty> properties;
            if (!inspector.readScriptProperties(hierarchy.selected(), properties)) {
                ui.setText("inspector-message", "select an entity first");
                return;
            }
            for (std::size_t index = 0; index < properties.size(); ++index) {
                ui.setValue("script-prop-" + std::to_string(index),
                            ui.value("csharp-script-prop-" + std::to_string(index)));
            }
            if (!ui.invoke("apply-script-properties")) {
                ui.setText("inspector-message", "C# script properties action unavailable");
            }
        })) {
        std::fprintf(stderr, "editor C# script properties handler failed\n");
    }
    if (!ui.onClick("csharp-script-add-property", [&]() {
            ui.setValue("new-script-property-name", ui.value("csharp-script-new-property"));
            ui.setValue("new-script-property-type", ui.value("csharp-script-new-property-type"));
            if (!ui.invoke("add-script-property")) {
                ui.setText("inspector-message", "C# add script property action unavailable");
            }
        })) {
        std::fprintf(stderr, "editor C# add script property handler failed\n");
    }
    if (!ui.onClick("csharp-script-remove-property", [&]() {
            ui.setValue("new-script-property-name", ui.value("csharp-script-new-property"));
            if (!ui.invoke("remove-script-property")) {
                ui.setText("inspector-message", "C# remove script property action unavailable");
            }
        })) {
        std::fprintf(stderr, "editor C# remove script property handler failed\n");
    }
    if (!ui.onClick("mesh-from-asset", [&]() {
            const auto asset = assetBrowser.selected();
            if (!asset.has_value() || asset->type != "MeshAsset") {
                ui.setText("inspector-message", "select a MeshAsset in the asset browser first");
                return;
            }
            ui.setValue("mesh-guid", asset->guid.toHex());
            ui.setText("inspector-message", "mesh guid set from selected asset");
        })) {
        std::fprintf(stderr, "editor mesh-from-asset handler failed\n");
    }
    if (!ui.onClick("mesh-material-add", [&]() {
            const auto asset = assetBrowser.selected();
            if (!asset.has_value() || asset->type != "MaterialAsset") {
                ui.setText("inspector-message", "select a MaterialAsset first");
                return;
            }
            std::vector<hbn::asset::AssetGuid> materials;
            if (!parseAssetGuidList(ui.value("mesh-materials"), materials)) {
                ui.setText("inspector-message", "current material list is invalid");
                return;
            }
            if (std::find(materials.begin(), materials.end(), asset->guid) == materials.end()) {
                materials.push_back(asset->guid);
            }
            ui.setValue("mesh-materials", assetGuidListText(materials));
            ui.setText("inspector-message", "material added; apply MeshRenderer");
        })) {
        std::fprintf(stderr, "editor mesh-material-add handler failed\n");
    }
    if (!ui.onClick("apply-mesh-renderer", [&]() {
            hbn::editor::EditorMeshRendererSettings renderer;
            if (!parseAssetGuid(ui.value("mesh-guid"), renderer.mesh)) {
                ui.setText("inspector-message", "mesh guid must be empty or 32 hex characters");
                return;
            }
            if (!parseAssetGuidList(ui.value("mesh-materials"), renderer.materials)) {
                ui.setText("inspector-message",
                           "materials must be empty or a space-separated guid list");
                return;
            }
            if (!parseIntegerList(ui.value("mesh-submesh-materials"), renderer.submeshMaterials)) {
                ui.setText("inspector-message",
                           "submesh material slots must be empty or an integer list");
                return;
            }
            const auto parseFlag = [&](const std::string& text, bool& value) {
                if (text == "1" || text == "true") {
                    value = true;
                    return true;
                }
                if (text == "0" || text == "false") {
                    value = false;
                    return true;
                }
                return false;
            };
            if (!parseFlag(ui.value("mesh-cast-shadows"), renderer.castShadows) ||
                !parseFlag(ui.value("mesh-receive-shadows"), renderer.receiveShadows)) {
                ui.setText("inspector-message", "shadow flags must be 0 or 1");
                return;
            }
            const auto parseInteger = [&](const std::string& text, auto& value) {
                const auto [end, parseError] =
                    std::from_chars(text.data(), text.data() + text.size(), value);
                return parseError == std::errc{} && end == text.data() + text.size();
            };
            if (!parseInteger(ui.value("mesh-sorting-layer"), renderer.sortingLayer) ||
                !parseInteger(ui.value("mesh-sorting-order"), renderer.sortingOrder)) {
                ui.setText("inspector-message", "sorting values must be integers");
                return;
            }
            unsigned lightLayerMask = 0;
            if (!parseInteger(ui.value("mesh-light-layer"), lightLayerMask) ||
                lightLayerMask > 0xffffU) {
                ui.setText("inspector-message", "light layer mask must be 0..65535");
                return;
            }
            renderer.lightLayerMask = static_cast<std::uint16_t>(lightLayerMask);
            renderer.present = renderer.mesh.valid();
            const std::vector<std::byte> before = captureScene();
            std::string rendererError;
            if (!inspector.applyMeshRenderer(hierarchy.selected(), renderer, &rendererError)) {
                ui.setText("inspector-message", rendererError);
                return;
            }
            (void)pushSceneSnapshot(before);
            panelsDirty = true;
            syncEditorScene();
            refreshStats();
            const std::string message =
                renderer.present ? "MeshRenderer updated" : "MeshRenderer removed";
            ui.setText("inspector-message", message);
            ui.setText("status", message);
        })) {
        std::fprintf(stderr, "editor mesh renderer handler failed\n");
    }
    if (!ui.onClick("sprite-from-asset", [&]() {
            const auto asset = assetBrowser.selected();
            if (!asset.has_value() || asset->type != "SpriteAsset") {
                ui.setText("inspector-message", "select a SpriteAsset in the asset browser first");
                return;
            }
            ui.setValue("sprite-guid", asset->guid.toHex());
            ui.setText("inspector-message", "sprite guid set from selected asset");
        })) {
        std::fprintf(stderr, "editor sprite-from-asset handler failed\n");
    }
    if (!ui.onClick("apply-sprite-renderer", [&]() {
            hbn::editor::EditorSpriteRendererSettings renderer;
            if (!parseAssetGuid(ui.value("sprite-guid"), renderer.sprite)) {
                ui.setText("inspector-message", "sprite guid must be empty or 32 hex characters");
                return;
            }
            if (!parseFloat(ui.value("sprite-color-r"), renderer.color.x) ||
                !parseFloat(ui.value("sprite-color-g"), renderer.color.y) ||
                !parseFloat(ui.value("sprite-color-b"), renderer.color.z) ||
                !parseFloat(ui.value("sprite-color-a"), renderer.color.w) ||
                !parseFloat(ui.value("sprite-alpha-cutoff"), renderer.alphaCutoff) ||
                !parseFloat(ui.value("sprite-size-x"), renderer.size.x) ||
                !parseFloat(ui.value("sprite-size-y"), renderer.size.y)) {
                ui.setText("inspector-message", "invalid sprite numeric value");
                return;
            }
            if (!parseSpriteDrawMode(ui.value("sprite-draw-mode"), renderer.drawMode) ||
                !parseSpriteTileMode(ui.value("sprite-tile-mode"), renderer.tileMode) ||
                !parseSpriteSortPoint(ui.value("sprite-sort-point"), renderer.sortPoint) ||
                !parseSpriteMaskInteraction(ui.value("sprite-mask-interaction"),
                                            renderer.maskInteraction)) {
                ui.setText("inspector-message", "invalid sprite draw/mask mode");
                return;
            }
            if (!parseBoolText(ui.value("sprite-flip-x"), renderer.flipX) ||
                !parseBoolText(ui.value("sprite-flip-y"), renderer.flipY) ||
                !parseBoolText(ui.value("sprite-alpha-clip"), renderer.alphaClip) ||
                !parseBoolText(ui.value("sprite-cast-shadows"), renderer.castShadows) ||
                !parseBoolText(ui.value("sprite-receive-shadows"), renderer.receiveShadows)) {
                ui.setText("inspector-message", "sprite flags must be 0 or 1");
                return;
            }
            if (!parseIntegerText(ui.value("sprite-sorting-layer"), renderer.sortingLayer) ||
                !parseIntegerText(ui.value("sprite-sorting-order"), renderer.sortingOrder) ||
                !parseIntegerText(ui.value("sprite-renderer-priority"),
                                  renderer.rendererPriority)) {
                ui.setText("inspector-message", "sprite sorting values must be integers");
                return;
            }
            unsigned lightLayerMask = 0;
            if (!parseIntegerText(ui.value("sprite-light-layer"), lightLayerMask) ||
                lightLayerMask > 0xffffU) {
                ui.setText("inspector-message", "light layer mask must be 0..65535");
                return;
            }
            renderer.lightLayerMask = static_cast<std::uint16_t>(lightLayerMask);
            renderer.present = renderer.sprite.valid();
            const std::vector<std::byte> before = captureScene();
            std::string rendererError;
            if (!inspector.applySpriteRenderer(hierarchy.selected(), renderer, &rendererError)) {
                ui.setText("inspector-message", rendererError);
                return;
            }
            (void)pushSceneSnapshot(before);
            panelsDirty = true;
            syncEditorScene();
            refreshStats();
            const std::string message =
                renderer.present ? "SpriteRenderer updated" : "SpriteRenderer removed";
            ui.setText("inspector-message", message);
            ui.setText("status", message);
        })) {
        std::fprintf(stderr, "editor sprite renderer handler failed\n");
    }
    if (!ui.onClick("sprite-mask-from-asset", [&]() {
            const auto asset = assetBrowser.selected();
            if (!asset.has_value() || asset->type != "SpriteAsset") {
                ui.setText("inspector-message", "select a SpriteAsset in the asset browser first");
                return;
            }
            ui.setValue("sprite-mask-guid", asset->guid.toHex());
            ui.setText("inspector-message", "sprite mask guid set from selected asset");
        })) {
        std::fprintf(stderr, "editor sprite-mask-from-asset handler failed\n");
    }
    if (!ui.onClick("apply-sprite-mask", [&]() {
            hbn::editor::EditorSpriteMaskSettings mask;
            if (!parseAssetGuid(ui.value("sprite-mask-guid"), mask.sprite)) {
                ui.setText("inspector-message",
                           "sprite mask guid must be empty or 32 hex characters");
                return;
            }
            if (!parseFloat(ui.value("sprite-mask-cutoff"), mask.alphaCutoff) ||
                !parseIntegerText(ui.value("sprite-mask-front"), mask.frontRange) ||
                !parseIntegerText(ui.value("sprite-mask-back"), mask.backRange) ||
                !parseBoolText(ui.value("sprite-mask-enabled"), mask.enabled)) {
                ui.setText("inspector-message", "invalid sprite mask value");
                return;
            }
            mask.present = true;
            const std::vector<std::byte> before = captureScene();
            std::string maskError;
            if (!inspector.applySpriteMask(hierarchy.selected(), mask, &maskError)) {
                ui.setText("inspector-message", maskError);
                return;
            }
            (void)pushSceneSnapshot(before);
            panelsDirty = true;
            syncEditorScene();
            refreshStats();
            ui.setText("inspector-message", "SpriteMask updated");
            ui.setText("status", "SpriteMask updated");
        })) {
        std::fprintf(stderr, "editor sprite mask handler failed\n");
    }
    if (!ui.onClick("planar-from-cookie", [&]() {
            const auto asset = assetBrowser.selected();
            if (!asset.has_value() || asset->type != "SpriteAsset") {
                ui.setText("inspector-message", "select a SpriteAsset in the asset browser first");
                return;
            }
            ui.setValue("planar-cookie", asset->guid.toHex());
            ui.setText("inspector-message", "planar cookie set from selected sprite");
        })) {
        std::fprintf(stderr, "editor planar cookie handler failed\n");
    }
    if (!ui.onClick("apply-planar-light", [&]() {
            hbn::editor::EditorPlanarLightSettings light;
            if (!parseBoolText(ui.value("planar-present"), light.present) ||
                !parseBoolText(ui.value("planar-normal-map"), light.useNormalMap) ||
                !parseBoolText(ui.value("planar-shadows"), light.shadowsEnabled) ||
                !parseBoolText(ui.value("planar-volume"), light.volumetricEnabled) ||
                !parseBoolText(ui.value("planar-volume-shadows"), light.volumetricShadows) ||
                !parseBoolText(ui.value("planar-enabled"), light.enabled)) {
                ui.setText("inspector-message", "planar light flags must be 0 or 1");
                return;
            }
            int shape = 0;
            int overlap = 0;
            if (!parseIntegerText(ui.value("planar-shape"), shape) || shape < 0 || shape > 3 ||
                !parseIntegerText(ui.value("planar-overlap"), overlap) || overlap < 0 ||
                overlap > 1) {
                ui.setText("inspector-message", "invalid planar light shape/overlap");
                return;
            }
            light.shape = static_cast<hbn::PlanarLightShape>(shape);
            light.overlapOperation = static_cast<hbn::PlanarLightOverlapOperation>(overlap);
            if (!parseAssetGuid(ui.value("planar-cookie"), light.cookie) ||
                !parseCollider2DPoints(ui.value("planar-shape-path"), light.shapePath) ||
                light.shapePath.size() > hbn::kMaxPlanarShapePoints ||
                !parseIntegerList(ui.value("planar-target-layers"), light.targetSortingLayers) ||
                light.targetSortingLayers.size() > hbn::kMaxPlanarTargetSortingLayers) {
                ui.setText("inspector-message", "invalid planar path/cookie/target layers");
                return;
            }
            unsigned lightLayer = 0;
            if (!parseFloat(ui.value("planar-color-r"), light.color.x) ||
                !parseFloat(ui.value("planar-color-g"), light.color.y) ||
                !parseFloat(ui.value("planar-color-b"), light.color.z) ||
                !parseFloat(ui.value("planar-color-a"), light.color.w) ||
                !parseFloat(ui.value("planar-intensity"), light.intensity) ||
                !parseFloat(ui.value("planar-falloff-intensity"), light.falloffIntensity) ||
                !parseFloat(ui.value("planar-falloff-distance"), light.falloffDistance) ||
                !parseFloat(ui.value("planar-inner-radius"), light.pointInnerRadius) ||
                !parseFloat(ui.value("planar-outer-radius"), light.pointOuterRadius) ||
                !parseFloat(ui.value("planar-inner-angle"), light.pointInnerAngle) ||
                !parseFloat(ui.value("planar-outer-angle"), light.pointOuterAngle) ||
                !parseFloat(ui.value("planar-normal-distance"), light.normalMapDistance) ||
                !parseFloat(ui.value("planar-shadow-intensity"), light.shadowIntensity) ||
                !parseFloat(ui.value("planar-shadow-softness"), light.shadowSoftness) ||
                !parseFloat(ui.value("planar-shadow-softness-falloff"),
                            light.shadowSoftnessFalloff) ||
                !parseFloat(ui.value("planar-volume-intensity"), light.volumeIntensity) ||
                !parseFloat(ui.value("planar-shadow-volume-intensity"),
                            light.shadowVolumeIntensity) ||
                !parseIntegerText(ui.value("planar-blend-style"), light.blendStyle) ||
                !parseIntegerText(ui.value("planar-light-order"), light.lightOrder) ||
                !parseIntegerText(ui.value("planar-light-layer"), lightLayer) ||
                lightLayer > 0xffffU) {
                ui.setText("inspector-message", "invalid planar light numeric value");
                return;
            }
            light.lightLayerMask = static_cast<std::uint16_t>(lightLayer);
            const std::vector<std::byte> before = captureScene();
            std::string planarError;
            if (!inspector.applyPlanarLight(hierarchy.selected(), light, &planarError)) {
                ui.setText("inspector-message", planarError);
                return;
            }
            (void)pushSceneSnapshot(before);
            panelsDirty = true;
            syncEditorScene();
            refreshStats();
            ui.setText("inspector-message",
                       light.present ? "PlanarLight updated" : "PlanarLight removed");
            ui.setText("status", light.present ? "planar light updated" : "planar light removed");
        })) {
        std::fprintf(stderr, "editor planar light handler failed\n");
    }
    if (!ui.onClick("apply-planar-caster", [&]() {
            hbn::editor::EditorPlanarShadowCasterSettings caster;
            if (!parseBoolText(ui.value("planar-caster-present"), caster.present) ||
                !parseBoolText(ui.value("planar-caster-casts"), caster.castsShadows) ||
                !parseBoolText(ui.value("planar-caster-self"), caster.selfShadows) ||
                !parseBoolText(ui.value("planar-caster-enabled"), caster.enabled)) {
                ui.setText("inspector-message", "planar caster flags must be 0 or 1");
                return;
            }
            unsigned lightLayer = 0;
            if (!parseAssetGuid(ui.value("planar-caster-sprite"), caster.sprite) ||
                !parseCollider2DPoints(ui.value("planar-caster-path"), caster.shapePath) ||
                caster.shapePath.size() > hbn::kMaxPlanarShapePoints ||
                !parseIntegerList(ui.value("planar-caster-target-layers"),
                                  caster.targetSortingLayers) ||
                caster.targetSortingLayers.size() > hbn::kMaxPlanarTargetSortingLayers ||
                !parseFloat(ui.value("planar-caster-cutoff"), caster.alphaCutoff) ||
                !parseIntegerText(ui.value("planar-caster-light-layer"), lightLayer) ||
                lightLayer > 0xffffU) {
                ui.setText("inspector-message", "invalid planar shadow caster value");
                return;
            }
            caster.lightLayerMask = static_cast<std::uint16_t>(lightLayer);
            const std::vector<std::byte> before = captureScene();
            std::string casterError;
            if (!inspector.applyPlanarShadowCaster(hierarchy.selected(), caster, &casterError)) {
                ui.setText("inspector-message", casterError);
                return;
            }
            (void)pushSceneSnapshot(before);
            panelsDirty = true;
            syncEditorScene();
            refreshStats();
            ui.setText("inspector-message", caster.present ? "PlanarShadowCaster updated"
                                                           : "PlanarShadowCaster removed");
        })) {
        std::fprintf(stderr, "editor planar shadow caster handler failed\n");
    }
    if (!ui.onClick("apply-planar-styles", [&]() {
            hbn::editor::EditorPlanarStylesSettings styles;
            if (!parseBoolText(ui.value("planar-styles-present"), styles.present)) {
                ui.setText("inspector-message", "planar styles present must be 0 or 1");
                return;
            }
            for (int index = 0; index < static_cast<int>(hbn::kMaxPlanarLightStyles); ++index) {
                const std::string prefix = "planar-style-" + std::to_string(index);
                int blend = 0;
                int mask = 0;
                if (!parseBoolText(ui.value(prefix + "-enabled"),
                                   styles.styles[static_cast<std::size_t>(index)].enabled) ||
                    !parseIntegerText(ui.value(prefix + "-blend"), blend) || blend < 0 ||
                    blend > 2 || !parseIntegerText(ui.value(prefix + "-mask"), mask) || mask < 0 ||
                    mask > 8) {
                    ui.setText("inspector-message", "invalid planar style value");
                    return;
                }
                styles.styles[static_cast<std::size_t>(index)].blendMode =
                    static_cast<hbn::PlanarLightBlendMode>(blend);
                styles.styles[static_cast<std::size_t>(index)].maskChannel =
                    static_cast<hbn::PlanarLightMaskChannel>(mask);
            }
            const std::vector<std::byte> before = captureScene();
            std::string stylesError;
            if (!inspector.applyPlanarStyles(hierarchy.selected(), styles, &stylesError)) {
                ui.setText("inspector-message", stylesError);
                return;
            }
            (void)pushSceneSnapshot(before);
            panelsDirty = true;
            syncEditorScene();
            refreshStats();
            ui.setText("inspector-message", styles.present ? "PlanarLightSettings updated"
                                                           : "PlanarLightSettings removed");
        })) {
        std::fprintf(stderr, "editor planar styles handler failed\n");
    }
    if (!ui.onClick("apply-camera", [&]() {
            hbn::editor::EditorCameraSettings cameraSettings;
            if (!parseBoolText(ui.value("camera-present"), cameraSettings.present)) {
                ui.setText("inspector-message", "camera present must be 0 or 1");
                return;
            }
            int projection = 0;
            if (!parseIntegerText(ui.value("camera-projection"), projection) ||
                (projection != 0 && projection != 1)) {
                ui.setText("inspector-message", "camera ortho must be 0 or 1");
                return;
            }
            cameraSettings.projection = projection == 1 ? hbn::CameraProjection::Orthographic
                                                        : hbn::CameraProjection::Perspective;
            if (!parseFloat(ui.value("camera-yfov"), cameraSettings.yfovDegrees) ||
                !parseFloat(ui.value("camera-near"), cameraSettings.nearClip) ||
                !parseFloat(ui.value("camera-far"), cameraSettings.farClip) ||
                !parseFloat(ui.value("camera-xmag"), cameraSettings.xmag) ||
                !parseFloat(ui.value("camera-ymag"), cameraSettings.ymag) ||
                !parseFloat(ui.value("camera-clear-r"), cameraSettings.clearColor.x) ||
                !parseFloat(ui.value("camera-clear-g"), cameraSettings.clearColor.y) ||
                !parseFloat(ui.value("camera-clear-b"), cameraSettings.clearColor.z) ||
                !parseFloat(ui.value("camera-clear-a"), cameraSettings.clearColor.w)) {
                ui.setText("inspector-message", "invalid camera numeric value");
                return;
            }
            if (!parseIntegerText(ui.value("camera-priority"), cameraSettings.priority) ||
                !parseIntegerText(ui.value("camera-culling-mask"), cameraSettings.cullingMask)) {
                ui.setText("inspector-message", "invalid camera integer value");
                return;
            }
            const std::vector<std::byte> before = captureScene();
            std::string cameraError;
            if (!inspector.applyCamera(hierarchy.selected(), cameraSettings, &cameraError)) {
                ui.setText("inspector-message", cameraError);
                return;
            }
            if (cameraSettings.present) {
                scene.cameras.front().clearColor = cameraSettings.clearColor;
            }
            (void)pushSceneSnapshot(before);
            panelsDirty = true;
            ui.setText("inspector-message",
                       cameraSettings.present ? "Camera updated" : "Camera removed");
            ui.setText("status", cameraSettings.present ? "camera updated" : "camera removed");
        })) {
        std::fprintf(stderr, "editor camera handler failed\n");
    }
    if (!ui.onClick("apply-light", [&]() {
            hbn::editor::EditorLightSettings lightSettings;
            if (!parseBoolText(ui.value("light-present"), lightSettings.present) ||
                !parseBoolText(ui.value("light-cast-shadows"), lightSettings.castShadows)) {
                ui.setText("inspector-message", "light flags must be 0 or 1");
                return;
            }
            int type = 0;
            if (!parseIntegerText(ui.value("light-type"), type) || type < 0 ||
                type > static_cast<int>(hbn::LightType::Area)) {
                ui.setText("inspector-message", "light type must be 0..3");
                return;
            }
            lightSettings.type = static_cast<hbn::LightType>(type);
            if (!parseFloat(ui.value("light-color-r"), lightSettings.color.x) ||
                !parseFloat(ui.value("light-color-g"), lightSettings.color.y) ||
                !parseFloat(ui.value("light-color-b"), lightSettings.color.z) ||
                !parseFloat(ui.value("light-intensity"), lightSettings.intensity) ||
                !parseFloat(ui.value("light-range"), lightSettings.range) ||
                !parseFloat(ui.value("light-inner-cone"), lightSettings.innerConeDegrees) ||
                !parseFloat(ui.value("light-outer-cone"), lightSettings.outerConeDegrees)) {
                ui.setText("inspector-message", "invalid light numeric value");
                return;
            }
            unsigned layerMask = 0;
            if (!parseIntegerText(ui.value("light-layer-mask"), layerMask) || layerMask > 0xffffU) {
                ui.setText("inspector-message", "light layer mask must be 0..65535");
                return;
            }
            lightSettings.lightLayerMask = static_cast<std::uint16_t>(layerMask);
            const std::vector<std::byte> before = captureScene();
            std::string lightError;
            if (!inspector.applyLight(hierarchy.selected(), lightSettings, &lightError)) {
                ui.setText("inspector-message", lightError);
                return;
            }
            (void)pushSceneSnapshot(before);
            panelsDirty = true;
            ui.setText("inspector-message",
                       lightSettings.present ? "Light updated" : "Light removed");
            ui.setText("status", lightSettings.present ? "light updated" : "light removed");
        })) {
        std::fprintf(stderr, "editor light handler failed\n");
    }
    if (!ui.onClick("audio-from-asset", [&]() {
            const auto asset = assetBrowser.selected();
            if (!asset.has_value()) {
                ui.setText("inspector-message", "select an asset in the asset browser first");
                return;
            }
            ui.setValue("audio-clip", asset->guid.toHex());
            ui.setText("inspector-message", "audio clip set from selected asset");
        })) {
        std::fprintf(stderr, "editor audio-from-asset handler failed\n");
    }
    if (!ui.onClick("apply-audio-source", [&]() {
            hbn::editor::EditorAudioSourceSettings audioSettings;
            if (!parseAssetGuid(ui.value("audio-clip"), audioSettings.clip) ||
                !parseBoolText(ui.value("audio-present"), audioSettings.present) ||
                !parseBoolText(ui.value("audio-loop"), audioSettings.loop) ||
                !parseBoolText(ui.value("audio-play-on-awake"), audioSettings.playOnAwake) ||
                !parseBoolText(ui.value("audio-spatial"), audioSettings.spatial)) {
                ui.setText("inspector-message", "invalid audio bool or clip guid");
                return;
            }
            int bus = 0;
            int rolloff = 0;
            if (!parseIntegerText(ui.value("audio-bus"), bus) || bus < 0 ||
                bus > static_cast<int>(hbn::AudioBus::Voice) ||
                !parseIntegerText(ui.value("audio-rolloff"), rolloff) ||
                (rolloff != 0 && rolloff != 1) ||
                !parseIntegerText(ui.value("audio-priority"), audioSettings.priority)) {
                ui.setText("inspector-message", "invalid audio enum/priority");
                return;
            }
            audioSettings.bus = static_cast<hbn::AudioBus>(bus);
            audioSettings.rolloff = static_cast<hbn::AudioRolloffMode>(rolloff);
            if (!parseFloat(ui.value("audio-volume"), audioSettings.volume) ||
                !parseFloat(ui.value("audio-pitch"), audioSettings.pitch) ||
                !parseFloat(ui.value("audio-min-distance"), audioSettings.minDistance) ||
                !parseFloat(ui.value("audio-max-distance"), audioSettings.maxDistance)) {
                ui.setText("inspector-message", "invalid audio numeric value");
                return;
            }
            const std::vector<std::byte> before = captureScene();
            std::string audioError;
            if (!inspector.applyAudioSource(hierarchy.selected(), audioSettings, &audioError)) {
                ui.setText("inspector-message", audioError);
                return;
            }
            (void)pushSceneSnapshot(before);
            panelsDirty = true;
            ui.setText("inspector-message",
                       audioSettings.present ? "AudioSource updated" : "AudioSource removed");
            ui.setText("status",
                       audioSettings.present ? "audio source updated" : "audio source removed");
        })) {
        std::fprintf(stderr, "editor audio source handler failed\n");
    }
    if (!ui.onClick("video-from-asset", [&]() {
            const auto asset = assetBrowser.selected();
            if (!asset.has_value()) {
                ui.setText("inspector-message", "select an asset in the asset browser first");
                return;
            }
            if (!containsNoCase(asset->address, ".webm")) {
                ui.setText("inspector-message", "select a .webm video asset");
                return;
            }
            ui.setValue("video-asset-path", asset->address);
            ui.setText("inspector-message", "video path set from selected asset");
        })) {
        std::fprintf(stderr, "editor video-from-asset handler failed\n");
    }
    if (!ui.onClick("video-subtitle-from-asset", [&]() {
            const auto asset = assetBrowser.selected();
            if (!asset.has_value()) {
                ui.setText("inspector-message", "select an asset in the asset browser first");
                return;
            }
            if (!containsNoCase(asset->address, ".vtt")) {
                ui.setText("inspector-message", "select a .vtt subtitle asset");
                return;
            }
            ui.setValue("video-subtitle-path", asset->address);
            ui.setText("inspector-message", "subtitle path set from selected asset");
        })) {
        std::fprintf(stderr, "editor video-subtitle-from-asset handler failed\n");
    }
    if (!ui.onClick("apply-video-player", [&]() {
            hbn::editor::EditorVideoPlayerSettings videoSettings;
            if (!parseAssetGuid(ui.value("video-clip"), videoSettings.clip) ||
                !parseBoolText(ui.value("video-present"), videoSettings.present) ||
                !parseBoolText(ui.value("video-awake"), videoSettings.playOnAwake) ||
                !parseBoolText(ui.value("video-paused"), videoSettings.paused) ||
                !parseBoolText(ui.value("video-loop"), videoSettings.loop) ||
                !parseBoolText(ui.value("video-muted"), videoSettings.muted) ||
                !parseBoolText(ui.value("video-mute-embedded"), videoSettings.muteEmbeddedAudio) ||
                !parseBoolText(ui.value("video-subtitles"), videoSettings.subtitlesEnabled) ||
                !parseBoolText(ui.value("video-double-sided"), videoSettings.doubleSided) ||
                !parseBoolText(ui.value("video-post-process"),
                               videoSettings.receiveScenePostProcess)) {
                ui.setText("inspector-message", "invalid video bool or clip guid");
                return;
            }
            int renderMode = 0;
            int aspectMode = 0;
            if (!parseIntegerText(ui.value("video-render-mode"), renderMode) ||
                (renderMode != 0 && renderMode != 1) ||
                !parseIntegerText(ui.value("video-aspect-mode"), aspectMode) || aspectMode < 0 ||
                aspectMode > 2 ||
                !parseIntegerText(ui.value("video-sort-layer"), videoSettings.sortingLayer) ||
                !parseIntegerText(ui.value("video-sort-order"), videoSettings.sortingOrder) ||
                !parseIntegerText(ui.value("video-render-priority"),
                                  videoSettings.rendererPriority)) {
                ui.setText("inspector-message", "invalid video enum or sorting value");
                return;
            }
            videoSettings.renderMode = static_cast<hbn::VideoRenderMode>(renderMode);
            videoSettings.aspectMode = static_cast<hbn::VideoAspectMode>(aspectMode);
            if (!parseFloat(ui.value("video-volume"), videoSettings.volume) ||
                !parseFloat(ui.value("video-speed"), videoSettings.playbackSpeed) ||
                !parseFloat(ui.value("video-surface-x"), videoSettings.surfaceSize.x) ||
                !parseFloat(ui.value("video-surface-y"), videoSettings.surfaceSize.y)) {
                ui.setText("inspector-message", "invalid video numeric value");
                return;
            }
            videoSettings.assetPath = ui.value("video-asset-path");
            videoSettings.subtitlePath = ui.value("video-subtitle-path");
            const std::vector<std::byte> before = captureScene();
            std::string videoError;
            if (!inspector.applyVideoPlayer(hierarchy.selected(), videoSettings, &videoError)) {
                ui.setText("inspector-message", videoError);
                return;
            }
            (void)pushSceneSnapshot(before);
            panelsDirty = true;
            ui.setText("inspector-message",
                       videoSettings.present ? "VideoPlayer updated" : "VideoPlayer removed");
            ui.setText("status",
                       videoSettings.present ? "video player updated" : "video player removed");
        })) {
        std::fprintf(stderr, "editor video player handler failed\n");
    }
    if (!ui.onClick("decal-from-asset", [&]() {
            const auto asset = assetBrowser.selected();
            if (!asset.has_value()) {
                ui.setText("inspector-message", "select an asset in the asset browser first");
                return;
            }
            ui.setValue("decal-albedo", asset->guid.toHex());
            ui.setText("inspector-message", "decal albedo set from selected asset");
        })) {
        std::fprintf(stderr, "editor decal-from-asset handler failed\n");
    }
    if (!ui.onClick("apply-decal", [&]() {
            hbn::editor::EditorDecalSettings decalSettings;
            if (!parseAssetGuid(ui.value("decal-albedo"), decalSettings.albedo) ||
                !parseBoolText(ui.value("decal-present"), decalSettings.present) ||
                !parseBoolText(ui.value("decal-enabled"), decalSettings.enabled) ||
                !parseFloat(ui.value("decal-position-x"), decalSettings.position.x) ||
                !parseFloat(ui.value("decal-position-y"), decalSettings.position.y) ||
                !parseFloat(ui.value("decal-position-z"), decalSettings.position.z) ||
                !parseFloat(ui.value("decal-rotation-x"), decalSettings.rotation.x) ||
                !parseFloat(ui.value("decal-rotation-y"), decalSettings.rotation.y) ||
                !parseFloat(ui.value("decal-rotation-z"), decalSettings.rotation.z) ||
                !parseFloat(ui.value("decal-size-x"), decalSettings.size.x) ||
                !parseFloat(ui.value("decal-size-y"), decalSettings.size.y) ||
                !parseFloat(ui.value("decal-size-z"), decalSettings.size.z) ||
                !parseFloat(ui.value("decal-color-r"), decalSettings.baseColor.x) ||
                !parseFloat(ui.value("decal-color-g"), decalSettings.baseColor.y) ||
                !parseFloat(ui.value("decal-color-b"), decalSettings.baseColor.z) ||
                !parseFloat(ui.value("decal-color-a"), decalSettings.baseColor.w) ||
                !parseFloat(ui.value("decal-opacity"), decalSettings.opacity) ||
                !parseIntegerText(ui.value("decal-layer-mask"), decalSettings.layerMask) ||
                !parseIntegerText(ui.value("decal-channel-mask"), decalSettings.channelMask)) {
                ui.setText("inspector-message", "invalid decal value");
                return;
            }
            const std::vector<std::byte> before = captureScene();
            std::string decalError;
            if (!inspector.applyDecal(hierarchy.selected(), decalSettings, &decalError)) {
                ui.setText("inspector-message", decalError);
                return;
            }
            (void)pushSceneSnapshot(before);
            panelsDirty = true;
            ui.setText("inspector-message",
                       decalSettings.present ? "Decal updated" : "Decal removed");
            ui.setText("status", decalSettings.present ? "decal updated" : "decal removed");
        })) {
        std::fprintf(stderr, "editor decal handler failed\n");
    }
    if (!ui.onClick("probe-from-asset", [&]() {
            const auto asset = assetBrowser.selected();
            if (!asset.has_value()) {
                ui.setText("inspector-message", "select an asset in the asset browser first");
                return;
            }
            ui.setValue("probe-image", asset->guid.toHex());
            ui.setText("inspector-message", "reflection probe image set from selected asset");
        })) {
        std::fprintf(stderr, "editor probe-from-asset handler failed\n");
    }
    if (!ui.onClick("apply-reflection-probe", [&]() {
            hbn::editor::EditorReflectionProbeSettings probeSettings;
            if (!parseAssetGuid(ui.value("probe-image"), probeSettings.image) ||
                !parseBoolText(ui.value("probe-present"), probeSettings.present) ||
                !parseBoolText(ui.value("probe-enabled"), probeSettings.enabled) ||
                !parseFloat(ui.value("probe-position-x"), probeSettings.position.x) ||
                !parseFloat(ui.value("probe-position-y"), probeSettings.position.y) ||
                !parseFloat(ui.value("probe-position-z"), probeSettings.position.z) ||
                !parseFloat(ui.value("probe-rotation-x"), probeSettings.rotation.x) ||
                !parseFloat(ui.value("probe-rotation-y"), probeSettings.rotation.y) ||
                !parseFloat(ui.value("probe-rotation-z"), probeSettings.rotation.z) ||
                !parseFloat(ui.value("probe-extents-x"), probeSettings.boxExtents.x) ||
                !parseFloat(ui.value("probe-extents-y"), probeSettings.boxExtents.y) ||
                !parseFloat(ui.value("probe-extents-z"), probeSettings.boxExtents.z) ||
                !parseFloat(ui.value("probe-blend"), probeSettings.blendDistance) ||
                !parseFloat(ui.value("probe-intensity"), probeSettings.intensity)) {
                ui.setText("inspector-message", "invalid reflection probe value");
                return;
            }
            const std::vector<std::byte> before = captureScene();
            std::string probeError;
            if (!inspector.applyReflectionProbe(hierarchy.selected(), probeSettings, &probeError)) {
                ui.setText("inspector-message", probeError);
                return;
            }
            (void)pushSceneSnapshot(before);
            panelsDirty = true;
            ui.setText("inspector-message", probeSettings.present ? "ReflectionProbe updated"
                                                                  : "ReflectionProbe removed");
            ui.setText("status", probeSettings.present ? "reflection probe updated"
                                                       : "reflection probe removed");
        })) {
        std::fprintf(stderr, "editor reflection probe handler failed\n");
    }
    if (!ui.onClick("fog-from-asset", [&]() {
            const auto asset = assetBrowser.selected();
            if (!asset.has_value()) {
                ui.setText("inspector-message", "select an asset in the asset browser first");
                return;
            }
            ui.setValue("fog-mask", asset->guid.toHex());
            ui.setText("inspector-message", "local fog mask set from selected asset");
        })) {
        std::fprintf(stderr, "editor fog-from-asset handler failed\n");
    }
    if (!ui.onClick("apply-local-fog", [&]() {
            hbn::editor::EditorLocalFogSettings fogSettings;
            if (!parseAssetGuid(ui.value("fog-mask"), fogSettings.mask) ||
                !parseBoolText(ui.value("fog-present"), fogSettings.present) ||
                !parseBoolText(ui.value("fog-enabled"), fogSettings.enabled)) {
                ui.setText("inspector-message", "invalid local fog bool or mask");
                return;
            }
            int shape = 0;
            int falloff = 0;
            if (!parseIntegerText(ui.value("fog-shape"), shape) || shape < 0 ||
                shape > static_cast<int>(hbn::LocalFogShape::Sphere) ||
                !parseIntegerText(ui.value("fog-falloff"), falloff) || falloff < 0 ||
                falloff > static_cast<int>(hbn::LocalFogFalloff::Exponential)) {
                ui.setText("inspector-message", "invalid local fog enum");
                return;
            }
            fogSettings.shape = static_cast<hbn::LocalFogShape>(shape);
            fogSettings.falloff = static_cast<hbn::LocalFogFalloff>(falloff);
            if (!parseFloat(ui.value("fog-center-x"), fogSettings.center.x) ||
                !parseFloat(ui.value("fog-center-y"), fogSettings.center.y) ||
                !parseFloat(ui.value("fog-center-z"), fogSettings.center.z) ||
                !parseFloat(ui.value("fog-rotation-x"), fogSettings.rotation.x) ||
                !parseFloat(ui.value("fog-rotation-y"), fogSettings.rotation.y) ||
                !parseFloat(ui.value("fog-rotation-z"), fogSettings.rotation.z) ||
                !parseFloat(ui.value("fog-size-x"), fogSettings.size.x) ||
                !parseFloat(ui.value("fog-size-y"), fogSettings.size.y) ||
                !parseFloat(ui.value("fog-size-z"), fogSettings.size.z) ||
                !parseFloat(ui.value("fog-albedo-r"), fogSettings.albedo.x) ||
                !parseFloat(ui.value("fog-albedo-g"), fogSettings.albedo.y) ||
                !parseFloat(ui.value("fog-albedo-b"), fogSettings.albedo.z) ||
                !parseFloat(ui.value("fog-mean-free-path"), fogSettings.meanFreePath) ||
                !parseFloat(ui.value("fog-anisotropy"), fogSettings.anisotropy) ||
                !parseFloat(ui.value("fog-fade-start"), fogSettings.distanceFadeStart) ||
                !parseFloat(ui.value("fog-fade-end"), fogSettings.distanceFadeEnd) ||
                !parseFloat(ui.value("fog-mask-intensity"), fogSettings.maskIntensity)) {
                ui.setText("inspector-message", "invalid local fog numeric value");
                return;
            }
            const std::vector<std::byte> before = captureScene();
            std::string fogError;
            if (!inspector.applyLocalFog(hierarchy.selected(), fogSettings, &fogError)) {
                ui.setText("inspector-message", fogError);
                return;
            }
            (void)pushSceneSnapshot(before);
            panelsDirty = true;
            ui.setText("inspector-message",
                       fogSettings.present ? "LocalFog updated" : "LocalFog removed");
            ui.setText("status", fogSettings.present ? "local fog updated" : "local fog removed");
        })) {
        std::fprintf(stderr, "editor local fog handler failed\n");
    }
    if (!ui.onClick("apply-rigidbody", [&]() {
            hbn::editor::EditorRigidBodySettings bodySettings;
            if (!parseBoolText(ui.value("rb-present"), bodySettings.present) ||
                !parseBoolText(ui.value("rb-gravity"), bodySettings.useGravity)) {
                ui.setText("inspector-message", "invalid rigidbody bool");
                return;
            }
            int motion = 0;
            int interpolation = 0;
            if (!parseIntegerText(ui.value("rb-motion-type"), motion) || motion < 0 ||
                motion > static_cast<int>(hbn::MotionType::Dynamic) ||
                !parseIntegerText(ui.value("rb-interpolation"), interpolation) ||
                interpolation < 0 ||
                interpolation > static_cast<int>(hbn::RigidBodyInterpolation::Extrapolate) ||
                !parseIntegerText(ui.value("rb-constraints"), bodySettings.constraints)) {
                ui.setText("inspector-message", "invalid rigidbody enum/constraints");
                return;
            }
            bodySettings.motionType = static_cast<hbn::MotionType>(motion);
            bodySettings.interpolation = static_cast<hbn::RigidBodyInterpolation>(interpolation);
            if (!parseFloat(ui.value("rb-mass"), bodySettings.mass) ||
                !parseFloat(ui.value("rb-drag"), bodySettings.drag) ||
                !parseFloat(ui.value("rb-angular-drag"), bodySettings.angularDrag)) {
                ui.setText("inspector-message", "invalid rigidbody numeric value");
                return;
            }
            const std::vector<std::byte> before = captureScene();
            std::string bodyError;
            if (!inspector.applyRigidBody(hierarchy.selected(), bodySettings, &bodyError)) {
                ui.setText("inspector-message", bodyError);
                return;
            }
            (void)pushSceneSnapshot(before);
            panelsDirty = true;
            ui.setText("inspector-message",
                       bodySettings.present ? "RigidBody updated" : "RigidBody removed");
            ui.setText("status", bodySettings.present ? "rigidbody updated" : "rigidbody removed");
        })) {
        std::fprintf(stderr, "editor rigidbody handler failed\n");
    }
    if (!ui.onClick("apply-collider", [&]() {
            hbn::editor::EditorColliderSettings colliderSettings;
            if (!parseBoolText(ui.value("collider-present"), colliderSettings.present) ||
                !parseBoolText(ui.value("collider-trigger"), colliderSettings.trigger) ||
                !parseBoolText(ui.value("collider-double-sided"), colliderSettings.doubleSided)) {
                ui.setText("inspector-message", "invalid collider bool");
                return;
            }
            int shape = 0;
            if (!parseIntegerText(ui.value("collider-shape"), shape) || shape < 0 ||
                shape > static_cast<int>(hbn::ColliderShape::ConvexHull) ||
                !parseIntegerText(ui.value("collider-layer"), colliderSettings.layer) ||
                !parseIntegerText(ui.value("collider-mask"), colliderSettings.mask)) {
                ui.setText("inspector-message", "invalid collider enum/mask");
                return;
            }
            colliderSettings.shape = static_cast<hbn::ColliderShape>(shape);
            if (!parseFloat(ui.value("collider-size-x"), colliderSettings.size.x) ||
                !parseFloat(ui.value("collider-size-y"), colliderSettings.size.y) ||
                !parseFloat(ui.value("collider-size-z"), colliderSettings.size.z) ||
                !parseFloat(ui.value("collider-center-x"), colliderSettings.center.x) ||
                !parseFloat(ui.value("collider-center-y"), colliderSettings.center.y) ||
                !parseFloat(ui.value("collider-center-z"), colliderSettings.center.z) ||
                !parseFloat(ui.value("collider-friction"), colliderSettings.friction) ||
                !parseFloat(ui.value("collider-restitution"), colliderSettings.restitution)) {
                ui.setText("inspector-message", "invalid collider numeric value");
                return;
            }
            const std::vector<std::byte> before = captureScene();
            std::string colliderError;
            if (!inspector.applyCollider(hierarchy.selected(), colliderSettings, &colliderError)) {
                ui.setText("inspector-message", colliderError);
                return;
            }
            (void)pushSceneSnapshot(before);
            panelsDirty = true;
            ui.setText("inspector-message",
                       colliderSettings.present ? "Collider updated" : "Collider removed");
            ui.setText("status",
                       colliderSettings.present ? "collider updated" : "collider removed");
        })) {
        std::fprintf(stderr, "editor collider handler failed\n");
    }
    if (!ui.onClick("compound-add-part", [&]() {
            std::vector<hbn::editor::EditorCompoundPartSettings> parts;
            if (!parseCompoundParts(ui.value("compound-parts"), parts)) {
                ui.setText("inspector-message", "invalid compound parts");
                return;
            }
            if (parts.size() >= hbn::kMaxCompoundParts) {
                ui.setText("inspector-message", "too many compound parts");
                return;
            }
            hbn::editor::EditorCompoundPartSettings part;
            part.size = {1.0F, 1.0F, 1.0F};
            parts.push_back(part);
            ui.setValue("compound-parts", formatCompoundParts(parts));
            ui.setValue("compound-present", "1");
            ui.setText("inspector-message", "compound part added");
            ui.setText("status", "compound part added");
        })) {
        std::fprintf(stderr, "editor add compound part handler failed\n");
    }
    if (!ui.onClick("compound-remove-part", [&]() {
            std::vector<hbn::editor::EditorCompoundPartSettings> parts;
            if (!parseCompoundParts(ui.value("compound-parts"), parts)) {
                ui.setText("inspector-message", "invalid compound parts");
                return;
            }
            if (parts.empty()) {
                ui.setText("inspector-message", "compound has no parts");
                return;
            }
            parts.pop_back();
            ui.setValue("compound-parts", formatCompoundParts(parts));
            if (parts.empty()) {
                ui.setValue("compound-present", "0");
            }
            ui.setText("inspector-message", "compound part removed");
            ui.setText("status", "compound part removed");
        })) {
        std::fprintf(stderr, "editor remove compound part handler failed\n");
    }
    if (!ui.onClick("apply-compound", [&]() {
            hbn::editor::EditorCompoundColliderSettings compoundSettings;
            if (!parseBoolText(ui.value("compound-present"), compoundSettings.present) ||
                !parseBoolText(ui.value("compound-trigger"), compoundSettings.trigger) ||
                !parseIntegerText(ui.value("compound-layer"), compoundSettings.layer) ||
                !parseIntegerText(ui.value("compound-mask"), compoundSettings.mask) ||
                !parseFloat(ui.value("compound-friction"), compoundSettings.friction) ||
                !parseFloat(ui.value("compound-restitution"), compoundSettings.restitution) ||
                !parseCompoundParts(ui.value("compound-parts"), compoundSettings.parts)) {
                ui.setText("inspector-message", "invalid compound collider value");
                return;
            }
            const std::vector<std::byte> before = captureScene();
            std::string compoundError;
            if (!inspector.applyCompoundCollider(hierarchy.selected(), compoundSettings,
                                                 &compoundError)) {
                ui.setText("inspector-message", compoundError);
                return;
            }
            (void)pushSceneSnapshot(before);
            panelsDirty = true;
            ui.setText("inspector-message", compoundSettings.present ? "CompoundCollider updated"
                                                                     : "CompoundCollider removed");
            ui.setText("status",
                       compoundSettings.present ? "compound updated" : "compound removed");
        })) {
        std::fprintf(stderr, "editor compound collider handler failed\n");
    }
    if (!ui.onClick("apply-character-controller", [&]() {
            hbn::editor::EditorCharacterControllerSettings characterSettings;
            if (!parseBoolText(ui.value("character-present"), characterSettings.present) ||
                !parseBoolText(ui.value("character-gravity"), characterSettings.useGravity) ||
                !parseIntegerText(ui.value("character-mask"), characterSettings.mask)) {
                ui.setText("inspector-message", "invalid character controller bool/mask");
                return;
            }
            if (!parseFloat(ui.value("character-radius"), characterSettings.radius) ||
                !parseFloat(ui.value("character-height"), characterSettings.height) ||
                !parseFloat(ui.value("character-mass"), characterSettings.mass) ||
                !parseFloat(ui.value("character-max-strength"), characterSettings.maxStrength) ||
                !parseFloat(ui.value("character-max-slope"), characterSettings.maxSlopeAngle)) {
                ui.setText("inspector-message", "invalid character controller numeric value");
                return;
            }
            const std::vector<std::byte> before = captureScene();
            std::string characterError;
            if (!inspector.applyCharacterController(hierarchy.selected(), characterSettings,
                                                    &characterError)) {
                ui.setText("inspector-message", characterError);
                return;
            }
            (void)pushSceneSnapshot(before);
            panelsDirty = true;
            ui.setText("inspector-message", characterSettings.present
                                                ? "CharacterController updated"
                                                : "CharacterController removed");
            ui.setText("status", characterSettings.present ? "character controller updated"
                                                           : "character controller removed");
        })) {
        std::fprintf(stderr, "editor character controller handler failed\n");
    }
    if (!ui.onClick("apply-navagent", [&]() {
            bool present = false;
            bool enabled = false;
            int agentType = 0;
            int avoidance = 0;
            std::uint32_t areaMask = 0xffffffffU;
            hbn::NavAgent agent;
            if (!parseBoolText(ui.value("navagent-present"), present) ||
                !parseBoolText(ui.value("navagent-enabled"), enabled) ||
                !parseIntegerText(ui.value("navagent-type"), agentType) || agentType < 0 ||
                !parseIntegerText(ui.value("navagent-avoidance"), avoidance) || avoidance < 0 ||
                avoidance > static_cast<int>(hbn::NavAgentAvoidance::Crowd) ||
                !parseIntegerText(ui.value("navagent-area-mask"), areaMask) ||
                !parseFloat(ui.value("navagent-radius"), agent.radius) ||
                !parseFloat(ui.value("navagent-height"), agent.height) ||
                !parseFloat(ui.value("navagent-speed"), agent.speed) ||
                !parseFloat(ui.value("navagent-stopping"), agent.stoppingDistance)) {
                ui.setText("inspector-message", "invalid NavAgent value");
                return;
            }
            const entt::entity entity = editorWorld.lookup(hierarchy.selected());
            if (entity == entt::null) {
                ui.setText("inspector-message", "no selection");
                return;
            }
            const std::vector<std::byte> before = captureScene();
            hbn::World* world = &editorWorld;
            if (present) {
                const auto* existing = world->registry().try_get<hbn::NavAgent>(entity);
                agent = existing != nullptr ? *existing : hbn::NavAgent{};
                agent.agentType = static_cast<std::uint32_t>(agentType);
                agent.avoidance = static_cast<hbn::NavAgentAvoidance>(avoidance);
                agent.areaMask = areaMask;
                agent.enabled = enabled;
                world->commands().withComponent(entity, [world, agent](const entt::entity target) {
                    world->registry().emplace_or_replace<hbn::NavAgent>(target, agent);
                });
            } else {
                world->commands().removeComponent<hbn::NavAgent>(entity);
            }
            world->endFrame(0.0F);
            (void)pushSceneSnapshot(before);
            panelsDirty = true;
            ui.setText("inspector-message", present ? "NavAgent updated" : "NavAgent removed");
            ui.setText("status", present ? "nav agent updated" : "nav agent removed");
        })) {
        std::fprintf(stderr, "editor nav agent handler failed\n");
    }
    if (!ui.onClick("apply-navvolume", [&]() {
            bool present = false;
            bool enabled = false;
            int area = 0;
            int source = 0;
            hbn::NavMeshVolume volume;
            if (!parseBoolText(ui.value("navvolume-present"), present) ||
                !parseBoolText(ui.value("navvolume-enabled"), enabled) ||
                !parseIntegerText(ui.value("navvolume-area"), area) || area < 0 || area > 255 ||
                !parseIntegerText(ui.value("navvolume-source"), source) || source < 0 ||
                source > static_cast<int>(hbn::NavMeshVolumeSource::Both) ||
                !parseFloat(ui.value("navvolume-center-x"), volume.center.x) ||
                !parseFloat(ui.value("navvolume-center-y"), volume.center.y) ||
                !parseFloat(ui.value("navvolume-center-z"), volume.center.z) ||
                !parseFloat(ui.value("navvolume-extent-x"), volume.extents.x) ||
                !parseFloat(ui.value("navvolume-extent-y"), volume.extents.y) ||
                !parseFloat(ui.value("navvolume-extent-z"), volume.extents.z)) {
                ui.setText("inspector-message", "invalid NavMeshVolume value");
                return;
            }
            const entt::entity entity = editorWorld.lookup(hierarchy.selected());
            if (entity == entt::null) {
                ui.setText("inspector-message", "no selection");
                return;
            }
            const std::vector<std::byte> before = captureScene();
            hbn::World* world = &editorWorld;
            if (present) {
                const auto* existing = world->registry().try_get<hbn::NavMeshVolume>(entity);
                volume = existing != nullptr ? *existing : hbn::NavMeshVolume{};
                volume.area = static_cast<std::uint8_t>(area);
                volume.source = static_cast<hbn::NavMeshVolumeSource>(source);
                volume.enabled = enabled;
                world->commands().withComponent(entity, [world, volume](const entt::entity target) {
                    world->registry().emplace_or_replace<hbn::NavMeshVolume>(target, volume);
                });
            } else {
                world->commands().removeComponent<hbn::NavMeshVolume>(entity);
            }
            world->endFrame(0.0F);
            (void)pushSceneSnapshot(before);
            panelsDirty = true;
            ui.setText("inspector-message",
                       present ? "NavMeshVolume updated" : "NavMeshVolume removed");
            ui.setText("status", present ? "navmesh volume updated" : "navmesh volume removed");
        })) {
        std::fprintf(stderr, "editor navmesh volume handler failed\n");
    }
#if defined(HBN_EDITOR_HAS_NAV)
    if (!ui.onClick("nav-volume-create", [&]() {
            if (pie.active()) {
                ui.setText("nav-bake-status", "stop PIE before creating a NavMeshVolume");
                return;
            }
            const std::vector<std::byte> before = captureScene();
            const hbn::PersistentId id = entityOps.addEntity(hierarchy.selected(), "NavMeshVolume");
            std::string volumeError;
            if (!id.valid() || !inspector.addComponent(id, "NavMeshVolume", &volumeError)) {
                ui.setText("nav-bake-status", "NavMeshVolume creation failed: " + volumeError);
                return;
            }
            activeWorld().endFrame(0.0F);
            (void)hierarchy.select(id);
            (void)pushSceneSnapshot(before);
            panelsDirty = true;
            ui.setText("nav-bake-status", "NavMeshVolume created");
            ui.setText("inspector-message", "NavMeshVolume created");
        })) {
        std::fprintf(stderr, "editor nav-volume-create handler failed\n");
    }
    if (!ui.onClick("nav-bake", [&]() {
            if (editorNavBakeJob.running()) {
                ui.setText("nav-bake-status", "NavMesh bake: already running");
                return;
            }
            hbn::nav::NavMeshBuildSettings settings;
            float gridSize = 20.0F;
            if (!parseFloat(ui.value("nav-bake-agent-radius"), settings.agentRadius) ||
                !parseFloat(ui.value("nav-bake-agent-height"), settings.agentHeight) ||
                !parseFloat(ui.value("nav-bake-max-climb"), settings.maxClimb) ||
                !parseFloat(ui.value("nav-bake-max-slope"), settings.maxSlopeDegrees) ||
                !parseFloat(ui.value("nav-bake-cell-size"), settings.cellSize) ||
                !parseFloat(ui.value("nav-bake-cell-height"), settings.cellHeight) ||
                !parseFloat(ui.value("nav-bake-grid-size"), gridSize) ||
                !parseFloat(ui.value("nav-bake-origin-x"), settings.gridOriginX) ||
                !parseFloat(ui.value("nav-bake-origin-z"), settings.gridOriginZ)) {
                ui.setText("nav-bake-status", "NavMesh bake: invalid settings");
                return;
            }
            if (gridSize <= 0.0F) {
                ui.setText("nav-bake-status", "NavMesh bake: grid size must be positive");
                return;
            }
            if (editorNavBakeSplit) {
                settings.gridTileWidth = gridSize;
                settings.gridTileHeight = gridSize;
            }
            editorNavBakePendingOutput = ui.value("nav-bake-output");
            if (editorNavBakePendingOutput.empty()) {
                ui.setText("nav-bake-status", "NavMesh bake: output path is empty");
                return;
            }
            editorNavBakePendingSplit = editorNavBakeSplit;
            ui.setText("nav-bake-status", "NavMesh bake: collecting render/collision geometry...");
            EditorNavBakeInput input;
            input.settings = settings;
            input.split = editorNavBakeSplit;
            std::string collectError;
            if (!collectEditorNavGeometry(activeWorld(), previewAssets, input.vertices,
                                          input.indices, collectError)) {
                ui.setText("nav-bake-status", "NavMesh bake failed: " + collectError);
                return;
            }
            editorNavBakeProgress = 0.0F;
            if (!editorNavBakeJob.start(std::move(input))) {
                ui.setText("nav-bake-status", "NavMesh bake: failed to start worker");
                return;
            }
            ui.setText("nav-bake-status", "NavMesh bake: running in background...");
            ui.setText("nav-bake-hash", "-");
        })) {
        std::fprintf(stderr, "editor nav-bake handler failed\n");
    }
    if (!ui.onClick("nav-bake-cancel", [&]() {
            if (!editorNavBakeJob.running()) {
                return;
            }
            editorNavBakeJob.cancel();
            ui.setText("nav-bake-status", "NavMesh bake: cancelling...");
        })) {
        std::fprintf(stderr, "editor nav-bake-cancel handler failed\n");
    }
    if (!ui.onClick("nav-clear", [&]() {
            editorNavBakeJob.reset();
            editorNavMesh.reset();
            editorNavLines.clear();
            editorNavTiles.clear();
            editorNavBakeHash = 0;
            editorNavBakeBytes = 0;
            editorNavBakeTiles = 0;
            editorNavBakeProgress = 0.0F;
            ui.setText("nav-bake-status", "NavMesh cleared");
            ui.setText("nav-bake-hash", "-");
        })) {
        std::fprintf(stderr, "editor nav-clear handler failed\n");
    }
#endif
#if defined(HBN_EDITOR_HAS_AI)
    if (!ui.onClick("load-bt-debug", [&]() {
            const entt::entity entity = editorWorld.lookup(hierarchy.selected());
            if (entity == entt::null) {
                ui.setText("inspector-message", "no selection");
                return;
            }
            const auto* agent = editorWorld.registry().try_get<hbn::BehaviorTreeAgent>(entity);
            if (editorBehaviorTree == nullptr) {
                ui.setText("inspector-message", "behavior tree service unavailable");
                return;
            }
            if (agent == nullptr || !agent->asset.valid()) {
                ui.setText("inspector-message", "BehaviorTreeAgent has no asset");
                return;
            }
            const hbn::PersistentId id = editorWorld.persistentId(entity);
            std::string error;
            if (!editorBehaviorTree->loadTree(id, agent->asset, &error)) {
                ui.setText("inspector-message", "BT load failed: " + error);
                return;
            }
            editorBtNodes.clear();
            if (!editorBehaviorTree->debugSnapshot(id, editorBtNodes)) {
                ui.setText("inspector-message", "BT debug snapshot failed");
                return;
            }
            std::string text;
            for (const auto& node : editorBtNodes) {
                if (!text.empty()) {
                    text += "\n";
                }
                text += node.type + " " + node.name + " [" + node.status + "]";
            }
            editorBtStatus = text.empty() ? "BT: no nodes" : text;
            editorBtLoaded = id;
            ui.setText("bt-debug", editorBtStatus);
            ui.setText("inspector-message", "BT tree loaded");
        })) {
        std::fprintf(stderr, "editor behavior tree debug handler failed\n");
    }
#endif
    if (!ui.onClick("apply-behavior-tree", [&]() {
            bool present = false;
            bool enabled = false;
            float tickInterval = 0.1F;
            hbn::asset::AssetGuid asset;
            std::vector<hbn::BlackboardValue> blackboard;
            if (!parseBoolText(ui.value("bt-present"), present) ||
                !parseBoolText(ui.value("bt-enabled"), enabled) ||
                !parseFloat(ui.value("bt-tick"), tickInterval) ||
                !parseAssetGuid(ui.value("bt-asset"), asset) ||
                !parseBlackboardText(ui.value("bt-board"), blackboard)) {
                ui.setText("inspector-message", "invalid BehaviorTree value");
                return;
            }
            const entt::entity entity = editorWorld.lookup(hierarchy.selected());
            if (entity == entt::null) {
                ui.setText("inspector-message", "no selection");
                return;
            }
            const std::vector<std::byte> before = captureScene();
            hbn::World* world = &editorWorld;
            if (present) {
                const auto* existing = world->registry().try_get<hbn::BehaviorTreeAgent>(entity);
                hbn::BehaviorTreeAgent agent =
                    existing != nullptr ? *existing : hbn::BehaviorTreeAgent{};
                agent.tickInterval = tickInterval;
                agent.enabled = enabled;
                agent.asset = asset;
                agent.blackboard = std::move(blackboard);
                world->commands().withComponent(entity, [world, agent](const entt::entity target) {
                    world->registry().emplace_or_replace<hbn::BehaviorTreeAgent>(target, agent);
                });
            } else {
                world->commands().removeComponent<hbn::BehaviorTreeAgent>(entity);
            }
            world->endFrame(0.0F);
            (void)pushSceneSnapshot(before);
            panelsDirty = true;
            ui.setText("inspector-message",
                       present ? "BehaviorTreeAgent updated" : "BehaviorTreeAgent removed");
            ui.setText("status", present ? "behavior tree updated" : "behavior tree removed");
        })) {
        std::fprintf(stderr, "editor behavior tree handler failed\n");
    }
    if (!ui.onClick("apply-joint", [&]() {
            hbn::editor::EditorJointSettings jointSettings;
            int kind = 0;
            if (!parseBoolText(ui.value("joint-present"), jointSettings.present) ||
                !parseIntegerText(ui.value("joint-connected"), jointSettings.connected) ||
                !parseIntegerText(ui.value("joint-kind"), kind) || kind < 0 || kind > 2) {
                ui.setText("inspector-message", "invalid joint bool/id/kind");
                return;
            }
            jointSettings.kind = static_cast<hbn::JointKind>(kind);
            if (!parseFloat(ui.value("joint-anchor-a-x"), jointSettings.anchorA.x) ||
                !parseFloat(ui.value("joint-anchor-a-y"), jointSettings.anchorA.y) ||
                !parseFloat(ui.value("joint-anchor-a-z"), jointSettings.anchorA.z) ||
                !parseFloat(ui.value("joint-anchor-b-x"), jointSettings.anchorB.x) ||
                !parseFloat(ui.value("joint-anchor-b-y"), jointSettings.anchorB.y) ||
                !parseFloat(ui.value("joint-anchor-b-z"), jointSettings.anchorB.z) ||
                !parseFloat(ui.value("joint-axis-x"), jointSettings.axis.x) ||
                !parseFloat(ui.value("joint-axis-y"), jointSettings.axis.y) ||
                !parseFloat(ui.value("joint-axis-z"), jointSettings.axis.z) ||
                !parseFloat(ui.value("joint-min-distance"), jointSettings.minDistance) ||
                !parseFloat(ui.value("joint-max-distance"), jointSettings.maxDistance) ||
                !parseFloat(ui.value("joint-min-angle"), jointSettings.minAngle) ||
                !parseFloat(ui.value("joint-max-angle"), jointSettings.maxAngle)) {
                ui.setText("inspector-message", "invalid joint numeric value");
                return;
            }
            const std::vector<std::byte> before = captureScene();
            std::string jointError;
            if (!inspector.applyJoint(hierarchy.selected(), jointSettings, &jointError)) {
                ui.setText("inspector-message", jointError);
                return;
            }
            (void)pushSceneSnapshot(before);
            panelsDirty = true;
            ui.setText("inspector-message",
                       jointSettings.present ? "Joint updated" : "Joint removed");
            ui.setText("status", jointSettings.present ? "joint updated" : "joint removed");
        })) {
        std::fprintf(stderr, "editor joint handler failed\n");
    }
    if (!ui.onClick("apply-rigidbody2d", [&]() {
            hbn::editor::EditorRigidBody2DSettings bodySettings;
            int motion = 0;
            if (!parseBoolText(ui.value("rb2-present"), bodySettings.present) ||
                !parseBoolText(ui.value("rb2-fixed-rotation"), bodySettings.fixedRotation) ||
                !parseBoolText(ui.value("rb2-continuous"), bodySettings.continuous) ||
                !parseBoolText(ui.value("rb2-enabled"), bodySettings.enabled) ||
                !parseIntegerText(ui.value("rb2-motion-type"), motion) || motion < 0 ||
                motion > static_cast<int>(hbn::MotionType::Dynamic) ||
                !parseFloat(ui.value("rb2-mass"), bodySettings.mass) ||
                !parseFloat(ui.value("rb2-gravity"), bodySettings.gravityScale) ||
                !parseFloat(ui.value("rb2-linear-drag"), bodySettings.linearDamping) ||
                !parseFloat(ui.value("rb2-angular-drag"), bodySettings.angularDamping)) {
                ui.setText("inspector-message", "invalid RigidBody2D value");
                return;
            }
            bodySettings.motionType = static_cast<hbn::MotionType>(motion);
            const std::vector<std::byte> before = captureScene();
            std::string bodyError;
            if (!inspector.applyRigidBody2D(hierarchy.selected(), bodySettings, &bodyError)) {
                ui.setText("inspector-message", bodyError);
                return;
            }
            (void)pushSceneSnapshot(before);
            panelsDirty = true;
            ui.setText("inspector-message",
                       bodySettings.present ? "RigidBody2D updated" : "RigidBody2D removed");
            ui.setText("status",
                       bodySettings.present ? "rigidbody2d updated" : "rigidbody2d removed");
        })) {
        std::fprintf(stderr, "editor rigidbody2d handler failed\n");
    }
    if (!ui.onClick("apply-collider2d", [&]() {
            hbn::editor::EditorCollider2DSettings colliderSettings;
            int shape = 0;
            if (!parseBoolText(ui.value("collider2-present"), colliderSettings.present) ||
                !parseBoolText(ui.value("collider2-trigger"), colliderSettings.trigger) ||
                !parseBoolText(ui.value("collider2-one-way"), colliderSettings.oneWay) ||
                !parseBoolText(ui.value("collider2-enabled"), colliderSettings.enabled) ||
                !parseIntegerText(ui.value("collider2-shape"), shape) || shape < 0 ||
                shape > static_cast<int>(hbn::Collider2DShape::Sprite) ||
                !parseIntegerText(ui.value("collider2-layer"), colliderSettings.layer) ||
                !parseIntegerText(ui.value("collider2-mask"), colliderSettings.mask) ||
                !parseFloat(ui.value("collider2-size-x"), colliderSettings.size.x) ||
                !parseFloat(ui.value("collider2-size-y"), colliderSettings.size.y) ||
                !parseFloat(ui.value("collider2-radius"), colliderSettings.radius) ||
                !parseFloat(ui.value("collider2-offset-x"), colliderSettings.offset.x) ||
                !parseFloat(ui.value("collider2-offset-y"), colliderSettings.offset.y) ||
                !parseFloat(ui.value("collider2-friction"), colliderSettings.friction) ||
                !parseFloat(ui.value("collider2-restitution"), colliderSettings.restitution) ||
                !parseCollider2DPoints(ui.value("collider2-points"), colliderSettings.points)) {
                ui.setText("inspector-message", "invalid Collider2D value");
                return;
            }
            colliderSettings.shape = static_cast<hbn::Collider2DShape>(shape);
            const std::vector<std::byte> before = captureScene();
            std::string colliderError;
            if (!inspector.applyCollider2D(hierarchy.selected(), colliderSettings,
                                           &colliderError)) {
                ui.setText("inspector-message", colliderError);
                return;
            }
            (void)pushSceneSnapshot(before);
            panelsDirty = true;
            ui.setText("inspector-message",
                       colliderSettings.present ? "Collider2D updated" : "Collider2D removed");
            ui.setText("status",
                       colliderSettings.present ? "collider2d updated" : "collider2d removed");
        })) {
        std::fprintf(stderr, "editor collider2d handler failed\n");
    }
    if (!ui.onClick("apply-joint2d", [&]() {
            hbn::editor::EditorJoint2DSettings jointSettings;
            int kind = 0;
            if (!parseBoolText(ui.value("joint2-present"), jointSettings.present) ||
                !parseIntegerText(ui.value("joint2-connected"), jointSettings.connected) ||
                !parseIntegerText(ui.value("joint2-kind"), kind) || kind < 0 || kind > 4 ||
                !parseBoolText(ui.value("joint2-enable-limit"), jointSettings.enableLimit) ||
                !parseBoolText(ui.value("joint2-enable-motor"), jointSettings.enableMotor) ||
                !parseBoolText(ui.value("joint2-collide-connected"),
                               jointSettings.collideConnected) ||
                !parseBoolText(ui.value("joint2-enabled"), jointSettings.enabled) ||
                !parseFloat(ui.value("joint2-anchor-a-x"), jointSettings.anchorA.x) ||
                !parseFloat(ui.value("joint2-anchor-a-y"), jointSettings.anchorA.y) ||
                !parseFloat(ui.value("joint2-anchor-b-x"), jointSettings.anchorB.x) ||
                !parseFloat(ui.value("joint2-anchor-b-y"), jointSettings.anchorB.y) ||
                !parseFloat(ui.value("joint2-axis-x"), jointSettings.axis.x) ||
                !parseFloat(ui.value("joint2-axis-y"), jointSettings.axis.y) ||
                !parseFloat(ui.value("joint2-length"), jointSettings.length) ||
                !parseFloat(ui.value("joint2-min-limit"), jointSettings.minLimit) ||
                !parseFloat(ui.value("joint2-max-limit"), jointSettings.maxLimit) ||
                !parseFloat(ui.value("joint2-motor-speed"), jointSettings.motorSpeed) ||
                !parseFloat(ui.value("joint2-max-motor-force"), jointSettings.maxMotorForce) ||
                !parseFloat(ui.value("joint2-frequency"), jointSettings.frequency) ||
                !parseFloat(ui.value("joint2-damping"), jointSettings.damping)) {
                ui.setText("inspector-message", "invalid Joint2D value");
                return;
            }
            jointSettings.kind = static_cast<hbn::Joint2DKind>(kind);
            const std::vector<std::byte> before = captureScene();
            std::string jointError;
            if (!inspector.applyJoint2D(hierarchy.selected(), jointSettings, &jointError)) {
                ui.setText("inspector-message", jointError);
                return;
            }
            (void)pushSceneSnapshot(before);
            panelsDirty = true;
            ui.setText("inspector-message",
                       jointSettings.present ? "Joint2D updated" : "Joint2D removed");
            ui.setText("status", jointSettings.present ? "joint2d updated" : "joint2d removed");
        })) {
        std::fprintf(stderr, "editor joint2d handler failed\n");
    }
    if (!ui.onClick("apply-wheeled-vehicle2d", [&]() {
            hbn::editor::EditorWheeledVehicle2DSettings vehicleSettings;
            if (!parseBoolText(ui.value("vehicle2-present"), vehicleSettings.present) ||
                !parseBoolText(ui.value("vehicle2-enabled"), vehicleSettings.enabled) ||
                !parseFloat(ui.value("vehicle2-motor-speed"), vehicleSettings.motorSpeed) ||
                (vehicleSettings.present &&
                 !parseVehicle2DWheels(ui.value("vehicle2-wheels"), vehicleSettings.wheels))) {
                ui.setText("inspector-message", "invalid WheeledVehicle2D value");
                return;
            }
            const std::vector<std::byte> before = captureScene();
            std::string vehicleError;
            if (!inspector.applyWheeledVehicle2D(hierarchy.selected(), vehicleSettings,
                                                 &vehicleError)) {
                ui.setText("inspector-message", vehicleError);
                return;
            }
            (void)pushSceneSnapshot(before);
            panelsDirty = true;
            ui.setText("inspector-message", vehicleSettings.present ? "WheeledVehicle2D updated"
                                                                    : "WheeledVehicle2D removed");
            ui.setText("status", vehicleSettings.present ? "wheeled vehicle 2d updated"
                                                         : "wheeled vehicle 2d removed");
        })) {
        std::fprintf(stderr, "editor wheeled vehicle 2d handler failed\n");
    }
    if (!ui.onClick("apply-wheeled-vehicle", [&]() {
            hbn::editor::EditorWheeledVehicleSettings vehicleSettings;
            if (!parseBoolText(ui.value("vehicle-present"), vehicleSettings.present) ||
                !parseIntegerText(ui.value("vehicle-chassis"), vehicleSettings.chassis) ||
                !parseFloat(ui.value("vehicle-up-x"), vehicleSettings.up.x) ||
                !parseFloat(ui.value("vehicle-up-y"), vehicleSettings.up.y) ||
                !parseFloat(ui.value("vehicle-up-z"), vehicleSettings.up.z) ||
                !parseFloat(ui.value("vehicle-forward-x"), vehicleSettings.forward.x) ||
                !parseFloat(ui.value("vehicle-forward-y"), vehicleSettings.forward.y) ||
                !parseFloat(ui.value("vehicle-forward-z"), vehicleSettings.forward.z) ||
                !parseFloat(ui.value("vehicle-max-pitch"), vehicleSettings.maxPitchRollAngle) ||
                !parseFloat(ui.value("vehicle-max-torque"), vehicleSettings.maxEngineTorque) ||
                !parseFloat(ui.value("vehicle-engine-idle"), vehicleSettings.engineIdleRPM) ||
                !parseFloat(ui.value("vehicle-engine-max"), vehicleSettings.engineMaxRPM) ||
                !parseFloat(ui.value("vehicle-diff-split"),
                            vehicleSettings.differentialTorqueSplit) ||
                !parseFloat(ui.value("vehicle-arb-stiffness"),
                            vehicleSettings.antiRollBarStiffness) ||
                !parseVehicleTorqueCurve(ui.value("vehicle-torque-curve"),
                                         vehicleSettings.engineTorqueCurve) ||
                !parseVehicleWheels(ui.value("vehicle-wheels"), vehicleSettings.wheels)) {
                ui.setText("inspector-message", "invalid wheeled vehicle bool/id/number/wheels");
                return;
            }
            const std::vector<std::byte> before = captureScene();
            std::string vehicleError;
            if (!inspector.applyWheeledVehicle(hierarchy.selected(), vehicleSettings,
                                               &vehicleError)) {
                ui.setText("inspector-message", vehicleError);
                return;
            }
            (void)pushSceneSnapshot(before);
            panelsDirty = true;
            ui.setText("inspector-message", vehicleSettings.present ? "WheeledVehicle updated"
                                                                    : "WheeledVehicle removed");
            ui.setText("status", vehicleSettings.present ? "wheeled vehicle updated"
                                                         : "wheeled vehicle removed");
        })) {
        std::fprintf(stderr, "editor wheeled vehicle handler failed\n");
    }
    if (!ui.onClick("apply-ragdoll", [&]() {
            hbn::editor::EditorRagdollSettings ragdollSettings;
            if (!parseBoolText(ui.value("ragdoll-present"), ragdollSettings.present) ||
                !parseBoolText(ui.value("ragdoll-active"), ragdollSettings.active) ||
                !parseBoolText(ui.value("ragdoll-gravity"), ragdollSettings.useGravity) ||
                !parseIntegerText(ui.value("ragdoll-layer"), ragdollSettings.layer) ||
                !parseIntegerText(ui.value("ragdoll-mask"), ragdollSettings.mask) ||
                (ragdollSettings.present &&
                 !parseRagdollBones(ui.value("ragdoll-bones"), ragdollSettings.bones))) {
                ui.setText("inspector-message", "invalid ragdoll bool/id/bones");
                return;
            }
            const std::vector<std::byte> before = captureScene();
            std::string ragdollError;
            if (!inspector.applyRagdoll(hierarchy.selected(), ragdollSettings, &ragdollError)) {
                ui.setText("inspector-message", ragdollError);
                return;
            }
            (void)pushSceneSnapshot(before);
            panelsDirty = true;
            ui.setText("inspector-message",
                       ragdollSettings.present ? "Ragdoll updated" : "Ragdoll removed");
            ui.setText("status", ragdollSettings.present ? "ragdoll updated" : "ragdoll removed");
        })) {
        std::fprintf(stderr, "editor ragdoll handler failed\n");
    }
    if (!ui.onClick("generate-ragdoll", [&]() {
            const std::vector<std::byte> before = captureScene();
            std::string ragdollError;
            if (!inspector.generateRagdollFromHierarchy(hierarchy.selected(), &ragdollError)) {
                ui.setText("inspector-message", ragdollError);
                return;
            }
            (void)pushSceneSnapshot(before);
            panelsDirty = true;
            ui.setText("inspector-message", "Ragdoll generated from hierarchy");
            ui.setText("status", "ragdoll generated");
        })) {
        std::fprintf(stderr, "editor generate ragdoll handler failed\n");
    }
    if (!ui.onClick("apply-animation", [&]() {
            hbn::editor::EditorAnimationSettings animationSettings;
            if (!parseBoolText(ui.value("animation-present"), animationSettings.present) ||
                !parseBoolText(ui.value("animation-playing"), animationSettings.playing) ||
                !parseBoolText(ui.value("animation-root-motion"),
                               animationSettings.applyRootMotion)) {
                ui.setText("inspector-message", "invalid animation bool");
                return;
            }
            int fadeMode = 0;
            int sequenceMode = 0;
            if (!parseIntegerText(ui.value("animation-clip-index"), animationSettings.clipIndex) ||
                animationSettings.clipIndex < 0 ||
                !parseIntegerText(ui.value("animation-fade-mode"), fadeMode) || fadeMode < 0 ||
                fadeMode > static_cast<int>(hbn::AnimationFadeMode::NormalizedFromStart) ||
                !parseIntegerText(ui.value("animation-sequence-mode"), sequenceMode) ||
                sequenceMode < 0 ||
                sequenceMode > static_cast<int>(hbn::AnimationSequenceMode::Loop)) {
                ui.setText("inspector-message", "invalid animation enum/index");
                return;
            }
            animationSettings.fadeMode = static_cast<hbn::AnimationFadeMode>(fadeMode);
            animationSettings.sequenceMode = static_cast<hbn::AnimationSequenceMode>(sequenceMode);
            if (!parseFloat(ui.value("animation-speed"), animationSettings.speed) ||
                !parseFloat(ui.value("animation-time"), animationSettings.time) ||
                !parseFloat(ui.value("animation-fade-duration"), animationSettings.fadeDuration)) {
                ui.setText("inspector-message", "invalid animation numeric value");
                return;
            }
            const std::vector<std::byte> before = captureScene();
            std::string animationError;
            if (!inspector.applyAnimation(hierarchy.selected(), animationSettings,
                                          &animationError)) {
                ui.setText("inspector-message", animationError);
                return;
            }
            (void)pushSceneSnapshot(before);
            panelsDirty = true;
            ui.setText("inspector-message",
                       animationSettings.present ? "Animation updated" : "Animation removed");
            ui.setText("status",
                       animationSettings.present ? "animation updated" : "animation removed");
        })) {
        std::fprintf(stderr, "editor animation handler failed\n");
    }
    if (!ui.onClick("apply-blend-tree", [&]() {
            hbn::editor::EditorAnimationBlendTreeSettings blendTreeSettings;
            int mode = 0;
            if (!parseBoolText(ui.value("blend-tree-present"), blendTreeSettings.present) ||
                !parseBoolText(ui.value("blend-tree-enabled"), blendTreeSettings.enabled) ||
                !parseBoolText(ui.value("blend-tree-sync"), blendTreeSettings.synchronizePhase) ||
                !parseIntegerText(ui.value("blend-tree-mode"), mode) || mode < 0 ||
                mode > static_cast<int>(hbn::AnimationBlendMode::Cartesian2D) ||
                !parseFloat(ui.value("blend-tree-param-x"), blendTreeSettings.parameterX) ||
                !parseFloat(ui.value("blend-tree-param-y"), blendTreeSettings.parameterY) ||
                !parseBlendSamples(ui.value("blend-tree-samples"), blendTreeSettings.samples)) {
                ui.setText("inspector-message", "invalid animation blend tree value");
                return;
            }
            blendTreeSettings.mode = static_cast<hbn::AnimationBlendMode>(mode);
            const std::vector<std::byte> before = captureScene();
            std::string blendTreeError;
            if (!inspector.applyAnimationBlendTree(hierarchy.selected(), blendTreeSettings,
                                                   &blendTreeError)) {
                ui.setText("inspector-message", blendTreeError);
                return;
            }
            (void)pushSceneSnapshot(before);
            panelsDirty = true;
            ui.setText("inspector-message", blendTreeSettings.present
                                                ? "Animation blend tree updated"
                                                : "Animation blend tree removed");
            ui.setText("status", blendTreeSettings.present ? "animation blend tree updated"
                                                           : "animation blend tree removed");
        })) {
        std::fprintf(stderr, "editor animation blend tree handler failed\n");
    }
    if (!ui.onClick("apply-animation-lod", [&]() {
            hbn::editor::EditorAnimationLODSettings lodSettings;
            int stride = 0;
            if (!parseBoolText(ui.value("lod-present"), lodSettings.present) ||
                !parseBoolText(ui.value("lod-enabled"), lodSettings.lod.enabled) ||
                !parseFloat(ui.value("lod-full"), lodSettings.lod.fullRateDistance) ||
                !parseFloat(ui.value("lod-half"), lodSettings.lod.halfRateDistance) ||
                !parseFloat(ui.value("lod-low"), lodSettings.lod.lowRateDistance) ||
                !parseFloat(ui.value("lod-cull"), lodSettings.lod.cullDistance) ||
                !parseIntegerText(ui.value("lod-stride"), stride) || stride < 0 || stride > 255) {
                ui.setText("inspector-message", "invalid animation LOD value");
                return;
            }
            lodSettings.lod.maxUpdateStride = static_cast<std::uint8_t>(stride);
            const std::vector<std::byte> before = captureScene();
            std::string lodError;
            if (!inspector.applyAnimationLOD(hierarchy.selected(), lodSettings, &lodError)) {
                ui.setText("inspector-message", lodError);
                return;
            }
            (void)pushSceneSnapshot(before);
            panelsDirty = true;
            ui.setText("inspector-message",
                       lodSettings.present ? "Animation LOD updated" : "Animation LOD removed");
            ui.setText("status",
                       lodSettings.present ? "animation LOD updated" : "animation LOD removed");
        })) {
        std::fprintf(stderr, "editor animation LOD handler failed\n");
    }
    if (!ui.onClick("apply-animation-ik", [&]() {
            hbn::editor::EditorAnimationIKSettings ik;
            if (!parseBoolText(ui.value("ik-rig-present"), ik.rigPresent) ||
                !parseRigBones(ui.value("ik-rig-bones"), ik.rig.bones) ||
                !parseBoolText(ui.value("ik-foot-present"), ik.footPresent) ||
                !parseBoolText(ui.value("ik-foot-enabled"), ik.foot.enabled) ||
                !parseBoolText(ui.value("ik-foot-ground"), ik.foot.useGroundQuery) ||
                !parseIKTarget(ui.value("ik-foot-left"), ik.foot.left) ||
                !parseIKTarget(ui.value("ik-foot-right"), ik.foot.right) ||
                !parseIntegerText(ui.value("ik-foot-mask"), ik.foot.groundLayerMask) ||
                !parseFloat(ui.value("ik-foot-step"), ik.foot.maxStepHeight) ||
                !parseFloat(ui.value("ik-foot-offset"), ik.foot.footOffset) ||
                !parseFloat(ui.value("ik-foot-hip"), ik.foot.hipOffset) ||
                !parseFloat(ui.value("ik-foot-weight"), ik.foot.weight) ||
                !parseBoolText(ui.value("ik-hand-present"), ik.handPresent) ||
                !parseBoolText(ui.value("ik-hand-enabled"), ik.hand.enabled) ||
                !parseIKTarget(ui.value("ik-hand-left"), ik.hand.left) ||
                !parseIKTarget(ui.value("ik-hand-right"), ik.hand.right) ||
                !parseFloat(ui.value("ik-hand-weight"), ik.hand.weight) ||
                !parseBoolText(ui.value("ik-lookat-present"), ik.lookAtPresent) ||
                !parseBoolText(ui.value("ik-lookat-enabled"), ik.lookAt.enabled) ||
                !parseIKTarget(ui.value("ik-lookat-target"), ik.lookAt.target) ||
                !parseFloat(ui.value("ik-lookat-body"), ik.lookAt.bodyWeight) ||
                !parseFloat(ui.value("ik-lookat-head"), ik.lookAt.headWeight) ||
                !parseFloat(ui.value("ik-lookat-eyes"), ik.lookAt.eyesWeight) ||
                !parseFloat(ui.value("ik-lookat-clamp"), ik.lookAt.clampWeight) ||
                !parseFloat(ui.value("ik-lookat-yaw"), ik.lookAt.maxYawDegrees) ||
                !parseFloat(ui.value("ik-lookat-pitch"), ik.lookAt.maxPitchDegrees)) {
                ui.setText("inspector-message", "invalid animation IK value");
                return;
            }
            const std::vector<std::byte> before = captureScene();
            std::string ikError;
            if (!inspector.applyAnimationIK(hierarchy.selected(), ik, &ikError)) {
                ui.setText("inspector-message", ikError);
                return;
            }
            (void)pushSceneSnapshot(before);
            panelsDirty = true;
            ui.setText("inspector-message", "Animation IK updated");
            ui.setText("status", "animation IK updated");
        })) {
        std::fprintf(stderr, "editor animation IK handler failed\n");
    }
    if (!ui.onClick("apply-morph", [&]() {
            hbn::editor::EditorMorphSettings morphSettings;
            if (!parseBoolText(ui.value("morph-present"), morphSettings.present) ||
                !parseFloatList(ui.value("morph-weights"), morphSettings.weights)) {
                ui.setText("inspector-message", "invalid morph weights");
                return;
            }
            const std::vector<std::byte> before = captureScene();
            std::string morphError;
            if (!inspector.applyMorph(hierarchy.selected(), morphSettings, &morphError)) {
                ui.setText("inspector-message", morphError);
                return;
            }
            (void)pushSceneSnapshot(before);
            panelsDirty = true;
            ui.setText("inspector-message",
                       morphSettings.present ? "Morph updated" : "Morph removed");
            ui.setText("status", morphSettings.present ? "morph updated" : "morph removed");
        })) {
        std::fprintf(stderr, "editor morph handler failed\n");
    }
    if (!ui.onClick("apply-audio-listener", [&]() {
            hbn::editor::EditorAudioListenerSettings listenerSettings;
            if (!parseBoolText(ui.value("listener-present"), listenerSettings.present) ||
                !parseBoolText(ui.value("listener-enabled"), listenerSettings.enabled)) {
                ui.setText("inspector-message", "invalid audio listener bool");
                return;
            }
            const std::vector<std::byte> before = captureScene();
            std::string listenerError;
            if (!inspector.applyAudioListener(hierarchy.selected(), listenerSettings,
                                              &listenerError)) {
                ui.setText("inspector-message", listenerError);
                return;
            }
            (void)pushSceneSnapshot(before);
            panelsDirty = true;
            ui.setText("inspector-message", listenerSettings.present ? "AudioListener updated"
                                                                     : "AudioListener removed");
            ui.setText("status", listenerSettings.present ? "audio listener updated"
                                                          : "audio listener removed");
        })) {
        std::fprintf(stderr, "editor audio listener handler failed\n");
    }
    if (!ui.onClick("apply-audio-reverb", [&]() {
            hbn::editor::EditorAudioReverbSettings reverbSettings;
            if (!parseBoolText(ui.value("reverb-present"), reverbSettings.present) ||
                !parseBoolText(ui.value("reverb-enabled"), reverbSettings.enabled)) {
                ui.setText("inspector-message", "invalid audio reverb bool");
                return;
            }
            int preset = 0;
            if (!parseIntegerText(ui.value("reverb-preset"), preset) || preset < 0 ||
                preset > static_cast<int>(hbn::AudioReverbPreset::Outdoor) ||
                !parseIntegerText(ui.value("reverb-priority"), reverbSettings.priority) ||
                !parseFloat(ui.value("reverb-transition"), reverbSettings.transitionSeconds) ||
                !parseFloat(ui.value("reverb-extents-x"), reverbSettings.halfExtents.x) ||
                !parseFloat(ui.value("reverb-extents-y"), reverbSettings.halfExtents.y) ||
                !parseFloat(ui.value("reverb-extents-z"), reverbSettings.halfExtents.z)) {
                ui.setText("inspector-message", "invalid audio reverb value");
                return;
            }
            reverbSettings.preset = static_cast<hbn::AudioReverbPreset>(preset);
            const std::vector<std::byte> before = captureScene();
            std::string reverbError;
            if (!inspector.applyAudioReverb(hierarchy.selected(), reverbSettings, &reverbError)) {
                ui.setText("inspector-message", reverbError);
                return;
            }
            (void)pushSceneSnapshot(before);
            panelsDirty = true;
            ui.setText("inspector-message", reverbSettings.present ? "AudioReverbZone updated"
                                                                   : "AudioReverbZone removed");
            ui.setText("status",
                       reverbSettings.present ? "audio reverb updated" : "audio reverb removed");
        })) {
        std::fprintf(stderr, "editor audio reverb handler failed\n");
    }
    if (!ui.onClick("vfx-from-asset", [&]() {
            const auto asset = assetBrowser.selected();
            if (!asset.has_value() || asset->type != "VfxEffectAsset") {
                ui.setText("inspector-message",
                           "select a VfxEffectAsset in the asset browser first");
                return;
            }
            ui.setValue("vfx-asset", asset->address);
            ui.setValue("vfx-present", "1");
            ui.setText("inspector-message", "vfx effect asset set from asset browser");
        })) {
        std::fprintf(stderr, "editor vfx asset handler failed\n");
    }
    if (!ui.onClick("vfx-save-asset", [&]() {
            if (options.assetsRoot.empty()) {
                ui.setText("inspector-message", "set --assets-root before saving a VFX asset");
                return;
            }
            std::string relative;
            std::string saveError;
            if (!assetDrop.saveVfxAsset(hierarchy.selected(), options.assetsRoot, &relative,
                                        &saveError)) {
                ui.setText("inspector-message", saveError);
                return;
            }
            refreshAssets();
            ui.setValue("vfx-asset", relative);
            panelsDirty = true;
            ui.setText("inspector-message", "vfx asset saved: " + relative);
            ui.setText("status", "vfx asset saved");
        })) {
        std::fprintf(stderr, "editor vfx asset save handler failed\n");
    }
    if (!ui.onClick("apply-vfx-emitter", [&]() {
            hbn::editor::EditorVfxEmitterSettings settings;
            if (!parseBoolText(ui.value("vfx-present"), settings.present) ||
                !parseBoolText(ui.value("vfx-looping"), settings.looping) ||
                !parseBoolText(ui.value("vfx-soft"), settings.softParticles) ||
                !parseBoolText(ui.value("vfx-unlit"), settings.unlit) ||
                !parseBoolText(ui.value("vfx-playing"), settings.playing) ||
                !parseBoolText(ui.value("vfx-play-on-awake"), settings.playOnAwake) ||
                !parseBoolText(ui.value("vfx-gpu-effect-desc"), settings.gpuUseEffectDesc)) {
                ui.setText("inspector-message", "invalid vfx bool");
                return;
            }
            std::uint32_t maxParticles = 0;
            std::uint32_t seed = 0;
            if (!parseIntegerText(ui.value("vfx-max-particles"), maxParticles) ||
                !parseIntegerText(ui.value("vfx-seed"), seed) ||
                !parseIntegerText(ui.value("vfx-sorting-layer"), settings.sortingLayer) ||
                !parseIntegerText(ui.value("vfx-sorting-order"), settings.sortingOrder) ||
                !parseIntegerText(ui.value("vfx-renderer-priority"), settings.rendererPriority)) {
                ui.setText("inspector-message", "invalid vfx integer value");
                return;
            }
            settings.maxParticles = maxParticles;
            settings.seed = seed;
            settings.effectName = ui.value("vfx-name");
            settings.assetPath = ui.value("vfx-asset");
            if (!parseFloat(ui.value("vfx-emission-rate"), settings.emissionRate) ||
                !parseFloat(ui.value("vfx-lifetime"), settings.lifetime) ||
                !parseFloat(ui.value("vfx-start-speed"), settings.startSpeed) ||
                !parseFloat(ui.value("vfx-gravity-x"), settings.gravity.x) ||
                !parseFloat(ui.value("vfx-gravity-y"), settings.gravity.y) ||
                !parseFloat(ui.value("vfx-gravity-z"), settings.gravity.z) ||
                !parseFloat(ui.value("vfx-size"), settings.size) ||
                !parseFloat(ui.value("vfx-duration"), settings.duration) ||
                !parseFloat(ui.value("vfx-color-r"), settings.color.x) ||
                !parseFloat(ui.value("vfx-color-g"), settings.color.y) ||
                !parseFloat(ui.value("vfx-color-b"), settings.color.z) ||
                !parseFloat(ui.value("vfx-color-a"), settings.color.w) ||
                !parseFloat(ui.value("vfx-color-start-r"), settings.colorStart.x) ||
                !parseFloat(ui.value("vfx-color-start-g"), settings.colorStart.y) ||
                !parseFloat(ui.value("vfx-color-start-b"), settings.colorStart.z) ||
                !parseFloat(ui.value("vfx-color-start-a"), settings.colorStart.w) ||
                !parseFloat(ui.value("vfx-color-end-r"), settings.colorEnd.x) ||
                !parseFloat(ui.value("vfx-color-end-g"), settings.colorEnd.y) ||
                !parseFloat(ui.value("vfx-color-end-b"), settings.colorEnd.z) ||
                !parseFloat(ui.value("vfx-color-end-a"), settings.colorEnd.w) ||
                !parseFloat(ui.value("vfx-size-start"), settings.sizeStart) ||
                !parseFloat(ui.value("vfx-size-end"), settings.sizeEnd) ||
                !parseFloat(ui.value("vfx-alpha-start"), settings.alphaStart) ||
                !parseFloat(ui.value("vfx-alpha-end"), settings.alphaEnd) ||
                !parseFloat(ui.value("vfx-emission-start"), settings.emissionStart) ||
                !parseFloat(ui.value("vfx-emission-end"), settings.emissionEnd) ||
                !parseFloat(ui.value("vfx-soft-distance"), settings.softDistance) ||
                !parseFloat(ui.value("vfx-play-rate"), settings.playRate)) {
                ui.setText("inspector-message", "invalid vfx numeric value");
                return;
            }
            const std::vector<std::byte> before = captureScene();
            std::string vfxError;
            if (!inspector.applyVfxEmitter(hierarchy.selected(), settings, &vfxError)) {
                ui.setText("inspector-message", vfxError);
                return;
            }
            (void)pushSceneSnapshot(before);
            panelsDirty = true;
            ui.setText("inspector-message",
                       settings.present ? "VfxEmitter updated" : "VfxEmitter removed");
            ui.setText("status", settings.present ? "vfx updated" : "vfx removed");
        })) {
        std::fprintf(stderr, "editor vfx emitter handler failed\n");
    }
    if (!ui.onClick("apply-script-properties", [&]() {
            std::vector<hbn::ScriptProperty> properties;
            if (!inspector.readScriptProperties(hierarchy.selected(), properties)) {
                ui.setText("inspector-message", "select an entity first");
                return;
            }
            if (properties.empty()) {
                ui.setText("inspector-message", "selected entity has no script properties");
                return;
            }
            for (std::size_t index = 0; index < properties.size(); ++index) {
                hbn::ScriptProperty& property = properties[index];
                const std::string text = ui.value("script-prop-" + std::to_string(index));
                switch (property.type) {
                case hbn::ScriptPropertyType::Bool:
                    if (!parseBoolText(text, property.boolValue)) {
                        ui.setText("inspector-message",
                                   "invalid bool for property " + property.name);
                        return;
                    }
                    break;
                case hbn::ScriptPropertyType::Int:
                    if (!parseIntegerText(text, property.intValue)) {
                        ui.setText("inspector-message",
                                   "invalid int for property " + property.name);
                        return;
                    }
                    break;
                case hbn::ScriptPropertyType::Float:
                    if (!parseFloat(text, property.floatValue)) {
                        ui.setText("inspector-message",
                                   "invalid float for property " + property.name);
                        return;
                    }
                    break;
                case hbn::ScriptPropertyType::String:
                    property.stringValue = text;
                    break;
                case hbn::ScriptPropertyType::Vec2:
                case hbn::ScriptPropertyType::Vec3:
                case hbn::ScriptPropertyType::Vec4: {
                    std::vector<float> values;
                    if (!parseFloatList(text, values)) {
                        ui.setText("inspector-message",
                                   "invalid vector for property " + property.name);
                        return;
                    }
                    const std::size_t expected =
                        property.type == hbn::ScriptPropertyType::Vec2
                            ? 2
                            : (property.type == hbn::ScriptPropertyType::Vec3 ? 3 : 4);
                    if (values.size() != expected) {
                        ui.setText("inspector-message",
                                   "vector size mismatch for property " + property.name);
                        return;
                    }
                    if (property.type == hbn::ScriptPropertyType::Vec2) {
                        property.vec2Value = {values[0], values[1]};
                    } else if (property.type == hbn::ScriptPropertyType::Vec3) {
                        property.vec3Value = {values[0], values[1], values[2]};
                    } else {
                        property.vec4Value = {values[0], values[1], values[2], values[3]};
                    }
                    break;
                }
                case hbn::ScriptPropertyType::Guid:
                    if (!parseAssetGuid(text, property.guidValue)) {
                        ui.setText("inspector-message",
                                   "invalid guid for property " + property.name);
                        return;
                    }
                    break;
                }
            }
            const std::vector<std::byte> before = captureScene();
            std::string propertiesError;
            if (!inspector.applyScriptProperties(hierarchy.selected(), properties,
                                                 &propertiesError)) {
                ui.setText("inspector-message", propertiesError);
                return;
            }
            (void)pushSceneSnapshot(before);
            panelsDirty = true;
            ui.setText("inspector-message", "script properties updated");
            ui.setText("status", "script properties updated");
        })) {
        std::fprintf(stderr, "editor script properties handler failed\n");
    }
    if (!ui.onClick("add-script-property", [&]() {
            hbn::ScriptPropertyType type = hbn::ScriptPropertyType::Bool;
            if (!scriptPropertyTypeFromText(ui.value("new-script-property-type"), type)) {
                ui.setText("inspector-message", "invalid script property type");
                return;
            }
            const std::vector<std::byte> before = captureScene();
            std::string propertyError;
            if (!inspector.addScriptProperty(hierarchy.selected(),
                                             ui.value("new-script-property-name"), type,
                                             &propertyError)) {
                ui.setText("inspector-message", propertyError);
                return;
            }
            (void)pushSceneSnapshot(before);
            panelsDirty = true;
            ui.setText("inspector-message", "script property added");
            ui.setText("status", "script property added");
        })) {
        std::fprintf(stderr, "editor add script property handler failed\n");
    }
    if (!ui.onClick("remove-script-property", [&]() {
            const std::vector<std::byte> before = captureScene();
            std::string propertyError;
            if (!inspector.removeScriptProperty(
                    hierarchy.selected(), ui.value("new-script-property-name"), &propertyError)) {
                ui.setText("inspector-message", propertyError);
                return;
            }
            (void)pushSceneSnapshot(before);
            panelsDirty = true;
            ui.setText("inspector-message", "script property removed");
            ui.setText("status", "script property removed");
        })) {
        std::fprintf(stderr, "editor remove script property handler failed\n");
    }
    const auto addComponentByType = [&](const std::string& type) {
        const std::vector<std::byte> before = captureScene();
        std::string componentError;
        if (!inspector.addComponent(hierarchy.selected(), type, &componentError)) {
            ui.setText("inspector-message", componentError);
            return;
        }
        (void)pushSceneSnapshot(before);
        panelsDirty = true;
        inspectorFocusSection = type;
        ui.setText("inspector-message", type + " added");
        ui.setText("status", type + " added");
    };
    const auto removeComponentByType = [&](const std::string& type) {
        const std::vector<std::byte> before = captureScene();
        std::string componentError;
        if (!inspector.removeComponent(hierarchy.selected(), type, &componentError)) {
            ui.setText("inspector-message", componentError);
            return;
        }
        (void)pushSceneSnapshot(before);
        panelsDirty = true;
        if (inspectorFocusSection == type) {
            inspectorFocusSection.clear();
        }
        ui.setText("inspector-message", type + " removed");
        ui.setText("status", type + " removed");
    };
    if (!ui.onClick("add-component", [&]() { addComponentByType(ui.value("component-type")); })) {
        std::fprintf(stderr, "editor add component handler failed\n");
    }
    if (!ui.onClick("remove-component",
                    [&]() { removeComponentByType(ui.value("component-type")); })) {
        std::fprintf(stderr, "editor remove component handler failed\n");
    }
    if (!ui.onClick("csharp-add-component",
                    [&]() { addComponentByType(ui.value("csharp-add-component-type")); })) {
        std::fprintf(stderr, "editor C# add component handler failed\n");
    }
    if (!ui.onClick("csharp-remove-component",
                    [&]() { removeComponentByType(ui.value("csharp-remove-component-type")); })) {
        std::fprintf(stderr, "editor C# remove component handler failed\n");
    }
    auto undoAction = [&]() {
        if (pie.active()) {
            ui.setText("inspector-message", "stop PIE before undo");
            return;
        }
        if (!history.undo()) {
            ui.setText("inspector-message", "nothing to undo");
            return;
        }
        normalizeSelection();
        ui.setText("inspector-message", "undo");
        ui.setText("status", "undo");
    };
    auto redoAction = [&]() {
        if (pie.active()) {
            ui.setText("inspector-message", "stop PIE before redo");
            return;
        }
        if (!history.redo()) {
            ui.setText("inspector-message", "nothing to redo");
            return;
        }
        normalizeSelection();
        ui.setText("inspector-message", "redo");
        ui.setText("status", "redo");
    };
    if (!ui.onClick("undo", undoAction)) {
        std::fprintf(stderr, "editor undo handler failed\n");
    }
    if (!ui.onClick("redo", redoAction)) {
        std::fprintf(stderr, "editor redo handler failed\n");
    }
    if (ui.onClick("compile", [&panel, &console, &ui, &refreshPanels]() {
            std::string compileError;
            const bool built = panel.compile(&compileError);
            ui.setText("status", built ? "build succeeded" : "build failed: " + compileError);
            ui.setText("log", buildLog(console, panel));
            refreshPanels();
        })) {
        ui.setText("status", serviceReady ? "ready to compile" : "script service unavailable");
    }

    if (!ui.onClick("watch-scripts", [&]() {
            if (panel.watching()) {
                panel.stopWatch();
                refreshWatchStatus();
                ui.setText("status", "script watch stopped");
                ui.setText("log", buildLog(console, panel));
                return;
            }
            startScriptWatch();
        })) {
        std::fprintf(stderr, "editor watch-scripts handler failed\n");
    }
    if (!ui.onClick("package-game", [&]() {
            packPanel.setOutputDirectory(ui.value("package-output"));
            ui.setText("package-status", "packaging...");
            std::string packError;
            const bool packaged = packPanel.package(&packError);
            ui.setText("package-status",
                       packaged ? "package succeeded: " + packPanel.config().outputDirectory
                                : "package failed: " + packError);
            ui.setText("status", packaged ? "package succeeded" : "package failed");
            ui.setText("log", buildLog(console, panel));
        })) {
        std::fprintf(stderr, "editor package-game handler failed\n");
    }
    if (options.scriptWatch) {
        startScriptWatch();
    }
    if (!startupSceneMessage.empty()) {
        ui.setText("status", startupSceneMessage);
        ui.setText("inspector-message", startupSceneMessage);
    }
    if (options.pieOnStart) {
        startPie();
    }

    hbg::WindowInput input;
    bool previousDown = false;
    float previousX = -1.0F;
    float previousY = -1.0F;
    int frame = 0;
    hbn::profile::FrameProfiler editorProfiler;
    if (const auto profileCvar = cvarRegistry.find("profile.enabled"); profileCvar.has_value()) {
        editorProfiler.setEnabled(profileCvar->value == "true");
    }
    cvarRegistry.addListener("profile.enabled",
                             [&editorProfiler](const hbn::diagnostics::CvarInfo& info) {
                                 editorProfiler.setEnabled(info.value == "true");
                             });
    hbn::profile::setActiveFrameProfiler(&editorProfiler);
    hbn::editor::EditorProfilerModel editorProfilerModel(&editorProfiler);
    hbn::editor::ProfilerWindow profilerWindow;
    auto lastFrame = std::chrono::steady_clock::now();
    std::uint16_t width = static_cast<std::uint16_t>(window.width());
    std::uint16_t height = static_cast<std::uint16_t>(window.height());
    float editorViewportX = 0.0F;
    float editorViewportY = 0.0F;
    float editorViewportWidth = static_cast<float>(width);
    float editorViewportHeight = static_cast<float>(height);
    bool editorViewportHovered = false;
    bool viewportDragging = false;
    bool viewportDragged = false;
    bool viewportOrbitDragging = false;
    float viewportLastX = 0.0f;
    float viewportLastY = 0.0f;
    float viewportOrbitLastX = 0.0f;
    float viewportOrbitLastY = 0.0f;
    bool boxSelecting = false;
    bool boxMoved = false;
    float boxStartX = 0.0f;
    float boxStartY = 0.0f;
    hbn::PersistentId hierarchyDragSource;
    float hierarchyPressX = 0.0f;
    float hierarchyPressY = 0.0f;
    bool hierarchyDragging = false;
    std::string assetDragAddress;
    float assetPressX = 0.0f;
    float assetPressY = 0.0f;
    bool assetDragging = false;
    int gizmoAxis = -1;
    bool gizmoMoved = false;
    float gizmoPressX = 0.0f;
    float gizmoPressY = 0.0f;
    hbn::editor::EditorTransform gizmoStartTransform;
    std::vector<GizmoStartTransform> gizmoStartTransforms;
    hbn::Vec3 gizmoOrigin{};
    std::vector<std::byte> gizmoBefore;
    const auto groundPoint = [&](const float mouseX, const float mouseY, hbn::Vec3& point) {
        if (editorViewportWidth <= 0.0F || editorViewportHeight <= 0.0F) {
            return false;
        }
        const hbn::editor::EditorViewportRay ray =
            viewportCamera.ray((mouseX - editorViewportX) / editorViewportWidth,
                               (mouseY - editorViewportY) / editorViewportHeight,
                               editorViewportWidth / editorViewportHeight, camera.yfov);
#if defined(HBN_EDITOR_HAS_TERRAIN)
        const auto& terrainAsset = terrainEditor.asset();
        const auto& terrainField = terrainEditor.heightfield();
        const hbn::Vec3 terrainOrigin = terrainEditor.origin();
        if (terrainField.resolution > 1 && terrainAsset.chunkSize > 0.0F &&
            terrainField.heights.size() >=
                static_cast<std::size_t>(terrainField.resolution) * terrainField.resolution) {
            const float minX = terrainOrigin.x;
            const float maxX = terrainOrigin.x + terrainAsset.chunkSize;
            const float minZ = terrainOrigin.z;
            const float maxZ = terrainOrigin.z + terrainAsset.chunkSize;
            float nearDistance = 0.0F;
            float farDistance = std::numeric_limits<float>::max();
            bool intersects = true;
            const auto slab = [&](const float origin, const float direction, const float low,
                                  const float high) {
                if (std::abs(direction) < 1.0e-6F) {
                    intersects = intersects && origin >= low && origin <= high;
                    return;
                }
                float first = (low - origin) / direction;
                float second = (high - origin) / direction;
                if (first > second) {
                    std::swap(first, second);
                }
                nearDistance = std::max(nearDistance, first);
                farDistance = std::min(farDistance, second);
                intersects = intersects && nearDistance <= farDistance;
            };
            slab(ray.origin.x, ray.direction.x, minX, maxX);
            slab(ray.origin.z, ray.direction.z, minZ, maxZ);
            const auto sampleTerrain = [&](const float x, const float z, float& height) {
                const float u = (x - terrainOrigin.x) / terrainAsset.chunkSize;
                const float v = (z - terrainOrigin.z) / terrainAsset.chunkSize;
                if (u < 0.0F || u > 1.0F || v < 0.0F || v > 1.0F) {
                    return false;
                }
                height = terrainField.sample(u, v) * terrainAsset.heightScale;
                return true;
            };
            const auto sampleRay = [&](const float distance, float& height) {
                return sampleTerrain(ray.origin.x + ray.direction.x * distance,
                                     ray.origin.z + ray.direction.z * distance, height);
            };
            if (intersects && farDistance > 0.0F) {
                const float step = std::max(
                    0.25F, terrainAsset.chunkSize /
                               static_cast<float>(std::max(terrainField.resolution - 1, 1U)) *
                               0.5F);
                float previousDistance = std::max(nearDistance, 0.0F);
                float previousHeight = 0.0F;
                if (sampleRay(previousDistance, previousHeight)) {
                    float previousDelta =
                        ray.origin.y + ray.direction.y * previousDistance - previousHeight;
                    if (previousDelta >= 0.0F) {
                        for (float distance = previousDistance + step; distance <= farDistance;
                             distance += step) {
                            float height = 0.0F;
                            if (!sampleRay(distance, height)) {
                                break;
                            }
                            const float delta = ray.origin.y + ray.direction.y * distance - height;
                            if (delta <= 0.0F) {
                                float low = previousDistance;
                                float high = distance;
                                for (std::uint32_t iteration = 0; iteration < 12; ++iteration) {
                                    const float middle = (low + high) * 0.5F;
                                    float middleHeight = 0.0F;
                                    if (!sampleRay(middle, middleHeight)) {
                                        break;
                                    }
                                    const float middleDelta =
                                        ray.origin.y + ray.direction.y * middle - middleHeight;
                                    if (middleDelta > 0.0F) {
                                        low = middle;
                                    } else {
                                        high = middle;
                                    }
                                }
                                point = hbn::Vec3{ray.origin.x + ray.direction.x * high, 0.0F,
                                                  ray.origin.z + ray.direction.z * high};
                                float hitHeight = 0.0F;
                                if (sampleTerrain(point.x, point.z, hitHeight)) {
                                    point.y = hitHeight;
                                }
                                return true;
                            }
                            previousDistance = distance;
                        }
                    }
                }
            }
        }
#endif
        return hbn::editor::groundPlaneHit(ray, 0.0F, point);
    };
    const auto pickViewportCpu = [&](const float mouseX, const float mouseY) {
        if (editorViewportWidth <= 0.0F || editorViewportHeight <= 0.0F || scene.objects.empty()) {
            return;
        }
        const hbn::editor::EditorViewportRay ray =
            viewportCamera.ray((mouseX - editorViewportX) / editorViewportWidth,
                               (mouseY - editorViewportY) / editorViewportHeight,
                               editorViewportWidth / editorViewportHeight, camera.yfov);
        std::size_t bestIndex = scene.objects.size();
        float bestDistance = std::numeric_limits<float>::max();
        for (std::size_t index = 0; index < scene.objects.size() && index < previewEntityIds.size();
             ++index) {
            const hbg::render::RenderObject& object = scene.objects[index];
            float aabbDistance = 0.0F;
            if (!hbn::editor::rayIntersectsAabb(ray, object.worldBounds.min, object.worldBounds.max,
                                                &aabbDistance)) {
                continue;
            }
            bool hit = true;
            float hitDistance = aabbDistance;
            if (object.meshIndex < scene.meshes.size()) {
                const hbg::asset::Mesh& mesh = scene.meshes[object.meshIndex];
                if (!mesh.vertices.empty() && mesh.indices.size() >= 3) {
                    const hbg::Mat4 inverseWorld = hbg::inverse(object.world);
                    hbn::editor::EditorViewportRay localRay;
                    localRay.origin = hbg::transformPoint(inverseWorld, ray.origin);
                    localRay.direction = {inverseWorld.values[0] * ray.direction.x +
                                              inverseWorld.values[4] * ray.direction.y +
                                              inverseWorld.values[8] * ray.direction.z,
                                          inverseWorld.values[1] * ray.direction.x +
                                              inverseWorld.values[5] * ray.direction.y +
                                              inverseWorld.values[9] * ray.direction.z,
                                          inverseWorld.values[2] * ray.direction.x +
                                              inverseWorld.values[6] * ray.direction.y +
                                              inverseWorld.values[10] * ray.direction.z};
                    hit = false;
                    hitDistance = std::numeric_limits<float>::max();
                    for (std::size_t triangle = 0; triangle + 2 < mesh.indices.size();
                         triangle += 3) {
                        const std::uint32_t i0 = mesh.indices[triangle];
                        const std::uint32_t i1 = mesh.indices[triangle + 1];
                        const std::uint32_t i2 = mesh.indices[triangle + 2];
                        if (i0 >= mesh.vertices.size() || i1 >= mesh.vertices.size() ||
                            i2 >= mesh.vertices.size()) {
                            continue;
                        }
                        float distance = 0.0F;
                        if (hbn::editor::rayIntersectsTriangle(
                                localRay, mesh.vertices[i0].position, mesh.vertices[i1].position,
                                mesh.vertices[i2].position, &distance) &&
                            distance < hitDistance) {
                            hit = true;
                            hitDistance = distance;
                        }
                    }
                }
            }
            if (hit && hitDistance < bestDistance) {
                bestDistance = hitDistance;
                bestIndex = index;
            }
        }
        if (bestIndex < previewEntityIds.size()) {
            const bool changed = (multiSelectEnabled || additiveSelection)
                                     ? hierarchy.toggleSelect(previewEntityIds[bestIndex])
                                     : hierarchy.select(previewEntityIds[bestIndex]);
            if (changed) {
                panelsDirty = true;
                ui.setText("inspector-message", "viewport selected entity");
                ui.setText("status", "viewport selection");
            }
        }
    };
    bool pickPending = false;
    float pickPendingX = 0.0f;
    float pickPendingY = 0.0f;
    int pickPendingFrames = 0;
    std::uint64_t lastPickSequence = 0;
    const auto requestViewportPick = [&](const float mouseX, const float mouseY) {
        if (editorViewportWidth <= 0.0F || editorViewportHeight <= 0.0F ||
            previewEntityIds.empty()) {
            return;
        }
        pickPending = true;
        pickPendingX = mouseX;
        pickPendingY = mouseY;
        pickPendingFrames = 0;
        lastPickSequence = device.pickResult().sequence;
        device.requestPick((mouseX - editorViewportX) / editorViewportWidth,
                           (mouseY - editorViewportY) / editorViewportHeight,
                           static_cast<std::uint32_t>(
                               std::min<std::size_t>(previewEntityIds.size(), 0xffffffffu)));
    };
    const auto projectBounds = [&](const hbg::Bounds& bounds, float& minX, float& minY, float& maxX,
                                   float& maxY) {
        if (editorViewportWidth <= 0.0F || editorViewportHeight <= 0.0F) {
            return false;
        }
        const hbg::Mat4 view = hbg::inverse(camera.world);
        const hbg::Mat4 projection =
            hbg::perspectiveRH(camera.yfov, camera.aspect, camera.nearClip, camera.farClip, true);
        const hbg::Mat4 viewProjection = projection * view;
        const hbg::Vec3 corners[8] = {
            {bounds.min.x, bounds.min.y, bounds.min.z}, {bounds.max.x, bounds.min.y, bounds.min.z},
            {bounds.min.x, bounds.max.y, bounds.min.z}, {bounds.max.x, bounds.max.y, bounds.min.z},
            {bounds.min.x, bounds.min.y, bounds.max.z}, {bounds.max.x, bounds.min.y, bounds.max.z},
            {bounds.min.x, bounds.max.y, bounds.max.z}, {bounds.max.x, bounds.max.y, bounds.max.z}};
        bool initialized = false;
        for (const hbg::Vec3& point : corners) {
            const float clipX = viewProjection.values[0] * point.x +
                                viewProjection.values[4] * point.y +
                                viewProjection.values[8] * point.z + viewProjection.values[12];
            const float clipY = viewProjection.values[1] * point.x +
                                viewProjection.values[5] * point.y +
                                viewProjection.values[9] * point.z + viewProjection.values[13];
            const float clipW = viewProjection.values[3] * point.x +
                                viewProjection.values[7] * point.y +
                                viewProjection.values[11] * point.z + viewProjection.values[15];
            if (!(clipW > 1.0e-4F)) {
                return false;
            }
            const float screenX =
                editorViewportX + (clipX / clipW * 0.5F + 0.5F) * editorViewportWidth;
            const float screenY =
                editorViewportY + (1.0F - (clipY / clipW * 0.5F + 0.5F)) * editorViewportHeight;
            if (!initialized) {
                minX = maxX = screenX;
                minY = maxY = screenY;
                initialized = true;
            } else {
                minX = std::min(minX, screenX);
                minY = std::min(minY, screenY);
                maxX = std::max(maxX, screenX);
                maxY = std::max(maxY, screenY);
            }
        }
        return initialized;
    };
    const auto projectPoint = [&](const hbn::Vec3& point, ImVec2& screen) {
        if (editorViewportWidth <= 0.0F || editorViewportHeight <= 0.0F) {
            return false;
        }
        const hbg::Mat4 view = hbg::inverse(camera.world);
        const hbg::Mat4 projection =
            hbg::perspectiveRH(camera.yfov, camera.aspect, camera.nearClip, camera.farClip, true);
        const hbg::Mat4 viewProjection = projection * view;
        const hbg::Vec3 source{point.x, point.y, point.z};
        const float clipX = viewProjection.values[0] * source.x +
                            viewProjection.values[4] * source.y +
                            viewProjection.values[8] * source.z + viewProjection.values[12];
        const float clipY = viewProjection.values[1] * source.x +
                            viewProjection.values[5] * source.y +
                            viewProjection.values[9] * source.z + viewProjection.values[13];
        const float clipW = viewProjection.values[3] * source.x +
                            viewProjection.values[7] * source.y +
                            viewProjection.values[11] * source.z + viewProjection.values[15];
        if (!(clipW > 1.0e-4F)) {
            return false;
        }
        screen.x = editorViewportX + (clipX / clipW * 0.5F + 0.5F) * editorViewportWidth;
        screen.y = editorViewportY + (1.0F - (clipY / clipW * 0.5F + 0.5F)) * editorViewportHeight;
        return true;
    };
    const auto selectInBox = [&](const float x0, const float y0, const float x1, const float y1) {
        const float minX = std::min(x0, x1);
        const float minY = std::min(y0, y1);
        const float maxX = std::max(x0, x1);
        const float maxY = std::max(y0, y1);
        std::vector<hbn::PersistentId> hits;
        for (std::size_t index = 0; index < scene.objects.size() && index < previewEntityIds.size();
             ++index) {
            float entityMinX = 0.0F;
            float entityMinY = 0.0F;
            float entityMaxX = 0.0F;
            float entityMaxY = 0.0F;
            if (!projectBounds(scene.objects[index].worldBounds, entityMinX, entityMinY, entityMaxX,
                               entityMaxY)) {
                continue;
            }
            if (entityMaxX >= minX && entityMinX <= maxX && entityMaxY >= minY &&
                entityMinY <= maxY) {
                hits.push_back(previewEntityIds[index]);
            }
        }
        if (!additiveSelection) {
            hierarchy.clearSelection();
        }
        if (!hits.empty()) {
            if (!additiveSelection) {
                (void)hierarchy.select(hits.front());
            }
            const std::size_t first = additiveSelection ? 0 : 1;
            for (std::size_t index = first; index < hits.size(); ++index) {
                (void)hierarchy.toggleSelect(hits[index]);
            }
        }
        panelsDirty = true;
        const std::string message = "box selected " + std::to_string(hits.size()) + " entities";
        ui.setText("inspector-message", message);
        ui.setText("status", message);
    };
    const auto pickGizmoAxis = [&](const float mouseX, const float mouseY) {
        if (pie.active() || gizmoMode == GizmoMode::Select) {
            return -1;
        }
        hbn::editor::EditorTransform transform;
        if (!inspector.read(hierarchy.selected(), transform)) {
            return -1;
        }
        if (editorViewportWidth <= 0.0F || editorViewportHeight <= 0.0F) {
            return -1;
        }
        const hbn::editor::EditorViewportRay ray =
            viewportCamera.ray((mouseX - editorViewportX) / editorViewportWidth,
                               (mouseY - editorViewportY) / editorViewportHeight,
                               editorViewportWidth / editorViewportHeight, camera.yfov);
        for (int axis = 0; axis < 3; ++axis) {
            hbn::Vec3 direction{axis == 0 ? 1.0F : 0.0F, axis == 1 ? 1.0F : 0.0F,
                                axis == 2 ? 1.0F : 0.0F};
            if (gizmoSpace == GizmoSpace::Local) {
                direction = hbn::editor::rotateVector(transform.rotation, direction);
            }
            const hbg::Bounds bounds = editorGizmoBounds(selectedGizmoOrigin(), direction);
            if (hbn::editor::rayIntersectsAabb(ray, bounds.min, bounds.max)) {
                return axis;
            }
        }
        return -1;
    };
    const auto applyGizmoDrag = [&](const float mouseX, const float mouseY, const int axis) {
        if (gizmoMode == GizmoMode::Select) {
            return;
        }
        const hbn::Vec3 position = viewportCamera.position();
        const hbn::Vec3 target = viewportCamera.target();
        const hbn::Vec3 forward =
            normalize3({target.x - position.x, target.y - position.y, target.z - position.z});
        const hbn::Vec3 worldUp{0.0F, 1.0F, 0.0F};
        const hbn::Vec3 right = normalize3(cross3(forward, worldUp));
        const hbn::Vec3 up = cross3(right, forward);
        hbn::Vec3 axisWorld{};
        if (axis == 0) {
            axisWorld.x = 1.0F;
        } else if (axis == 1) {
            axisWorld.y = 1.0F;
        } else {
            axisWorld.z = 1.0F;
        }
        if (gizmoSpace == GizmoSpace::Local) {
            axisWorld = hbn::editor::rotateVector(gizmoStartTransform.rotation, axisWorld);
        }
        const float screenX = dot3(axisWorld, right);
        const float screenY = dot3(axisWorld, up);
        const float dx = mouseX - gizmoPressX;
        const float dy = mouseY - gizmoPressY;
        const bool snapping = input.keyShift;
        float distance = 0.0F;
        if (gizmoMode != GizmoMode::Rotate) {
            const float denominator = screenX * screenX + screenY * screenY;
            if (!(denominator > 1.0e-4F) || editorViewportHeight <= 0.0F) {
                return;
            }
            const float unitsPerPixel = 2.0F * viewportCamera.distance() *
                                        std::tan(camera.yfov * 0.5F) / editorViewportHeight;
            const float distancePixels = (dx * screenX - dy * screenY) / denominator;
            distance = distancePixels * unitsPerPixel;
            if (snapping) {
                distance = std::round(distance / 0.5F) * 0.5F;
            }
        }
        if (gizmoStartTransforms.empty()) {
            return;
        }
        float factor = 1.0F;
        float angle = 0.0F;
        bool moved = false;
        if (gizmoMode == GizmoMode::Translate) {
            moved = std::abs(distance) > 1.0e-4F;
        } else if (gizmoMode == GizmoMode::Scale) {
            factor = std::clamp(1.0F + distance * 0.5F, 0.01F, 100.0F);
            if (snapping) {
                factor = std::round(factor / 0.1F) * 0.1F;
            }
            moved = std::abs(factor - 1.0F) > 1.0e-4F;
        } else {
            angle = -dx * 0.01F;
            if (snapping) {
                const float step = 15.0F * 3.14159265358979323846F / 180.0F;
                angle = std::round(angle / step) * step;
            }
            moved = std::abs(angle) > 1.0e-4F;
        }
        const hbn::Quat deltaRotation =
            hbn::editor::rotateQuaternionAroundAxis(hbn::Quat::identity(), axisWorld, angle);
        bool applied = false;
        std::string dragError;
        for (const GizmoStartTransform& start : gizmoStartTransforms) {
            hbn::editor::EditorTransform transform = start.transform;
            if (gizmoMode == GizmoMode::Translate) {
                transform.position.x += axisWorld.x * distance;
                transform.position.y += axisWorld.y * distance;
                transform.position.z += axisWorld.z * distance;
            } else if (gizmoMode == GizmoMode::Scale) {
                if (axis == 0) {
                    transform.scale.x = std::max(0.01F, start.transform.scale.x * factor);
                } else if (axis == 1) {
                    transform.scale.y = std::max(0.01F, start.transform.scale.y * factor);
                } else {
                    transform.scale.z = std::max(0.01F, start.transform.scale.z * factor);
                }
                const hbn::Vec3 offset{start.transform.position.x - gizmoOrigin.x,
                                       start.transform.position.y - gizmoOrigin.y,
                                       start.transform.position.z - gizmoOrigin.z};
                const float along = dot3(offset, axisWorld);
                transform.position.x += axisWorld.x * along * (factor - 1.0F);
                transform.position.y += axisWorld.y * along * (factor - 1.0F);
                transform.position.z += axisWorld.z * along * (factor - 1.0F);
            } else {
                const hbn::Vec3 offset{start.transform.position.x - gizmoOrigin.x,
                                       start.transform.position.y - gizmoOrigin.y,
                                       start.transform.position.z - gizmoOrigin.z};
                const hbn::Vec3 rotated = hbn::editor::rotateVector(deltaRotation, offset);
                transform.position = {gizmoOrigin.x + rotated.x, gizmoOrigin.y + rotated.y,
                                      gizmoOrigin.z + rotated.z};
                transform.rotation = hbn::editor::rotateQuaternionAroundAxis(
                    start.transform.rotation, axisWorld, angle);
            }
            if (inspector.apply(start.id, transform, &dragError)) {
                applied = true;
            }
        }
        if (applied) {
            gizmoMoved = moved;
            panelsDirty = true;
            ui.setText("inspector-message", "gizmo drag");
        } else {
            ui.setText("inspector-message", dragError);
        }
    };
    const std::filesystem::path editorLayoutPath =
        std::filesystem::current_path() / "editor-layout.ini";
    const std::string editorLayoutPathString = editorLayoutPath.string();
    std::error_code editorLayoutError;
    const bool editorLayoutFileExists =
        std::filesystem::exists(editorLayoutPath, editorLayoutError) && !editorLayoutError;
    bool editorLayoutInitialized = editorLayoutFileExists;
    bool editorResetLayoutRequested = false;
    bool showPanelsWindow = true;
    bool showInspectorWindow = true;
    bool showProfilerWindow = true;
    bool showViewportWindow = true;
    bool showCSharpToolsWindow = true;
#if defined(HBN_HAS_HBG)
    std::uint64_t lastViewportTextureId = 0;
#endif

    hbn::editor::CSharpEditorUiHost csharpUiHost;
    bool csharpUiReady = false;
    std::string csharpUiStatus = "C# editor UI unavailable";
    hbn::PersistentId lastCSharpSelectedId;
#if defined(HBN_EDITOR_HAS_CSHARP_UI)
    {
        const std::filesystem::path assemblyPath =
            options.editorUiAssembly.empty() ? executableDirectory / "Hobi.Editor.UI.dll"
                                             : std::filesystem::path(options.editorUiAssembly);
        const std::filesystem::path hostAssemblyPath =
            options.editorUiHostAssembly.empty()
                ? executableDirectory / "Hobi.Editor.UI.Bootstrap.dll"
                : std::filesystem::path(options.editorUiHostAssembly);
        const std::filesystem::path runtimeConfigPath =
            options.editorUiRuntimeConfig.empty()
                ? hostAssemblyPath.parent_path() /
                      (hostAssemblyPath.stem().string() + ".runtimeconfig.json")
                : std::filesystem::path(options.editorUiRuntimeConfig);
        std::error_code fileError;
        const bool uiAssemblyExists = std::filesystem::exists(assemblyPath, fileError);
        const bool hostAssemblyExists = std::filesystem::exists(hostAssemblyPath, fileError);
        const bool runtimeConfigExists = std::filesystem::exists(runtimeConfigPath, fileError);
        if (uiAssemblyExists && hostAssemblyExists && runtimeConfigExists) {
            std::string initError;
            csharpUiReady =
                csharpUiHost.initialize(assemblyPath.string(), hostAssemblyPath.string(),
                                        runtimeConfigPath.string(), &initError);
            csharpUiStatus = csharpUiReady ? "C# editor UI ready" : "C# editor UI: " + initError;
        } else {
            const std::filesystem::path missingPath =
                !uiAssemblyExists ? assemblyPath
                                  : (!hostAssemblyExists ? hostAssemblyPath : runtimeConfigPath);
            csharpUiStatus = "C# editor UI: missing " + missingPath.string();
        }
        std::fprintf(stderr, "%s\n", csharpUiStatus.c_str());
    }
#endif

    hbg::DebugUI debugUi;
    bool debugUiReady = false;
    if (device.resources() != nullptr && device.shaderLibrary() != nullptr &&
        debugUi.init(*device.resources(), *device.shaderLibrary())) {
        if (ImGui::GetCurrentContext() != nullptr) {
            ImGuiIO& io = ImGui::GetIO();
            io.ConfigFlags |= ImGuiConfigFlags_DockingEnable;
            io.IniFilename = editorLayoutPathString.c_str();
            if (editorLayoutFileExists) {
                ImGui::LoadIniSettingsFromDisk(editorLayoutPathString.c_str());
            }
        }
        if (!startupFontPath.empty()) {
            std::string fontError;
            if (!applyEditorFont(startupFontPath, &fontError)) {
                std::fprintf(stderr, "%s; falling back to English\n", fontError.c_str());
                if (editorLanguageUsesCjk(hbn::editor::editorLanguage())) {
                    std::string fallbackError;
                    hbn::editor::setEditorLanguage("en", options.editorL10nPath, &fallbackError);
                    glfwSetWindowTitle(window.glfwWindow(), editorWindowTitle.c_str());
                }
                startupLanguageUsable = false;
            }
        }
        if (persistLanguage && startupLanguageUsable) {
            editorSettings.language = hbn::editor::editorLanguage();
            std::string saveError;
            if (!hbn::editor::saveEditorSettings(settingsPathString, editorSettings, &saveError)) {
                std::fprintf(stderr, "editor settings save failed: %s\n", saveError.c_str());
            }
        }
        debugUi.setDockingEnabled(false);
        debugUi.setVisible(false);
        const auto setConsoleInput = [&](const std::string_view text) {
            const std::size_t count = std::min(text.size(), consoleCommandInput.size() - 1);
            consoleCommandInput.fill('\0');
            std::copy_n(text.begin(), count, consoleCommandInput.begin());
        };
        const auto refreshAfterConsoleWrite = [&]() {
            panelsDirty = true;
            normalizeSelection();
            syncEditorScene();
            refreshStats();
        };
        const auto executeConsoleCommand = [&](const bool dryRun) {
            const std::string line(consoleCommandInput.data());
            std::string_view trimmed = line;
            while (!trimmed.empty() &&
                   std::isspace(static_cast<unsigned char>(trimmed.front())) != 0) {
                trimmed.remove_prefix(1);
            }
            if (trimmed.empty()) {
                return;
            }
            std::string_view token = trimmed;
            const std::size_t space = token.find_first_of(" \t");
            if (space != std::string_view::npos) {
                token = token.substr(0, space);
            }
            if (dryRun && editorConsoleCommands.isWriteCommand(token)) {
                consoleCommandStatus = "dry run: write command not executed";
                ui.setText("status", consoleCommandStatus);
                return;
            }
            const hbn::diagnostics::ConsoleResult result = consoleService.execute(line);
            consoleCommandStatus =
                result.ok ? (result.text.empty() ? std::string("ok") : result.text) : result.error;
            if (result.ok) {
                consoleCommandInput.fill('\0');
                consoleHistoryIndex = -1;
                if (editorConsoleCommands.isWriteCommand(token)) {
                    refreshAfterConsoleWrite();
                }
            }
            ui.setText("status", consoleCommandStatus);
        };
        const auto executeConsoleBatch = [&](const bool dryRun) {
            const std::string input(consoleBatchInput.data());
            hbn::editor::EditorConsoleBatchOptions options;
            options.dryRun = dryRun;
            options.continueOnError = consoleBatchContinueOnError;
            const hbn::editor::EditorConsoleBatchResult result =
                hbn::editor::runEditorConsoleBatch(input, consoleService, options);
            if (result.lines.empty() && result.ok) {
                consoleBatchStatus = "batch: no commands";
            } else if (result.ok) {
                consoleBatchStatus = "batch: applied " + std::to_string(result.applied);
                if (result.skipped > 0) {
                    consoleBatchStatus += ", skipped " + std::to_string(result.skipped);
                }
            } else {
                consoleBatchStatus = "batch: applied " + std::to_string(result.applied);
                if (result.skipped > 0) {
                    consoleBatchStatus += ", skipped " + std::to_string(result.skipped);
                }
                consoleBatchStatus += ", failed at line " + std::to_string(result.failedLine);
                if (!result.error.empty()) {
                    consoleBatchStatus += ": " + result.error;
                }
            }
            if (result.mutated) {
                refreshAfterConsoleWrite();
            }
            ui.setText("status", consoleBatchStatus);
        };
        debugUi.setEditorPanel([&]() {
            HBN_PROFILE_SCOPE("editor.ui", hbn::profile::ProfileCategory::Editor);
            const ImGuiWindowFlags toolbarFlags =
                ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoCollapse |
                ImGuiWindowFlags_NoDocking;
            const ImGuiWindowFlags panelFlags = ImGuiWindowFlags_NoCollapse;
            const float windowWidth = static_cast<float>(width);
            const float windowHeight = static_cast<float>(height);

            const auto row3 = [&](const char* label, std::string_view x, std::string_view y,
                                  std::string_view z) {
                ImGui::TextUnformatted(tr(label));
                ImGui::SameLine();
                editorInputText(ui, x, 60.0F);
                ImGui::SameLine();
                editorInputText(ui, y, 60.0F);
                ImGui::SameLine();
                editorInputText(ui, z, 60.0F);
            };
            const auto row2 = [&](const char* label, std::string_view x, std::string_view y,
                                  const float fieldWidth) {
                ImGui::TextUnformatted(tr(label));
                ImGui::SameLine();
                editorInputText(ui, x, fieldWidth);
                ImGui::SameLine();
                editorInputText(ui, y, fieldWidth);
            };

            ui.hoveredElement.clear();

            const auto warmFontAtlas = []() {
                ImGui::GetForegroundDrawList()->AddText(
                    ImVec2(0.0F, 0.0F), IM_COL32(255, 255, 255, 1),
                    " !\"#$%&'()*+,-./0123456789:;<=>?@ABCDEFGHIJKLMNOPQRSTUVWXYZ[\\]^_`"
                    "abcdefghijklmnopqrstuvwxyz{|}~");
            };
            if (frame == 0) {
                warmFontAtlas();
            }

            float menuBarHeight = 0.0F;
            if (ImGui::BeginMainMenuBar()) {
                menuBarHeight = ImGui::GetWindowSize().y;
                if (ImGui::BeginMenu(tr("File"))) {
                    if (ImGui::MenuItem(tr("New scene"))) {
                        ui.invoke("new-scene");
                    }
                    if (ImGui::MenuItem(tr("Open scene"), "Ctrl+O")) {
                        ui.invoke("load-scene");
                    }
                    if (ImGui::MenuItem(tr("Save scene"), "Ctrl+S")) {
                        ui.invoke("save-scene");
                    }
                    ImGui::Separator();
                    if (ImGui::MenuItem(tr("Exit"))) {
                        if (window.glfwWindow() != nullptr) {
                            glfwSetWindowShouldClose(window.glfwWindow(), GLFW_TRUE);
                        }
                    }
                    ImGui::EndMenu();
                }
                if (ImGui::BeginMenu(tr("Edit"))) {
                    if (ImGui::MenuItem(tr("Undo"), "Ctrl+Z")) {
                        ui.invoke("undo");
                    }
                    if (ImGui::MenuItem(tr("Redo"), "Ctrl+Y")) {
                        ui.invoke("redo");
                    }
                    ImGui::Separator();
                    if (ImGui::MenuItem(tr("Duplicate"), "Ctrl+D")) {
                        ui.invoke("duplicate-entity");
                    }
                    if (ImGui::MenuItem(tr("Delete"), "Delete")) {
                        ui.invoke("delete-entity");
                    }
                    ImGui::EndMenu();
                }
                if (ImGui::BeginMenu(tr("View"))) {
#if defined(HBN_HAS_HBG)
                    ImGui::MenuItem(tr("Viewport"), nullptr, &showViewportWindow);
#endif
                    ImGui::MenuItem(tr("Panels"), nullptr, &showPanelsWindow);
                    ImGui::MenuItem(tr("Inspector"), nullptr, &showInspectorWindow);
                    ImGui::MenuItem(tr("Profiler"), nullptr, &showProfilerWindow);
                    ImGui::MenuItem(tr("C# Tools"), nullptr, &showCSharpToolsWindow);
                    if (ImGui::MenuItem(tr("Animator"), nullptr, animatorEditorWindow.visible())) {
                        animatorEditorWindow.setVisible(!animatorEditorWindow.visible());
                    }
                    if (ImGui::MenuItem(tr("Clip"), nullptr, clipEditorWindow.visible())) {
                        clipEditorWindow.setVisible(!clipEditorWindow.visible());
                    }
                    if (ImGui::MenuItem(tr("Avatar Mask"), nullptr,
                                        avatarMaskEditorWindow.visible())) {
                        avatarMaskEditorWindow.setVisible(!avatarMaskEditorWindow.visible());
                    }
#if defined(HBN_HAS_PHYSICS2D)
                    ImGui::MenuItem(tr("2D physics gizmos"), nullptr, &showPhysics2DGizmos);
                    if (ImGui::MenuItem(tr("2D continuous collision"), nullptr,
                                        &physics2DContinuous)) {
                        if (piePhysics2D != nullptr) {
                            piePhysics2D->setContinuousCollision(physics2DContinuous);
                        }
                    }
#endif
                    if (ImGui::MenuItem(tr("Debug Draw"), nullptr, &showDebugDraw)) {
                        cvarRegistry.set("debugdraw.enabled", showDebugDraw ? "true" : "false");
                    }
                    ImGui::MenuItem(tr("Renderer debug (F1)"), nullptr, false, false);
                    ImGui::Separator();
                    if (ImGui::MenuItem(tr("Reset layout"))) {
                        editorResetLayoutRequested = true;
                        showViewportWindow = true;
                        showPanelsWindow = true;
                        showInspectorWindow = true;
                        showProfilerWindow = true;
                        showCSharpToolsWindow = true;
                    }
                    ImGui::EndMenu();
                }
                if (ImGui::BeginMenu(tr("Play"))) {
                    if (ImGui::MenuItem(tr("Play"), "F5")) {
                        ui.invoke("play");
                    }
                    if (ImGui::MenuItem(tr("Stop"), "Shift+F5")) {
                        ui.invoke("stop");
                    }
                    ImGui::EndMenu();
                }
                if (ImGui::BeginMenu(tr("Tools"))) {
                    if (ImGui::MenuItem(tr("Compile scripts"))) {
                        ui.invoke("compile");
                    }
                    if (ImGui::MenuItem(tr("Watch scripts"))) {
                        ui.invoke("watch-scripts");
                    }
                    ImGui::Separator();
                    if (ImGui::MenuItem(tr("Capture GPU frame"), "Ctrl+F11", false,
                                        device.initialized() && device.gpuCaptureAvailable())) {
                        std::string captureError;
                        captureGpuFrame(&captureError);
                    }
                    ImGui::Separator();
                    if (ImGui::MenuItem(tr("Sprite editor"))) {
                        ui.invoke("open-sprite-editor");
                    }
                    if (ImGui::MenuItem(tr("Timeline editor"))) {
                        timelineEditorWindow.setVisible(true);
                    }
                    if (ImGui::MenuItem(tr("Animator editor"))) {
                        animatorEditorWindow.setVisible(true);
                    }
                    if (ImGui::MenuItem(tr("Clip editor"))) {
                        clipEditorWindow.setVisible(true);
                    }
                    if (ImGui::MenuItem(tr("Avatar Mask editor"))) {
                        avatarMaskEditorWindow.setVisible(true);
                    }
                    if (ImGui::MenuItem(tr("Package"))) {
                        ui.invoke("package-game");
                    }
                    ImGui::EndMenu();
                }
                if (ImGui::BeginMenu(tr("Help"))) {
                    ImGui::MenuItem(tr("hobi_new editor"), nullptr, false, false);
                    ImGui::EndMenu();
                }
                ImGui::EndMainMenuBar();
            }

            const float dockTop = menuBarHeight + kEditorToolbarHeight;
            const float dockHeight = std::max(0.0F, windowHeight - dockTop);
            ImGui::SetNextWindowPos(ImVec2(0.0F, dockTop));
            ImGui::SetNextWindowSize(ImVec2(windowWidth, dockHeight));
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0F, 0.0F));
            ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0F);
            ImGui::Begin("##editor-dockspace", nullptr,
                         ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
                             ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse |
                             ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse |
                             ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoDocking |
                             ImGuiWindowFlags_NoBringToFrontOnFocus);
            const ImGuiID dockspaceId = ImGui::GetID("EditorDockSpace");
            const ImVec2 dockSize = ImGui::GetContentRegionAvail();
            ImGuiDockNodeFlags dockFlags = ImGuiDockNodeFlags_None;
#if !defined(HBN_HAS_HBG)
            dockFlags |= ImGuiDockNodeFlags_PassthruCentralNode;
#endif
            ImGui::DockSpace(dockspaceId, ImVec2(0.0F, 0.0F), dockFlags);
            if (editorResetLayoutRequested || !editorLayoutInitialized) {
                ImGui::DockBuilderRemoveNode(dockspaceId);
                ImGui::DockBuilderAddNode(
                    dockspaceId, static_cast<ImGuiDockNodeFlags>(ImGuiDockNodeFlags_DockSpace));
                ImGui::DockBuilderSetNodeSize(dockspaceId, dockSize);
                ImGuiID centerId = dockspaceId;
                ImGuiID rightId = ImGui::DockBuilderSplitNode(centerId, ImGuiDir_Right, 0.38F,
                                                              nullptr, &centerId);
                const ImGuiID inspectorId =
                    ImGui::DockBuilderSplitNode(rightId, ImGuiDir_Down, 0.45F, nullptr, &rightId);
#if defined(HBN_HAS_HBG)
                ImGui::DockBuilderDockWindow("Viewport", centerId);
#endif
                ImGui::DockBuilderDockWindow("Panels", rightId);
                ImGui::DockBuilderDockWindow("C# Tools", rightId);
                ImGui::DockBuilderDockWindow(hbn::editor::trId("Animator", "Animator").c_str(),
                                             rightId);
                ImGui::DockBuilderDockWindow(hbn::editor::trId("Clip", "Clip").c_str(), rightId);
                ImGui::DockBuilderDockWindow(hbn::editor::trId("Avatar Mask", "AvatarMask").c_str(),
                                             rightId);
                ImGui::DockBuilderDockWindow("Inspector", inspectorId);
                ImGui::DockBuilderDockWindow("Profiler", inspectorId);
                ImGui::DockBuilderFinish(dockspaceId);
                editorLayoutInitialized = true;
                editorResetLayoutRequested = false;
            }
            editorViewportX = 0.0F;
            editorViewportY = dockTop;
            editorViewportWidth = windowWidth;
            editorViewportHeight = dockHeight;
            ImGui::End();
            ImGui::PopStyleVar(2);

#if defined(HBN_HAS_HBG)
            if (showViewportWindow) {
                ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0F, 0.0F));
                if (ImGui::Begin(trId("Viewport", "Viewport").c_str(), &showViewportWindow,
                                 panelFlags | ImGuiWindowFlags_NoScrollbar |
                                     ImGuiWindowFlags_NoScrollWithMouse)) {
                    const ImVec2 available = ImGui::GetContentRegionAvail();
                    const std::uint16_t targetWidth =
                        static_cast<std::uint16_t>(std::max(1.0F, available.x));
                    const std::uint16_t targetHeight =
                        static_cast<std::uint16_t>(std::max(1.0F, available.y));
                    if (device.setViewportRenderTarget(targetWidth, targetHeight)) {
                        const std::uint64_t textureId = device.viewportTextureId();
                        if (textureId != lastViewportTextureId) {
                            debugUi.clearExternalTexture(lastViewportTextureId);
                            lastViewportTextureId = textureId;
                        }
                        debugUi.setExternalTexture(textureId, device.viewportTextureHandle());
                        ImGui::Image(ImTextureRef(static_cast<ImTextureID>(textureId)), available);
                        const ImVec2 imageMin = ImGui::GetItemRectMin();
                        const ImVec2 imageMax = ImGui::GetItemRectMax();
                        editorViewportX = imageMin.x;
                        editorViewportY = imageMin.y;
                        editorViewportWidth = imageMax.x - imageMin.x;
                        editorViewportHeight = imageMax.y - imageMin.y;
                        editorViewportHovered = ImGui::IsItemHovered();
                    } else {
                        editorViewportHovered = false;
                        ImGui::TextUnformatted(tr("viewport render target unavailable"));
                    }
                }
                ImGui::End();
                ImGui::PopStyleVar();
            } else {
                editorViewportHovered = false;
                device.clearViewportRenderTarget();
                debugUi.clearExternalTexture(lastViewportTextureId);
                lastViewportTextureId = 0;
            }
#else
            editorViewportHovered = input.mouseX >= editorViewportX &&
                                    input.mouseX < editorViewportX + editorViewportWidth &&
                                    input.mouseY >= editorViewportY &&
                                    input.mouseY < editorViewportY + editorViewportHeight &&
                                    !ui.textInputFocused();
#endif

            ImGui::SetNextWindowPos(ImVec2(0.0F, menuBarHeight));
            ImGui::SetNextWindowSize(ImVec2(windowWidth, kEditorToolbarHeight));
            ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0F);
            ImGui::Begin("##editor-toolbar", nullptr,
                         toolbarFlags | ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoScrollbar |
                             ImGuiWindowFlags_NoScrollWithMouse);
            ImGui::TextUnformatted(tr("hobi_new editor"));
            ImGui::SameLine();
            editorButton(ui, "compile", "Compile scripts");
            ImGui::SameLine();
            editorButton(ui, "watch-scripts", "Watch scripts");
            ImGui::SameLine();
            ImGui::TextUnformatted(tr(ui.text("watch-status").c_str()));

            editorButton(ui, "play", "Play");
            ImGui::SameLine();
            editorButton(ui, "stop", "Stop");
            ImGui::SameLine();
            ImGui::TextUnformatted(tr(ui.text("pie-status").c_str()));
            ImGui::SameLine();
            ImGui::TextUnformatted(tr(ui.text("status").c_str()));

            editorButton(ui, "mode-select", "Select");
            ImGui::SameLine();
            editorButton(ui, "mode-move", "Move");
            ImGui::SameLine();
            editorButton(ui, "mode-rotate", "Rotate");
            ImGui::SameLine();
            editorButton(ui, "mode-scale", "Scale");
            ImGui::SameLine();
            editorButton(ui, "gizmo-space", ui.text("gizmo-space").c_str());
            ImGui::SameLine();
            editorButton(ui, "multi-select", ui.text("multi-select").c_str());
            ImGui::SameLine();
            editorButton(ui, "undo", "Undo");
            ImGui::SameLine();
            editorButton(ui, "redo", "Redo");
            ImGui::SameLine();
            ImGui::TextUnformatted(tr(ui.text("gizmo-mode").c_str()));

            editorButton(ui, "orbit-left", "Orbit-");
            ImGui::SameLine();
            editorButton(ui, "orbit-right", "Orbit+");
            ImGui::SameLine();
            editorButton(ui, "zoom-in", "Zoom+");
            ImGui::SameLine();
            editorButton(ui, "zoom-out", "Zoom-");
            ImGui::SameLine();
            editorButton(ui, "focus-selected", "Focus");
            ImGui::SameLine();
            editorButton(ui, "preview-camera", "View camera");
            ImGui::SameLine();
            ImGui::TextUnformatted(tr(ui.text("camera-status").c_str()));

            ImGui::TextUnformatted(ui.text("stats").c_str());
            ImGui::SameLine();
            ImGui::TextDisabled(tr("F1: renderer debug panel"));
            ImGui::End();
            ImGui::PopStyleVar();

            if (showPanelsWindow) {
                if (ImGui::Begin(trId("Panels", "Panels").c_str(), &showPanelsWindow, panelFlags)) {
                    if (ImGui::BeginTabBar("##editor-tabs")) {
                        if (ImGui::BeginTabItem(trId("Hierarchy", "Hierarchy").c_str())) {
                            ImGui::TextUnformatted(tr("filter"));
                            ImGui::SameLine();
                            editorInputText(ui, "hierarchy-filter", 140.0F);
                            ImGui::SameLine();
                            editorButton(ui, "apply-hierarchy-filter", "Filter");
                            ImGui::SameLine();
                            editorButton(ui, "expand-all", "Expand");
                            ImGui::SameLine();
                            editorButton(ui, "collapse-all", "Collapse");
                            ImGui::SameLine();
                            editorButton(ui, "move-up", "Up");
                            ImGui::SameLine();
                            editorButton(ui, "move-down", "Down");
                            editorButton(ui, "add-entity", "Add entity");
                            ImGui::SameLine();
                            editorButton(ui, "duplicate-entity", "Duplicate");
                            ImGui::SameLine();
                            editorButton(ui, "delete-entity", "Delete");
                            ImGui::SameLine();
                            ImGui::TextUnformatted(tr(ui.text("selection-count").c_str()));
                            ImGui::BeginChild("##hierarchy-list", ImVec2(0.0F, 0.0F),
                                              ImGuiChildFlags_Borders);
                            const std::vector<hbn::editor::EditorHierarchyItem> hierarchyItems =
                                hierarchy.items();
                            if (hierarchyItems.empty()) {
                                ImGui::TextUnformatted(tr("no entities"));
                            }
                            for (const hbn::editor::EditorHierarchyItem& item : hierarchyItems) {
                                ImGui::PushID(static_cast<int>(item.id.value));
                                ImGui::SetCursorPosX(ImGui::GetCursorPosX() + 4.0F +
                                                     static_cast<float>(item.depth) * 12.0F);
                                if (item.hasChildren) {
                                    if (ImGui::SmallButton(item.expanded ? "v" : ">")) {
                                        ui.clickElement("hierarchy-toggle-" +
                                                        std::to_string(item.id.value));
                                    }
                                } else {
                                    ImGui::Dummy(ImVec2(16.0F, ImGui::GetFrameHeight()));
                                }
                                ImGui::SameLine(0.0F, 2.0F);
                                if (ImGui::SmallButton(item.disabled ? "[off]" : "[on]")) {
                                    ui.clickElement("hierarchy-disabled-" +
                                                    std::to_string(item.id.value));
                                }
                                ImGui::SameLine(0.0F, 2.0F);
                                const std::string label =
                                    item.id == hierarchy.selected() ? "> " + item.name : item.name;
                                if (ImGui::Selectable(label.c_str(), item.selected)) {
                                    ui.clickElement("hierarchy-" + std::to_string(item.id.value));
                                }
                                if (ImGui::IsItemHovered()) {
                                    ui.hoveredElement =
                                        "hierarchy-" + std::to_string(item.id.value);
                                }
                                ImGui::PopID();
                            }
                            if (ImGui::IsWindowHovered() && ui.hoveredElement.empty()) {
                                ui.hoveredElement = "hierarchy";
                            }
                            ImGui::EndChild();
                            ImGui::EndTabItem();
                        }
                        if (ImGui::BeginTabItem(trId("Scene", "Scene").c_str())) {
                            editorField(ui, "scene-path", "scene", 220.0F);
                            editorButton(ui, "new-scene", "New scene");
                            ImGui::SameLine();
                            editorButton(ui, "save-scene", "Save scene");
                            ImGui::SameLine();
                            editorButton(ui, "load-scene", "Load scene");
                            ImGui::Separator();
                            editorField(ui, "prefab-path", "prefab", 220.0F);
                            editorButton(ui, "create-prefab", "Create prefab");
                            ImGui::SameLine();
                            editorButton(ui, "instantiate-prefab", "Instantiate");
                            ImGui::SameLine();
                            editorButton(ui, "save-prefab", "Save prefab");
                            ImGui::SameLine();
                            editorButton(ui, "load-prefab", "Load prefab");
                            editorButton(ui, "edit-prefab", "Edit prefab");
                            ImGui::SameLine();
                            editorButton(ui, "exit-prefab", "Exit prefab");
                            editorButton(ui, "apply-prefab-instance", "Apply instance");
                            ImGui::SameLine();
                            editorButton(ui, "revert-prefab-instance", "Revert");
                            ImGui::SameLine();
                            editorButton(ui, "rebuild-prefab-instance", "Rebuild");
                            ImGui::SameLine();
                            editorButton(ui, "refresh-nested", "Refresh nested");
                            ImGui::Separator();
                            editorField(ui, "package-output", "package", 180.0F);
                            editorButton(ui, "package-game", "Package");
                            ImGui::SameLine();
                            ImGui::TextUnformatted(tr(ui.text("package-status").c_str()));
                            ImGui::EndTabItem();
                        }
                        if (ImGui::BeginTabItem(trId("Assets", "Assets").c_str())) {
                            ImGui::TextUnformatted(tr("filter"));
                            ImGui::SameLine();
                            editorInputText(ui, "asset-filter", 150.0F);
                            ImGui::SameLine();
                            editorButton(ui, "apply-asset-filter", "Filter");
                            ImGui::SameLine();
                            editorButton(ui, "add-asset", "Add asset");
                            ImGui::SameLine();
                            const bool createSpriteClicked = ImGui::Button(tr("Create Sprite"));
                            if (createSpriteClicked) {
                                ImGui::OpenPopup("##create-sprite");
                            }
                            ImGui::SameLine();
                            editorButton(ui, "open-sprite-editor", "Sprite Editor");
                            ImGui::SameLine();
                            editorButton(ui, "open-vfx-editor", "VFX Editor");
                            ImGui::SameLine();
                            editorButton(ui, "open-animator-editor", "Animator Editor");
                            ImGui::SameLine();
                            editorButton(ui, "open-clip-editor", "Clip Editor");
                            ImGui::SameLine();
                            editorButton(ui, "open-avatar-mask-editor", "Avatar Mask Editor");
                            if (ImGui::BeginPopup("##create-sprite")) {
                                for (const hbn::editor::DefaultSpriteKind kind :
                                     hbn::editor::defaultSpriteKinds()) {
                                    const std::string label =
                                        std::string(hbn::editor::defaultSpriteKindName(kind));
                                    if (ImGui::MenuItem(label.c_str())) {
                                        createDefaultSprite(kind);
                                        ImGui::CloseCurrentPopup();
                                    }
                                }
                                ImGui::Separator();
                                ImGui::TextDisabled(tr("Static/Dynamic/Mask source templates"));
                                ImGui::EndPopup();
                            }
                            ImGui::TextUnformatted(tr(ui.text("asset-status").c_str()));
                            ImGui::TextUnformatted(tr(ui.text("vfx-asset-info").c_str()));
                            ImGui::BeginChild("##asset-list", ImVec2(0.0F, 110.0F),
                                              ImGuiChildFlags_Borders);
                            const std::vector<hbn::editor::EditorAssetView> assetItems =
                                assetBrowser.items();
                            if (assetItems.empty()) {
                                ImGui::TextUnformatted(tr("no assets"));
                            }
                            std::string currentSheet;
                            for (std::size_t index = 0; index < assetItems.size(); ++index) {
                                if (assetItems[index].sheet.empty()) {
                                    currentSheet.clear();
                                } else if (assetItems[index].sheet != currentSheet) {
                                    currentSheet = assetItems[index].sheet;
                                    ImGui::TextDisabled(tr("sheet: %s"), currentSheet.c_str());
                                }
                                const hbn::editor::EditorAssetView& assetItem = assetItems[index];
                                ImU32 thumbnailColor = IM_COL32(96, 104, 116, 255);
                                char thumbnailLetter = '?';
                                if (assetItem.address.ends_with(".animator.json")) {
                                    thumbnailColor = IM_COL32(92, 138, 214, 255);
                                    thumbnailLetter = 'A';
                                } else if (assetItem.address.ends_with(".ab") ||
                                           assetItem.address.ends_with(".abh")) {
                                    thumbnailColor = IM_COL32(148, 108, 206, 255);
                                    thumbnailLetter = 'C';
                                } else if (assetItem.address.ends_with(".hbnmask")) {
                                    thumbnailColor = IM_COL32(86, 172, 132, 255);
                                    thumbnailLetter = 'M';
                                } else if (assetItem.address.ends_with(".timeline.json")) {
                                    thumbnailColor = IM_COL32(206, 164, 74, 255);
                                    thumbnailLetter = 'T';
                                } else if (assetItem.type == "TextureAsset") {
                                    thumbnailColor = IM_COL32(74, 156, 186, 255);
                                    thumbnailLetter = 'X';
                                } else if (assetItem.type == "VfxEffectAsset") {
                                    thumbnailColor = IM_COL32(206, 106, 86, 255);
                                    thumbnailLetter = 'V';
                                } else if (assetItem.type == "PrefabAsset") {
                                    thumbnailColor = IM_COL32(174, 128, 82, 255);
                                    thumbnailLetter = 'P';
                                }
                                ImGui::Dummy(ImVec2(18.0F, 18.0F));
                                const ImVec2 thumbnailMin = ImGui::GetItemRectMin();
                                const ImVec2 thumbnailMax = ImGui::GetItemRectMax();
                                ImDrawList* thumbnailDraw = ImGui::GetWindowDrawList();
                                thumbnailDraw->AddRectFilled(thumbnailMin, thumbnailMax, thumbnailColor,
                                                             3.0F);
                                const char thumbnailText[2] = {thumbnailLetter, '\0'};
                                thumbnailDraw->AddText(
                                    ImVec2(thumbnailMin.x + 5.0F, thumbnailMin.y + 2.0F),
                                    IM_COL32(245, 245, 245, 255), thumbnailText);
                                ImGui::SameLine();
                                const std::string label =
                                    "[" + assetItems[index].type + "] " + assetItems[index].address;
                                if (ImGui::Selectable(label.c_str(),
                                                      assetItems[index].address ==
                                                          assetBrowser.selectedAddress())) {
                                    ui.clickElement("asset-" + std::to_string(index));
                                }
                                if (ImGui::IsItemHovered()) {
                                    ui.hoveredElement = "asset-" + std::to_string(index);
                                }
                                const bool canOpenSpriteEditor =
                                    assetItems[index].type == "TextureAsset" ||
                                    !assetItems[index].sheet.empty();
                                const bool canOpenVfxEditor =
                                    assetItems[index].type == "VfxEffectAsset";
                                const bool canOpenAnimatorEditor =
                                    assetItems[index].address.ends_with(".animator.json");
                                const bool canOpenClipEditor =
                                    assetItems[index].address.ends_with(".ab") ||
                                    assetItems[index].address.ends_with(".abh");
                                const bool canOpenAvatarMaskEditor =
                                    assetItems[index].address.ends_with(".hbnmask");
                                const bool canOpenTimelineEditor =
                                    assetItems[index].type == "TimelineAsset" ||
                                    assetItems[index].address.ends_with(".timeline.json");
                                const bool doubleClicked =
                                    ImGui::IsItemHovered() &&
                                    ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left);
                                if (canOpenSpriteEditor && doubleClicked) {
                                    openSpriteEditorAsset(assetItems[index]);
                                }
                                if (canOpenVfxEditor && doubleClicked) {
                                    openVfxEditorAsset(assetItems[index]);
                                }
                                if (canOpenAnimatorEditor && doubleClicked) {
                                    openAnimatorEditorAsset(assetItems[index]);
                                }
                                if (canOpenClipEditor && doubleClicked) {
                                    openClipEditorAsset(assetItems[index]);
                                }
                                if (canOpenAvatarMaskEditor && doubleClicked) {
                                    openAvatarMaskEditorAsset(assetItems[index]);
                                }
                                if (canOpenTimelineEditor && doubleClicked) {
                                    openTimelineEditorAsset(assetItems[index]);
                                }
                                if ((canOpenSpriteEditor || canOpenVfxEditor ||
                                     canOpenAnimatorEditor || canOpenClipEditor ||
                                     canOpenAvatarMaskEditor || canOpenTimelineEditor) &&
                                    ImGui::BeginPopupContextItem()) {
                                    if (canOpenSpriteEditor &&
                                        ImGui::MenuItem(tr("Open Sprite Editor"))) {
                                        openSpriteEditorAsset(assetItems[index]);
                                    }
                                    if (canOpenVfxEditor &&
                                        ImGui::MenuItem(tr("Open VFX Editor"))) {
                                        openVfxEditorAsset(assetItems[index]);
                                    }
                                    if (canOpenAnimatorEditor &&
                                        ImGui::MenuItem(tr("Open Animator Editor"))) {
                                        openAnimatorEditorAsset(assetItems[index]);
                                    }
                                    if (canOpenClipEditor &&
                                        ImGui::MenuItem(tr("Open Clip Editor"))) {
                                        openClipEditorAsset(assetItems[index]);
                                    }
                                    if (canOpenAvatarMaskEditor &&
                                        ImGui::MenuItem(tr("Open Avatar Mask Editor"))) {
                                        openAvatarMaskEditorAsset(assetItems[index]);
                                    }
                                    if (canOpenTimelineEditor &&
                                        ImGui::MenuItem(tr("Open Timeline Editor"))) {
                                        openTimelineEditorAsset(assetItems[index]);
                                    }
                                    ImGui::EndPopup();
                                }
                            }
                            ImGui::EndChild();
                            ImGui::TextUnformatted(tr(ui.text("asset-dependencies").c_str()));
                            ImGui::BeginChild("##asset-dependencies", ImVec2(0.0F, 64.0F),
                                              ImGuiChildFlags_Borders);
                            if (assetDependencyNodes.empty()) {
                                ImGui::TextUnformatted(tr("none"));
                            }
                            for (std::size_t index = 0; index < assetDependencyNodes.size();
                                 ++index) {
                                ImGui::SetCursorPosX(
                                    ImGui::GetCursorPosX() +
                                    static_cast<float>(assetDependencyNodes[index].depth) * 10.0F);
                                const std::string label = assetDependencyNodes[index].address +
                                                          " [" + assetDependencyNodes[index].type +
                                                          "]";
                                if (ImGui::Selectable(label.c_str())) {
                                    ui.clickElement("asset-dep-" + std::to_string(index));
                                }
                            }
                            ImGui::EndChild();
                            ImGui::EndTabItem();
                        }
                        if (ImGui::BeginTabItem(trId("Import", "Import").c_str())) {
                            if (assetImport != nullptr) {
                                assetImportWindow.draw(*assetImport);
                            } else {
                                ImGui::TextDisabled(
                                    "%s", tr("Open a project with --project or set --source-root "
                                             "and --assets-root."));
                            }
                            ImGui::EndTabItem();
                        }
                        if (ImGui::BeginTabItem(trId("Variants", "Variants").c_str())) {
                            variantWindow.drawContent();
                            ImGui::EndTabItem();
                        }
                        if (ImGui::BeginTabItem(trId("Material", "Material").c_str())) {
                            materialEditorWindow.drawContent();
                            ImGui::EndTabItem();
                        }
                        if (ImGui::BeginTabItem(trId("Localization", "Localization").c_str())) {
                            drawLocalizationPanel(localizationProject, localizationPanelState,
                                                  localizationPanelConfig);
                            ImGui::EndTabItem();
                        }
                        if (ImGui::BeginTabItem(trId("Input", "Input").c_str())) {
                            if (selectedInputAction.empty() && !inputPanel.actions().empty()) {
                                selectedInputAction = inputPanel.actions().front().name;
                            }
                            if (inputPanel.captureActive()) {
                                std::optional<std::string> capturedPath;
                                for (int key = GLFW_KEY_SPACE; key <= GLFW_KEY_LAST; ++key) {
                                    if (glfwGetKey(window.glfwWindow(), key) != GLFW_PRESS) {
                                        continue;
                                    }
                                    capturedPath = editorInputPathForGlfwKey(key);
                                    if (capturedPath.has_value()) {
                                        break;
                                    }
                                }
                                if (!capturedPath.has_value() && inputCaptureMouseDelay == 0 &&
                                    !ImGui::GetIO().WantCaptureMouse) {
                                    if (input.mouseDown[0]) {
                                        capturedPath = "<Mouse>/leftButton";
                                    } else if (input.mouseDown[1]) {
                                        capturedPath = "<Mouse>/rightButton";
                                    }
                                }
                                if (capturedPath.has_value()) {
                                    std::string captureError;
                                    if (!inputPanel.applyCapturedPath(*capturedPath,
                                                                      &captureError)) {
                                        inputPanelMessage = "Input capture failed: " + captureError;
                                    } else {
                                        inputPanelMessage.clear();
                                        inputCaptureMouseDelay = 0;
                                    }
                                } else if (inputCaptureMouseDelay > 0) {
                                    --inputCaptureMouseDelay;
                                }
                            }
                            if (ImGui::Button(tr("Reload"))) {
                                std::string reloadError;
                                if (!inputPanel.reload(&reloadError)) {
                                    inputPanelMessage = "Input reload failed: " + reloadError;
                                } else {
                                    inputPanelMessage.clear();
                                }
                            }
                            ImGui::SameLine();
                            if (ImGui::Button(tr("Save"))) {
                                std::string saveError;
                                if (!inputPanel.save(&saveError)) {
                                    inputPanelMessage = "Input save failed: " + saveError;
                                } else {
                                    inputPanelMessage.clear();
                                }
                            }
                            if (inputPanel.captureActive()) {
                                ImGui::SameLine();
                                if (ImGui::Button(tr("Cancel"))) {
                                    inputPanel.cancelCapture();
                                    inputPanelMessage.clear();
                                    inputCaptureMouseDelay = 0;
                                }
                            }
                            ImGui::TextDisabled("%s: %s", tr("Asset"),
                                                inputPanel.assetPath().empty()
                                                    ? "builtin"
                                                    : inputPanel.assetPath().c_str());
                            ImGui::TextDisabled("%s: %s", tr("Overrides"),
                                                inputPanel.overridesPath().c_str());
                            ImGui::TextDisabled("%s: %s", tr("Status"),
                                                inputPanel.status().c_str());
                            if (!inputPanelMessage.empty()) {
                                ImGui::TextWrapped("%s", inputPanelMessage.c_str());
                            }
                            if (inputPanel.captureActive()) {
                                ImGui::TextColored(ImVec4(1.0F, 0.75F, 0.25F, 1.0F), "%s",
                                                   tr("Press a key for this binding."));
                            }
                            ImGui::Separator();
                            if (ImGui::BeginChild("##input-actions", ImVec2(220.0F, 0.0F), true)) {
                                ImGui::TextUnformatted(tr("Actions"));
                                for (std::size_t index = 0; index < inputPanel.actions().size();
                                     ++index) {
                                    const auto& action = inputPanel.actions()[index];
                                    ImGui::PushID(static_cast<int>(index));
                                    const std::string label = action.name + " (" +
                                                              std::to_string(action.bindingCount) +
                                                              ")";
                                    if (ImGui::Selectable(label.c_str(),
                                                          selectedInputAction == action.name)) {
                                        selectedInputAction = action.name;
                                    }
                                    ImGui::PopID();
                                }
                            }
                            ImGui::EndChild();
                            ImGui::SameLine();
                            if (ImGui::BeginChild("##input-bindings", ImVec2(0.0F, 0.0F), true)) {
                                ImGui::TextUnformatted(tr("Bindings"));
                                const auto bindings = inputPanel.bindings(selectedInputAction);
                                for (const auto& binding : bindings) {
                                    ImGui::PushID(binding.id.c_str());
                                    ImGui::TextWrapped("%s", binding.path.c_str());
                                    if (binding.path != binding.defaultPath) {
                                        ImGui::SameLine();
                                        ImGui::TextDisabled("override");
                                    }
                                    if (ImGui::Button(tr("Rebind"))) {
                                        inputPanel.beginCapture(selectedInputAction, binding.id);
                                        inputCaptureMouseDelay = 2;
                                        inputPanelMessage.clear();
                                    }
                                    ImGui::SameLine();
                                    if (ImGui::Button(tr("Reset"))) {
                                        std::string resetError;
                                        if (!inputPanel.resetBinding(binding.action, binding.id,
                                                                     &resetError)) {
                                            inputPanelMessage = "Input reset failed: " + resetError;
                                        } else {
                                            inputPanelMessage.clear();
                                        }
                                    }
                                    ImGui::PopID();
                                }
                            }
                            ImGui::EndChild();
                            ImGui::EndTabItem();
                        }

                        if (ImGui::BeginTabItem(trId("Plugins", "Plugins").c_str())) {
                            pluginPanel.refresh();
                            ImGui::Text(tr("Mode: %s"),
                                        pie.active() ? "PIE play World" : "edit World");
                            if (!pluginStartupMessage.empty()) {
                                ImGui::TextWrapped("%s", pluginStartupMessage.c_str());
                            }
                            if (ImGui::Button(tr("Refresh"))) {
                                pluginPanel.refresh();
                            }
                            ImGui::SameLine();
                            editorField(ui, "plugin-path", "path", 220.0F);
                            ImGui::SameLine();
                            if (ImGui::Button(tr("Load path"))) {
                                std::string pluginError;
                                if (!pluginPanel.load(ui.value("plugin-path"), &pluginError) &&
                                    !pluginError.empty()) {
                                    pluginStartupMessage = pluginError;
                                } else {
                                    pluginStartupMessage.clear();
                                }
                            }
                            ImGui::Separator();
                            ImGui::BeginChild("##plugin-list", ImVec2(0.0F, 0.0F),
                                              ImGuiChildFlags_Borders);
                            const std::vector<hbn::editor::EditorPluginView> pluginViews =
                                pluginPanel.entries();
                            if (pluginViews.empty()) {
                                ImGui::TextUnformatted(tr("no plugins"));
                            }
                            for (const hbn::editor::EditorPluginView& view : pluginViews) {
                                ImGui::PushID(view.path.c_str());
                                const std::string label =
                                    (view.name.empty() ? std::string("(unnamed)") : view.name) +
                                    "  " + view.version + "  " + view.state +
                                    (view.quarantined ? " (quarantined)" : "");
                                ImGui::TextUnformatted(label.c_str());
                                bool enabled = view.enabled;
                                ImGui::SameLine();
                                if (ImGui::Checkbox(tr("Enabled"), &enabled)) {
                                    std::string pluginError;
                                    (void)pluginPanel.setEnabled(view.name.empty() ? view.path
                                                                                   : view.name,
                                                                 enabled, &pluginError);
                                }
                                ImGui::SameLine();
                                if (ImGui::SmallButton(tr("Load"))) {
                                    std::string pluginError;
                                    (void)pluginPanel.load(
                                        view.name.empty() ? view.path : view.name, &pluginError);
                                }
                                if (view.canReload) {
                                    ImGui::SameLine();
                                    if (ImGui::SmallButton(tr("Reload"))) {
                                        std::string pluginError;
                                        (void)pluginPanel.reload(view.name, &pluginError);
                                    }
                                    ImGui::SameLine();
                                    if (ImGui::SmallButton(tr("Unload"))) {
                                        std::string pluginError;
                                        (void)pluginPanel.unload(view.name, &pluginError);
                                    }
                                }
                                ImGui::TextDisabled(
                                    tr("api %u  entities %zu  bytes %zu  systems %zu  %s"),
                                    view.apiVersion, view.entities, view.componentBytes,
                                    view.systems, view.path.c_str());
                                ImGui::TextDisabled(
                                    tr("quota entities %zu/%zu  types %zu/%zu  bytes %zu/%zu  "
                                       "systems %zu/%zu  asset types %zu/%zu"),
                                    view.entities, view.maxEntities, view.componentTypes,
                                    view.maxComponentTypes, view.componentBytes,
                                    view.maxComponentBytes, view.systems, view.maxSystems,
                                    view.assetTypes, view.maxAssets);
                                ImGui::TextDisabled(tr("watchdog %.2f ms x%d  assets %zu/%zu"),
                                                    view.maxSystemUpdateMs,
                                                    view.maxConsecutiveOverBudget, view.assets,
                                                    view.maxAssets);
                                ImGui::TextDisabled(tr("dll hostRefs %zu  sticky %s  loaded %s"),
                                                    view.hostRefs, view.sticky ? "yes" : "no",
                                                    view.libraryLoaded ? "yes" : "no");
                                for (const hbn::editor::EditorPluginAllocation& allocation :
                                     view.componentAllocations) {
                                    ImGui::TextDisabled(tr("  type %s: %zu x %zu B"),
                                                        allocation.name.c_str(), allocation.count,
                                                        allocation.bytes);
                                }
                                for (const hbn::editor::EditorPluginAllocation& allocation :
                                     view.leakedAllocations) {
                                    ImGui::TextDisabled(tr("  leaked %s: %zu x %zu B"),
                                                        allocation.name.c_str(), allocation.count,
                                                        allocation.bytes);
                                }
                                if (!view.lastError.empty()) {
                                    ImGui::TextWrapped("%s", view.lastError.c_str());
                                }
                                ImGui::PopID();
                            }
                            ImGui::EndChild();
                            if (!pluginPanel.status().empty()) {
                                ImGui::TextUnformatted(pluginPanel.status().c_str());
                            }
                            if (!pluginPanel.lastError().empty()) {
                                ImGui::TextWrapped("%s", pluginPanel.lastError().c_str());
                            }
                            ImGui::EndTabItem();
                        }
                        if (ImGui::BeginTabItem(trId("Console", "Console").c_str())) {
                            ImGui::Text(tr("Backend: %s  Frame: %d"), device.backendName(), frame);
                            ImGui::Text(tr("Entities: %zu  Preview objects: %zu  Meshes: %zu"),
                                        previewEntityIds.size(), scene.objects.size(),
                                        scene.meshes.size());
                            ImGui::Separator();
                            if (ImGui::Button(tr("Clear"))) {
                                console.clear();
                                consoleService.clearEntries();
                                consoleCommandStatus.clear();
                            }
                            ImGui::SameLine();
                            if (ImGui::Button(tr("Clear history"))) {
                                consoleService.clearHistory();
                                consoleHistoryIndex = -1;
                            }
                            ImGui::SameLine();
                            ImGui::SetNextItemWidth(220.0F);
                            ImGui::InputTextWithHint("##console-filter", tr("Filter"),
                                                     consoleFilterInput.data(),
                                                     consoleFilterInput.size());

                            const float consoleCommandBarHeight =
                                ImGui::GetFrameHeightWithSpacing() * 3.5F;
                            ImGui::BeginChild("##log", ImVec2(0.0F, -consoleCommandBarHeight),
                                              ImGuiChildFlags_Borders);
                            const std::string_view consoleFilter(consoleFilterInput.data());
                            const auto matchesConsoleFilter = [&](const std::string_view text) {
                                return consoleFilter.empty() ||
                                       text.find(consoleFilter) != std::string_view::npos;
                            };
                            for (const hbn::editor::EditorLogEntry& entry : console.entries()) {
                                if (!matchesConsoleFilter(entry.text)) {
                                    continue;
                                }
                                ImVec4 color(0.82F, 0.82F, 0.82F, 1.0F);
                                std::string line;
                                if (entry.severity == hbn::editor::EditorLogSeverity::Error) {
                                    color = ImVec4(0.95F, 0.35F, 0.35F, 1.0F);
                                    line = "[error] ";
                                } else if (entry.severity ==
                                           hbn::editor::EditorLogSeverity::Warning) {
                                    color = ImVec4(0.95F, 0.78F, 0.30F, 1.0F);
                                    line = "[warn] ";
                                }
                                line += entry.text;
                                ImGui::TextColored(color, "%s", line.c_str());
                            }
                            for (const hbn::diagnostics::ConsoleEntry& entry :
                                 consoleService.entriesSince(0)) {
                                if (!matchesConsoleFilter(entry.text)) {
                                    continue;
                                }
                                ImVec4 color(0.82F, 0.82F, 0.82F, 1.0F);
                                if (entry.kind == hbn::diagnostics::ConsoleEntryKind::Input) {
                                    color = ImVec4(0.45F, 0.75F, 1.0F, 1.0F);
                                } else if (entry.kind ==
                                               hbn::diagnostics::ConsoleEntryKind::Error ||
                                           entry.level == hbn::LogLevel::Error ||
                                           entry.level == hbn::LogLevel::Fatal) {
                                    color = ImVec4(0.95F, 0.35F, 0.35F, 1.0F);
                                } else if (entry.level == hbn::LogLevel::Warn) {
                                    color = ImVec4(0.95F, 0.78F, 0.30F, 1.0F);
                                }
                                ImGui::TextColored(color, "%s", entry.text.c_str());
                            }
                            ImGui::EndChild();

                            ImGui::SetNextItemWidth(-150.0F);
                            const bool consoleSubmitted = ImGui::InputTextWithHint(
                                "##console-command", tr("Command"), consoleCommandInput.data(),
                                consoleCommandInput.size(), ImGuiInputTextFlags_EnterReturnsTrue);
                            if (ImGui::IsItemActive()) {
                                const std::vector<std::string> consoleHistory =
                                    consoleService.history();
                                if (!consoleHistory.empty() &&
                                    ImGui::IsKeyPressed(ImGuiKey_UpArrow)) {
                                    if (consoleHistoryIndex < 0) {
                                        consoleHistoryIndex =
                                            static_cast<int>(consoleHistory.size()) - 1;
                                    } else if (consoleHistoryIndex > 0) {
                                        --consoleHistoryIndex;
                                    }
                                    setConsoleInput(consoleHistory[static_cast<std::size_t>(
                                        consoleHistoryIndex)]);
                                } else if (ImGui::IsKeyPressed(ImGuiKey_DownArrow)) {
                                    if (consoleHistoryIndex >= 0 &&
                                        consoleHistoryIndex + 1 <
                                            static_cast<int>(consoleHistory.size())) {
                                        ++consoleHistoryIndex;
                                        setConsoleInput(consoleHistory[static_cast<std::size_t>(
                                            consoleHistoryIndex)]);
                                    } else {
                                        consoleHistoryIndex = -1;
                                        setConsoleInput({});
                                    }
                                } else if (ImGui::IsKeyPressed(ImGuiKey_Tab)) {
                                    const std::string prefix(consoleCommandInput.data());
                                    const std::vector<hbn::diagnostics::ConsoleCommandDesc>
                                        completions = consoleService.commands(prefix);
                                    if (!completions.empty()) {
                                        setConsoleInput(completions.front().name + " ");
                                    }
                                }
                                if (ImGui::IsItemEdited()) {
                                    consoleHistoryIndex = -1;
                                }
                            }
                            ImGui::SameLine();
                            if (ImGui::Button(tr("Run"))) {
                                executeConsoleCommand(false);
                            }
                            ImGui::SameLine();
                            if (ImGui::Button(tr("Dry run"))) {
                                executeConsoleCommand(true);
                            }
                            ImGui::SameLine();
                            const std::string batchPopupTitle =
                                std::string(tr("Batch JSONL")) + "##console-batch-popup";
                            if (ImGui::Button(tr("Run batch"))) {
                                ImGui::OpenPopup(batchPopupTitle.c_str());
                            }
                            if (consoleSubmitted) {
                                executeConsoleCommand(false);
                            }
                            if (!consoleCommandStatus.empty()) {
                                ImGui::TextWrapped("%s", consoleCommandStatus.c_str());
                            }
                            if (ImGui::BeginPopupModal(batchPopupTitle.c_str(), nullptr,
                                                       ImGuiWindowFlags_AlwaysAutoResize)) {
                                ImGui::TextUnformatted(tr("One JSON object per line."));
                                ImGui::SetNextItemWidth(720.0F);
                                ImGui::InputTextMultiline(
                                    "##console-batch-input", consoleBatchInput.data(),
                                    consoleBatchInput.size(), ImVec2(720.0F, 220.0F));
                                ImGui::Checkbox(tr("Continue on error"),
                                                &consoleBatchContinueOnError);
                                if (ImGui::Button(tr("Run batch"))) {
                                    executeConsoleBatch(false);
                                }
                                ImGui::SameLine();
                                if (ImGui::Button(tr("Dry run batch"))) {
                                    executeConsoleBatch(true);
                                }
                                ImGui::SameLine();
                                if (ImGui::Button(tr("Clear batch"))) {
                                    consoleBatchInput.fill('\0');
                                    consoleBatchStatus.clear();
                                }
                                ImGui::SameLine();
                                if (ImGui::Button(tr("Close"))) {
                                    ImGui::CloseCurrentPopup();
                                }
                                if (!consoleBatchStatus.empty()) {
                                    ImGui::TextWrapped("%s", consoleBatchStatus.c_str());
                                }
                                ImGui::EndPopup();
                            }
                            ImGui::EndTabItem();
                        }
#if defined(HBN_EDITOR_HAS_STREAMING)
                        if (ImGui::BeginTabItem(trId("World", "World").c_str())) {
                            ImGui::TextUnformatted(tr("World Partition"));
                            if (!worldPartitionPanel.loaded()) {
                                ImGui::TextWrapped(
                                    "%s", worldPartitionStatus.empty()
                                              ? "No .hbnworld loaded. Use --world-file=<path>."
                                              : worldPartitionStatus.c_str());
                            } else {
                                ImGui::Text(tr("%s  cells: %zu"),
                                            worldPartitionPanel.manifest().name.c_str(),
                                            worldPartitionPanel.rows().size());
                                ImGui::BeginChild("##world-cells", ImVec2(0.0F, 220.0F),
                                                  ImGuiChildFlags_Borders);
                                for (const auto& row : worldPartitionPanel.rows()) {
                                    const std::string label =
                                        std::to_string(row.slot) + "  " + row.id + "  [" +
                                        std::to_string(row.coord.x) + "," +
                                        std::to_string(row.coord.z) + "]  " + row.scene + "  " +
                                        (row.alwaysLoaded ? "alwaysLoaded " : "") +
                                        (row.pinned ? "pinned " : "") +
                                        (row.state == hbn::streaming::CellState::Unloaded
                                             ? "unloaded"
                                             : "loaded");
                                    ImGui::PushID(row.slot);
                                    if (ImGui::Selectable(label.c_str(),
                                                          row.slot == worldPartitionSelectedSlot)) {
                                        worldPartitionSelectedSlot = row.slot;
                                    }
                                    ImGui::PopID();
                                    ImGui::Text(tr("    bounds min (%.2f, %.2f, %.2f) size (%.2f, "
                                                   "%.2f, %.2f)"),
                                                row.boundsMin.x, row.boundsMin.y, row.boundsMin.z,
                                                row.boundsSize.x, row.boundsSize.y,
                                                row.boundsSize.z);
                                }
                                ImGui::EndChild();
                                if (worldPartitionSelectedSlot != 0) {
                                    ImGui::Text(tr("selected slot: %u"),
                                                worldPartitionSelectedSlot);
                                }
                                editorButton(ui, "world-open-cell", "Open cell");
                                ImGui::SameLine();
                                editorButton(ui, "world-save-cell", "Save cell");
                                ImGui::SameLine();
                                editorButton(ui, "world-close-cell", "Close cell");
                                const bool selectedPinned =
                                    pieStreaming != nullptr && worldPartitionSelectedSlot != 0 &&
                                    pieStreaming->isPinned(worldPartitionSelectedSlot);
                                editorButton(ui, "world-toggle-pin",
                                             selectedPinned ? "Unpin cell" : "Pin cell");
                                ImGui::SameLine();
                                editorButton(ui, "world-force-load-cell", "Force load");
                                ImGui::SameLine();
                                editorButton(ui, "world-force-unload-cell", "Force unload");
                                if (!worldCellStatus.empty()) {
                                    ImGui::TextWrapped("%s", worldCellStatus.c_str());
                                }
                                if (!pieStreamingStatus.empty()) {
                                    ImGui::TextWrapped("%s", pieStreamingStatus.c_str());
                                }
                                if (!worldStreamingControlStatus.empty()) {
                                    ImGui::TextWrapped("%s", worldStreamingControlStatus.c_str());
                                }
                                ImGui::Separator();
                                ImGui::TextUnformatted(tr("Streaming Debug"));
                                if (pieStreaming) {
                                    const hbn::streaming::StreamingStats stats =
                                        pieStreaming->stats();
                                    ImGui::Text(
                                        tr("active %u  queued %u  loading %u  committing %u"),
                                        stats.activeCells, stats.queuedCells, stats.loadingCells,
                                        stats.committingCells);
                                    ImGui::Text(tr("failed %u  evicting %u  pinned %zu"),
                                                stats.failedCells, stats.evictingCells,
                                                stats.pinnedCells);
                                    ImGui::Text(tr("pending force load/unload: %zu / %zu"),
                                                stats.pendingForceLoads, stats.pendingForceUnloads);
                                    ImGui::Text(tr("requests %llu  unloads %llu  failures %llu"),
                                                static_cast<unsigned long long>(stats.loadRequests),
                                                static_cast<unsigned long long>(stats.unloads),
                                                static_cast<unsigned long long>(stats.failures));
                                    ImGui::Text(tr("loaded bytes %llu"),
                                                static_cast<unsigned long long>(stats.loadedBytes));
                                    const auto& streamConfig = pieStreaming->config();
                                    ImGui::Text(tr("budget loads/unloads/polls: %u/%u/%u"),
                                                streamConfig.maxLoadsPerUpdate,
                                                streamConfig.maxUnloadsPerUpdate,
                                                streamConfig.maxPollsPerUpdate);
                                    if (!pieStreaming->lastError().empty()) {
                                        ImGui::TextWrapped(tr("last error: %s"),
                                                           pieStreaming->lastError().c_str());
                                    }
                                } else {
                                    ImGui::TextDisabled(tr(
                                        "inactive; start PIE with --world-file to collect stats"));
                                }
                            }
#if defined(HBN_EDITOR_HAS_VEGETATION)
                            ImGui::Separator();
                            ImGui::TextUnformatted("Vegetation Density");
                            ImGui::InputText("##vegetation-density-path",
                                             vegetationDensityPath.data(),
                                             vegetationDensityPath.size());
                            ImGui::InputInt("layer", &vegetationDensityLayer);
                            ImGui::InputInt("width", &vegetationDensityWidth);
                            ImGui::InputInt("height", &vegetationDensityHeight);
                            if (ImGui::Button("Load density")) {
                                std::string densityError;
                                if (vegetationDensityEditor.load(
                                        vegetationDensityPath.data(),
                                        static_cast<std::size_t>(
                                            std::max(0, vegetationDensityLayer)),
                                        static_cast<std::uint32_t>(
                                            std::max(1, vegetationDensityWidth)),
                                        static_cast<std::uint32_t>(
                                            std::max(1, vegetationDensityHeight)),
                                        &densityError)) {
                                    vegetationDensityStatus = "density loaded";
                                } else {
                                    vegetationDensityStatus = densityError;
                                }
                            }
                            hbn::vegetation::VegetationBrushSettings brush =
                                vegetationDensityEditor.brush();
                            ImGui::InputFloat("radius", &brush.radius);
                            ImGui::InputFloat("strength", &brush.strength);
                            ImGui::InputFloat("hardness", &brush.hardness);
                            ImGui::InputFloat("density", &brush.density);
                            vegetationDensityEditor.setBrush(brush);
                            ImGui::Checkbox("viewport paint", &vegetationViewportPaint);
                            ImGui::SameLine();
                            ImGui::Checkbox("erase", &vegetationViewportErase);
                            ImGui::InputFloat("world origin x", &vegetationDensityOriginX);
                            ImGui::InputFloat("world origin z", &vegetationDensityOriginZ);
                            ImGui::InputFloat("world extent", &vegetationDensityExtent);
                            ImGui::TextDisabled("left-drag in viewport to edit density");
                            ImGui::InputFloat("u", &vegetationPaintU);
                            ImGui::InputFloat("v", &vegetationPaintV);
                            if (ImGui::Button("Paint")) {
                                vegetationDensityEditor.beginStroke();
                                (void)vegetationDensityEditor.paint(vegetationPaintU,
                                                                    vegetationPaintV);
                                vegetationDensityEditor.endStroke();
                            }
                            ImGui::SameLine();
                            if (ImGui::Button("Erase")) {
                                vegetationDensityEditor.beginStroke();
                                (void)vegetationDensityEditor.erase(vegetationPaintU,
                                                                    vegetationPaintV);
                                vegetationDensityEditor.endStroke();
                            }
                            ImGui::SameLine();
                            if (ImGui::Button("Undo")) {
                                (void)vegetationDensityEditor.undo();
                            }
                            ImGui::SameLine();
                            if (ImGui::Button("Redo")) {
                                (void)vegetationDensityEditor.redo();
                            }
                            const auto& densityStats = vegetationDensityEditor.stats();
                            ImGui::Text("dirty %d  min %.3f  max %.3f  mean %.3f  painted %zu",
                                        densityStats.dirty ? 1 : 0, densityStats.min,
                                        densityStats.max, densityStats.mean,
                                        densityStats.paintedTexels);
                            ImGui::InputText("##vegetation-density-save",
                                             vegetationDensitySavePath.data(),
                                             vegetationDensitySavePath.size());
                            ImGui::SameLine();
                            if (ImGui::Button("Save density")) {
                                std::string densityError;
                                if (vegetationDensitySavePath[0] == '\0') {
                                    vegetationDensityStatus = "save path is empty";
                                } else if (vegetationDensityEditor.save(
                                               vegetationDensitySavePath.data(), &densityError)) {
                                    vegetationDensityStatus = "density saved";
                                } else {
                                    vegetationDensityStatus = densityError;
                                }
                            }
                            if (!vegetationDensityStatus.empty()) {
                                ImGui::TextWrapped("%s", vegetationDensityStatus.c_str());
                            }
                            if (!pieVegetationStatus.empty()) {
                                ImGui::TextWrapped("%s", pieVegetationStatus.c_str());
                            }
#endif
#if defined(HBN_EDITOR_HAS_TERRAIN)
                            ImGui::Separator();
                            ImGui::TextUnformatted("Terrain Editor");
                            ImGui::InputText("##terrain-editor-path", terrainEditorPath.data(),
                                             terrainEditorPath.size());
                            if (ImGui::Button("Load terrain")) {
                                std::string terrainError;
                                if (terrainEditor.load(terrainEditorPath.data(), hbn::Vec3{},
                                                       &terrainError)) {
                                    terrainEditorStatus = "terrain loaded";
                                } else {
                                    terrainEditorStatus = terrainError;
                                }
                            }
                            hbn::terrain::TerrainBrushSettings terrainBrush = terrainEditor.brush();
                            const char* terrainModes[] = {"Raise",   "Lower", "Smooth",
                                                          "Flatten", "Slope", "Splat"};
                            int terrainMode = static_cast<int>(terrainBrush.mode);
                            if (ImGui::Combo("terrain mode", &terrainMode, terrainModes,
                                             IM_ARRAYSIZE(terrainModes))) {
                                terrainBrush.mode =
                                    static_cast<hbn::terrain::TerrainBrushMode>(terrainMode);
                            }
                            ImGui::InputFloat("radius", &terrainBrush.radius);
                            ImGui::InputFloat("strength", &terrainBrush.strength);
                            ImGui::InputFloat("hardness", &terrainBrush.hardness);
                            ImGui::InputFloat("target height", &terrainBrush.targetHeight);
                            ImGui::InputFloat("slope angle", &terrainBrush.slopeAngleDegrees);
                            ImGui::InputFloat("slope direction",
                                              &terrainBrush.slopeDirectionRadians);
                            int terrainLayer = static_cast<int>(terrainBrush.layer);
                            if (ImGui::InputInt("splat layer", &terrainLayer)) {
                                terrainBrush.layer =
                                    static_cast<std::uint8_t>(std::clamp(terrainLayer, 0, 3));
                            }
                            terrainEditor.setBrush(terrainBrush);
                            ImGui::InputFloat("paint x", &terrainPaintX);
                            ImGui::InputFloat("paint z", &terrainPaintZ);
                            if (ImGui::Button("Paint terrain")) {
                                terrainEditor.beginStroke();
                                (void)terrainEditor.paint(terrainPaintX, terrainPaintZ);
                                terrainEditor.endStroke();
                            }
                            ImGui::SameLine();
                            if (ImGui::Button("Undo terrain")) {
                                (void)terrainEditor.undo();
                            }
                            ImGui::SameLine();
                            if (ImGui::Button("Redo terrain")) {
                                (void)terrainEditor.redo();
                            }
                            ImGui::Checkbox("viewport paint", &terrainViewportPaint);
                            const auto& terrainStats = terrainEditor.stats();
                            ImGui::Text("dirty %d  %ux%u  strokes %zu  redo %zu",
                                        terrainStats.dirty ? 1 : 0, terrainStats.width,
                                        terrainStats.height, terrainStats.strokes,
                                        terrainStats.redoStrokes);
                            ImGui::InputText("##terrain-editor-save", terrainEditorSavePath.data(),
                                             terrainEditorSavePath.size());
                            ImGui::SameLine();
                            if (ImGui::Button("Save terrain")) {
                                std::string terrainError;
                                if (terrainEditorSavePath[0] == '\0') {
                                    terrainEditorStatus = "save path is empty";
                                } else if (terrainEditor.save(terrainEditorSavePath.data(),
                                                              &terrainError)) {
                                    terrainEditorStatus = "terrain saved";
                                } else {
                                    terrainEditorStatus = terrainError;
                                }
                            }
                            if (!terrainEditorStatus.empty()) {
                                ImGui::TextWrapped("%s", terrainEditorStatus.c_str());
                            }
#endif
                            ImGui::Separator();
                            ImGui::TextUnformatted("HLOD Bake");
                            if (hlodBakePanel.poll()) {
                                const auto& result = hlodBakePanel.lastResult();
                                hlodBakeStatus = result.success
                                                     ? "baked " + std::to_string(result.entities) +
                                                           " entities / " +
                                                           std::to_string(result.cells) + " cells"
                                                     : result.error;
                            }
                            editorField(ui, "hlod-bake-tool", "world bake", 260.0F);
                            editorField(ui, "hlod-bake-scene", "scene", 260.0F);
                            editorField(ui, "hlod-bake-output", "output", 260.0F);
                            editorField(ui, "hlod-bake-name", "name", 120.0F);
                            editorField(ui, "hlod-bake-grid-x", "grid x", 70.0F);
                            ImGui::SameLine();
                            editorField(ui, "hlod-bake-grid-z", "grid z", 70.0F);
                            ImGui::SameLine();
                            editorField(ui, "hlod-bake-cell-size", "cell size", 90.0F);
                            editorField(ui, "hlod-bake-mesh-dir", "hlod mesh dir", 260.0F);
                            bool hlodBakeEnabled = hlodBakePanel.config().bakeHlod;
                            if (ImGui::Checkbox("bake hlod", &hlodBakeEnabled)) {
                                hlodBakePanel.config().bakeHlod = hlodBakeEnabled;
                            }
                            if (hlodBakePanel.running()) {
                                ImGui::TextUnformatted("baking...");
                                ImGui::ProgressBar(0.0F, ImVec2(-1.0F, 0.0F));
                            } else {
                                ImGui::ProgressBar(1.0F, ImVec2(-1.0F, 0.0F));
                            }
                            if (ImGui::Button("Bake HLOD")) {
                                auto& config = hlodBakePanel.config();
                                config.worldBakePath = ui.value("hlod-bake-tool");
                                config.scenePath = ui.value("hlod-bake-scene");
                                config.outputDirectory = ui.value("hlod-bake-output");
                                config.name = ui.value("hlod-bake-name");
                                config.hlodMeshDir = ui.value("hlod-bake-mesh-dir");
                                if (std::uint32_t gridX = 0;
                                    parseIntegerText(ui.value("hlod-bake-grid-x"), gridX)) {
                                    config.gridX = gridX;
                                }
                                if (std::uint32_t gridZ = 0;
                                    parseIntegerText(ui.value("hlod-bake-grid-z"), gridZ)) {
                                    config.gridZ = gridZ;
                                }
                                if (float cellSize = 0.0F;
                                    parseFloat(ui.value("hlod-bake-cell-size"), cellSize)) {
                                    config.cellSize = cellSize;
                                }
                                std::string bakeError;
                                if (!hlodBakePanel.start(&bakeError)) {
                                    hlodBakeStatus = bakeError;
                                }
                            }
                            if (!hlodBakeStatus.empty()) {
                                ImGui::TextWrapped("%s", hlodBakeStatus.c_str());
                            }
#if defined(HBN_EDITOR_HAS_WATER)
                            ImGui::Separator();
                            ImGui::TextUnformatted("Water Editor");
                            editorField(ui, "water-panel-path", "water sidecar", 260.0F);
                            if (ImGui::Button("Load water")) {
                                std::string waterError;
                                const std::string path = ui.value("water-panel-path");
                                if (path.empty()) {
                                    waterStatus = "water path is empty";
                                } else if (waterPanel.load(path, &waterError)) {
                                    ui.setValue("water-save-path", path);
                                    waterStatus = "water loaded";
                                } else {
                                    waterStatus = waterError;
                                }
                            }
                            ImGui::SameLine();
                            if (ImGui::Button("New water")) {
                                waterPanel.create("Water");
                                ui.setValue("water-save-path", "");
                                waterStatus = "new water asset";
                            }
                            editorField(ui, "water-save-path", "save path", 260.0F);
                            ImGui::SameLine();
                            if (ImGui::Button("Save water")) {
                                std::string waterError;
                                const std::string path = ui.value("water-save-path");
                                if (path.empty()) {
                                    waterStatus = "save path is empty";
                                } else if (waterPanel.save(path, &waterError)) {
                                    waterStatus = "water saved";
                                } else {
                                    waterStatus = waterError;
                                }
                            }
                            ImGui::Checkbox("preview volumes", &waterViewportPreview);
                            ImGui::SameLine();
                            ImGui::Checkbox("edit volumes (Alt+drag)", &waterViewportEdit);
                            ImGui::SameLine();
                            ImGui::Checkbox("create volume (Ctrl+drag)", &waterViewportCreate);
                            ImGui::SameLine();
                            ImGui::Checkbox("snap surface to terrain", &waterTerrainSnap);
                            ImGui::Text("volumes %zu  dirty %d", waterPanel.volumeCount(),
                                        waterPanel.dirty() ? 1 : 0);
                            if (waterPanel.volumeCount() > 0) {
                                std::vector<const char*> volumeNames;
                                volumeNames.reserve(waterPanel.volumeCount());
                                for (const hbn::water::WaterVolume& volume :
                                     waterPanel.asset().volumes) {
                                    volumeNames.push_back(volume.name.c_str());
                                }
                                int selectedVolume = static_cast<int>(waterPanel.selected());
                                if (ImGui::Combo("water volume", &selectedVolume,
                                                 volumeNames.data(),
                                                 static_cast<int>(volumeNames.size()))) {
                                    (void)waterPanel.select(
                                        static_cast<std::size_t>(selectedVolume));
                                }
                                if (const hbn::water::WaterVolume* selected =
                                        waterPanel.selectedVolume();
                                    selected != nullptr) {
                                    hbn::water::WaterVolume volume = *selected;
                                    bool changed = false;
                                    std::array<char, 128> volumeName{};
                                    std::snprintf(volumeName.data(), volumeName.size(), "%s",
                                                  volume.name.c_str());
                                    if (ImGui::InputText("volume name", volumeName.data(),
                                                         volumeName.size())) {
                                        volume.name = volumeName.data();
                                        changed = true;
                                    }
                                    changed |= ImGui::InputFloat("center x", &volume.center.x);
                                    changed |= ImGui::InputFloat("center z", &volume.center.z);
                                    changed |= ImGui::InputFloat("extent x", &volume.extents.x);
                                    changed |= ImGui::InputFloat("extent z", &volume.extents.z);
                                    changed |= ImGui::InputFloat("surface", &volume.surfaceHeight);
                                    changed |= ImGui::InputFloat("depth", &volume.depth);
                                    float shallow[4] = {
                                        volume.shallowColor.x, volume.shallowColor.y,
                                        volume.shallowColor.z, volume.shallowColor.w};
                                    if (ImGui::InputFloat4("shallow", shallow)) {
                                        volume.shallowColor = {shallow[0], shallow[1], shallow[2],
                                                               shallow[3]};
                                        changed = true;
                                    }
                                    float deep[4] = {volume.deepColor.x, volume.deepColor.y,
                                                     volume.deepColor.z, volume.deepColor.w};
                                    if (ImGui::InputFloat4("deep", deep)) {
                                        volume.deepColor = {deep[0], deep[1], deep[2], deep[3]};
                                        changed = true;
                                    }
                                    changed |= ImGui::InputFloat("flow x", &volume.flow.x);
                                    changed |= ImGui::InputFloat("flow z", &volume.flow.y);
                                    changed |= ImGui::InputFloat("foam", &volume.foam);
                                    changed |= ImGui::Checkbox("reflection", &volume.reflection);
                                    changed |= ImGui::Checkbox("refraction", &volume.refraction);
                                    int renderLayer = static_cast<int>(volume.renderLayer);
                                    if (ImGui::InputInt("render layer", &renderLayer)) {
                                        volume.renderLayer =
                                            static_cast<std::uint32_t>(std::max(0, renderLayer));
                                        changed = true;
                                    }
                                    if (changed) {
                                        std::string waterError;
                                        if (waterPanel.replaceSelected(volume, &waterError)) {
                                            waterStatus = "water volume updated";
                                        } else {
                                            waterStatus = waterError;
                                        }
                                    }
                                }
                                if (ImGui::Button("Delete water volume")) {
                                    (void)waterPanel.removeSelected();
                                    waterStatus = "water volume removed";
                                }
                            }
                            ImGui::Separator();
                            ImGui::TextUnformatted("Add water volume");
                            editorField(ui, "water-new-name", "name", 120.0F);
                            editorField(ui, "water-new-center-x", "center x", 80.0F);
                            ImGui::SameLine();
                            editorField(ui, "water-new-center-z", "center z", 80.0F);
                            editorField(ui, "water-new-extent-x", "extent x", 80.0F);
                            ImGui::SameLine();
                            editorField(ui, "water-new-extent-z", "extent z", 80.0F);
                            editorField(ui, "water-new-surface", "surface", 80.0F);
                            if (ImGui::Button("Add water volume")) {
                                hbn::Vec3 center{};
                                hbn::Vec3 extents{10.0F, 0.0F, 10.0F};
                                float surface = 0.0F;
                                (void)parseFloat(ui.value("water-new-center-x"), center.x);
                                (void)parseFloat(ui.value("water-new-center-z"), center.z);
                                (void)parseFloat(ui.value("water-new-extent-x"), extents.x);
                                (void)parseFloat(ui.value("water-new-extent-z"), extents.z);
                                (void)parseFloat(ui.value("water-new-surface"), surface);
                                std::string waterError;
                                const std::string name = ui.value("water-new-name").empty()
                                                             ? "Water"
                                                             : ui.value("water-new-name");
                                if (waterPanel.addVolume(name, center, extents, surface,
                                                         &waterError)) {
                                    waterStatus = "water volume added";
                                } else {
                                    waterStatus = waterError;
                                }
                            }
                            if (!waterStatus.empty()) {
                                ImGui::TextWrapped("%s", waterStatus.c_str());
                            }
#endif
                            ImGui::EndTabItem();
                        }
#endif
#if defined(HBN_EDITOR_HAS_NAV)
                        if (ImGui::BeginTabItem(trId("AI", "AI").c_str())) {
                            ImGui::TextUnformatted(tr("NavMesh"));
                            editorButton(ui, "nav-volume-create", "Create NavMeshVolume");
                            ImGui::Separator();
                            editorField(ui, "nav-bake-output", "output (.hbnnav or dir)", 260.0F);
                            ImGui::Checkbox(tr("split grid"), &editorNavBakeSplit);
                            editorField(ui, "nav-bake-agent-radius", "agent radius", 90.0F);
                            ImGui::SameLine();
                            editorField(ui, "nav-bake-agent-height", "agent height", 90.0F);
                            ImGui::SameLine();
                            editorField(ui, "nav-bake-max-climb", "max climb", 90.0F);
                            editorField(ui, "nav-bake-max-slope", "max slope", 90.0F);
                            ImGui::SameLine();
                            editorField(ui, "nav-bake-cell-size", "cell size", 90.0F);
                            ImGui::SameLine();
                            editorField(ui, "nav-bake-cell-height", "cell height", 90.0F);
                            if (editorNavBakeSplit) {
                                editorField(ui, "nav-bake-grid-size", "grid size", 90.0F);
                                ImGui::SameLine();
                                editorField(ui, "nav-bake-origin-x", "origin x", 90.0F);
                                ImGui::SameLine();
                                editorField(ui, "nav-bake-origin-z", "origin z", 90.0F);
                            }
                            editorButton(ui, "nav-bake", "Bake");
                            ImGui::SameLine();
                            editorButton(ui, "nav-bake-cancel", "Cancel");
                            ImGui::SameLine();
                            editorButton(ui, "nav-clear", "Clear");
                            ImGui::Checkbox(tr("missing tile heatmap"), &editorNavShowMissingTiles);
                            ImGui::ProgressBar(editorNavBakeProgress, ImVec2(-1.0F, 0.0F));
                            ImGui::TextWrapped("%s", ui.value("nav-bake-status").c_str());
                            ImGui::TextWrapped("%s", ui.value("nav-bake-hash").c_str());
                            if (!editorNavTiles.empty()) {
                                ImGui::Text(tr("loaded tiles: %zu"), editorNavTiles.size());
                                ImGui::BeginChild("##nav-tiles", ImVec2(0.0F, 120.0F),
                                                  ImGuiChildFlags_Borders);
                                for (const hbn::nav::NavTileInfo& tile : editorNavTiles) {
                                    ImGui::Text(tr("tile %d,%d layer %u  polys %u  bytes %llu"),
                                                tile.tileX, tile.tileY, tile.tileLayer,
                                                tile.polygons,
                                                static_cast<unsigned long long>(tile.bytes));
                                }
                                ImGui::EndChild();
                            }
                            const entt::entity navSelected =
                                editorWorld.lookup(hierarchy.selected());
                            if (editorNavMesh != nullptr && navSelected != entt::null) {
                                const auto* transform =
                                    editorWorld.registry().try_get<hbn::LocalTransform>(
                                        navSelected);
                                if (transform != nullptr) {
                                    const hbn::nav::NavTileState state =
                                        editorNavMesh->tileState(transform->position);
                                    const char* stateText =
                                        state == hbn::nav::NavTileState::Loaded
                                            ? "Loaded"
                                            : (state == hbn::nav::NavTileState::Missing
                                                   ? "Missing"
                                                   : "OutOfBounds");
                                    ImGui::Text(tr("selected tile state: %s"), stateText);
                                }
                            }
                            ImGui::EndTabItem();
                        }
#endif
                        ImGui::EndTabBar();
                    }
                }
                ImGui::End();
            }

            if (showInspectorWindow) {
                if (ImGui::Begin(trId("Inspector", "Inspector").c_str(), &showInspectorWindow,
                                 panelFlags)) {
                    ImGui::TextUnformatted(ui.text("inspector-title").c_str());
                    ImGui::SameLine();
                    ImGui::TextDisabled("%s", ui.text("inspector-id").c_str());
                    ImGui::TextUnformatted(tr(ui.text("inspector-message").c_str()));
                    ImGui::Separator();
                    ImGui::BeginChild("##inspector-scroll", ImVec2(0.0F, 0.0F),
                                      ImGuiChildFlags_Borders);
                    hbn::World& inspectorWorld = activeWorld();
                    const entt::entity inspectedEntity =
                        inspectorWorld.lookup(hierarchy.selected());
                    std::vector<const ComponentProbe*> attachedProbes;
                    if (inspectedEntity != entt::null) {
                        for (const ComponentProbe& probe : kComponentProbes) {
                            if (probe.has(inspectorWorld, inspectedEntity)) {
                                attachedProbes.push_back(&probe);
                            }
                        }
                    }
                    const auto componentAttached = [&](const char* type) {
                        return std::any_of(attachedProbes.begin(), attachedProbes.end(),
                                           [type](const ComponentProbe* probe) {
                                               return std::strcmp(probe->type, type) == 0;
                                           });
                    };
                    const auto componentHeader = [&](const char* label, const char* type) {
                        const bool attached = componentAttached(type);
                        const bool focus = inspectorFocusSection == type;
                        bool open = false;
                        ImGui::PushID(type);
                        constexpr ImGuiTableFlags kHeaderTableFlags =
                            ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_NoPadOuterX;
                        if (ImGui::BeginTable("##component-header", 2, kHeaderTableFlags)) {
                            ImGui::TableSetupColumn("##label", ImGuiTableColumnFlags_WidthStretch);
                            ImGui::TableSetupColumn("##attach", ImGuiTableColumnFlags_WidthFixed,
                                                    44.0F);
                            ImGui::TableNextRow();
                            ImGui::TableSetColumnIndex(0);
                            if (focus) {
                                ImGui::SetNextItemOpen(true, ImGuiCond_Always);
                            }
                            std::string caption = tr(label);
                            if (attached) {
                                caption += "  ";
                                caption += tr("[attached]");
                            }
                            caption += "###component-";
                            caption += type;
                            if (!attached) {
                                ImGui::PushStyleColor(ImGuiCol_Text,
                                                      ImVec4(0.55F, 0.55F, 0.55F, 1.0F));
                            }
                            open = ImGui::CollapsingHeader(caption.c_str());
                            if (!attached) {
                                ImGui::PopStyleColor();
                            }
                            ImGui::TableSetColumnIndex(1);
                            bool checked = attached;
                            if (ImGui::Checkbox("##attach", &checked)) {
                                if (checked) {
                                    addComponentByType(type);
                                } else {
                                    removeComponentByType(type);
                                }
                            }
                            if (ImGui::IsItemHovered()) {
                                ImGui::SetTooltip(checked ? "Detach %s" : "Attach %s", label);
                            }
                            ImGui::EndTable();
                        }
                        if (focus) {
                            ImGui::SetScrollHereY(0.15F);
                            inspectorFocusSection.clear();
                        }
                        ImGui::PopID();
                        return open;
                    };
                    const auto componentRemoveButton = [&](const char* label, const char* type) {
                        if (!componentAttached(type)) {
                            return;
                        }
                        ImGui::Separator();
                        ImGui::PushID(type);
                        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.42F, 0.16F, 0.16F, 1.0F));
                        ImGui::PushStyleColor(ImGuiCol_ButtonHovered,
                                              ImVec4(0.58F, 0.22F, 0.22F, 1.0F));
                        ImGui::PushStyleColor(ImGuiCol_ButtonActive,
                                              ImVec4(0.32F, 0.10F, 0.10F, 1.0F));
                        const std::string caption = std::string("Remove ") + label;
                        if (ImGui::Button(caption.c_str())) {
                            removeComponentByType(type);
                        }
                        if (ImGui::IsItemHovered()) {
                            ImGui::SetTooltip(tr("Remove %s from this entity"), label);
                        }
                        ImGui::PopStyleColor(3);
                        ImGui::PopID();
                    };
                    ImGui::Text(tr("Attached components (%zu)"), attachedProbes.size());
                    if (inspectedEntity == entt::null) {
                        ImGui::TextDisabled(tr("(no selection)"));
                    } else if (attachedProbes.empty()) {
                        ImGui::TextDisabled(tr("(no extra components)"));
                    } else {
                        for (const ComponentProbe* probe : attachedProbes) {
                            ImGui::PushID(probe->type);
                            ImGui::TextUnformatted(probe->label);
                            ImGui::SameLine();
                            if (ImGui::SmallButton(tr("Remove"))) {
                                removeComponentByType(probe->type);
                            }
                            ImGui::PopID();
                        }
                    }
                    ImGui::Separator();
                    if (ImGui::CollapsingHeader(tr("Transform"), ImGuiTreeNodeFlags_DefaultOpen)) {
                        row3("position", "position-x", "position-y", "position-z");
                        row3("rotation (deg)", "rotation-x", "rotation-y", "rotation-z");
                        row3("scale", "scale-x", "scale-y", "scale-z");
                        editorButton(ui, "apply-transform", "Apply transform");
                        ImGui::SameLine();
                        editorButton(ui, "add-transform", "Add transform");
                        ImGui::SameLine();
                        editorButton(ui, "remove-transform", "Remove transform");
                    }
                    if (ImGui::CollapsingHeader(tr("Entity"), ImGuiTreeNodeFlags_DefaultOpen)) {
                        editorField(ui, "entity-name", "name", 200.0F);
                        editorField(ui, "entity-layer", "layer", 80.0F);
                        editorField(ui, "entity-disabled", "disabled (0/1)", 80.0F);
                        editorButton(ui, "apply-properties", "Apply properties");
                    }
                    if (componentHeader("Script", "Script")) {
                        editorField(ui, "script-class", "class", 200.0F);
                        editorField(ui, "script-enabled", "enabled (0/1)", 80.0F);
                        editorButton(ui, "apply-script", "Apply script");
                        ImGui::TextUnformatted(tr("script types"));
                        ImGui::BeginChild("##script-types", ImVec2(0.0F, 90.0F),
                                          ImGuiChildFlags_Borders);
                        if (!serviceReady) {
                            ImGui::TextUnformatted(tr("script service unavailable"));
                        } else {
                            bool anyType = false;
                            for (std::size_t index = 0; index < service.typeCount(); ++index) {
                                const std::string typeName = service.typeName(index);
                                if (typeName.empty()) {
                                    continue;
                                }
                                anyType = true;
                                if (ImGui::Selectable(typeName.c_str())) {
                                    ui.clickElement("script-type-" + std::to_string(index));
                                }
                            }
                            if (!anyType) {
                                ImGui::TextUnformatted(tr("no script types loaded"));
                            }
                        }
                        ImGui::EndChild();
                        std::vector<hbn::ScriptProperty> scriptProperties;
                        (void)inspector.readScriptProperties(hierarchy.selected(),
                                                             scriptProperties);
                        ImGui::TextUnformatted(tr("script properties"));
                        ImGui::BeginChild("##script-properties", ImVec2(0.0F, 96.0F),
                                          ImGuiChildFlags_Borders);
                        if (scriptProperties.empty()) {
                            ImGui::TextUnformatted(tr("no script properties"));
                        }
                        for (std::size_t index = 0; index < scriptProperties.size(); ++index) {
                            ImGui::Text(
                                "%s [%s]", scriptProperties[index].name.c_str(),
                                scriptPropertyTypeName(scriptProperties[index].type).c_str());
                            ImGui::SameLine();
                            editorInputText(ui, "script-prop-" + std::to_string(index), 180.0F);
                        }
                        ImGui::EndChild();
                        editorButton(ui, "apply-script-properties", "Apply script properties");
                        editorField(ui, "new-script-property-name", "new property", 150.0F);
                        static const char* propertyTypes[] = {"bool", "int",  "float", "string",
                                                              "vec2", "vec3", "vec4",  "guid"};
                        ImGui::TextUnformatted(tr("type"));
                        ImGui::SameLine();
                        editorCombo(ui, "new-script-property-type", propertyTypes, 8, 90.0F);
                        editorButton(ui, "add-script-property", "Add property");
                        ImGui::SameLine();
                        editorButton(ui, "remove-script-property", "Remove property");
                        componentRemoveButton("Script", "Script");
                    }
                    if (componentHeader("MeshRenderer", "MeshRenderer")) {
                        editorField(ui, "mesh-guid", "mesh guid", 240.0F);
                        editorField(ui, "mesh-materials", "materials", 240.0F);
                        editorField(ui, "mesh-submesh-materials", "submesh slots", 240.0F);
                        row2("cast/receive (0/1)", "mesh-cast-shadows", "mesh-receive-shadows",
                             60.0F);
                        row2("sorting layer/order", "mesh-sorting-layer", "mesh-sorting-order",
                             60.0F);
                        editorField(ui, "mesh-light-layer", "light layer mask", 80.0F);
                        editorButton(ui, "mesh-from-asset", "Use selected mesh");
                        ImGui::SameLine();
                        editorButton(ui, "mesh-material-add", "Add selected material");
                        ImGui::SameLine();
                        editorButton(ui, "apply-mesh-renderer", "Apply MeshRenderer");
                        componentRemoveButton("MeshRenderer", "MeshRenderer");
                    }
                    if (componentHeader("SpriteRenderer", "SpriteRenderer")) {
                        editorField(ui, "sprite-guid", "sprite guid", 240.0F);
                        row2("size x/y (0=auto)", "sprite-size-x", "sprite-size-y", 70.0F);
                        static const char* spriteDrawModes[] = {"Simple", "Sliced", "Tiled"};
                        static const char* spriteTileModes[] = {"Continuous", "Adaptive"};
                        static const char* spriteSortPoints[] = {"Center", "Pivot"};
                        static const char* spriteMaskModes[] = {"None", "Inside", "Outside"};
                        ImGui::TextUnformatted(tr("draw"));
                        ImGui::SameLine();
                        editorCombo(ui, "sprite-draw-mode", spriteDrawModes, 3, 85.0F);
                        ImGui::SameLine();
                        ImGui::TextUnformatted(tr("tile"));
                        ImGui::SameLine();
                        editorCombo(ui, "sprite-tile-mode", spriteTileModes, 2, 90.0F);
                        ImGui::SameLine();
                        ImGui::TextUnformatted(tr("sort"));
                        ImGui::SameLine();
                        editorCombo(ui, "sprite-sort-point", spriteSortPoints, 2, 75.0F);
                        ImGui::TextUnformatted(tr("mask"));
                        ImGui::SameLine();
                        editorCombo(ui, "sprite-mask-interaction", spriteMaskModes, 3, 75.0F);
                        hbn::asset::AssetGuid previewSpriteGuid;
                        if (parseAssetGuid(ui.value("sprite-guid"), previewSpriteGuid) &&
                            previewSpriteGuid.valid()) {
                            if (previewAssetService != nullptr) {
                                (void)previewAssets.ensureSprite(*previewAssetService,
                                                                 previewSpriteGuid);
                            }
                            const hbn::asset::SpriteView* previewView =
                                previewAssets.spriteView(previewSpriteGuid);
                            if (previewView != nullptr && previewView->valid &&
                                previewView->rect.z > 0.0F && previewView->rect.w > 0.0F) {
                                ImGui::Text(tr("border L/B/R/T %.1f / %.1f / %.1f / %.1f"),
                                            previewView->border.x, previewView->border.y,
                                            previewView->border.z, previewView->border.w);
                                ImGui::TextUnformatted(tr("border preview"));
                                const ImVec2 previewSize(72.0F, 72.0F);
                                ImGui::InvisibleButton("##sprite-border-preview", previewSize);
                                const ImVec2 previewMin = ImGui::GetItemRectMin();
                                const ImVec2 previewMax = ImGui::GetItemRectMax();
                                ImDrawList* draw = ImGui::GetWindowDrawList();
                                draw->AddRectFilled(previewMin, previewMax,
                                                    IM_COL32(32, 32, 32, 255));
                                draw->AddRect(previewMin, previewMax, IM_COL32(180, 180, 180, 255));
                                const float previewWidth = previewMax.x - previewMin.x;
                                const float previewHeight = previewMax.y - previewMin.y;
                                const float left = std::clamp(
                                    previewView->border.x / previewView->rect.z, 0.0F, 1.0F);
                                const float right = std::clamp(
                                    previewView->border.z / previewView->rect.z, 0.0F, 1.0F);
                                const float bottom = std::clamp(
                                    previewView->border.y / previewView->rect.w, 0.0F, 1.0F);
                                const float top = std::clamp(
                                    previewView->border.w / previewView->rect.w, 0.0F, 1.0F);
                                const ImU32 borderColor = IM_COL32(255, 190, 60, 255);
                                draw->AddLine(
                                    ImVec2(previewMin.x + previewWidth * left, previewMin.y),
                                    ImVec2(previewMin.x + previewWidth * left, previewMax.y),
                                    borderColor);
                                draw->AddLine(
                                    ImVec2(previewMax.x - previewWidth * right, previewMin.y),
                                    ImVec2(previewMax.x - previewWidth * right, previewMax.y),
                                    borderColor);
                                draw->AddLine(
                                    ImVec2(previewMin.x, previewMax.y - previewHeight * bottom),
                                    ImVec2(previewMax.x, previewMax.y - previewHeight * bottom),
                                    borderColor);
                                draw->AddLine(
                                    ImVec2(previewMin.x, previewMin.y + previewHeight * top),
                                    ImVec2(previewMax.x, previewMin.y + previewHeight * top),
                                    borderColor);
                            } else {
                                ImGui::TextDisabled(tr("border preview unavailable"));
                            }
                        }
                        row2("rgba r/g", "sprite-color-r", "sprite-color-g", 70.0F);
                        row2("rgba b/a", "sprite-color-b", "sprite-color-a", 70.0F);
                        row2("flip x/y (0/1)", "sprite-flip-x", "sprite-flip-y", 60.0F);
                        row2("alpha clip/cutoff", "sprite-alpha-clip", "sprite-alpha-cutoff",
                             70.0F);
                        row2("sorting layer/order", "sprite-sorting-layer", "sprite-sorting-order",
                             70.0F);
                        row2("priority/light layer", "sprite-renderer-priority",
                             "sprite-light-layer", 80.0F);
                        row2("cast/receive (0/1)", "sprite-cast-shadows", "sprite-receive-shadows",
                             60.0F);
                        editorButton(ui, "sprite-from-asset", "Use selected sprite");
                        ImGui::SameLine();
                        editorButton(ui, "apply-sprite-renderer", "Apply SpriteRenderer");
                        componentRemoveButton("SpriteRenderer", "SpriteRenderer");
                    }
                    if (componentHeader("SpriteMask", "SpriteMask")) {
                        editorField(ui, "sprite-mask-guid", "sprite guid (optional)", 240.0F);
                        row2("cutoff/front", "sprite-mask-cutoff", "sprite-mask-front", 70.0F);
                        row2("back/enabled (0/1)", "sprite-mask-back", "sprite-mask-enabled",
                             70.0F);
                        ImGui::TextDisabled(tr("Range is relative to this entity's SpriteRenderer "
                                               "sorting order; max 4 active masks."));
                        editorButton(ui, "sprite-mask-from-asset", "Use selected sprite");
                        ImGui::SameLine();
                        editorButton(ui, "apply-sprite-mask", "Apply SpriteMask");
                        componentRemoveButton("SpriteMask", "SpriteMask");
                    }
                    if (componentHeader("Planar Light", "PlanarLight")) {
                        editorField(ui, "planar-present", "present (0/1)", 60.0F);
                        static const char* planarShapes[] = {"Freeform", "Sprite", "Point",
                                                             "Global"};
                        static const char* planarOverlaps[] = {"Additive", "AlphaBlend"};
                        static const char* planarBlendModes[] = {"Additive", "Multiply",
                                                                 "Subtractive"};
                        static const char* planarMaskChannels[] = {
                            "None",      "R",         "G",         "B",        "A",
                            "OneMinusR", "OneMinusG", "OneMinusB", "OneMinusA"};
                        ImGui::TextUnformatted(tr("shape"));
                        ImGui::SameLine();
                        editorCombo(ui, "planar-shape", planarShapes, 4, 100.0F);
                        ImGui::SameLine();
                        ImGui::TextUnformatted(tr("overlap"));
                        ImGui::SameLine();
                        editorCombo(ui, "planar-overlap", planarOverlaps, 2, 100.0F);
                        row2("rgba r/g", "planar-color-r", "planar-color-g", 70.0F);
                        row2("rgba b/a", "planar-color-b", "planar-color-a", 70.0F);
                        row3("intensity/falloff/distance", "planar-intensity",
                             "planar-falloff-intensity", "planar-falloff-distance");
                        row3("inner/outer radius", "planar-inner-radius", "planar-outer-radius",
                             "planar-inner-angle");
                        row2("outer angle/blend style", "planar-outer-angle", "planar-blend-style",
                             80.0F);
                        row2("light order/light layer", "planar-light-order", "planar-light-layer",
                             80.0F);
                        editorField(ui, "planar-shape-path", "shape path (x y, ...)", 300.0F);
                        editorField(ui, "planar-cookie", "cookie guid", 250.0F);
                        editorField(ui, "planar-target-layers", "target sorting layers (ids)",
                                    250.0F);
                        row2("normal/distance", "planar-normal-map", "planar-normal-distance",
                             80.0F);
                        row3("shadows/intensity/softness", "planar-shadows",
                             "planar-shadow-intensity", "planar-shadow-softness");
                        row2("shadow falloff/volume", "planar-shadow-softness-falloff",
                             "planar-volume", 80.0F);
                        row2("volume intensity/shadow volume", "planar-volume-intensity",
                             "planar-shadow-volume-intensity", 90.0F);
                        row2("volume shadows/enabled", "planar-volume-shadows", "planar-enabled",
                             80.0F);
                        editorButton(ui, "planar-from-cookie", "Use selected sprite");
                        ImGui::SameLine();
                        editorButton(ui, "apply-planar-light", "Apply Planar Light");
                        componentRemoveButton("Planar Light", "PlanarLight");
                    }
                    if (componentHeader("Planar Shadow Caster", "PlanarShadowCaster")) {
                        editorField(ui, "planar-caster-present", "present (0/1)", 60.0F);
                        editorField(ui, "planar-caster-sprite", "sprite guid", 250.0F);
                        editorField(ui, "planar-caster-path", "shape path (x y, ...)", 300.0F);
                        row3("cutoff/casts/self", "planar-caster-cutoff", "planar-caster-casts",
                             "planar-caster-self");
                        editorField(ui, "planar-caster-target-layers",
                                    "target sorting layers (ids)", 250.0F);
                        row2("light layer/enabled", "planar-caster-light-layer",
                             "planar-caster-enabled", 90.0F);
                        editorButton(ui, "apply-planar-caster", "Apply Planar Shadow Caster");
                        componentRemoveButton("Planar Shadow Caster", "PlanarShadowCaster");
                    }
                    if (componentHeader("Planar Light Settings", "PlanarLightSettings")) {
                        static const char* planarStyleBlendModes[] = {"Additive", "Multiply",
                                                                      "Subtractive"};
                        static const char* planarStyleMaskChannels[] = {
                            "None",      "R",         "G",         "B",        "A",
                            "OneMinusR", "OneMinusG", "OneMinusB", "OneMinusA"};
                        editorField(ui, "planar-styles-present", "present (0/1)", 60.0F);
                        for (int index = 0; index < static_cast<int>(hbn::kMaxPlanarLightStyles);
                             ++index) {
                            const std::string prefix = "planar-style-" + std::to_string(index);
                            ImGui::PushID(prefix.c_str());
                            ImGui::Text("style %d", index);
                            ImGui::SameLine();
                            editorField(ui, prefix + "-enabled", "enabled", 55.0F);
                            ImGui::SameLine();
                            editorCombo(ui, prefix + "-blend", planarStyleBlendModes, 3, 100.0F);
                            ImGui::SameLine();
                            editorCombo(ui, prefix + "-mask", planarStyleMaskChannels, 9, 110.0F);
                            ImGui::PopID();
                        }
                        editorButton(ui, "apply-planar-styles", "Apply Planar Light Settings");
                        componentRemoveButton("Planar Light Settings", "PlanarLightSettings");
                    }
                    if (componentHeader("Camera", "Camera")) {
                        row2("present/ortho (0/1)", "camera-present", "camera-projection", 60.0F);
                        row3("yfov/near/far", "camera-yfov", "camera-near", "camera-far");
                        row3("xmag/ymag/priority", "camera-xmag", "camera-ymag", "camera-priority");
                        editorField(ui, "camera-culling-mask", "culling mask", 100.0F);
                        row3("clear rgba (r)", "camera-clear-r", "camera-clear-g",
                             "camera-clear-b");
                        editorField(ui, "camera-clear-a", "clear a", 60.0F);
                        editorButton(ui, "apply-camera", "Apply Camera");
                        componentRemoveButton("Camera", "Camera");
                    }
                    if (componentHeader("Light", "Light")) {
                        row2("present/type", "light-present", "light-type", 60.0F);
                        row3("color rgb", "light-color-r", "light-color-g", "light-color-b");
                        editorField(ui, "light-intensity", "intensity", 60.0F);
                        row3("range/inner/outer", "light-range", "light-inner-cone",
                             "light-outer-cone");
                        row2("shadows/layer", "light-cast-shadows", "light-layer-mask", 80.0F);
                        editorButton(ui, "apply-light", "Apply Light");
                        componentRemoveButton("Light", "Light");
                    }
                    if (componentHeader("AudioSource", "AudioSource")) {
                        row3("present/bus/priority", "audio-present", "audio-bus",
                             "audio-priority");
                        editorField(ui, "audio-clip", "clip guid", 240.0F);
                        row3("volume/pitch/loop", "audio-volume", "audio-pitch", "audio-loop");
                        row3("awake/spatial/rolloff", "audio-play-on-awake", "audio-spatial",
                             "audio-rolloff");
                        row2("min/max distance", "audio-min-distance", "audio-max-distance", 70.0F);
                        editorButton(ui, "audio-from-asset", "Use selected clip");
                        ImGui::SameLine();
                        editorButton(ui, "apply-audio-source", "Apply AudioSource");
                        componentRemoveButton("AudioSource", "AudioSource");
                    }
                    if (componentHeader("VideoPlayer", "VideoPlayer")) {
                        editorField(ui, "video-present", "present (0/1)", 60.0F);
                        editorField(ui, "video-render-mode",
                                    "render mode (0=fullscreen, 1=surface)", 180.0F);
                        editorField(ui, "video-aspect-mode", "aspect (0=fit, 1=cover, 2=stretch)",
                                    180.0F);
                        editorField(ui, "video-asset-path", "video path", 280.0F);
                        editorField(ui, "video-subtitle-path", "subtitle path (optional)", 280.0F);
                        editorField(ui, "video-clip", "clip guid (optional)", 240.0F);
                        editorField(ui, "video-awake", "play on awake (0/1)", 80.0F);
                        editorField(ui, "video-paused", "paused (0/1)", 80.0F);
                        editorField(ui, "video-loop", "loop (0/1)", 80.0F);
                        row3("muted/embed/subtitles", "video-muted", "video-mute-embedded",
                             "video-subtitles");
                        row2("volume/speed", "video-volume", "video-speed", 70.0F);
                        row2("surface w/h", "video-surface-x", "video-surface-y", 70.0F);
                        row3("double/post/sort", "video-double-sided", "video-post-process",
                             "video-sort-layer");
                        row2("sort order/priority", "video-sort-order", "video-render-priority",
                             80.0F);
                        editorButton(ui, "video-from-asset", "Use selected video");
                        ImGui::SameLine();
                        editorButton(ui, "video-subtitle-from-asset", "Use selected subtitle");
                        ImGui::SameLine();
                        editorButton(ui, "apply-video-player", "Apply VideoPlayer");
                        componentRemoveButton("VideoPlayer", "VideoPlayer");
                    }
                    if (componentHeader("Decal", "Decal")) {
                        row3("present/enabled/layer", "decal-present", "decal-enabled",
                             "decal-layer-mask");
                        editorField(ui, "decal-channel-mask", "channel mask", 80.0F);
                        editorField(ui, "decal-albedo", "albedo guid", 240.0F);
                        row3("position", "decal-position-x", "decal-position-y",
                             "decal-position-z");
                        row3("rotation", "decal-rotation-x", "decal-rotation-y",
                             "decal-rotation-z");
                        row3("size", "decal-size-x", "decal-size-y", "decal-size-z");
                        row3("rgba", "decal-color-r", "decal-color-g", "decal-color-b");
                        row2("alpha/opacity", "decal-color-a", "decal-opacity", 60.0F);
                        editorButton(ui, "decal-from-asset", "Use selected albedo");
                        ImGui::SameLine();
                        editorButton(ui, "apply-decal", "Apply Decal");
                        componentRemoveButton("Decal", "Decal");
                    }
                    if (componentHeader("ReflectionProbe", "ReflectionProbe")) {
                        row2("present/enabled", "probe-present", "probe-enabled", 60.0F);
                        editorField(ui, "probe-image", "image guid", 240.0F);
                        row3("position", "probe-position-x", "probe-position-y",
                             "probe-position-z");
                        row3("rotation", "probe-rotation-x", "probe-rotation-y",
                             "probe-rotation-z");
                        row3("extents", "probe-extents-x", "probe-extents-y", "probe-extents-z");
                        row2("blend/intensity", "probe-blend", "probe-intensity", 70.0F);
                        editorButton(ui, "probe-from-asset", "Use selected image");
                        ImGui::SameLine();
                        editorButton(ui, "apply-reflection-probe", "Apply ReflectionProbe");
                        componentRemoveButton("ReflectionProbe", "ReflectionProbe");
                    }
                    if (componentHeader("LocalFog", "LocalFogVolume")) {
                        row3("present/enabled/shape", "fog-present", "fog-enabled", "fog-shape");
                        editorField(ui, "fog-falloff", "falloff", 60.0F);
                        row3("center", "fog-center-x", "fog-center-y", "fog-center-z");
                        row3("rotation", "fog-rotation-x", "fog-rotation-y", "fog-rotation-z");
                        row3("size", "fog-size-x", "fog-size-y", "fog-size-z");
                        row3("albedo", "fog-albedo-r", "fog-albedo-g", "fog-albedo-b");
                        row2("mean path/aniso", "fog-mean-free-path", "fog-anisotropy", 70.0F);
                        row2("fade start/end", "fog-fade-start", "fog-fade-end", 70.0F);
                        editorField(ui, "fog-mask", "mask guid", 240.0F);
                        editorField(ui, "fog-mask-intensity", "mask intensity", 70.0F);
                        editorButton(ui, "fog-from-asset", "Use selected mask");
                        ImGui::SameLine();
                        editorButton(ui, "apply-local-fog", "Apply LocalFog");
                        componentRemoveButton("LocalFog", "LocalFogVolume");
                    }
                    if (componentHeader("RigidBody", "RigidBody")) {
                        row3("present/motion/interp", "rb-present", "rb-motion-type",
                             "rb-interpolation");
                        row3("mass/drag/angular", "rb-mass", "rb-drag", "rb-angular-drag");
                        row2("gravity/constraints", "rb-gravity", "rb-constraints", 80.0F);
                        editorButton(ui, "apply-rigidbody", "Apply RigidBody");
                        componentRemoveButton("RigidBody", "RigidBody");
                    }
                    if (componentHeader("Collider", "Collider")) {
                        row3("present/shape/trigger", "collider-present", "collider-shape",
                             "collider-trigger");
                        row2("double-sided/layer", "collider-double-sided", "collider-layer",
                             80.0F);
                        row3("size", "collider-size-x", "collider-size-y", "collider-size-z");
                        row3("center", "collider-center-x", "collider-center-y",
                             "collider-center-z");
                        row2("friction/restitution", "collider-friction", "collider-restitution",
                             70.0F);
                        row2("layer/mask", "collider-layer", "collider-mask", 100.0F);
                        editorButton(ui, "apply-collider", "Apply Collider");
                        componentRemoveButton("Collider", "Collider");
                    }
                    if (componentHeader("CompoundCollider", "CompoundCollider")) {
                        row2("present/trigger", "compound-present", "compound-trigger", 60.0F);
                        row2("friction/restitution", "compound-friction", "compound-restitution",
                             70.0F);
                        row2("layer/mask", "compound-layer", "compound-mask", 100.0F);
                        editorField(ui, "compound-parts",
                                    "parts (shape cx cy cz rx ry rz sx sy sz ; ...)", 460.0F);
                        editorButton(ui, "compound-add-part", "Add Part");
                        ImGui::SameLine();
                        editorButton(ui, "compound-remove-part", "Remove Last Part");
                        ImGui::SameLine();
                        editorButton(ui, "apply-compound", "Apply CompoundCollider");
                        componentRemoveButton("CompoundCollider", "CompoundCollider");
                    }
                    if (componentHeader("CharacterController", "CharacterController")) {
                        row3("present/gravity/mask", "character-present", "character-gravity",
                             "character-mask");
                        row3("radius/height/mass", "character-radius", "character-height",
                             "character-mass");
                        row2("strength/slope", "character-max-strength", "character-max-slope",
                             70.0F);
                        editorButton(ui, "apply-character-controller", "Apply CharacterController");
                        componentRemoveButton("CharacterController", "CharacterController");
                    }
                    if (componentHeader("NavAgent", "NavAgent")) {
                        row3("present/type/avoidance", "navagent-present", "navagent-type",
                             "navagent-avoidance");
                        row3("radius/height/speed", "navagent-radius", "navagent-height",
                             "navagent-speed");
                        row2("stopping/area mask", "navagent-stopping", "navagent-area-mask",
                             80.0F);
                        editorField(ui, "navagent-enabled", "enabled (0/1)", 80.0F);
                        editorButton(ui, "apply-navagent", "Apply NavAgent");
                        componentRemoveButton("NavAgent", "NavAgent");
                    }
                    if (componentHeader("NavMeshVolume", "NavMeshVolume")) {
                        row3("present/area/source", "navvolume-present", "navvolume-area",
                             "navvolume-source");
                        row3("center", "navvolume-center-x", "navvolume-center-y",
                             "navvolume-center-z");
                        row3("extents", "navvolume-extent-x", "navvolume-extent-y",
                             "navvolume-extent-z");
                        editorField(ui, "navvolume-enabled", "enabled (0/1)", 80.0F);
                        editorButton(ui, "apply-navvolume", "Apply NavMeshVolume");
                        componentRemoveButton("NavMeshVolume", "NavMeshVolume");
                    }
                    if (componentHeader("BehaviorTreeAgent", "BehaviorTree")) {
                        row2("present/enabled", "bt-present", "bt-enabled", 60.0F);
                        editorField(ui, "bt-tick", "tick interval", 80.0F);
                        editorField(ui, "bt-asset", "asset guid", 260.0F);
                        editorField(ui, "bt-board", "blackboard (name=value ; ...)", 360.0F);
                        ImGui::TextWrapped(tr("nodes: %s"), ui.value("bt-debug").c_str());
                        editorButton(ui, "load-bt-debug", "Load BT tree");
                        editorButton(ui, "apply-behavior-tree", "Apply BehaviorTree");
                        componentRemoveButton("BehaviorTreeAgent", "BehaviorTreeAgent");
                    }
                    if (componentHeader("Joint", "Joint")) {
                        row3("present/connected/kind", "joint-present", "joint-connected",
                             "joint-kind");
                        row3("anchor A", "joint-anchor-a-x", "joint-anchor-a-y",
                             "joint-anchor-a-z");
                        row3("anchor B", "joint-anchor-b-x", "joint-anchor-b-y",
                             "joint-anchor-b-z");
                        row3("axis", "joint-axis-x", "joint-axis-y", "joint-axis-z");
                        row2("distance min/max", "joint-min-distance", "joint-max-distance", 70.0F);
                        row2("angle min/max", "joint-min-angle", "joint-max-angle", 70.0F);
                        editorButton(ui, "apply-joint", "Apply Joint");
                        componentRemoveButton("Joint", "Joint");
                    }
                    if (componentHeader("RigidBody2D", "RigidBody2D")) {
                        row3("present/motion/enabled", "rb2-present", "rb2-motion-type",
                             "rb2-enabled");
                        row2("mass/gravity", "rb2-mass", "rb2-gravity", 70.0F);
                        row2("linear/angular drag", "rb2-linear-drag", "rb2-angular-drag", 70.0F);
                        row2("fixed rotation/continuous", "rb2-fixed-rotation", "rb2-continuous",
                             80.0F);
                        editorButton(ui, "apply-rigidbody2d", "Apply RigidBody2D");
                        componentRemoveButton("RigidBody2D", "RigidBody2D");
                    }
                    if (componentHeader("Collider2D", "Collider2D")) {
                        row3("present/shape/enabled", "collider2-present", "collider2-shape",
                             "collider2-enabled");
                        row3("size x/y/radius", "collider2-size-x", "collider2-size-y",
                             "collider2-radius");
                        row2("offset x/y", "collider2-offset-x", "collider2-offset-y", 70.0F);
                        editorField(ui, "collider2-points", "points (x y ; ...)", 260.0F);
                        row2("trigger/friction", "collider2-trigger", "collider2-friction", 70.0F);
                        row2("one-way/restitution", "collider2-one-way", "collider2-restitution",
                             70.0F);
                        row2("layer/mask", "collider2-layer", "collider2-mask", 70.0F);
                        editorButton(ui, "apply-collider2d", "Apply Collider2D");
                        componentRemoveButton("Collider2D", "Collider2D");
                    }
                    if (componentHeader("Joint2D", "Joint2D")) {
                        row3("present/connected/kind", "joint2-present", "joint2-connected",
                             "joint2-kind");
                        row2("anchor A x/y", "joint2-anchor-a-x", "joint2-anchor-a-y", 70.0F);
                        row2("anchor B x/y", "joint2-anchor-b-x", "joint2-anchor-b-y", 70.0F);
                        row2("axis x/y", "joint2-axis-x", "joint2-axis-y", 70.0F);
                        row3("length/limit/motor", "joint2-length", "joint2-enable-limit",
                             "joint2-enable-motor");
                        row2("limits min/max", "joint2-min-limit", "joint2-max-limit", 70.0F);
                        row2("motor speed/force", "joint2-motor-speed", "joint2-max-motor-force",
                             70.0F);
                        row2("spring freq/damping", "joint2-frequency", "joint2-damping", 70.0F);
                        row2("collide/enabled", "joint2-collide-connected", "joint2-enabled",
                             70.0F);
                        editorButton(ui, "apply-joint2d", "Apply Joint2D");
                        componentRemoveButton("Joint2D", "Joint2D");
                    }
                    if (componentHeader("WheeledVehicle2D", "WheeledVehicle2D")) {
                        row3("present/motor/enabled", "vehicle2-present", "vehicle2-motor-speed",
                             "vehicle2-enabled");
                        editorField(ui, "vehicle2-wheels",
                                    "wheels (entity ax ay bx by axisX axisY freq damp limit min "
                                    "max motor torque drive)",
                                    440.0F);
                        editorButton(ui, "apply-wheeled-vehicle2d", "Apply WheeledVehicle2D");
                        componentRemoveButton("WheeledVehicle2D", "WheeledVehicle2D");
                    }
                    if (componentHeader("WheeledVehicle", "WheeledVehicle")) {
                        row2("present/chassis", "vehicle-present", "vehicle-chassis", 100.0F);
                        row3("up", "vehicle-up-x", "vehicle-up-y", "vehicle-up-z");
                        row3("forward", "vehicle-forward-x", "vehicle-forward-y",
                             "vehicle-forward-z");
                        row2("pitch-roll/torque", "vehicle-max-pitch", "vehicle-max-torque", 70.0F);
                        row2("engine RPM idle/max", "vehicle-engine-idle", "vehicle-engine-max",
                             70.0F);
                        row2("diff split/arb", "vehicle-diff-split", "vehicle-arb-stiffness",
                             70.0F);
                        editorField(ui, "vehicle-torque-curve", "torque curve (rpm ratio ; ...)",
                                    320.0F);
                        editorField(ui, "vehicle-wheels", "wheels (8 or 14 floats each)", 360.0F);
                        editorButton(ui, "apply-wheeled-vehicle", "Apply WheeledVehicle");
                        componentRemoveButton("WheeledVehicle", "WheeledVehicle");
                    }
                    if (componentHeader("Ragdoll", "Ragdoll")) {
                        row3("present/active/gravity", "ragdoll-present", "ragdoll-active",
                             "ragdoll-gravity");
                        row2("layer/mask", "ragdoll-layer", "ragdoll-mask", 100.0F);
                        editorField(ui, "ragdoll-bones",
                                    "bones (entity parent ax ay az radius halfHeight mass)",
                                    420.0F);
                        editorButton(ui, "apply-ragdoll", "Apply Ragdoll");
                        ImGui::SameLine();
                        editorButton(ui, "generate-ragdoll", "Generate from hierarchy");
                        componentRemoveButton("Ragdoll", "Ragdoll");
                    }
                    if (componentHeader("Animation", "AnimationPlayer")) {
                        row3("present/playing/root", "animation-present", "animation-playing",
                             "animation-root-motion");
                        ImGui::TextUnformatted(tr(ui.text("animation-clip-count").c_str()));
                        row3("clip/speed/time", "animation-clip-index", "animation-speed",
                             "animation-time");
                        row2("fade duration/mode", "animation-fade-duration", "animation-fade-mode",
                             70.0F);
                        editorField(ui, "animation-sequence-mode", "sequence mode", 60.0F);
                        editorButton(ui, "apply-animation", "Apply Animation");
                        componentRemoveButton("Animation", "AnimationPlayer");
                    }
                    if (componentHeader("BlendTree", "AnimationBlendTree")) {
                        row3("present/enabled/sync", "blend-tree-present", "blend-tree-enabled",
                             "blend-tree-sync");
                        row3("mode/x/y", "blend-tree-mode", "blend-tree-param-x",
                             "blend-tree-param-y");
                        editorField(ui, "blend-tree-samples", "samples (clip x y ; ...)", 360.0F);
                        editorButton(ui, "apply-blend-tree", "Apply AnimationBlendTree");
                        componentRemoveButton("BlendTree", "AnimationBlendTree");
                    }
                    if (componentHeader("AnimationRig", "AnimationRig")) {
                        editorField(ui, "ik-rig-present", "present (0/1)", 60.0F);
                        editorField(ui, "ik-rig-bones", "bones (role:bone ; ...)", 360.0F);

                        componentRemoveButton("AnimationRig", "AnimationRig");
                    }
                    if (componentHeader("FootIK", "AnimationFootIK")) {
                        row3("present/enabled/ground", "ik-foot-present", "ik-foot-enabled",
                             "ik-foot-ground");
                        editorField(ui, "ik-foot-left",
                                    "left (space:id:px py pz qx qy qz qw weights)", 420.0F);
                        editorField(ui, "ik-foot-right", "right", 420.0F);
                        row3("mask/step/offset", "ik-foot-mask", "ik-foot-step", "ik-foot-offset");
                        row2("hip/weight", "ik-foot-hip", "ik-foot-weight", 70.0F);

                        componentRemoveButton("AnimationFootIK", "AnimationFootIK");
                    }
                    if (componentHeader("HandIK", "AnimationHandIK")) {
                        row2("present/enabled", "ik-hand-present", "ik-hand-enabled", 60.0F);
                        editorField(ui, "ik-hand-left",
                                    "left (space:id:px py pz qx qy qz qw weights)", 420.0F);
                        editorField(ui, "ik-hand-right", "right", 420.0F);
                        editorField(ui, "ik-hand-weight", "weight", 70.0F);

                        componentRemoveButton("AnimationHandIK", "AnimationHandIK");
                    }
                    if (componentHeader("LookAtIK", "AnimationLookAtIK")) {
                        row2("present/enabled", "ik-lookat-present", "ik-lookat-enabled", 60.0F);
                        editorField(ui, "ik-lookat-target",
                                    "target (space:id:px py pz qx qy qz qw weights)", 420.0F);
                        row3("body/head/eyes", "ik-lookat-body", "ik-lookat-head",
                             "ik-lookat-eyes");
                        row3("clamp/yaw/pitch", "ik-lookat-clamp", "ik-lookat-yaw",
                             "ik-lookat-pitch");

                        componentRemoveButton("AnimationLookAtIK", "AnimationLookAtIK");
                    }
                    editorButton(ui, "apply-animation-ik", "Apply Animation IK");
                    if (componentHeader("AnimationLOD", "AnimationLOD")) {
                        row3("present/enabled/stride", "lod-present", "lod-enabled", "lod-stride");
                        row3("full/half/low", "lod-full", "lod-half", "lod-low");
                        editorField(ui, "lod-cull", "cull distance", 100.0F);
                        editorButton(ui, "apply-animation-lod", "Apply AnimationLOD");
                        componentRemoveButton("AnimationLOD", "AnimationLOD");
                    }
                    if (componentHeader("Morph", "MorphWeights")) {
                        editorField(ui, "morph-present", "present (0/1)", 60.0F);
                        editorField(ui, "morph-weights", "weights", 240.0F);
                        ImGui::TextUnformatted(tr(ui.text("morph-targets").c_str()));
                        editorButton(ui, "apply-morph", "Apply Morph");
                        componentRemoveButton("Morph", "MorphWeights");
                    }
                    if (componentHeader("AudioListener", "AudioListener")) {
                        row2("present/enabled", "listener-present", "listener-enabled", 60.0F);
                        editorButton(ui, "apply-audio-listener", "Apply AudioListener");
                        componentRemoveButton("AudioListener", "AudioListener");
                    }
                    if (componentHeader("AudioReverbZone", "AudioReverbZone")) {
                        row3("present/enabled/preset", "reverb-present", "reverb-enabled",
                             "reverb-preset");
                        row2("priority/transition", "reverb-priority", "reverb-transition", 70.0F);
                        row3("half extents", "reverb-extents-x", "reverb-extents-y",
                             "reverb-extents-z");
                        editorButton(ui, "apply-audio-reverb", "Apply AudioReverbZone");
                        componentRemoveButton("AudioReverbZone", "AudioReverbZone");
                    }
                    if (componentHeader("VfxEmitter", "VfxEmitter")) {
                        row2("present/playing", "vfx-present", "vfx-playing", 60.0F);
                        editorField(ui, "vfx-name", "effect name", 180.0F);
                        editorField(ui, "vfx-asset", "asset path (.vfxb/.vfx.json optional)",
                                    280.0F);
                        editorButton(ui, "vfx-from-asset", "Use selected VFX asset");
                        editorButton(ui, "vfx-save-asset", "Save as VFX asset");
                        row3("emission/lifetime/speed", "vfx-emission-rate", "vfx-lifetime",
                             "vfx-start-speed");
                        row3("gravity xyz", "vfx-gravity-x", "vfx-gravity-y", "vfx-gravity-z");
                        row2("size/duration", "vfx-size", "vfx-duration", 70.0F);
                        row2("looping/max particles", "vfx-looping", "vfx-max-particles", 100.0F);
                        row3("seed/soft/unlit", "vfx-seed", "vfx-soft", "vfx-unlit");
                        editorField(ui, "vfx-soft-distance", "soft distance", 70.0F);
                        row3("play rate/awake/gpu desc", "vfx-play-rate", "vfx-play-on-awake",
                             "vfx-gpu-effect-desc");
                        row3("base color rgb", "vfx-color-r", "vfx-color-g", "vfx-color-b");
                        editorField(ui, "vfx-color-a", "base alpha", 60.0F);
                        row3("start color rgb", "vfx-color-start-r", "vfx-color-start-g",
                             "vfx-color-start-b");
                        editorField(ui, "vfx-color-start-a", "start alpha", 60.0F);
                        row3("end color rgb", "vfx-color-end-r", "vfx-color-end-g",
                             "vfx-color-end-b");
                        editorField(ui, "vfx-color-end-a", "end alpha", 60.0F);
                        row2("size start/end", "vfx-size-start", "vfx-size-end", 70.0F);
                        row2("alpha start/end", "vfx-alpha-start", "vfx-alpha-end", 70.0F);
                        row2("emission start/end", "vfx-emission-start", "vfx-emission-end", 70.0F);
                        row3("sorting layer/order/priority", "vfx-sorting-layer",
                             "vfx-sorting-order", "vfx-renderer-priority");
                        editorButton(ui, "apply-vfx-emitter", "Apply VfxEmitter");
                        componentRemoveButton("VfxEmitter", "VfxEmitter");
                    }
                    if (ImGui::CollapsingHeader(tr("Components"))) {
                        static const char* componentTypes[] = {"Camera",
                                                               "Light",
                                                               "MeshRenderer",
                                                               "SpriteRenderer",
                                                               "PlanarLight",
                                                               "PlanarShadowCaster",
                                                               "PlanarLightSettings",
                                                               "Script",
                                                               "AudioSource",
                                                               "VideoPlayer",
                                                               "AudioListener",
                                                               "AudioReverbZone",
                                                               "Decal",
                                                               "ReflectionProbe",
                                                               "LocalFogVolume",
                                                               "RigidBody",
                                                               "Collider",
                                                               "CompoundCollider",
                                                               "CharacterController",
                                                               "Joint",
                                                               "RigidBody2D",
                                                               "Collider2D",
                                                               "Joint2D",
                                                               "WheeledVehicle2D",
                                                               "WheeledVehicle",
                                                               "Ragdoll",
                                                               "AnimationPlayer",
                                                               "AnimationBlendTree",
                                                               "AnimationLOD",
                                                               "AnimationRig",
                                                               "AnimationFootIK",
                                                               "AnimationHandIK",
                                                               "AnimationLookAtIK",
                                                               "MorphWeights",
                                                               "VfxEmitter"};
                        ImGui::TextUnformatted(tr("type"));
                        ImGui::SameLine();
                        editorCombo(ui, "component-type", componentTypes, 35, 180.0F);
                        editorButton(ui, "add-component", "Add component");
                        ImGui::SameLine();
                        editorButton(ui, "remove-component", "Remove component");
                    }
                    ImGui::EndChild();
                }
                ImGui::End();
            }

            if (showProfilerWindow) {
                profilerWindow.draw(editorProfilerModel, &showProfilerWindow, &device,
                                    &gpuCaptureStatus);
            }

            if (csharpUiReady) {
                std::string reloadStatus;
                if (csharpUiHost.pollForChanges(&reloadStatus)) {
                    csharpUiStatus = reloadStatus;
                    ui.clearModelValues("csharp-");
                    std::fprintf(stderr, "%s\n", reloadStatus.c_str());
                }
            }

            if (showCSharpToolsWindow) {
                if (ImGui::Begin(trId("C# Tools", "C# Tools").c_str(), &showCSharpToolsWindow,
                                 panelFlags)) {
                    if (!csharpUiReady) {
                        ImGui::TextWrapped("%s", csharpUiStatus.c_str());
                    } else {
                        ImGui::TextDisabled("%s", csharpUiStatus.c_str());
                        ImGui::Separator();
                        ImGui::BeginChild("##csharp-scroll", ImVec2(0.0F, 0.0F),
                                          ImGuiChildFlags_Borders);
                        const std::vector<hbn::editor::EditorHierarchyItem> hierarchyItems =
                            hierarchy.items();
                        std::string selectedName;
                        bool selectedDisabled = false;
                        for (const hbn::editor::EditorHierarchyItem& item : hierarchyItems) {
                            if (item.id == hierarchy.selected()) {
                                selectedName = item.name;
                                selectedDisabled = item.disabled;
                                break;
                            }
                        }
                        hbn::editor::EditorTransform csharpTransform;
                        const bool csharpHasTransform =
                            inspector.read(hierarchy.selected(), csharpTransform);
                        const hbn::Vec3 csharpRotation =
                            csharpHasTransform
                                ? hbn::editor::quaternionToEulerDegrees(csharpTransform.rotation)
                                : hbn::Vec3{};
                        hbn::editor::EditorScriptSettings csharpScript;
                        const bool csharpHasScript =
                            inspector.readScript(hierarchy.selected(), csharpScript) &&
                            csharpScript.present;
                        std::vector<hbn::ScriptProperty> csharpScriptProperties;
                        (void)inspector.readScriptProperties(hierarchy.selected(),
                                                             csharpScriptProperties);
                        hbn::editor::EditorMeshRendererSettings csharpMesh;
                        const bool csharpHasMeshRenderer =
                            inspector.readMeshRenderer(hierarchy.selected(), csharpMesh) &&
                            csharpMesh.present;
                        hbn::editor::EditorSpriteRendererSettings csharpSprite;
                        const bool csharpHasSpriteRenderer =
                            inspector.readSpriteRenderer(hierarchy.selected(), csharpSprite) &&
                            csharpSprite.present;
                        hbn::editor::EditorSpriteMaskSettings csharpSpriteMask;
                        const bool csharpHasSpriteMask =
                            inspector.readSpriteMask(hierarchy.selected(), csharpSpriteMask) &&
                            csharpSpriteMask.present;
                        hbn::editor::EditorCameraSettings csharpCamera;
                        const bool csharpHasCamera =
                            inspector.readCamera(hierarchy.selected(), csharpCamera) &&
                            csharpCamera.present;
                        hbn::editor::EditorLightSettings csharpLight;
                        const bool csharpHasLight =
                            inspector.readLight(hierarchy.selected(), csharpLight) &&
                            csharpLight.present;
                        hbn::editor::EditorAudioSourceSettings csharpAudio;
                        const bool csharpHasAudio =
                            inspector.readAudioSource(hierarchy.selected(), csharpAudio) &&
                            csharpAudio.present;
                        hbn::editor::EditorAudioListenerSettings csharpListener;
                        const bool csharpHasListener =
                            inspector.readAudioListener(hierarchy.selected(), csharpListener) &&
                            csharpListener.present;
                        hbn::editor::EditorAudioReverbSettings csharpReverb;
                        const bool csharpHasReverb =
                            inspector.readAudioReverb(hierarchy.selected(), csharpReverb) &&
                            csharpReverb.present;
                        hbn::editor::EditorVideoPlayerSettings csharpVideo;
                        const bool csharpHasVideo =
                            inspector.readVideoPlayer(hierarchy.selected(), csharpVideo) &&
                            csharpVideo.present;
                        hbn::editor::EditorDecalSettings csharpDecal;
                        const bool csharpHasDecal =
                            inspector.readDecal(hierarchy.selected(), csharpDecal) &&
                            csharpDecal.present;
                        hbn::editor::EditorReflectionProbeSettings csharpProbe;
                        const bool csharpHasProbe =
                            inspector.readReflectionProbe(hierarchy.selected(), csharpProbe) &&
                            csharpProbe.present;
                        hbn::editor::EditorLocalFogSettings csharpFog;
                        const bool csharpHasFog =
                            inspector.readLocalFog(hierarchy.selected(), csharpFog) &&
                            csharpFog.present;
                        hbn::editor::EditorMorphSettings csharpMorph;
                        const bool csharpHasMorph =
                            inspector.readMorph(hierarchy.selected(), csharpMorph) &&
                            csharpMorph.present;
                        hbn::editor::EditorAnimationSettings csharpAnimation;
                        const bool csharpHasAnimation =
                            inspector.readAnimation(hierarchy.selected(), csharpAnimation) &&
                            csharpAnimation.present;
                        hbn::editor::EditorAnimationBlendTreeSettings csharpBlendTree;
                        const bool csharpHasBlendTree =
                            inspector.readAnimationBlendTree(hierarchy.selected(),
                                                             csharpBlendTree) &&
                            csharpBlendTree.present;
                        hbn::editor::EditorAnimationIKSettings csharpIK;
                        const bool csharpHasIK =
                            inspector.readAnimationIK(hierarchy.selected(), csharpIK) &&
                            (csharpIK.rigPresent || csharpIK.footPresent || csharpIK.handPresent ||
                             csharpIK.lookAtPresent);
                        hbn::editor::EditorAnimationLODSettings csharpLOD;
                        const bool csharpHasLOD =
                            inspector.readAnimationLOD(hierarchy.selected(), csharpLOD) &&
                            csharpLOD.present;
                        hbn::editor::EditorRigidBodySettings csharpBody;
                        const bool csharpHasBody =
                            inspector.readRigidBody(hierarchy.selected(), csharpBody) &&
                            csharpBody.present;
                        hbn::editor::EditorColliderSettings csharpCollider;
                        const bool csharpHasCollider =
                            inspector.readCollider(hierarchy.selected(), csharpCollider) &&
                            csharpCollider.present;
                        hbn::editor::EditorCompoundColliderSettings csharpCompound;
                        const bool csharpHasCompound =
                            inspector.readCompoundCollider(hierarchy.selected(), csharpCompound) &&
                            csharpCompound.present;
                        hbn::editor::EditorJointSettings csharpJoint;
                        const bool csharpHasJoint =
                            inspector.readJoint(hierarchy.selected(), csharpJoint) &&
                            csharpJoint.present;
                        hbn::editor::EditorCharacterControllerSettings csharpCharacter;
                        const bool csharpHasCharacter =
                            inspector.readCharacterController(hierarchy.selected(),
                                                              csharpCharacter) &&
                            csharpCharacter.present;
                        const entt::entity csharpNavEntity =
                            editorWorld.lookup(hierarchy.selected());
                        const auto* csharpNavAgent =
                            csharpNavEntity != entt::null
                                ? editorWorld.registry().try_get<hbn::NavAgent>(csharpNavEntity)
                                : nullptr;
                        const auto* csharpNavVolume =
                            csharpNavEntity != entt::null
                                ? editorWorld.registry().try_get<hbn::NavMeshVolume>(
                                      csharpNavEntity)
                                : nullptr;
                        const auto* csharpBehaviorTree =
                            csharpNavEntity != entt::null
                                ? editorWorld.registry().try_get<hbn::BehaviorTreeAgent>(
                                      csharpNavEntity)
                                : nullptr;
                        hbn::editor::EditorWheeledVehicleSettings csharpVehicle;
                        const bool csharpHasVehicle =
                            inspector.readWheeledVehicle(hierarchy.selected(), csharpVehicle) &&
                            csharpVehicle.present;
                        hbn::editor::EditorRagdollSettings csharpRagdoll;
                        const bool csharpHasRagdoll =
                            inspector.readRagdoll(hierarchy.selected(), csharpRagdoll) &&
                            csharpRagdoll.present;
                        hbn::editor::EditorVfxEmitterSettings csharpVfx;
                        const bool csharpHasVfx =
                            inspector.readVfxEmitter(hierarchy.selected(), csharpVfx) &&
                            csharpVfx.present;
                        hbn::editor::EditorRigidBody2DSettings csharpBody2D;
                        const bool csharpHasBody2D =
                            inspector.readRigidBody2D(hierarchy.selected(), csharpBody2D) &&
                            csharpBody2D.present;
                        hbn::editor::EditorCollider2DSettings csharpCollider2D;
                        const bool csharpHasCollider2D =
                            inspector.readCollider2D(hierarchy.selected(), csharpCollider2D) &&
                            csharpCollider2D.present;
                        hbn::editor::EditorJoint2DSettings csharpJoint2D;
                        const bool csharpHasJoint2D =
                            inspector.readJoint2D(hierarchy.selected(), csharpJoint2D) &&
                            csharpJoint2D.present;
                        const std::string csharpCameraProjection =
                            csharpCamera.projection == hbn::CameraProjection::Orthographic
                                ? "Orthographic"
                                : "Perspective";
                        if (panelsDirty || hierarchy.selected() != lastCSharpSelectedId) {
                            ui.clearModelValues("csharp-");
                            lastCSharpSelectedId = hierarchy.selected();
                        }
                        hbn::World& csharpWorld = activeWorld();
                        const entt::entity csharpEntity = csharpWorld.lookup(hierarchy.selected());
                        std::string attachedComponents = "[";
                        std::string addComponentTypes = "[";
                        bool firstAttached = true;
                        bool firstAddable = true;
                        if (csharpEntity != entt::null) {
                            for (const ComponentProbe& probe : kComponentProbes) {
                                if (!firstAddable) {
                                    addComponentTypes += ',';
                                }
                                addComponentTypes += "\"";
                                addComponentTypes += probe.type;
                                addComponentTypes += "\"";
                                firstAddable = false;
                                if (!probe.has(csharpWorld, csharpEntity)) {
                                    continue;
                                }
                                if (!firstAttached) {
                                    attachedComponents += ',';
                                }
                                attachedComponents += "\"";
                                attachedComponents += probe.type;
                                attachedComponents += "\"";
                                firstAttached = false;
                            }
                        }
                        attachedComponents += ']';
                        addComponentTypes += ']';
                        const std::size_t listedEntityCount =
                            std::min(hierarchyItems.size(), std::size_t{128});
                        std::vector<std::string> csharpScriptPropertyNames;
                        std::vector<std::string> csharpScriptPropertyTypes;
                        std::vector<std::string> csharpScriptPropertyValues;
                        csharpScriptPropertyNames.reserve(csharpScriptProperties.size());
                        csharpScriptPropertyTypes.reserve(csharpScriptProperties.size());
                        csharpScriptPropertyValues.reserve(csharpScriptProperties.size());
                        for (const hbn::ScriptProperty& property : csharpScriptProperties) {
                            csharpScriptPropertyNames.push_back(property.name);
                            csharpScriptPropertyTypes.push_back(
                                scriptPropertyTypeName(property.type));
                            csharpScriptPropertyValues.push_back(scriptPropertyValueText(property));
                        }
                        std::string context;
                        context.reserve(256 + listedEntityCount * 96);
                        context +=
                            "{\"selectedName\":\"" + jsonEscape(selectedName) +
                            "\",\"selectedId\":" + std::to_string(hierarchy.selected().value) +
                            ",\"selectedDisabled\":" + (selectedDisabled ? "true" : "false") +
                            ",\"hasTransform\":" + (csharpHasTransform ? "true" : "false") +
                            ",\"positionX\":\"" +
                            (csharpHasTransform ? formatFloat(csharpTransform.position.x)
                                                : std::string{}) +
                            "\",\"positionY\":\"" +
                            (csharpHasTransform ? formatFloat(csharpTransform.position.y)
                                                : std::string{}) +
                            "\",\"positionZ\":\"" +
                            (csharpHasTransform ? formatFloat(csharpTransform.position.z)
                                                : std::string{}) +
                            "\",\"rotationX\":\"" +
                            (csharpHasTransform ? formatFloat(csharpRotation.x) : std::string{}) +
                            "\",\"rotationY\":\"" +
                            (csharpHasTransform ? formatFloat(csharpRotation.y) : std::string{}) +
                            "\",\"rotationZ\":\"" +
                            (csharpHasTransform ? formatFloat(csharpRotation.z) : std::string{}) +
                            "\",\"scaleX\":\"" +
                            (csharpHasTransform ? formatFloat(csharpTransform.scale.x)
                                                : std::string{}) +
                            "\",\"scaleY\":\"" +
                            (csharpHasTransform ? formatFloat(csharpTransform.scale.y)
                                                : std::string{}) +
                            "\",\"scaleZ\":\"" +
                            (csharpHasTransform ? formatFloat(csharpTransform.scale.z)
                                                : std::string{}) +
                            "\",\"hasScript\":" + (csharpHasScript ? "true" : "false") +
                            ",\"scriptClassName\":\"" + jsonEscape(csharpScript.className) +
                            "\",\"scriptEnabled\":" + (csharpScript.enabled ? "true" : "false") +
                            ",\"scriptPropertyNames\":" +
                            jsonStringArray(csharpScriptPropertyNames) +
                            ",\"scriptPropertyTypes\":" +
                            jsonStringArray(csharpScriptPropertyTypes) +
                            ",\"scriptPropertyValues\":" +
                            jsonStringArray(csharpScriptPropertyValues) +
                            ",\"hasMeshRenderer\":" + (csharpHasMeshRenderer ? "true" : "false") +
                            ",\"meshGuid\":\"" +
                            (csharpHasMeshRenderer ? csharpMesh.mesh.toHex() : std::string{}) +
                            "\",\"meshMaterials\":\"" +
                            (csharpHasMeshRenderer ? assetGuidListText(csharpMesh.materials)
                                                   : std::string{}) +
                            "\",\"meshSubmeshMaterials\":\"" +
                            (csharpHasMeshRenderer ? integerListText(csharpMesh.submeshMaterials)
                                                   : std::string{}) +
                            "\",\"meshCastShadows\":" +
                            (csharpMesh.castShadows ? "true" : "false") +
                            ",\"meshReceiveShadows\":" +
                            (csharpMesh.receiveShadows ? "true" : "false") +
                            ",\"meshSortingLayer\":\"" + std::to_string(csharpMesh.sortingLayer) +
                            "\",\"meshSortingOrder\":\"" + std::to_string(csharpMesh.sortingOrder) +
                            "\",\"meshLightLayer\":\"" + std::to_string(csharpMesh.lightLayerMask) +
                            "\",\"hasSpriteRenderer\":" +
                            (csharpHasSpriteRenderer ? "true" : "false") + ",\"spriteGuid\":\"" +
                            (csharpHasSpriteRenderer ? csharpSprite.sprite.toHex()
                                                     : std::string{}) +
                            "\",\"spriteColorR\":\"" +
                            (csharpHasSpriteRenderer ? formatFloat(csharpSprite.color.x)
                                                     : std::string{}) +
                            "\",\"spriteColorG\":\"" +
                            (csharpHasSpriteRenderer ? formatFloat(csharpSprite.color.y)
                                                     : std::string{}) +
                            "\",\"spriteColorB\":\"" +
                            (csharpHasSpriteRenderer ? formatFloat(csharpSprite.color.z)
                                                     : std::string{}) +
                            "\",\"spriteColorA\":\"" +
                            (csharpHasSpriteRenderer ? formatFloat(csharpSprite.color.w)
                                                     : std::string{}) +
                            "\",\"spriteFlipX\":" + (csharpSprite.flipX ? "true" : "false") +
                            ",\"spriteFlipY\":" + (csharpSprite.flipY ? "true" : "false") +
                            ",\"spriteAlphaClip\":" + (csharpSprite.alphaClip ? "true" : "false") +
                            ",\"spriteAlphaCutoff\":\"" +
                            (csharpHasSpriteRenderer ? formatFloat(csharpSprite.alphaCutoff)
                                                     : std::string{}) +
                            "\",\"spriteMaskInteraction\":\"" +
                            (csharpHasSpriteRenderer
                                 ? spriteMaskInteractionName(csharpSprite.maskInteraction)
                                 : std::string{}) +
                            "\",\"spriteSortingLayer\":\"" +
                            std::to_string(csharpSprite.sortingLayer) +
                            "\",\"spriteSortingOrder\":\"" +
                            std::to_string(csharpSprite.sortingOrder) +
                            "\",\"spriteRendererPriority\":\"" +
                            std::to_string(csharpSprite.rendererPriority) +
                            "\",\"spriteLightLayer\":\"" +
                            std::to_string(csharpSprite.lightLayerMask) +
                            "\",\"spriteCastShadows\":" +
                            (csharpSprite.castShadows ? "true" : "false") +
                            ",\"spriteReceiveShadows\":" +
                            (csharpSprite.receiveShadows ? "true" : "false") +
                            ",\"spriteSizeX\":\"" +
                            (csharpHasSpriteRenderer ? formatFloat(csharpSprite.size.x)
                                                     : std::string{}) +
                            "\",\"spriteSizeY\":\"" +
                            (csharpHasSpriteRenderer ? formatFloat(csharpSprite.size.y)
                                                     : std::string{}) +
                            "\",\"spriteDrawMode\":\"" +
                            (csharpHasSpriteRenderer ? spriteDrawModeName(csharpSprite.drawMode)
                                                     : std::string{}) +
                            "\",\"spriteTileMode\":\"" +
                            (csharpHasSpriteRenderer ? spriteTileModeName(csharpSprite.tileMode)
                                                     : std::string{}) +
                            "\",\"spriteSortPoint\":\"" +
                            (csharpHasSpriteRenderer ? spriteSortPointName(csharpSprite.sortPoint)
                                                     : std::string{}) +
                            "\",\"hasSpriteMask\":" + (csharpHasSpriteMask ? "true" : "false") +
                            ",\"spriteMaskGuid\":\"" +
                            (csharpHasSpriteMask ? csharpSpriteMask.sprite.toHex()
                                                 : std::string{}) +
                            "\",\"spriteMaskAlphaCutoff\":\"" +
                            formatFloat(csharpSpriteMask.alphaCutoff) +
                            "\",\"spriteMaskFrontRange\":\"" +
                            std::to_string(csharpSpriteMask.frontRange) +
                            "\",\"spriteMaskBackRange\":\"" +
                            std::to_string(csharpSpriteMask.backRange) +
                            "\",\"spriteMaskEnabled\":" +
                            (csharpSpriteMask.enabled ? "true" : "false") +
                            ",\"hasCamera\":" + (csharpHasCamera ? "true" : "false") +
                            ",\"cameraProjection\":\"" + csharpCameraProjection +
                            "\",\"cameraYfov\":\"" +
                            (csharpHasCamera ? formatFloat(csharpCamera.yfovDegrees)
                                             : std::string{}) +
                            "\",\"cameraNear\":\"" +
                            (csharpHasCamera ? formatFloat(csharpCamera.nearClip) : std::string{}) +
                            "\",\"cameraFar\":\"" +
                            (csharpHasCamera ? formatFloat(csharpCamera.farClip) : std::string{}) +
                            "\",\"cameraXmag\":\"" +
                            (csharpHasCamera ? formatFloat(csharpCamera.xmag) : std::string{}) +
                            "\",\"cameraYmag\":\"" +
                            (csharpHasCamera ? formatFloat(csharpCamera.ymag) : std::string{}) +
                            "\",\"cameraPriority\":\"" + std::to_string(csharpCamera.priority) +
                            "\",\"cameraCullingMask\":\"" +
                            std::to_string(csharpCamera.cullingMask) + "\",\"cameraClearR\":\"" +
                            (csharpHasCamera ? formatFloat(csharpCamera.clearColor.x)
                                             : std::string{}) +
                            "\",\"cameraClearG\":\"" +
                            (csharpHasCamera ? formatFloat(csharpCamera.clearColor.y)
                                             : std::string{}) +
                            "\",\"cameraClearB\":\"" +
                            (csharpHasCamera ? formatFloat(csharpCamera.clearColor.z)
                                             : std::string{}) +
                            "\",\"cameraClearA\":\"" +
                            (csharpHasCamera ? formatFloat(csharpCamera.clearColor.w)
                                             : std::string{}) +
                            "\",\"hasLight\":" + (csharpHasLight ? "true" : "false") +
                            ",\"lightType\":\"" +
                            (csharpHasLight ? lightTypeName(csharpLight.type) : std::string{}) +
                            "\",\"lightColorR\":\"" +
                            (csharpHasLight ? formatFloat(csharpLight.color.x) : std::string{}) +
                            "\",\"lightColorG\":\"" +
                            (csharpHasLight ? formatFloat(csharpLight.color.y) : std::string{}) +
                            "\",\"lightColorB\":\"" +
                            (csharpHasLight ? formatFloat(csharpLight.color.z) : std::string{}) +
                            "\",\"lightIntensity\":\"" +
                            (csharpHasLight ? formatFloat(csharpLight.intensity) : std::string{}) +
                            "\",\"lightRange\":\"" +
                            (csharpHasLight ? formatFloat(csharpLight.range) : std::string{}) +
                            "\",\"lightInnerCone\":\"" +
                            (csharpHasLight ? formatFloat(csharpLight.innerConeDegrees)
                                            : std::string{}) +
                            "\",\"lightOuterCone\":\"" +
                            (csharpHasLight ? formatFloat(csharpLight.outerConeDegrees)
                                            : std::string{}) +
                            "\",\"lightCastShadows\":" +
                            (csharpLight.castShadows ? "true" : "false") +
                            ",\"lightLayerMask\":\"" + std::to_string(csharpLight.lightLayerMask) +
                            "\",\"hasAudioSource\":" + (csharpHasAudio ? "true" : "false") +
                            ",\"audioClip\":\"" +
                            (csharpHasAudio ? csharpAudio.clip.toHex() : std::string{}) +
                            "\",\"audioBus\":\"" + audioBusName(csharpAudio.bus) +
                            "\",\"audioPriority\":\"" + std::to_string(csharpAudio.priority) +
                            "\",\"audioVolume\":\"" + formatFloat(csharpAudio.volume) +
                            "\",\"audioPitch\":\"" + formatFloat(csharpAudio.pitch) +
                            "\",\"audioLoop\":" + (csharpAudio.loop ? "true" : "false") +
                            ",\"audioPlayOnAwake\":" +
                            (csharpAudio.playOnAwake ? "true" : "false") +
                            ",\"audioSpatial\":" + (csharpAudio.spatial ? "true" : "false") +
                            ",\"audioMinDistance\":\"" + formatFloat(csharpAudio.minDistance) +
                            "\",\"audioMaxDistance\":\"" + formatFloat(csharpAudio.maxDistance) +
                            "\",\"audioRolloff\":\"" + audioRolloffName(csharpAudio.rolloff) +
                            "\",\"hasAudioListener\":" + (csharpHasListener ? "true" : "false") +
                            ",\"audioListenerEnabled\":" +
                            (csharpListener.enabled ? "true" : "false") +
                            ",\"hasAudioReverbZone\":" + (csharpHasReverb ? "true" : "false") +
                            ",\"audioReverbEnabled\":" + (csharpReverb.enabled ? "true" : "false") +
                            ",\"audioReverbPreset\":\"" +
                            audioReverbPresetName(csharpReverb.preset) +
                            "\",\"audioReverbPriority\":\"" +
                            std::to_string(csharpReverb.priority) +
                            "\",\"audioReverbTransition\":\"" +
                            formatFloat(csharpReverb.transitionSeconds) +
                            "\",\"audioReverbExtentX\":\"" +
                            formatFloat(csharpReverb.halfExtents.x) +
                            "\",\"audioReverbExtentY\":\"" +
                            formatFloat(csharpReverb.halfExtents.y) +
                            "\",\"audioReverbExtentZ\":\"" +
                            formatFloat(csharpReverb.halfExtents.z) +
                            "\",\"hasVideoPlayer\":" + (csharpHasVideo ? "true" : "false") +
                            ",\"videoAssetPath\":\"" + csharpVideo.assetPath +
                            "\",\"videoSubtitlePath\":\"" + csharpVideo.subtitlePath +
                            "\",\"videoClip\":\"" +
                            (csharpHasVideo ? csharpVideo.clip.toHex() : std::string{}) +
                            "\",\"videoPlayOnAwake\":" +
                            (csharpVideo.playOnAwake ? "true" : "false") +
                            ",\"videoPaused\":" + (csharpVideo.paused ? "true" : "false") +
                            ",\"videoLoop\":" + (csharpVideo.loop ? "true" : "false") +
                            ",\"videoMuted\":" + (csharpVideo.muted ? "true" : "false") +
                            ",\"videoMuteEmbeddedAudio\":" +
                            (csharpVideo.muteEmbeddedAudio ? "true" : "false") +
                            ",\"videoSubtitlesEnabled\":" +
                            (csharpVideo.subtitlesEnabled ? "true" : "false") +
                            ",\"videoVolume\":\"" + formatFloat(csharpVideo.volume) +
                            "\",\"videoPlaybackSpeed\":\"" +
                            formatFloat(csharpVideo.playbackSpeed) + "\",\"videoRenderMode\":\"" +
                            (csharpVideo.renderMode == hbn::VideoRenderMode::Fullscreen
                                 ? "Fullscreen"
                                 : "Surface") +
                            "\",\"videoAspectMode\":\"" +
                            (csharpVideo.aspectMode == hbn::VideoAspectMode::Cover     ? "Cover"
                             : csharpVideo.aspectMode == hbn::VideoAspectMode::Stretch ? "Stretch"
                                                                                       : "Fit") +
                            "\",\"videoSurfaceX\":\"" + formatFloat(csharpVideo.surfaceSize.x) +
                            "\",\"videoSurfaceY\":\"" + formatFloat(csharpVideo.surfaceSize.y) +
                            "\",\"videoDoubleSided\":" +
                            (csharpVideo.doubleSided ? "true" : "false") +
                            ",\"videoReceiveScenePostProcess\":" +
                            (csharpVideo.receiveScenePostProcess ? "true" : "false") +
                            ",\"videoSortingLayer\":\"" + std::to_string(csharpVideo.sortingLayer) +
                            "\",\"videoSortingOrder\":\"" +
                            std::to_string(csharpVideo.sortingOrder) +
                            "\",\"videoRendererPriority\":\"" +
                            std::to_string(csharpVideo.rendererPriority) +
                            "\",\"hasDecal\":" + (csharpHasDecal ? "true" : "false") +
                            ",\"decalEnabled\":" + (csharpDecal.enabled ? "true" : "false") +
                            ",\"decalAlbedo\":\"" +
                            (csharpHasDecal ? csharpDecal.albedo.toHex() : std::string{}) +
                            "\",\"decalPositionX\":\"" + formatFloat(csharpDecal.position.x) +
                            "\",\"decalPositionY\":\"" + formatFloat(csharpDecal.position.y) +
                            "\",\"decalPositionZ\":\"" + formatFloat(csharpDecal.position.z) +
                            "\",\"decalRotationX\":\"" + formatFloat(csharpDecal.rotation.x) +
                            "\",\"decalRotationY\":\"" + formatFloat(csharpDecal.rotation.y) +
                            "\",\"decalRotationZ\":\"" + formatFloat(csharpDecal.rotation.z) +
                            "\",\"decalSizeX\":\"" + formatFloat(csharpDecal.size.x) +
                            "\",\"decalSizeY\":\"" + formatFloat(csharpDecal.size.y) +
                            "\",\"decalSizeZ\":\"" + formatFloat(csharpDecal.size.z) +
                            "\",\"decalColorR\":\"" + formatFloat(csharpDecal.baseColor.x) +
                            "\",\"decalColorG\":\"" + formatFloat(csharpDecal.baseColor.y) +
                            "\",\"decalColorB\":\"" + formatFloat(csharpDecal.baseColor.z) +
                            "\",\"decalColorA\":\"" + formatFloat(csharpDecal.baseColor.w) +
                            "\",\"decalOpacity\":\"" + formatFloat(csharpDecal.opacity) +
                            "\",\"decalLayerMask\":\"" + std::to_string(csharpDecal.layerMask) +
                            "\",\"decalChannelMask\":\"" + std::to_string(csharpDecal.channelMask) +
                            "\",\"hasReflectionProbe\":" + (csharpHasProbe ? "true" : "false") +
                            ",\"reflectionProbeEnabled\":" +
                            (csharpProbe.enabled ? "true" : "false") +
                            ",\"reflectionProbeImage\":\"" +
                            (csharpHasProbe ? csharpProbe.image.toHex() : std::string{}) +
                            "\",\"reflectionProbePositionX\":\"" +
                            formatFloat(csharpProbe.position.x) +
                            "\",\"reflectionProbePositionY\":\"" +
                            formatFloat(csharpProbe.position.y) +
                            "\",\"reflectionProbePositionZ\":\"" +
                            formatFloat(csharpProbe.position.z) +
                            "\",\"reflectionProbeRotationX\":\"" +
                            formatFloat(csharpProbe.rotation.x) +
                            "\",\"reflectionProbeRotationY\":\"" +
                            formatFloat(csharpProbe.rotation.y) +
                            "\",\"reflectionProbeRotationZ\":\"" +
                            formatFloat(csharpProbe.rotation.z) +
                            "\",\"reflectionProbeExtentX\":\"" +
                            formatFloat(csharpProbe.boxExtents.x) +
                            "\",\"reflectionProbeExtentY\":\"" +
                            formatFloat(csharpProbe.boxExtents.y) +
                            "\",\"reflectionProbeExtentZ\":\"" +
                            formatFloat(csharpProbe.boxExtents.z) +
                            "\",\"reflectionProbeBlendDistance\":\"" +
                            formatFloat(csharpProbe.blendDistance) +
                            "\",\"reflectionProbeIntensity\":\"" +
                            formatFloat(csharpProbe.intensity) +
                            "\",\"hasLocalFog\":" + (csharpHasFog ? "true" : "false") +
                            ",\"localFogEnabled\":" + (csharpFog.enabled ? "true" : "false") +
                            ",\"localFogShape\":\"" +
                            (csharpFog.shape == hbn::LocalFogShape::Sphere ? "Sphere" : "Box") +
                            "\",\"localFogFalloff\":\"" +
                            (csharpFog.falloff == hbn::LocalFogFalloff::Exponential ? "Exponential"
                                                                                    : "Linear") +
                            "\",\"localFogCenterX\":\"" + formatFloat(csharpFog.center.x) +
                            "\",\"localFogCenterY\":\"" + formatFloat(csharpFog.center.y) +
                            "\",\"localFogCenterZ\":\"" + formatFloat(csharpFog.center.z) +
                            "\",\"localFogRotationX\":\"" + formatFloat(csharpFog.rotation.x) +
                            "\",\"localFogRotationY\":\"" + formatFloat(csharpFog.rotation.y) +
                            "\",\"localFogRotationZ\":\"" + formatFloat(csharpFog.rotation.z) +
                            "\",\"localFogSizeX\":\"" + formatFloat(csharpFog.size.x) +
                            "\",\"localFogSizeY\":\"" + formatFloat(csharpFog.size.y) +
                            "\",\"localFogSizeZ\":\"" + formatFloat(csharpFog.size.z) +
                            "\",\"localFogAlbedoR\":\"" + formatFloat(csharpFog.albedo.x) +
                            "\",\"localFogAlbedoG\":\"" + formatFloat(csharpFog.albedo.y) +
                            "\",\"localFogAlbedoB\":\"" + formatFloat(csharpFog.albedo.z) +
                            "\",\"localFogMeanFreePath\":\"" + formatFloat(csharpFog.meanFreePath) +
                            "\",\"localFogAnisotropy\":\"" + formatFloat(csharpFog.anisotropy) +
                            "\",\"localFogFadeStart\":\"" +
                            formatFloat(csharpFog.distanceFadeStart) + "\",\"localFogFadeEnd\":\"" +
                            formatFloat(csharpFog.distanceFadeEnd) + "\",\"localFogMask\":\"" +
                            (csharpHasFog ? csharpFog.mask.toHex() : std::string{}) +
                            "\",\"localFogMaskIntensity\":\"" +
                            formatFloat(csharpFog.maskIntensity) +
                            "\",\"hasMorph\":" + (csharpHasMorph ? "true" : "false") +
                            ",\"morphWeights\":\"" + formatFloatList(csharpMorph.weights) +
                            "\",\"morphTargets\":\"Targets: " +
                            (csharpMorph.targetNames.empty()
                                 ? std::string{"none"}
                                 : formatTextList(csharpMorph.targetNames)) +
                            "\",\"hasAnimation\":" + (csharpHasAnimation ? "true" : "false") +
                            ",\"animationPlaying\":" +
                            (csharpAnimation.playing ? "true" : "false") +
                            ",\"animationRootMotion\":" +
                            (csharpAnimation.applyRootMotion ? "true" : "false") +
                            ",\"animationClipCount\":\"Clips: " +
                            std::to_string(csharpAnimation.clipCount) +
                            "\",\"animationClipIndex\":\"" +
                            std::to_string(csharpAnimation.clipIndex) + "\",\"animationSpeed\":\"" +
                            formatFloat(csharpAnimation.speed) + "\",\"animationTime\":\"" +
                            formatFloat(csharpAnimation.time) + "\",\"animationFadeDuration\":\"" +
                            formatFloat(csharpAnimation.fadeDuration) +
                            "\",\"animationFadeMode\":\"" +
                            animationFadeModeName(csharpAnimation.fadeMode) +
                            "\",\"animationSequenceMode\":\"" +
                            animationSequenceModeName(csharpAnimation.sequenceMode) +
                            "\",\"hasAnimationBlendTree\":" +
                            (csharpHasBlendTree ? "true" : "false") + ",\"blendTreeEnabled\":" +
                            (csharpBlendTree.enabled ? "true" : "false") +
                            ",\"blendTreeSynchronizePhase\":" +
                            (csharpBlendTree.synchronizePhase ? "true" : "false") +
                            ",\"blendTreeMode\":\"" + animationBlendModeName(csharpBlendTree.mode) +
                            "\",\"blendTreeParameterX\":\"" +
                            formatFloat(csharpBlendTree.parameterX) +
                            "\",\"blendTreeParameterY\":\"" +
                            formatFloat(csharpBlendTree.parameterY) + "\",\"blendTreeSamples\":\"" +
                            formatBlendSamples(csharpBlendTree.samples) +
                            "\",\"hasAnimationIK\":" + (csharpHasIK ? "true" : "false") +
                            ",\"hasAnimationRig\":" + (csharpIK.rigPresent ? "true" : "false") +
                            ",\"hasAnimationFootIK\":" + (csharpIK.footPresent ? "true" : "false") +
                            ",\"hasAnimationHandIK\":" + (csharpIK.handPresent ? "true" : "false") +
                            ",\"hasAnimationLookAtIK\":" +
                            (csharpIK.lookAtPresent ? "true" : "false") +
                            ",\"animationIKRigBones\":\"" + formatRigBones(csharpIK.rig.bones) +
                            "\",\"animationIKFootEnabled\":" +
                            (csharpIK.foot.enabled ? "true" : "false") +
                            ",\"animationIKFootUseGroundQuery\":" +
                            (csharpIK.foot.useGroundQuery ? "true" : "false") +
                            ",\"animationIKFootLeft\":\"" + formatIKTarget(csharpIK.foot.left) +
                            "\",\"animationIKFootRight\":\"" + formatIKTarget(csharpIK.foot.right) +
                            "\",\"animationIKFootMask\":\"" +
                            std::to_string(csharpIK.foot.groundLayerMask) +
                            "\",\"animationIKFootStepHeight\":\"" +
                            formatFloat(csharpIK.foot.maxStepHeight) +
                            "\",\"animationIKFootOffset\":\"" +
                            formatFloat(csharpIK.foot.footOffset) +
                            "\",\"animationIKFootHipOffset\":\"" +
                            formatFloat(csharpIK.foot.hipOffset) +
                            "\",\"animationIKFootWeight\":\"" + formatFloat(csharpIK.foot.weight) +
                            "\",\"animationIKHandEnabled\":" +
                            (csharpIK.hand.enabled ? "true" : "false") +
                            ",\"animationIKHandLeft\":\"" + formatIKTarget(csharpIK.hand.left) +
                            "\",\"animationIKHandRight\":\"" + formatIKTarget(csharpIK.hand.right) +
                            "\",\"animationIKHandWeight\":\"" + formatFloat(csharpIK.hand.weight) +
                            "\",\"animationIKLookAtEnabled\":" +
                            (csharpIK.lookAt.enabled ? "true" : "false") +
                            ",\"animationIKLookAtTarget\":\"" +
                            formatIKTarget(csharpIK.lookAt.target) +
                            "\",\"animationIKLookAtBodyWeight\":\"" +
                            formatFloat(csharpIK.lookAt.bodyWeight) +
                            "\",\"animationIKLookAtHeadWeight\":\"" +
                            formatFloat(csharpIK.lookAt.headWeight) +
                            "\",\"animationIKLookAtEyesWeight\":\"" +
                            formatFloat(csharpIK.lookAt.eyesWeight) +
                            "\",\"animationIKLookAtClampWeight\":\"" +
                            formatFloat(csharpIK.lookAt.clampWeight) +
                            "\",\"animationIKLookAtMaxYaw\":\"" +
                            formatFloat(csharpIK.lookAt.maxYawDegrees) +
                            "\",\"animationIKLookAtMaxPitch\":\"" +
                            formatFloat(csharpIK.lookAt.maxPitchDegrees) +
                            "\",\"hasAnimationLOD\":" + (csharpHasLOD ? "true" : "false") +
                            ",\"animationLODEnabled\":" +
                            (csharpLOD.lod.enabled ? "true" : "false") +
                            ",\"animationLODFullDistance\":\"" +
                            formatFloat(csharpLOD.lod.fullRateDistance) +
                            "\",\"animationLODHalfDistance\":\"" +
                            formatFloat(csharpLOD.lod.halfRateDistance) +
                            "\",\"animationLODLowDistance\":\"" +
                            formatFloat(csharpLOD.lod.lowRateDistance) +
                            "\",\"animationLODCullDistance\":\"" +
                            formatFloat(csharpLOD.lod.cullDistance) +
                            "\",\"animationLODStride\":\"" +
                            std::to_string(csharpLOD.lod.maxUpdateStride) +
                            "\",\"hasRigidBody\":" + (csharpHasBody ? "true" : "false") +
                            ",\"rigidBodyMotionType\":\"" + motionTypeName(csharpBody.motionType) +
                            "\",\"rigidBodyMass\":\"" + formatFloat(csharpBody.mass) +
                            "\",\"rigidBodyDrag\":\"" + formatFloat(csharpBody.drag) +
                            "\",\"rigidBodyAngularDrag\":\"" + formatFloat(csharpBody.angularDrag) +
                            "\",\"rigidBodyUseGravity\":" +
                            (csharpBody.useGravity ? "true" : "false") +
                            ",\"rigidBodyConstraints\":\"" +
                            std::to_string(csharpBody.constraints) +
                            "\",\"rigidBodyInterpolation\":\"" +
                            rigidBodyInterpolationName(csharpBody.interpolation) +
                            "\",\"hasCollider\":" + (csharpHasCollider ? "true" : "false") +
                            ",\"colliderShape\":\"" + colliderShapeName(csharpCollider.shape) +
                            "\",\"colliderSizeX\":\"" + formatFloat(csharpCollider.size.x) +
                            "\",\"colliderSizeY\":\"" + formatFloat(csharpCollider.size.y) +
                            "\",\"colliderSizeZ\":\"" + formatFloat(csharpCollider.size.z) +
                            "\",\"colliderCenterX\":\"" + formatFloat(csharpCollider.center.x) +
                            "\",\"colliderCenterY\":\"" + formatFloat(csharpCollider.center.y) +
                            "\",\"colliderCenterZ\":\"" + formatFloat(csharpCollider.center.z) +
                            "\",\"colliderTrigger\":" +
                            (csharpCollider.trigger ? "true" : "false") +
                            ",\"colliderDoubleSided\":" +
                            (csharpCollider.doubleSided ? "true" : "false") +
                            ",\"colliderFriction\":\"" + formatFloat(csharpCollider.friction) +
                            "\",\"colliderRestitution\":\"" +
                            formatFloat(csharpCollider.restitution) + "\",\"colliderLayer\":\"" +
                            std::to_string(csharpCollider.layer) + "\",\"colliderMask\":\"" +
                            std::to_string(csharpCollider.mask) +
                            "\",\"hasCompoundCollider\":" + (csharpHasCompound ? "true" : "false") +
                            ",\"compoundTrigger\":" + (csharpCompound.trigger ? "true" : "false") +
                            ",\"compoundFriction\":\"" + formatFloat(csharpCompound.friction) +
                            "\",\"compoundRestitution\":\"" +
                            formatFloat(csharpCompound.restitution) + "\",\"compoundLayer\":\"" +
                            std::to_string(csharpCompound.layer) + "\",\"compoundMask\":\"" +
                            std::to_string(csharpCompound.mask) + "\",\"compoundParts\":\"" +
                            formatCompoundParts(csharpCompound.parts) +
                            "\",\"hasJoint\":" + (csharpHasJoint ? "true" : "false") +
                            ",\"jointConnected\":\"" + std::to_string(csharpJoint.connected) +
                            "\",\"jointKind\":\"" + jointKindName(csharpJoint.kind) +
                            "\",\"jointAnchorAX\":\"" + formatFloat(csharpJoint.anchorA.x) +
                            "\",\"jointAnchorAY\":\"" + formatFloat(csharpJoint.anchorA.y) +
                            "\",\"jointAnchorAZ\":\"" + formatFloat(csharpJoint.anchorA.z) +
                            "\",\"jointAnchorBX\":\"" + formatFloat(csharpJoint.anchorB.x) +
                            "\",\"jointAnchorBY\":\"" + formatFloat(csharpJoint.anchorB.y) +
                            "\",\"jointAnchorBZ\":\"" + formatFloat(csharpJoint.anchorB.z) +
                            "\",\"jointAxisX\":\"" + formatFloat(csharpJoint.axis.x) +
                            "\",\"jointAxisY\":\"" + formatFloat(csharpJoint.axis.y) +
                            "\",\"jointAxisZ\":\"" + formatFloat(csharpJoint.axis.z) +
                            "\",\"jointMinDistance\":\"" + formatFloat(csharpJoint.minDistance) +
                            "\",\"jointMaxDistance\":\"" + formatFloat(csharpJoint.maxDistance) +
                            "\",\"jointMinAngle\":\"" + formatFloat(csharpJoint.minAngle) +
                            "\",\"jointMaxAngle\":\"" + formatFloat(csharpJoint.maxAngle) +
                            "\",\"hasCharacterController\":" +
                            (csharpHasCharacter ? "true" : "false") + ",\"characterRadius\":\"" +
                            formatFloat(csharpCharacter.radius) + "\",\"characterHeight\":\"" +
                            formatFloat(csharpCharacter.height) + "\",\"characterMass\":\"" +
                            formatFloat(csharpCharacter.mass) + "\",\"characterMaxStrength\":\"" +
                            formatFloat(csharpCharacter.maxStrength) +
                            "\",\"characterMaxSlope\":\"" +
                            formatFloat(csharpCharacter.maxSlopeAngle) + "\",\"characterMask\":\"" +
                            std::to_string(csharpCharacter.mask) + "\",\"characterUseGravity\":" +
                            (csharpCharacter.useGravity ? "true" : "false") +
                            ",\"hasNavAgent\":" + (csharpNavAgent != nullptr ? "true" : "false") +
                            ",\"navAgentType\":\"" +
                            std::to_string(csharpNavAgent != nullptr ? csharpNavAgent->agentType
                                                                     : 0U) +
                            "\",\"navAgentRadius\":\"" +
                            formatFloat(csharpNavAgent != nullptr ? csharpNavAgent->radius : 0.4F) +
                            "\",\"navAgentHeight\":\"" +
                            formatFloat(csharpNavAgent != nullptr ? csharpNavAgent->height : 1.8F) +
                            "\",\"navAgentSpeed\":\"" +
                            formatFloat(csharpNavAgent != nullptr ? csharpNavAgent->speed : 3.5F) +
                            "\",\"navAgentStoppingDistance\":\"" +
                            formatFloat(csharpNavAgent != nullptr ? csharpNavAgent->stoppingDistance
                                                                  : 0.5F) +
                            "\",\"navAgentAvoidance\":\"" +
                            navAgentAvoidanceName(csharpNavAgent != nullptr
                                                      ? csharpNavAgent->avoidance
                                                      : hbn::NavAgentAvoidance::Steering) +
                            "\",\"navAgentAreaMask\":\"" +
                            std::to_string(csharpNavAgent != nullptr ? csharpNavAgent->areaMask
                                                                     : 0xffffffffU) +
                            "\",\"navAgentEnabled\":" +
                            (csharpNavAgent != nullptr && csharpNavAgent->enabled ? "true"
                                                                                  : "false") +
                            ",\"hasNavMeshVolume\":" +
                            (csharpNavVolume != nullptr ? "true" : "false") +
                            ",\"navMeshCenterX\":\"" +
                            formatFloat(csharpNavVolume != nullptr ? csharpNavVolume->center.x
                                                                   : 0.0F) +
                            "\",\"navMeshCenterY\":\"" +
                            formatFloat(csharpNavVolume != nullptr ? csharpNavVolume->center.y
                                                                   : 0.0F) +
                            "\",\"navMeshCenterZ\":\"" +
                            formatFloat(csharpNavVolume != nullptr ? csharpNavVolume->center.z
                                                                   : 0.0F) +
                            "\",\"navMeshExtentX\":\"" +
                            formatFloat(csharpNavVolume != nullptr ? csharpNavVolume->extents.x
                                                                   : 8.0F) +
                            "\",\"navMeshExtentY\":\"" +
                            formatFloat(csharpNavVolume != nullptr ? csharpNavVolume->extents.y
                                                                   : 4.0F) +
                            "\",\"navMeshExtentZ\":\"" +
                            formatFloat(csharpNavVolume != nullptr ? csharpNavVolume->extents.z
                                                                   : 8.0F) +
                            "\",\"navMeshArea\":\"" +
                            std::to_string(csharpNavVolume != nullptr ? csharpNavVolume->area : 0) +
                            "\",\"navMeshSource\":\"" +
                            navMeshVolumeSourceName(csharpNavVolume != nullptr
                                                        ? csharpNavVolume->source
                                                        : hbn::NavMeshVolumeSource::Both) +
                            "\",\"navMeshEnabled\":" +
                            (csharpNavVolume != nullptr && csharpNavVolume->enabled ? "true"
                                                                                    : "false") +
                            ",\"hasBehaviorTreeAgent\":" +
                            (csharpBehaviorTree != nullptr ? "true" : "false") +
                            ",\"behaviorTreeEnabled\":" +
                            (csharpBehaviorTree != nullptr && csharpBehaviorTree->enabled
                                 ? "true"
                                 : "false") +
                            ",\"behaviorTreeTickInterval\":\"" +
                            formatFloat(csharpBehaviorTree != nullptr
                                            ? csharpBehaviorTree->tickInterval
                                            : 0.1F) +
                            "\",\"behaviorTreeBlackboard\":\"" +
                            jsonEscape(csharpBehaviorTree != nullptr
                                           ? formatBlackboard(csharpBehaviorTree->blackboard)
                                           : std::string{}) +
                            "\",\"hasWheeledVehicle\":" + (csharpHasVehicle ? "true" : "false") +
                            ",\"vehicleChassis\":\"" + std::to_string(csharpVehicle.chassis) +
                            "\",\"vehicleUpX\":\"" + formatFloat(csharpVehicle.up.x) +
                            "\",\"vehicleUpY\":\"" + formatFloat(csharpVehicle.up.y) +
                            "\",\"vehicleUpZ\":\"" + formatFloat(csharpVehicle.up.z) +
                            "\",\"vehicleForwardX\":\"" + formatFloat(csharpVehicle.forward.x) +
                            "\",\"vehicleForwardY\":\"" + formatFloat(csharpVehicle.forward.y) +
                            "\",\"vehicleForwardZ\":\"" + formatFloat(csharpVehicle.forward.z) +
                            "\",\"vehicleMaxPitch\":\"" +
                            formatFloat(csharpVehicle.maxPitchRollAngle) +
                            "\",\"vehicleMaxTorque\":\"" +
                            formatFloat(csharpVehicle.maxEngineTorque) +
                            "\",\"vehicleEngineIdle\":\"" +
                            formatFloat(csharpVehicle.engineIdleRPM) +
                            "\",\"vehicleEngineMax\":\"" + formatFloat(csharpVehicle.engineMaxRPM) +
                            "\",\"vehicleDiffSplit\":\"" +
                            formatFloat(csharpVehicle.differentialTorqueSplit) +
                            "\",\"vehicleArbStiffness\":\"" +
                            formatFloat(csharpVehicle.antiRollBarStiffness) +
                            "\",\"vehicleTorqueCurve\":\"" +
                            jsonEscape(formatVehicleTorqueCurve(csharpVehicle.engineTorqueCurve)) +
                            "\",\"vehicleWheels\":\"" +
                            jsonEscape(formatVehicleWheels(csharpVehicle.wheels)) +
                            "\",\"hasRagdoll\":" + (csharpHasRagdoll ? "true" : "false") +
                            ",\"ragdollActive\":" + (csharpRagdoll.active ? "true" : "false") +
                            ",\"ragdollUseGravity\":" +
                            (csharpRagdoll.useGravity ? "true" : "false") + ",\"ragdollLayer\":\"" +
                            std::to_string(csharpRagdoll.layer) + "\",\"ragdollMask\":\"" +
                            std::to_string(csharpRagdoll.mask) + "\",\"ragdollBones\":\"" +
                            jsonEscape(formatRagdollBones(csharpRagdoll.bones)) +
                            "\",\"ragdollBonesList\":" +
                            formatRagdollBonesJson(csharpRagdoll.bones) +
                            ",\"hasVfxEmitter\":" + (csharpHasVfx ? "true" : "false") +
                            ",\"vfxEffectName\":\"" + jsonEscape(csharpVfx.effectName) +
                            "\",\"vfxAssetPath\":\"" + jsonEscape(csharpVfx.assetPath) +
                            "\",\"vfxEmissionRate\":\"" + formatFloat(csharpVfx.emissionRate) +
                            "\",\"vfxLifetime\":\"" + formatFloat(csharpVfx.lifetime) +
                            "\",\"vfxStartSpeed\":\"" + formatFloat(csharpVfx.startSpeed) +
                            "\",\"vfxGravityX\":\"" + formatFloat(csharpVfx.gravity.x) +
                            "\",\"vfxGravityY\":\"" + formatFloat(csharpVfx.gravity.y) +
                            "\",\"vfxGravityZ\":\"" + formatFloat(csharpVfx.gravity.z) +
                            "\",\"vfxSize\":\"" + formatFloat(csharpVfx.size) +
                            "\",\"vfxDuration\":\"" + formatFloat(csharpVfx.duration) +
                            "\",\"vfxLooping\":" + (csharpVfx.looping ? "true" : "false") +
                            ",\"vfxMaxParticles\":\"" + std::to_string(csharpVfx.maxParticles) +
                            "\",\"vfxSeed\":\"" + std::to_string(csharpVfx.seed) +
                            "\",\"vfxColorR\":\"" + formatFloat(csharpVfx.color.x) +
                            "\",\"vfxColorG\":\"" + formatFloat(csharpVfx.color.y) +
                            "\",\"vfxColorB\":\"" + formatFloat(csharpVfx.color.z) +
                            "\",\"vfxColorA\":\"" + formatFloat(csharpVfx.color.w) +
                            "\",\"vfxColorStartR\":\"" + formatFloat(csharpVfx.colorStart.x) +
                            "\",\"vfxColorStartG\":\"" + formatFloat(csharpVfx.colorStart.y) +
                            "\",\"vfxColorStartB\":\"" + formatFloat(csharpVfx.colorStart.z) +
                            "\",\"vfxColorStartA\":\"" + formatFloat(csharpVfx.colorStart.w) +
                            "\",\"vfxColorEndR\":\"" + formatFloat(csharpVfx.colorEnd.x) +
                            "\",\"vfxColorEndG\":\"" + formatFloat(csharpVfx.colorEnd.y) +
                            "\",\"vfxColorEndB\":\"" + formatFloat(csharpVfx.colorEnd.z) +
                            "\",\"vfxColorEndA\":\"" + formatFloat(csharpVfx.colorEnd.w) +
                            "\",\"vfxSizeStart\":\"" + formatFloat(csharpVfx.sizeStart) +
                            "\",\"vfxSizeEnd\":\"" + formatFloat(csharpVfx.sizeEnd) +
                            "\",\"vfxAlphaStart\":\"" + formatFloat(csharpVfx.alphaStart) +
                            "\",\"vfxAlphaEnd\":\"" + formatFloat(csharpVfx.alphaEnd) +
                            "\",\"vfxEmissionStart\":\"" + formatFloat(csharpVfx.emissionStart) +
                            "\",\"vfxEmissionEnd\":\"" + formatFloat(csharpVfx.emissionEnd) +
                            "\",\"vfxSoftParticles\":" +
                            (csharpVfx.softParticles ? "true" : "false") +
                            ",\"vfxSoftDistance\":\"" + formatFloat(csharpVfx.softDistance) +
                            "\",\"vfxUnlit\":" + (csharpVfx.unlit ? "true" : "false") +
                            ",\"vfxPlaying\":" + (csharpVfx.playing ? "true" : "false") +
                            ",\"vfxPlayOnAwake\":" + (csharpVfx.playOnAwake ? "true" : "false") +
                            ",\"vfxPlayRate\":\"" + formatFloat(csharpVfx.playRate) +
                            "\",\"vfxGpuEffectDesc\":" +
                            (csharpVfx.gpuUseEffectDesc ? "true" : "false") +
                            ",\"vfxSortingLayer\":\"" + std::to_string(csharpVfx.sortingLayer) +
                            "\",\"vfxSortingOrder\":\"" + std::to_string(csharpVfx.sortingOrder) +
                            "\",\"vfxRendererPriority\":\"" +
                            std::to_string(csharpVfx.rendererPriority) +
                            "\",\"hasRigidBody2D\":" + (csharpHasBody2D ? "true" : "false") +
                            ",\"rigidBody2DMotionType\":\"" +
                            motionTypeName(csharpBody2D.motionType) + "\",\"rigidBody2DMass\":\"" +
                            formatFloat(csharpBody2D.mass) + "\",\"rigidBody2DGravityScale\":\"" +
                            formatFloat(csharpBody2D.gravityScale) +
                            "\",\"rigidBody2DLinearDamping\":\"" +
                            formatFloat(csharpBody2D.linearDamping) +
                            "\",\"rigidBody2DAngularDamping\":\"" +
                            formatFloat(csharpBody2D.angularDamping) +
                            "\",\"rigidBody2DFixedRotation\":" +
                            (csharpBody2D.fixedRotation ? "true" : "false") +
                            ",\"rigidBody2DContinuous\":" +
                            (csharpBody2D.continuous ? "true" : "false") +
                            ",\"rigidBody2DEnabled\":" + (csharpBody2D.enabled ? "true" : "false") +
                            ",\"hasCollider2D\":" + (csharpHasCollider2D ? "true" : "false") +
                            ",\"collider2DShape\":\"" +
                            collider2DShapeName(csharpCollider2D.shape) +
                            "\",\"collider2DSizeX\":\"" + formatFloat(csharpCollider2D.size.x) +
                            "\",\"collider2DSizeY\":\"" + formatFloat(csharpCollider2D.size.y) +
                            "\",\"collider2DRadius\":\"" + formatFloat(csharpCollider2D.radius) +
                            "\",\"collider2DOffsetX\":\"" + formatFloat(csharpCollider2D.offset.x) +
                            "\",\"collider2DOffsetY\":\"" + formatFloat(csharpCollider2D.offset.y) +
                            "\",\"collider2DPoints\":\"" +
                            jsonEscape(formatCollider2DPoints(csharpCollider2D.points)) +
                            "\",\"collider2DTrigger\":" +
                            (csharpCollider2D.trigger ? "true" : "false") +
                            ",\"collider2DOneWay\":" +
                            (csharpCollider2D.oneWay ? "true" : "false") +
                            ",\"collider2DEnabled\":" +
                            (csharpCollider2D.enabled ? "true" : "false") +
                            ",\"collider2DFriction\":\"" + formatFloat(csharpCollider2D.friction) +
                            "\",\"collider2DRestitution\":\"" +
                            formatFloat(csharpCollider2D.restitution) +
                            "\",\"collider2DLayer\":\"" + std::to_string(csharpCollider2D.layer) +
                            "\",\"collider2DMask\":\"" + std::to_string(csharpCollider2D.mask) +
                            "\",\"hasJoint2D\":" + (csharpHasJoint2D ? "true" : "false") +
                            ",\"joint2DConnected\":\"" + std::to_string(csharpJoint2D.connected) +
                            "\",\"joint2DKind\":\"" + joint2DKindName(csharpJoint2D.kind) +
                            "\",\"joint2DAnchorAX\":\"" + formatFloat(csharpJoint2D.anchorA.x) +
                            "\",\"joint2DAnchorAY\":\"" + formatFloat(csharpJoint2D.anchorA.y) +
                            "\",\"joint2DAnchorBX\":\"" + formatFloat(csharpJoint2D.anchorB.x) +
                            "\",\"joint2DAnchorBY\":\"" + formatFloat(csharpJoint2D.anchorB.y) +
                            "\",\"joint2DAxisX\":\"" + formatFloat(csharpJoint2D.axis.x) +
                            "\",\"joint2DAxisY\":\"" + formatFloat(csharpJoint2D.axis.y) +
                            "\",\"joint2DLength\":\"" + formatFloat(csharpJoint2D.length) +
                            "\",\"joint2DEnableLimit\":" +
                            (csharpJoint2D.enableLimit ? "true" : "false") +
                            ",\"joint2DMinLimit\":\"" + formatFloat(csharpJoint2D.minLimit) +
                            "\",\"joint2DMaxLimit\":\"" + formatFloat(csharpJoint2D.maxLimit) +
                            "\",\"joint2DEnableMotor\":" +
                            (csharpJoint2D.enableMotor ? "true" : "false") +
                            ",\"joint2DMotorSpeed\":\"" + formatFloat(csharpJoint2D.motorSpeed) +
                            "\",\"joint2DMaxMotorForce\":\"" +
                            formatFloat(csharpJoint2D.maxMotorForce) +
                            "\",\"joint2DFrequency\":\"" + formatFloat(csharpJoint2D.frequency) +
                            "\",\"joint2DDamping\":\"" + formatFloat(csharpJoint2D.damping) +
                            "\",\"joint2DCollideConnected\":" +
                            (csharpJoint2D.collideConnected ? "true" : "false") +
                            ",\"joint2DEnabled\":" + (csharpJoint2D.enabled ? "true" : "false") +
                            ",\"attachedComponents\":" + attachedComponents +
                            ",\"addComponentTypes\":" + addComponentTypes +
                            ",\"entityCount\":" + std::to_string(hierarchyItems.size()) +
                            ",\"frame\":" + std::to_string(frame) + ",\"entities\":[";
                        for (std::size_t index = 0; index < listedEntityCount; ++index) {
                            if (index > 0) {
                                context += ',';
                            }
                            const hbn::editor::EditorHierarchyItem& item = hierarchyItems[index];
                            context += "{\"id\":" + std::to_string(item.id.value) + ",\"name\":\"" +
                                       jsonEscape(item.name) +
                                       "\",\"depth\":" + std::to_string(item.depth) +
                                       ",\"selected\":" + (item.selected ? "true" : "false") +
                                       ",\"disabled\":" + (item.disabled ? "true" : "false") + "}";
                        }
                        context += "]}";
                        std::string csharpError;
                        const std::string modelJson = csharpUiHost.build(context, &csharpError);
                        if (modelJson.empty()) {
                            ImGui::TextWrapped("%s", csharpError.c_str());
                        } else {
                            auto parsed = parcel::assets::ParseJson(modelJson);
                            if (!parsed) {
                                ImGui::TextWrapped("%s", parsed.GetError().ToString().c_str());
                            } else {
                                drawCSharpPanel(ui, parsed.Value(), assetBrowser, hierarchy);
                            }
                        }
                        ImGui::EndChild();
                    }
                }
                ImGui::End();
            }

            hbn::World& animatorTargetWorld = activeWorld();
            animatorEditorWindow.setTarget(&animatorTargetWorld,
                                           animatorTargetWorld.lookup(hierarchy.selected()));
            clipEditorWindow.setTarget(&animatorTargetWorld,
                                       animatorTargetWorld.lookup(hierarchy.selected()));
            avatarMaskEditorWindow.setTargetAnimator(&animatorEditorWindow.document(), 0);
            spriteEditorWindow.draw();
#if defined(HBN_HAS_HBG)
            vfxEditorWindow.setViewportPreviewTexture(lastViewportTextureId, editorViewportAspect);
#endif
            vfxEditorWindow.draw();
            timelineEditorWindow.draw();
            animatorEditorWindow.draw();
            clipEditorWindow.draw();
            avatarMaskEditorWindow.draw();

            if (ui.selectionBoxVisible) {
                const ImVec2 boxMin(ui.selectionBoxLeft, ui.selectionBoxTop);
                const ImVec2 boxMax(ui.selectionBoxLeft + ui.selectionBoxWidth,
                                    ui.selectionBoxTop + ui.selectionBoxHeight);
                ImGui::GetForegroundDrawList()->AddRectFilled(boxMin, boxMax,
                                                              IM_COL32(255, 212, 121, 38));
                ImGui::GetForegroundDrawList()->AddRect(boxMin, boxMax,
                                                        IM_COL32(255, 212, 121, 255));
            }

            ImDrawList* aiDraw = ImGui::GetForegroundDrawList();
#if defined(HBN_EDITOR_HAS_NAV)
            const auto drawNavTileOverlay = [&](const std::vector<hbn::nav::NavTileInfo>& tiles) {
                std::set<std::tuple<int, int, unsigned>> loaded;
                for (const hbn::nav::NavTileInfo& tile : tiles) {
                    loaded.emplace(tile.tileX, tile.tileY, tile.tileLayer);
                }
                std::set<std::tuple<int, int, unsigned>> missing;
                for (const hbn::nav::NavTileInfo& tile : tiles) {
                    const float width = std::max(tile.max.x - tile.min.x, 0.01F);
                    const float depth = std::max(tile.max.z - tile.min.z, 0.01F);
                    const float heat =
                        std::clamp(static_cast<float>(tile.bytes) / (512.0F * 1024.0F), 0.0F, 1.0F);
                    hbg::Bounds bounds;
                    bounds.min = tile.min;
                    bounds.max = tile.max;
                    float minX = 0.0F;
                    float minY = 0.0F;
                    float maxX = 0.0F;
                    float maxY = 0.0F;
                    if (projectBounds(bounds, minX, minY, maxX, maxY)) {
                        const int red = static_cast<int>(80.0F + 175.0F * heat);
                        const int green = static_cast<int>(190.0F - 95.0F * heat);
                        aiDraw->AddRectFilled(ImVec2(minX, minY), ImVec2(maxX, maxY),
                                              IM_COL32(red, green, 80, 38));
                        aiDraw->AddRect(ImVec2(minX, minY), ImVec2(maxX, maxY),
                                        IM_COL32(255, 190, 80, 190), 0.0F, 0, 1.0F);
                    }
                    if (!editorNavShowMissingTiles) {
                        continue;
                    }
                    for (int dz = -1; dz <= 1; ++dz) {
                        for (int dx = -1; dx <= 1; ++dx) {
                            if (dx == 0 && dz == 0) {
                                continue;
                            }
                            const auto key =
                                std::make_tuple(tile.tileX + dx, tile.tileY + dz, tile.tileLayer);
                            if (loaded.contains(key) || missing.contains(key)) {
                                continue;
                            }
                            missing.insert(key);
                            hbg::Bounds missingBounds;
                            missingBounds.min = {tile.min.x + static_cast<float>(dx) * width,
                                                 tile.min.y,
                                                 tile.min.z + static_cast<float>(dz) * depth};
                            missingBounds.max = {missingBounds.min.x + width, tile.max.y,
                                                 missingBounds.min.z + depth};
                            if (projectBounds(missingBounds, minX, minY, maxX, maxY)) {
                                aiDraw->AddRectFilled(ImVec2(minX, minY), ImVec2(maxX, maxY),
                                                      IM_COL32(230, 70, 70, 28));
                                aiDraw->AddRect(ImVec2(minX, minY), ImVec2(maxX, maxY),
                                                IM_COL32(230, 80, 80, 180), 0.0F, 0, 1.0F);
                            }
                        }
                    }
                }
            };
            if (editorNavMesh) {
                for (std::size_t index = 0; index + 1 < editorNavLines.size(); index += 2) {
                    ImVec2 first;
                    ImVec2 second;
                    if (projectPoint(editorNavLines[index], first) &&
                        projectPoint(editorNavLines[index + 1], second)) {
                        aiDraw->AddLine(first, second, IM_COL32(70, 150, 255, 110), 1.0F);
                    }
                }
                drawNavTileOverlay(editorNavTiles);
            }
            if (pie.active() && pieNavMesh) {
                drawNavTileOverlay(pieNavMesh->tiles());
            }
#endif
            for (const entt::entity entity :
                 editorWorld.registry()
                     .view<const hbn::NavMeshVolume, const hbn::LocalTransform>()) {
                const auto& volume = editorWorld.registry().get<hbn::NavMeshVolume>(entity);
                hbg::Bounds bounds;
                bounds.min = {volume.center.x - volume.extents.x,
                              volume.center.y - volume.extents.y,
                              volume.center.z - volume.extents.z};
                bounds.max = {volume.center.x + volume.extents.x,
                              volume.center.y + volume.extents.y,
                              volume.center.z + volume.extents.z};
                float minX = 0.0F;
                float minY = 0.0F;
                float maxX = 0.0F;
                float maxY = 0.0F;
                if (projectBounds(bounds, minX, minY, maxX, maxY)) {
                    aiDraw->AddRect(ImVec2(minX, minY), ImVec2(maxX, maxY),
                                    volume.enabled ? IM_COL32(80, 200, 120, 200)
                                                   : IM_COL32(120, 120, 120, 160),
                                    0.0F, 0, 1.5F);
                }
            }
            const entt::entity aiSelected = editorWorld.lookup(hierarchy.selected());
            if (aiSelected != entt::null) {
                const auto* navAgent = editorWorld.registry().try_get<hbn::NavAgent>(aiSelected);
                const auto* aiTransform =
                    editorWorld.registry().try_get<hbn::LocalTransform>(aiSelected);
                if (navAgent != nullptr && navAgent->destinationSet && aiTransform != nullptr) {
                    ImVec2 fromScreen;
                    ImVec2 toScreen;
                    if (projectPoint(aiTransform->position, fromScreen) &&
                        projectPoint(navAgent->destination, toScreen)) {
                        aiDraw->AddLine(fromScreen, toScreen, IM_COL32(80, 200, 255, 220), 2.0F);
                        aiDraw->AddCircleFilled(toScreen, 5.0F, IM_COL32(80, 200, 255, 255));
                    }
                }
#if defined(HBN_EDITOR_HAS_NAV)
                if (editorNavMesh != nullptr && navAgent != nullptr && navAgent->destinationSet &&
                    aiTransform != nullptr) {
                    hbn::nav::NavPath path;
                    if (editorNavMesh->findPath(aiTransform->position, navAgent->destination, {},
                                                path)) {
                        for (std::size_t index = 0; index + 1 < path.points.size(); ++index) {
                            ImVec2 first;
                            ImVec2 second;
                            if (projectPoint(path.points[index], first) &&
                                projectPoint(path.points[index + 1], second)) {
                                aiDraw->AddLine(first, second, IM_COL32(255, 190, 60, 230), 2.0F);
                            }
                        }
                    }
                }
#endif
                const auto* behaviorTree =
                    editorWorld.registry().try_get<hbn::BehaviorTreeAgent>(aiSelected);
                if (behaviorTree != nullptr && aiTransform != nullptr) {
                    ImVec2 label;
                    if (projectPoint(aiTransform->position, label)) {
                        const std::string text =
                            "BT tick=" + formatFloat(behaviorTree->tickInterval) +
                            " enabled=" + (behaviorTree->enabled ? "1" : "0");
                        aiDraw->AddText(ImVec2(label.x + 8.0F, label.y - 8.0F),
                                        IM_COL32(255, 220, 120, 255), text.c_str());
                    }
                }
            }
        });
        device.setDebugOverlayCallback(
            [&](const std::uint16_t overlayWidth, const std::uint16_t overlayHeight) {
                debugUi.endFrame(overlayWidth, overlayHeight);
            });
        debugUiReady = true;
    }
    if (!options.spriteEditorSheet.empty() &&
        !spriteEditorWindow.openSheetFile(options.spriteEditorSheet)) {
        std::fprintf(stderr, "editor sprite editor sheet failed: %s\n",
                     options.spriteEditorSheet.c_str());
        return 1;
    }
    if (options.spriteEditorDemo && !spriteEditorWindow.openDemo()) {
        std::fprintf(stderr, "editor sprite editor demo failed\n");
        return 1;
    }
    if (!options.vfxEditorAsset.empty() && !vfxEditorWindow.openFile(options.vfxEditorAsset)) {
        std::fprintf(stderr, "editor VFX asset editor failed: %s\n",
                     options.vfxEditorAsset.c_str());
        return 1;
    }
    if (!options.timelineEditorAsset.empty()) {
        std::string timelineError;
        if (timelineFiles == nullptr ||
            !timelineEditorWindow.openFile(options.timelineEditorAsset, *timelineFiles,
                                           &timelineError)) {
            std::fprintf(stderr, "editor timeline asset failed: %s\n",
                         timelineError.empty() ? options.timelineEditorAsset.c_str()
                                               : timelineError.c_str());
            return 1;
        }
        timelineEditorWindow.setVisible(true);
        if (options.timelineEditorPreview && !timelineEditorWindow.playPreview(&timelineError)) {
            std::fprintf(stderr, "editor timeline preview failed: %s\n", timelineError.c_str());
            return 1;
        }
    }
    if (!options.animatorEditorAsset.empty()) {
        std::string animatorError;
        if (timelineFiles == nullptr ||
            !animatorEditorWindow.openFile(options.animatorEditorAsset, *timelineFiles,
                                           &animatorError)) {
            std::fprintf(stderr, "editor animator asset failed: %s\n",
                         animatorError.empty() ? options.animatorEditorAsset.c_str()
                                               : animatorError.c_str());
            return 1;
        }
        animatorEditorWindow.setVisible(true);
    }
    if (!options.clipEditorAsset.empty()) {
        std::string clipError;
        if (timelineFiles == nullptr ||
            !clipEditorWindow.openFile(options.clipEditorAsset, *timelineFiles, &clipError)) {
            std::fprintf(stderr, "editor clip asset failed: %s\n",
                         clipError.empty() ? options.clipEditorAsset.c_str() : clipError.c_str());
            return 1;
        }
        clipEditorWindow.setVisible(true);
    } else if (options.clipEditorDemo) {
        if (!clipEditorWindow.createNew()) {
            std::fprintf(stderr, "editor clip demo failed\n");
            return 1;
        }
        std::string clipError;
        if (clipEditorWindow.document().addBoneChannel(0, true, true, true, &clipError) < 0) {
            std::fprintf(stderr, "editor clip demo channel failed: %s\n", clipError.c_str());
            return 1;
        }
        clipEditorWindow.setVisible(true);
    }
    if (!options.avatarMaskEditorAsset.empty()) {
        std::string maskError;
        if (timelineFiles == nullptr ||
            !avatarMaskEditorWindow.openFile(options.avatarMaskEditorAsset, *timelineFiles,
                                             &maskError)) {
            std::fprintf(stderr, "editor avatar mask asset failed: %s\n",
                         maskError.empty() ? options.avatarMaskEditorAsset.c_str()
                                           : maskError.c_str());
            return 1;
        }
        avatarMaskEditorWindow.setVisible(true);
    }
    if (!options.timelineEditorScreenshot.empty()) {
        timelineEditorWindow.setVisible(true);
        std::error_code removeError;
        std::filesystem::remove(options.timelineEditorScreenshot, removeError);
    }
    if (!options.animatorEditorScreenshot.empty()) {
        animatorEditorWindow.setVisible(true);
        std::error_code removeError;
        std::filesystem::remove(options.animatorEditorScreenshot, removeError);
    }
    if (!options.clipEditorScreenshot.empty()) {
        clipEditorWindow.setVisible(true);
        std::error_code removeError;
        std::filesystem::remove(options.clipEditorScreenshot, removeError);
    }
    if (!options.avatarMaskEditorScreenshot.empty()) {
        avatarMaskEditorWindow.setVisible(true);
        std::error_code removeError;
        std::filesystem::remove(options.avatarMaskEditorScreenshot, removeError);
    }
    if (options.vfxEditorViewportPreview) {
        vfxEditorWindow.setViewportPreview(true);
    }
    if (options.vfxEditorViewportIsolate) {
        vfxEditorWindow.setViewportPreviewIsolate(true);
    }
    if (!options.spriteEditorScreenshot.empty()) {
        std::error_code removeError;
        std::filesystem::remove(options.spriteEditorScreenshot, removeError);
    }
    bool screenshotRequested = false;
    bool timelineScreenshotRequested = false;
    bool animatorScreenshotRequested = false;
    bool clipScreenshotRequested = false;
    bool avatarMaskScreenshotRequested = false;

    const auto beginDebugDrawFrame = [&](hbn::World* world,
                                         const hbn::render::DebugDraw::Clock::time_point now) {
        if (world == nullptr) {
            return;
        }
        hbn::render::DebugDraw* debugState = hbn::render::debugDraw(*world);
        if (debugState == nullptr) {
            hbn::render::installDebugDraw(*world);
            debugState = hbn::render::debugDraw(*world);
        }
        if (debugState != nullptr) {
            debugState->beginFrame(now);
        }
    };

    while (window.pollEvents()) {
#if defined(HBN_EDITOR_HAS_NAV)
        if (editorNavBakeJob.running()) {
            editorNavBakeProgress = editorNavBakeJob.progress();
        } else if (editorNavBakeJob.finished()) {
            EditorNavBakeResult result;
            if (editorNavBakeJob.take(result)) {
                finishEditorNavBake(std::move(result));
            }
        }
#endif
        editorPlugins.beginFrame();
        editorProfiler.beginFrame(static_cast<std::uint64_t>(frame));
        {
            const auto debugNow = hbn::render::DebugDraw::Clock::now();
            std::unordered_set<hbn::World*> debugWorlds;
            const auto beginWorld = [&](hbn::World* world) {
                if (world != nullptr && debugWorlds.insert(world).second) {
                    beginDebugDrawFrame(world, debugNow);
                }
            };
            beginWorld(&editorWorld);
            beginWorld(prefabPanel.editWorld());
#if defined(HBN_EDITOR_HAS_STREAMING)
            beginWorld(worldCellEditor.world());
#endif
            if (pie.active()) {
                beginWorld(pie.playWorld());
            }
        }
        if (window.takeResize()) {
            width = static_cast<std::uint16_t>(window.width());
            height = static_cast<std::uint16_t>(window.height());
            if (width > 0 && height > 0) {
                device.resize(width, height);
                updateEditorCamera();
                refreshCameraStatus();
            }
        }
        window.sampleInput(input);
        if (debugUiReady && ImGui::GetCurrentContext() != nullptr) {
            ImGuiIO& io = ImGui::GetIO();
            for (const EditorKeyEvent& keyEvent : g_inputCapture.keys) {
                if (keyEvent.key == GLFW_KEY_LEFT_SHIFT || keyEvent.key == GLFW_KEY_RIGHT_SHIFT ||
                    keyEvent.key == GLFW_KEY_LEFT_CONTROL ||
                    keyEvent.key == GLFW_KEY_RIGHT_CONTROL || keyEvent.key == GLFW_KEY_LEFT_ALT ||
                    keyEvent.key == GLFW_KEY_RIGHT_ALT) {
                    continue;
                }
                const ImGuiKey key = editorImGuiKey(keyEvent.key);
                if (key != ImGuiKey_None) {
                    io.AddKeyEvent(key, keyEvent.down);
                }
            }
            for (const std::uint32_t character : g_inputCapture.chars) {
                io.AddInputCharacter(character);
            }
        }
        if (debugUiReady) {
            debugUi.beginFrame(input, width, height, 1.0 / 60.0);
        }
        if (editorViewportHeight > 0.0F) {
            const float currentAspect = editorViewportWidth / editorViewportHeight;
            if (std::abs(currentAspect - editorViewportAspect) > 1.0e-4F) {
                editorViewportAspect = currentAspect;
                updateEditorCamera();
            }
        }
        if (input.mouseX != previousX || input.mouseY != previousY) {
            previousX = input.mouseX;
            previousY = input.mouseY;
        }
        const bool inViewport = editorViewportHovered && !ui.textInputFocused();
        const bool down = input.mouseDown[0];
#if defined(HBN_EDITOR_HAS_VEGETATION)
        const bool vegetationViewportMode = vegetationViewportPaint && inViewport;
#else
        const bool vegetationViewportMode = false;
#endif
#if defined(HBN_EDITOR_HAS_WATER)
        const bool waterViewportMode = inViewport && ImGui::GetCurrentContext() != nullptr &&
                                       ((waterViewportEdit && ImGui::GetIO().KeyAlt) ||
                                        (waterViewportCreate && ImGui::GetIO().KeyCtrl));
#else
        const bool waterViewportMode = false;
#endif
        const bool viewportPaintMode = vegetationViewportMode || waterViewportMode;
        if (down != previousDown) {
            additiveSelection = input.keyShift || input.keyCtrl;
            if (down && inViewport && !viewportPaintMode) {
                if (gizmoMode == GizmoMode::Select && !pie.active()) {
                    boxSelecting = true;
                    boxMoved = false;
                    boxStartX = input.mouseX;
                    boxStartY = input.mouseY;
                    ui.setStyle("selection-box", "display", "none");
                }
                gizmoAxis = pickGizmoAxis(input.mouseX, input.mouseY);
                if (gizmoAxis >= 0) {
                    if (inspector.read(hierarchy.selected(), gizmoStartTransform)) {
                        gizmoStartTransforms.clear();
                        for (const hbn::PersistentId id : hierarchy.selection()) {
                            GizmoStartTransform start;
                            if (!inspector.read(id, start.transform)) {
                                continue;
                            }
                            start.id = id;
                            gizmoStartTransforms.push_back(start);
                        }
                        gizmoOrigin = {};
                        for (const GizmoStartTransform& start : gizmoStartTransforms) {
                            gizmoOrigin.x += start.transform.position.x;
                            gizmoOrigin.y += start.transform.position.y;
                            gizmoOrigin.z += start.transform.position.z;
                        }
                        if (!gizmoStartTransforms.empty()) {
                            const float inverseCount =
                                1.0F / static_cast<float>(gizmoStartTransforms.size());
                            gizmoOrigin.x *= inverseCount;
                            gizmoOrigin.y *= inverseCount;
                            gizmoOrigin.z *= inverseCount;
                        }
                        gizmoPressX = input.mouseX;
                        gizmoPressY = input.mouseY;
                        gizmoMoved = false;
                        gizmoBefore = captureScene();
                        ui.setText("inspector-message", "gizmo drag");
                    } else {
                        gizmoAxis = -1;
                    }
                }
            } else if (down && !inViewport && !pie.active()) {
                const std::string element = ui.elementIdAtPoint(input.mouseX, input.mouseY);
                std::size_t assetIndex = 0;
                if (assetIndexFromElement(element, assetIndex)) {
                    const auto items = assetBrowser.items();
                    if (assetIndex < items.size()) {
                        hierarchyDragSource = hbn::PersistentId::invalid();
                        hierarchyDragging = false;
                        assetDragAddress = items[assetIndex].address;
                        assetPressX = input.mouseX;
                        assetPressY = input.mouseY;
                        assetDragging = false;
                    }
                } else {
                    const hbn::PersistentId hit = hierarchyIdFromElement(element);
                    if (hit.valid()) {
                        assetDragAddress.clear();
                        assetDragging = false;
                        hierarchyDragSource = hit;
                        hierarchyPressX = input.mouseX;
                        hierarchyPressY = input.mouseY;
                        hierarchyDragging = false;
                    }
                }
            } else if (!down && !assetDragAddress.empty()) {
                if (assetDragging && inViewport) {
                    hbn::Vec3 point{};
                    if (!groundPoint(input.mouseX, input.mouseY, point)) {
                        ui.setText("asset-status", "asset drop missed the ground plane");
                    } else if (assetBrowser.select(assetDragAddress)) {
                        const auto asset = assetBrowser.selected();
                        const hbn::PersistentId parent =
                            hierarchy.selected().valid() ? hierarchy.selected() : activeRoot();
                        const std::vector<std::byte> before = captureScene();
                        std::string dropError;
                        hbn::PersistentId id = hbn::PersistentId::invalid();
                        std::string droppedMessage;
                        if (!asset.has_value()) {
                            droppedMessage = "asset unavailable";
                        } else if (asset->type == "PrefabAsset") {
                            id = assetDrop.addPrefabAt(*asset, parent, point, &dropError);
                            droppedMessage = "prefab asset dropped";
                        } else if (asset->type == "SpriteAsset") {
                            id = assetDrop.addSpriteAt(*asset, parent, point, &dropError);
                            droppedMessage = "sprite asset dropped";
                        } else if (asset->type == "VfxEffectAsset") {
                            id = assetDrop.addVfxAt(*asset, parent, point, &dropError);
                            droppedMessage = "vfx effect asset dropped";
                        } else {
                            id = assetDrop.addMeshAt(*asset, parent, point, &dropError);
                            droppedMessage = "mesh asset dropped";
                        }
                        if (!id.valid()) {
                            ui.setText("asset-status", "asset drop failed: " + dropError);
                        } else {
                            (void)hierarchy.select(id);
                            (void)pushSceneSnapshot(before);
                            panelsDirty = true;
                            ui.setText("asset-status", droppedMessage + ": " + asset->address);
                            ui.setText("status", droppedMessage);
                        }
                    }
                }
                assetDragAddress.clear();
                assetDragging = false;
                assetDropPreviewVisible = false;
            } else if (!down && hierarchyDragSource.valid()) {
                if (hierarchyDragging) {
                    const std::string targetElement =
                        ui.elementIdAtPoint(input.mouseX, input.mouseY);
                    const hbn::PersistentId target = hierarchyIdFromElement(targetElement);
                    const hbn::PersistentId newParent =
                        target.valid()
                            ? target
                            : (targetElement == "hierarchy" ? hbn::PersistentId::invalid()
                                                            : hierarchyDragSource);
                    if (newParent != hierarchyDragSource) {
                        const std::vector<std::byte> before = captureScene();
                        std::string reparentError;
                        if (entityOps.reparent(hierarchyDragSource, newParent, &reparentError)) {
                            (void)pushSceneSnapshot(before);
                            panelsDirty = true;
                            ui.setText("status",
                                       newParent.valid() ? "entity reparented" : "entity detached");
                            ui.setText("inspector-message", newParent.valid()
                                                                ? "entity reparented"
                                                                : "entity moved to root");
                        } else {
                            ui.setText("inspector-message", "reparent failed: " + reparentError);
                        }
                    }
                }
                hierarchyDragSource = hbn::PersistentId::invalid();
                hierarchyDragging = false;
            }
            previousDown = down;
        }
#if defined(HBN_EDITOR_HAS_VEGETATION)
        vegetationBrushValid = false;
        if (vegetationViewportPaint && inViewport && editorViewportWidth > 0.0f &&
            editorViewportHeight > 0.0f) {
            hbn::Vec3 hit{};
            if (groundPoint(input.mouseX, input.mouseY, hit)) {
                vegetationBrushValid = true;
            }
            if (vegetationBrushValid && down) {
                if (!vegetationViewportPainting) {
                    vegetationDensityEditor.beginStroke();
                    vegetationViewportPainting = true;
                }
                if (vegetationDensityEditor.paintWorld(
                        hit.x, hit.z, hbn::Vec2{vegetationDensityOriginX, vegetationDensityOriginZ},
                        vegetationDensityExtent, vegetationViewportErase)) {
                    vegetationDensityStatus = "density painted from viewport";
                }
            } else if (vegetationViewportPainting) {
                vegetationDensityEditor.endStroke();
                vegetationViewportPainting = false;
            }
        } else if (vegetationViewportPainting) {
            vegetationDensityEditor.endStroke();
            vegetationViewportPainting = false;
        }
        if (vegetationViewportPaint && inViewport && vegetationBrushValid && debugUiReady &&
            ImGui::GetCurrentContext() != nullptr) {
            const auto& densityStats = vegetationDensityEditor.stats();
            const float texels =
                static_cast<float>(std::max(densityStats.width, densityStats.height));
            const float worldRadius = texels > 0.0f ? vegetationDensityEditor.brush().radius /
                                                          texels * vegetationDensityExtent
                                                    : 0.0f;
            const float pixelsPerWorld =
                viewportCamera.distance() > 0.0f
                    ? editorViewportHeight /
                          (2.0f * viewportCamera.distance() * std::tan(camera.yfov * 0.5f))
                    : 0.0f;
            const float radiusPixels = std::max(2.0f, worldRadius * pixelsPerWorld);
            const ImU32 color =
                vegetationViewportErase ? IM_COL32(255, 96, 96, 220) : IM_COL32(96, 220, 128, 220);
            ImDrawList* draw = ImGui::GetForegroundDrawList();
            draw->AddCircle(ImVec2(input.mouseX, input.mouseY), radiusPixels, color, 32, 1.5f);
            draw->AddLine(ImVec2(input.mouseX - 4.0f, input.mouseY),
                          ImVec2(input.mouseX + 4.0f, input.mouseY), color, 1.0f);
            draw->AddLine(ImVec2(input.mouseX, input.mouseY - 4.0f),
                          ImVec2(input.mouseX, input.mouseY + 4.0f), color, 1.0f);
        }
#endif
#if defined(HBN_EDITOR_HAS_TERRAIN)
        terrainBrushValid = false;
        if (terrainViewportPaint && inViewport && editorViewportWidth > 0.0f &&
            editorViewportHeight > 0.0f) {
            hbn::Vec3 hit{};
            if (groundPoint(input.mouseX, input.mouseY, hit)) {
                terrainBrushValid = true;
            }
            if (terrainBrushValid && down) {
                if (!terrainViewportPainting) {
                    terrainEditor.beginStroke();
                    terrainViewportPainting = true;
                }
                if (terrainEditor.paintWorld(hit)) {
                    terrainEditorStatus = "terrain painted from viewport";
                }
            } else if (terrainViewportPainting) {
                terrainEditor.endStroke();
                terrainViewportPainting = false;
            }
        } else if (terrainViewportPainting) {
            terrainEditor.endStroke();
            terrainViewportPainting = false;
        }
        if (terrainViewportPaint && inViewport && terrainBrushValid && debugUiReady &&
            ImGui::GetCurrentContext() != nullptr) {
            const float pixelsPerWorld =
                viewportCamera.distance() > 0.0f
                    ? editorViewportHeight /
                          (2.0f * viewportCamera.distance() * std::tan(camera.yfov * 0.5f))
                    : 0.0f;
            const float radiusPixels =
                std::max(2.0f, terrainEditor.brush().radius * pixelsPerWorld);
            const ImU32 color = IM_COL32(240, 190, 80, 220);
            ImDrawList* draw = ImGui::GetForegroundDrawList();
            draw->AddCircle(ImVec2(input.mouseX, input.mouseY), radiusPixels, color, 32, 1.5f);
            draw->AddLine(ImVec2(input.mouseX - 4.0f, input.mouseY),
                          ImVec2(input.mouseX + 4.0f, input.mouseY), color, 1.0f);
            draw->AddLine(ImVec2(input.mouseX, input.mouseY - 4.0f),
                          ImVec2(input.mouseX, input.mouseY + 4.0f), color, 1.0f);
        }
#endif
#if defined(HBN_EDITOR_HAS_WATER)
        const auto& waterVolumes = waterPanel.asset().volumes;
        const auto sampleTerrainHeight = [&](const float x, const float z, float& height) {
#if defined(HBN_EDITOR_HAS_TERRAIN)
            const auto& terrainAsset = terrainEditor.asset();
            const auto& terrainField = terrainEditor.heightfield();
            if (terrainField.resolution > 1 && terrainAsset.chunkSize > 0.0F) {
                const hbn::Vec3 origin = terrainEditor.origin();
                const float u = (x - origin.x) / terrainAsset.chunkSize;
                const float v = (z - origin.z) / terrainAsset.chunkSize;
                if (u >= 0.0F && u <= 1.0F && v >= 0.0F && v <= 1.0F) {
                    height = terrainField.sample(u, v) * terrainAsset.heightScale;
                    return true;
                }
            }
#else
            (void)x;
            (void)z;
            (void)height;
#endif
            return false;
        };
        const bool waterEditActive = waterViewportEdit && debugUiReady &&
                                     ImGui::GetCurrentContext() != nullptr && inViewport &&
                                     editorViewportWidth > 0.0F && editorViewportHeight > 0.0F &&
                                     ImGui::GetIO().KeyAlt;
        if (waterEditActive) {
            const hbn::editor::EditorViewportRay ray =
                viewportCamera.ray((input.mouseX - editorViewportX) / editorViewportWidth,
                                   (input.mouseY - editorViewportY) / editorViewportHeight,
                                   editorViewportWidth / editorViewportHeight, camera.yfov);
            const auto hitPlane = [&](const float planeY, hbn::Vec3& hit) {
                if (std::abs(ray.direction.y) < 1.0e-6F) {
                    return false;
                }
                const float distance = (planeY - ray.origin.y) / ray.direction.y;
                if (!(distance > 0.0F)) {
                    return false;
                }
                hit = hbn::Vec3{ray.origin.x + ray.direction.x * distance, planeY,
                                ray.origin.z + ray.direction.z * distance};
                return true;
            };
            std::size_t hitVolume = waterVolumes.size();
            float hitDistance = std::numeric_limits<float>::max();
            for (std::size_t index = 0; index < waterPanel.asset().volumes.size(); ++index) {
                const hbn::water::WaterVolume& volume = waterPanel.asset().volumes[index];
                hbn::Vec3 hit{};
                if (!hitPlane(volume.surfaceHeight, hit)) {
                    continue;
                }
                if (std::abs(hit.x - volume.center.x) > volume.extents.x ||
                    std::abs(hit.z - volume.center.z) > volume.extents.z) {
                    continue;
                }
                const float distance = (hit.x - ray.origin.x) * (hit.x - ray.origin.x) +
                                       (hit.z - ray.origin.z) * (hit.z - ray.origin.z);
                if (distance < hitDistance) {
                    hitDistance = distance;
                    hitVolume = index;
                }
            }
            if (down) {
                if (!waterViewportDragging && hitVolume < waterVolumes.size()) {
                    (void)waterPanel.select(hitVolume);
                    waterDragVolume = hitVolume;
                    hbn::Vec3 hit{};
                    if (hitPlane(waterVolumes[hitVolume].surfaceHeight, hit)) {
                        waterDragOffsetX = hit.x - waterVolumes[hitVolume].center.x;
                        waterDragOffsetZ = hit.z - waterVolumes[hitVolume].center.z;
                        waterViewportDragging = true;
                        waterStatus = "water volume selected";
                    }
                }
                if (waterViewportDragging && waterDragVolume < waterPanel.asset().volumes.size()) {
                    hbn::water::WaterVolume volume = waterPanel.asset().volumes[waterDragVolume];
                    hbn::Vec3 hit{};
                    if (hitPlane(volume.surfaceHeight, hit)) {
                        volume.center.x = hit.x - waterDragOffsetX;
                        volume.center.z = hit.z - waterDragOffsetZ;
                        float snappedHeight = 0.0F;
                        if (waterTerrainSnap &&
                            sampleTerrainHeight(volume.center.x, volume.center.z, snappedHeight)) {
                            volume.surfaceHeight = snappedHeight;
                        }
                        std::string waterError;
                        if (waterPanel.replaceSelected(volume, &waterError)) {
                            waterStatus = "water volume moved";
                        } else {
                            waterStatus = waterError;
                        }
                    }
                }
            } else if (waterViewportDragging) {
                waterViewportDragging = false;
            }
        } else if (waterViewportDragging) {
            waterViewportDragging = false;
        }
        const bool waterCreateActive = waterViewportCreate && debugUiReady &&
                                       ImGui::GetCurrentContext() != nullptr && inViewport &&
                                       editorViewportWidth > 0.0F && editorViewportHeight > 0.0F &&
                                       ImGui::GetIO().KeyCtrl && !ImGui::GetIO().KeyAlt;
        if (waterCreateActive) {
            hbn::Vec3 ground{};
            if (groundPoint(input.mouseX, input.mouseY, ground)) {
                if (down && !waterViewportCreating) {
                    waterViewportCreating = true;
                    waterCreateStartX = ground.x;
                    waterCreateStartZ = ground.z;
                    waterCreateCurrentX = ground.x;
                    waterCreateCurrentZ = ground.z;
                    waterStatus = "drag to size the water volume";
                } else if (down) {
                    waterCreateCurrentX = ground.x;
                    waterCreateCurrentZ = ground.z;
                }
            }
            if (!down && waterViewportCreating) {
                waterViewportCreating = false;
                const float x0 = std::min(waterCreateStartX, waterCreateCurrentX);
                const float x1 = std::max(waterCreateStartX, waterCreateCurrentX);
                const float z0 = std::min(waterCreateStartZ, waterCreateCurrentZ);
                const float z1 = std::max(waterCreateStartZ, waterCreateCurrentZ);
                if (x1 - x0 >= 0.5F && z1 - z0 >= 0.5F) {
                    float surface = 0.0F;
                    (void)parseFloat(ui.value("water-new-surface"), surface);
                    if (waterTerrainSnap) {
                        float snappedHeight = 0.0F;
                        if (sampleTerrainHeight((x0 + x1) * 0.5F, (z0 + z1) * 0.5F,
                                                snappedHeight)) {
                            surface = snappedHeight;
                        }
                    }
                    const std::string baseName =
                        ui.value("water-new-name").empty() ? "Water" : ui.value("water-new-name");
                    const std::string name =
                        baseName + " " + std::to_string(waterPanel.volumeCount() + 1);
                    std::string waterError;
                    if (waterPanel.addVolume(name,
                                             hbn::Vec3{(x0 + x1) * 0.5F, 0.0F, (z0 + z1) * 0.5F},
                                             hbn::Vec3{(x1 - x0) * 0.5F, 0.0F, (z1 - z0) * 0.5F},
                                             surface, &waterError)) {
                        waterStatus = "water volume created";
                    } else {
                        waterStatus = waterError;
                    }
                }
            }
        } else if (waterViewportCreating) {
            waterViewportCreating = false;
        }
        if (waterViewportPreview && debugUiReady && ImGui::GetCurrentContext() != nullptr &&
            editorViewportWidth > 0.0F && editorViewportHeight > 0.0F) {
            ImDrawList* draw = ImGui::GetForegroundDrawList();
            draw->PushClipRect(ImVec2(editorViewportX, editorViewportY),
                               ImVec2(editorViewportX + editorViewportWidth,
                                      editorViewportY + editorViewportHeight),
                               true);
            if (waterViewportCreating) {
                const float x0 = std::min(waterCreateStartX, waterCreateCurrentX);
                const float x1 = std::max(waterCreateStartX, waterCreateCurrentX);
                const float z0 = std::min(waterCreateStartZ, waterCreateCurrentZ);
                const float z1 = std::max(waterCreateStartZ, waterCreateCurrentZ);
                float surface = 0.0F;
                (void)parseFloat(ui.value("water-new-surface"), surface);
                if (waterTerrainSnap) {
                    float snappedHeight = 0.0F;
                    if (sampleTerrainHeight((x0 + x1) * 0.5F, (z0 + z1) * 0.5F, snappedHeight)) {
                        surface = snappedHeight;
                    }
                }
                const hbn::Vec3 corners[4] = {
                    {x0, surface, z0}, {x1, surface, z0}, {x1, surface, z1}, {x0, surface, z1}};
                ImVec2 screen[4];
                bool visible = true;
                for (std::size_t corner = 0; corner < 4; ++corner) {
                    if (!projectPoint(corners[corner], screen[corner])) {
                        visible = false;
                        break;
                    }
                }
                if (visible) {
                    const ImU32 color = IM_COL32(255, 208, 96, 235);
                    for (std::size_t corner = 0; corner < 4; ++corner) {
                        draw->AddLine(screen[corner], screen[(corner + 1) % 4], color, 2.0F);
                    }
                    draw->AddText(ImVec2(screen[0].x + 4.0F, screen[0].y - 18.0F), color,
                                  "new water volume");
                }
            }
            for (std::size_t index = 0; index < waterPanel.asset().volumes.size(); ++index) {
                const hbn::water::WaterVolume& volume = waterPanel.asset().volumes[index];
                const bool selected = index == waterPanel.selected();
                const ImU32 color =
                    selected ? IM_COL32(96, 220, 255, 235) : IM_COL32(72, 150, 210, 170);
                const ImU32 depthColor =
                    selected ? IM_COL32(96, 220, 255, 120) : IM_COL32(72, 150, 210, 90);
                const float x0 = volume.center.x - volume.extents.x;
                const float x1 = volume.center.x + volume.extents.x;
                const float z0 = volume.center.z - volume.extents.z;
                const float z1 = volume.center.z + volume.extents.z;
                const float y = volume.surfaceHeight;
                const hbn::Vec3 corners[4] = {{x0, y, z0}, {x1, y, z0}, {x1, y, z1}, {x0, y, z1}};
                ImVec2 screen[4];
                bool visible = true;
                for (std::size_t corner = 0; corner < 4; ++corner) {
                    if (!projectPoint(corners[corner], screen[corner])) {
                        visible = false;
                        break;
                    }
                }
                if (!visible) {
                    continue;
                }
                for (std::size_t corner = 0; corner < 4; ++corner) {
                    draw->AddLine(screen[corner], screen[(corner + 1) % 4], color,
                                  selected ? 2.0F : 1.0F);
                }
                if (selected) {
                    ImVec2 top{};
                    ImVec2 bottom{};
                    if (projectPoint(
                            hbn::Vec3{volume.center.x, volume.surfaceHeight, volume.center.z},
                            top) &&
                        projectPoint(hbn::Vec3{volume.center.x, volume.surfaceHeight - volume.depth,
                                               volume.center.z},
                                     bottom)) {
                        draw->AddLine(top, bottom, depthColor, 1.0F);
                    }
                    draw->AddText(ImVec2(screen[0].x + 4.0F, screen[0].y - 18.0F), color,
                                  volume.name.c_str());
                }
            }
            draw->PopClipRect();
        }
#endif
        if (!down && gizmoAxis >= 0) {
            if (gizmoMoved) {
                (void)pushSceneSnapshot(gizmoBefore);
            }
            gizmoAxis = -1;
            gizmoMoved = false;
            gizmoBefore.clear();
            panelsDirty = true;
        }
        if (hierarchyDragSource.valid() && input.mouseDown[0] && !hierarchyDragging) {
            const float dx = input.mouseX - hierarchyPressX;
            const float dy = input.mouseY - hierarchyPressY;
            if (std::abs(dx) + std::abs(dy) > 6.0f) {
                hierarchyDragging = true;
                ui.setText("status", "dragging entity");
            }
        }
        if (boxSelecting && input.mouseDown[0]) {
            const float dx = input.mouseX - boxStartX;
            const float dy = input.mouseY - boxStartY;
            if (std::abs(dx) + std::abs(dy) > 2.0F) {
                boxMoved = true;
            }
            if (boxMoved) {
                const float left = std::min(boxStartX, input.mouseX);
                const float top = std::min(boxStartY, input.mouseY);
                const float boxWidth = std::abs(dx);
                const float boxHeight = std::abs(dy);
                ui.setStyle("selection-box", "display", "block");
                ui.setStyle("selection-box", "left", std::to_string(left) + "px");
                ui.setStyle("selection-box", "top", std::to_string(top) + "px");
                ui.setStyle("selection-box", "width", std::to_string(boxWidth) + "px");
                ui.setStyle("selection-box", "height", std::to_string(boxHeight) + "px");
            }
        } else if (boxSelecting) {
            const bool moved = boxMoved;
            const float endX = input.mouseX;
            const float endY = input.mouseY;
            boxSelecting = false;
            boxMoved = false;
            ui.setStyle("selection-box", "display", "none");
            if (moved) {
                selectInBox(boxStartX, boxStartY, endX, endY);
            } else {
                requestViewportPick(endX, endY);
            }
        }
        if (!assetDragAddress.empty() && input.mouseDown[0] && !assetDragging) {
            const float dx = input.mouseX - assetPressX;
            const float dy = input.mouseY - assetPressY;
            if (std::abs(dx) + std::abs(dy) > 6.0f) {
                assetDragging = true;
                ui.setText("status", "dragging asset");
            }
        }
        if (assetDragging && inViewport) {
            assetDropPreviewVisible =
                groundPoint(input.mouseX, input.mouseY, assetDropPreviewPoint);
        } else {
            assetDropPreviewVisible = false;
        }
        if (inViewport && input.scrollY != 0.0F) {
            viewportCamera.zoom(input.scrollY > 0.0F ? 0.9F : 1.1F);
            updateEditorCamera();
            refreshCameraStatus();
        }
        if (!input.mouseDown[1]) {
            viewportOrbitDragging = false;
        } else if (inViewport || viewportOrbitDragging) {
            if (!viewportOrbitDragging) {
                viewportOrbitDragging = true;
                viewportOrbitLastX = input.mouseX;
                viewportOrbitLastY = input.mouseY;
            } else {
                const float dx = input.mouseX - viewportOrbitLastX;
                const float dy = input.mouseY - viewportOrbitLastY;
                if (std::abs(dx) + std::abs(dy) > 0.0F) {
                    viewportCamera.orbit(-dx * 0.006F, dy * 0.006F);
                    updateEditorCamera();
                    refreshCameraStatus();
                }
                viewportOrbitLastX = input.mouseX;
                viewportOrbitLastY = input.mouseY;
            }
        }
        if (gizmoAxis >= 0 && input.mouseDown[0]) {
            applyGizmoDrag(input.mouseX, input.mouseY, gizmoAxis);
        } else if (inViewport && input.mouseDown[0] && assetDragAddress.empty() &&
                   gizmoMode != GizmoMode::Select && !viewportPaintMode) {
            if (!viewportDragging) {
                viewportDragging = true;
                viewportDragged = false;
                viewportLastX = input.mouseX;
                viewportLastY = input.mouseY;
            } else {
                const float dx = input.mouseX - viewportLastX;
                const float dy = input.mouseY - viewportLastY;
                if (std::abs(dx) + std::abs(dy) > 2.0F) {
                    viewportDragged = true;
                    viewportCamera.orbit(-dx * 0.006F, dy * 0.006F);
                    updateEditorCamera();
                    refreshCameraStatus();
                }
                viewportLastX = input.mouseX;
                viewportLastY = input.mouseY;
            }
        } else if (viewportDragging && !input.mouseDown[0] && !viewportPaintMode) {
            if (!viewportDragged && inViewport) {
                requestViewportPick(input.mouseX, input.mouseY);
            }
            viewportDragging = false;
        }

        const auto handleKey = [&](const EditorKeyEvent& keyEvent) {
            if (!ui.textInputFocused()) {
                switch (editorShortcut(keyEvent, input)) {
                case EditorShortcut::Undo:
                    undoAction();
                    break;
                case EditorShortcut::Redo:
                    redoAction();
                    break;
                case EditorShortcut::Duplicate:
                    duplicateSelected();
                    break;
                case EditorShortcut::DeleteEntity:
                    deleteSelected();
                    break;
                case EditorShortcut::Focus:
                    focusSelected();
                    break;
                case EditorShortcut::Play:
                    startPie();
                    break;
                case EditorShortcut::Stop:
                    if (pie.active()) {
                        stopPie();
                        refreshPieStatus();
                        ui.setText("status", "PIE stopped");
                        ui.setText("inspector-message", "PIE stopped");
                    }
                    break;
                case EditorShortcut::SaveScene:
                    saveScene();
                    break;
                case EditorShortcut::OpenScene:
                    loadScene();
                    break;
                case EditorShortcut::SelectMode:
                    setGizmoMode(GizmoMode::Select);
                    break;
                case EditorShortcut::MoveMode:
                    setGizmoMode(GizmoMode::Translate);
                    break;
                case EditorShortcut::RotateMode:
                    setGizmoMode(GizmoMode::Rotate);
                    break;
                case EditorShortcut::ScaleMode:
                    setGizmoMode(GizmoMode::Scale);
                    break;
                case EditorShortcut::ToggleSpace:
                    setGizmoSpace(gizmoSpace == GizmoSpace::World ? GizmoSpace::Local
                                                                  : GizmoSpace::World);
                    break;
                case EditorShortcut::SelectAll:
                    selectAll();
                    break;
                case EditorShortcut::CaptureGpu: {
                    std::string captureError;
                    captureGpuFrame(&captureError);
                    break;
                }
                case EditorShortcut::None:
                    break;
                }
            }
        };
        for (const EditorKeyEvent& keyEvent : g_inputCapture.keys) {
            handleKey(keyEvent);
        }
        g_inputCapture.keys.clear();
        g_inputCapture.chars.clear();

        const auto now = std::chrono::steady_clock::now();
        const double deltaSeconds = std::chrono::duration<double>(now - lastFrame).count();
        lastFrame = now;
        const double simulationSeconds = editorPaused ? 0.0 : deltaSeconds * editorTimeScale;
        const float simulationDeltaSeconds =
            static_cast<float>(std::clamp(simulationSeconds, 0.0, 0.1));
        editorVfxDeltaSeconds = simulationDeltaSeconds;
        for (const auto& runtime : editorSandboxPlugins) {
            if (!runtime->ready()) {
                continue;
            }
            const auto ticked = runtime->beginFrame(editorVfxDeltaSeconds);
            if (!ticked) {
                std::fprintf(stderr, "editor sandbox plugin tick failed: %s: %s\n",
                             runtime->pluginName().c_str(), ticked.error().c_str());
                runtime->terminate();
            }
        }
#if defined(HBN_EDITOR_HAS_AI)
        if (pie.active() && pieBehaviorTrees) {
            pieBehaviorTrees->update(*pie.playWorld(), simulationDeltaSeconds);
#if defined(HBN_EDITOR_HAS_NAV)
            if (pieNavAgents) {
                for (const hbn::ai::NavRequest& request : pieBehaviorTrees->navRequests()) {
                    if (request.stop) {
                        pieNavAgents->clearDestination(request.entity);
                    } else {
                        pieNavAgents->setDestination(request.entity, request.destination);
                    }
                }
            }
#endif
            pieBehaviorTrees->clearOutputs();
        }
#endif
#if defined(HBN_EDITOR_HAS_NAV)
        if (pie.active() && pieNavAgents) {
            pieNavAgents->update(*pie.playWorld(), simulationDeltaSeconds);
        }
#endif
        if (pie.active() && serviceReady) {
            if (pieInputReady) {
                const bool keyboardActive = !ui.textInputFocused();
                const auto keyDown = [&](const int key) {
                    return keyboardActive && glfwGetKey(window.glfwWindow(), key) == GLFW_PRESS;
                };
                hbn::InputMouseState mouse;
                mouse.available = true;
                mouse.position = hbn::InputVector2{input.mouseX, input.mouseY};
                mouse.down[0] = keyboardActive && editorViewportHovered && input.mouseDown[0];
                pieInput.injectMouseState(mouse);
                pieInput.injectKey('w', keyDown(GLFW_KEY_W));
                pieInput.injectKey('a', keyDown(GLFW_KEY_A));
                pieInput.injectKey('s', keyDown(GLFW_KEY_S));
                pieInput.injectKey('d', keyDown(GLFW_KEY_D));
                pieInput.injectKey(' ', keyDown(GLFW_KEY_SPACE));
                pieInput.update(deltaSeconds);
                service.setInputState(pieScriptInputState(pieInput.snapshot()));
            } else {
                service.setInputState(hbn::script::ScriptInputState{});
            }
        }
        if (pie.active()) {
            if (piePlugins) {
                piePlugins->beginFrame();
            }
            std::string runtimeError;
            bool pieStepSucceeded = true;
            {
                HBN_PROFILE_SCOPE("PIE step", hbn::profile::ProfileCategory::Editor);
                pieStepSucceeded = pie.step(simulationDeltaSeconds, &runtimeError);
            }
            if (!pieStepSucceeded && !pieScriptErrorReported) {
                pieScriptErrorReported = true;
                std::fprintf(stderr, "PIE runtime update failed: %s\n", runtimeError.c_str());
                ui.setText("inspector-message", "PIE runtime error: " + runtimeError);
            } else {
                const std::string lastError = pie.lastError();
                if (!lastError.empty() && !pieScriptErrorReported) {
                    pieScriptErrorReported = true;
                    std::fprintf(stderr, "PIE runtime update failed: %s\n", lastError.c_str());
                    ui.setText("inspector-message", "PIE runtime error: " + lastError);
                }
            }
            if (piePlugins) {
                piePlugins->endFrame();
            }
            refreshPieStatus();
        }
#if defined(HBN_HAS_VIDEO)
        if (pie.active() && pieVideo) {
            std::string videoError;
            if (!pieVideo->update(*pie.playWorld(), simulationDeltaSeconds, &videoError) &&
                !pieScriptErrorReported) {
                pieScriptErrorReported = true;
                std::fprintf(stderr, "PIE video update failed: %s\n", videoError.c_str());
                ui.setText("inspector-message", "PIE video error: " + videoError);
            }
        }
#endif
#if defined(HBN_EDITOR_HAS_STREAMING)
        if (pie.active() && pieStreaming && pieCellSource) {
            std::string streamError;
            const bool streamed =
                pieStreaming->updateAsync(*pie.playWorld(), pieCellLoader,
                                          viewportCamera.position(), *pieCellSource, &streamError);
            pie.playWorld()->endFrame();
            worldPartitionPanel.refresh(*pieStreaming);
            if (!streamed) {
                pieStreamingStatus = "PIE streaming error: " + streamError;
                if (!pieStreamingErrorReported) {
                    pieStreamingErrorReported = true;
                    std::fprintf(stderr, "PIE streaming update failed: %s\n", streamError.c_str());
                    ui.setText("inspector-message", "PIE streaming error: " + streamError);
                }
            } else {
                pieStreamingErrorReported = false;
                pieStreamingStatus =
                    "PIE streaming: " + std::to_string(pieStreaming->activeCellCount()) +
                    " active cells";
            }
        }
#endif
        if (panel.watching()) {
            std::string watchError;
            if (panel.poll(&watchError)) {
                refreshWatchStatus();
                ui.setText("log", buildLog(console, panel));
                if (panel.status().lastBuildSucceeded) {
                    ui.setText("status", "script reload succeeded");
                    panelsDirty = true;
                } else {
                    ui.setText("status", "script reload failed: " + watchError);
                    ui.setText("inspector-message", "script reload failed: " + watchError);
                }
            }
        }
        assetBrowser.update(2.0);
        previewAssets.update(assetBrowser.assets(), scene);
#if defined(HBN_EDITOR_HAS_VEGETATION)
        if (pieVegetation && pie.playWorld() != nullptr) {
            std::string vegetationError;
            if (!pieVegetation->update(*pie.playWorld(), viewportCamera.position(), 1.0f / 60.0f,
                                       &vegetationError) &&
                !vegetationError.empty()) {
                pieVegetationStatus = "PIE vegetation error: " + vegetationError;
            }
        }
#endif
        if (frame % 30 == 0) {
            refreshStats();
        }
        if (panelsDirty) {
            refreshPanels();
            panelsDirty = false;
        }
        {
            HBN_PROFILE_SCOPE("syncEditorScene", hbn::profile::ProfileCategory::Editor);
            syncEditorScene();
        }
        if (timelineEditorWindow.previewActive()) {
            if (hbn::World* previewWorld = timelineEditorWindow.previewWorld();
                previewWorld != nullptr) {
                editorAudio.setListener(viewportCamera.position(), hbn::Quat{});
                for (const hbn::timeline::TimelineAudioEvent& event :
                     timelineEditorWindow.previewAudioEvents()) {
                    if (event.action == hbn::timeline::TimelineAudioEvent::Action::Schedule &&
                        !event.missing && !event.clip.empty() && previewAssetService != nullptr &&
                        editorAudio.findClip(event.clip) == 0 &&
                        failedPreviewAudioClips.insert(event.clip).second) {
                        std::string audioError;
                        if (!editorAudio.loadWav(*previewAssetService, event.clip, &audioError)) {
                            std::fprintf(stderr, "editor timeline preview audio '%s': %s\n",
                                         event.clip.c_str(), audioError.c_str());
                        }
                    }
                    editorAudio.consumeTimelineEvent(event, *previewWorld);
                }
            }
            previewAudioWasActive = true;
        } else if (previewAudioWasActive) {
            editorAudio.stopAll();
            previewAudioWasActive = false;
        }
        editorAudio.update(simulationDeltaSeconds);
        emitEditorDebugDraw();
        {
            hbn::World& debugWorld =
                pie.active() && pie.playWorld() != nullptr ? *pie.playWorld() : activeWorld();
            hbn::render::DebugDraw* draw = hbn::render::debugDraw(debugWorld);
            if (draw != nullptr) {
                draw->setDepthTestEnabled(debugDrawDepthTest);
            }
            device.setDebugDraw(showDebugDraw ? draw : nullptr);
            device.setDebugDrawEnabled(showDebugDraw);
        }
        if (!options.spriteEditorScreenshot.empty() && !screenshotRequested && frame >= 1) {
            if (!device.requestScreenshot(options.spriteEditorScreenshot, &error)) {
                std::fprintf(stderr, "editor sprite editor screenshot failed: %s\n", error.c_str());
                break;
            }
            screenshotRequested = true;
        }
        if (!options.timelineEditorScreenshot.empty() && !timelineScreenshotRequested &&
            frame >= 1) {
            if (!device.requestScreenshot(options.timelineEditorScreenshot, &error)) {
                std::fprintf(stderr, "editor timeline editor screenshot failed: %s\n",
                             error.c_str());
                break;
            }
            timelineScreenshotRequested = true;
        }
        if (!options.animatorEditorScreenshot.empty() && !animatorScreenshotRequested &&
            frame >= 1) {
            if (!device.requestScreenshot(options.animatorEditorScreenshot, &error)) {
                std::fprintf(stderr, "editor animator editor screenshot failed: %s\n",
                             error.c_str());
                break;
            }
            animatorScreenshotRequested = true;
        }
        if (!options.clipEditorScreenshot.empty() && !clipScreenshotRequested && frame >= 1) {
            if (!device.requestScreenshot(options.clipEditorScreenshot, &error)) {
                std::fprintf(stderr, "editor clip editor screenshot failed: %s\n",
                             error.c_str());
                break;
            }
            clipScreenshotRequested = true;
        }
        if (!options.avatarMaskEditorScreenshot.empty() && !avatarMaskScreenshotRequested &&
            frame >= 1) {
            if (!device.requestScreenshot(options.avatarMaskEditorScreenshot, &error)) {
                std::fprintf(stderr, "editor avatar mask editor screenshot failed: %s\n",
                             error.c_str());
                break;
            }
            avatarMaskScreenshotRequested = true;
        }
        bool renderSucceeded = true;
        {
            HBN_PROFILE_SCOPE("device.render", hbn::profile::ProfileCategory::Render);
            renderSucceeded =
                device.render(scene, width, height, static_cast<float>(frame) / 60.0F, &error);
        }
        if (!renderSucceeded) {
            std::fprintf(stderr, "editor render failed: %s\n", error.c_str());
            break;
        }
        if (pickPending) {
            const hbn::render::RenderPickResult pick = device.pickResult();
            if (pick.ready && pick.sequence != lastPickSequence) {
                pickPending = false;
                if (pick.slot < previewEntityIds.size()) {
                    const bool changed = (multiSelectEnabled || additiveSelection)
                                             ? hierarchy.toggleSelect(previewEntityIds[pick.slot])
                                             : hierarchy.select(previewEntityIds[pick.slot]);
                    if (changed) {
                        panelsDirty = true;
                        ui.setText("inspector-message", "viewport selected entity");
                        ui.setText("status", "viewport selection");
                    }
                }
            } else if (++pickPendingFrames > 6) {
                pickPending = false;
                pickViewportCpu(pickPendingX, pickPendingY);
            }
        }
        if (editorProfiler.enabled()) {
            hbn::profile::FrameExternalStats externalStats;
            const hbn::render::RenderFrameStats& renderStats = device.lastFrameStats();
            externalStats.gpuFrameMs = renderStats.gpuFrameMs;
            externalStats.drawCalls = renderStats.drawCalls;
            externalStats.computeCalls = renderStats.computeCalls;
            externalStats.textureBytes = renderStats.textureMemoryBytes;
            externalStats.renderTargetBytes = renderStats.renderTargetMemoryBytes;
            externalStats.processWorkingSetBytes =
                hbn::platform::processMemoryStats().workingSetBytes;
            externalStats.assetHandles =
                previewAssetService != nullptr ? previewAssetService->handleCount() : 0;
            hbn::World& profiledWorld =
                pie.active() && pie.playWorld() != nullptr ? *pie.playWorld() : activeWorld();
            externalStats.entityCount =
                profiledWorld.registry().view<const hbn::PersistentId>().size();
            editorProfiler.endFrame(externalStats);
        }
        ++frame;
        if (options.frames > 0 && frame >= options.frames) {
            break;
        }
    }

    int exitCode = 0;
    const auto waitForEditorScreenshot = [](const std::string& path) {
        for (int attempt = 0; attempt < 300; ++attempt) {
            std::error_code sizeError;
            const std::uintmax_t size = std::filesystem::file_size(path, sizeError);
            if (!sizeError && size > 0) {
                return true;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        return false;
    };
    if (!options.animatorEditorScreenshot.empty() &&
        !waitForEditorScreenshot(options.animatorEditorScreenshot)) {
        std::fprintf(stderr, "editor animator editor screenshot was not written: %s\n",
                     options.animatorEditorScreenshot.c_str());
        exitCode = 1;
    }
    if (!options.clipEditorScreenshot.empty() &&
        !waitForEditorScreenshot(options.clipEditorScreenshot)) {
        std::fprintf(stderr, "editor clip editor screenshot was not written: %s\n",
                     options.clipEditorScreenshot.c_str());
        exitCode = 1;
    }
    if (!options.avatarMaskEditorScreenshot.empty() &&
        !waitForEditorScreenshot(options.avatarMaskEditorScreenshot)) {
        std::fprintf(stderr, "editor avatar mask editor screenshot was not written: %s\n",
                     options.avatarMaskEditorScreenshot.c_str());
        exitCode = 1;
    }
    if (!options.spriteEditorScreenshot.empty()) {
        bool screenshotReady = false;
        for (int attempt = 0; attempt < 300; ++attempt) {
            std::error_code sizeError;
            const std::uintmax_t size =
                std::filesystem::file_size(options.spriteEditorScreenshot, sizeError);
            if (!sizeError && size > 0) {
                screenshotReady = true;
                break;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        if (!screenshotReady) {
            std::fprintf(stderr, "editor sprite editor screenshot was not written: %s\n",
                         options.spriteEditorScreenshot.c_str());
            exitCode = 1;
        }
    }

    if (!options.timelineEditorScreenshot.empty()) {
        bool screenshotReady = false;
        for (int attempt = 0; attempt < 300; ++attempt) {
            std::error_code sizeError;
            const std::uintmax_t size =
                std::filesystem::file_size(options.timelineEditorScreenshot, sizeError);
            if (!sizeError && size > 0) {
                screenshotReady = true;
                break;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        if (!screenshotReady) {
            std::fprintf(stderr, "editor timeline editor screenshot was not written: %s\n",
                         options.timelineEditorScreenshot.c_str());
            exitCode = 1;
        }
    }

    if (options.saveSceneOnExit) {
        saveScene();
    }
    panel.stopWatch();
    stopPie();
    for (const auto& runtime : editorSandboxPlugins) {
        if (!runtime->ready()) {
            continue;
        }
        const auto stopped = runtime->stop();
        if (!stopped) {
            std::fprintf(stderr, "editor sandbox plugin stop failed: %s: %s\n",
                         runtime->pluginName().c_str(), stopped.error().c_str());
        }
    }
    editorSandboxPlugins.clear();
#if defined(HBN_HAS_VFX)
    viewportVfxPreview.reset();
    editorVfx.reset();
#endif
    previewPlanarLights.reset();
    editorPlugins.shutdown(false);
    hbn::plugin::PluginLibraryCache::instance().clear();
    previewAssets.release(assetBrowser.assets());
    csharpUiHost.shutdown();
    service.shutdown();
    if (debugUiReady && device.resources() != nullptr) {
        if (ImGui::GetCurrentContext() != nullptr) {
            ImGui::SaveIniSettingsToDisk(editorLayoutPathString.c_str());
        }
        device.setDebugOverlayCallback({});
        debugUi.shutdown(*device.resources());
    }
    device.shutdown();
    window.shutdown();
    hbg::log::shutdown();
    return exitCode;
}
