#include <hbn/editor/editor_profiler.hpp>

#include <doctest/doctest.h>

#include <array>
#include <cstdint>
#include <cstdio>
#include <string>

namespace {

void addScope(hbn::profile::ProfileFrame& frame, const char* name, const float startMs,
              const float endMs, const std::uint8_t depth,
              const hbn::profile::ProfileCategory category) {
    hbn::profile::ProfileScopeSample& scope = frame.scopes[frame.scopeCount++];
    std::snprintf(scope.name, sizeof(scope.name), "%s", name);
    scope.startMs = startMs;
    scope.endMs = endMs;
    scope.depth = depth;
    scope.category = category;
}

} // namespace

TEST_CASE("profiler_model selects frames filters scopes and tracks self time") {
    std::array<hbn::profile::ProfileFrame, 3> data{};

    data[0].frameIndex = 0;
    data[0].absoluteStartMs = 0.0;
    data[0].cpuTotalMs = 10.0F;
    addScope(data[0], "Frame", 0.0F, 10.0F, 0, hbn::profile::ProfileCategory::Frame);
    addScope(data[0], "Update", 0.0F, 6.0F, 1, hbn::profile::ProfileCategory::World);
    addScope(data[0], "Render", 6.0F, 10.0F, 1, hbn::profile::ProfileCategory::Render);

    data[1].frameIndex = 1;
    data[1].absoluteStartMs = 10.0;
    data[1].cpuTotalMs = 20.0F;
    data[1].gpuMs = 4.0;
    data[1].external.entityCount = 42;
    data[1].external.drawCalls = 7;
    addScope(data[1], "Frame", 0.0F, 20.0F, 0, hbn::profile::ProfileCategory::Frame);
    addScope(data[1], "Physics", 2.0F, 12.0F, 1, hbn::profile::ProfileCategory::Physics);
    addScope(data[1], "UI", 12.0F, 18.0F, 1, hbn::profile::ProfileCategory::UI);

    data[2].frameIndex = 2;
    data[2].absoluteStartMs = 30.0;
    data[2].cpuTotalMs = 10.0F;
    addScope(data[2], "Frame", 0.0F, 10.0F, 0, hbn::profile::ProfileCategory::Frame);
    addScope(data[2], "Audio", 0.0F, 10.0F, 1, hbn::profile::ProfileCategory::Audio);

    const std::array<const hbn::profile::ProfileFrame*, 3> frames{&data[0], &data[1], &data[2]};
    hbn::editor::EditorProfilerModel model;
    model.setFrames(frames.data(), frames.size());

    REQUIRE(model.frames().size() == 3);
    CHECK(model.visibleFrameCount() == 3);
    CHECK_FALSE(model.selectedFrameIndex().has_value());

    model.selectFrame(1);
    REQUIRE(model.selectedFrame() != nullptr);
    CHECK(model.selectedFrameIndex() == 1);
    CHECK(model.selectedFrame()->external.entityCount == 42);

    const auto topByTotal = model.topScopes(8, false);
    REQUIRE(topByTotal.size() == 3);
    CHECK(std::string(topByTotal[0].scope->name) == "Frame");
    CHECK(topByTotal[0].totalMs == doctest::Approx(20.0F));
    CHECK(topByTotal[0].selfMs == doctest::Approx(4.0F));
    CHECK(std::string(topByTotal[1].scope->name) == "Physics");
    CHECK(topByTotal[1].selfMs == doctest::Approx(10.0F));

    const auto topBySelf = model.topScopes(8, true);
    REQUIRE(topBySelf.size() == 3);
    CHECK(std::string(topBySelf[0].scope->name) == "Physics");
    CHECK(topBySelf[0].selfMs == doctest::Approx(10.0F));

    hbn::editor::EditorProfilerFilter filter;
    filter.name = "phys";
    model.setFilter(filter);
    const auto filtered = model.topScopes(8, false);
    REQUIRE(filtered.size() == 1);
    CHECK(std::string(filtered[0].scope->name) == "Physics");

    filter.name.clear();
    filter.category = hbn::profile::ProfileCategory::Physics;
    model.setFilter(filter);
    CHECK(model.topScopes(8, false).size() == 1);

    filter.category.reset();
    filter.minDurationMs = 7.0F;
    model.setFilter(filter);
    const auto minimumFiltered = model.topScopes(8, false);
    REQUIRE(minimumFiltered.size() == 2);
    CHECK(std::string(minimumFiltered[1].scope->name) == "Physics");

    model.setFilter(hbn::editor::EditorProfilerFilter{});
    model.setViewRange(11.0, 29.0);
    CHECK(model.visibleFrameCount() == 1);
    REQUIRE(model.visibleFrames().size() == 1);
    CHECK(model.visibleFrames()[0].frame->frameIndex == 1);

    model.setViewRange(22.0, 29.0);
    CHECK_FALSE(model.topLevelOnly());
    CHECK(model.timelineScopes().size() == 3);

    model.setViewRange(0.0, 300.0);
    CHECK(model.topLevelOnly());
    CHECK(model.timelineScopes().size() == 3);

    model.clearSelection();
    CHECK_FALSE(model.selectedFrameIndex().has_value());
    model.selectFrameAt(15.0);
    CHECK(model.selectedFrameIndex() == 1);
}
