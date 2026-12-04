#include <hbn/editor/editor_timeline_curves.hpp>
#include <hbn/editor/editor_timeline_document.hpp>
#include <hbn/timeline/timeline.hpp>

#include <hbn/platform/platform.hpp>

#include <doctest/doctest.h>

#include <filesystem>
#include <limits>
#include <span>
#include <string>
#include <string_view>
#include <system_error>

#if defined(HBN_EDITOR_HAS_PARCEL_JSON)
#include <parcel/assets/json.hpp>
#endif

namespace {

constexpr std::string_view kRoundtripJson = R"json(
{
  "version": 1,
  "name": "Roundtrip",
  "duration": 2.0,
  "bindings": [
    { "index": 0, "name": "Target", "kind": "gameObject", "vendorBinding": 42 }
  ],
  "tracks": [
    { "index": 0, "kind": "signal", "name": "Signals", "binding": -1, "clips": [], "muted": true }
  ],
  "clips": [],
  "markers": [
    { "index": 0, "track": 0, "time": 0.5, "type": "signal", "signal": "signals/footstep",
      "flags": ["retroactive"] }
  ],
  "editor": { "zoom": 1.5, "showMarkers": true },
  "vendorExtension": { "nested": [1, 2, { "x": "y" }] }
}
)json";

constexpr std::string_view kDanglingJson = R"json(
{
  "version": 1,
  "name": "Dangling",
  "duration": 1.0,
  "bindings": [ { "index": 0, "name": "Target", "kind": "gameObject" } ],
  "tracks": [ { "index": 0, "kind": "animation", "name": "Anim", "binding": 3, "clips": [] } ],
  "clips": [ { "index": 0, "track": 9, "displayName": "Clip", "start": 0.0, "duration": 1.0 } ],
  "markers": []
}
)json";

constexpr std::string_view kDuplicateIndexJson = R"json(
{
  "version": 1,
  "name": "Duplicate",
  "duration": 1.0,
  "bindings": [ { "index": 0, "name": "A" }, { "index": 0, "name": "B" } ],
  "tracks": [ { "index": 0, "kind": "signal", "name": "Signals", "binding": -1, "clips": [] } ],
  "clips": [],
  "markers": []
}
)json";

constexpr std::string_view kClipEditJson = R"json(
{
  "version": 1,
  "name": "ClipEdit",
  "duration": 4.0,
  "bindings": [ { "index": 0, "name": "Actor", "kind": "animation" } ],
  "tracks": [
    { "index": 0, "kind": "animation", "name": "Animation", "binding": 0, "clips": [0] }
  ],
  "clips": [
    {
      "index": 0,
      "track": 0,
      "displayName": "Run",
      "start": 1.0,
      "duration": 2.0,
      "clipIn": 0.5,
      "timeScale": 2.0,
      "asset": { "type": "animationClip", "clip": "animation/run.ab" },
      "vendorClip": 7
    }
  ],
  "markers": []
}
)json";

constexpr std::string_view kAssetSwapJson = R"json(
{
  "version": 1,
  "name": "AssetSwap",
  "duration": 2.0,
  "bindings": [ { "index": 0, "name": "Actor", "kind": "animation" } ],
  "tracks": [ { "index": 0, "kind": "animation", "name": "Anim", "binding": 0,
                "curves": "curves/anim.curves.json", "clips": [0, 1] } ],
  "clips": [
    { "index": 0, "track": 0, "displayName": "A", "start": 0.0, "duration": 1.0,
      "asset": { "type": "animationClip", "clip": "a.ab" } },
    { "index": 1, "track": 0, "displayName": "B", "start": 1.0, "duration": 1.0,
      "asset": { "type": "audioClip", "clip": "b.ogg" } }
  ],
  "markers": []
}
)json";

constexpr std::string_view kInfiniteClipJson = R"json(
{
  "version": 1,
  "name": "Infinite",
  "duration": 4.0,
  "bindings": [ { "index": 0, "name": "Actor", "kind": "animation" } ],
  "tracks": [
    { "index": 0, "kind": "animation", "name": "Anim", "binding": 0, "clips": [],
      "params": { "nestedTimeline": "nested/inner.timeline.json",
        "matchTargetFields": ["positionX", "rotationY"],
        "infiniteClip": { "clip": "clips/idle.ab", "loop": "on",
        "removeStartOffset": false, "applyFootIK": false,
        "offset": { "position": [1.0, 2.0, 3.0], "euler": [0.0, 10.0, 0.0] } } } }
  ],
  "clips": [],
  "markers": []
}
)json";

bool hasIssue(const hbn::editor::TimelineValidationReport& report, const std::string_view code) {
    for (const hbn::editor::TimelineValidationIssue& issue : report.issues) {
        if (issue.code == code) {
            return true;
        }
    }
    return false;
}

} // namespace

#if defined(HBN_EDITOR_HAS_PARCEL_JSON)

TEST_CASE("timeline document preserves unknown fields across a roundtrip") {
    hbn::editor::TimelineDocument document;
    std::string error;
    REQUIRE_MESSAGE(document.loadFromText(kRoundtripJson, &error), error);
    REQUIRE(document.isOpen());
    CHECK(document.path().empty());

    const hbn::editor::TimelineDocumentSummary summary = document.summary();
    CHECK(summary.version == 1);
    CHECK(summary.name == "Roundtrip");
    CHECK(summary.duration == doctest::Approx(2.0));
    CHECK(summary.bindings == 1);
    CHECK(summary.tracks == 1);
    CHECK(summary.clips == 0);
    CHECK(summary.markers == 1);

    const std::string text = document.toText(true);
    REQUIRE_FALSE(text.empty());
    auto parsed = parcel::assets::ParseJson(text);
    REQUIRE(static_cast<bool>(parsed));
    const parcel::assets::JsonValue& root = parsed.Value();
    REQUIRE(root.IsObject());

    const parcel::assets::JsonValue* editor = root.Find("editor");
    REQUIRE(editor != nullptr);
    REQUIRE(editor->IsObject());
    REQUIRE(editor->Find("zoom") != nullptr);
    CHECK(editor->Find("zoom")->number_value == doctest::Approx(1.5));
    REQUIRE(editor->Find("showMarkers") != nullptr);
    CHECK(editor->Find("showMarkers")->bool_value);

    const parcel::assets::JsonValue* vendor = root.Find("vendorExtension");
    REQUIRE(vendor != nullptr);
    REQUIRE(vendor->IsObject());
    const parcel::assets::JsonValue* nested = vendor->Find("nested");
    REQUIRE(nested != nullptr);
    REQUIRE(nested->IsArray());
    REQUIRE(nested->array_value.size() == 3);
    CHECK(nested->array_value[0].number_value == doctest::Approx(1.0));
    CHECK(nested->array_value[2].Find("x")->string_value == "y");

    const parcel::assets::JsonValue* bindings = root.Find("bindings");
    REQUIRE(bindings != nullptr);
    REQUIRE(bindings->array_value.size() == 1);
    REQUIRE(bindings->array_value[0].Find("vendorBinding") != nullptr);
    CHECK(bindings->array_value[0].Find("vendorBinding")->number_value == doctest::Approx(42.0));

    hbn::editor::TimelineValidationReport report;
    CHECK(document.validate(report));
    CHECK(report.errorCount() == 0);
}

TEST_CASE("timeline document failed load keeps the previous document") {
    hbn::editor::TimelineDocument document;
    std::string error;
    REQUIRE(document.createNew("Keep", &error));
    CHECK(document.summary().name == "Keep");

    error.clear();
    CHECK_FALSE(document.loadFromText("{ not json", &error));
    CHECK_FALSE(error.empty());
    CHECK(document.isOpen());
    CHECK(document.summary().name == "Keep");

    error.clear();
    CHECK_FALSE(document.loadFromText("[1, 2, 3]", &error));
    CHECK_FALSE(error.empty());
    CHECK(document.summary().name == "Keep");
}

TEST_CASE("timeline document validation reports dangling references") {
    hbn::editor::TimelineDocument document;
    std::string error;
    REQUIRE(document.loadFromText(kDanglingJson, &error));

    hbn::editor::TimelineValidationReport report;
    CHECK_FALSE(document.validate(report));
    CHECK(report.errorCount() >= 2);
    CHECK(hasIssue(report, "dangling-reference"));
}

TEST_CASE("timeline document validation reports duplicate indices") {
    hbn::editor::TimelineDocument document;
    std::string error;
    REQUIRE(document.loadFromText(kDuplicateIndexJson, &error));

    hbn::editor::TimelineValidationReport report;
    CHECK_FALSE(document.validate(report));
    CHECK(hasIssue(report, "duplicate-index"));
}

TEST_CASE("timeline curve document roundtrips channels keys and undo") {
    const std::filesystem::path root =
        std::filesystem::temp_directory_path() / "hbn_editor_timeline_curves";
    std::error_code fsError;
    std::filesystem::remove_all(root, fsError);
    std::filesystem::create_directories(root, fsError);
    const auto files = hbn::platform::createFileSystem();
    REQUIRE(files);

    hbn::editor::TimelineCurveDocument document;
    std::string error;
    REQUIRE_MESSAGE(document.createNew("Curves", &error), error);
    CHECK(document.duration() == 0.0);
    REQUIRE_MESSAGE(document.setDuration(2.0, &error), error);
    REQUIRE(document.addChannel("Root/Hips", "m_LocalPosition.x", "Hips", "Position X", &error) ==
            0);
    REQUIRE(document.addChannel("Root/Spine", "m_LocalRotation.x", "", "", &error) == 1);
    REQUIRE(document.channels().size() == 2);

    const std::vector<hbn::editor::TimelineCurveKey> keys{{0.0, 0.0, 0.0, 0.0},
                                                          {1.5, 2.0, 0.5, -0.5}};
    REQUIRE_MESSAGE(document.setChannelKeys(0, keys, &error), error);
    CHECK(document.channels()[0].keys == 2);

    std::vector<hbn::editor::TimelineCurveKey> out;
    REQUIRE(document.channelKeys(0, out));
    REQUIRE(out.size() == 2);
    CHECK(out[1].time == 1.5);
    CHECK(out[1].value == 2.0);
    CHECK(out[1].outTangent == -0.5);
    CHECK(document.toText(false).find("m_LocalPosition.x") != std::string::npos);
    CHECK(document.toText(false).find("\"curves\"") != std::string::npos);
    if (hbn::timeline::timelineRuntimeAvailable()) {
        const std::string sidecar = document.toText(false);
        hbn::timeline::TimelineService service;
        std::string sidecarError;
        CHECK_MESSAGE(service.loadTrackCurves(
                          "clips/generated.curves.json",
                          std::span<const std::byte>(
                              reinterpret_cast<const std::byte*>(sidecar.data()), sidecar.size()),
                          &sidecarError),
                      sidecarError);
    }

    const std::filesystem::path target = root / "track.curves.json";
    REQUIRE_MESSAGE(document.saveToFile(target.string(), *files, true, &error), error);
    CHECK_FALSE(std::filesystem::exists(root / "track.curves.json.tmp"));
    hbn::editor::TimelineCurveDocument loaded;
    REQUIRE_MESSAGE(loaded.loadFromFile(target.string(), *files, &error), error);
    REQUIRE(loaded.channels().size() == 2);
    CHECK(loaded.duration() == 2.0);
    REQUIRE(loaded.channelKeys(0, out));
    CHECK(out[1].value == 2.0);

    REQUIRE(document.undo());
    CHECK(document.channels()[0].keys == 0);
    REQUIRE(document.redo());
    CHECK(document.channels()[0].keys == 2);
    REQUIRE(document.removeChannel(0, &error));
    REQUIRE(document.channels().size() == 1);
    CHECK(document.channels()[0].path == "Root/Spine");
    REQUIRE(document.undo());
    CHECK(document.channels().size() == 2);

    CHECK(document.addChannel("", "x", {}, {}, &error) == -1);
    CHECK_FALSE(error.empty());
    CHECK_FALSE(document.setChannelKeys(
        0, std::vector<hbn::editor::TimelineCurveKey>{{1.0, 1.0}, {0.0, 0.0}}, &error));
    CHECK_FALSE(error.empty());
    CHECK_FALSE(document.setChannelKeys(9, keys, &error));
    CHECK_FALSE(error.empty());

    std::filesystem::remove_all(root, fsError);
}

TEST_CASE("timeline curve document validates keys and keeps failed loads transactional") {
    hbn::editor::TimelineCurveDocument document;
    std::string error;
    constexpr std::string_view kBadCurves = R"json(
{
  "version": 1,
  "duration": 1.0,
  "curves": [
    { "path": "", "attribute": "", "keys": [[1.0, 1.0], [0.0, 0.0]] }
  ]
}
)json";
    REQUIRE_MESSAGE(document.loadFromText(kBadCurves, &error), error);
    REQUIRE(document.channels().size() == 1);
    hbn::editor::TimelineValidationReport report;
    CHECK_FALSE(document.validate(report));
    CHECK(hasIssue(report, "invalid-keys"));

    error.clear();
    CHECK_FALSE(document.loadFromText("{ not json", &error));
    CHECK_FALSE(error.empty());
    CHECK(document.isOpen());
    CHECK(document.channels().size() == 1);
}

TEST_CASE("timeline document creates and saves an empty document") {
    const std::filesystem::path root =
        std::filesystem::temp_directory_path() / "hbn_editor_timeline_document";
    std::error_code fsError;
    std::filesystem::remove_all(root, fsError);
    std::filesystem::create_directories(root, fsError);

    const auto files = hbn::platform::createFileSystem();
    REQUIRE(files);

    hbn::editor::TimelineDocument document;
    std::string error;
    REQUIRE(document.createNew("Saved", &error));
    CHECK(document.summary().duration == 0.0);

    const std::filesystem::path target = root / "saved.timeline.json";
    REQUIRE_MESSAGE(document.saveToFile(target.string(), *files, true, &error), error);
    CHECK(std::filesystem::exists(target));
    CHECK_FALSE(std::filesystem::exists(root / "saved.timeline.json.tmp"));

    hbn::editor::TimelineDocument loaded;
    REQUIRE_MESSAGE(loaded.loadFromFile(target.string(), *files, &error), error);
    CHECK(loaded.path() == target.string());
    CHECK(loaded.summary().name == "Saved");
    CHECK(loaded.summary().version == 1);

    std::filesystem::remove_all(root, fsError);
}

TEST_CASE("timeline document edits keep indices and references consistent") {
    hbn::editor::TimelineDocument document;
    std::string error;
    REQUIRE(document.createNew("Edit", &error));
    CHECK_FALSE(document.isDirty());
    CHECK_FALSE(document.canUndo());

    REQUIRE(document.addBinding("Player", "gameObject", &error) == 0);
    REQUIRE(document.addBinding("Camera", "gameObject", &error) == 1);
    REQUIRE(document.addTrack("animation", "Animation", 0, &error) == 0);
    REQUIRE(document.addTrack("signal", "Signals", -1, &error) == 1);
    REQUIRE(document.addClip(0, "Idle", 0.0, 1.0, &error) == 0);
    REQUIRE(document.addClip(0, "Run", 1.0, 1.0, &error) == 1);
    REQUIRE(document.addMarker(1, 0.5, "signal", "signals/footstep", &error) == 0);
    CHECK(document.isDirty());

    const hbn::editor::TimelineDocumentSummary summary = document.summary();
    CHECK(summary.bindings == 2);
    CHECK(summary.tracks == 2);
    CHECK(summary.clips == 2);
    CHECK(summary.markers == 1);

    REQUIRE(document.tracks().size() == 2);
    CHECK(document.tracks()[0].binding == 0);
    REQUIRE(document.tracks()[0].clips.size() == 2);
    CHECK(document.tracks()[0].clips[0] == 0);
    CHECK(document.tracks()[0].clips[1] == 1);

    REQUIRE(document.updateClip(0, "Idle", 3.0, 1.0, &error));
    REQUIRE(document.tracks()[0].clips.size() == 2);
    CHECK(document.tracks()[0].clips[0] == 1);
    CHECK(document.tracks()[0].clips[1] == 0);

    REQUIRE(document.removeBinding(0, &error));
    REQUIRE(document.bindings().size() == 1);
    CHECK(document.bindings()[0].name == "Camera");
    CHECK(document.bindings()[0].index == 0);
    CHECK(document.tracks()[0].binding == -1);

    REQUIRE(document.removeTrack(0, &error));
    REQUIRE(document.tracks().size() == 1);
    CHECK(document.tracks()[0].index == 0);
    CHECK(document.clips().empty());
    REQUIRE(document.markers().size() == 1);
    CHECK(document.markers()[0].track == 0);

    hbn::editor::TimelineValidationReport report;
    CHECK(document.validate(report));

    error.clear();
    CHECK(document.addClip(42, "Missing", 0.0, 1.0, &error) == -1);
    CHECK_FALSE(error.empty());
    CHECK_FALSE(document.updateMarker(7, 0.0, "signal", "x", &error));
    CHECK_FALSE(error.empty());
}

TEST_CASE("timeline document adds animation override subtracks") {
    hbn::editor::TimelineDocument document;
    std::string error;
    REQUIRE(document.createNew("Override", &error));
    REQUIRE(document.addBinding("Player", "gameObject", &error) == 0);
    REQUIRE(document.addTrack("animation", "Base", 0, &error) == 0);
    REQUIRE(document.addTrack("signal", "Signals", -1, &error) == 1);

    const int override = document.addSubTrack(0, "Upper Body", &error);
    REQUIRE_MESSAGE(override == 2, error);
    REQUIRE(document.tracks().size() == 3);
    CHECK(document.tracks()[2].parent == 0);
    CHECK(document.tracks()[2].kind == "animation");
    CHECK(document.tracks()[2].binding == 0);
    CHECK(document.addSubTrack(1, "Invalid", &error) == -1);
    CHECK(document.addSubTrack(2, "Nested", &error) == -1);

    const std::string text = document.toText();
    CHECK(text.find("\"parent\"") != std::string::npos);

    hbn::editor::TimelineDocument reloaded;
    REQUIRE_MESSAGE(reloaded.loadFromText(text, &error), error);
    REQUIRE(reloaded.tracks().size() == 3);
    CHECK(reloaded.tracks()[2].parent == 0);
    CHECK(reloaded.tracks()[2].binding == 0);
}

TEST_CASE("timeline document batch clip edits use a single undo step") {
    hbn::editor::TimelineDocument document;
    std::string error;
    REQUIRE_MESSAGE(document.loadFromText(kClipEditJson, &error), error);
    REQUIRE(document.splitClip(0, 2.0, &error) == 1);

    REQUIRE(document.offsetClips({0, 1}, 0.5, &error));
    REQUIRE(document.clips().size() == 2);
    CHECK(document.clips()[0].start == 1.5);
    CHECK(document.clips()[1].start == 2.5);
    REQUIRE(document.undo());
    CHECK(document.clips()[0].start == 1.0);
    CHECK(document.clips()[1].start == 2.0);

    REQUIRE(document.offsetClips({0, 1}, 0.5, &error));
    REQUIRE(document.removeClips({0, 1}, &error));
    CHECK(document.summary().clips == 0);
    REQUIRE(document.undo());
    REQUIRE(document.clips().size() == 2);
    CHECK(document.clips()[0].start == 1.5);
    CHECK(document.clips()[1].start == 2.5);

    CHECK_FALSE(document.offsetClips({0, 1}, -5.0, &error));
    CHECK_FALSE(error.empty());
    CHECK_FALSE(document.removeClips({9}, &error));
    CHECK_FALSE(error.empty());
    REQUIRE(document.removeClips({}, &error));
    CHECK(document.summary().clips == 2);
}

TEST_CASE("timeline document writes track curves sidecar paths") {
    hbn::editor::TimelineDocument document;
    std::string error;
    REQUIRE_MESSAGE(document.loadFromText(kAssetSwapJson, &error), error);
    REQUIRE(document.tracks().size() == 1);
    CHECK(document.tracks()[0].curves == "curves/anim.curves.json");

    REQUIRE_MESSAGE(document.setTrackCurves(0, "curves/other.curves.json", &error), error);
    CHECK(document.tracks()[0].curves == "curves/other.curves.json");
    REQUIRE(document.undo());
    CHECK(document.tracks()[0].curves == "curves/anim.curves.json");

    REQUIRE_MESSAGE(document.setTrackCurves(0, {}, &error), error);
    CHECK(document.tracks()[0].curves.empty());
    CHECK(document.toText(false).find("\"curves\"") == std::string::npos);
    REQUIRE(document.undo());
    CHECK(document.tracks()[0].curves == "curves/anim.curves.json");

    CHECK_FALSE(document.setTrackCurves(9, "missing.curves.json", &error));
    CHECK_FALSE(error.empty());
}

TEST_CASE("timeline document writes nested timeline paths") {
    hbn::editor::TimelineDocument document;
    std::string error;
    REQUIRE_MESSAGE(document.loadFromText(kInfiniteClipJson, &error), error);
    REQUIRE(document.tracks().size() == 1);
    CHECK(document.tracks()[0].nestedTimeline == "nested/inner.timeline.json");
    CHECK(document.tracks()[0].matchTargetFields == ((1U << 0U) | (1U << 4U)));

    REQUIRE_MESSAGE(document.setTrackMatchTargetFields(0, 0x3FU, &error), error);
    CHECK(document.tracks()[0].matchTargetFields == 0x3FU);
    REQUIRE(document.undo());
    CHECK(document.tracks()[0].matchTargetFields == ((1U << 0U) | (1U << 4U)));
    REQUIRE_MESSAGE(document.setTrackMatchTargetFields(0, 0U, &error), error);
    CHECK(document.tracks()[0].matchTargetFields == 0U);
    CHECK(document.toText(false).find("\"matchTargetFields\"") != std::string::npos);
    REQUIRE(document.undo());
    CHECK_FALSE(document.setTrackMatchTargetFields(0, 0x40U, &error));

    REQUIRE_MESSAGE(document.setTrackNestedTimeline(0, "nested/other.timeline.json", &error),
                    error);
    CHECK(document.tracks()[0].nestedTimeline == "nested/other.timeline.json");
    REQUIRE(document.undo());
    CHECK(document.tracks()[0].nestedTimeline == "nested/inner.timeline.json");

    REQUIRE_MESSAGE(document.setTrackNestedTimeline(0, {}, &error), error);
    CHECK(document.tracks()[0].nestedTimeline.empty());
    CHECK(document.toText(false).find("nestedTimeline") == std::string::npos);
    REQUIRE(document.undo());
    CHECK(document.tracks()[0].nestedTimeline == "nested/inner.timeline.json");

    CHECK_FALSE(document.setTrackNestedTimeline(9, "nested/missing.timeline.json", &error));
    CHECK_FALSE(error.empty());

    std::string legacyJson(kInfiniteClipJson);
    const std::size_t alias = legacyJson.find("\"nestedTimeline\"");
    REQUIRE(alias != std::string::npos);
    legacyJson.replace(alias, std::string("\"nestedTimeline\"").size(), "\"timeline\"");
    hbn::editor::TimelineDocument legacy;
    REQUIRE_MESSAGE(legacy.loadFromText(legacyJson, &error), error);
    CHECK(legacy.tracks()[0].nestedTimeline == "nested/inner.timeline.json");
    REQUIRE_MESSAGE(legacy.setTrackNestedTimeline(0, {}, &error), error);
    CHECK(legacy.tracks()[0].nestedTimeline.empty());
    CHECK(legacy.toText(false).find("\"timeline\"") == std::string::npos);
}

TEST_CASE("timeline document writes infinite clip settings") {
    hbn::editor::TimelineDocument document;
    std::string error;
    REQUIRE_MESSAGE(document.loadFromText(kInfiniteClipJson, &error), error);
    REQUIRE(document.tracks().size() == 1);
    CHECK(document.tracks()[0].hasInfiniteClip);
    CHECK(document.tracks()[0].infiniteClipPath == "clips/idle.ab");
    CHECK(document.tracks()[0].infiniteClipLoop == "on");
    CHECK_FALSE(document.tracks()[0].infiniteRemoveStartOffset);
    CHECK_FALSE(document.tracks()[0].infiniteApplyFootIK);
    CHECK(document.tracks()[0].infiniteClipPosition[1] == 2.0);

    REQUIRE_MESSAGE(document.setTrackInfiniteClip(0, "clips/run.ab", "off", true, true,
                                                  {0.0, 0.5, 1.0}, {0.0, 90.0, 0.0}, &error),
                    error);
    CHECK(document.tracks()[0].infiniteClipPath == "clips/run.ab");
    CHECK(document.tracks()[0].infiniteClipLoop == "off");
    CHECK(document.tracks()[0].infiniteRemoveStartOffset);
    CHECK(document.tracks()[0].infiniteClipEuler[1] == 90.0);
    REQUIRE(document.undo());
    CHECK(document.tracks()[0].infiniteClipPath == "clips/idle.ab");

    REQUIRE_MESSAGE(document.clearTrackInfiniteClip(0, &error), error);
    CHECK_FALSE(document.tracks()[0].hasInfiniteClip);
    CHECK(document.toText(false).find("infiniteClip") == std::string::npos);
    REQUIRE(document.undo());
    CHECK(document.tracks()[0].hasInfiniteClip);

    CHECK_FALSE(document.setTrackInfiniteClip(0, {}, "on", true, true, {}, {}, &error));
    CHECK_FALSE(
        document.setTrackInfiniteClip(0, "clips/run.ab", "bad", true, true, {}, {}, &error));

    hbn::editor::TimelineDocument withClips;
    REQUIRE_MESSAGE(withClips.loadFromText(kAssetSwapJson, &error), error);
    CHECK_FALSE(
        withClips.setTrackInfiniteClip(0, "clips/run.ab", "on", true, true, {}, {}, &error));

    hbn::editor::TimelineDocument signalTrack;
    REQUIRE_MESSAGE(signalTrack.loadFromText(kRoundtripJson, &error), error);
    CHECK_FALSE(
        signalTrack.setTrackInfiniteClip(0, "clips/run.ab", "on", true, true, {}, {}, &error));
}

TEST_CASE("timeline document patches clip playback fields") {
    hbn::editor::TimelineDocument document;
    std::string error;
    REQUIRE_MESSAGE(document.loadFromText(kAssetSwapJson, &error), error);
    REQUIRE_MESSAGE(document.patchClip(0, 0.25, 2.0, 0.5, 0.5, &error), error);
    CHECK(document.clips()[0].start == 0.25);
    CHECK(document.clips()[0].duration == 2.0);
    CHECK(document.clips()[0].clipIn == 0.5);
    CHECK(document.clips()[0].timeScale == 0.5);
    CHECK(document.clips()[0].displayName == "A");
    REQUIRE(document.undo());
    CHECK(document.clips()[0].start == 0.0);
    CHECK(document.clips()[0].clipIn == 0.0);
    CHECK(document.clips()[0].timeScale == 1.0);

    CHECK_FALSE(document.patchClip(0, 0.0, 0.0, 0.0, 1.0, &error));
    CHECK_FALSE(error.empty());
    CHECK_FALSE(document.patchClip(0, 0.0, 1.0, 0.0, 0.0, &error));
    CHECK_FALSE(
        document.patchClip(0, std::numeric_limits<double>::quiet_NaN(), 1.0, 0.0, 1.0, &error));
    CHECK_FALSE(document.patchClip(9, 0.0, 1.0, 0.0, 1.0, &error));
}

TEST_CASE("timeline document writes clip asset sources") {
    hbn::editor::TimelineDocument document;
    std::string error;
    REQUIRE_MESSAGE(document.loadFromText(kAssetSwapJson, &error), error);
    REQUIRE_MESSAGE(document.setClipAssetSource(0, {}, "animation/walk.ab", &error), error);
    CHECK(document.clips()[0].assetType == "animationClip");
    CHECK(document.clips()[0].assetPath == "animation/walk.ab");
    REQUIRE_MESSAGE(document.setClipAssetSource(0, "control", "prefabs/door.prefab", &error),
                    error);
    CHECK(document.clips()[0].assetType == "control");
    CHECK(document.clips()[0].assetPath == "prefabs/door.prefab");
    CHECK(document.toText(false).find("\"prefab\"") != std::string::npos);
    REQUIRE(document.undo());
    CHECK(document.clips()[0].assetType == "animationClip");
    CHECK(document.clips()[0].assetPath == "animation/walk.ab");

    REQUIRE_MESSAGE(document.setClipAssetSource(1, {}, "audio/theme.ogg", &error), error);
    CHECK(document.clips()[1].assetType == "audioClip");
    CHECK(document.clips()[1].assetPath == "audio/theme.ogg");

    CHECK_FALSE(document.setClipAssetSource(0, "missing", "a.ab", &error));
    CHECK_FALSE(document.setClipAssetSource(0, "animationClip", {}, &error));
    CHECK_FALSE(document.setClipAssetSource(9, "animationClip", "a.ab", &error));
}

TEST_CASE("timeline document replaces a clip asset from another clip") {
    hbn::editor::TimelineDocument document;
    std::string error;
    REQUIRE_MESSAGE(document.loadFromText(kAssetSwapJson, &error), error);
    REQUIRE(document.clips().size() == 2);
    CHECK(document.clips()[0].assetType == "animationClip");
    CHECK(document.clips()[0].assetPath == "a.ab");
    CHECK(document.clips()[1].assetPath == "b.ogg");

    REQUIRE_MESSAGE(document.replaceClipAsset(0, 1, &error), error);
    CHECK(document.clips()[0].assetType == "audioClip");
    CHECK(document.clips()[0].displayName == "A");
    CHECK(document.clips()[0].start == 0.0);
    CHECK(document.clips()[0].duration == 1.0);
    REQUIRE(document.undo());
    CHECK(document.clips()[0].assetType == "animationClip");

    CHECK_FALSE(document.replaceClipAsset(0, 9, &error));
    CHECK_FALSE(error.empty());
    CHECK_FALSE(document.replaceClipAsset(9, 0, &error));
    CHECK_FALSE(error.empty());
}

TEST_CASE("timeline document writes track offsets") {
    hbn::editor::TimelineDocument document;
    std::string error;
    REQUIRE_MESSAGE(document.loadFromText(kClipEditJson, &error), error);
    REQUIRE(document.tracks().size() == 1);
    CHECK_FALSE(document.tracks()[0].hasOffset);
    CHECK(document.tracks()[0].offsetPosition[0] == 0.0);

    REQUIRE_MESSAGE(document.setTrackOffset(0, {1.0, 2.0, 3.0}, {10.0, 20.0, 30.0}, &error), error);
    CHECK(document.tracks()[0].hasOffset);
    CHECK(document.tracks()[0].offsetPosition[2] == 3.0);
    CHECK(document.tracks()[0].offsetEuler[1] == 20.0);
    CHECK(document.toText(false).find("euler") != std::string::npos);

    REQUIRE(document.undo());
    CHECK_FALSE(document.tracks()[0].hasOffset);

    CHECK_FALSE(document.setTrackOffset(7, {0.0, 0.0, 0.0}, {0.0, 0.0, 0.0}, &error));
    CHECK_FALSE(error.empty());
    CHECK_FALSE(document.setTrackOffset(0, {std::numeric_limits<double>::quiet_NaN(), 0.0, 0.0},
                                        {0.0, 0.0, 0.0}, &error));
    CHECK_FALSE(error.empty());
}

TEST_CASE("timeline document ripples clips after insert and delete") {
    hbn::editor::TimelineDocument document;
    std::string error;
    REQUIRE_MESSAGE(document.loadFromText(kClipEditJson, &error), error);
    REQUIRE(document.splitClip(0, 2.0, &error) == 1);
    REQUIRE(document.clips().size() == 2);
    CHECK(document.clips()[0].start == 1.0);
    CHECK(document.clips()[1].start == 2.0);

    REQUIRE_MESSAGE(document.insertGap(0, 1.5, 0.5, &error), error);
    CHECK(document.clips()[0].start == 1.0);
    CHECK(document.clips()[1].start == 2.5);
    REQUIRE(document.undo());
    CHECK(document.clips()[0].start == 1.0);
    CHECK(document.clips()[1].start == 2.0);

    REQUIRE_MESSAGE(document.rippleDeleteClip(0, &error), error);
    REQUIRE(document.clips().size() == 1);
    CHECK(document.clips()[0].start == 1.0);
    REQUIRE(document.undo());
    REQUIRE(document.clips().size() == 2);
    CHECK(document.clips()[0].start == 1.0);
    CHECK(document.clips()[1].start == 2.0);

    CHECK_FALSE(document.insertGap(9, 0.0, 1.0, &error));
    CHECK_FALSE(error.empty());
    CHECK_FALSE(document.insertGap(0, -1.0, 1.0, &error));
    CHECK_FALSE(error.empty());
    CHECK_FALSE(document.rippleDeleteClip(9, &error));
    CHECK_FALSE(error.empty());
}

TEST_CASE("timeline document writes blend durations and curves") {
    hbn::editor::TimelineDocument document;
    std::string error;
    REQUIRE_MESSAGE(document.loadFromText(kClipEditJson, &error), error);
    const std::vector<hbn::editor::TimelineCurveKey> blendIn{
        {0.0, 0.0, 0.0, 0.0}, {0.5, 0.8, 0.1, 0.1}, {1.0, 1.0, 0.0, 0.0}};
    const std::vector<hbn::editor::TimelineCurveKey> blendOut{{0.0, 1.0, 0.0, 0.0},
                                                              {1.0, 0.0, 0.0, 0.0}};

    REQUIRE_MESSAGE(document.setClipBlend(0, 0.25, 0.5, blendIn, blendOut, &error), error);
    REQUIRE(document.clips().size() == 1);
    CHECK(document.clips()[0].blendInDuration == 0.25);
    CHECK(document.clips()[0].blendOutDuration == 0.5);
    REQUIRE(document.clips()[0].blendIn.size() == 3);
    CHECK(document.clips()[0].blendIn[1].time == 0.5);
    CHECK(document.clips()[0].blendIn[1].value == 0.8);
    CHECK(document.clips()[0].blendIn[1].inTangent == 0.1);
    REQUIRE(document.clips()[0].blendOut.size() == 2);

    const std::string text = document.toText(false);
    CHECK(text.find("blendIn") != std::string::npos);
    hbn::editor::TimelineDocument reloaded;
    REQUIRE_MESSAGE(reloaded.loadFromText(text, &error), error);
    REQUIRE(reloaded.clips().size() == 1);
    REQUIRE(reloaded.clips()[0].blendIn.size() == 3);
    CHECK(reloaded.clips()[0].blendIn[1].outTangent == 0.1);
    REQUIRE(reloaded.clips()[0].blendOut.size() == 2);

    REQUIRE(document.setClipBlend(0, 0.0, 0.0, {}, {}, &error));
    CHECK(document.clips()[0].blendIn.empty());
    CHECK(document.clips()[0].blendOut.empty());
    REQUIRE(document.undo());
    REQUIRE(document.clips()[0].blendIn.size() == 3);

    const std::string beforeFailures = document.toText(false);
    CHECK_FALSE(document.setClipBlend(0, -1.0, 0.0, {}, {}, &error));
    CHECK_FALSE(error.empty());
    CHECK_FALSE(document.setClipBlend(
        0, 0.0, 0.0, std::vector<hbn::editor::TimelineCurveKey>{{0.0, 0.0}, {0.8, 1.0}}, {},
        &error));
    CHECK_FALSE(document.setClipBlend(
        0, 0.0, 0.0,
        std::vector<hbn::editor::TimelineCurveKey>{{0.0, 0.0}, {0.8, 1.0}, {0.5, 1.0}, {1.0, 1.0}},
        {}, &error));
    CHECK_FALSE(document.setClipBlend(
        0, 0.0, 0.0, std::vector<hbn::editor::TimelineCurveKey>{{0.0, 0.0}, {1.2, 1.0}}, {},
        &error));
    CHECK(document.toText(false) == beforeFailures);
}

TEST_CASE("timeline document writes ease and extrapolation modes") {
    hbn::editor::TimelineDocument document;
    std::string error;
    REQUIRE_MESSAGE(document.loadFromText(kClipEditJson, &error), error);
    CHECK(document.clips()[0].preExtrapolation == "none");
    CHECK(document.clips()[0].postExtrapolation == "none");

    REQUIRE_MESSAGE(document.setClipTiming(0, 0.1, 0.2, "hold", "pingPong", &error), error);
    CHECK(document.clips()[0].easeInDuration == 0.1);
    CHECK(document.clips()[0].easeOutDuration == 0.2);
    CHECK(document.clips()[0].preExtrapolation == "hold");
    CHECK(document.clips()[0].postExtrapolation == "pingPong");
    CHECK(document.toText(false).find("pingPong") != std::string::npos);

    REQUIRE(document.undo());
    CHECK(document.clips()[0].preExtrapolation == "none");
    CHECK(document.clips()[0].easeInDuration == 0.0);

    const std::string beforeFailures = document.toText(false);
    CHECK_FALSE(document.setClipTiming(0, -0.1, 0.0, "none", "none", &error));
    CHECK_FALSE(error.empty());
    CHECK_FALSE(document.setClipTiming(0, 0.0, 0.0, "bounce", "none", &error));
    CHECK_FALSE(error.empty());
    CHECK_FALSE(document.setClipTiming(7, 0.0, 0.0, "none", "none", &error));
    CHECK_FALSE(error.empty());
    CHECK(document.toText(false) == beforeFailures);
}

TEST_CASE("timeline document edits marker type id and flags") {
    hbn::editor::TimelineDocument document;
    std::string error;
    REQUIRE_MESSAGE(document.loadFromText(kClipEditJson, &error), error);
    REQUIRE(document.addMarker(0, 0.5, "signal", "signals/go", &error) == 0);
    REQUIRE(document.markers().size() == 1);
    CHECK(document.markers()[0].typeId.empty());
    CHECK(document.markers()[0].flags == 0);

    REQUIRE(document.setMarkerFields(0, "HBN.Test.Marker", 3, &error));
    CHECK(document.markers()[0].typeId == "HBN.Test.Marker");
    CHECK(document.markers()[0].flags == 3);
    CHECK(document.markers()[0].time == 0.5);
    CHECK(document.markers()[0].signal == "signals/go");
    CHECK(document.toText(false).find("HBN.Test.Marker") != std::string::npos);

    REQUIRE(document.setMarkerFields(0, "HBN.Test.Marker", 3, &error));
    REQUIRE(document.undo());
    CHECK(document.markers()[0].typeId.empty());
    CHECK(document.markers()[0].flags == 0);

    CHECK_FALSE(document.setMarkerFields(0, "X", -1, &error));
    CHECK_FALSE(error.empty());
    CHECK_FALSE(document.setMarkerFields(7, "X", 0, &error));
    CHECK_FALSE(error.empty());
}

TEST_CASE("timeline document toggles track mute without touching other fields") {
    hbn::editor::TimelineDocument document;
    std::string error;
    REQUIRE_MESSAGE(document.loadFromText(kClipEditJson, &error), error);
    REQUIRE(document.tracks().size() == 1);
    CHECK_FALSE(document.tracks()[0].muted);
    CHECK_FALSE(document.canUndo());

    REQUIRE(document.setTrackMuted(0, true, &error));
    CHECK(document.tracks()[0].muted);
    CHECK(document.tracks()[0].name == "Animation");
    CHECK(document.tracks()[0].binding == 0);
    CHECK(document.toText(false).find("\"muted\"") != std::string::npos);

    REQUIRE(document.setTrackMuted(0, true, &error));
    REQUIRE(document.undo());
    CHECK_FALSE(document.tracks()[0].muted);
    CHECK_FALSE(document.canUndo());

    CHECK_FALSE(document.setTrackMuted(9, true, &error));
    CHECK_FALSE(error.empty());
}

TEST_CASE("timeline document split duplicate and trim clips keep media offsets") {
    hbn::editor::TimelineDocument document;
    std::string error;
    REQUIRE_MESSAGE(document.loadFromText(kClipEditJson, &error), error);
    REQUIRE(document.clips().size() == 1);
    CHECK(document.clips()[0].clipIn == 0.5);
    CHECK(document.clips()[0].timeScale == 2.0);
    CHECK(document.summary().frameRate == 60.0);

    const int splitIndex = document.splitClip(0, 2.0, &error);
    REQUIRE_MESSAGE(splitIndex == 1, error);
    REQUIRE(document.clips().size() == 2);
    CHECK(document.clips()[0].start == 1.0);
    CHECK(document.clips()[0].duration == 1.0);
    CHECK(document.clips()[0].clipIn == 0.5);
    CHECK(document.clips()[1].start == 2.0);
    CHECK(document.clips()[1].duration == 1.0);
    CHECK(document.clips()[1].clipIn == 2.5);
    CHECK(document.tracks()[0].clips == std::vector<int>{0, 1});
    CHECK(document.toText(false).find("vendorClip") != std::string::npos);

    const int duplicateIndex = document.duplicateClip(1, &error);
    REQUIRE_MESSAGE(duplicateIndex == 2, error);
    REQUIRE(document.clips().size() == 3);
    CHECK(document.clips()[2].start == 3.0);
    CHECK(document.clips()[2].duration == 1.0);
    CHECK(document.clips()[2].clipIn == 2.5);
    CHECK(document.tracks()[0].clips == std::vector<int>{0, 1, 2});

    REQUIRE_MESSAGE(document.trimClip(0, 1.5, 2.0, &error), error);
    REQUIRE(document.clips().size() == 3);
    CHECK(document.clips()[0].start == 1.5);
    CHECK(document.clips()[0].duration == 0.5);
    CHECK(document.clips()[0].clipIn == 1.5);

    const std::string beforeFailures = document.toText(false);
    error.clear();
    CHECK_FALSE(document.trimClip(0, 0.0, 2.0, &error));
    CHECK_FALSE(error.empty());
    error.clear();
    CHECK_FALSE(document.trimClip(0, 2.0, 2.0, &error));
    CHECK_FALSE(error.empty());
    error.clear();
    CHECK(document.splitClip(0, 1.5, &error) == -1);
    CHECK(document.splitClip(0, 5.0, &error) == -1);
    CHECK(document.toText(false) == beforeFailures);

    REQUIRE(document.undo());
    CHECK(document.clips()[0].start == 1.0);
    REQUIRE(document.undo());
    CHECK(document.summary().clips == 2);
    REQUIRE(document.undo());
    CHECK(document.summary().clips == 1);
    CHECK_FALSE(document.undo());
}

TEST_CASE("timeline document undo and redo restore edits") {
    hbn::editor::TimelineDocument document;
    std::string error;
    REQUIRE_MESSAGE(document.loadFromText(kRoundtripJson, &error), error);
    CHECK_FALSE(document.canUndo());
    CHECK_FALSE(document.canRedo());

    REQUIRE(document.addClip(0, "Wave", 0.25, 0.5, &error) >= 0);
    CHECK(document.summary().clips == 1);
    CHECK(document.canUndo());
    CHECK_FALSE(document.canRedo());

    CHECK(document.undo());
    CHECK(document.summary().clips == 0);
    CHECK(document.summary().markers == 1);
    CHECK(document.canRedo());
    CHECK_FALSE(document.canUndo());

    CHECK(document.redo());
    CHECK(document.summary().clips == 1);
    REQUIRE(document.clips().size() == 1);
    CHECK(document.clips()[0].displayName == "Wave");
    CHECK_FALSE(document.canRedo());

    CHECK(document.undo());
    CHECK(document.canRedo());
    CHECK(document.toText(false).find("vendorExtension") != std::string::npos);
}

TEST_CASE("timeline document edit history is bounded") {
    hbn::editor::TimelineDocument document(2);
    std::string error;
    REQUIRE(document.createNew("Bounded", &error));
    REQUIRE(document.addBinding("A", "gameObject", &error) == 0);
    REQUIRE(document.addBinding("B", "gameObject", &error) == 1);
    REQUIRE(document.addBinding("C", "gameObject", &error) == 2);

    CHECK(document.undo());
    CHECK(document.undo());
    CHECK_FALSE(document.undo());
    CHECK(document.bindings().size() == 1);
}

TEST_CASE("timeline document failed edits leave the document clean") {
    hbn::editor::TimelineDocument document;
    std::string error;
    REQUIRE(document.createNew("Clean", &error));

    CHECK(document.addClip(3, "Missing", 0.0, 1.0, &error) == -1);
    CHECK_FALSE(error.empty());
    CHECK_FALSE(document.isDirty());
    CHECK_FALSE(document.canUndo());

    error.clear();
    CHECK_FALSE(document.setDuration(-1.0, &error));
    CHECK_FALSE(error.empty());
    CHECK_FALSE(document.isDirty());
}

#endif
