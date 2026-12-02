#include <hbn/ui/video_subtitle_overlay.hpp>

#include <hbn/ui/ui_service.hpp>

#include <string>
#include <string_view>

namespace hbn::ui {
namespace {

constexpr std::string_view kSubtitleDocument = R"RML(
<rml>
<head>
    <style>
        body {
            width: 100%;
            height: 100%;
            margin: 0;
        }
        #hbn-video-subtitle {
            position: absolute;
            left: 10%;
            right: 10%;
            bottom: 8%;
            padding: 6px 10px;
            border-radius: 4px;
            background-color: rgba(0, 0, 0, 0.55);
            color: #FFFFFF;
            font-family: SegoeUI;
            font-size: 28px;
            font-weight: bold;
            text-align: center;
        }
    </style>
</head>
<body>
    <div id="hbn-video-subtitle"></div>
</body>
</rml>
)RML";

constexpr std::string_view kSubtitleElement = "hbn-video-subtitle";

} // namespace

bool VideoSubtitleOverlay::initialize(UiService& ui, std::string* error) {
    shutdown();
    if (error != nullptr) {
        error->clear();
    }
    if (!ui.initialized()) {
        if (error != nullptr) {
            *error = "ui service is not initialized";
        }
        return false;
    }

    document_ = ui.loadDocumentFromMemory(kSubtitleDocument, "[hbn-video-subtitle]", true, error);
    if (document_ == 0) {
        return false;
    }
    ui_ = &ui;
    visible_ = false;
    ui_->setVisible(document_, false);
    return true;
}

void VideoSubtitleOverlay::shutdown() noexcept {
    if (ui_ != nullptr && document_ != 0) {
        ui_->unloadDocument(document_);
    }
    ui_ = nullptr;
    document_ = 0;
    visible_ = false;
}

bool VideoSubtitleOverlay::initialized() const noexcept { return ui_ != nullptr && document_ != 0; }

bool VideoSubtitleOverlay::visible() const noexcept { return visible_; }

std::string VideoSubtitleOverlay::text() const {
    if (!initialized()) {
        return {};
    }
    return ui_->text(document_, kSubtitleElement);
}

void VideoSubtitleOverlay::setText(std::string_view text) {
    if (!initialized()) {
        return;
    }
    ui_->setText(document_, kSubtitleElement, text);
    setVisible(!text.empty());
}

void VideoSubtitleOverlay::setVisible(bool visible) {
    if (!initialized()) {
        return;
    }
    visible_ = visible;
    ui_->setVisible(document_, visible);
}

} // namespace hbn::ui
