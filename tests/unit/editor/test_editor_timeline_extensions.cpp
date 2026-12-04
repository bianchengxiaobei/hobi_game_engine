#include <hbn/editor/timeline_extensions.hpp>

#include <doctest/doctest.h>

#include <limits>
#include <string>

namespace {

struct InspectorCalls {
    int tracks = 0;
    int clips = 0;
    std::string lastTrackKind;
    std::string lastAssetType;
};

void drawTrackInspector(void* user, const hbn::editor::TimelineTrackInfo& track) {
    auto* calls = static_cast<InspectorCalls*>(user);
    ++calls->tracks;
    calls->lastTrackKind = track.kind;
}

void drawClipInspector(void* user, const hbn::editor::TimelineClipInfo& clip) {
    auto* calls = static_cast<InspectorCalls*>(user);
    ++calls->clips;
    calls->lastAssetType = clip.assetType;
}

} // namespace

TEST_CASE("timeline plugins register track and clip inspectors and lane styles") {
    hbn::editor::EditorTimelineExtensionRegistry registry;
    InspectorCalls calls;
    std::string error;

    CHECK(registry.trackInspectorCount() == 0);
    CHECK(registry.clipInspectorCount() == 0);
    CHECK(registry.laneStyleCount() == 0);

    REQUIRE_MESSAGE(registry.registerTrackInspector("custom", &calls, &drawTrackInspector, &error),
                    error);
    CHECK(registry.trackInspectorCount() == 1);
    const hbn::editor::TimelineTrackInspector* trackInspector =
        registry.findTrackInspector("custom");
    REQUIRE(trackInspector != nullptr);
    CHECK(trackInspector->user == &calls);

    hbn::editor::TimelineTrackInfo track;
    track.kind = "custom";
    trackInspector->draw(trackInspector->user, track);
    CHECK(calls.tracks == 1);
    CHECK(calls.lastTrackKind == "custom");

    CHECK_FALSE(registry.registerTrackInspector("custom", &calls, &drawTrackInspector, &error));
    CHECK_FALSE(error.empty());
    CHECK_FALSE(registry.registerTrackInspector({}, &calls, &drawTrackInspector, &error));
    CHECK_FALSE(registry.registerTrackInspector("other", &calls, nullptr, &error));

    REQUIRE_MESSAGE(
        registry.registerClipInspector("animationClip", &calls, &drawClipInspector, &error), error);
    CHECK(registry.clipInspectorCount() == 1);
    const hbn::editor::TimelineClipInspector* clipInspector =
        registry.findClipInspector("animationClip");
    REQUIRE(clipInspector != nullptr);
    hbn::editor::TimelineClipInfo clip;
    clip.assetType = "animationClip";
    clipInspector->draw(clipInspector->user, clip);
    CHECK(calls.clips == 1);
    CHECK(calls.lastAssetType == "animationClip");
    CHECK_FALSE(
        registry.registerClipInspector("animationClip", &calls, &drawClipInspector, &error));

    hbn::editor::TimelineLaneStyle style;
    style.hasColor = true;
    style.color[0] = 0.25F;
    style.color[1] = 0.5F;
    style.color[2] = 0.75F;
    style.color[3] = 1.0F;
    style.label = "Scripted";
    REQUIRE_MESSAGE(registry.registerLaneStyle("custom", style, &error), error);
    CHECK(registry.laneStyleCount() == 1);
    const hbn::editor::TimelineLaneStyle* found = registry.findLaneStyle("custom");
    REQUIRE(found != nullptr);
    CHECK(found->hasColor);
    CHECK(found->label == "Scripted");
    CHECK(found->color[1] == doctest::Approx(0.5F));
    CHECK_FALSE(registry.registerLaneStyle("custom", style, &error));

    hbn::editor::TimelineLaneStyle invalid;
    invalid.hasColor = true;
    invalid.color[0] = std::numeric_limits<float>::quiet_NaN();
    CHECK_FALSE(registry.registerLaneStyle("invalid", invalid, &error));

    CHECK(registry.unregisterTrackInspector("custom"));
    CHECK(registry.findTrackInspector("custom") == nullptr);
    CHECK(registry.unregisterClipInspector("animationClip"));
    CHECK(registry.unregisterLaneStyle("custom"));
    CHECK_FALSE(registry.unregisterLaneStyle("custom"));

    REQUIRE(registry.registerTrackInspector("custom", &calls, &drawTrackInspector, &error));
    REQUIRE(registry.registerClipInspector("animationClip", &calls, &drawClipInspector, &error));
    REQUIRE(registry.registerLaneStyle("custom", style, &error));
    registry.clear();
    CHECK(registry.trackInspectorCount() == 0);
    CHECK(registry.clipInspectorCount() == 0);
    CHECK(registry.laneStyleCount() == 0);
}
