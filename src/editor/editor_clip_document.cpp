#include <hbn/editor/editor_clip_document.hpp>

#include <hbn/animation/animation.hpp>
#include <hbn/animation/humanoid.hpp>
#include <hbn/platform/file_system.hpp>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace hbn::editor {
namespace {

constexpr float kClipTimeEpsilon = 1.0e-4f;

void setError(std::string* error, std::string message) {
    if (error != nullptr) {
        *error = std::move(message);
    }
}

void clearError(std::string* error) {
    if (error != nullptr) {
        error->clear();
    }
}

void addIssue(ClipValidationReport& report, const ClipIssueSeverity severity, std::string code,
              std::string message) {
    report.issues.push_back(ClipValidationIssue{severity, std::move(code), std::move(message)});
}

bool validCurve(const animation::AuthoringCurve& curve, const float length, std::string* error) {
    float previous = -1.0e30f;
    for (const animation::AuthoringKeyframe& key : curve.keys) {
        if (!std::isfinite(key.time) || !std::isfinite(key.value) ||
            !std::isfinite(key.inSlope) || !std::isfinite(key.outSlope) ||
            !std::isfinite(key.inWeight) || !std::isfinite(key.outWeight)) {
            setError(error, "curve key contains a non-finite value");
            return false;
        }
        if (key.time < -kClipTimeEpsilon || key.time > length + kClipTimeEpsilon) {
            setError(error, "curve key time is outside the clip");
            return false;
        }
        if (key.time < previous) {
            setError(error, "curve keys are not sorted by time");
            return false;
        }
        previous = key.time;
    }
    return true;
}

bool validBoneChannel(const animation::AuthoringBoneChannel& bone, const float length,
                      std::string* error) {
    if (bone.boneIndex < 0) {
        setError(error, "bone channel index must be non-negative");
        return false;
    }
    for (const animation::AuthoringCurve& curve : bone.position) {
        if (!validCurve(curve, length, error)) return false;
    }
    for (const animation::AuthoringCurve& curve : bone.rotation) {
        if (!validCurve(curve, length, error)) return false;
    }
    for (const animation::AuthoringCurve& curve : bone.scale) {
        if (!validCurve(curve, length, error)) return false;
    }
    return true;
}

bool validHumanoidCurves(const animation::AuthoringHumanoid& humanoid, const float length,
                         std::string* error) {
    if (humanoid.muscles.size() > 95) {
        setError(error, "humanoid clip has more than 95 muscle curves");
        return false;
    }
    for (const animation::AuthoringCurve& curve : humanoid.muscles) {
        if (!validCurve(curve, length, error)) return false;
    }
    for (std::size_t index = 0; index < 3; ++index) {
        if (!validCurve(humanoid.rootT[index], length, error) ||
            !validCurve(humanoid.leftFootT[index], length, error) ||
            !validCurve(humanoid.rightFootT[index], length, error) ||
            !validCurve(humanoid.leftHandT[index], length, error) ||
            !validCurve(humanoid.rightHandT[index], length, error)) {
            return false;
        }
    }
    for (std::size_t index = 0; index < 4; ++index) {
        if (!validCurve(humanoid.rootQ[index], length, error) ||
            !validCurve(humanoid.leftFootQ[index], length, error) ||
            !validCurve(humanoid.rightFootQ[index], length, error) ||
            !validCurve(humanoid.leftHandQ[index], length, error) ||
            !validCurve(humanoid.rightHandQ[index], length, error)) {
            return false;
        }
    }
    return true;
}

bool validNormalizedTime(const float time) {
    return std::isfinite(time) && time >= 0.0f && time <= 1.0f;
}

} // namespace

bool ClipValidationReport::ok() const noexcept { return errorCount() == 0; }

std::size_t ClipValidationReport::errorCount() const noexcept {
    return static_cast<std::size_t>(std::count_if(issues.begin(), issues.end(), [](const auto& issue) {
        return issue.severity == ClipIssueSeverity::Error;
    }));
}

std::size_t ClipValidationReport::warningCount() const noexcept {
    return static_cast<std::size_t>(std::count_if(issues.begin(), issues.end(), [](const auto& issue) {
        return issue.severity == ClipIssueSeverity::Warning;
    }));
}

struct ClipDocument::Impl {
    animation::AuthoringClip clip;
    std::string path;
    std::size_t undoLimit = 64;
    std::vector<animation::AuthoringClip> undo;
    std::vector<animation::AuthoringClip> redo;
    bool open = false;
    bool dirty = false;

    bool beginEdit(std::string* error) {
        if (!open) {
            setError(error, "no clip document is open");
            return false;
        }
        if (undoLimit > 0) {
            undo.push_back(clip);
            if (undo.size() > undoLimit) {
                undo.erase(undo.begin());
            }
        }
        redo.clear();
        return true;
    }

    void commit() { dirty = true; }
};

ClipDocument::ClipDocument(const std::size_t undoLimit) : impl_(std::make_unique<Impl>()) {
    impl_->undoLimit = undoLimit;
}

ClipDocument::~ClipDocument() = default;

ClipDocument::ClipDocument(ClipDocument&&) noexcept = default;

ClipDocument& ClipDocument::operator=(ClipDocument&&) noexcept = default;

bool ClipDocument::createNew(const float length, const bool looping, std::string* error) {
    if (!std::isfinite(length) || length < 0.0f) {
        setError(error, "clip length must be finite and non-negative");
        return false;
    }
    animation::AuthoringClip clip;
    clip.length = length;
    clip.looping = looping;
    clip.averageSpeed = 1.0f;
    impl_->clip = std::move(clip);
    impl_->path.clear();
    impl_->undo.clear();
    impl_->redo.clear();
    impl_->open = true;
    impl_->dirty = false;
    clearError(error);
    return true;
}

bool ClipDocument::loadFromBytes(const std::span<const std::byte> bytes, bool* wasCompressed,
                                 std::string* error) {
    animation::AuthoringClip clip;
    bool compressed = false;
    std::string decodeError;
    if (!animation::decodeAuthoringClip(bytes, clip, &compressed, &decodeError)) {
        setError(error, decodeError);
        return false;
    }
    impl_->clip = std::move(clip);
    impl_->path.clear();
    impl_->undo.clear();
    impl_->redo.clear();
    impl_->open = true;
    impl_->dirty = false;
    if (wasCompressed != nullptr) {
        *wasCompressed = compressed;
    }
    clearError(error);
    return true;
}

bool ClipDocument::loadFromFile(const std::string_view path, platform::IFileSystem& files,
                                bool* wasCompressed, std::string* error) {
    if (path.empty()) {
        setError(error, "clip file path is empty");
        return false;
    }
    const auto bytes = files.readFile(path);
    if (!bytes) {
        setError(error, "failed to read clip file: " + bytes.error());
        return false;
    }
    if (!loadFromBytes(bytes.value(), wasCompressed, error)) {
        return false;
    }
    impl_->path = std::string(path);
    clearError(error);
    return true;
}

bool ClipDocument::toBytes(const bool compressed, std::vector<std::byte>& out,
                           std::string* error) const {
    if (!impl_->open) {
        setError(error, "no clip document is open");
        return false;
    }
    if (!animation::encodeAuthoringClip(impl_->clip, compressed, out, error)) {
        return false;
    }
    return true;
}

bool ClipDocument::saveToFile(const std::string_view path, platform::IFileSystem& files,
                              const bool compressed, std::string* error) const {
    std::vector<std::byte> bytes;
    if (!toBytes(compressed, bytes, error)) {
        return false;
    }
    const std::string target(path);
    const std::string temporary = target + ".tmp";
    if (const auto write = files.writeFile(temporary, bytes); !write) {
        setError(error, "failed to write clip file: " + write.error());
        return false;
    }
    if (const auto replace = files.replaceFile(temporary, target); !replace) {
        (void)files.removeFile(temporary);
        setError(error, "failed to replace clip file: " + replace.error());
        return false;
    }
    impl_->path = target;
    impl_->dirty = false;
    clearError(error);
    return true;
}

bool ClipDocument::isOpen() const noexcept { return impl_ != nullptr && impl_->open; }

bool ClipDocument::isDirty() const noexcept { return impl_ != nullptr && impl_->dirty; }

const std::string& ClipDocument::path() const noexcept { return impl_->path; }

ClipDocumentSummary ClipDocument::summary() const {
    ClipDocumentSummary result;
    result.humanoid = impl_->clip.humanoid;
    result.length = impl_->clip.length;
    result.bones = impl_->clip.bones.size();
    result.properties = impl_->clip.properties.size();
    result.morphs = impl_->clip.morphs.size();
    result.events = impl_->clip.events.size();
    result.muscles = impl_->clip.humanoidData.muscles.size();
    return result;
}

const animation::AuthoringClip& ClipDocument::clip() const noexcept { return impl_->clip; }

bool ClipDocument::canUndo() const noexcept { return !impl_->undo.empty(); }

bool ClipDocument::canRedo() const noexcept { return !impl_->redo.empty(); }

bool ClipDocument::undo() {
    if (impl_->undo.empty()) {
        return false;
    }
    impl_->redo.push_back(impl_->clip);
    impl_->clip = std::move(impl_->undo.back());
    impl_->undo.pop_back();
    impl_->dirty = true;
    return true;
}

bool ClipDocument::redo() {
    if (impl_->redo.empty()) {
        return false;
    }
    if (impl_->undoLimit > 0) {
        impl_->undo.push_back(impl_->clip);
        if (impl_->undo.size() > impl_->undoLimit) {
            impl_->undo.erase(impl_->undo.begin());
        }
    }
    impl_->clip = std::move(impl_->redo.back());
    impl_->redo.pop_back();
    impl_->dirty = true;
    return true;
}

void ClipDocument::clearEditHistory() {
    impl_->undo.clear();
    impl_->redo.clear();
}

bool ClipDocument::setLength(const float length, std::string* error) {
    if (!std::isfinite(length) || length < 0.0f) {
        setError(error, "clip length must be finite and non-negative");
        return false;
    }
    if (!impl_->beginEdit(error)) {
        return false;
    }
    impl_->clip.length = length;
    impl_->commit();
    clearError(error);
    return true;
}

bool ClipDocument::setLooping(const bool looping, std::string* error) {
    if (!impl_->beginEdit(error)) {
        return false;
    }
    impl_->clip.looping = looping;
    impl_->commit();
    clearError(error);
    return true;
}

bool ClipDocument::setAverageSpeed(const float speed, std::string* error) {
    if (!std::isfinite(speed)) {
        setError(error, "clip average speed must be finite");
        return false;
    }
    if (!impl_->beginEdit(error)) {
        return false;
    }
    impl_->clip.averageSpeed = speed;
    impl_->commit();
    clearError(error);
    return true;
}

int ClipDocument::addBoneChannel(const int boneIndex, const bool position, const bool rotation,
                                 const bool scale, std::string* error) {
    if (boneIndex < 0) {
        setError(error, "bone channel index must be non-negative");
        return -1;
    }
    for (const animation::AuthoringBoneChannel& bone : impl_->clip.bones) {
        if (bone.boneIndex == boneIndex) {
            setError(error, "bone channel already exists");
            return -1;
        }
    }
    if (!impl_->beginEdit(error)) {
        return -1;
    }
    animation::AuthoringBoneChannel channel;
    channel.boneIndex = boneIndex;
    channel.hasPosition = position;
    channel.hasRotation = rotation;
    channel.hasScale = scale;
    impl_->clip.bones.push_back(std::move(channel));
    impl_->commit();
    clearError(error);
    return static_cast<int>(impl_->clip.bones.size()) - 1;
}

bool ClipDocument::removeBoneChannel(const int index, std::string* error) {
    if (index < 0 || static_cast<std::size_t>(index) >= impl_->clip.bones.size()) {
        setError(error, "bone channel index is out of range");
        return false;
    }
    if (!impl_->beginEdit(error)) {
        return false;
    }
    impl_->clip.bones.erase(impl_->clip.bones.begin() + index);
    impl_->commit();
    clearError(error);
    return true;
}

bool ClipDocument::setBoneChannel(const int index, animation::AuthoringBoneChannel channel,
                                  std::string* error) {
    if (index < 0 || static_cast<std::size_t>(index) >= impl_->clip.bones.size()) {
        setError(error, "bone channel index is out of range");
        return false;
    }
    if (channel.boneIndex < 0) {
        setError(error, "bone channel index must be non-negative");
        return false;
    }
    for (std::size_t other = 0; other < impl_->clip.bones.size(); ++other) {
        if (static_cast<int>(other) != index &&
            impl_->clip.bones[other].boneIndex == channel.boneIndex) {
            setError(error, "bone channel already exists");
            return false;
        }
    }
    if (!validBoneChannel(channel, impl_->clip.length, error)) {
        return false;
    }
    if (!impl_->beginEdit(error)) {
        return false;
    }
    impl_->clip.bones[static_cast<std::size_t>(index)] = std::move(channel);
    impl_->commit();
    clearError(error);
    return true;
}

int ClipDocument::addPropertyChannel(const std::uint64_t path, const std::uint64_t attribute,
                                     std::string* error) {
    for (const animation::AuthoringPropertyChannel& property : impl_->clip.properties) {
        if (property.path == path && property.attribute == attribute) {
            setError(error, "property channel already exists");
            return -1;
        }
    }
    if (!impl_->beginEdit(error)) {
        return -1;
    }
    animation::AuthoringPropertyChannel channel;
    channel.path = path;
    channel.attribute = attribute;
    impl_->clip.properties.push_back(std::move(channel));
    impl_->commit();
    clearError(error);
    return static_cast<int>(impl_->clip.properties.size()) - 1;
}

bool ClipDocument::removePropertyChannel(const int index, std::string* error) {
    if (index < 0 || static_cast<std::size_t>(index) >= impl_->clip.properties.size()) {
        setError(error, "property channel index is out of range");
        return false;
    }
    if (!impl_->beginEdit(error)) {
        return false;
    }
    impl_->clip.properties.erase(impl_->clip.properties.begin() + index);
    impl_->commit();
    clearError(error);
    return true;
}

bool ClipDocument::setPropertyChannel(const int index,
                                      animation::AuthoringPropertyChannel channel,
                                      std::string* error) {
    if (index < 0 || static_cast<std::size_t>(index) >= impl_->clip.properties.size()) {
        setError(error, "property channel index is out of range");
        return false;
    }
    if (!validCurve(channel.curve, impl_->clip.length, error)) {
        return false;
    }
    if (!impl_->beginEdit(error)) {
        return false;
    }
    impl_->clip.properties[static_cast<std::size_t>(index)] = std::move(channel);
    impl_->commit();
    clearError(error);
    return true;
}

int ClipDocument::addMorphChannel(const std::uint32_t morphIndex, std::string* error) {
    for (const animation::AuthoringMorphChannel& morph : impl_->clip.morphs) {
        if (morph.morphIndex == morphIndex) {
            setError(error, "morph channel already exists");
            return -1;
        }
    }
    if (!impl_->beginEdit(error)) {
        return -1;
    }
    animation::AuthoringMorphChannel channel;
    channel.morphIndex = morphIndex;
    impl_->clip.morphs.push_back(std::move(channel));
    impl_->commit();
    clearError(error);
    return static_cast<int>(impl_->clip.morphs.size()) - 1;
}

bool ClipDocument::removeMorphChannel(const int index, std::string* error) {
    if (index < 0 || static_cast<std::size_t>(index) >= impl_->clip.morphs.size()) {
        setError(error, "morph channel index is out of range");
        return false;
    }
    if (!impl_->beginEdit(error)) {
        return false;
    }
    impl_->clip.morphs.erase(impl_->clip.morphs.begin() + index);
    impl_->commit();
    clearError(error);
    return true;
}

bool ClipDocument::setMorphChannel(const int index, animation::AuthoringMorphChannel channel,
                                   std::string* error) {
    if (index < 0 || static_cast<std::size_t>(index) >= impl_->clip.morphs.size()) {
        setError(error, "morph channel index is out of range");
        return false;
    }
    if (!validCurve(channel.curve, impl_->clip.length, error)) {
        return false;
    }
    if (!impl_->beginEdit(error)) {
        return false;
    }
    impl_->clip.morphs[static_cast<std::size_t>(index)] = std::move(channel);
    impl_->commit();
    clearError(error);
    return true;
}

int ClipDocument::addEvent(const float normalizedTime, const std::uint64_t nameHash,
                           std::string* error) {
    if (!validNormalizedTime(normalizedTime)) {
        setError(error, "event normalized time must be finite and within [0, 1]");
        return -1;
    }
    if (!impl_->beginEdit(error)) {
        return -1;
    }
    impl_->clip.events.push_back(animation::AuthoringEvent{normalizedTime, nameHash});
    impl_->commit();
    clearError(error);
    return static_cast<int>(impl_->clip.events.size()) - 1;
}

bool ClipDocument::removeEvent(const int index, std::string* error) {
    if (index < 0 || static_cast<std::size_t>(index) >= impl_->clip.events.size()) {
        setError(error, "event index is out of range");
        return false;
    }
    if (!impl_->beginEdit(error)) {
        return false;
    }
    impl_->clip.events.erase(impl_->clip.events.begin() + index);
    impl_->commit();
    clearError(error);
    return true;
}

bool ClipDocument::setEvent(const int index, animation::AuthoringEvent event,
                            std::string* error) {
    if (index < 0 || static_cast<std::size_t>(index) >= impl_->clip.events.size()) {
        setError(error, "event index is out of range");
        return false;
    }
    if (!validNormalizedTime(event.normalizedTime)) {
        setError(error, "event normalized time must be finite and within [0, 1]");
        return false;
    }
    if (!impl_->beginEdit(error)) {
        return false;
    }
    impl_->clip.events[static_cast<std::size_t>(index)] = event;
    impl_->commit();
    clearError(error);
    return true;
}

bool ClipDocument::setHumanoidData(const bool enabled, animation::AuthoringHumanoid data,
                                   std::string* error) {
    if (data.muscles.size() > 95) {
        setError(error, "humanoid clip has more than 95 muscle curves");
        return false;
    }
    if (!validHumanoidCurves(data, impl_->clip.length, error)) {
        return false;
    }
    if (!impl_->beginEdit(error)) {
        return false;
    }
    impl_->clip.humanoid = enabled;
    if (enabled) {
        impl_->clip.humanoidData = std::move(data);
    } else {
        impl_->clip.humanoidData = {};
    }
    impl_->commit();
    clearError(error);
    return true;
}

bool ClipDocument::setMuscleCurve(const int index, animation::AuthoringCurve curve,
                                  std::string* error) {
    if (!impl_->clip.humanoid) {
        setError(error, "clip is not a humanoid clip");
        return false;
    }
    if (index < 0 || index >= 95) {
        setError(error, "muscle index must be within [0, 94]");
        return false;
    }
    if (!validCurve(curve, impl_->clip.length, error)) {
        return false;
    }
    if (!impl_->beginEdit(error)) {
        return false;
    }
    auto& muscles = impl_->clip.humanoidData.muscles;
    if (static_cast<std::size_t>(index) >= muscles.size()) {
        muscles.resize(static_cast<std::size_t>(index) + 1);
    }
    muscles[static_cast<std::size_t>(index)] = std::move(curve);
    impl_->commit();
    clearError(error);
    return true;
}

bool ClipDocument::previewPose(const animation::Skeleton& skeleton, const float time,
                               animation::Pose& pose,
                               const animation::HumanoidAvatar* avatar,
                               std::string* error) const {
    if (!impl_->open) {
        setError(error, "no clip document is open");
        return false;
    }
    std::vector<std::byte> bytes;
    if (!animation::encodeAuthoringClip(impl_->clip, false, bytes, error)) {
        return false;
    }
    const std::span<const std::byte> data(bytes.data(), bytes.size());
    const std::unique_ptr<animation::AnimationClip> clip =
        animation::AnimationClip::decode(data, error);
    if (clip == nullptr) {
        return false;
    }
    std::unique_ptr<animation::AnimationClip::Sampler> sampler =
        avatar != nullptr ? clip->makeSampler(skeleton, avatar, error)
                          : clip->makeSampler(skeleton, error);
    if (sampler == nullptr) {
        return false;
    }
    return clip->sample(*sampler, time, pose, error);
}

bool ClipDocument::validate(ClipValidationReport& report) const {
    report.issues.clear();
    if (!impl_->open) {
        addIssue(report, ClipIssueSeverity::Error, "no-document", "no clip document is open");
        return false;
    }
    const animation::AuthoringClip& clip = impl_->clip;
    if (!std::isfinite(clip.length) || clip.length < 0.0f) {
        addIssue(report, ClipIssueSeverity::Error, "invalid-length",
                 "clip length must be finite and non-negative");
    }
    if (!std::isfinite(clip.averageSpeed)) {
        addIssue(report, ClipIssueSeverity::Error, "invalid-speed",
                 "average speed must be finite");
    }
    std::vector<int> boneIndices;
    for (std::size_t index = 0; index < clip.bones.size(); ++index) {
        const animation::AuthoringBoneChannel& bone = clip.bones[index];
        std::string curveError;
        if (!validBoneChannel(bone, clip.length, &curveError)) {
            addIssue(report, ClipIssueSeverity::Error, "invalid-bone",
                     "bone channel " + std::to_string(index) + ": " + curveError);
        }
        if (std::find(boneIndices.begin(), boneIndices.end(), bone.boneIndex) !=
            boneIndices.end()) {
            addIssue(report, ClipIssueSeverity::Error, "duplicate-bone",
                     "bone index " + std::to_string(bone.boneIndex) + " is duplicated");
        } else {
            boneIndices.push_back(bone.boneIndex);
        }
        if (!bone.hasPosition && !bone.hasRotation && !bone.hasScale) {
            addIssue(report, ClipIssueSeverity::Warning, "empty-bone-channel",
                     "bone channel " + std::to_string(index) + " has no enabled components");
        }
    }
    for (std::size_t index = 0; index < clip.properties.size(); ++index) {
        std::string curveError;
        if (!validCurve(clip.properties[index].curve, clip.length, &curveError)) {
            addIssue(report, ClipIssueSeverity::Error, "invalid-property",
                     "property channel " + std::to_string(index) + ": " + curveError);
        }
    }
    for (std::size_t index = 0; index < clip.morphs.size(); ++index) {
        std::string curveError;
        if (!validCurve(clip.morphs[index].curve, clip.length, &curveError)) {
            addIssue(report, ClipIssueSeverity::Error, "invalid-morph",
                     "morph channel " + std::to_string(index) + ": " + curveError);
        }
    }
    for (std::size_t index = 0; index < clip.events.size(); ++index) {
        if (!validNormalizedTime(clip.events[index].normalizedTime)) {
            addIssue(report, ClipIssueSeverity::Error, "invalid-event",
                     "event " + std::to_string(index) + " has an invalid normalized time");
        }
    }
    if (clip.humanoid) {
        std::string humanoidError;
        if (!validHumanoidCurves(clip.humanoidData, clip.length, &humanoidError)) {
            addIssue(report, ClipIssueSeverity::Error, "invalid-humanoid", humanoidError);
        }
    } else if (!clip.humanoidData.muscles.empty()) {
        addIssue(report, ClipIssueSeverity::Warning, "ignored-humanoid-data",
                 "humanoid curves are present but the clip is not marked humanoid");
    }
    if (!clip.humanoid && clip.bones.empty() && clip.properties.empty() && clip.morphs.empty()) {
        addIssue(report, ClipIssueSeverity::Warning, "empty-clip",
                 "clip has no animation channels");
    }
    return report.ok();
}

} // namespace hbn::editor
