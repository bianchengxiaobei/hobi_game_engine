#include <hbn/animation/authoring.hpp>
#include <hbn/editor/editor_clip_document.hpp>
#include <hbn/editor/editor_timeline_curves.hpp>
#include <hbn/editor/editor_timeline_document.hpp>
#include <hbn/editor/editor_timeline_recording.hpp>
#include <hbn/world/components.hpp>
#include <hbn/world/world.hpp>

#include <doctest/doctest.h>

#include <cmath>
#include <string>
#include <vector>

namespace {

constexpr std::string_view kRecordingTimeline = R"json(
{
  "version": 1,
  "name": "Recording",
  "duration": 2.0,
  "bindings": [
    { "index": 0, "name": "Actor", "kind": "animation" }
  ],
  "tracks": [
    { "index": 0, "kind": "animation", "name": "Animation", "binding": 0, "clips": [] },
    { "index": 1, "kind": "signal", "name": "Signals", "binding": -1, "clips": [] }
  ],
  "clips": [],
  "markers": []
}
)json";

const hbn::editor::TimelineCurveChannelInfo*
findChannel(const hbn::editor::TimelineCurveDocument& curves, const std::string_view path,
            const std::string_view attribute) {
    for (const auto& channel : curves.channels()) {
        if (channel.path == path && channel.attribute == attribute) {
            return &channel;
        }
    }
    return nullptr;
}

} // namespace

TEST_CASE("editor timeline recording validates track state") {
    hbn::editor::TimelineDocument document;
    REQUIRE(document.loadFromText(kRecordingTimeline));
    hbn::editor::TimelineRecordingSession recording;
    std::string error;

    hbn::editor::TimelineRecordingOptions options;
    options.track = 1;
    CHECK_FALSE(recording.start(document, options, &error));
    CHECK(error.find("animation track") != std::string::npos);

    options.track = 9;
    CHECK_FALSE(recording.start(document, options, &error));
    CHECK(error.find("does not exist") != std::string::npos);

    options.track = 0;
    options.recordable = false;
    CHECK_FALSE(recording.start(document, options, &error));
    CHECK(error.find("recordable") != std::string::npos);

    options.recordable = true;
    options.locked = true;
    CHECK_FALSE(recording.start(document, options, &error));
    CHECK(error.find("locked") != std::string::npos);

    options.locked = false;
    options.mix = false;
    CHECK_FALSE(recording.start(document, options, &error));
    CHECK(error.find("mix") != std::string::npos);

    options.mix = true;
    options.frameRate = 0.0;
    CHECK_FALSE(recording.start(document, options, &error));
    CHECK(error.find("frame rate") != std::string::npos);

    options.frameRate = 60.0;
    options.startTime = -1.0;
    CHECK_FALSE(recording.start(document, options, &error));
    CHECK(error.find("start time") != std::string::npos);
    CHECK_FALSE(recording.active());
}

TEST_CASE("editor timeline recording quantizes and deduplicates samples") {
    hbn::editor::TimelineDocument document;
    REQUIRE(document.loadFromText(kRecordingTimeline));
    hbn::editor::TimelineRecordingSession recording;
    hbn::editor::TimelineRecordingOptions options;
    options.track = 0;
    options.startTime = 0.4;
    options.frameRate = 10.0;
    std::string error;
    REQUIRE_MESSAGE(recording.start(document, options, &error), error);

    REQUIRE_MESSAGE(recording.record(0.41, "LocalTransform", "position.x", 1.0, &error), error);
    REQUIRE_MESSAGE(recording.record(0.46, "LocalTransform", "position.x", 2.0, &error), error);
    REQUIRE_MESSAGE(recording.record(0.53, "LocalTransform", "position.x", 3.0, &error), error);
    REQUIRE_MESSAGE(recording.record(0.48, "LocalTransform", "position.z", 4.0, &error), error);
    REQUIRE(recording.channels().size() == 2);

    const auto& x = recording.channels()[0];
    CHECK(x.path == "LocalTransform");
    CHECK(x.attribute == "position.x");
    REQUIRE(x.keys.size() == 2);
    CHECK(x.keys[0].time == doctest::Approx(0.4));
    CHECK(x.keys[0].value == doctest::Approx(1.0));
    CHECK(x.keys[1].time == doctest::Approx(0.5));
    CHECK(x.keys[1].value == doctest::Approx(3.0));
    CHECK(recording.lastTime() == doctest::Approx(0.5));

    CHECK_FALSE(recording.record(0.3, "LocalTransform", "position.x", 5.0, &error));
    CHECK(error.find("start") != std::string::npos);
    CHECK_FALSE(recording.record(0.44, "LocalTransform", "position.x", 5.0, &error));
    CHECK(error.find("monotonic") != std::string::npos);
    CHECK_FALSE(recording.record(0.2, "LocalTransform", "position.x", 5.0, &error));
    CHECK_FALSE(recording.record(0.6, "", "position.x", 5.0, &error));
    CHECK_FALSE(recording.record(0.6, "LocalTransform", "", 5.0, &error));
    CHECK_FALSE(recording.record(std::nan(""), "LocalTransform", "position.x", 5.0, &error));
    CHECK_FALSE(recording.record(0.6, "LocalTransform", "position.x", std::nan(""), &error));
    recording.cancel();
    CHECK_FALSE(recording.active());
}

TEST_CASE("editor timeline recording samples local transforms") {
    hbn::World world;
    const hbn::PersistentId entity = world.commands().create();
    world.flushStructural();
    const entt::entity handle = world.lookup(entity);
    REQUIRE(world.registry().valid(handle));
    auto& transform = world.registry().emplace<hbn::LocalTransform>(handle);
    transform.position = {1.5F, 2.5F, 3.5F};
    transform.rotation = {0.0F, 0.0F, 0.0F, 1.0F};
    transform.scale = {2.0F, 3.0F, 4.0F};

    hbn::editor::TimelineDocument document;
    REQUIRE(document.loadFromText(kRecordingTimeline));
    hbn::editor::TimelineRecordingSession recording;
    hbn::editor::TimelineRecordingOptions options;
    options.track = 0;
    options.frameRate = 60.0;
    std::string error;
    REQUIRE_MESSAGE(recording.start(document, options, &error), error);

    REQUIRE_MESSAGE(hbn::editor::recordLocalTransform(world, entity, 0.25, recording, &error),
                    error);
    REQUIRE(recording.channels().size() == 10);
    hbn::editor::TimelineCurveDocument curves;
    REQUIRE_MESSAGE(curves.createNew("take", &error), error);
    REQUIRE_MESSAGE(recording.finish(curves, &error), error);
    const auto* x = findChannel(curves, "LocalTransform", "position.x");
    REQUIRE(x != nullptr);
    std::vector<hbn::editor::TimelineCurveKey> keys;
    REQUIRE(curves.channelKeys(x->index, keys));
    REQUIRE(keys.size() == 1);
    CHECK(keys[0].time == doctest::Approx(0.25));
    CHECK(keys[0].value == doctest::Approx(1.5));
    const auto* w = findChannel(curves, "LocalTransform", "rotation.w");
    REQUIRE(w != nullptr);
    REQUIRE(curves.channelKeys(w->index, keys));
    CHECK(keys[0].value == doctest::Approx(1.0));

    CHECK_FALSE(hbn::editor::recordLocalTransform(world, hbn::PersistentId::invalid(), 0.3,
                                                  recording, &error));
    CHECK(error.find("does not exist") != std::string::npos);
    world.registry().remove<hbn::LocalTransform>(handle);
    CHECK_FALSE(hbn::editor::recordLocalTransform(world, entity, 0.3, recording, &error));
    CHECK(error.find("LocalTransform") != std::string::npos);
    recording.cancel();
}

TEST_CASE("editor timeline recording controller samples and commits") {
    hbn::editor::TimelineDocument document;
    REQUIRE(document.loadFromText(kRecordingTimeline));
    hbn::editor::TimelineCurveDocument curves;
    REQUIRE_MESSAGE(curves.createNew("take"), "create");
    hbn::editor::TimelineRecordingController controller;
    hbn::editor::TimelineRecordingOptions options;
    options.track = 0;
    options.frameRate = 10.0;
    int samples = 0;
    std::string error;
    REQUIRE_MESSAGE(controller.start(
                        document, options,
                        [&samples](hbn::editor::TimelineRecordingSession& session,
                                   const double time, std::string* sampleError) {
                            ++samples;
                            return session.record(time, "LocalTransform", "position.x", time * 10.0,
                                                  sampleError);
                        },
                        &error),
                    error);
    CHECK(controller.active());
    REQUIRE_MESSAGE(controller.sample(0.0, &error), error);
    REQUIRE_MESSAGE(controller.sample(0.1, &error), error);
    CHECK(samples == 2);
    REQUIRE_MESSAGE(controller.stop(curves, &error), error);
    CHECK_FALSE(controller.active());
    REQUIRE(curves.channels().size() == 1);
    CHECK(curves.duration() == doctest::Approx(0.1));
}

TEST_CASE("editor timeline recording controller keeps failed takes active") {
    hbn::editor::TimelineDocument document;
    REQUIRE(document.loadFromText(kRecordingTimeline));
    hbn::editor::TimelineCurveDocument curves;
    REQUIRE_MESSAGE(curves.createNew("take"), "create");
    hbn::editor::TimelineRecordingController controller;
    hbn::editor::TimelineRecordingOptions options;
    options.track = 0;
    std::string error;

    CHECK_FALSE(controller.start(document, options, {}, &error));
    CHECK(error.find("sampler") != std::string::npos);

    REQUIRE_MESSAGE(
        controller.start(
            document, options,
            [](hbn::editor::TimelineRecordingSession&, double, std::string* sampleError) {
                if (sampleError != nullptr) {
                    *sampleError = "sample failed";
                }
                return false;
            },
            &error),
        error);
    CHECK_FALSE(controller.sample(0.0, &error));
    CHECK(error == "sample failed");
    CHECK(controller.active());
    CHECK_FALSE(controller.stop(curves, &error));
    CHECK(error.find("captured no samples") != std::string::npos);
    CHECK(controller.active());
    controller.cancel();
    CHECK_FALSE(controller.active());
    CHECK(curves.channels().empty());
}

TEST_CASE("editor timeline recording imports curves as one undo step") {
    hbn::editor::TimelineDocument document;
    REQUIRE(document.loadFromText(kRecordingTimeline));
    hbn::editor::TimelineRecordingSession recording;
    hbn::editor::TimelineRecordingOptions options;
    options.track = 0;
    options.frameRate = 10.0;
    std::string error;
    REQUIRE_MESSAGE(recording.start(document, options, &error), error);
    REQUIRE_MESSAGE(recording.record(0.0, "LocalTransform", "position.x", 1.0, &error), error);
    REQUIRE_MESSAGE(recording.record(0.1, "LocalTransform", "position.x", 2.0, &error), error);
    REQUIRE_MESSAGE(recording.record(0.2, "Camera", "fieldOfView", 50.0, &error), error);

    hbn::editor::TimelineCurveDocument unopened;
    CHECK_FALSE(recording.finish(unopened, &error));
    CHECK(recording.active());

    hbn::editor::TimelineCurveDocument openCurves;
    REQUIRE_MESSAGE(openCurves.createNew("take", &error), error);
    CHECK(openCurves.addChannel("LocalTransform", "position.y", "Transform", "Y", &error) >= 0);
    CHECK(error.empty());
    REQUIRE_MESSAGE(recording.finish(openCurves, &error), error);
    CHECK_FALSE(recording.active());
    REQUIRE(openCurves.channels().size() == 3);
    CHECK(openCurves.duration() == doctest::Approx(0.2));
    const auto* x = findChannel(openCurves, "LocalTransform", "position.x");
    REQUIRE(x != nullptr);
    CHECK(x->keys == 2);
    std::vector<hbn::editor::TimelineCurveKey> keys;
    REQUIRE(openCurves.channelKeys(x->index, keys));
    REQUIRE(keys.size() == 2);
    CHECK(keys[0].time == doctest::Approx(0.0));
    CHECK(keys[1].value == doctest::Approx(2.0));

    CHECK(openCurves.undo());
    CHECK(openCurves.channels().size() == 1);
    CHECK_FALSE(recording.finish(openCurves, &error));
    CHECK(recording.active() == false);
}

TEST_CASE("editor timeline curve sidecar paths derive from timeline files") {
    CHECK(hbn::editor::timelineCurveSidecarPath("Assets/hero.timeline.json") ==
          "Assets/hero.curves.json");
    CHECK(hbn::editor::timelineCurveSidecarPath("Assets/hero.json") == "Assets/hero.curves.json");
    CHECK(hbn::editor::timelineCurveSidecarPath("").empty());
    CHECK(hbn::editor::timelineSidecarRelativePath(
              "E:/project/Assets/hero.timeline.json", "E:/project/Assets/hero.curves.json") ==
          "hero.curves.json");
    CHECK(hbn::editor::timelineSidecarRelativePath("E:/project/Assets/hero.timeline.json",
                                                   "clips/hero.curves.json") ==
          "clips/hero.curves.json");
}

TEST_CASE("editor timeline curves export as an animation clip") {
    hbn::editor::TimelineCurveDocument curves;
    std::string error;
    REQUIRE_MESSAGE(curves.createNew("take", &error), error);
    hbn::editor::TimelineCurveImportChannel channel;
    channel.path = "LocalTransform";
    channel.attribute = "position.x";
    channel.keys = {{1.0, 1.5, 0.0, 0.0}, {1.5, 2.5, 0.0, 0.0}};
    REQUIRE_MESSAGE(curves.importChannels({channel}, &error), error);

    hbn::editor::TimelineClipExportOptions options;
    options.startTime = 1.0;
    options.endTime = 2.0;
    std::vector<std::byte> bytes;
    REQUIRE_MESSAGE(hbn::editor::exportCurvesToClip(curves, options, bytes, &error), error);
    REQUIRE_FALSE(bytes.empty());

    hbn::animation::AuthoringClip clip;
    REQUIRE_MESSAGE(hbn::animation::decodeAuthoringClip(bytes, clip, nullptr, &error), error);
    CHECK(clip.length == doctest::Approx(1.0F));
    REQUIRE(clip.properties.size() == 1);
    CHECK(clip.properties[0].path == hbn::fnv1a64("LocalTransform"));
    CHECK(clip.properties[0].attribute == hbn::fnv1a64("position.x"));
    REQUIRE(clip.properties[0].curve.keys.size() == 2);
    CHECK(clip.properties[0].curve.keys[0].time == doctest::Approx(0.0F));
    CHECK(clip.properties[0].curve.keys[0].value == doctest::Approx(1.5F));
    CHECK(clip.properties[0].curve.keys[1].time == doctest::Approx(0.5F));
    CHECK(clip.properties[0].curve.keys[1].value == doctest::Approx(2.5F));

    hbn::editor::ClipDocument clipDocument;
    REQUIRE_MESSAGE(clipDocument.loadFromBytes(bytes, nullptr, &error), error);
    CHECK(clipDocument.summary().properties == 1);
    REQUIRE(clipDocument.clip().properties.size() == 1);
    CHECK(clipDocument.clip().properties[0].path == hbn::fnv1a64("LocalTransform"));
    CHECK(clipDocument.setLength(2.0F, &error));
    std::vector<std::byte> resaved;
    REQUIRE_MESSAGE(clipDocument.toBytes(false, resaved, &error), error);
    CHECK_FALSE(resaved.empty());

    options.startTime = 3.0;
    options.endTime = 4.0;
    CHECK_FALSE(hbn::editor::exportCurvesToClip(curves, options, bytes, &error));
    CHECK(error.find("no keys") != std::string::npos);
    CHECK(bytes.empty());

    options.startTime = 1.0;
    options.endTime = 1.0;
    CHECK_FALSE(hbn::editor::exportCurvesToClip(curves, options, bytes, &error));
    CHECK(error.find("end time") != std::string::npos);
}

TEST_CASE("editor timeline curve import rejects invalid batches") {
    hbn::editor::TimelineCurveDocument curves;
    std::string error;
    REQUIRE_MESSAGE(curves.createNew("take", &error), error);

    hbn::editor::TimelineCurveImportChannel empty;
    CHECK_FALSE(curves.importChannels({empty}, &error));
    CHECK(error.find("path") != std::string::npos);

    hbn::editor::TimelineCurveImportChannel unsorted;
    unsorted.path = "LocalTransform";
    unsorted.attribute = "position.x";
    unsorted.keys = {{0.2, 1.0, 0.0, 0.0}, {0.1, 2.0, 0.0, 0.0}};
    CHECK_FALSE(curves.importChannels({unsorted}, &error));
    CHECK(error.find("sorted") != std::string::npos);

    hbn::editor::TimelineCurveImportChannel invalidValue;
    invalidValue.path = "LocalTransform";
    invalidValue.attribute = "position.x";
    invalidValue.keys = {{0.0, std::nan(""), 0.0, 0.0}};
    CHECK_FALSE(curves.importChannels({invalidValue}, &error));
    CHECK(error.find("finite") != std::string::npos);
    CHECK(curves.channels().empty());
}
