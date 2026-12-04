#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <hbn/core/frame_profiler.hpp>
#include <hbn/render/ui_renderer.hpp>
#include <hbn/ui/ui_service.hpp>
#include <hbn/ui/video_subtitle_overlay.hpp>

#include <RmlUi/Core.h>

#if defined(HBN_UI_TEST_HAS_ASSET)
#include <hbn/asset/asset.hpp>
#endif

#if defined(HBN_UI_TEST_HAS_LANG_PACK)
#include "lang_pack.hpp"
#endif

#if defined(HBN_HAS_PARCEL)
#include <parcel/assets/asset_codec.hpp>
#include <parcel/assets/raw_file_asset.hpp>
#include <parcel/assets/serializers.hpp>
#include <parcel/core/hash.hpp>
#include <parcel/pack/pack.hpp>
#endif

#include <algorithm>
#include <array>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace {

hbn::ui::UiConfig makeConfig() {
    hbn::ui::UiConfig config;
    config.root = HBN_UI_FIXTURE_DIR;
    config.width = 1280;
    config.height = 720;
    if (std::filesystem::exists("C:/Windows/Fonts/segoeui.ttf")) {
        config.font = "C:/Windows/Fonts/segoeui.ttf";
    } else if (std::filesystem::exists("C:/Windows/Fonts/arial.ttf")) {
        config.font = "C:/Windows/Fonts/arial.ttf";
    }
    if (std::filesystem::exists("C:/Windows/Fonts/msyh.ttc")) {
        config.fallbackFont = "C:/Windows/Fonts/msyh.ttc";
    }
    return config;
}

void WriteTextFile(const std::filesystem::path& path, std::string_view text) {
    std::filesystem::create_directories(path.parent_path());
    std::ofstream file(path, std::ios::binary);
    REQUIRE(file);
    file.write(text.data(), static_cast<std::streamsize>(text.size()));
    REQUIRE(file);
}

} // namespace

#if defined(HBN_UI_TEST_HAS_ASSET) && defined(HBN_HAS_PARCEL)
namespace {

std::string ToUtf8(const std::filesystem::path& path) {
    const std::u8string value = path.u8string();
    return std::string(reinterpret_cast<const char*>(value.data()), value.size());
}

parcel::core::AssetGuid GuidFrom(std::string_view name) {
    const parcel::core::Hash256 hash = parcel::core::Sha256("hbn.ui.test:" + std::string(name));
    std::array<std::byte, 16> bytes{};
    for (std::size_t index = 0; index < bytes.size(); ++index) {
        bytes[index] = static_cast<std::byte>(hash.bytes[index]);
    }
    return parcel::core::Guid128::FromBytes(std::span<const std::byte, 16>(bytes));
}

void WriteFile(const std::filesystem::path& path, std::span<const std::byte> data) {
    std::filesystem::create_directories(path.parent_path());
    std::ofstream file(path, std::ios::binary);
    REQUIRE(file);
    file.write(reinterpret_cast<const char*>(data.data()),
               static_cast<std::streamsize>(data.size()));
    REQUIRE(file);
}

struct PackedUiAsset {
    std::filesystem::path root;
    std::string address;
};

PackedUiAsset PackUiDocument(const std::filesystem::path& root, std::string_view packageName,
                             std::string_view guidSeed, std::string_view document) {
    const std::filesystem::path project = root / "project";
    const std::filesystem::path cooked = project / "cooked";
    const std::filesystem::path output = root / "build";
    std::filesystem::create_directories(cooked);

    parcel::assets::TypeRegistry registry;
    REQUIRE(parcel::assets::RegisterStandardAssetSerializers(registry));

    parcel::assets::RawFileAsset raw;
    raw.name = "ui-document";
    raw.data.assign(reinterpret_cast<const std::byte*>(document.data()),
                    reinterpret_cast<const std::byte*>(document.data()) + document.size());
    const auto encoded = parcel::assets::EncodeAssetBytes(raw, registry);
    REQUIRE(encoded);
    const parcel::core::AssetGuid guid = GuidFrom(guidSeed);
    const std::string address = "raw/" + guid.ToHex() + ".prca";
    WriteFile(cooked / "raw" / (guid.ToHex() + ".prca"), encoded.Value());

    parcel::pack::PackConfig packConfig;
    packConfig.project_root = ToUtf8(project);
    packConfig.cooked_root = ToUtf8(cooked);
    packConfig.output_root = ToUtf8(output);
    packConfig.package_name = std::string(packageName);
    packConfig.package_version = "1.0.0";
    packConfig.target = "windows";
    packConfig.jobs = 1;
    parcel::pack::CollectorConfig collector;
    collector.name = "raw";
    collector.type = parcel::pack::CollectorType::Main;
    collector.path = "raw";
    collector.address_rule = parcel::pack::AddressRule::AssetPath;
    collector.bundle = "raw";
    packConfig.collectors.push_back(collector);
    const auto packResult = parcel::pack::RunPack(packConfig);
    if (!packResult) {
        MESSAGE("pack failed: " << packResult.GetError().ToString());
    }
    REQUIRE(packResult);
    return PackedUiAsset{std::filesystem::path(packResult.Value().output_directory), address};
}

#if defined(HBN_UI_TEST_HAS_LANG_PACK)
std::string ReadUiFile(Rml::FileInterface& files, const std::string& path) {
    const Rml::FileHandle handle = files.Open(Rml::String(path));
    REQUIRE(handle != 0);
    REQUIRE(files.Seek(handle, 0, SEEK_END));
    const std::size_t size = files.Tell(handle);
    REQUIRE(files.Seek(handle, 0, SEEK_SET));
    std::string data(size, '\0');
    if (!data.empty()) {
        REQUIRE(files.Read(data.data(), data.size(), handle) == data.size());
    }
    files.Close(handle);
    return data;
}
#endif

} // namespace
#endif

TEST_CASE("ui service binds and updates data model values") {
    hbn::ui::UiService service;
    std::string error;
    REQUIRE(service.initialize(makeConfig(), &error));
    REQUIRE_MESSAGE(service.bindData("title", "Hello", &error), error);

    constexpr std::string_view kDocument = R"(
<rml>
<head>
    <style>body { font-family: SegoeUI; font-size: 18px; }</style>
</head>
<body data-model="hbn">
    <div id="value">{{ title }}</div>
</body>
</rml>)";

    const hbn::ui::UiDocumentHandle document =
        service.loadDocumentFromMemory(kDocument, "data.rml", true, &error);
    REQUIRE_MESSAGE(document != 0, error);
    service.update(1.0 / 60.0);
    CHECK(service.text(document, "value") == "Hello");

    REQUIRE(service.setData("title", "World"));
    service.update(1.0 / 60.0);
    CHECK(service.text(document, "value") == "World");
    CHECK(service.data("title") == "World");
    CHECK_FALSE(service.setData("missing", "value"));
    CHECK_FALSE(service.bindData("late", "value", &error));
    CHECK_FALSE(error.empty());
}

TEST_CASE("ui service update records a profiler scope") {
    using namespace hbn::profile;

    hbn::ui::UiService service;
    std::string error;
    REQUIRE(service.initialize(makeConfig(), &error));

    FrameProfiler profiler;
    FrameProfiler* previous = activeFrameProfiler();
    setActiveFrameProfiler(&profiler);
    struct RestoreProfiler {
        FrameProfiler* previous;
        ~RestoreProfiler() { setActiveFrameProfiler(previous); }
    } restore{previous};

    profiler.beginFrame(5);
    service.update(1.0 / 60.0);
    profiler.endFrame();

    const FrameProfiler::FrameRange frames = profiler.frames();
    REQUIRE(frames.size() == 1);
    const ProfileFrame& frame = frames[0];
    CHECK(frame.frameIndex == 5);
    bool found = false;
    for (std::size_t index = 0; index < frame.scopeCount; ++index) {
        const ProfileScopeSample& scope = frame.scopes[index];
        if (std::string_view(scope.name) == "UiService::update" &&
            scope.category == ProfileCategory::UI) {
            found = true;
            CHECK(scope.depth == 0);
            CHECK_FALSE(scope.incomplete);
        }
    }
    CHECK(found);
}

TEST_CASE("ui transform applies column-major scale and translation") {
    hbn::render::UiTransform transform;
    transform.matrix[0] = 2.0f;
    transform.matrix[5] = 3.0f;
    transform.matrix[12] = 8.0f;
    transform.matrix[13] = 6.0f;

    float x = 4.0f;
    float y = 5.0f;
    transform.apply(x, y);
    CHECK(x == doctest::Approx(16.0f));
    CHECK(y == doctest::Approx(21.0f));
}

TEST_CASE("ui service loads a document and updates localization") {
    hbn::ui::UiService service;
    std::string error;
    REQUIRE(service.initialize(makeConfig(), &error));
    CHECK(service.initialized());
    CHECK(service.width() == 1280);
    CHECK(service.height() == 720);

    const hbn::ui::UiDocumentHandle document = service.loadDocument("panel.rml", true, &error);
    REQUIRE_MESSAGE(document != 0, error);
    service.update(1.0 / 60.0);

    CHECK(service.text(document, "title") == "Fallback title");
    CHECK(service.text(document, "body") == "Fallback body");

    REQUIRE(
        service.loadLocalization(R"({"title":"标题","body":"正文","missing_test":"ok"})", &error));
    CHECK(service.localize("title") == "标题");
    CHECK(service.localize("body") == "正文");
    CHECK(service.localize("not_present") == "not_present");

    CHECK(service.applyLocalization(document));
    CHECK(service.text(document, "title") == "标题");
    CHECK(service.text(document, "body") == "正文");

    const hbn::ui::UiDocumentHandle autoLocalized = service.loadDocument("panel.rml", true, &error);
    REQUIRE_MESSAGE(autoLocalized != 0, error);
    CHECK(service.text(autoLocalized, "title") == service.localize("title"));

    service.setText(document, "body", "runtime text");
    CHECK(service.text(document, "body") == "runtime text");

    service.setDimensions(1920, 1080);
    service.setScale(2.0f);
    service.update(1.0 / 60.0);
    CHECK(service.width() == 1920);
    CHECK(service.height() == 1080);

    service.setDimensions(3840, 2160);
    service.update(1.0 / 60.0);
    CHECK(service.width() == 3840);
    CHECK(service.height() == 2160);
}

TEST_CASE("ui service loads an in-memory document and routes input") {
    hbn::ui::UiService service;
    std::string error;
    REQUIRE(service.initialize(makeConfig(), &error));

    constexpr std::string_view kDocument = R"(
<rml>
<head>
    <style>
        body { font-family: SegoeUI; font-size: 18px; }
        #field { display: block; width: 240px; height: 32px; }
    </style>
</head>
<body>
    <input id="field" type="text" autofocus="autofocus"/>
</body>
</rml>)";

    const hbn::ui::UiDocumentHandle document =
        service.loadDocumentFromMemory(kDocument, "input.rml", true, &error);
    REQUIRE_MESSAGE(document != 0, error);
    service.update(1.0 / 60.0);

    hbn::ui::UiInputEvent move;
    move.type = hbn::ui::UiInputType::Text;
    move.text = U'A';
    CHECK(service.dispatchInput(move));
    CHECK(service.textInputFocused());

    hbn::ui::UiInputEvent pointer;
    pointer.type = hbn::ui::UiInputType::PointerMove;
    pointer.x = 32.0f;
    pointer.y = 32.0f;
    service.dispatchInput(pointer);
    service.update(1.0 / 60.0);
}

TEST_CASE("ui service routes an input frame and reports capture") {
    hbn::ui::UiService service;
    std::string error;
    REQUIRE(service.initialize(makeConfig(), &error));

    constexpr std::string_view kDocument = R"(
<rml>
<head>
    <style>
        body { font-family: SegoeUI; font-size: 18px; }
        #field { display: block; width: 240px; height: 32px; }
    </style>
</head>
<body>
    <input id="field" type="text" autofocus="autofocus"/>
</body>
</rml>)";

    REQUIRE(service.loadDocumentFromMemory(kDocument, "frame.rml", true, &error) != 0);
    service.update(1.0 / 60.0);

    hbn::InputUiFrame frame;
    frame.available = true;
    frame.pointerAvailable = true;
    frame.pointerX = 32.0f;
    frame.pointerY = 32.0f;
    frame.text.push_back(U'A');
    REQUIRE(service.dispatchInputFrame(frame));
    CHECK(service.pointerOverUi());
    CHECK(service.capturesPointer());
    CHECK(service.capturesKeyboard());
    CHECK(service.capturesText());

    frame.pointerAvailable = false;
    frame.text.clear();
    service.dispatchInputFrame(frame);
    CHECK_FALSE(service.pointerOverUi());
}

TEST_CASE("ui service rejects malformed localization") {
    hbn::ui::UiService service;
    std::string error;
    REQUIRE(service.initialize(makeConfig(), &error));

    CHECK_FALSE(service.loadLocalization(R"({"title":})", &error));
    CHECK_FALSE(error.empty());
    CHECK(service.localize("title") == "title");
}

TEST_CASE("ui service delegates clicks to identified descendants") {
    hbn::ui::UiService service;
    std::string error;
    REQUIRE(service.initialize(makeConfig(), &error));

    constexpr std::string_view kDocument = R"(
<rml>
<head>
    <style>
        body { margin: 0; font-family: SegoeUI; font-size: 18px; }
        #container { display: block; width: 200px; height: 80px; }
        #row { display: block; width: 120px; height: 30px; }
        #apply { display: block; width: 120px; height: 30px; }
    </style>
</head>
<body>
    <div id="container"><div id="row">Row</div></div>
    <button id="apply">Apply</button>
</body>
</rml>)";

    const hbn::ui::UiDocumentHandle document =
        service.loadDocumentFromMemory(kDocument, "click.rml", true, &error);
    REQUIRE_MESSAGE(document != 0, error);
    std::string clicked;
    REQUIRE(service.onClickDelegated(document, "container",
                                     [&clicked](std::string id) { clicked = std::move(id); }));
    REQUIRE_FALSE(service.onClickDelegated(document, "missing", [](std::string) {}));
    int staticClicks = 0;
    REQUIRE(service.onClick(document, "apply", [&staticClicks]() { ++staticClicks; }));
    service.update(1.0 / 60.0);
    CHECK(service.elementIdAtPoint(10.0f, 10.0f) == "row");

    hbn::ui::UiInputEvent move;
    move.type = hbn::ui::UiInputType::PointerMove;
    move.x = 10.0f;
    move.y = 10.0f;
    REQUIRE(service.dispatchInput(move));
    hbn::ui::UiInputEvent down = move;
    down.type = hbn::ui::UiInputType::PointerDown;
    REQUIRE(service.dispatchInput(down));
    hbn::ui::UiInputEvent up = move;
    up.type = hbn::ui::UiInputType::PointerUp;
    REQUIRE(service.dispatchInput(up));
    CHECK(clicked == "row");
    CHECK(staticClicks == 0);

    hbn::ui::UiInputEvent applyMove = move;
    applyMove.y = 90.0f;
    REQUIRE(service.dispatchInput(applyMove));
    hbn::ui::UiInputEvent applyDown = applyMove;
    applyDown.type = hbn::ui::UiInputType::PointerDown;
    REQUIRE(service.dispatchInput(applyDown));
    hbn::ui::UiInputEvent applyUp = applyMove;
    applyUp.type = hbn::ui::UiInputType::PointerUp;
    REQUIRE(service.dispatchInput(applyUp));
    CHECK(staticClicks == 1);
}
TEST_CASE("ui service tracks documents and element existence") {
    hbn::ui::UiService service;
    std::string error;
    REQUIRE(service.initialize(makeConfig(), &error));
    CHECK(service.documentCount() == 0);
    CHECK(service.latestDocument() == 0);
    CHECK(service.documentAt(0) == 0);

    constexpr std::string_view kFirst = R"(
<rml><head/><body><div id="first">First</div></body></rml>)";
    constexpr std::string_view kSecond = R"(
<rml><head/><body><input id="field" type="text" value="initial"/></body></rml>)";
    const hbn::ui::UiDocumentHandle first =
        service.loadDocumentFromMemory(kFirst, "first.rml", true, &error);
    const hbn::ui::UiDocumentHandle second =
        service.loadDocumentFromMemory(kSecond, "second.rml", true, &error);
    REQUIRE_MESSAGE(first != 0, error);
    REQUIRE_MESSAGE(second != 0, error);
    REQUIRE(first != second);
    CHECK(service.documentCount() == 2);
    CHECK(service.documentAt(0) == first);
    CHECK(service.documentAt(1) == second);
    CHECK(service.documentAt(2) == 0);
    CHECK(service.latestDocument() == second);
    CHECK(service.findDocument("first.rml") == first);
    CHECK(service.findDocument("second.rml") == second);
    CHECK(service.findDocument("missing.rml") == 0);
    CHECK(service.documentExists(first));
    bool visible = false;
    REQUIRE(service.documentVisible(second, visible));
    CHECK(visible);
    CHECK_FALSE(service.documentVisible(999, visible));
    CHECK(service.elementExists(first, "first"));
    CHECK_FALSE(service.elementExists(first, "field"));
    CHECK(service.elementExists(second, "field"));
    CHECK_FALSE(service.elementExists(second, "missing"));
    CHECK_FALSE(service.elementExists(second, ""));

    std::string changed;
    REQUIRE_FALSE(service.onValueChanged(second, "missing", [](std::string) {}));
    REQUIRE_FALSE(service.onValueChanged(first, "first", [](std::string) {}));
    REQUIRE(service.onValueChanged(second, "field",
                                   [&changed](std::string value) { changed = std::move(value); }));
    auto* context = Rml::GetContext("hbn.ui");
    REQUIRE(context != nullptr);
    REQUIRE(context->GetNumDocuments() == 2);
    auto* field = context->GetDocument(1)->GetElementById("field");
    REQUIRE(field != nullptr);
    REQUIRE(service.setValue(second, "field", "42"));
    Rml::Dictionary parameters;
    REQUIRE(field->DispatchEvent("change", parameters));
    CHECK(changed == "42");
    service.setVisible(second, false);
    REQUIRE(service.documentVisible(second, visible));
    CHECK_FALSE(visible);

    int localeCallbacks = 0;
    service.setOnLocaleChanged([&localeCallbacks] { ++localeCallbacks; });
    REQUIRE(service.reloadDocuments(&error));
    CHECK(localeCallbacks == 1);
    CHECK(service.documentCount() == 2);
    CHECK(service.documentAt(0) == first);
    CHECK(service.documentAt(1) == second);
    CHECK(service.elementExists(second, "field"));

    service.unloadDocument(first);
    CHECK(service.documentCount() == 1);
    CHECK(service.documentAt(0) == second);
    CHECK(service.latestDocument() == second);
    service.unloadDocument(second);
    CHECK(service.documentCount() == 0);
}

TEST_CASE("ui service subscribes and unsubscribes script events") {
    hbn::ui::UiService service;
    std::string error;
    REQUIRE(service.initialize(makeConfig(), &error));

    constexpr std::string_view kDocument = R"(
<rml>
<head><style>body { font-family: SegoeUI; font-size: 18px; }
#container { display: block; width: 200px; height: 80px; }
#apply { display: block; width: 120px; height: 30px; }
#field { display: block; width: 200px; height: 30px; }</style></head>
<body>
    <div id="container"><div id="row">Row</div></div>
    <button id="apply">Apply</button>
    <input id="field" type="text" value="initial"/>
</body>
</rml>)";
    const hbn::ui::UiDocumentHandle document =
        service.loadDocumentFromMemory(kDocument, "events.rml", true, &error);
    REQUIRE_MESSAGE(document != 0, error);
    std::vector<std::pair<std::string, std::string>> events;
    auto record = [&events](std::string id, std::string value) {
        events.emplace_back(std::move(id), std::move(value));
    };
    REQUIRE(service.subscribeEvent(document, "apply", 0, 7, record));
    REQUIRE(service.subscribeEvent(document, "container", 1, 8, record));
    REQUIRE(service.subscribeEvent(document, "field", 2, 9, record));
    REQUIRE_FALSE(service.subscribeEvent(document, "apply", 2, 10, record));
    REQUIRE_FALSE(service.subscribeEvent(document, "missing", 0, 11, record));

    auto* context = Rml::GetContext("hbn.ui");
    REQUIRE(context != nullptr);
    auto* apply = context->GetDocument(0)->GetElementById("apply");
    auto* field = context->GetDocument(0)->GetElementById("field");
    REQUIRE(apply != nullptr);
    REQUIRE(field != nullptr);
    Rml::Dictionary parameters;
    REQUIRE(apply->DispatchEvent("click", parameters));
    REQUIRE(events.size() == 1);
    CHECK(events[0].first == "apply");
    REQUIRE(service.setValue(document, "field", "42"));
    REQUIRE(field->DispatchEvent("change", parameters));
    REQUIRE(events.size() == 2);
    CHECK(events[1].first == "field");
    CHECK(events[1].second == "42");

    REQUIRE(service.unsubscribeEvent(document, 7));
    REQUIRE_FALSE(service.unsubscribeEvent(document, 7));
    REQUIRE(apply->DispatchEvent("click", parameters));
    CHECK(events.size() == 2);
}

TEST_CASE("ui service reads and writes form control values") {
    hbn::ui::UiService service;
    std::string error;
    REQUIRE(service.initialize(makeConfig(), &error));

    constexpr std::string_view kDocument = R"(
<rml>
<head>
    <style>
        body { margin: 0; font-family: SegoeUI; font-size: 18px; }
        #field { display: block; width: 240px; height: 32px; }
    </style>
</head>
<body>
    <input id="field" type="text" value="initial"/>
</body>
</rml>)";

    const hbn::ui::UiDocumentHandle document =
        service.loadDocumentFromMemory(kDocument, "value.rml", true, &error);
    REQUIRE_MESSAGE(document != 0, error);
    service.update(1.0 / 60.0);
    CHECK(service.value(document, "field") == "initial");
    REQUIRE(service.setValue(document, "field", "42"));
    CHECK(service.value(document, "field") == "42");
    CHECK_FALSE(service.setValue(document, "missing", "value"));
    CHECK(service.value(document, "missing").empty());
    CHECK(service.setStyle(document, "field", "width", "300px"));
    CHECK_FALSE(service.setStyle(document, "missing", "width", "10px"));
}

TEST_CASE("ui video subtitle overlay updates and hides empty text") {
    hbn::ui::UiService service;
    std::string error;
    REQUIRE(service.initialize(makeConfig(), &error));

    hbn::ui::VideoSubtitleOverlay overlay;
    REQUIRE_MESSAGE(overlay.initialize(service, &error), error);
    CHECK(overlay.initialized());
    CHECK_FALSE(overlay.visible());

    overlay.setText("Hello");
    service.update(1.0 / 60.0);
    CHECK(overlay.visible());
    CHECK(overlay.text() == "Hello");

    overlay.setText("");
    service.update(1.0 / 60.0);
    CHECK_FALSE(overlay.visible());
    CHECK(overlay.text().empty());

    overlay.setText("Again");
    overlay.setVisible(false);
    CHECK_FALSE(overlay.visible());
    overlay.setVisible(true);
    CHECK(overlay.visible());

    overlay.shutdown();
    CHECK_FALSE(overlay.initialized());
}

TEST_CASE("ui service reloads documents and clears runtime listeners") {
    std::error_code fsError;
    const std::filesystem::path root =
        std::filesystem::temp_directory_path() / "hbn_ui_reload_documents";
    std::filesystem::remove_all(root, fsError);
    std::filesystem::create_directories(root);
    WriteTextFile(root / "panel.rml", R"(<rml>
<head><style>body { margin: 0; font-family: SegoeUI; font-size: 18px; }
#title { display: block; width: 200px; height: 40px; }</style></head>
<body><div id="title">Old title</div></body>
</rml>)");

    hbn::ui::UiConfig config = makeConfig();
    config.root = root.string();
    std::string extraFont;
    const std::array<std::string, 3> candidates{
        "C:/Windows/Fonts/tahoma.ttf", "C:/Windows/Fonts/arial.ttf", "C:/Windows/Fonts/msyh.ttc"};
    for (const std::string& candidate : candidates) {
        if (std::filesystem::exists(candidate) && candidate != config.font &&
            candidate != config.fallbackFont) {
            extraFont = candidate;
            break;
        }
    }
    if (!extraFont.empty()) {
        config.fonts.push_back(extraFont);
    }
    int localeCallbacks = 0;
    config.onLocaleChanged = [&localeCallbacks] { ++localeCallbacks; };
    hbn::ui::UiService service;
    std::string error;
    REQUIRE(service.initialize(config, &error));
    if (!config.font.empty()) {
        CHECK_FALSE(service.loadedFonts().empty());
    }
    if (!extraFont.empty()) {
        const auto loaded = service.loadedFonts();
        CHECK(std::find(loaded.begin(), loaded.end(), extraFont) != loaded.end());
    }

    const hbn::ui::UiDocumentHandle fileDocument = service.loadDocument("panel.rml", true, &error);
    REQUIRE_MESSAGE(fileDocument != 0, error);
    constexpr std::string_view kMemoryDocument = R"(<rml>
<head><style>body { margin: 0; font-family: SegoeUI; font-size: 18px; }
#title { display: block; width: 200px; height: 40px; }</style></head>
<body><div id="title">Memory title</div></body>
</rml>)";
    const hbn::ui::UiDocumentHandle memoryDocument =
        service.loadDocumentFromMemory(kMemoryDocument, "memory.rml", true, &error);
    REQUIRE_MESSAGE(memoryDocument != 0, error);
    service.setVisible(memoryDocument, false);
    service.update(1.0 / 60.0);
    CHECK(service.text(fileDocument, "title") == "Old title");
    CHECK(service.text(memoryDocument, "title") == "Memory title");
    service.setText(memoryDocument, "title", "Runtime override");

    const auto clickTitle = [&service](float x, float y) {
        hbn::ui::UiInputEvent move;
        move.type = hbn::ui::UiInputType::PointerMove;
        move.x = x;
        move.y = y;
        service.dispatchInput(move);
        hbn::ui::UiInputEvent down = move;
        down.type = hbn::ui::UiInputType::PointerDown;
        service.dispatchInput(down);
        hbn::ui::UiInputEvent up = move;
        up.type = hbn::ui::UiInputType::PointerUp;
        service.dispatchInput(up);
    };
    int oldClicks = 0;
    REQUIRE(service.onClick(fileDocument, "title", [&oldClicks] { ++oldClicks; }));
    clickTitle(10.0f, 10.0f);
    CHECK(oldClicks == 1);

    WriteTextFile(root / "panel.rml", R"(<rml>
<head><style>body { margin: 0; font-family: SegoeUI; font-size: 18px; }
#title { display: block; width: 200px; height: 40px; }</style></head>
<body><div id="title">New title</div></body>
</rml>)");
    REQUIRE(service.reloadDocuments(&error));
    service.update(1.0 / 60.0);
    CHECK(localeCallbacks == 1);
    CHECK(service.text(fileDocument, "title") == "New title");
    CHECK(service.text(memoryDocument, "title") == "Memory title");

    clickTitle(10.0f, 10.0f);
    CHECK(oldClicks == 1);
    int newClicks = 0;
    REQUIRE(service.onClick(fileDocument, "title", [&newClicks] { ++newClicks; }));
    clickTitle(10.0f, 10.0f);
    CHECK(newClicks == 1);

    const std::array<std::string, 1> missingFonts{(root / "missing.ttf").string()};
    CHECK_FALSE(service.loadFonts(missingFonts, &error));
    CHECK_FALSE(error.empty());

    service.shutdown();
    std::filesystem::remove_all(root, fsError);
}

#if defined(HBN_UI_TEST_HAS_L10N)
TEST_CASE("ui service attaches localization and refreshes documents") {
    hbn::ui::UiService service;
    std::string error;
    REQUIRE(service.initialize(makeConfig(), &error));

    hbn::l10n::LocalizationService localization;
    REQUIRE(localization.loadCatalog(R"json({
      "default": "en",
      "locales": [
        {"tag": "en", "name": "English"},
        {"tag": "zh-Hans", "name": "简体中文"}
      ]
    })json",
                                     &error));
    REQUIRE(localization.loadTable(
        "en", R"json({"title": "Title", "score": "Score: {0}", "complex": "Complex"})json",
        &error));
    REQUIRE(localization.setLocale("en", &error));
    REQUIRE(service.attachLocalization(localization));

    constexpr std::string_view kDocument = R"(
<rml>
<head>
    <style>body { font-family: SegoeUI; font-size: 18px; }</style>
</head>
<body>
    <div id="title" data-l10n="title">Fallback title</div>
    <div id="score" data-l10n="score">Fallback score</div>
    <div id="complex" data-l10n="complex">Fallback <b>child</b></div>
</body>
</rml>)";

    const hbn::ui::UiDocumentHandle document =
        service.loadDocumentFromMemory(kDocument, "l10n.rml", true, &error);
    REQUIRE_MESSAGE(document != 0, error);
    CHECK(service.text(document, "title") == "Title");
    CHECK(service.text(document, "score") == "Score: {0}");
    const std::string complex = service.text(document, "complex");
    CHECK(complex.find("Fallback") != std::string::npos);
    CHECK(complex.find("complex") == std::string::npos);

    const hbn::l10n::LocaleArgument args[] = {{"", "7"}};
    REQUIRE(service.setLocalizedText(document, "score", "score", args));
    CHECK(service.text(document, "score") == "Score: 7");
    CHECK_FALSE(service.setLocalizedText(document, "missing", "score", args));
    CHECK_FALSE(service.setLocalizedText(document, "score", ""));

    REQUIRE(localization.loadTable(
        "zh-Hans", R"json({"title": "标题", "score": "分数：{0}", "complex": "复杂"})json",
        &error));
    REQUIRE(localization.setLocale("zh-Hans", &error));
    REQUIRE(service.refreshLocalization());
    CHECK(service.text(document, "title") == "标题");
    CHECK(service.text(document, "score") == "分数：{0}");
    REQUIRE(service.setLocalizedText(document, "score", "score", args));
    CHECK(service.text(document, "score") == "分数：7");
    CHECK(service.text(document, "complex").find("Fallback") != std::string::npos);

    service.detachLocalization();
    CHECK(service.refreshLocalization());
    CHECK(service.text(document, "title") == "标题");
    CHECK_FALSE(service.setLocalizedText(document, "score", "score", args));
}
#endif

#if defined(HBN_UI_TEST_HAS_ASSET) && defined(HBN_HAS_PARCEL)
TEST_CASE("ui service reads documents through an attached asset service") {
    std::error_code fsError;
    const std::filesystem::path root =
        std::filesystem::temp_directory_path() / "hbn_ui_asset_file_interface";
    std::filesystem::remove_all(root, fsError);
    std::filesystem::create_directories(root);
    constexpr std::string_view kAssetDocument = R"(<rml>
<head><style>body { font-family: SegoeUI; font-size: 18px; }</style></head>
<body><div id="title">Asset title</div><div id="body">Asset body</div></body>
</rml>)";
    const PackedUiAsset package =
        PackUiDocument(root / "package", "hbn_ui_asset", "ui-asset-document", kAssetDocument);

    hbn::asset::AssetConfig config;
    config.packageName = "hbn_ui_asset";
    config.root = package.root.string();
    config.workerThreads = 1;
    hbn::asset::AssetService assets;
    std::string error;
    REQUIRE(assets.initialize(config, &error));

    hbn::ui::UiService service;
    REQUIRE(service.initialize(makeConfig(), &error));
    REQUIRE(service.attachAssetService(assets));
    const hbn::ui::UiDocumentHandle assetDocument =
        service.loadDocument(package.address, true, &error);
    REQUIRE_MESSAGE(assetDocument != 0, error);
    service.update(1.0 / 60.0);
    CHECK(service.text(assetDocument, "title") == "Asset title");
    CHECK(service.text(assetDocument, "body") == "Asset body");

    const hbn::ui::UiDocumentHandle fileDocument = service.loadDocument("panel.rml", true, &error);
    REQUIRE_MESSAGE(fileDocument != 0, error);
    service.update(1.0 / 60.0);
    CHECK(service.text(fileDocument, "title") == "Fallback title");

    service.detachAssetService();
    CHECK(service.loadDocument(package.address, true, &error) == 0);
    CHECK_FALSE(error.empty());

    service.shutdown();
    assets.shutdown();
    CHECK(assets.leaks());
    std::filesystem::remove_all(root, fsError);
}

TEST_CASE("ui service reloads documents from the active language pack") {
    std::error_code fsError;
    const std::filesystem::path root =
        std::filesystem::temp_directory_path() / "hbn_ui_language_pack_reload";
    std::filesystem::remove_all(root, fsError);
    std::filesystem::create_directories(root);

    constexpr std::string_view kBaseDocument = R"(<rml>
<head><style>body { font-family: SegoeUI; font-size: 18px; }</style></head>
<body><div id="title">Base title</div></body>
</rml>)";
    constexpr std::string_view kLanguageDocument = R"(<rml>
<head><style>body { font-family: SegoeUI; font-size: 18px; }</style></head>
<body><div id="title">Localized title</div></body>
</rml>)";
    const PackedUiAsset base =
        PackUiDocument(root / "base", "hbn_ui_lang_base", "ui-language-document", kBaseDocument);
    const PackedUiAsset language = PackUiDocument(root / "language", "hbn_ui_lang_en",
                                                  "ui-language-document", kLanguageDocument);
    REQUIRE(base.address == language.address);

    hbn::asset::AssetConfig config;
    config.packageName = "hbn_ui_lang_base";
    config.root = base.root.string();
    config.workerThreads = 1;
    hbn::asset::AssetService assets;
    std::string error;
    REQUIRE(assets.initialize(config, &error));

    hbn::ui::UiConfig uiConfig = makeConfig();
    int localeCallbacks = 0;
    uiConfig.onLocaleChanged = [&localeCallbacks] { ++localeCallbacks; };
    hbn::ui::UiService service;
    REQUIRE(service.initialize(uiConfig, &error));
    REQUIRE(service.attachAssetService(assets));
    const hbn::ui::UiDocumentHandle document = service.loadDocument(base.address, true, &error);
    REQUIRE_MESSAGE(document != 0, error);
    service.update(1.0 / 60.0);
    CHECK(service.text(document, "title") == "Base title");

    const hbn::asset::LanguagePackMount mount{"hbn_ui_lang_en", language.root.string(), "en"};
    REQUIRE(assets.mountLanguagePack(mount, &error));
    REQUIRE(assets.setActiveLanguagePack("en"));
    REQUIRE(service.reloadDocuments(&error));
    service.update(1.0 / 60.0);
    CHECK(localeCallbacks == 1);
    CHECK(service.text(document, "title") == "Localized title");

    REQUIRE(assets.setActiveLanguagePack(""));
    REQUIRE(service.reloadDocuments(&error));
    service.update(1.0 / 60.0);
    CHECK(localeCallbacks == 2);
    CHECK(service.text(document, "title") == "Base title");

    service.detachAssetService();
    service.shutdown();
    assets.shutdown();
    CHECK(assets.leaks());
    std::filesystem::remove_all(root, fsError);
}

#if defined(HBN_UI_TEST_HAS_LANG_PACK)
TEST_CASE("ui raw image follows the active language pack") {
    std::error_code fsError;
    const std::filesystem::path root =
        std::filesystem::temp_directory_path() / "hbn_ui_language_pack_image";
    std::filesystem::remove_all(root, fsError);
    std::filesystem::create_directories(root);

    constexpr std::string_view kBaseImage = "base-image-bytes";
    constexpr std::string_view kLocalizedImage = "localized-image-bytes";
    const PackedUiAsset base =
        PackUiDocument(root / "base", "hbn_ui_image_base", "ui-image", kBaseImage);
    WriteTextFile(root / "localized.tga", kLocalizedImage);
    const std::string resources = std::string(R"({"schema":1,"resources":[{"address":")") +
                                  base.address +
                                  R"(","type":"image","sources":{"en":"localized.tga"}}]})";
    WriteTextFile(root / "resources.json", resources);

    hbn::lang_pack::BuildOptions options;
    options.basePackage = base.root;
    options.resourcesFile = root / "resources.json";
    options.outputRoot = root / "languages";
    options.locale = "en";
    options.name = "English";
    options.jobs = 1;
    hbn::lang_pack::BuildReport report;
    std::string error;
    REQUIRE_MESSAGE(hbn::lang_pack::buildLanguagePack(options, report, &error), error);

    hbn::asset::AssetConfig config;
    config.packageName = "hbn_ui_image_base";
    config.root = base.root.string();
    config.workerThreads = 1;
    hbn::asset::AssetService assets;
    REQUIRE(assets.initialize(config, &error));

    hbn::ui::UiConfig uiConfig = makeConfig();
    int localeCallbacks = 0;
    uiConfig.onLocaleChanged = [&localeCallbacks] { ++localeCallbacks; };
    hbn::ui::UiService service;
    REQUIRE(service.initialize(uiConfig, &error));
    REQUIRE(service.attachAssetService(assets));
    Rml::FileInterface* files = Rml::GetFileInterface();
    REQUIRE(files != nullptr);
    CHECK(ReadUiFile(*files, base.address) == kBaseImage);

    const hbn::asset::LanguagePackMount mount{report.packageName, report.assetsRoot.string(), "en"};
    REQUIRE(assets.mountLanguagePack(mount, &error));
    REQUIRE(assets.setActiveLanguagePack("en"));
    REQUIRE(service.reloadDocuments(&error));
    CHECK(localeCallbacks == 1);
    CHECK(ReadUiFile(*files, base.address) == kLocalizedImage);

    REQUIRE(assets.setActiveLanguagePack(""));
    REQUIRE(service.reloadDocuments(&error));
    CHECK(localeCallbacks == 2);
    CHECK(ReadUiFile(*files, base.address) == kBaseImage);

    service.detachAssetService();
    service.shutdown();
    assets.shutdown();
    CHECK(assets.leaks());
    std::filesystem::remove_all(root, fsError);
}
#endif
#endif
