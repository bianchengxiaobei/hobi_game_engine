#include <hbn/editor/editor_avatar_mask_document.hpp>

#include <hbn/platform/file_system.hpp>

#if defined(HBN_EDITOR_HAS_PARCEL_JSON)
#include <parcel/assets/json.hpp>
#endif

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace hbn::editor {
namespace {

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

void addIssue(AvatarMaskValidationReport& report, const AvatarMaskIssueSeverity severity,
              std::string code, std::string message) {
    report.issues.push_back(
        AvatarMaskValidationIssue{severity, std::move(code), std::move(message)});
}

std::string lower(std::string_view text) {
    std::string result(text);
    std::transform(result.begin(), result.end(), result.begin(), [](const char value) {
        return static_cast<char>(std::tolower(static_cast<unsigned char>(value)));
    });
    return result;
}

void appendQuoted(std::string& out, std::string_view text) {
    out.push_back('"');
    for (const char value : text) {
        if (value == '"' || value == '\\') {
            out.push_back('\\');
        }
        out.push_back(value);
    }
    out.push_back('"');
}

void appendWeight(std::string& out, const float weight) {
    char buffer[32];
    std::snprintf(buffer, sizeof(buffer), "%.9g", static_cast<double>(weight));
    out += buffer;
}

bool validWeight(const float weight) {
    return std::isfinite(weight) && weight >= 0.0f && weight <= 1.0f;
}

#if defined(HBN_EDITOR_HAS_PARCEL_JSON)
using Json = parcel::assets::JsonValue;

bool readString(const Json& value, std::string& out, std::string_view path, std::string* error) {
    if (!value.IsString()) {
        setError(error, std::string(path) + " must be a string");
        return false;
    }
    out = value.string_value;
    return true;
}

bool readFloat(const Json& value, float& out, std::string_view path, std::string* error) {
    if (!value.IsNumber() || !std::isfinite(value.number_value)) {
        setError(error, std::string(path) + " must be a finite number");
        return false;
    }
    out = static_cast<float>(value.number_value);
    return true;
}

bool readInt(const Json& value, int& out, std::string_view path, std::string* error) {
    if (!value.IsNumber() || !std::isfinite(value.number_value) ||
        std::floor(value.number_value) != value.number_value) {
        setError(error, std::string(path) + " must be an integer");
        return false;
    }
    out = static_cast<int>(value.number_value);
    return true;
}
#endif

} // namespace

bool AvatarMaskValidationReport::ok() const noexcept { return errorCount() == 0; }

std::size_t AvatarMaskValidationReport::errorCount() const noexcept {
    return static_cast<std::size_t>(std::count_if(issues.begin(), issues.end(), [](const auto& issue) {
        return issue.severity == AvatarMaskIssueSeverity::Error;
    }));
}

std::size_t AvatarMaskValidationReport::warningCount() const noexcept {
    return static_cast<std::size_t>(std::count_if(issues.begin(), issues.end(), [](const auto& issue) {
        return issue.severity == AvatarMaskIssueSeverity::Warning;
    }));
}

struct AvatarMaskDocument::Impl {
    struct Snapshot {
        std::string name;
        std::vector<AvatarMaskBone> bones;
    };

    std::string name = "AvatarMask";
    std::vector<AvatarMaskBone> bones;
    std::string path;
    std::size_t undoLimit = 64;
    std::vector<Snapshot> undo;
    std::vector<Snapshot> redo;
    bool open = false;
    bool dirty = false;

    bool beginEdit(std::string* error) {
        if (!open) {
            setError(error, "no avatar mask document is open");
            return false;
        }
        if (undoLimit > 0) {
            undo.push_back(Snapshot{name, bones});
            if (undo.size() > undoLimit) {
                undo.erase(undo.begin());
            }
        }
        redo.clear();
        return true;
    }

    void commit() { dirty = true; }

    void restore(const Snapshot& snapshot) {
        name = snapshot.name;
        bones = snapshot.bones;
    }
};

AvatarMaskDocument::AvatarMaskDocument(const std::size_t undoLimit)
    : impl_(std::make_unique<Impl>()) {
    impl_->undoLimit = undoLimit;
}

AvatarMaskDocument::~AvatarMaskDocument() = default;

AvatarMaskDocument::AvatarMaskDocument(AvatarMaskDocument&&) noexcept = default;

AvatarMaskDocument& AvatarMaskDocument::operator=(AvatarMaskDocument&&) noexcept = default;

bool AvatarMaskDocument::createNew(std::string name, std::string* error) {
    if (name.empty()) {
        name = "AvatarMask";
    }
    impl_->name = std::move(name);
    impl_->bones.clear();
    impl_->path.clear();
    impl_->undo.clear();
    impl_->redo.clear();
    impl_->open = true;
    impl_->dirty = false;
    clearError(error);
    return true;
}

bool AvatarMaskDocument::loadFromText(const std::string_view text, std::string* error) {
#if !defined(HBN_EDITOR_HAS_PARCEL_JSON)
    (void)text;
    setError(error, "Parcel JSON runtime is unavailable");
    return false;
#else
    auto parsed = parcel::assets::ParseJson(text);
    if (!parsed) {
        setError(error, "avatar mask JSON: " + parsed.GetError().ToString());
        return false;
    }
    const Json& root = parsed.Value();
    if (!root.IsObject()) {
        setError(error, "avatar mask root must be an object");
        return false;
    }
    if (const Json* version = root.Find("version")) {
        int value = 0;
        if (!readInt(*version, value, "version", error) || value != 1) {
            setError(error, "avatar mask version must be 1");
            return false;
        }
    }
    std::string name = "AvatarMask";
    if (const Json* nameValue = root.Find("name")) {
        if (!readString(*nameValue, name, "name", error)) {
            return false;
        }
    }
    std::vector<AvatarMaskBone> bones;
    if (const Json* boneArray = root.Find("bones")) {
        if (!boneArray->IsArray()) {
            setError(error, "bones must be an array");
            return false;
        }
        for (std::size_t index = 0; index < boneArray->array_value.size(); ++index) {
            const Json& object = boneArray->array_value[index];
            if (!object.IsObject()) {
                setError(error, "bones[" + std::to_string(index) + "] must be an object");
                return false;
            }
            AvatarMaskBone bone;
            const Json* boneName = object.Find("name");
            if (boneName == nullptr ||
                !readString(*boneName, bone.name, "bones[" + std::to_string(index) + "].name",
                            error)) {
                return false;
            }
            if (bone.name.empty()) {
                setError(error, "avatar mask bone name must not be empty");
                return false;
            }
            if (const Json* weight = object.Find("weight")) {
                if (!readFloat(*weight, bone.weight,
                               "bones[" + std::to_string(index) + "].weight", error)) {
                    return false;
                }
            }
            if (!validWeight(bone.weight)) {
                setError(error, "avatar mask bone weight must be within [0, 1]");
                return false;
            }
            bones.push_back(std::move(bone));
        }
    } else if (const Json* weights = root.Find("boneWeights")) {
        if (!weights->IsArray()) {
            setError(error, "boneWeights must be an array");
            return false;
        }
        for (std::size_t index = 0; index < weights->array_value.size(); ++index) {
            AvatarMaskBone bone;
            bone.name = "Bone" + std::to_string(index);
            if (!readFloat(weights->array_value[index], bone.weight,
                           "boneWeights[" + std::to_string(index) + "]", error)) {
                return false;
            }
            if (!validWeight(bone.weight)) {
                setError(error, "avatar mask bone weight must be within [0, 1]");
                return false;
            }
            bones.push_back(std::move(bone));
        }
    } else {
        setError(error, "avatar mask has no bones or boneWeights");
        return false;
    }
    impl_->name = std::move(name);
    impl_->bones = std::move(bones);
    impl_->path.clear();
    impl_->undo.clear();
    impl_->redo.clear();
    impl_->open = true;
    impl_->dirty = false;
    clearError(error);
    return true;
#endif
}

bool AvatarMaskDocument::loadFromFile(const std::string_view path, platform::IFileSystem& files,
                                      std::string* error) {
    if (path.empty()) {
        setError(error, "avatar mask path is empty");
        return false;
    }
    const auto bytes = files.readFile(path);
    if (!bytes) {
        setError(error, "failed to read avatar mask: " + bytes.error());
        return false;
    }
    const std::string_view text(reinterpret_cast<const char*>(bytes.value().data()),
                                bytes.value().size());
    if (!loadFromText(text, error)) {
        return false;
    }
    impl_->path = std::string(path);
    clearError(error);
    return true;
}

std::string AvatarMaskDocument::toText() const {
    if (!impl_->open) {
        return {};
    }
    std::string out;
    out.reserve(256 + impl_->bones.size() * 48);
    out += "{\"version\":1,\"name\":";
    appendQuoted(out, impl_->name);
    out += ",\"boneWeights\":[";
    for (std::size_t index = 0; index < impl_->bones.size(); ++index) {
        if (index != 0) out.push_back(',');
        appendWeight(out, impl_->bones[index].weight);
    }
    out += "],\"bones\":[";
    for (std::size_t index = 0; index < impl_->bones.size(); ++index) {
        if (index != 0) out.push_back(',');
        out += "{\"name\":";
        appendQuoted(out, impl_->bones[index].name);
        out += ",\"weight\":";
        appendWeight(out, impl_->bones[index].weight);
        out.push_back('}');
    }
    out += "]}";
    return out;
}

bool AvatarMaskDocument::saveToFile(const std::string_view path, platform::IFileSystem& files,
                                    std::string* error) const {
    if (!impl_->open) {
        setError(error, "no avatar mask document is open");
        return false;
    }
    const std::string text = toText();
    const std::string target(path);
    const std::string temporary = target + ".tmp";
    const auto bytes = std::span<const std::byte>(reinterpret_cast<const std::byte*>(text.data()),
                                                  text.size());
    if (const auto write = files.writeFile(temporary, bytes); !write) {
        setError(error, "failed to write avatar mask: " + write.error());
        return false;
    }
    if (const auto replace = files.replaceFile(temporary, target); !replace) {
        (void)files.removeFile(temporary);
        setError(error, "failed to replace avatar mask: " + replace.error());
        return false;
    }
    impl_->path = target;
    impl_->dirty = false;
    clearError(error);
    return true;
}

bool AvatarMaskDocument::isOpen() const noexcept { return impl_ != nullptr && impl_->open; }

bool AvatarMaskDocument::isDirty() const noexcept { return impl_ != nullptr && impl_->dirty; }

const std::string& AvatarMaskDocument::path() const noexcept { return impl_->path; }

const std::string& AvatarMaskDocument::name() const noexcept { return impl_->name; }

const std::vector<AvatarMaskBone>& AvatarMaskDocument::bones() const noexcept {
    return impl_->bones;
}

bool AvatarMaskDocument::canUndo() const noexcept { return !impl_->undo.empty(); }

bool AvatarMaskDocument::canRedo() const noexcept { return !impl_->redo.empty(); }

bool AvatarMaskDocument::undo() {
    if (impl_->undo.empty()) {
        return false;
    }
    impl_->redo.push_back(Impl::Snapshot{impl_->name, impl_->bones});
    impl_->restore(impl_->undo.back());
    impl_->undo.pop_back();
    impl_->dirty = true;
    return true;
}

bool AvatarMaskDocument::redo() {
    if (impl_->redo.empty()) {
        return false;
    }
    if (impl_->undoLimit > 0) {
        impl_->undo.push_back(Impl::Snapshot{impl_->name, impl_->bones});
        if (impl_->undo.size() > impl_->undoLimit) {
            impl_->undo.erase(impl_->undo.begin());
        }
    }
    impl_->restore(impl_->redo.back());
    impl_->redo.pop_back();
    impl_->dirty = true;
    return true;
}

void AvatarMaskDocument::clearEditHistory() {
    impl_->undo.clear();
    impl_->redo.clear();
}

bool AvatarMaskDocument::setName(std::string name, std::string* error) {
    if (name.empty()) {
        setError(error, "avatar mask name must not be empty");
        return false;
    }
    if (!impl_->beginEdit(error)) {
        return false;
    }
    impl_->name = std::move(name);
    impl_->commit();
    clearError(error);
    return true;
}

int AvatarMaskDocument::addBone(std::string name, const float weight, std::string* error) {
    if (name.empty()) {
        setError(error, "bone name must not be empty");
        return -1;
    }
    if (!validWeight(weight)) {
        setError(error, "bone weight must be within [0, 1]");
        return -1;
    }
    if (!impl_->beginEdit(error)) {
        return -1;
    }
    impl_->bones.push_back(AvatarMaskBone{std::move(name), weight});
    impl_->commit();
    clearError(error);
    return static_cast<int>(impl_->bones.size()) - 1;
}

bool AvatarMaskDocument::removeBone(const int index, std::string* error) {
    if (index < 0 || static_cast<std::size_t>(index) >= impl_->bones.size()) {
        setError(error, "bone index is out of range");
        return false;
    }
    if (!impl_->beginEdit(error)) {
        return false;
    }
    impl_->bones.erase(impl_->bones.begin() + index);
    impl_->commit();
    clearError(error);
    return true;
}

bool AvatarMaskDocument::setBone(const int index, std::string name, const float weight,
                                 std::string* error) {
    if (index < 0 || static_cast<std::size_t>(index) >= impl_->bones.size()) {
        setError(error, "bone index is out of range");
        return false;
    }
    if (name.empty()) {
        setError(error, "bone name must not be empty");
        return false;
    }
    if (!validWeight(weight)) {
        setError(error, "bone weight must be within [0, 1]");
        return false;
    }
    for (std::size_t other = 0; other < impl_->bones.size(); ++other) {
        if (static_cast<int>(other) != index && impl_->bones[other].name == name) {
            setError(error, "bone name must be unique");
            return false;
        }
    }
    if (!impl_->beginEdit(error)) {
        return false;
    }
    impl_->bones[static_cast<std::size_t>(index)] = AvatarMaskBone{std::move(name), weight};
    impl_->commit();
    clearError(error);
    return true;
}

bool AvatarMaskDocument::setBoneWeight(const int index, const float weight, std::string* error) {
    if (index < 0 || static_cast<std::size_t>(index) >= impl_->bones.size()) {
        setError(error, "bone index is out of range");
        return false;
    }
    if (!validWeight(weight)) {
        setError(error, "bone weight must be within [0, 1]");
        return false;
    }
    if (!impl_->beginEdit(error)) {
        return false;
    }
    impl_->bones[static_cast<std::size_t>(index)].weight = weight;
    impl_->commit();
    clearError(error);
    return true;
}

void AvatarMaskDocument::applyUpperBodyPreset() {
    if (!impl_->beginEdit(nullptr)) return;
    for (AvatarMaskBone& bone : impl_->bones) {
        const std::string value = lower(bone.name);
        const bool lowerBody = value.find("leg") != std::string::npos ||
                               value.find("foot") != std::string::npos ||
                               value.find("toe") != std::string::npos ||
                               value == "hips" || value == "root";
        bone.weight = lowerBody ? 0.0f : 1.0f;
    }
    impl_->commit();
}

void AvatarMaskDocument::applyLowerBodyPreset() {
    if (!impl_->beginEdit(nullptr)) return;
    for (AvatarMaskBone& bone : impl_->bones) {
        const std::string value = lower(bone.name);
        const bool upperBody = value.find("spine") != std::string::npos ||
                               value.find("chest") != std::string::npos ||
                               value.find("neck") != std::string::npos ||
                               value.find("head") != std::string::npos ||
                               value.find("arm") != std::string::npos ||
                               value.find("hand") != std::string::npos ||
                               value.find("finger") != std::string::npos;
        bone.weight = upperBody ? 0.0f : 1.0f;
    }
    impl_->commit();
}

void AvatarMaskDocument::applyLeftSidePreset() {
    if (!impl_->beginEdit(nullptr)) return;
    for (AvatarMaskBone& bone : impl_->bones) {
        bone.weight = lower(bone.name).find("right") == std::string::npos ? 1.0f : 0.0f;
    }
    impl_->commit();
}

void AvatarMaskDocument::applyRightSidePreset() {
    if (!impl_->beginEdit(nullptr)) return;
    for (AvatarMaskBone& bone : impl_->bones) {
        bone.weight = lower(bone.name).find("left") == std::string::npos ? 1.0f : 0.0f;
    }
    impl_->commit();
}

std::vector<float> AvatarMaskDocument::boneWeights() const {
    std::vector<float> weights;
    weights.reserve(impl_->bones.size());
    for (const AvatarMaskBone& bone : impl_->bones) {
        weights.push_back(bone.weight);
    }
    return weights;
}

bool AvatarMaskDocument::validate(AvatarMaskValidationReport& report) const {
    report.issues.clear();
    if (!impl_->open) {
        addIssue(report, AvatarMaskIssueSeverity::Error, "no-document",
                 "no avatar mask document is open");
        return false;
    }
    if (impl_->name.empty()) {
        addIssue(report, AvatarMaskIssueSeverity::Error, "empty-name",
                 "avatar mask name must not be empty");
    }
    if (impl_->bones.empty()) {
        addIssue(report, AvatarMaskIssueSeverity::Warning, "empty-mask",
                 "avatar mask has no bones");
    }
    std::vector<std::string> names;
    for (std::size_t index = 0; index < impl_->bones.size(); ++index) {
        const AvatarMaskBone& bone = impl_->bones[index];
        if (bone.name.empty()) {
            addIssue(report, AvatarMaskIssueSeverity::Error, "empty-bone",
                     "bone " + std::to_string(index) + " has an empty name");
        }
        if (!validWeight(bone.weight)) {
            addIssue(report, AvatarMaskIssueSeverity::Error, "invalid-weight",
                     "bone " + std::to_string(index) + " has an invalid weight");
        }
        if (std::find(names.begin(), names.end(), bone.name) != names.end()) {
            addIssue(report, AvatarMaskIssueSeverity::Warning, "duplicate-bone",
                     "bone name '" + bone.name + "' is duplicated");
        } else {
            names.push_back(bone.name);
        }
    }
    return report.ok();
}

} // namespace hbn::editor

