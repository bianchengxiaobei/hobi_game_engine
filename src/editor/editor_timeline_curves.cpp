#include <hbn/editor/editor_timeline_curves.hpp>

#include <hbn/platform/file_system.hpp>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <filesystem>
#include <limits>
#include <string>
#include <string_view>
#include <unordered_set>
#include <utility>
#include <vector>

#if defined(HBN_EDITOR_HAS_PARCEL_JSON)
#include <parcel/assets/json.hpp>
#endif

namespace hbn::editor {
namespace {

constexpr int kTimelineCurveDocumentVersion = 1;
constexpr double kCurveEditEpsilon = 1e-9;
constexpr std::size_t kMaxTimelineCurveChannels = 64;
constexpr std::size_t kMaxTimelineCurveKeys = 4096;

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

void addIssue(TimelineValidationReport& report, const TimelineIssueSeverity severity,
              std::string code, std::string message) {
    report.issues.push_back(TimelineValidationIssue{severity, std::move(code), std::move(message)});
}

#if defined(HBN_EDITOR_HAS_PARCEL_JSON)

using JsonValue = parcel::assets::JsonValue;

JsonValue makeObject() {
    JsonValue value;
    value.type = parcel::assets::JsonType::Object;
    return value;
}

JsonValue makeArray() {
    JsonValue value;
    value.type = parcel::assets::JsonType::Array;
    return value;
}

JsonValue makeNumber(const double value) {
    JsonValue object;
    object.type = parcel::assets::JsonType::Number;
    object.number_value = value;
    return object;
}

JsonValue makeString(std::string value) {
    JsonValue object;
    object.type = parcel::assets::JsonType::String;
    object.string_value = std::move(value);
    return object;
}

JsonValue* findMember(JsonValue& object, const std::string_view key) {
    if (!object.IsObject()) {
        return nullptr;
    }
    for (auto& member : object.object_value) {
        if (member.first == key) {
            return &member.second;
        }
    }
    return nullptr;
}

const JsonValue* findMember(const JsonValue& object, const std::string_view key) {
    if (!object.IsObject()) {
        return nullptr;
    }
    for (const auto& member : object.object_value) {
        if (member.first == key) {
            return &member.second;
        }
    }
    return nullptr;
}

void setMember(JsonValue& object, std::string key, JsonValue value) {
    if (!object.IsObject()) {
        object = makeObject();
    }
    for (auto& member : object.object_value) {
        if (member.first == key) {
            member.second = std::move(value);
            return;
        }
    }
    object.object_value.emplace_back(std::move(key), std::move(value));
}

bool readInteger(const JsonValue& object, const std::string_view key, int& out) {
    const JsonValue* value = findMember(object, key);
    if (value == nullptr || !value->IsNumber() || !std::isfinite(value->number_value) ||
        value->number_value < 0.0 ||
        value->number_value > static_cast<double>(std::numeric_limits<int>::max())) {
        return false;
    }
    out = static_cast<int>(value->number_value);
    return true;
}

bool readNumber(const JsonValue& object, const std::string_view key, double& out) {
    const JsonValue* value = findMember(object, key);
    if (value == nullptr || !value->IsNumber() || !std::isfinite(value->number_value)) {
        return false;
    }
    out = value->number_value;
    return true;
}

bool readString(const JsonValue& object, const std::string_view key, std::string& out) {
    const JsonValue* value = findMember(object, key);
    if (value == nullptr || !value->IsString()) {
        return false;
    }
    out = value->string_value;
    return true;
}

std::string readStringField(const JsonValue& entry, const std::string_view key) {
    std::string value;
    (void)readString(entry, key, value);
    return value;
}

JsonValue makeKeys(const std::vector<TimelineCurveKey>& keys) {
    JsonValue array = makeArray();
    array.array_value.reserve(keys.size());
    for (const TimelineCurveKey& key : keys) {
        JsonValue entry = makeArray();
        entry.array_value.push_back(makeNumber(key.time));
        entry.array_value.push_back(makeNumber(key.value));
        if (key.inTangent != 0.0 || key.outTangent != 0.0) {
            entry.array_value.push_back(makeNumber(key.inTangent));
            entry.array_value.push_back(makeNumber(key.outTangent));
        }
        array.array_value.push_back(std::move(entry));
    }
    return array;
}

bool readKeys(const JsonValue& entry, std::vector<TimelineCurveKey>& keys, std::string* error,
              const std::string& label) {
    keys.clear();
    const JsonValue* value = findMember(entry, "keys");
    if (value == nullptr) {
        return true;
    }
    if (!value->IsArray()) {
        setError(error, label + " keys must be an array");
        return false;
    }
    double previousTime = -1.0;
    keys.reserve(value->array_value.size());
    for (const JsonValue& item : value->array_value) {
        if (!item.IsArray() || (item.array_value.size() != 2 && item.array_value.size() != 4)) {
            setError(error, label + " keys must be [t, v] or [t, v, inTangent, outTangent]");
            return false;
        }
        double numbers[4] = {0.0, 0.0, 0.0, 0.0};
        for (std::size_t i = 0; i < item.array_value.size(); ++i) {
            const JsonValue& number = item.array_value[i];
            if (!number.IsNumber() || !std::isfinite(number.number_value)) {
                setError(error, label + " keys must contain finite numbers");
                return false;
            }
            numbers[i] = number.number_value;
        }
        if (numbers[0] + kCurveEditEpsilon < previousTime) {
            setError(error, label + " keys must be sorted by time");
            return false;
        }
        previousTime = numbers[0];
        keys.push_back(TimelineCurveKey{numbers[0], numbers[1], numbers[2], numbers[3]});
    }
    return true;
}

int findChannel(const JsonValue& root, const std::string_view path,
                const std::string_view attribute) {
    const JsonValue* curves = findMember(root, "curves");
    if (curves == nullptr || !curves->IsArray()) {
        return -1;
    }
    for (std::size_t position = 0; position < curves->array_value.size(); ++position) {
        const JsonValue& entry = curves->array_value[position];
        if (entry.IsObject() && readStringField(entry, "path") == path &&
            readStringField(entry, "attribute") == attribute) {
            return static_cast<int>(position);
        }
    }
    return -1;
}

void refreshCache(const JsonValue& root, std::vector<TimelineCurveChannelInfo>& channels) {
    channels.clear();
    const JsonValue* table = findMember(root, "curves");
    if (table == nullptr || !table->IsArray()) {
        return;
    }
    channels.reserve(table->array_value.size());
    for (std::size_t position = 0; position < table->array_value.size(); ++position) {
        const JsonValue& entry = table->array_value[position];
        if (!entry.IsObject()) {
            continue;
        }
        TimelineCurveChannelInfo info;
        info.index = static_cast<int>(position);
        info.path = readStringField(entry, "path");
        info.pathName = readStringField(entry, "pathName");
        info.attribute = readStringField(entry, "attribute");
        info.attributeName = readStringField(entry, "attributeName");
        if (const JsonValue* keys = findMember(entry, "keys"); keys != nullptr && keys->IsArray()) {
            info.keys = keys->array_value.size();
        }
        channels.push_back(std::move(info));
    }
}

#endif

} // namespace

#if defined(HBN_EDITOR_HAS_PARCEL_JSON)
struct TimelineCurveDocument::Impl {
    JsonValue root;
    bool open = false;
    std::string path;
    std::vector<TimelineCurveChannelInfo> channels;
    std::size_t undoLimit = 64;
    std::vector<std::string> undo;
    std::vector<std::string> redo;
    std::uint64_t revision = 0;
    std::uint64_t savedRevision = 0;
};
#else
struct TimelineCurveDocument::Impl {};
#endif

TimelineCurveDocument::TimelineCurveDocument(const std::size_t undoLimit)
    : impl_(std::make_unique<Impl>()) {
    impl_->undoLimit = undoLimit;
}

TimelineCurveDocument::~TimelineCurveDocument() = default;

TimelineCurveDocument::TimelineCurveDocument(TimelineCurveDocument&&) noexcept = default;

TimelineCurveDocument& TimelineCurveDocument::operator=(TimelineCurveDocument&&) noexcept = default;

#if defined(HBN_EDITOR_HAS_PARCEL_JSON)

bool TimelineCurveDocument::beginEdit(std::string& snapshot, std::string* error) {
    if (!impl_ || !impl_->open) {
        setError(error, "no timeline curve document is open");
        return false;
    }
    snapshot = parcel::assets::SerializeJson(impl_->root, false);
    return true;
}

void TimelineCurveDocument::commitEdit(std::string snapshot) {
    if (impl_->undoLimit > 0) {
        impl_->undo.push_back(std::move(snapshot));
        if (impl_->undo.size() > impl_->undoLimit) {
            impl_->undo.erase(impl_->undo.begin());
        }
    }
    impl_->redo.clear();
    ++impl_->revision;
    refreshCaches();
}

void TimelineCurveDocument::refreshCaches() {
    if (impl_) {
        refreshCache(impl_->root, impl_->channels);
    }
}

bool TimelineCurveDocument::createNew(std::string name, std::string* error) {
    if (!impl_) {
        setError(error, "timeline curve document is not available");
        return false;
    }
    JsonValue root = makeObject();
    setMember(root, "version", makeNumber(static_cast<double>(kTimelineCurveDocumentVersion)));
    setMember(root, "name", makeString(name.empty() ? "TimelineCurves" : std::move(name)));
    setMember(root, "duration", makeNumber(0.0));
    setMember(root, "curves", makeArray());
    impl_->root = std::move(root);
    impl_->open = true;
    impl_->path.clear();
    impl_->undo.clear();
    impl_->redo.clear();
    impl_->revision = 1;
    impl_->savedRevision = 1;
    refreshCaches();
    clearError(error);
    return true;
}

bool TimelineCurveDocument::loadFromText(const std::string_view text, std::string* error) {
    if (!impl_) {
        setError(error, "timeline curve document is not available");
        return false;
    }
    auto parsed = parcel::assets::ParseJson(text);
    if (!parsed) {
        setError(error, "failed to parse timeline curves JSON");
        return false;
    }
    JsonValue root = std::move(parsed.Value());
    if (!root.IsObject()) {
        setError(error, "timeline curves root must be a JSON object");
        return false;
    }
    JsonValue* curves = findMember(root, "curves");
    if (curves == nullptr || !curves->IsArray()) {
        setError(error, "timeline curves document must contain a curves array");
        return false;
    }
    impl_->root = std::move(root);
    impl_->open = true;
    impl_->path.clear();
    impl_->undo.clear();
    impl_->redo.clear();
    impl_->revision = 1;
    impl_->savedRevision = 1;
    refreshCaches();
    clearError(error);
    return true;
}

bool TimelineCurveDocument::loadFromFile(const std::string_view path, platform::IFileSystem& files,
                                         std::string* error) {
    if (path.empty()) {
        setError(error, "timeline curves file path is empty");
        return false;
    }
    const auto bytes = files.readFile(path);
    if (!bytes) {
        setError(error, "failed to read timeline curves file: " + bytes.error());
        return false;
    }
    const auto& data = bytes.value();
    const std::string_view text(reinterpret_cast<const char*>(data.data()), data.size());
    if (!loadFromText(text, error)) {
        return false;
    }
    impl_->path = std::string(path);
    return true;
}

std::string TimelineCurveDocument::toText(const bool pretty) const {
    if (!impl_ || !impl_->open) {
        return {};
    }
    return parcel::assets::SerializeJson(impl_->root, pretty);
}

bool TimelineCurveDocument::saveToFile(const std::string_view path, platform::IFileSystem& files,
                                       const bool pretty, std::string* error) const {
    if (!impl_ || !impl_->open) {
        setError(error, "no timeline curve document is open");
        return false;
    }
    if (path.empty()) {
        setError(error, "timeline curves file path is empty");
        return false;
    }
    const std::filesystem::path target{std::string(path)};
    const std::filesystem::path parent = target.parent_path();
    if (!parent.empty()) {
        const auto created = files.createDirectories(parent.string());
        if (!created) {
            setError(error, created.error());
            return false;
        }
    }
    const std::string text = parcel::assets::SerializeJson(impl_->root, pretty) + "\n";
    const std::vector<std::byte> bytes(reinterpret_cast<const std::byte*>(text.data()),
                                       reinterpret_cast<const std::byte*>(text.data()) +
                                           text.size());
    std::string temporary(path);
    temporary += ".tmp";
    const auto written = files.writeFile(temporary, bytes);
    if (!written) {
        setError(error, "failed to write timeline curves temporary file: " + written.error());
        (void)files.removeFile(temporary);
        return false;
    }
    const auto replaced = files.replaceFile(temporary, path);
    if (!replaced) {
        setError(error, "failed to replace timeline curves file: " + replaced.error());
        (void)files.removeFile(temporary);
        return false;
    }
    impl_->path = std::string(path);
    impl_->savedRevision = impl_->revision;
    clearError(error);
    return true;
}

bool TimelineCurveDocument::isOpen() const noexcept { return impl_ && impl_->open; }

bool TimelineCurveDocument::isDirty() const noexcept {
    return impl_ && impl_->open && impl_->revision != impl_->savedRevision;
}

const std::string& TimelineCurveDocument::path() const noexcept {
    static const std::string empty;
    return impl_ ? impl_->path : empty;
}

double TimelineCurveDocument::duration() const noexcept {
    if (!impl_ || !impl_->open) {
        return 0.0;
    }
    double duration = 0.0;
    return readNumber(impl_->root, "duration", duration) ? duration : 0.0;
}

bool TimelineCurveDocument::setDuration(const double duration, std::string* error) {
    if (!impl_ || !impl_->open) {
        setError(error, "no timeline curve document is open");
        return false;
    }
    if (!std::isfinite(duration) || duration < 0.0) {
        setError(error, "timeline curves duration must be finite and non-negative");
        return false;
    }
    if (this->duration() == duration) {
        clearError(error);
        return true;
    }
    std::string snapshot;
    if (!beginEdit(snapshot, error)) {
        return false;
    }
    setMember(impl_->root, "duration", makeNumber(duration));
    commitEdit(std::move(snapshot));
    clearError(error);
    return true;
}

const std::vector<TimelineCurveChannelInfo>& TimelineCurveDocument::channels() const noexcept {
    static const std::vector<TimelineCurveChannelInfo> empty;
    return impl_ ? impl_->channels : empty;
}

bool TimelineCurveDocument::channelKeys(const int index,
                                        std::vector<TimelineCurveKey>& keys) const {
    keys.clear();
    if (!impl_ || !impl_->open || index < 0) {
        return false;
    }
    const JsonValue* table = findMember(impl_->root, "curves");
    if (table == nullptr || !table->IsArray() ||
        static_cast<std::size_t>(index) >= table->array_value.size()) {
        return false;
    }
    const JsonValue& entry = table->array_value[static_cast<std::size_t>(index)];
    if (!entry.IsObject()) {
        return false;
    }
    return readKeys(entry, keys, nullptr, "curve " + std::to_string(index));
}

bool TimelineCurveDocument::canUndo() const noexcept {
    return impl_ && impl_->open && !impl_->undo.empty();
}

bool TimelineCurveDocument::canRedo() const noexcept {
    return impl_ && impl_->open && !impl_->redo.empty();
}

bool TimelineCurveDocument::undo() {
    if (!canUndo()) {
        return false;
    }
    auto parsed = parcel::assets::ParseJson(impl_->undo.back());
    if (!parsed) {
        return false;
    }
    impl_->redo.push_back(parcel::assets::SerializeJson(impl_->root, false));
    if (impl_->undoLimit > 0 && impl_->redo.size() > impl_->undoLimit) {
        impl_->redo.erase(impl_->redo.begin());
    }
    impl_->root = std::move(parsed.Value());
    impl_->undo.pop_back();
    --impl_->revision;
    refreshCaches();
    return true;
}

bool TimelineCurveDocument::redo() {
    if (!canRedo()) {
        return false;
    }
    auto parsed = parcel::assets::ParseJson(impl_->redo.back());
    if (!parsed) {
        return false;
    }
    impl_->undo.push_back(parcel::assets::SerializeJson(impl_->root, false));
    if (impl_->undoLimit > 0 && impl_->undo.size() > impl_->undoLimit) {
        impl_->undo.erase(impl_->undo.begin());
    }
    impl_->root = std::move(parsed.Value());
    impl_->redo.pop_back();
    ++impl_->revision;
    refreshCaches();
    return true;
}

int TimelineCurveDocument::addChannel(std::string path, std::string attribute, std::string pathName,
                                      std::string attributeName, std::string* error) {
    if (!impl_ || !impl_->open) {
        setError(error, "no timeline curve document is open");
        return -1;
    }
    if (path.empty() || attribute.empty()) {
        setError(error, "curve channel path and attribute must not be empty");
        return -1;
    }
    JsonValue* curves = findMember(impl_->root, "curves");
    if (curves == nullptr || !curves->IsArray()) {
        setError(error, "timeline curves document must contain a curves array");
        return -1;
    }
    if (curves->array_value.size() >= kMaxTimelineCurveChannels) {
        setError(error, "timeline curves contains more than 64 channels");
        return -1;
    }
    std::string snapshot;
    if (!beginEdit(snapshot, error)) {
        return -1;
    }
    const int index = static_cast<int>(curves->array_value.size());
    JsonValue entry = makeObject();
    setMember(entry, "path", makeString(std::move(path)));
    setMember(entry, "pathName", makeString(std::move(pathName)));
    setMember(entry, "attribute", makeString(std::move(attribute)));
    setMember(entry, "attributeName", makeString(std::move(attributeName)));
    setMember(entry, "keys", makeArray());
    curves->array_value.push_back(std::move(entry));
    commitEdit(std::move(snapshot));
    clearError(error);
    return index;
}

bool TimelineCurveDocument::removeChannel(const int index, std::string* error) {
    if (!impl_ || !impl_->open) {
        setError(error, "no timeline curve document is open");
        return false;
    }
    JsonValue* curves = findMember(impl_->root, "curves");
    if (curves == nullptr || !curves->IsArray() || index < 0 ||
        static_cast<std::size_t>(index) >= curves->array_value.size()) {
        setError(error, "curve channel index " + std::to_string(index) + " does not exist");
        return false;
    }
    std::string snapshot;
    if (!beginEdit(snapshot, error)) {
        return false;
    }
    curves->array_value.erase(curves->array_value.begin() + index);
    commitEdit(std::move(snapshot));
    clearError(error);
    return true;
}

bool TimelineCurveDocument::updateChannel(const int index, std::string path, std::string attribute,
                                          std::string pathName, std::string attributeName,
                                          std::string* error) {
    if (!impl_ || !impl_->open) {
        setError(error, "no timeline curve document is open");
        return false;
    }
    if (path.empty() || attribute.empty()) {
        setError(error, "curve channel path and attribute must not be empty");
        return false;
    }
    JsonValue* curves = findMember(impl_->root, "curves");
    if (curves == nullptr || !curves->IsArray() || index < 0 ||
        static_cast<std::size_t>(index) >= curves->array_value.size()) {
        setError(error, "curve channel index " + std::to_string(index) + " does not exist");
        return false;
    }
    std::string snapshot;
    if (!beginEdit(snapshot, error)) {
        return false;
    }
    JsonValue& entry = curves->array_value[static_cast<std::size_t>(index)];
    setMember(entry, "path", makeString(std::move(path)));
    setMember(entry, "pathName", makeString(std::move(pathName)));
    setMember(entry, "attribute", makeString(std::move(attribute)));
    setMember(entry, "attributeName", makeString(std::move(attributeName)));
    commitEdit(std::move(snapshot));
    clearError(error);
    return true;
}

bool TimelineCurveDocument::setChannelKeys(const int index, std::vector<TimelineCurveKey> keys,
                                           std::string* error) {
    if (!impl_ || !impl_->open) {
        setError(error, "no timeline curve document is open");
        return false;
    }
    if (keys.size() > kMaxTimelineCurveKeys) {
        setError(error, "curve channel exceeds 4096 keys");
        return false;
    }
    for (std::size_t i = 0; i < keys.size(); ++i) {
        const TimelineCurveKey& key = keys[i];
        if (!std::isfinite(key.time) || !std::isfinite(key.value) ||
            !std::isfinite(key.inTangent) || !std::isfinite(key.outTangent)) {
            setError(error, "curve keys must contain finite numbers");
            return false;
        }
        if (i > 0 && key.time + kCurveEditEpsilon < keys[i - 1].time) {
            setError(error, "curve keys must be sorted by time");
            return false;
        }
    }
    JsonValue* curves = findMember(impl_->root, "curves");
    if (curves == nullptr || !curves->IsArray() || index < 0 ||
        static_cast<std::size_t>(index) >= curves->array_value.size()) {
        setError(error, "curve channel index " + std::to_string(index) + " does not exist");
        return false;
    }
    std::string snapshot;
    if (!beginEdit(snapshot, error)) {
        return false;
    }
    JsonValue& entry = curves->array_value[static_cast<std::size_t>(index)];
    setMember(entry, "keys", makeKeys(keys));
    commitEdit(std::move(snapshot));
    clearError(error);
    return true;
}

bool TimelineCurveDocument::importChannels(std::vector<TimelineCurveImportChannel> channels,
                                           std::string* error) {
    if (!impl_ || !impl_->open) {
        setError(error, "no timeline curve document is open");
        return false;
    }
    JsonValue* curves = findMember(impl_->root, "curves");
    if (curves == nullptr || !curves->IsArray()) {
        setError(error, "timeline curves document must contain a curves array");
        return false;
    }
    std::vector<std::string> newChannels;
    for (const TimelineCurveImportChannel& channel : channels) {
        if (channel.path.empty() || channel.attribute.empty()) {
            setError(error, "curve channel path and attribute must not be empty");
            return false;
        }
        if (channel.keys.size() > kMaxTimelineCurveKeys) {
            setError(error, "curve channel exceeds 4096 keys");
            return false;
        }
        for (std::size_t i = 0; i < channel.keys.size(); ++i) {
            const TimelineCurveKey& key = channel.keys[i];
            if (!std::isfinite(key.time) || !std::isfinite(key.value) ||
                !std::isfinite(key.inTangent) || !std::isfinite(key.outTangent)) {
                setError(error, "curve keys must contain finite numbers");
                return false;
            }
            if (i > 0 && key.time + kCurveEditEpsilon < channel.keys[i - 1].time) {
                setError(error, "curve keys must be sorted by time");
                return false;
            }
        }
        if (findChannel(impl_->root, channel.path, channel.attribute) >= 0) {
            continue;
        }
        const std::string identity = channel.path + '\n' + channel.attribute;
        if (std::find(newChannels.begin(), newChannels.end(), identity) == newChannels.end()) {
            newChannels.push_back(identity);
        }
    }
    if (curves->array_value.size() + newChannels.size() > kMaxTimelineCurveChannels) {
        setError(error, "timeline curves contains more than 64 channels");
        return false;
    }

    std::string snapshot;
    if (!beginEdit(snapshot, error)) {
        return false;
    }
    double latestKeyTime = 0.0;
    for (const TimelineCurveImportChannel& channel : channels) {
        int index = findChannel(impl_->root, channel.path, channel.attribute);
        if (index < 0) {
            index = static_cast<int>(curves->array_value.size());
            JsonValue entry = makeObject();
            setMember(entry, "path", makeString(channel.path));
            setMember(entry, "attribute", makeString(channel.attribute));
            setMember(entry, "keys", makeArray());
            curves->array_value.push_back(std::move(entry));
        }
        JsonValue& entry = curves->array_value[static_cast<std::size_t>(index)];
        if (!channel.pathName.empty()) {
            setMember(entry, "pathName", makeString(channel.pathName));
        }
        if (!channel.attributeName.empty()) {
            setMember(entry, "attributeName", makeString(channel.attributeName));
        }
        setMember(entry, "keys", makeKeys(channel.keys));
        if (!channel.keys.empty()) {
            latestKeyTime = std::max(latestKeyTime, channel.keys.back().time);
        }
    }
    double duration = 0.0;
    const JsonValue* durationValue = findMember(impl_->root, "duration");
    if (durationValue != nullptr && durationValue->IsNumber() &&
        std::isfinite(durationValue->number_value) && durationValue->number_value > 0.0) {
        duration = durationValue->number_value;
    }
    setMember(impl_->root, "duration", makeNumber(std::max(duration, latestKeyTime)));
    commitEdit(std::move(snapshot));
    clearError(error);
    return true;
}

bool TimelineCurveDocument::validate(TimelineValidationReport& report) const {
    report.issues.clear();
    if (!impl_ || !impl_->open) {
        addIssue(report, TimelineIssueSeverity::Error, "no-document",
                 "no timeline curve document is open");
        return report.ok();
    }
    const JsonValue& root = impl_->root;
    int version = 0;
    if (!readInteger(root, "version", version)) {
        addIssue(report, TimelineIssueSeverity::Warning, "missing-version",
                 "timeline curves document has no integer 'version'");
    } else if (version != kTimelineCurveDocumentVersion) {
        addIssue(report, TimelineIssueSeverity::Error, "unsupported-version",
                 "timeline curves version must be 1");
    }
    double duration = 0.0;
    if (const JsonValue* value = findMember(root, "duration");
        value != nullptr && !value->IsNull()) {
        if (!value->IsNumber() || !std::isfinite(value->number_value) ||
            value->number_value < 0.0) {
            addIssue(report, TimelineIssueSeverity::Error, "invalid-duration",
                     "timeline curves duration must be finite and non-negative");
        } else {
            duration = value->number_value;
        }
    }
    (void)duration;
    const JsonValue* curves = findMember(root, "curves");
    if (curves == nullptr || !curves->IsArray()) {
        addIssue(report, TimelineIssueSeverity::Error, "missing-curves",
                 "timeline curves document has no 'curves' array");
        return report.ok();
    }
    if (curves->array_value.size() > kMaxTimelineCurveChannels) {
        addIssue(report, TimelineIssueSeverity::Error, "too-many-channels",
                 "timeline curves contains more than 64 channels");
    }
    for (std::size_t position = 0; position < curves->array_value.size(); ++position) {
        const JsonValue& entry = curves->array_value[position];
        const std::string label = "curves[" + std::to_string(position) + "]";
        if (!entry.IsObject()) {
            addIssue(report, TimelineIssueSeverity::Error, "invalid-channel",
                     label + " must be an object");
            continue;
        }
        if (readStringField(entry, "path").empty()) {
            addIssue(report, TimelineIssueSeverity::Error, "missing-path",
                     label + ".path must be a non-empty string");
        }
        if (readStringField(entry, "attribute").empty()) {
            addIssue(report, TimelineIssueSeverity::Error, "missing-attribute",
                     label + ".attribute must be a non-empty string");
        }
        std::vector<TimelineCurveKey> keys;
        std::string keyError;
        if (!readKeys(entry, keys, &keyError, label)) {
            addIssue(report, TimelineIssueSeverity::Error, "invalid-keys", keyError);
        } else if (keys.size() > kMaxTimelineCurveKeys) {
            addIssue(report, TimelineIssueSeverity::Error, "too-many-keys",
                     label + " exceeds 4096 keys");
        }
    }
    return report.ok();
}

#else

bool TimelineCurveDocument::beginEdit(std::string&, std::string* error) {
    setError(error, "timeline curve document requires Parcel JSON support");
    return false;
}

void TimelineCurveDocument::commitEdit(std::string) {}

void TimelineCurveDocument::refreshCaches() {}

bool TimelineCurveDocument::createNew(std::string, std::string* error) {
    setError(error, "timeline curve document requires Parcel JSON support");
    return false;
}

bool TimelineCurveDocument::loadFromText(std::string_view, std::string* error) {
    setError(error, "timeline curve document requires Parcel JSON support");
    return false;
}

bool TimelineCurveDocument::loadFromFile(std::string_view, platform::IFileSystem&,
                                         std::string* error) {
    setError(error, "timeline curve document requires Parcel JSON support");
    return false;
}

std::string TimelineCurveDocument::toText(bool) const { return {}; }

bool TimelineCurveDocument::saveToFile(std::string_view, platform::IFileSystem&, bool,
                                       std::string* error) const {
    setError(error, "timeline curve document requires Parcel JSON support");
    return false;
}

bool TimelineCurveDocument::isOpen() const noexcept { return false; }

bool TimelineCurveDocument::isDirty() const noexcept { return false; }

const std::string& TimelineCurveDocument::path() const noexcept {
    static const std::string empty;
    return empty;
}

double TimelineCurveDocument::duration() const noexcept { return 0.0; }

bool TimelineCurveDocument::setDuration(double, std::string* error) {
    setError(error, "timeline curve document requires Parcel JSON support");
    return false;
}

const std::vector<TimelineCurveChannelInfo>& TimelineCurveDocument::channels() const noexcept {
    static const std::vector<TimelineCurveChannelInfo> empty;
    return empty;
}

bool TimelineCurveDocument::channelKeys(int, std::vector<TimelineCurveKey>& keys) const {
    keys.clear();
    return false;
}

bool TimelineCurveDocument::canUndo() const noexcept { return false; }

bool TimelineCurveDocument::canRedo() const noexcept { return false; }

bool TimelineCurveDocument::undo() { return false; }

bool TimelineCurveDocument::redo() { return false; }

int TimelineCurveDocument::addChannel(std::string, std::string, std::string, std::string,
                                      std::string* error) {
    setError(error, "timeline curve document requires Parcel JSON support");
    return -1;
}

bool TimelineCurveDocument::removeChannel(int, std::string* error) {
    setError(error, "timeline curve document requires Parcel JSON support");
    return false;
}

bool TimelineCurveDocument::updateChannel(int, std::string, std::string, std::string, std::string,
                                          std::string* error) {
    setError(error, "timeline curve document requires Parcel JSON support");
    return false;
}

bool TimelineCurveDocument::setChannelKeys(int, std::vector<TimelineCurveKey>, std::string* error) {
    setError(error, "timeline curve document requires Parcel JSON support");
    return false;
}

bool TimelineCurveDocument::importChannels(std::vector<TimelineCurveImportChannel>,
                                           std::string* error) {
    setError(error, "timeline curve document requires Parcel JSON support");
    return false;
}

bool TimelineCurveDocument::validate(TimelineValidationReport& report) const {
    report.issues.clear();
    addIssue(report, TimelineIssueSeverity::Error, "no-parcel-json",
             "timeline curve document requires Parcel JSON support");
    return report.ok();
}

#endif

std::string timelineCurveSidecarPath(const std::string_view timelinePath) {
    if (timelinePath.empty()) {
        return {};
    }
    constexpr std::string_view kTimelineSuffix = ".timeline.json";
    std::string base(timelinePath);
    if (base.ends_with(kTimelineSuffix)) {
        base.resize(base.size() - kTimelineSuffix.size());
    } else {
        const std::size_t dot = base.find_last_of('.');
        const std::size_t slash = base.find_last_of("/\\");
        if (dot != std::string::npos && (slash == std::string::npos || dot > slash)) {
            base.resize(dot);
        }
    }
    return base + ".curves.json";
}

std::string timelineSidecarRelativePath(const std::string_view timelinePath,
                                        const std::string_view sidecarPath) {
    if (sidecarPath.empty()) {
        return {};
    }
    const std::filesystem::path sidecar(sidecarPath);
    if (!sidecar.is_absolute() || timelinePath.empty()) {
        return sidecar.generic_string();
    }
    const std::filesystem::path base(timelinePath);
    const auto relative = sidecar.lexically_relative(base.parent_path());
    return relative.empty() ? sidecar.filename().generic_string() : relative.generic_string();
}

} // namespace hbn::editor
