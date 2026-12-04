#include <hbn/asset/asset.hpp>
#include <hbn/editor/editor_timeline_document.hpp>
#include <hbn/editor/editor_timeline_preview.hpp>
#include <hbn/timeline/timeline.hpp>
#include <hbn/world/components.hpp>
#include <hbn/world/world.hpp>

#include <doctest/doctest.h>

#include <span>
#include <string>
#include <string_view>

namespace {

constexpr std::string_view kPreviewTimeline = R"json(
{
  "version": 1,
  "name": "Preview",
  "duration": 2.0,
  "bindings": [],
  "tracks": [],
  "clips": [],
  "markers": []
}
)json";

hbn::asset::AssetGuid previewGuid() {
    hbn::asset::AssetGuid guid;
    guid.bytes[0] = 1;
    return guid;
}

} // namespace

TEST_CASE("editor timeline preview clones worlds and reloads changed documents") {
    if (!hbn::timeline::timelineRuntimeAvailable()) {
        return;
    }
    hbn::World source;
    const hbn::PersistentId entity = source.commands().create({}, [&source](const entt::entity id) {
        hbn::LocalTransform transform;
        transform.position = {1.0F, 2.0F, 3.0F};
        source.registry().emplace<hbn::LocalTransform>(id, transform);
    });
    source.commands().flush(source.registry());

    hbn::editor::TimelineDocument document;
    REQUIRE(document.loadFromText(kPreviewTimeline));
    const auto* jsonBytes = reinterpret_cast<const std::byte*>(kPreviewTimeline.data());
    const std::span<const std::byte> json(jsonBytes, kPreviewTimeline.size());

    hbn::editor::EditorTimelinePreview preview;
    std::string error;
    REQUIRE_MESSAGE(preview.start(source, previewGuid(), {}, {}, json, 0.0, &error), error);
    CHECK(preview.initialized());
    const entt::entity clone = preview.world().lookup(entity);
    REQUIRE(preview.world().registry().valid(clone));
    CHECK(preview.world().registry().get<hbn::LocalTransform>(clone).position.x ==
          doctest::Approx(1.0F));

    REQUIRE_MESSAGE(preview.play(&error), error);
    REQUIRE_MESSAGE(preview.step(0.5F, &error), error);
    CHECK(preview.time() == doctest::Approx(0.5));
    REQUIRE_MESSAGE(preview.setTime(1.25, &error), error);
    CHECK(preview.time() == doctest::Approx(1.25));

    hbn::LocalTransform& sourceTransform =
        source.registry().get<hbn::LocalTransform>(source.lookup(entity));
    sourceTransform.position.x = 9.0F;
    CHECK(preview.world().registry().get<hbn::LocalTransform>(clone).position.x ==
          doctest::Approx(1.0F));

    REQUIRE(document.setDuration(4.0, &error));
    REQUIRE_MESSAGE(preview.sync(document, &error), error);
    CHECK(preview.time() == doctest::Approx(1.25));
    CHECK(preview.sync(document, &error));

    preview.stop();
    CHECK_FALSE(preview.initialized());
}
