#include <hbn/editor/editor_timeline_preview.hpp>

#include <hbn/asset/asset.hpp>
#include <hbn/editor/editor_timeline_document.hpp>
#include <hbn/timeline/timeline.hpp>
#include <hbn/timeline/timeline_preview.hpp>
#include <hbn/world/world.hpp>

#include <algorithm>
#include <utility>

namespace hbn::editor {

struct EditorTimelinePreview::Impl {
    timeline::TimelinePreviewSession session;
    std::string timelineJson;
};

EditorTimelinePreview::EditorTimelinePreview() : impl_(std::make_unique<Impl>()) {}

EditorTimelinePreview::~EditorTimelinePreview() { stop(); }

void EditorTimelinePreview::setAssetService(asset::AssetService* assets) noexcept {
    if (impl_ != nullptr) {
        impl_->session.setAssetService(assets);
    }
}

bool EditorTimelinePreview::start(const World& source, const asset::AssetGuid& asset,
                                  std::string sourceRoot, std::vector<PersistentId> bindings,
                                  const std::span<const std::byte> timelineJson,
                                  const double startTime, std::string* error) {
    if (impl_ == nullptr) {
        if (error != nullptr) {
            *error = "timeline preview has been moved from";
        }
        return false;
    }
    timeline::TimelinePreviewConfig config;
    config.sourceRoot = std::move(sourceRoot);
    config.asset = asset;
    config.startTime = startTime;
    config.bindings = std::move(bindings);
    if (!impl_->session.initialize(source, config, timelineJson, error)) {
        return false;
    }
    impl_->timelineJson.assign(reinterpret_cast<const char*>(timelineJson.data()),
                               timelineJson.size());
    return true;
}

bool EditorTimelinePreview::sync(const TimelineDocument& document, std::string* error) {
    if (!initialized() || !document.isOpen()) {
        if (error != nullptr) {
            *error = "timeline preview is not initialized";
        }
        return false;
    }
    std::string json = document.toText(false);
    if (json == impl_->timelineJson) {
        if (error != nullptr) {
            error->clear();
        }
        return true;
    }
    std::vector<std::byte> bytes(json.size());
    std::transform(json.begin(), json.end(), bytes.begin(),
                   [](const char value) { return static_cast<std::byte>(value); });
    if (!impl_->session.reload(bytes, error)) {
        return false;
    }
    impl_->timelineJson = std::move(json);
    return true;
}

bool EditorTimelinePreview::play(std::string* error) {
    return initialized() && impl_->session.play(error);
}

bool EditorTimelinePreview::pause(std::string* error) {
    return initialized() && impl_->session.pause(error);
}

bool EditorTimelinePreview::setTime(const double time, std::string* error) {
    return initialized() && impl_->session.setTime(time, error);
}

bool EditorTimelinePreview::step(const float deltaSeconds, std::string* error) {
    return initialized() && impl_->session.step(deltaSeconds, error);
}

void EditorTimelinePreview::stop() noexcept {
    if (impl_ != nullptr) {
        impl_->session.shutdown();
        impl_->timelineJson.clear();
    }
}

bool EditorTimelinePreview::initialized() const noexcept {
    return impl_ != nullptr && impl_->session.initialized();
}

World& EditorTimelinePreview::world() noexcept { return impl_->session.world(); }

const World& EditorTimelinePreview::world() const noexcept { return impl_->session.world(); }

double EditorTimelinePreview::time() const noexcept {
    return impl_ != nullptr ? impl_->session.time() : 0.0;
}

timeline::TimelinePlaybackState EditorTimelinePreview::state() const noexcept {
    return impl_ != nullptr ? impl_->session.state() : timeline::TimelinePlaybackState::Stopped;
}

const std::vector<timeline::TimelineAudioEvent>&
EditorTimelinePreview::audioEvents() const noexcept {
    static const std::vector<timeline::TimelineAudioEvent> kEmpty;
    return initialized() ? impl_->session.service().audioEvents() : kEmpty;
}

} // namespace hbn::editor
