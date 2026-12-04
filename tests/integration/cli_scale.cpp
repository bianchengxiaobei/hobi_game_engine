#include <hbn/editor/editor_command_service.hpp>
#include <hbn/editor/editor_scene_document.hpp>
#include <hbn/scene/components.hpp>
#include <hbn/world/world.hpp>

#include <chrono>
#include <cstddef>
#include <cstdio>
#include <string>
#include <string_view>

namespace {

constexpr std::size_t kScaleCount = 1000;
constexpr double kBudgetMs = 2000.0;

bool check(const bool condition, const char* message) {
    if (!condition) {
        std::fprintf(stderr, "cli scale: %s\n", message);
    }
    return condition;
}

double elapsedMs(const std::chrono::steady_clock::time_point start) {
    return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start)
        .count();
}

} // namespace

int main() {
    hbn::editor::SceneDocument document;
    document.createNew();
    hbn::editor::CommandContext context;
    context.world = &document.world();
    context.settings = &document.settings();
    hbn::editor::EditorCommandService service;

    const auto entityStart = std::chrono::steady_clock::now();
    for (std::size_t index = 0; index < kScaleCount; ++index) {
        const std::string name = "Scale" + std::to_string(index);
        const std::string args = "{\"name\":\"" + name +
                                 "\",\"position\":[0,0,0],\"components\":{\"Script\":{"
                                 "\"className\":\"Game.Scripts.SpinScript\"}}}";
        const hbn::editor::CommandResult result = service.execute("entity.create", args, context);
        if (!check(result.ok, "entity create failed")) {
            std::fprintf(stderr, "%s\n", result.json.c_str());
            return 1;
        }
    }
    const double entityMs = elapsedMs(entityStart);
    document.world().endFrame(0.0F);

    std::size_t entities = 0;
    std::size_t scripts = 0;
    for (const auto [entity, name] : document.world().registry().view<const hbn::Name>().each()) {
        (void)entity;
        if (name.value.rfind("Scale", 0) == 0) {
            ++entities;
        }
        if (document.world().registry().try_get<hbn::Script>(entity) != nullptr) {
            ++scripts;
        }
    }

    if (!check(entities == kScaleCount, "1000 scale entities were not created") ||
        !check(scripts == kScaleCount, "1000 scale scripts were not attached") ||
        !check(entityMs <= kBudgetMs, "1000 entity/script commands exceeded the time budget")) {
        return 1;
    }

    std::printf("cli scale: entities=%zu scripts=%zu entityMs=%.2f budgetMs=%.0f\n", entities,
                scripts, entityMs, kBudgetMs);
    return 0;
}
