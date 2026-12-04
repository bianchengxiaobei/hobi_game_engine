#include "timeline_editor_window.hpp"

#include <hbn/asset/asset.hpp>
#include <hbn/editor/editor_localization.hpp>
#include <hbn/platform/file_system.hpp>
#include <hbn/scene/components.hpp>
#include <hbn/world/world.hpp>

#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <span>
#include <string>
#include <utility>

namespace hbn::editor {
namespace {

constexpr float kRulerHeight = 24.0F;
constexpr float kRowHeight = 26.0F;
constexpr float kLabelWidth = 150.0F;
constexpr float kMinClipWidth = 6.0F;
constexpr float kTrimHandleWidth = 6.0F;
constexpr double kSnapSeconds = 0.05;
constexpr double kMinTrimDuration = kSnapSeconds;

constexpr ImU32 kCanvasBackground = IM_COL32(24, 26, 30, 255);
constexpr ImU32 kRulerBackground = IM_COL32(38, 41, 48, 255);
constexpr ImU32 kRowEven = IM_COL32(31, 34, 40, 255);
constexpr ImU32 kRowOdd = IM_COL32(27, 30, 35, 255);
constexpr ImU32 kRowSelected = IM_COL32(56, 74, 104, 255);
constexpr ImU32 kGridLine = IM_COL32(70, 76, 88, 160);
constexpr ImU32 kPlayhead = IM_COL32(255, 96, 96, 255);
constexpr ImU32 kMarkerColor = IM_COL32(255, 196, 92, 255);
constexpr ImU32 kMarkerSelected = IM_COL32(255, 238, 160, 255);
constexpr ImU32 kAnimationColor = IM_COL32(82, 142, 224, 255);

asset::AssetGuid previewAssetGuid(const std::string_view path) {
    asset::AssetGuid guid;
    std::uint64_t hash = 1469598103934665603ULL;
    for (const char value : path) {
        hash ^= static_cast<std::uint8_t>(value);
        hash *= 1099511628211ULL;
    }
    std::memcpy(guid.bytes.data(), &hash, sizeof(hash));
    guid.bytes[8] = 1;
    return guid;
}
constexpr ImU32 kAudioColor = IM_COL32(92, 196, 128, 255);
constexpr ImU32 kSignalColor = IM_COL32(230, 150, 80, 255);
constexpr ImU32 kControlColor = IM_COL32(178, 120, 220, 255);
constexpr ImU32 kClipSelected = IM_COL32(255, 220, 120, 255);

double snapTime(const double value) { return std::round(value / kSnapSeconds) * kSnapSeconds; }

bool pointInRect(const ImVec2 point, const ImVec2 min, const ImVec2 max) {
    return point.x >= min.x && point.x <= max.x && point.y >= min.y && point.y <= max.y;
}

ImU32 clipColor(const std::string_view kind, const bool selected,
                const EditorTimelineExtensionRegistry* extensions) {
    if (selected) {
        return kClipSelected;
    }
    if (extensions != nullptr) {
        if (const TimelineLaneStyle* style = extensions->findLaneStyle(kind);
            style != nullptr && style->hasColor) {
            return IM_COL32(static_cast<int>(style->color[0] * 255.0F),
                            static_cast<int>(style->color[1] * 255.0F),
                            static_cast<int>(style->color[2] * 255.0F),
                            static_cast<int>(style->color[3] * 255.0F));
        }
    }
    if (kind == "audio") {
        return kAudioColor;
    }
    if (kind == "signal" || kind == "activation") {
        return kSignalColor;
    }
    if (kind == "control" || kind == "custom") {
        return kControlColor;
    }
    return kAnimationColor;
}

const char* trackKindLabel(const std::string& kind,
                           const EditorTimelineExtensionRegistry* extensions) {
    if (extensions != nullptr) {
        if (const TimelineLaneStyle* style = extensions->findLaneStyle(kind);
            style != nullptr && !style->label.empty()) {
            return style->label.c_str();
        }
    }
    return kind.empty() ? "track" : kind.c_str();
}

std::string resolveSiblingPath(const std::string_view baseFile, const std::string_view relative) {
    if (relative.empty()) {
        return {};
    }
    const bool absolute = relative.front() == '/' || relative.front() == '\\' ||
                          (relative.size() > 1 && relative[1] == ':');
    if (absolute) {
        return std::string(relative);
    }
    const std::size_t slash = baseFile.find_last_of("/\\");
    if (slash == std::string_view::npos) {
        return std::string(relative);
    }
    return std::string(baseFile.substr(0, slash + 1)) + std::string(relative);
}

std::string waveformSidecarPath(std::string_view assetPath) {
    if (assetPath.ends_with(".waveform.json")) {
        return std::string(assetPath);
    }
    const std::size_t slash = assetPath.find_last_of("/\\");
    const std::size_t dot = assetPath.find_last_of('.');
    std::string base(assetPath);
    if (dot != std::string_view::npos && (slash == std::string_view::npos || dot > slash)) {
        base.resize(dot);
    }
    return base + ".waveform.json";
}

constexpr const char* kExtrapolationModes[] = {"none", "hold", "loop", "pingPong", "continue"};
constexpr const char* kInfiniteLoopModes[] = {"off", "on", "useSourceAsset"};

int extrapolationIndex(const std::string& mode) {
    for (int i = 0; i < 5; ++i) {
        if (mode == kExtrapolationModes[i]) {
            return i;
        }
    }
    return 0;
}

} // namespace

void EditorTimelineWindow::setVisible(const bool visible) noexcept {
    visible_ = visible;
    if (!visible_) {
        stopPreview();
        playing_ = false;
    }
}

bool EditorTimelineWindow::visible() const noexcept { return visible_; }

void EditorTimelineWindow::setFileSystem(platform::IFileSystem* files) noexcept { files_ = files; }

void EditorTimelineWindow::setExtensions(EditorTimelineExtensionRegistry* extensions) noexcept {
    extensions_ = extensions;
}

void EditorTimelineWindow::setRecordSampler(TimelineRecordingSampler sampler) {
    recordSampler_ = std::move(sampler);
}

void EditorTimelineWindow::setPreviewSource(std::function<World&()> source,
                                            std::function<asset::AssetService*()> assets,
                                            std::string sourceRoot) {
    stopPreview();
    previewSource_ = std::move(source);
    previewAssets_ = std::move(assets);
    previewSourceRoot_ = std::move(sourceRoot);
}

bool EditorTimelineWindow::previewActive() const noexcept { return preview_.initialized(); }

World* EditorTimelineWindow::previewWorld() noexcept {
    return previewActive() ? &preview_.world() : nullptr;
}

const std::vector<timeline::TimelineAudioEvent>&
EditorTimelineWindow::previewAudioEvents() const noexcept {
    return preview_.audioEvents();
}

void EditorTimelineWindow::stopPreview() noexcept { preview_.stop(); }

std::vector<PersistentId> EditorTimelineWindow::resolvePreviewBindings() const {
    std::vector<PersistentId> result;
    if (previewSource_ == nullptr) {
        return result;
    }
    result.reserve(document_.bindings().size());
    World& source = previewSource_();
    for (const TimelineBindingInfo& binding : document_.bindings()) {
        PersistentId match = PersistentId::invalid();
        if (!binding.name.empty()) {
            for (const entt::entity entity : source.registry().view<const Name>()) {
                const Name* name = source.registry().try_get<Name>(entity);
                if (name != nullptr && name->value == binding.name) {
                    match = source.persistentId(entity);
                    break;
                }
            }
        }
        result.push_back(match);
    }
    return result;
}

bool EditorTimelineWindow::startPreview(std::string* error) {
    const auto fail = [&](std::string message) {
        status_ = message;
        if (error != nullptr) {
            *error = std::move(message);
        }
        return false;
    };
    if (previewSource_ == nullptr) {
        return fail("timeline preview source is unavailable");
    }
    if (!document_.isOpen()) {
        return fail("no timeline document is open");
    }
    std::string json = document_.toText(false);
    const auto* bytes = reinterpret_cast<const std::byte*>(json.data());
    const std::span<const std::byte> jsonBytes(bytes, json.size());
    const std::string sourcePath =
        pathBuffer_[0] != '\0' ? std::string(pathBuffer_.data()) : "editor/timeline";
    preview_.setAssetService(previewAssets_ != nullptr ? previewAssets_() : nullptr);
    std::string message;
    if (!preview_.start(previewSource_(), previewAssetGuid(sourcePath), previewSourceRoot_,
                        resolvePreviewBindings(), jsonBytes, playhead_, &message)) {
        return fail(std::move(message));
    }
    return true;
}

void EditorTimelineWindow::togglePlayback() {
    if (playing_) {
        playing_ = false;
        if (preview_.initialized()) {
            std::string error;
            (void)preview_.pause(&error);
            playhead_ = preview_.time();
        }
        return;
    }
    std::string error;
    if (!playPreview(&error)) {
        status_ = std::move(error);
    }
}

bool EditorTimelineWindow::playPreview(std::string* error) {
    if (playing_) {
        if (error != nullptr) {
            error->clear();
        }
        return true;
    }
    if (previewSource_ != nullptr) {
        if (!preview_.initialized() && !startPreview(error)) {
            return false;
        }
        if (playhead_ >= timelineEnd()) {
            playhead_ = 0.0;
            if (!preview_.setTime(playhead_, error)) {
                return false;
            }
        } else if (!preview_.sync(document_, error)) {
            return false;
        }
        if (!preview_.play(error)) {
            return false;
        }
    }
    playing_ = true;
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

void EditorTimelineWindow::seekPlayhead(const double time) {
    playhead_ = std::clamp(time, 0.0, timelineEnd());
    playing_ = false;
    if (preview_.initialized()) {
        std::string error;
        if (!preview_.sync(document_, &error) || !preview_.setTime(playhead_, &error)) {
            status_ = std::move(error);
        }
    }
}

void EditorTimelineWindow::stepPlayhead(const double amount) { seekPlayhead(playhead_ + amount); }

bool EditorTimelineWindow::startRecording(std::string* error) {
    const auto fail = [&](std::string message) {
        status_ = message;
        if (error != nullptr) {
            *error = std::move(message);
        }
        return false;
    };
    if (recordingController_.active()) {
        return fail("timeline recording is already active");
    }
    if (!document_.isOpen()) {
        return fail("no timeline document is open");
    }
    if (!curveDocument_.isOpen()) {
        return fail("open or create a curves document before recording");
    }
    stopPreview();
    int track = selectedTrack_;
    const auto selected = std::find_if(
        document_.tracks().begin(), document_.tracks().end(),
        [track](const TimelineTrackInfo& candidate) { return candidate.index == track; });
    if (selected == document_.tracks().end() || selected->kind != "animation") {
        const auto animation = std::find_if(
            document_.tracks().begin(), document_.tracks().end(),
            [](const TimelineTrackInfo& candidate) { return candidate.kind == "animation"; });
        if (animation == document_.tracks().end()) {
            return fail("no animation track is available for recording");
        }
        track = animation->index;
    }
    if (playhead_ >= timelineEnd()) {
        playhead_ = 0.0;
    }
    TimelineRecordingOptions options;
    options.track = track;
    options.startTime = playhead_;
    options.frameRate = std::clamp(document_.summary().frameRate, 1.0, 240.0);
    options.locked = isTrackLocked(track);
    std::string message;
    if (!recordingController_.start(document_, options, recordSampler_, &message)) {
        return fail(std::move(message));
    }
    playing_ = true;
    status_ = "Recording on track " + std::to_string(track);
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool EditorTimelineWindow::stopRecording(std::string* error) {
    playing_ = false;
    const int track = recordingController_.session().track();
    std::string message;
    if (!recordingController_.stop(curveDocument_, &message)) {
        status_ = message;
        if (error != nullptr) {
            *error = std::move(message);
        }
        return false;
    }
    syncCurveEditors();
    status_ = "Recording stopped; curves updated";
    bool saved = false;
    if (files_ != nullptr && curvePathBuffer_[0] != '\0') {
        if (!curveDocument_.saveToFile(curvePathBuffer_.data(), *files_, true, &message)) {
            status_ = "Recording stopped; curve save failed: " + message;
            if (error != nullptr) {
                *error = std::move(message);
            }
            return true;
        }
        saved = true;
    }
    if (saved) {
        const auto target = std::find_if(
            document_.tracks().begin(), document_.tracks().end(),
            [track](const TimelineTrackInfo& candidate) { return candidate.index == track; });
        if (target != document_.tracks().end() && target->curves.empty()) {
            const std::string relative =
                timelineSidecarRelativePath(pathBuffer_.data(), curvePathBuffer_.data());
            if (!document_.setTrackCurves(track, relative, &message)) {
                status_ = "Recording stopped; curves saved but track link failed: " + message;
                if (error != nullptr) {
                    *error = std::move(message);
                }
                return true;
            }
            status_ = "Recording stopped; curves saved and linked to the track";
        }
    } else {
        status_ = "Recording stopped; curves updated (save the curves document to persist)";
    }
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

void EditorTimelineWindow::cancelRecording() noexcept {
    playing_ = false;
    recordingController_.cancel();
    status_ = "Recording cancelled";
}

bool EditorTimelineWindow::recording() const noexcept { return recordingController_.active(); }

void EditorTimelineWindow::sampleRecordingFrame() {
    if (!recordingController_.active()) {
        return;
    }
    std::string message;
    if (!recordingController_.sample(playhead_, &message)) {
        recordingController_.cancel();
        playing_ = false;
        status_ = std::move(message);
    }
}

bool EditorTimelineWindow::createNew(std::string name) {
    recordingController_.cancel();
    stopPreview();
    std::string error;
    if (!document_.createNew(std::move(name), &error)) {
        status_ = std::move(error);
        return false;
    }
    status_.clear();
    pathBuffer_.fill('\0');
    clearSelection();
    syncNameBuffer();
    playhead_ = 0.0;
    playing_ = false;
    curveDocument_ = TimelineCurveDocument{};
    waveformDocument_ = TimelineWaveformDocument{};
    waveformPathBuffer_.fill('\0');
    return true;
}

bool EditorTimelineWindow::openFile(const std::string_view path, platform::IFileSystem& files,
                                    std::string* error) {
    recordingController_.cancel();
    stopPreview();
    std::string message;
    if (!document_.loadFromFile(path, files, &message)) {
        status_ = message;
        if (error != nullptr) {
            *error = std::move(message);
        }
        return false;
    }
    status_.clear();
    clearSelection();
    syncNameBuffer();
    playhead_ = 0.0;
    playing_ = false;
    std::snprintf(pathBuffer_.data(), pathBuffer_.size(), "%s", std::string(path).c_str());
    curveDocument_ = TimelineCurveDocument{};
    waveformDocument_ = TimelineWaveformDocument{};
    waveformPathBuffer_.fill('\0');
    selectedCurve_ = -1;
    for (const TimelineTrackInfo& track : document_.tracks()) {
        if (track.curves.empty()) {
            continue;
        }
        const std::string resolved = resolveSiblingPath(path, track.curves);
        std::string curveError;
        if (curveDocument_.loadFromFile(resolved, files, &curveError)) {
            std::snprintf(curvePathBuffer_.data(), curvePathBuffer_.size(), "%s", resolved.c_str());
            status_ = "Loaded track curves: " + track.curves;
        } else {
            status_ = "Track curves: " + curveError;
        }
        break;
    }
    syncCurveEditors();
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool EditorTimelineWindow::saveToFile(const std::string_view path, platform::IFileSystem& files,
                                      std::string* error) {
    std::string message;
    if (!document_.saveToFile(path, files, true, &message)) {
        status_ = message;
        if (error != nullptr) {
            *error = std::move(message);
        }
        return false;
    }
    status_.clear();
    std::snprintf(pathBuffer_.data(), pathBuffer_.size(), "%s", std::string(path).c_str());
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

TimelineDocument& EditorTimelineWindow::document() noexcept { return document_; }

const TimelineDocument& EditorTimelineWindow::document() const noexcept { return document_; }

void EditorTimelineWindow::syncNameBuffer() {
    const std::string name = document_.summary().name;
    std::snprintf(nameBuffer_.data(), nameBuffer_.size(), "%s", name.c_str());
}

void EditorTimelineWindow::selectTrack(const int index) {
    selectedTrack_ = index;
    selectedClip_ = -1;
    selectedMarker_ = -1;
    clipSelection_.clear();
    syncTrackRename();
    syncClipBlendEditors();
    syncInfiniteClipEditor();
    syncMatchTargetEditor();
}

void EditorTimelineWindow::selectClip(const int index) {
    selectedClip_ = index;
    selectedMarker_ = -1;
    clipSelection_.clear();
    clipSelection_.insert(index);
    for (const TimelineClipInfo& clip : document_.clips()) {
        if (clip.index == index) {
            selectedTrack_ = clip.track;
            break;
        }
    }
    syncTrackRename();
    syncClipBlendEditors();
    syncClipPatchEditor();
    autoLoadWaveformForClip(index);
}

void EditorTimelineWindow::selectCurveChannel(const int index) {
    selectedCurve_ = index;
    syncCurveEditors();
}

void EditorTimelineWindow::syncCurveEditors() {
    curveKeysEdit_.clear();
    curvePathEdit_.fill(0);
    curveAttributeEdit_.fill(0);
    curvePathNameEdit_.fill(0);
    curveAttributeNameEdit_.fill(0);
    curveDurationEdit_ = static_cast<float>(curveDocument_.duration());
    if (selectedCurve_ < 0) {
        return;
    }
    for (const TimelineCurveChannelInfo& channel : curveDocument_.channels()) {
        if (channel.index == selectedCurve_) {
            std::snprintf(curvePathEdit_.data(), curvePathEdit_.size(), "%s", channel.path.c_str());
            std::snprintf(curveAttributeEdit_.data(), curveAttributeEdit_.size(), "%s",
                          channel.attribute.c_str());
            std::snprintf(curvePathNameEdit_.data(), curvePathNameEdit_.size(), "%s",
                          channel.pathName.c_str());
            std::snprintf(curveAttributeNameEdit_.data(), curveAttributeNameEdit_.size(), "%s",
                          channel.attributeName.c_str());
            (void)curveDocument_.channelKeys(selectedCurve_, curveKeysEdit_);
            break;
        }
    }
}

void EditorTimelineWindow::syncClipBlendEditors() {
    blendInEdit_.clear();
    blendOutEdit_.clear();
    blendInDurationEdit_ = 0.0F;
    blendOutDurationEdit_ = 0.0F;
    easeInEdit_ = 0.0F;
    easeOutEdit_ = 0.0F;
    preExtrapolationEdit_ = 0;
    postExtrapolationEdit_ = 0;
    if (selectedClip_ < 0) {
        return;
    }
    for (const TimelineClipInfo& clip : document_.clips()) {
        if (clip.index == selectedClip_) {
            blendInDurationEdit_ = static_cast<float>(clip.blendInDuration);
            blendOutDurationEdit_ = static_cast<float>(clip.blendOutDuration);
            easeInEdit_ = static_cast<float>(clip.easeInDuration);
            easeOutEdit_ = static_cast<float>(clip.easeOutDuration);
            preExtrapolationEdit_ = extrapolationIndex(clip.preExtrapolation);
            postExtrapolationEdit_ = extrapolationIndex(clip.postExtrapolation);
            blendInEdit_ = clip.blendIn;
            blendOutEdit_ = clip.blendOut;
            break;
        }
    }
}

void EditorTimelineWindow::toggleClipSelection(const int index) {
    if (clipSelection_.erase(index) > 0) {
        if (selectedClip_ == index) {
            selectedClip_ = clipSelection_.empty() ? -1 : *clipSelection_.begin();
        }
    } else {
        clipSelection_.insert(index);
        selectedClip_ = index;
    }
    if (selectedClip_ >= 0) {
        for (const TimelineClipInfo& clip : document_.clips()) {
            if (clip.index == selectedClip_) {
                selectedTrack_ = clip.track;
                break;
            }
        }
    }
    syncTrackRename();
    syncClipBlendEditors();
}

bool EditorTimelineWindow::isClipSelected(const int index) const {
    return clipSelection_.contains(index);
}

bool EditorTimelineWindow::hasLockedClipSelection() const {
    for (const int index : clipSelection_) {
        if (isClipLocked(index)) {
            return true;
        }
    }
    return false;
}

void EditorTimelineWindow::selectMarker(const int index) {
    selectedMarker_ = index;
    selectedClip_ = -1;
    clipSelection_.clear();
    for (const TimelineMarkerInfo& marker : document_.markers()) {
        if (marker.index == index) {
            selectedTrack_ = marker.track;
            markerEditFlags_ = marker.flags;
            std::snprintf(markerEditTypeId_.data(), markerEditTypeId_.size(), "%s",
                          marker.typeId.c_str());
            break;
        }
    }
    syncTrackRename();
    syncClipBlendEditors();
}

void EditorTimelineWindow::syncTrackRename() {
    if (selectedTrack_ < 0) {
        trackRename_.fill(0);
        return;
    }
    for (const TimelineTrackInfo& track : document_.tracks()) {
        if (track.index == selectedTrack_) {
            std::snprintf(trackRename_.data(), trackRename_.size(), "%s", track.name.c_str());
            for (std::size_t i = 0; i < 3; ++i) {
                trackOffsetPosition_[i] = static_cast<float>(track.offsetPosition[i]);
                trackOffsetEuler_[i] = static_cast<float>(track.offsetEuler[i]);
            }
            return;
        }
    }
    trackRename_.fill(0);
}

bool EditorTimelineWindow::isTrackLocked(const int index) const {
    return lockedTracks_.contains(index);
}

bool EditorTimelineWindow::isClipLocked(const int index) const {
    for (const TimelineClipInfo& clip : document_.clips()) {
        if (clip.index == index) {
            return isTrackLocked(clip.track);
        }
    }
    return false;
}

double EditorTimelineWindow::timelineEnd() const {
    double end = std::max(1.0, document_.summary().duration);
    for (const TimelineClipInfo& clip : document_.clips()) {
        end = std::max(end, clip.start + std::max(0.0, clip.duration));
    }
    for (const TimelineMarkerInfo& marker : document_.markers()) {
        end = std::max(end, marker.time);
    }
    return end;
}

void EditorTimelineWindow::clearSelection() {
    selectedBinding_ = -1;
    selectedTrack_ = -1;
    selectedClip_ = -1;
    selectedMarker_ = -1;
    clipSelection_.clear();
    clipDragActive_ = false;
    clipDragGroup_ = false;
    trimClip_ = -1;
    markerDragActive_ = false;
    syncClipBlendEditors();
}

void EditorTimelineWindow::syncClipPatchEditor() {
    clipStartEdit_ = 0.0F;
    clipDurationEdit_ = 1.0F;
    clipInEdit_ = 0.0F;
    clipTimeScaleEdit_ = 1.0F;
    clipAssetType_.fill(0);
    clipAssetPath_.fill(0);
    for (const TimelineClipInfo& clip : document_.clips()) {
        if (clip.index != selectedClip_) {
            continue;
        }
        clipStartEdit_ = static_cast<float>(clip.start);
        clipDurationEdit_ = static_cast<float>(clip.duration);
        clipInEdit_ = static_cast<float>(clip.clipIn);
        clipTimeScaleEdit_ = static_cast<float>(clip.timeScale);
        std::snprintf(clipAssetType_.data(), clipAssetType_.size(), "%s", clip.assetType.c_str());
        std::snprintf(clipAssetPath_.data(), clipAssetPath_.size(), "%s", clip.assetPath.c_str());
        break;
    }
}

void EditorTimelineWindow::drawClipPatchEditor() {
    if (selectedClip_ < 0) {
        return;
    }
    ImGui::SetNextItemWidth(130.0F);
    ImGui::InputText("##clip_asset_type", clipAssetType_.data(), clipAssetType_.size());
    ImGui::SameLine();
    ImGui::TextUnformatted(tr("Asset Type"));
    ImGui::SameLine();
    ImGui::SetNextItemWidth(260.0F);
    ImGui::InputText("##clip_asset_path", clipAssetPath_.data(), clipAssetPath_.size());
    ImGui::SameLine();
    ImGui::TextUnformatted(tr("Asset Path"));
    ImGui::SameLine();
    if (ImGui::Button(tr("Apply"))) {
        std::string error;
        if (!document_.setClipAssetSource(selectedClip_, clipAssetType_.data(),
                                          clipAssetPath_.data(), &error)) {
            status_ = std::move(error);
        } else {
            syncClipBlendEditors();
            syncClipPatchEditor();
            syncWaveformPath();
            autoLoadWaveformForClip(selectedClip_);
        }
    }
    bool audioTrack = false;
    for (const TimelineClipInfo& clip : document_.clips()) {
        if (clip.index != selectedClip_) {
            continue;
        }
        for (const TimelineTrackInfo& track : document_.tracks()) {
            if (track.index == clip.track) {
                audioTrack = track.kind == "audio";
                break;
            }
        }
        break;
    }
    if (audioTrack) {
        ImGui::SetNextItemWidth(300.0F);
        ImGui::InputText("##waveform_path", waveformPathBuffer_.data(), waveformPathBuffer_.size());
        ImGui::SameLine();
        ImGui::BeginDisabled(files_ == nullptr);
        if (ImGui::Button(tr("Open Waveform"))) {
            std::string error;
            if (!waveformDocument_.loadFromFile(waveformPathBuffer_.data(), *files_, &error)) {
                status_ = std::move(error);
            }
        }
        ImGui::EndDisabled();
    }
    ImGui::SetNextItemWidth(80.0F);
    ImGui::InputFloat("##clip_start", &clipStartEdit_, 0.05F, 0.25F, "%.2f");
    ImGui::SameLine();
    ImGui::TextUnformatted(tr("Start"));
    ImGui::SameLine();
    ImGui::SetNextItemWidth(80.0F);
    ImGui::InputFloat("##clip_duration", &clipDurationEdit_, 0.05F, 0.25F, "%.2f");
    ImGui::SameLine();
    ImGui::TextUnformatted(tr("Duration"));
    ImGui::SameLine();
    ImGui::SetNextItemWidth(80.0F);
    ImGui::InputFloat("##clip_in", &clipInEdit_, 0.05F, 0.25F, "%.2f");
    ImGui::SameLine();
    ImGui::TextUnformatted(tr("Clip In"));
    ImGui::SameLine();
    ImGui::SetNextItemWidth(80.0F);
    ImGui::InputFloat("##clip_time_scale", &clipTimeScaleEdit_, 0.05F, 0.25F, "%.2f");
    ImGui::SameLine();
    ImGui::TextUnformatted(tr("Time Scale"));
    ImGui::SameLine();
    if (ImGui::Button(tr("Apply"))) {
        std::string error;
        if (!document_.patchClip(selectedClip_, clipStartEdit_, clipDurationEdit_, clipInEdit_,
                                 clipTimeScaleEdit_, &error)) {
            status_ = std::move(error);
        } else {
            syncClipBlendEditors();
            syncClipPatchEditor();
        }
    }
}

void EditorTimelineWindow::syncWaveformPath() {
    waveformPathBuffer_.fill('\0');
    for (const TimelineClipInfo& clip : document_.clips()) {
        if (clip.index != selectedClip_ || clip.assetPath.empty()) {
            continue;
        }
        const std::string derived = waveformSidecarPath(clip.assetPath);
        const std::string resolved = resolveSiblingPath(document_.path(), derived);
        std::snprintf(waveformPathBuffer_.data(), waveformPathBuffer_.size(), "%s",
                      resolved.c_str());
        break;
    }
}

void EditorTimelineWindow::autoLoadWaveformForClip(const int clipIndex) {
    waveformDocument_ = TimelineWaveformDocument{};
    const TimelineClipInfo* clip = nullptr;
    for (const TimelineClipInfo& candidate : document_.clips()) {
        if (candidate.index == clipIndex) {
            clip = &candidate;
            break;
        }
    }
    if (clip == nullptr || files_ == nullptr || clip->assetPath.empty()) {
        return;
    }
    bool audioTrack = false;
    for (const TimelineTrackInfo& track : document_.tracks()) {
        if (track.index == clip->track) {
            audioTrack = track.kind == "audio";
            break;
        }
    }
    if (!audioTrack) {
        return;
    }
    syncWaveformPath();
    if (waveformPathBuffer_[0] == '\0') {
        return;
    }
    std::string error;
    (void)waveformDocument_.loadFromFile(waveformPathBuffer_.data(), *files_, &error);
}

void EditorTimelineWindow::syncInfiniteClipEditor() {
    std::snprintf(infiniteClipPath_.data(), infiniteClipPath_.size(), "%s", "clips/idle.ab");
    infiniteClipLoop_ = 2;
    infiniteRemoveStartOffset_ = true;
    infiniteApplyFootIK_ = true;
    infiniteClipPosition_ = {0.0F, 0.0F, 0.0F};
    infiniteClipEuler_ = {0.0F, 0.0F, 0.0F};
    for (const TimelineTrackInfo& track : document_.tracks()) {
        if (track.index != selectedTrack_ || !track.hasInfiniteClip) {
            continue;
        }
        std::snprintf(infiniteClipPath_.data(), infiniteClipPath_.size(), "%s",
                      track.infiniteClipPath.c_str());
        infiniteClipLoop_ = 2;
        for (int i = 0; i < 3; ++i) {
            if (track.infiniteClipLoop == kInfiniteLoopModes[i]) {
                infiniteClipLoop_ = i;
                break;
            }
        }
        infiniteRemoveStartOffset_ = track.infiniteRemoveStartOffset;
        infiniteApplyFootIK_ = track.infiniteApplyFootIK;
        for (int i = 0; i < 3; ++i) {
            infiniteClipPosition_[static_cast<std::size_t>(i)] =
                static_cast<float>(track.infiniteClipPosition[static_cast<std::size_t>(i)]);
            infiniteClipEuler_[static_cast<std::size_t>(i)] =
                static_cast<float>(track.infiniteClipEuler[static_cast<std::size_t>(i)]);
        }
        break;
    }
}

void EditorTimelineWindow::drawInfiniteClipEditor(const int trackIndex) {
    const TimelineTrackInfo* track = nullptr;
    for (const TimelineTrackInfo& candidate : document_.tracks()) {
        if (candidate.index == trackIndex) {
            track = &candidate;
            break;
        }
    }
    if (track == nullptr || track->kind != "animation") {
        return;
    }
    ImGui::Separator();
    ImGui::TextUnformatted(tr("Infinite Clip"));
    if (!track->clips.empty()) {
        ImGui::TextUnformatted(tr("Requires a track with no clips."));
    }
    ImGui::SetNextItemWidth(220.0F);
    ImGui::InputText("##infinite_clip_path", infiniteClipPath_.data(), infiniteClipPath_.size());
    ImGui::SetNextItemWidth(140.0F);
    ImGui::Combo("##infinite_clip_loop", &infiniteClipLoop_, kInfiniteLoopModes, 3);
    ImGui::Checkbox(tr("Remove Start Offset"), &infiniteRemoveStartOffset_);
    ImGui::Checkbox(tr("Apply Foot IK"), &infiniteApplyFootIK_);
    ImGui::TextUnformatted(tr("Position"));
    for (int i = 0; i < 3; ++i) {
        ImGui::SameLine();
        ImGui::SetNextItemWidth(58.0F);
        const char* label = i == 0 ? "x##infinite_position"
                                   : (i == 1 ? "y##infinite_position" : "z##infinite_position");
        ImGui::InputFloat(label, &infiniteClipPosition_[static_cast<std::size_t>(i)], 0.1F, 1.0F,
                          "%.2f");
    }
    ImGui::TextUnformatted(tr("Euler"));
    for (int i = 0; i < 3; ++i) {
        ImGui::SameLine();
        ImGui::SetNextItemWidth(58.0F);
        const char* label =
            i == 0 ? "x##infinite_euler" : (i == 1 ? "y##infinite_euler" : "z##infinite_euler");
        ImGui::InputFloat(label, &infiniteClipEuler_[static_cast<std::size_t>(i)], 0.1F, 1.0F,
                          "%.2f");
    }
    ImGui::BeginDisabled(!track->clips.empty());
    if (ImGui::Button(tr("Apply"))) {
        std::string error;
        const std::array<double, 3> position{infiniteClipPosition_[0], infiniteClipPosition_[1],
                                             infiniteClipPosition_[2]};
        const std::array<double, 3> euler{infiniteClipEuler_[0], infiniteClipEuler_[1],
                                          infiniteClipEuler_[2]};
        if (!document_.setTrackInfiniteClip(
                trackIndex, infiniteClipPath_.data(), kInfiniteLoopModes[infiniteClipLoop_],
                infiniteRemoveStartOffset_, infiniteApplyFootIK_, position, euler, &error)) {
            status_ = std::move(error);
        }
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::BeginDisabled(!track->hasInfiniteClip);
    if (ImGui::Button(tr("Clear"))) {
        std::string error;
        if (!document_.clearTrackInfiniteClip(trackIndex, &error)) {
            status_ = std::move(error);
        }
    }
    ImGui::EndDisabled();
}

void EditorTimelineWindow::drawNestedTimelineEditor(const int trackIndex) {
    const TimelineTrackInfo* track = nullptr;
    for (const TimelineTrackInfo& candidate : document_.tracks()) {
        if (candidate.index == trackIndex) {
            track = &candidate;
            break;
        }
    }
    if (track == nullptr || track->nestedTimeline.empty()) {
        return;
    }
    ImGui::Separator();
    ImGui::TextUnformatted(tr("Nested Timeline"));
    ImGui::SameLine();
    ImGui::TextUnformatted(track->nestedTimeline.c_str());
    ImGui::SameLine();
    ImGui::BeginDisabled(files_ == nullptr);
    if (ImGui::Button(tr("Open Nested"))) {
        const std::string nested = track->nestedTimeline;
        const std::string base =
            document_.path().empty() ? std::string(pathBuffer_.data()) : document_.path();
        const std::string resolved = resolveSiblingPath(base, nested);
        if (resolved == document_.path()) {
            status_ = "Nested timeline is already open";
        } else {
            std::string error;
            if (!openFile(resolved, *files_, &error)) {
                status_ = std::move(error);
            } else {
                status_ = "Opened nested timeline: " + nested;
            }
        }
    }
    ImGui::EndDisabled();
}

void EditorTimelineWindow::syncMatchTargetEditor() {
    matchTargetFieldsEdit_.fill(true);
    for (const TimelineTrackInfo& track : document_.tracks()) {
        if (track.index != selectedTrack_) {
            continue;
        }
        for (std::size_t i = 0; i < matchTargetFieldsEdit_.size(); ++i) {
            matchTargetFieldsEdit_[i] = (track.matchTargetFields & (1U << i)) != 0U;
        }
        break;
    }
}

void EditorTimelineWindow::drawMatchTargetEditor(const int trackIndex) {
    const TimelineTrackInfo* track = nullptr;
    for (const TimelineTrackInfo& candidate : document_.tracks()) {
        if (candidate.index == trackIndex) {
            track = &candidate;
            break;
        }
    }
    if (track == nullptr || track->kind != "animation") {
        return;
    }
    ImGui::Separator();
    ImGui::TextUnformatted(tr("Match Target Fields"));
    constexpr const char* kLabels[] = {"X", "Y", "Z", "RX", "RY", "RZ"};
    for (std::size_t i = 0; i < matchTargetFieldsEdit_.size(); ++i) {
        if (i > 0) {
            ImGui::SameLine();
        }
        ImGui::PushID(static_cast<int>(i));
        ImGui::Checkbox(kLabels[i], &matchTargetFieldsEdit_[i]);
        ImGui::PopID();
    }
    if (ImGui::Button(tr("Apply"))) {
        std::uint32_t mask = 0;
        for (std::size_t i = 0; i < matchTargetFieldsEdit_.size(); ++i) {
            if (matchTargetFieldsEdit_[i]) {
                mask |= 1U << i;
            }
        }
        std::string error;
        if (!document_.setTrackMatchTargetFields(trackIndex, mask, &error)) {
            status_ = std::move(error);
        }
    }
}

void EditorTimelineWindow::splitSelectedClip() {
    if (selectedClip_ < 0) {
        return;
    }
    if (isClipLocked(selectedClip_)) {
        status_ = tr("Track is locked.");
        return;
    }
    std::string error;
    const int added = document_.splitClip(selectedClip_, playhead_, &error);
    if (added < 0) {
        status_ = std::move(error);
        return;
    }
    selectClip(added);
    status_.clear();
}

void EditorTimelineWindow::duplicateSelectedClip() {
    if (selectedClip_ < 0) {
        return;
    }
    if (isClipLocked(selectedClip_)) {
        status_ = tr("Track is locked.");
        return;
    }
    std::string error;
    const int added = document_.duplicateClip(selectedClip_, &error);
    if (added < 0) {
        status_ = std::move(error);
        return;
    }
    selectClip(added);
    status_.clear();
}

void EditorTimelineWindow::handleShortcuts() {
    if (ImGui::GetIO().WantTextInput ||
        !ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows)) {
        return;
    }
    const ImGuiIO& io = ImGui::GetIO();
    if (recordingController_.active()) {
        if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
            cancelRecording();
        }
        return;
    }
    if (io.KeyCtrl && !io.KeyShift && ImGui::IsKeyPressed(ImGuiKey_Z, false)) {
        if (document_.undo()) {
            clearSelection();
        }
        return;
    }
    if (io.KeyCtrl && (ImGui::IsKeyPressed(ImGuiKey_Y, false) ||
                       (io.KeyShift && ImGui::IsKeyPressed(ImGuiKey_Z, false)))) {
        if (document_.redo()) {
            clearSelection();
        }
        return;
    }
    if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
        clearSelection();
        return;
    }
    if (ImGui::IsKeyPressed(ImGuiKey_Space, false)) {
        togglePlayback();
        return;
    }
    if (ImGui::IsKeyPressed(ImGuiKey_Home, false)) {
        seekPlayhead(0.0);
        return;
    }
    if (ImGui::IsKeyPressed(ImGuiKey_End, false)) {
        seekPlayhead(timelineEnd());
        return;
    }
    if (ImGui::IsKeyPressed(ImGuiKey_LeftArrow, false) ||
        ImGui::IsKeyPressed(ImGuiKey_RightArrow, false)) {
        const double frameStep = 1.0 / std::max(1.0, document_.summary().frameRate);
        const double amount = io.KeyShift ? 1.0 : frameStep;
        stepPlayhead(ImGui::IsKeyPressed(ImGuiKey_RightArrow, false) ? amount : -amount);
        return;
    }
    if (!io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_F, false)) {
        const double end = std::max(0.001, timelineEnd());
        const float usable = std::max(80.0F, canvasViewportWidth_ - kLabelWidth - 40.0F);
        pixelsPerSecond_ = std::clamp(usable / static_cast<float>(end), 20.0F, 400.0F);
        return;
    }
    if (selectedMarker_ >= 0 && ImGui::IsKeyPressed(ImGuiKey_Delete, false)) {
        for (const TimelineMarkerInfo& marker : document_.markers()) {
            if (marker.index == selectedMarker_ && isTrackLocked(marker.track)) {
                status_ = tr("Track is locked.");
                return;
            }
        }
        std::string error;
        if (!document_.removeMarker(selectedMarker_, &error)) {
            status_ = std::move(error);
        }
        clearSelection();
        return;
    }
    if (selectedClip_ < 0) {
        return;
    }
    if (isClipLocked(selectedClip_)) {
        status_ = tr("Track is locked.");
        return;
    }
    for (const int index : clipSelection_) {
        if (isClipLocked(index)) {
            status_ = tr("Track is locked.");
            return;
        }
    }
    if (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_D, false)) {
        duplicateSelectedClip();
    } else if (!io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_S, false)) {
        splitSelectedClip();
    } else if (ImGui::IsKeyPressed(ImGuiKey_Delete, false)) {
        std::vector<int> indices(clipSelection_.begin(), clipSelection_.end());
        std::sort(indices.begin(), indices.end());
        std::string error;
        const bool removed = indices.size() > 1 ? document_.removeClips(std::move(indices), &error)
                                                : document_.removeClip(selectedClip_, &error);
        if (!removed) {
            status_ = std::move(error);
        }
        clearSelection();
    }
}

void EditorTimelineWindow::draw() {
    if (!visible_) {
        return;
    }
    if (!windowPlaced_) {
        ImGui::SetNextWindowSize(ImVec2(920.0F, 520.0F), ImGuiCond_Always);
        ImGui::SetNextWindowPos(ImVec2(20.0F, 60.0F), ImGuiCond_Always);
        windowPlaced_ = true;
    }
    if (!ImGui::Begin(trId("Timeline", "Timeline").c_str(), &visible_)) {
        ImGui::End();
        return;
    }

    if (playing_ && document_.isOpen()) {
        if (previewActive()) {
            std::string error;
            if (!preview_.step(static_cast<float>(ImGui::GetIO().DeltaTime), &error)) {
                playing_ = false;
                status_ = std::move(error);
            } else {
                playhead_ = preview_.time();
                if (playhead_ >= timelineEnd()) {
                    playhead_ = timelineEnd();
                    playing_ = false;
                    (void)preview_.pause(&error);
                }
            }
        } else {
            playhead_ += std::min(0.1, static_cast<double>(ImGui::GetIO().DeltaTime));
            const double end = timelineEnd();
            if (playhead_ >= end) {
                playhead_ = end;
                playing_ = false;
            }
        }
    }
    if (recordingController_.active()) {
        sampleRecordingFrame();
    }

    drawToolbar();
    if (!document_.isOpen()) {
        ImGui::TextUnformatted(tr("No timeline is open."));
        if (ImGui::Button(tr("New"))) {
            (void)createNew();
        }
        ImGui::End();
        return;
    }

    if (!status_.empty()) {
        ImGui::TextWrapped("%s", tr(status_.c_str()));
    }
    ImGui::Separator();

    ImGui::BeginChild("timeline_tree", ImVec2(340.0F, 0.0F), true);
    drawTree();
    ImGui::EndChild();
    ImGui::SameLine();
    ImGui::BeginChild("timeline_canvas_region", ImVec2(0.0F, 0.0F), false);
    drawCanvas();
    ImGui::EndChild();

    handleShortcuts();

    ImGui::End();
}

void EditorTimelineWindow::drawToolbar() {
    if (ImGui::Button(tr("New"))) {
        (void)createNew();
    }
    ImGui::SameLine();
    ImGui::BeginDisabled(!document_.canUndo());
    if (ImGui::Button(tr("Undo"))) {
        if (document_.undo()) {
            clearSelection();
        }
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::BeginDisabled(!document_.canRedo());
    if (ImGui::Button(tr("Redo"))) {
        if (document_.redo()) {
            clearSelection();
        }
    }
    ImGui::EndDisabled();

    if (files_ != nullptr) {
        ImGui::SameLine();
        ImGui::SetNextItemWidth(240.0F);
        ImGui::InputText("##timeline_path", pathBuffer_.data(), pathBuffer_.size());
        ImGui::SameLine();
        if (ImGui::Button(tr("Open"))) {
            std::string error;
            if (!openFile(pathBuffer_.data(), *files_, &error)) {
                status_ = std::move(error);
            }
        }
        ImGui::SameLine();
        if (ImGui::Button(tr("Save"))) {
            std::string error;
            if (!saveToFile(pathBuffer_.data(), *files_, &error)) {
                status_ = std::move(error);
            }
        }
    }

    if (!document_.isOpen()) {
        return;
    }

    ImGui::SameLine();
    ImGui::SetNextItemWidth(160.0F);
    if (ImGui::InputText("##timeline_name", nameBuffer_.data(), nameBuffer_.size(),
                         ImGuiInputTextFlags_EnterReturnsTrue)) {
        std::string error;
        if (!document_.setName(nameBuffer_.data(), &error)) {
            status_ = std::move(error);
            syncNameBuffer();
        }
    }
    ImGui::SameLine();
    ImGui::SetNextItemWidth(90.0F);
    float duration = static_cast<float>(document_.summary().duration);
    if (ImGui::InputFloat("##timeline_duration", &duration, 0.1F, 1.0F, "%.2f",
                          ImGuiInputTextFlags_EnterReturnsTrue)) {
        std::string error;
        if (!document_.setDuration(duration, &error)) {
            status_ = std::move(error);
        }
    }
    ImGui::SameLine();
    ImGui::TextUnformatted(tr("Zoom"));
    ImGui::SameLine();
    ImGui::SetNextItemWidth(120.0F);
    ImGui::SliderFloat("##timeline_zoom", &pixelsPerSecond_, 20.0F, 400.0F, "%.0f");
    ImGui::SameLine();
    ImGui::BeginDisabled(recordingController_.active());
    if (ImGui::Button(playing_ ? tr("Pause") : tr("Play"))) {
        togglePlayback();
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (!recordingController_.active()) {
        if (ImGui::Button(tr("Record"))) {
            std::string error;
            if (!startRecording(&error)) {
                status_ = std::move(error);
            }
        }
    } else {
        if (ImGui::Button(tr("Stop Recording"))) {
            std::string error;
            if (!stopRecording(&error)) {
                status_ = std::move(error);
            }
        }
        ImGui::SameLine();
        if (ImGui::Button(tr("Cancel Recording"))) {
            cancelRecording();
        }
        ImGui::SameLine();
        std::size_t keys = 0;
        for (const TimelineRecordingChannel& channel : recordingController_.session().channels()) {
            keys += channel.keys.size();
        }
        ImGui::Text("%zu keys", keys);
    }
    ImGui::SameLine();
    const double frameStep = 1.0 / std::max(1.0, document_.summary().frameRate);
    if (ImGui::Button(tr("Step Back"))) {
        stepPlayhead(-frameStep);
    }
    ImGui::SameLine();
    if (ImGui::Button(tr("Step"))) {
        stepPlayhead(frameStep);
    }
    ImGui::SameLine();
    if (ImGui::Button(tr("Frame All"))) {
        const double end = std::max(0.001, timelineEnd());
        const float usable = std::max(80.0F, canvasViewportWidth_ - kLabelWidth - 40.0F);
        pixelsPerSecond_ = std::clamp(usable / static_cast<float>(end), 20.0F, 400.0F);
    }
    ImGui::SameLine();
    ImGui::Checkbox(tr("Frames"), &showFrames_);
    ImGui::SameLine();
    if (ImGui::Button(tr("Validate"))) {
        TimelineValidationReport report;
        (void)document_.validate(report);
        char message[160];
        std::snprintf(message, sizeof(message), "%s: %zu error(s), %zu warning(s)",
                      tr("Validation"), report.errorCount(), report.warningCount());
        status_ = message;
    }
    if (document_.isDirty()) {
        ImGui::SameLine();
        ImGui::TextColored(ImVec4(1.0F, 0.75F, 0.35F, 1.0F), "%s", tr("Modified"));
    }
}

void EditorTimelineWindow::drawTree() {
    if (ImGui::CollapsingHeader(tr("Bindings"), ImGuiTreeNodeFlags_DefaultOpen)) {
        ImGui::SetNextItemWidth(110.0F);
        ImGui::InputText("##binding_name", bindingName_.data(), bindingName_.size());
        ImGui::SameLine();
        ImGui::SetNextItemWidth(96.0F);
        ImGui::InputText("##binding_kind", bindingKind_.data(), bindingKind_.size());
        ImGui::SameLine();
        if (ImGui::Button(tr("Add"))) {
            std::string error;
            const int index =
                document_.addBinding(bindingName_.data(), bindingKind_.data(), &error);
            if (index >= 0) {
                selectedBinding_ = index;
                clearSelection();
                selectedBinding_ = index;
            } else {
                status_ = std::move(error);
            }
        }

        int removeIndex = -1;
        for (const TimelineBindingInfo& binding : document_.bindings()) {
            ImGui::PushID(binding.index);
            char label[256];
            std::snprintf(label, sizeof(label), "%d: %s (%s)", binding.index, binding.name.c_str(),
                          binding.kind.c_str());
            if (ImGui::Selectable(label, selectedBinding_ == binding.index)) {
                selectedBinding_ = binding.index;
            }
            ImGui::SameLine();
            if (ImGui::SmallButton(tr("Delete"))) {
                removeIndex = binding.index;
            }
            ImGui::PopID();
        }
        if (removeIndex >= 0) {
            std::string error;
            if (!document_.removeBinding(removeIndex, &error)) {
                status_ = std::move(error);
            } else if (selectedBinding_ == removeIndex) {
                selectedBinding_ = -1;
            }
        }
    }

    if (ImGui::CollapsingHeader(tr("Tracks"), ImGuiTreeNodeFlags_DefaultOpen)) {
        ImGui::SetNextItemWidth(110.0F);
        ImGui::InputText("##track_name", trackName_.data(), trackName_.size());
        ImGui::SameLine();
        ImGui::SetNextItemWidth(96.0F);
        ImGui::InputText("##track_kind", trackKind_.data(), trackKind_.size());
        ImGui::SameLine();
        if (ImGui::Button(tr("Add"))) {
            std::string error;
            const int index =
                document_.addTrack(trackKind_.data(), trackName_.data(), selectedBinding_, &error);
            if (index >= 0) {
                clearSelection();
                selectedTrack_ = index;
                syncTrackRename();
            } else {
                status_ = std::move(error);
            }
        }
        ImGui::SameLine();
        const auto selectedTrackIt = std::find_if(
            document_.tracks().begin(), document_.tracks().end(),
            [this](const TimelineTrackInfo& track) { return track.index == selectedTrack_; });
        const TimelineTrackInfo* selectedTrack =
            selectedTrackIt != document_.tracks().end() ? &*selectedTrackIt : nullptr;
        const bool canAddOverride = selectedTrack != nullptr &&
                                    selectedTrack->kind == "animation" &&
                                    selectedTrack->parent < 0 && selectedTrack->binding >= 0;
        ImGui::BeginDisabled(!canAddOverride);
        if (ImGui::Button(tr("Add Override"))) {
            std::string error;
            const int index = document_.addSubTrack(selectedTrack_, "Override", &error);
            if (index >= 0) {
                clearSelection();
                selectedTrack_ = index;
                syncTrackRename();
            } else {
                status_ = std::move(error);
            }
        }
        ImGui::EndDisabled();

        int removeIndex = -1;
        for (const TimelineTrackInfo& track : document_.tracks()) {
            ImGui::PushID(track.index);
            char label[256];
            std::snprintf(label, sizeof(label), "%s%d: %s [%s]", track.parent >= 0 ? "    " : "",
                          track.index, track.name.c_str(), trackKindLabel(track.kind, extensions_));
            if (ImGui::Selectable(label, selectedTrack_ == track.index)) {
                selectTrack(track.index);
            }
            ImGui::SameLine();
            if (ImGui::SmallButton(tr("Delete"))) {
                removeIndex = track.index;
            }
            ImGui::PopID();
        }
        if (removeIndex >= 0) {
            std::string error;
            if (!document_.removeTrack(removeIndex, &error)) {
                status_ = std::move(error);
            } else {
                clearSelection();
            }
        }
    }

    if (ImGui::CollapsingHeader(tr("Clips"), ImGuiTreeNodeFlags_DefaultOpen)) {
        ImGui::SetNextItemWidth(120.0F);
        ImGui::InputText("##clip_name", clipName_.data(), clipName_.size());
        ImGui::SameLine();
        ImGui::BeginDisabled(selectedTrack_ < 0 || isTrackLocked(selectedTrack_));
        if (ImGui::Button(tr("Add"))) {
            std::string error;
            const int index =
                document_.addClip(selectedTrack_, clipName_.data(), playhead_, 1.0, &error);
            if (index >= 0) {
                selectClip(index);
            } else {
                status_ = std::move(error);
            }
        }
        ImGui::EndDisabled();
        ImGui::SameLine();
        ImGui::BeginDisabled(selectedClip_ < 0);
        if (ImGui::Button(tr("Split"))) {
            splitSelectedClip();
        }
        ImGui::SameLine();
        if (ImGui::Button(tr("Duplicate"))) {
            duplicateSelectedClip();
        }
        ImGui::SameLine();
        if (ImGui::Button(tr("Ripple Delete"))) {
            std::string error;
            if (!document_.rippleDeleteClip(selectedClip_, &error)) {
                status_ = std::move(error);
            } else {
                clearSelection();
            }
        }
        ImGui::EndDisabled();
        ImGui::SameLine();
        ImGui::SetNextItemWidth(70.0F);
        ImGui::InputFloat("##gap_duration", &gapDuration_, 0.1F, 0.5F, "%.2f");
        ImGui::SameLine();
        ImGui::BeginDisabled(selectedTrack_ < 0 || isTrackLocked(selectedTrack_));
        if (ImGui::Button(tr("Insert Gap"))) {
            std::string error;
            if (!document_.insertGap(selectedTrack_, snapTime(playhead_),
                                     std::max(0.0, static_cast<double>(gapDuration_)), &error)) {
                status_ = std::move(error);
            }
        }
        ImGui::EndDisabled();

        int removeIndex = -1;
        for (const TimelineClipInfo& clip : document_.clips()) {
            ImGui::PushID(clip.index);
            char label[320];
            std::snprintf(label, sizeof(label), "%d: %s  %.2f-%.2f", clip.index,
                          clip.displayName.c_str(), clip.start, clip.start + clip.duration);
            if (ImGui::Selectable(label, selectedClip_ == clip.index)) {
                selectClip(clip.index);
            }
            ImGui::SameLine();
            if (ImGui::SmallButton(tr("Delete"))) {
                if (isTrackLocked(clip.track)) {
                    status_ = tr("Track is locked.");
                } else {
                    removeIndex = clip.index;
                }
            }
            ImGui::PopID();
        }
        if (removeIndex >= 0) {
            std::string error;
            if (!document_.removeClip(removeIndex, &error)) {
                status_ = std::move(error);
            } else {
                clearSelection();
            }
        }
    }

    if (ImGui::CollapsingHeader(tr("Markers"), ImGuiTreeNodeFlags_DefaultOpen)) {
        ImGui::SetNextItemWidth(100.0F);
        ImGui::InputText("##marker_type", markerType_.data(), markerType_.size());
        ImGui::SameLine();
        ImGui::SetNextItemWidth(140.0F);
        ImGui::InputText("##marker_signal", markerSignal_.data(), markerSignal_.size());
        ImGui::SameLine();
        ImGui::BeginDisabled(selectedTrack_ < 0 || isTrackLocked(selectedTrack_));
        if (ImGui::Button(tr("Add"))) {
            std::string error;
            const int index = document_.addMarker(selectedTrack_, playhead_, markerType_.data(),
                                                  markerSignal_.data(), &error);
            if (index >= 0) {
                selectMarker(index);
            } else {
                status_ = std::move(error);
            }
        }
        ImGui::EndDisabled();

        int removeIndex = -1;
        for (const TimelineMarkerInfo& marker : document_.markers()) {
            ImGui::PushID(marker.index);
            char label[320];
            std::snprintf(label, sizeof(label), "%d: %s @ %.2f", marker.index, marker.type.c_str(),
                          marker.time);
            if (ImGui::Selectable(label, selectedMarker_ == marker.index)) {
                selectMarker(marker.index);
            }
            ImGui::SameLine();
            if (ImGui::SmallButton(tr("Delete"))) {
                if (isTrackLocked(marker.track)) {
                    status_ = tr("Track is locked.");
                } else {
                    removeIndex = marker.index;
                }
            }
            ImGui::PopID();
        }
        if (removeIndex >= 0) {
            std::string error;
            if (!document_.removeMarker(removeIndex, &error)) {
                status_ = std::move(error);
            } else {
                clearSelection();
            }
        }

        if (selectedMarker_ >= 0) {
            ImGui::TextUnformatted(tr("Type ID"));
            ImGui::SameLine();
            ImGui::SetNextItemWidth(160.0F);
            ImGui::InputText("##marker_typeid", markerEditTypeId_.data(), markerEditTypeId_.size());
            ImGui::SameLine();
            ImGui::TextUnformatted(tr("Flags"));
            ImGui::SameLine();
            ImGui::SetNextItemWidth(80.0F);
            ImGui::InputInt("##marker_flags", &markerEditFlags_, 1, 8);
            ImGui::SameLine();
            if (ImGui::Button(tr("Apply"))) {
                std::string error;
                if (!document_.setMarkerFields(selectedMarker_, markerEditTypeId_.data(),
                                               markerEditFlags_, &error)) {
                    status_ = std::move(error);
                }
            }
        }
    }

    if (ImGui::CollapsingHeader(tr("Track Curves"))) {
        if (files_ != nullptr) {
            ImGui::SetNextItemWidth(220.0F);
            ImGui::InputText("##curve_path", curvePathBuffer_.data(), curvePathBuffer_.size());
            ImGui::SameLine();
            if (ImGui::Button(tr("Open Curves"))) {
                std::string error;
                if (!curveDocument_.loadFromFile(curvePathBuffer_.data(), *files_, &error)) {
                    status_ = std::move(error);
                } else {
                    selectCurveChannel(-1);
                }
            }
            ImGui::SameLine();
            if (ImGui::Button(tr("Save Curves"))) {
                std::string error;
                if (!curveDocument_.saveToFile(curvePathBuffer_.data(), *files_, true, &error)) {
                    status_ = std::move(error);
                }
            }
            if (!curveDocument_.isOpen()) {
                ImGui::SameLine();
                if (ImGui::Button(tr("New Curves"))) {
                    std::string error;
                    if (!curveDocument_.createNew(document_.summary().name + " curves", &error)) {
                        status_ = std::move(error);
                    } else {
                        const std::string defaultPath =
                            timelineCurveSidecarPath(pathBuffer_.data());
                        std::snprintf(curvePathBuffer_.data(), curvePathBuffer_.size(), "%s",
                                      defaultPath.c_str());
                        selectCurveChannel(-1);
                    }
                }
            }
        }
        if (curveDocument_.isOpen()) {
            ImGui::SetNextItemWidth(90.0F);
            ImGui::InputFloat("##curve_duration", &curveDurationEdit_, 0.1F, 1.0F, "%.2f");
            ImGui::SameLine();
            ImGui::PushID("curve_duration");
            if (ImGui::Button(tr("Apply"))) {
                std::string error;
                if (!curveDocument_.setDuration(curveDurationEdit_, &error)) {
                    status_ = std::move(error);
                }
            }
            ImGui::PopID();
            if (files_ != nullptr) {
                ImGui::SetNextItemWidth(220.0F);
                ImGui::InputText("##clip_export_path", clipExportPath_.data(),
                                 clipExportPath_.size());
                ImGui::SameLine();
                ImGui::BeginDisabled(curveDocument_.channels().empty());
                if (ImGui::Button(tr("Export Clip"))) {
                    TimelineClipExportOptions options;
                    options.endTime = curveDocument_.duration();
                    std::vector<std::byte> bytes;
                    std::string error;
                    if (!exportCurvesToClip(curveDocument_, options, bytes, &error)) {
                        status_ = std::move(error);
                    } else if (clipExportPath_[0] == '\0') {
                        status_ = "clip export path is empty";
                    } else {
                        const std::string path = clipExportPath_.data();
                        const std::string temporary = path + ".tmp";
                        const auto written = files_->writeFile(temporary, bytes);
                        if (!written) {
                            status_ = "failed to write clip: " + written.error();
                        } else {
                            const auto replaced = files_->replaceFile(temporary, path);
                            if (!replaced) {
                                (void)files_->removeFile(temporary);
                                status_ = "failed to replace clip: " + replaced.error();
                            } else {
                                status_ = "Exported clip: " + path;
                            }
                        }
                    }
                }
                ImGui::EndDisabled();
            }
            ImGui::SetNextItemWidth(120.0F);
            ImGui::InputText("##curve_new_path", curveNewPath_.data(), curveNewPath_.size());
            ImGui::SameLine();
            ImGui::SetNextItemWidth(120.0F);
            ImGui::InputText("##curve_new_attribute", curveNewAttribute_.data(),
                             curveNewAttribute_.size());
            ImGui::SameLine();
            if (ImGui::Button(tr("Add Channel"))) {
                std::string error;
                const int added = curveDocument_.addChannel(
                    curveNewPath_.data(), curveNewAttribute_.data(), {}, {}, &error);
                if (added >= 0) {
                    selectCurveChannel(added);
                } else {
                    status_ = std::move(error);
                }
            }

            int removeChannelIndex = -1;
            for (const TimelineCurveChannelInfo& channel : curveDocument_.channels()) {
                ImGui::PushID(channel.index);
                char label[320];
                std::snprintf(label, sizeof(label), "%d: %s.%s", channel.index,
                              channel.path.c_str(), channel.attribute.c_str());
                if (ImGui::Selectable(label, selectedCurve_ == channel.index)) {
                    selectCurveChannel(channel.index);
                }
                ImGui::SameLine();
                if (ImGui::SmallButton(tr("Delete"))) {
                    removeChannelIndex = channel.index;
                }
                ImGui::PopID();
            }
            if (removeChannelIndex >= 0) {
                std::string error;
                if (!curveDocument_.removeChannel(removeChannelIndex, &error)) {
                    status_ = std::move(error);
                } else if (selectedCurve_ == removeChannelIndex) {
                    selectCurveChannel(-1);
                }
            }

            if (selectedCurve_ >= 0) {
                ImGui::SetNextItemWidth(120.0F);
                ImGui::InputText("##curve_edit_path", curvePathEdit_.data(), curvePathEdit_.size());
                ImGui::SameLine();
                ImGui::SetNextItemWidth(120.0F);
                ImGui::InputText("##curve_edit_attribute", curveAttributeEdit_.data(),
                                 curveAttributeEdit_.size());
                ImGui::SameLine();
                ImGui::PushID("curve_channel");
                if (ImGui::Button(tr("Apply"))) {
                    std::string error;
                    if (!curveDocument_.updateChannel(
                            selectedCurve_, curvePathEdit_.data(), curveAttributeEdit_.data(),
                            curvePathNameEdit_.data(), curveAttributeNameEdit_.data(), &error)) {
                        status_ = std::move(error);
                    }
                }
                ImGui::PopID();

                ImGui::TextUnformatted("t / v / in / out");
                int removeKey = -1;
                for (std::size_t i = 0; i < curveKeysEdit_.size(); ++i) {
                    TimelineCurveKey& key = curveKeysEdit_[i];
                    ImGui::PushID(static_cast<int>(i));
                    ImGui::SetNextItemWidth(64.0F);
                    float time = static_cast<float>(key.time);
                    if (ImGui::InputFloat("##curve_key_time", &time, 0.01F, 0.1F, "%.3f")) {
                        key.time = time;
                    }
                    ImGui::SameLine();
                    ImGui::SetNextItemWidth(70.0F);
                    float value = static_cast<float>(key.value);
                    if (ImGui::InputFloat("##curve_key_value", &value, 0.01F, 0.1F, "%.3f")) {
                        key.value = value;
                    }
                    ImGui::SameLine();
                    ImGui::SetNextItemWidth(64.0F);
                    float inTangent = static_cast<float>(key.inTangent);
                    if (ImGui::InputFloat("##curve_key_in", &inTangent, 0.01F, 0.1F, "%.3f")) {
                        key.inTangent = inTangent;
                    }
                    ImGui::SameLine();
                    ImGui::SetNextItemWidth(64.0F);
                    float outTangent = static_cast<float>(key.outTangent);
                    if (ImGui::InputFloat("##curve_key_out", &outTangent, 0.01F, 0.1F, "%.3f")) {
                        key.outTangent = outTangent;
                    }
                    ImGui::SameLine();
                    if (ImGui::SmallButton(tr("Delete"))) {
                        removeKey = static_cast<int>(i);
                    }
                    ImGui::PopID();
                }
                if (removeKey >= 0) {
                    curveKeysEdit_.erase(curveKeysEdit_.begin() + removeKey);
                }
                if (ImGui::SmallButton(tr("Add Key"))) {
                    TimelineCurveKey key;
                    key.time = curveKeysEdit_.empty() ? 0.0 : curveKeysEdit_.back().time + 1.0;
                    curveKeysEdit_.push_back(key);
                }
                ImGui::SameLine();
                ImGui::PushID("curve_keys");
                if (ImGui::Button(tr("Apply"))) {
                    std::string error;
                    if (!curveDocument_.setChannelKeys(selectedCurve_, curveKeysEdit_, &error)) {
                        status_ = std::move(error);
                    }
                }
                ImGui::PopID();
            }
        }
    }

    if (selectedTrack_ >= 0) {
        ImGui::Separator();
        ImGui::TextUnformatted(tr("Selection"));
        ImGui::Text("%s: %d", tr("Track"), selectedTrack_);
        int trackIndex = -1;
        int trackBinding = -1;
        bool muted = false;
        for (const TimelineTrackInfo& track : document_.tracks()) {
            if (track.index == selectedTrack_) {
                trackIndex = track.index;
                trackBinding = track.binding;
                muted = track.muted;
                break;
            }
        }
        if (trackIndex >= 0) {
            if (ImGui::Checkbox(tr("Mute"), &muted)) {
                std::string error;
                if (!document_.setTrackMuted(trackIndex, muted, &error)) {
                    status_ = std::move(error);
                }
            }
            ImGui::SameLine();
            bool locked = isTrackLocked(trackIndex);
            if (ImGui::Checkbox(tr("Lock"), &locked)) {
                if (locked) {
                    lockedTracks_.insert(trackIndex);
                } else {
                    lockedTracks_.erase(trackIndex);
                }
            }
            ImGui::SetNextItemWidth(160.0F);
            if (ImGui::InputText("##track_rename", trackRename_.data(), trackRename_.size(),
                                 ImGuiInputTextFlags_EnterReturnsTrue)) {
                std::string error;
                if (!document_.updateTrack(trackIndex, trackRename_.data(), trackBinding, &error)) {
                    status_ = std::move(error);
                    syncTrackRename();
                }
            }
            ImGui::PushID("offset");
            ImGui::TextUnformatted(tr("Position"));
            for (int i = 0; i < 3; ++i) {
                ImGui::SameLine();
                ImGui::SetNextItemWidth(58.0F);
                const char* label = i == 0 ? "x##offset_position"
                                           : (i == 1 ? "y##offset_position" : "z##offset_position");
                ImGui::InputFloat(label, &trackOffsetPosition_[static_cast<std::size_t>(i)], 0.1F,
                                  1.0F, "%.2f");
            }
            ImGui::TextUnformatted(tr("Euler"));
            for (int i = 0; i < 3; ++i) {
                ImGui::SameLine();
                ImGui::SetNextItemWidth(58.0F);
                const char* label =
                    i == 0 ? "x##offset_euler" : (i == 1 ? "y##offset_euler" : "z##offset_euler");
                ImGui::InputFloat(label, &trackOffsetEuler_[static_cast<std::size_t>(i)], 0.1F,
                                  1.0F, "%.2f");
            }
            ImGui::SameLine();
            if (ImGui::Button(tr("Apply"))) {
                std::string error;
                const std::array<double, 3> position{
                    trackOffsetPosition_[0], trackOffsetPosition_[1], trackOffsetPosition_[2]};
                const std::array<double, 3> euler{trackOffsetEuler_[0], trackOffsetEuler_[1],
                                                  trackOffsetEuler_[2]};
                if (!document_.setTrackOffset(trackIndex, position, euler, &error)) {
                    status_ = std::move(error);
                }
            }
            ImGui::PopID();
        }
        drawInfiniteClipEditor(trackIndex);
        drawNestedTimelineEditor(trackIndex);
        drawMatchTargetEditor(trackIndex);
    }

    if (selectedClip_ >= 0) {
        ImGui::Separator();
        ImGui::Text("%s: %d", tr("Clip"), selectedClip_);
        drawClipPatchEditor();
        ImGui::SetNextItemWidth(90.0F);
        ImGui::InputFloat("##blend_in_duration", &blendInDurationEdit_, 0.05F, 0.25F, "%.2f");
        ImGui::SameLine();
        ImGui::TextUnformatted(tr("Blend In"));
        ImGui::SameLine();
        ImGui::SetNextItemWidth(90.0F);
        ImGui::InputFloat("##blend_out_duration", &blendOutDurationEdit_, 0.05F, 0.25F, "%.2f");
        ImGui::SameLine();
        ImGui::TextUnformatted(tr("Blend Out"));
        ImGui::SetNextItemWidth(90.0F);
        ImGui::InputFloat("##ease_in_duration", &easeInEdit_, 0.05F, 0.25F, "%.2f");
        ImGui::SameLine();
        ImGui::TextUnformatted(tr("Ease In"));
        ImGui::SameLine();
        ImGui::SetNextItemWidth(90.0F);
        ImGui::InputFloat("##ease_out_duration", &easeOutEdit_, 0.05F, 0.25F, "%.2f");
        ImGui::SameLine();
        ImGui::TextUnformatted(tr("Ease Out"));
        ImGui::SetNextItemWidth(100.0F);
        ImGui::Combo("##pre_extrapolation", &preExtrapolationEdit_, kExtrapolationModes, 5);
        ImGui::SameLine();
        ImGui::TextUnformatted(tr("Pre"));
        ImGui::SameLine();
        ImGui::SetNextItemWidth(100.0F);
        ImGui::Combo("##post_extrapolation", &postExtrapolationEdit_, kExtrapolationModes, 5);
        ImGui::SameLine();
        ImGui::TextUnformatted(tr("Post"));
        ImGui::SameLine();
        ImGui::PushID("timing");
        if (ImGui::Button(tr("Apply"))) {
            std::string error;
            if (!document_.setClipTiming(selectedClip_, easeInEdit_, easeOutEdit_,
                                         kExtrapolationModes[preExtrapolationEdit_],
                                         kExtrapolationModes[postExtrapolationEdit_], &error)) {
                status_ = std::move(error);
            }
        }
        ImGui::PopID();

        const auto drawCurve = [this](const char* id, std::vector<TimelineCurveKey>& keys,
                                      const bool isBlendIn) {
            ImGui::PushID(id);
            ImGui::TextUnformatted("t / v / in / out");
            int removeIndex = -1;
            for (std::size_t i = 0; i < keys.size(); ++i) {
                TimelineCurveKey& key = keys[i];
                ImGui::PushID(static_cast<int>(i));
                ImGui::SetNextItemWidth(64.0F);
                float time = static_cast<float>(key.time);
                if (ImGui::InputFloat("##time", &time, 0.01F, 0.1F, "%.3f")) {
                    key.time = time;
                }
                ImGui::SameLine();
                ImGui::SetNextItemWidth(70.0F);
                float value = static_cast<float>(key.value);
                if (ImGui::InputFloat("##value", &value, 0.01F, 0.1F, "%.3f")) {
                    key.value = value;
                }
                ImGui::SameLine();
                ImGui::SetNextItemWidth(64.0F);
                float inTangent = static_cast<float>(key.inTangent);
                if (ImGui::InputFloat("##in_tangent", &inTangent, 0.01F, 0.1F, "%.3f")) {
                    key.inTangent = inTangent;
                }
                ImGui::SameLine();
                ImGui::SetNextItemWidth(64.0F);
                float outTangent = static_cast<float>(key.outTangent);
                if (ImGui::InputFloat("##out_tangent", &outTangent, 0.01F, 0.1F, "%.3f")) {
                    key.outTangent = outTangent;
                }
                ImGui::SameLine();
                if (ImGui::SmallButton(tr("Delete"))) {
                    removeIndex = static_cast<int>(i);
                }
                ImGui::PopID();
            }
            if (removeIndex >= 0) {
                keys.erase(keys.begin() + removeIndex);
            }
            if (ImGui::SmallButton(tr("Add Key"))) {
                if (keys.empty()) {
                    if (isBlendIn) {
                        keys = {{0.0, 0.0, 0.0, 0.0}, {1.0, 1.0, 0.0, 0.0}};
                    } else {
                        keys = {{0.0, 1.0, 0.0, 0.0}, {1.0, 0.0, 0.0, 0.0}};
                    }
                } else {
                    TimelineCurveKey key{0.5, 0.0, 0.0, 0.0};
                    key.value = keys.back().value;
                    for (std::size_t i = 1; i < keys.size(); ++i) {
                        if (keys[i].time >= key.time) {
                            const TimelineCurveKey& before = keys[i - 1];
                            const TimelineCurveKey& after = keys[i];
                            const double span = after.time - before.time;
                            const double u = span > 1e-9 ? (key.time - before.time) / span : 0.0;
                            key.value = before.value + (after.value - before.value) * u;
                            break;
                        }
                    }
                    const auto position =
                        std::upper_bound(keys.begin(), keys.end(), key.time,
                                         [](const double time, const TimelineCurveKey& candidate) {
                                             return time < candidate.time;
                                         });
                    keys.insert(position, key);
                }
            }
            ImGui::PopID();
        };
        drawCurve("blend_in_curve", blendInEdit_, true);
        drawCurve("blend_out_curve", blendOutEdit_, false);
        ImGui::PushID("blend");
        if (ImGui::Button(tr("Apply"))) {
            std::string error;
            if (!document_.setClipBlend(selectedClip_, blendInDurationEdit_, blendOutDurationEdit_,
                                        blendInEdit_, blendOutEdit_, &error)) {
                status_ = std::move(error);
            }
        }
        ImGui::PopID();
    }
    drawExtensionInspectors();
}

void EditorTimelineWindow::drawExtensionInspectors() {
    if (extensions_ == nullptr) {
        return;
    }
    if (selectedTrack_ >= 0) {
        for (const TimelineTrackInfo& track : document_.tracks()) {
            if (track.index != selectedTrack_) {
                continue;
            }
            if (const TimelineTrackInspector* inspector =
                    extensions_->findTrackInspector(track.kind);
                inspector != nullptr && *inspector) {
                ImGui::Separator();
                ImGui::TextUnformatted(tr("Track Extension"));
                inspector->draw(inspector->user, track);
            }
            break;
        }
    }
    if (selectedClip_ >= 0) {
        for (const TimelineClipInfo& clip : document_.clips()) {
            if (clip.index != selectedClip_) {
                continue;
            }
            if (const TimelineClipInspector* inspector =
                    extensions_->findClipInspector(clip.assetType);
                inspector != nullptr && *inspector) {
                ImGui::Separator();
                ImGui::TextUnformatted(tr("Clip Extension"));
                inspector->draw(inspector->user, clip);
            }
            break;
        }
    }
}

void EditorTimelineWindow::drawCanvas() {
    ImGui::BeginChild("timeline_canvas", ImVec2(0.0F, 0.0F), true,
                      ImGuiWindowFlags_HorizontalScrollbar);
    canvasViewportWidth_ = ImGui::GetContentRegionAvail().x;

    const std::vector<TimelineTrackInfo>& tracks = document_.tracks();
    const std::vector<TimelineClipInfo>& clips = document_.clips();
    const std::vector<TimelineMarkerInfo>& markers = document_.markers();

    double timelineEnd = std::max(1.0, document_.summary().duration);
    for (const TimelineClipInfo& clip : clips) {
        timelineEnd = std::max(timelineEnd, clip.start + clip.duration);
    }
    for (const TimelineMarkerInfo& marker : markers) {
        timelineEnd = std::max(timelineEnd, marker.time);
    }

    const float minWidth = ImGui::GetContentRegionAvail().x;
    const float contentWidth = std::max(
        minWidth, kLabelWidth + static_cast<float>(timelineEnd) * pixelsPerSecond_ + 80.0F);
    const float contentHeight =
        kRulerHeight + static_cast<float>(tracks.size()) * kRowHeight + 8.0F;

    ImGui::Dummy(ImVec2(contentWidth, contentHeight));
    const ImVec2 origin = ImGui::GetItemRectMin();
    const ImVec2 maximum = ImGui::GetItemRectMax();
    const bool hovered = ImGui::IsItemHovered();
    ImDrawList* draw = ImGui::GetWindowDrawList();

    const auto timeToX = [&](const double time) {
        return origin.x + kLabelWidth + static_cast<float>(time) * pixelsPerSecond_;
    };
    const auto xToTime = [&](const float x) {
        return std::max(0.0, static_cast<double>(x - origin.x - kLabelWidth) /
                                 static_cast<double>(pixelsPerSecond_));
    };
    const auto trackRow = [&](const std::size_t position) {
        return origin.y + kRulerHeight + static_cast<float>(position) * kRowHeight;
    };

    draw->AddRectFilled(origin, maximum, kCanvasBackground, 4.0F);

    for (std::size_t position = 0; position < tracks.size(); ++position) {
        const float rowTop = trackRow(position);
        const ImU32 color = tracks[position].index == selectedTrack_
                                ? kRowSelected
                                : (position % 2 == 0 ? kRowEven : kRowOdd);
        draw->AddRectFilled(ImVec2(origin.x, rowTop), ImVec2(maximum.x, rowTop + kRowHeight),
                            color);
        draw->AddLine(ImVec2(origin.x, rowTop + kRowHeight), ImVec2(maximum.x, rowTop + kRowHeight),
                      kGridLine);
        draw->AddLine(ImVec2(origin.x + kLabelWidth, rowTop),
                      ImVec2(origin.x + kLabelWidth, rowTop + kRowHeight), kGridLine);
        char label[256];
        std::snprintf(label, sizeof(label), "%s [%s]", tracks[position].name.c_str(),
                      trackKindLabel(tracks[position].kind, extensions_));
        draw->AddText(ImVec2(origin.x + 6.0F, rowTop + 5.0F), IM_COL32(220, 224, 232, 255), label);
    }

    draw->AddRectFilled(ImVec2(origin.x, origin.y), ImVec2(maximum.x, origin.y + kRulerHeight),
                        kRulerBackground);
    draw->AddLine(ImVec2(origin.x, origin.y + kRulerHeight),
                  ImVec2(maximum.x, origin.y + kRulerHeight), kGridLine);

    const double tickStep = pixelsPerSecond_ >= 160.0F  ? 0.25
                            : pixelsPerSecond_ >= 80.0F ? 0.5
                            : pixelsPerSecond_ >= 40.0F ? 1.0
                                                        : 2.0;
    const double frameRate = document_.summary().frameRate;
    for (double tick = 0.0; tick <= timelineEnd + 1.0e-6; tick += tickStep) {
        const float x = timeToX(tick);
        draw->AddLine(ImVec2(x, origin.y + kRulerHeight - 6.0F), ImVec2(x, origin.y + kRulerHeight),
                      kGridLine);
        if (pixelsPerSecond_ * tickStep >= 32.0F) {
            char label[32];
            if (showFrames_) {
                const int frame = static_cast<int>(std::llround(tick * frameRate));
                std::snprintf(label, sizeof(label), "%d", frame);
            } else {
                std::snprintf(label, sizeof(label), "%.2fs", tick);
            }
            draw->AddText(ImVec2(x + 2.0F, origin.y + 3.0F), IM_COL32(180, 186, 196, 255), label);
        }
    }

    for (std::size_t position = 0; position < tracks.size(); ++position) {
        const TimelineTrackInfo& track = tracks[position];
        const float rowTop = trackRow(position);
        for (const TimelineClipInfo& clip : clips) {
            if (clip.track != track.index) {
                continue;
            }
            double start = clip.start;
            double end = start + std::max(0.0, clip.duration);
            if (trimClip_ == clip.index) {
                start = trimPreviewStart_;
                end = trimPreviewEnd_;
            } else if (clipDragActive_ && clipDragGroup_ && isClipSelected(clip.index)) {
                start = clip.start + (clipDragPreview_ - clipDragStart_);
            } else if (clipDragActive_ && clipDragIndex_ == clip.index) {
                start = clipDragPreview_;
            }
            const float left = timeToX(start);
            const float right = std::max(left + kMinClipWidth, timeToX(end));
            const ImVec2 min(left, rowTop + 3.0F);
            const ImVec2 max(right, rowTop + kRowHeight - 3.0F);
            const bool selected = isClipSelected(clip.index);
            draw->AddRectFilled(min, max, clipColor(track.kind, selected, extensions_), 3.0F);
            draw->AddRect(min, max, selected ? kClipSelected : IM_COL32(12, 14, 18, 220), 3.0F);
            if (track.kind == "audio" && waveformDocument_.isOpen() &&
                waveformDocument_.duration() > 0.0 && !waveformDocument_.peaks().empty() &&
                clip.duration > 0.0) {
                const std::vector<TimelineWaveformPeak>& peaks = waveformDocument_.peaks();
                const float centerY = (min.y + max.y) * 0.5F;
                const float halfHeight = (max.y - min.y) * 0.44F;
                const int columns = std::max(1, std::min(static_cast<int>(right - left), 256));
                const double sourceSpan = std::max(1e-6, clip.duration * clip.timeScale);
                for (int column = 0; column < columns; ++column) {
                    const double fraction = (column + 0.5) / columns;
                    const double sourceTime = clip.clipIn + fraction * sourceSpan;
                    const double normalized = sourceTime / waveformDocument_.duration();
                    if (normalized < 0.0 || normalized >= 1.0) {
                        continue;
                    }
                    const std::size_t peakIndex = std::min(
                        peaks.size() - 1, static_cast<std::size_t>(normalized * peaks.size()));
                    const float peakMin = std::clamp(peaks[peakIndex].minimum, -1.0F, 1.0F);
                    const float peakMax = std::clamp(peaks[peakIndex].maximum, -1.0F, 1.0F);
                    const float x = left + static_cast<float>(fraction) * (right - left);
                    draw->AddLine(ImVec2(x, centerY - peakMax * halfHeight),
                                  ImVec2(x, centerY - peakMin * halfHeight),
                                  IM_COL32(18, 42, 26, 210), 1.0F);
                }
            }
            if (trimClip_ == clip.index) {
                const float edgeX = trimEdge_ < 0 ? left : right;
                draw->AddRectFilled(ImVec2(edgeX - 2.0F, rowTop + 3.0F),
                                    ImVec2(edgeX + 2.0F, rowTop + kRowHeight - 3.0F),
                                    kClipSelected);
            }
            if (right - left > 30.0F) {
                draw->AddText(ImVec2(left + 4.0F, rowTop + 5.0F), IM_COL32(16, 18, 22, 255),
                              clip.displayName.c_str());
            }
        }
        for (const TimelineMarkerInfo& marker : markers) {
            if (marker.track != track.index) {
                continue;
            }
            const double time = (markerDragActive_ && markerDragIndex_ == marker.index)
                                    ? markerDragPreview_
                                    : marker.time;
            const float x = timeToX(time);
            const float y = rowTop + kRowHeight * 0.5F;
            const float half = 5.0F;
            const ImU32 color = selectedMarker_ == marker.index ? kMarkerSelected : kMarkerColor;
            draw->AddTriangleFilled(ImVec2(x, y - half), ImVec2(x + half, y + half),
                                    ImVec2(x - half, y + half), color);
        }
    }

    if (tracks.empty()) {
        draw->AddText(ImVec2(origin.x + 8.0F, origin.y + kRulerHeight + 8.0F),
                      IM_COL32(180, 186, 196, 255), tr("Create a track to start editing."));
    }

    const float playheadX = timeToX(playhead_);
    draw->AddLine(ImVec2(playheadX, origin.y), ImVec2(playheadX, maximum.y), kPlayhead, 2.0F);
    draw->AddTriangleFilled(ImVec2(playheadX - 5.0F, origin.y), ImVec2(playheadX + 5.0F, origin.y),
                            ImVec2(playheadX, origin.y + 8.0F), kPlayhead);

    const ImVec2 mouse = ImGui::GetIO().MousePos;
    const bool inTimeline = mouse.x >= origin.x + kLabelWidth;
    const int row = static_cast<int>((mouse.y - origin.y - kRulerHeight) / kRowHeight);
    const bool inRuler = mouse.y >= origin.y && mouse.y < origin.y + kRulerHeight;

    if (hovered && inRuler && inTimeline && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
        seekPlayhead(snapTime(xToTime(mouse.x)));
    }

    if (hovered && !inRuler && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
        if (!inTimeline && row >= 0 && static_cast<std::size_t>(row) < tracks.size()) {
            selectTrack(tracks[static_cast<std::size_t>(row)].index);
        } else if (inTimeline && row >= 0 && static_cast<std::size_t>(row) < tracks.size()) {
            const TimelineTrackInfo& track = tracks[static_cast<std::size_t>(row)];
            const float rowTop = trackRow(static_cast<std::size_t>(row));
            bool handled = false;
            for (const TimelineMarkerInfo& marker : markers) {
                if (marker.track != track.index) {
                    continue;
                }
                const float x = timeToX(marker.time);
                const ImVec2 min(x - 6.0F, rowTop + 6.0F);
                const ImVec2 max(x + 6.0F, rowTop + kRowHeight - 6.0F);
                if (pointInRect(mouse, min, max)) {
                    selectMarker(marker.index);
                    if (!isTrackLocked(track.index)) {
                        markerDragActive_ = true;
                        markerDragIndex_ = marker.index;
                        markerDragMouseX_ = mouse.x;
                        markerDragTime_ = marker.time;
                        markerDragPreview_ = marker.time;
                    }
                    handled = true;
                    break;
                }
            }
            if (!handled) {
                for (const TimelineClipInfo& clip : clips) {
                    if (clip.track != track.index) {
                        continue;
                    }
                    const float left = timeToX(clip.start);
                    const float right = std::max(
                        left + kMinClipWidth, timeToX(clip.start + std::max(0.0, clip.duration)));
                    const ImVec2 min(left, rowTop + 3.0F);
                    const ImVec2 max(right, rowTop + kRowHeight - 3.0F);
                    if (pointInRect(mouse, min, max)) {
                        if (ImGui::GetIO().KeyCtrl) {
                            toggleClipSelection(clip.index);
                            handled = true;
                            break;
                        }
                        if (clipSelection_.contains(clip.index) && clipSelection_.size() > 1 &&
                            !isTrackLocked(track.index) && !hasLockedClipSelection()) {
                            selectedClip_ = clip.index;
                            clipDragActive_ = true;
                            clipDragGroup_ = true;
                            clipDragIndex_ = clip.index;
                            clipDragMouseX_ = mouse.x;
                            clipDragStart_ = clip.start;
                            clipDragPreview_ = clip.start;
                            handled = true;
                            break;
                        }
                        selectClip(clip.index);
                        if (isTrackLocked(track.index)) {
                            handled = true;
                            break;
                        }
                        const bool nearLeft = mouse.x <= left + kTrimHandleWidth;
                        const bool nearRight = mouse.x >= right - kTrimHandleWidth;
                        if ((nearLeft || nearRight) && right - left > kTrimHandleWidth * 2.0F) {
                            trimClip_ = clip.index;
                            trimEdge_ = nearLeft ? -1 : 1;
                            trimMouseX_ = mouse.x;
                            trimOriginalStart_ = clip.start;
                            trimOriginalEnd_ = clip.start + std::max(0.0, clip.duration);
                            trimPreviewStart_ = trimOriginalStart_;
                            trimPreviewEnd_ = trimOriginalEnd_;
                            clipDragActive_ = false;
                        } else {
                            clipDragActive_ = true;
                            clipDragGroup_ = false;
                            clipDragIndex_ = clip.index;
                            clipDragMouseX_ = mouse.x;
                            clipDragStart_ = clip.start;
                            clipDragPreview_ = clip.start;
                        }
                        handled = true;
                        break;
                    }
                }
            }
            if (!handled) {
                clearSelection();
            }
        } else {
            clearSelection();
        }
    }

    if (clipDragActive_ && ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
        const double delta =
            static_cast<double>(mouse.x - clipDragMouseX_) / static_cast<double>(pixelsPerSecond_);
        if (clipDragGroup_) {
            double minStart = clipDragStart_;
            for (const TimelineClipInfo& clip : clips) {
                if (isClipSelected(clip.index)) {
                    minStart = std::min(minStart, clip.start);
                }
            }
            const double snapped = snapTime(delta);
            clipDragPreview_ = clipDragStart_ + std::max(snapped, -minStart);
        } else {
            clipDragPreview_ = snapTime(std::max(0.0, clipDragStart_ + delta));
        }
    }
    if (markerDragActive_ && ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
        const double delta = static_cast<double>(mouse.x - markerDragMouseX_) /
                             static_cast<double>(pixelsPerSecond_);
        markerDragPreview_ = snapTime(std::max(0.0, markerDragTime_ + delta));
    }
    if (trimClip_ >= 0 && ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
        const double delta =
            static_cast<double>(mouse.x - trimMouseX_) / static_cast<double>(pixelsPerSecond_);
        if (trimEdge_ < 0) {
            trimPreviewStart_ = snapTime(std::max(0.0, trimOriginalStart_ + delta));
            trimPreviewStart_ = std::min(trimPreviewStart_, trimPreviewEnd_ - kMinTrimDuration);
            trimPreviewStart_ = std::max(0.0, trimPreviewStart_);
        } else {
            trimPreviewEnd_ =
                snapTime(std::max(trimOriginalStart_ + kMinTrimDuration, trimOriginalEnd_ + delta));
            trimPreviewEnd_ = std::max(trimPreviewStart_ + kMinTrimDuration, trimPreviewEnd_);
        }
    }

    if (ImGui::IsMouseReleased(ImGuiMouseButton_Left)) {
        if (trimClip_ >= 0) {
            const TimelineClipInfo* clip = nullptr;
            for (const TimelineClipInfo& candidate : clips) {
                if (candidate.index == trimClip_) {
                    clip = &candidate;
                    break;
                }
            }
            if (clip != nullptr && (trimPreviewStart_ != clip->start ||
                                    trimPreviewEnd_ != clip->start + clip->duration)) {
                std::string error;
                if (!document_.trimClip(clip->index, trimPreviewStart_, trimPreviewEnd_, &error)) {
                    status_ = std::move(error);
                } else {
                    status_.clear();
                }
            }
            trimClip_ = -1;
        }
        if (clipDragActive_) {
            if (clipDragGroup_) {
                const double delta = clipDragPreview_ - clipDragStart_;
                if (std::fabs(delta) > 1e-9) {
                    std::vector<int> indices(clipSelection_.begin(), clipSelection_.end());
                    std::string error;
                    if (!document_.offsetClips(std::move(indices), delta, &error)) {
                        status_ = std::move(error);
                    }
                }
                clipDragGroup_ = false;
            } else {
                const TimelineClipInfo* clip = nullptr;
                for (const TimelineClipInfo& candidate : clips) {
                    if (candidate.index == clipDragIndex_) {
                        clip = &candidate;
                        break;
                    }
                }
                if (clip != nullptr && clipDragPreview_ != clip->start) {
                    std::string error;
                    if (!document_.updateClip(clip->index, clip->displayName, clipDragPreview_,
                                              clip->duration, &error)) {
                        status_ = std::move(error);
                    }
                }
            }
            clipDragActive_ = false;
        }
        if (markerDragActive_) {
            const TimelineMarkerInfo* marker = nullptr;
            for (const TimelineMarkerInfo& candidate : markers) {
                if (candidate.index == markerDragIndex_) {
                    marker = &candidate;
                    break;
                }
            }
            if (marker != nullptr && markerDragPreview_ != marker->time) {
                std::string error;
                if (!document_.updateMarker(marker->index, markerDragPreview_, marker->type,
                                            marker->signal, &error)) {
                    status_ = std::move(error);
                }
            }
            markerDragActive_ = false;
        }
    }

    if (hovered && inRuler && ImGui::IsMouseDown(ImGuiMouseButton_Left) && !clipDragActive_ &&
        trimClip_ < 0 && !markerDragActive_) {
        seekPlayhead(snapTime(xToTime(mouse.x)));
    }

    ImGui::EndChild();
}

} // namespace hbn::editor
