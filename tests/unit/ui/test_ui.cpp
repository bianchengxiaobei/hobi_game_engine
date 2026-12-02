#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <hbn/render/ui_renderer.hpp>
#include <hbn/ui/ui_service.hpp>
#include <hbn/ui/video_subtitle_overlay.hpp>

#include <filesystem>
#include <string>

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

} // namespace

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