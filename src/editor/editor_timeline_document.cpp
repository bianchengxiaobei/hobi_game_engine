#include <hbn/editor/editor_timeline_document.hpp>

#include <hbn/platform/file_system.hpp>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <filesystem>
#include <functional>
#include <limits>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#if defined(HBN_EDITOR_HAS_PARCEL_JSON)
#include <parcel/assets/json.hpp>
#endif

namespace hbn::editor {
namespace {

constexpr int kTimelineDocumentVersion = 1;
constexpr double kTimelineEditEpsilon = 1e-9;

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

JsonValue makeBool(const bool value) {
    JsonValue object;
    object.type = parcel::assets::JsonType::Bool;
    object.bool_value = value;
    return object;
}

JsonValue makeNull() {
    JsonValue object;
    object.type = parcel::assets::JsonType::Null;
    return object;
}

JsonValue makeVec3(const std::array<double, 3>& values) {
    JsonValue array = makeArray();
    array.array_value.reserve(3);
    for (const double value : values) {
        array.array_value.push_back(makeNumber(value));
    }
    return array;
}

JsonValue makeCurve(const std::vector<TimelineCurveKey>& keys) {
    if (keys.empty()) {
        return makeNull();
    }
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

void removeMember(JsonValue& object, const std::string_view key) {
    if (!object.IsObject()) {
        return;
    }
    object.object_value.erase(
        std::remove_if(object.object_value.begin(), object.object_value.end(),
                       [key](const auto& member) { return member.first == key; }),
        object.object_value.end());
}

bool readInteger(const JsonValue& object, const std::string_view key, int& out, bool& present) {
    present = false;
    const JsonValue* value = findMember(object, key);
    if (value == nullptr) {
        return false;
    }
    present = true;
    if (!value->IsNumber() || !std::isfinite(value->number_value) ||
        std::floor(value->number_value) != value->number_value ||
        value->number_value < static_cast<double>(std::numeric_limits<int>::min()) ||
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

int readIndexField(const JsonValue& entry, const int fallback) {
    int value = fallback;
    bool present = false;
    if (readInteger(entry, "index", value, present) && present) {
        return value;
    }
    return fallback;
}

double readNumberField(const JsonValue& entry, const std::string_view key, const double fallback) {
    double value = fallback;
    return readNumber(entry, key, value) ? value : fallback;
}

std::string readStringField(const JsonValue& entry, const std::string_view key) {
    std::string value;
    (void)readString(entry, key, value);
    return value;
}

bool readBoolField(const JsonValue& entry, const std::string_view key, const bool fallback) {
    const JsonValue* value = findMember(entry, key);
    return value != nullptr && value->IsBool() ? value->bool_value : fallback;
}

bool readVec3(const JsonValue& object, const std::string_view key, std::array<double, 3>& out) {
    const JsonValue* value = findMember(object, key);
    if (value == nullptr || !value->IsArray() || value->array_value.size() != 3) {
        return false;
    }
    std::array<double, 3> parsed{0.0, 0.0, 0.0};
    for (std::size_t i = 0; i < 3; ++i) {
        const JsonValue& item = value->array_value[i];
        if (!item.IsNumber() || !std::isfinite(item.number_value)) {
            return false;
        }
        parsed[i] = item.number_value;
    }
    out = parsed;
    return true;
}

bool matchTargetFieldBit(const std::string_view name, std::uint32_t& bit) {
    if (name == "positionX") {
        bit = 1U << 0U;
    } else if (name == "positionY") {
        bit = 1U << 1U;
    } else if (name == "positionZ") {
        bit = 1U << 2U;
    } else if (name == "rotationX") {
        bit = 1U << 3U;
    } else if (name == "rotationY") {
        bit = 1U << 4U;
    } else if (name == "rotationZ") {
        bit = 1U << 5U;
    } else if (name == "all") {
        bit = 0x3FU;
    } else {
        return false;
    }
    return true;
}

void writeMatchTargetFields(JsonValue& params, const std::uint32_t mask) {
    JsonValue fields = makeArray();
    if (mask == 0x3FU) {
        fields.array_value.push_back(makeString("all"));
    } else {
        constexpr const char* kNames[] = {"positionX", "positionY", "positionZ",
                                          "rotationX", "rotationY", "rotationZ"};
        for (std::uint32_t i = 0; i < 6; ++i) {
            if ((mask & (1U << i)) != 0U) {
                fields.array_value.push_back(makeString(kNames[i]));
            }
        }
    }
    setMember(params, "matchTargetFields", std::move(fields));
}

std::string readAssetPath(const JsonValue& asset) {
    constexpr const char* kPathKeys[] = {"clip",   "prefab",   "sourceGameObject",
                                         "signal", "timeline", "path"};
    for (const char* key : kPathKeys) {
        const std::string value = readStringField(asset, key);
        if (!value.empty()) {
            return value;
        }
    }
    return {};
}

void readCurveField(const JsonValue& entry, const std::string_view key,
                    std::vector<TimelineCurveKey>& out) {
    out.clear();
    const JsonValue* value = findMember(entry, key);
    if (value == nullptr || !value->IsArray()) {
        return;
    }
    out.reserve(value->array_value.size());
    for (const JsonValue& item : value->array_value) {
        if (!item.IsArray() || (item.array_value.size() != 2 && item.array_value.size() != 4)) {
            continue;
        }
        double numbers[4] = {0.0, 0.0, 0.0, 0.0};
        bool valid = true;
        for (std::size_t i = 0; i < item.array_value.size(); ++i) {
            const JsonValue& number = item.array_value[i];
            if (!number.IsNumber() || !std::isfinite(number.number_value)) {
                valid = false;
                break;
            }
            numbers[i] = number.number_value;
        }
        if (!valid) {
            continue;
        }
        out.push_back(TimelineCurveKey{numbers[0], numbers[1], numbers[2], numbers[3]});
    }
}

bool validateCurve(const std::vector<TimelineCurveKey>& keys, const std::string& label,
                   std::string* error) {
    if (keys.empty()) {
        return true;
    }
    if (keys.size() < 2) {
        setError(error, label + " needs at least two keys");
        return false;
    }
    double previousTime = -1.0;
    for (const TimelineCurveKey& key : keys) {
        if (!std::isfinite(key.time) || !std::isfinite(key.value) ||
            !std::isfinite(key.inTangent) || !std::isfinite(key.outTangent)) {
            setError(error, label + " keys must contain finite numbers");
            return false;
        }
        if (key.time < -kTimelineEditEpsilon || key.time > 1.0 + kTimelineEditEpsilon) {
            setError(error, label + " key times must lie within [0, 1]");
            return false;
        }
        if (key.time + kTimelineEditEpsilon < previousTime) {
            setError(error, label + " keys must be sorted by time");
            return false;
        }
        previousTime = key.time;
    }
    if (std::fabs(keys.front().time) > kTimelineEditEpsilon ||
        std::fabs(keys.back().time - 1.0) > kTimelineEditEpsilon) {
        setError(error, label + " must start at t=0 and end at t=1");
        return false;
    }
    return true;
}

bool validExtrapolation(const std::string_view mode) {
    return mode == "none" || mode == "hold" || mode == "loop" || mode == "pingPong" ||
           mode == "continue";
}

std::size_t entryPosition(JsonValue& table, const JsonValue* entry) {
    return static_cast<std::size_t>(entry - table.array_value.data());
}

JsonValue* findEntry(JsonValue& table, const int index) {
    if (!table.IsArray()) {
        return nullptr;
    }
    for (JsonValue& entry : table.array_value) {
        if (entry.IsObject() && readIndexField(entry, -1) == index) {
            return &entry;
        }
    }
    return nullptr;
}

bool ensureTables(JsonValue& root, std::string* error) {
    if (!root.IsObject()) {
        setError(error, "timeline document root must be an object");
        return false;
    }
    for (const std::string_view key : {"bindings", "tracks", "clips", "markers"}) {
        JsonValue* table = findMember(root, key);
        if (table == nullptr) {
            setMember(root, std::string(key), makeArray());
            continue;
        }
        if (!table->IsArray()) {
            setError(error, "timeline table '" + std::string(key) + "' must be an array");
            return false;
        }
    }
    return true;
}

void collectIndexMap(const JsonValue& table, std::unordered_map<int, int>& out) {
    if (!table.IsArray()) {
        return;
    }
    out.reserve(table.array_value.size());
    for (std::size_t position = 0; position < table.array_value.size(); ++position) {
        const int oldIndex =
            readIndexField(table.array_value[position], static_cast<int>(position));
        out.emplace(oldIndex, static_cast<int>(position));
    }
}

void assignSequentialIndices(JsonValue& table) {
    if (!table.IsArray()) {
        return;
    }
    for (std::size_t position = 0; position < table.array_value.size(); ++position) {
        setMember(table.array_value[position], "index", makeNumber(static_cast<double>(position)));
    }
}

void filterInvalidTrackReferences(JsonValue& table, const std::unordered_map<int, int>& trackMap) {
    if (!table.IsArray()) {
        return;
    }
    for (std::size_t position = table.array_value.size(); position-- > 0;) {
        JsonValue& entry = table.array_value[position];
        int track = 0;
        bool present = false;
        if (!entry.IsObject() || !readInteger(entry, "track", track, present) || !present) {
            table.array_value.erase(table.array_value.begin() +
                                    static_cast<std::ptrdiff_t>(position));
            continue;
        }
        const auto mapped = trackMap.find(track);
        if (mapped == trackMap.end()) {
            table.array_value.erase(table.array_value.begin() +
                                    static_cast<std::ptrdiff_t>(position));
            continue;
        }
        setMember(entry, "track", makeNumber(static_cast<double>(mapped->second)));
    }
}

// Keeps indices contiguous, drops clips/markers that no longer reference a
// track, remaps binding references and rebuilds every track.clip list in start
// time order. Unknown fields on surviving entries are preserved.
void normalizeIndices(JsonValue& root) {
    JsonValue* bindings = findMember(root, "bindings");
    JsonValue* tracks = findMember(root, "tracks");
    JsonValue* clips = findMember(root, "clips");
    JsonValue* markers = findMember(root, "markers");
    if (bindings == nullptr || tracks == nullptr || clips == nullptr || markers == nullptr ||
        !bindings->IsArray() || !tracks->IsArray() || !clips->IsArray() || !markers->IsArray()) {
        return;
    }

    std::unordered_map<int, int> bindingMap;
    std::unordered_map<int, int> trackMap;
    collectIndexMap(*bindings, bindingMap);
    collectIndexMap(*tracks, trackMap);

    for (JsonValue& track : tracks->array_value) {
        if (!track.IsObject()) {
            continue;
        }
        int binding = -1;
        bool present = false;
        if (readInteger(track, "binding", binding, present) && present && binding >= 0) {
            const auto mapped = bindingMap.find(binding);
            setMember(
                track, "binding",
                makeNumber(static_cast<double>(mapped != bindingMap.end() ? mapped->second : -1)));
        }
        int parent = -1;
        present = false;
        if (readInteger(track, "parent", parent, present) && present && parent >= 0) {
            const auto mapped = trackMap.find(parent);
            setMember(
                track, "parent",
                makeNumber(static_cast<double>(mapped != trackMap.end() ? mapped->second : -1)));
        }
    }

    filterInvalidTrackReferences(*clips, trackMap);
    filterInvalidTrackReferences(*markers, trackMap);

    assignSequentialIndices(*bindings);
    assignSequentialIndices(*tracks);
    assignSequentialIndices(*clips);
    assignSequentialIndices(*markers);

    std::vector<std::vector<std::pair<double, int>>> clipsByTrack(tracks->array_value.size());
    for (std::size_t position = 0; position < clips->array_value.size(); ++position) {
        const JsonValue& clip = clips->array_value[position];
        int track = 0;
        bool present = false;
        if (!clip.IsObject() || !readInteger(clip, "track", track, present) || !present ||
            track < 0 || static_cast<std::size_t>(track) >= clipsByTrack.size()) {
            continue;
        }
        clipsByTrack[static_cast<std::size_t>(track)].emplace_back(
            readNumberField(clip, "start", 0.0), static_cast<int>(position));
    }
    for (std::size_t trackIndex = 0; trackIndex < tracks->array_value.size(); ++trackIndex) {
        std::vector<std::pair<double, int>>& clipsForTrack = clipsByTrack[trackIndex];
        std::sort(clipsForTrack.begin(), clipsForTrack.end());
        JsonValue list = makeArray();
        list.array_value.reserve(clipsForTrack.size());
        for (const std::pair<double, int>& clip : clipsForTrack) {
            list.array_value.push_back(makeNumber(static_cast<double>(clip.second)));
        }
        setMember(tracks->array_value[trackIndex], "clips", std::move(list));
    }
}

void refreshCache(const JsonValue& root, std::vector<TimelineBindingInfo>& bindings,
                  std::vector<TimelineTrackInfo>& tracks, std::vector<TimelineClipInfo>& clips,
                  std::vector<TimelineMarkerInfo>& markers) {
    bindings.clear();
    tracks.clear();
    clips.clear();
    markers.clear();
    if (!root.IsObject()) {
        return;
    }

    if (const JsonValue* table = findMember(root, "bindings");
        table != nullptr && table->IsArray()) {
        bindings.reserve(table->array_value.size());
        for (std::size_t position = 0; position < table->array_value.size(); ++position) {
            const JsonValue& entry = table->array_value[position];
            if (!entry.IsObject()) {
                continue;
            }
            TimelineBindingInfo info;
            info.index = readIndexField(entry, static_cast<int>(position));
            info.name = readStringField(entry, "name");
            info.kind = readStringField(entry, "kind");
            bindings.push_back(std::move(info));
        }
    }

    if (const JsonValue* table = findMember(root, "tracks"); table != nullptr && table->IsArray()) {
        tracks.reserve(table->array_value.size());
        for (std::size_t position = 0; position < table->array_value.size(); ++position) {
            const JsonValue& entry = table->array_value[position];
            if (!entry.IsObject()) {
                continue;
            }
            TimelineTrackInfo info;
            info.index = readIndexField(entry, static_cast<int>(position));
            int parent = -1;
            bool parentPresent = false;
            if (readInteger(entry, "parent", parent, parentPresent) && parentPresent) {
                info.parent = parent;
            }
            info.kind = readStringField(entry, "kind");
            info.name = readStringField(entry, "name");
            int binding = -1;
            bool present = false;
            if (readInteger(entry, "binding", binding, present) && present) {
                info.binding = binding;
            }
            info.muted = readBoolField(entry, "muted", false);
            info.curves = readStringField(entry, "curves");
            if (const JsonValue* params = findMember(entry, "params");
                params != nullptr && params->IsObject()) {
                if (const JsonValue* offset = findMember(*params, "offset");
                    offset != nullptr && offset->IsObject()) {
                    const bool hasPosition = readVec3(*offset, "position", info.offsetPosition);
                    const bool hasEuler = readVec3(*offset, "euler", info.offsetEuler);
                    info.hasOffset = hasPosition || hasEuler;
                }
                if (const JsonValue* nested = findMember(*params, "nestedTimeline");
                    nested != nullptr && nested->IsString()) {
                    info.nestedTimeline = readStringField(*params, "nestedTimeline");
                } else if (const JsonValue* legacy = findMember(*params, "timeline");
                           legacy != nullptr && legacy->IsString()) {
                    info.nestedTimeline = readStringField(*params, "timeline");
                }
                if (const JsonValue* fields = findMember(*params, "matchTargetFields");
                    fields != nullptr && fields->IsArray()) {
                    std::uint32_t mask = 0;
                    for (const JsonValue& item : fields->array_value) {
                        std::uint32_t bit = 0;
                        if (item.IsString() && matchTargetFieldBit(item.string_value, bit)) {
                            mask |= bit;
                        }
                    }
                    info.matchTargetFields = mask;
                }
                if (const JsonValue* infinite = findMember(*params, "infiniteClip");
                    infinite != nullptr && infinite->IsObject()) {
                    info.hasInfiniteClip = true;
                    info.infiniteClipPath = readStringField(*infinite, "clip");
                    info.infiniteClipLoop = readStringField(*infinite, "loop");
                    info.infiniteRemoveStartOffset =
                        readBoolField(*infinite, "removeStartOffset", true);
                    info.infiniteApplyFootIK = readBoolField(*infinite, "applyFootIK", true);
                    if (const JsonValue* offset = findMember(*infinite, "offset");
                        offset != nullptr && offset->IsObject()) {
                        (void)readVec3(*offset, "position", info.infiniteClipPosition);
                        (void)readVec3(*offset, "euler", info.infiniteClipEuler);
                    }
                }
            }
            if (const JsonValue* list = findMember(entry, "clips");
                list != nullptr && list->IsArray()) {
                info.clips.reserve(list->array_value.size());
                for (const JsonValue& item : list->array_value) {
                    if (item.IsNumber() && std::isfinite(item.number_value)) {
                        info.clips.push_back(static_cast<int>(item.number_value));
                    }
                }
            }
            tracks.push_back(std::move(info));
        }
    }

    if (const JsonValue* table = findMember(root, "clips"); table != nullptr && table->IsArray()) {
        clips.reserve(table->array_value.size());
        for (std::size_t position = 0; position < table->array_value.size(); ++position) {
            const JsonValue& entry = table->array_value[position];
            if (!entry.IsObject()) {
                continue;
            }
            TimelineClipInfo info;
            info.index = readIndexField(entry, static_cast<int>(position));
            int track = 0;
            bool present = false;
            if (readInteger(entry, "track", track, present) && present) {
                info.track = track;
            }
            info.displayName = readStringField(entry, "displayName");
            info.start = readNumberField(entry, "start", 0.0);
            info.duration = readNumberField(entry, "duration", 0.0);
            info.clipIn = readNumberField(entry, "clipIn", 0.0);
            info.timeScale = readNumberField(entry, "timeScale", 1.0);
            info.blendInDuration = readNumberField(entry, "blendInDuration", 0.0);
            info.blendOutDuration = readNumberField(entry, "blendOutDuration", 0.0);
            info.easeInDuration = readNumberField(entry, "easeInDuration", 0.0);
            info.easeOutDuration = readNumberField(entry, "easeOutDuration", 0.0);
            const std::string pre = readStringField(entry, "preExtrapolation");
            if (!pre.empty()) {
                info.preExtrapolation = pre;
            }
            const std::string post = readStringField(entry, "postExtrapolation");
            if (!post.empty()) {
                info.postExtrapolation = post;
            }
            readCurveField(entry, "blendIn", info.blendIn);
            readCurveField(entry, "blendOut", info.blendOut);
            if (const JsonValue* asset = findMember(entry, "asset");
                asset != nullptr && asset->IsObject()) {
                info.assetType = readStringField(*asset, "type");
                info.assetPath = readAssetPath(*asset);
            }
            clips.push_back(std::move(info));
        }
    }

    if (const JsonValue* table = findMember(root, "markers");
        table != nullptr && table->IsArray()) {
        markers.reserve(table->array_value.size());
        for (std::size_t position = 0; position < table->array_value.size(); ++position) {
            const JsonValue& entry = table->array_value[position];
            if (!entry.IsObject()) {
                continue;
            }
            TimelineMarkerInfo info;
            info.index = readIndexField(entry, static_cast<int>(position));
            int track = 0;
            bool present = false;
            if (readInteger(entry, "track", track, present) && present) {
                info.track = track;
            }
            info.time = readNumberField(entry, "time", 0.0);
            info.type = readStringField(entry, "type");
            info.signal = readStringField(entry, "signal");
            info.typeId = readStringField(entry, "typeId");
            int flags = 0;
            bool flagsPresent = false;
            if (readInteger(entry, "flags", flags, flagsPresent) && flagsPresent) {
                info.flags = flags;
            }
            markers.push_back(std::move(info));
        }
    }
}

template <typename Info>
const Info* findInfoByIndex(const std::vector<Info>& infos, const int index) {
    for (const Info& info : infos) {
        if (info.index == index) {
            return &info;
        }
    }
    return nullptr;
}

const JsonValue* findTable(const JsonValue& root, const std::string_view key,
                           TimelineValidationReport& report) {
    const JsonValue* value = findMember(root, key);
    if (value == nullptr) {
        addIssue(report, TimelineIssueSeverity::Warning, "missing-table",
                 "missing Timeline table '" + std::string(key) + "'");
        return nullptr;
    }
    if (!value->IsArray()) {
        addIssue(report, TimelineIssueSeverity::Error, "invalid-table",
                 "Timeline table '" + std::string(key) + "' must be an array");
        return nullptr;
    }
    return value;
}

void collectIndices(const JsonValue& table, const std::string_view tableName,
                    const std::string_view indexCode, std::unordered_set<int>& out,
                    TimelineValidationReport& report) {
    out.reserve(table.array_value.size());
    for (std::size_t position = 0; position < table.array_value.size(); ++position) {
        const JsonValue& entry = table.array_value[position];
        const std::string where = std::string(tableName) + "[" + std::to_string(position) + "]";
        if (!entry.IsObject()) {
            addIssue(report, TimelineIssueSeverity::Error, "invalid-entry",
                     where + " must be an object");
            continue;
        }
        int index = -1;
        bool present = false;
        if (!readInteger(entry, "index", index, present) || !present) {
            addIssue(report, TimelineIssueSeverity::Error, std::string(indexCode),
                     where + " needs an integer 'index'");
            continue;
        }
        if (!out.insert(index).second) {
            addIssue(report, TimelineIssueSeverity::Error, "duplicate-index",
                     where + " reuses " + std::string(tableName) + " index " +
                         std::to_string(index));
        }
    }
}

void checkReference(const JsonValue& entry, const std::string_view field,
                    const std::string_view targetName, const std::unordered_set<int>& targets,
                    const bool allowNegative, const std::string_view where,
                    TimelineValidationReport& report) {
    int value = 0;
    bool present = false;
    if (!readInteger(entry, field, value, present) || !present) {
        addIssue(report, TimelineIssueSeverity::Error, "invalid-reference",
                 std::string(where) + " needs an integer '" + std::string(field) + "'");
        return;
    }
    if (allowNegative && value < 0) {
        return;
    }
    if (targets.find(value) == targets.end()) {
        addIssue(report, TimelineIssueSeverity::Error, "dangling-reference",
                 std::string(where) + " references missing " + std::string(targetName) + " index " +
                     std::to_string(value));
    }
}

#endif

} // namespace

struct TimelineDocument::Impl {
    std::string path;
    std::size_t undoLimit = 64;
    std::uint64_t revision = 0;
    std::uint64_t savedRevision = 0;
    std::vector<std::string> undo;
    std::vector<std::string> redo;
    std::vector<TimelineBindingInfo> bindings;
    std::vector<TimelineTrackInfo> tracks;
    std::vector<TimelineClipInfo> clips;
    std::vector<TimelineMarkerInfo> markers;
    bool open = false;
#if defined(HBN_EDITOR_HAS_PARCEL_JSON)
    JsonValue root;
#endif
};

TimelineDocument::TimelineDocument(const std::size_t undoLimit) : impl_(std::make_unique<Impl>()) {
    impl_->undoLimit = undoLimit;
}

TimelineDocument::~TimelineDocument() = default;

TimelineDocument::TimelineDocument(TimelineDocument&&) noexcept = default;

TimelineDocument& TimelineDocument::operator=(TimelineDocument&&) noexcept = default;

#if defined(HBN_EDITOR_HAS_PARCEL_JSON)

bool TimelineDocument::beginEdit(std::string& snapshot, std::string* error) {
    if (!impl_ || !impl_->open) {
        setError(error, "no timeline document is open");
        return false;
    }
    if (!ensureTables(impl_->root, error)) {
        return false;
    }
    snapshot = parcel::assets::SerializeJson(impl_->root, false);
    return true;
}

void TimelineDocument::commitEdit(std::string snapshot) {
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

void TimelineDocument::refreshCaches() {
    if (!impl_) {
        return;
    }
    refreshCache(impl_->root, impl_->bindings, impl_->tracks, impl_->clips, impl_->markers);
}

void TimelineDocument::clearEditHistory() {
    if (!impl_) {
        return;
    }
    impl_->undo.clear();
    impl_->redo.clear();
}

bool TimelineDocument::createNew(std::string name, std::string* error) {
    if (!impl_) {
        impl_ = std::make_unique<Impl>();
    }

    JsonValue root = makeObject();
    setMember(root, "version", makeNumber(kTimelineDocumentVersion));
    setMember(root, "name", makeString(name.empty() ? "Timeline" : std::move(name)));
    setMember(root, "duration", makeNumber(0.0));
    setMember(root, "bindings", makeArray());
    setMember(root, "tracks", makeArray());
    setMember(root, "clips", makeArray());
    setMember(root, "markers", makeArray());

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

bool TimelineDocument::loadFromText(const std::string_view text, std::string* error) {
    auto parsed = parcel::assets::ParseJson(text);
    if (!parsed) {
        setError(error, "timeline JSON: " + parsed.GetError().ToString());
        return false;
    }
    if (!parsed.Value().IsObject()) {
        setError(error, "timeline JSON: root must be an object");
        return false;
    }

    if (!impl_) {
        impl_ = std::make_unique<Impl>();
    }
    impl_->root = std::move(parsed.Value());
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

bool TimelineDocument::loadFromFile(const std::string_view path, platform::IFileSystem& files,
                                    std::string* error) {
    if (path.empty()) {
        setError(error, "timeline file path is empty");
        return false;
    }
    const auto bytes = files.readFile(path);
    if (!bytes) {
        setError(error, "failed to read timeline file: " + bytes.error());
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

std::string TimelineDocument::toText(const bool pretty) const {
    if (!impl_ || !impl_->open) {
        return {};
    }
    return parcel::assets::SerializeJson(impl_->root, pretty);
}

bool TimelineDocument::saveToFile(const std::string_view path, platform::IFileSystem& files,
                                  const bool pretty, std::string* error) const {
    if (!impl_ || !impl_->open) {
        setError(error, "no timeline document is open");
        return false;
    }
    if (path.empty()) {
        setError(error, "timeline file path is empty");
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
        setError(error, "failed to write timeline temporary file: " + written.error());
        (void)files.removeFile(temporary);
        return false;
    }
    const auto replaced = files.replaceFile(temporary, path);
    if (!replaced) {
        setError(error, "failed to replace timeline file: " + replaced.error());
        (void)files.removeFile(temporary);
        return false;
    }
    impl_->path = std::string(path);
    impl_->savedRevision = impl_->revision;
    clearError(error);
    return true;
}

bool TimelineDocument::isOpen() const noexcept { return impl_ && impl_->open; }

bool TimelineDocument::isDirty() const noexcept {
    return impl_ && impl_->open && impl_->revision != impl_->savedRevision;
}

const std::string& TimelineDocument::path() const noexcept {
    static const std::string empty;
    return impl_ ? impl_->path : empty;
}

TimelineDocumentSummary TimelineDocument::summary() const {
    TimelineDocumentSummary result;
    if (!impl_ || !impl_->open) {
        return result;
    }
    const JsonValue& root = impl_->root;
    int version = 0;
    bool present = false;
    if (readInteger(root, "version", version, present) && present) {
        result.version = version;
    }
    (void)readString(root, "name", result.name);
    (void)readNumber(root, "duration", result.duration);
    if (const JsonValue* editor = findMember(root, "editor");
        editor != nullptr && editor->IsObject()) {
        double frameRate = 0.0;
        if (readNumber(*editor, "frameRate", frameRate) && frameRate > 0.0) {
            result.frameRate = frameRate;
        }
    }
    const auto countTable = [&root](const std::string_view key) -> std::size_t {
        const JsonValue* table = findMember(root, key);
        return table != nullptr && table->IsArray() ? table->array_value.size() : 0;
    };
    result.bindings = countTable("bindings");
    result.tracks = countTable("tracks");
    result.clips = countTable("clips");
    result.markers = countTable("markers");
    return result;
}

bool TimelineDocument::canUndo() const noexcept {
    return impl_ && impl_->open && !impl_->undo.empty();
}

bool TimelineDocument::canRedo() const noexcept {
    return impl_ && impl_->open && !impl_->redo.empty();
}

bool TimelineDocument::undo() {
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
    ++impl_->revision;
    refreshCaches();
    return true;
}

bool TimelineDocument::redo() {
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

bool TimelineDocument::setName(std::string name, std::string* error) {
    if (name.empty()) {
        setError(error, "timeline name must not be empty");
        return false;
    }
    std::string snapshot;
    if (!beginEdit(snapshot, error)) {
        return false;
    }
    setMember(impl_->root, "name", makeString(std::move(name)));
    commitEdit(std::move(snapshot));
    clearError(error);
    return true;
}

bool TimelineDocument::setDuration(const double duration, std::string* error) {
    if (!std::isfinite(duration) || duration < 0.0) {
        setError(error, "timeline duration must be a finite non-negative number");
        return false;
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

const std::vector<TimelineBindingInfo>& TimelineDocument::bindings() const noexcept {
    static const std::vector<TimelineBindingInfo> empty;
    return impl_ ? impl_->bindings : empty;
}

const std::vector<TimelineTrackInfo>& TimelineDocument::tracks() const noexcept {
    static const std::vector<TimelineTrackInfo> empty;
    return impl_ ? impl_->tracks : empty;
}

const std::vector<TimelineClipInfo>& TimelineDocument::clips() const noexcept {
    static const std::vector<TimelineClipInfo> empty;
    return impl_ ? impl_->clips : empty;
}

const std::vector<TimelineMarkerInfo>& TimelineDocument::markers() const noexcept {
    static const std::vector<TimelineMarkerInfo> empty;
    return impl_ ? impl_->markers : empty;
}

int TimelineDocument::addBinding(std::string name, std::string kind, std::string* error) {
    if (!impl_ || !impl_->open) {
        setError(error, "no timeline document is open");
        return -1;
    }
    if (name.empty() || kind.empty()) {
        setError(error, "binding name and kind must not be empty");
        return -1;
    }
    std::string snapshot;
    if (!beginEdit(snapshot, error)) {
        return -1;
    }
    JsonValue* bindings = findMember(impl_->root, "bindings");
    const int index = static_cast<int>(bindings->array_value.size());
    JsonValue entry = makeObject();
    setMember(entry, "index", makeNumber(static_cast<double>(index)));
    setMember(entry, "name", makeString(std::move(name)));
    setMember(entry, "kind", makeString(std::move(kind)));
    bindings->array_value.push_back(std::move(entry));
    normalizeIndices(impl_->root);
    const int addedIndex = static_cast<int>(bindings->array_value.size()) - 1;
    commitEdit(std::move(snapshot));
    clearError(error);
    return addedIndex;
}

bool TimelineDocument::removeBinding(const int index, std::string* error) {
    if (!impl_ || !impl_->open) {
        setError(error, "no timeline document is open");
        return false;
    }
    if (findInfoByIndex(impl_->bindings, index) == nullptr) {
        setError(error, "binding index " + std::to_string(index) + " does not exist");
        return false;
    }
    std::string snapshot;
    if (!beginEdit(snapshot, error)) {
        return false;
    }
    JsonValue* bindings = findMember(impl_->root, "bindings");
    JsonValue* entry = findEntry(*bindings, index);
    if (entry == nullptr) {
        setError(error, "binding index " + std::to_string(index) + " does not exist");
        return false;
    }
    const std::size_t position = entryPosition(*bindings, entry);
    bindings->array_value.erase(bindings->array_value.begin() +
                                static_cast<std::ptrdiff_t>(position));
    normalizeIndices(impl_->root);
    commitEdit(std::move(snapshot));
    clearError(error);
    return true;
}

bool TimelineDocument::updateBinding(const int index, std::string name, std::string kind,
                                     std::string* error) {
    if (!impl_ || !impl_->open) {
        setError(error, "no timeline document is open");
        return false;
    }
    if (name.empty() || kind.empty()) {
        setError(error, "binding name and kind must not be empty");
        return false;
    }
    if (findInfoByIndex(impl_->bindings, index) == nullptr) {
        setError(error, "binding index " + std::to_string(index) + " does not exist");
        return false;
    }
    std::string snapshot;
    if (!beginEdit(snapshot, error)) {
        return false;
    }
    JsonValue* bindings = findMember(impl_->root, "bindings");
    JsonValue* entry = findEntry(*bindings, index);
    if (entry == nullptr) {
        setError(error, "binding index " + std::to_string(index) + " does not exist");
        return false;
    }
    setMember(*entry, "name", makeString(std::move(name)));
    setMember(*entry, "kind", makeString(std::move(kind)));
    commitEdit(std::move(snapshot));
    clearError(error);
    return true;
}

int TimelineDocument::addTrack(std::string kind, std::string name, const int binding,
                               std::string* error) {
    if (!impl_ || !impl_->open) {
        setError(error, "no timeline document is open");
        return -1;
    }
    if (kind.empty() || name.empty()) {
        setError(error, "track kind and name must not be empty");
        return -1;
    }
    if (binding >= 0 && findInfoByIndex(impl_->bindings, binding) == nullptr) {
        setError(error, "track binding " + std::to_string(binding) + " does not exist");
        return -1;
    }
    std::string snapshot;
    if (!beginEdit(snapshot, error)) {
        return -1;
    }
    JsonValue* tracks = findMember(impl_->root, "tracks");
    const int index = static_cast<int>(tracks->array_value.size());
    JsonValue entry = makeObject();
    setMember(entry, "index", makeNumber(static_cast<double>(index)));
    setMember(entry, "kind", makeString(std::move(kind)));
    setMember(entry, "name", makeString(std::move(name)));
    setMember(entry, "binding", makeNumber(static_cast<double>(binding)));
    setMember(entry, "clips", makeArray());
    tracks->array_value.push_back(std::move(entry));
    normalizeIndices(impl_->root);
    const int addedIndex = static_cast<int>(tracks->array_value.size()) - 1;
    commitEdit(std::move(snapshot));
    clearError(error);
    return addedIndex;
}

int TimelineDocument::addSubTrack(const int parent, std::string name, std::string* error) {
    if (!impl_ || !impl_->open) {
        setError(error, "no timeline document is open");
        return -1;
    }
    if (name.empty()) {
        setError(error, "track name must not be empty");
        return -1;
    }
    const TimelineTrackInfo* parentTrack = findInfoByIndex(impl_->tracks, parent);
    if (parentTrack == nullptr) {
        setError(error, "parent track index " + std::to_string(parent) + " does not exist");
        return -1;
    }
    if (parentTrack->kind != "animation") {
        setError(error, "override tracks require an animation parent");
        return -1;
    }
    if (parentTrack->parent >= 0) {
        setError(error, "override tracks cannot be nested");
        return -1;
    }
    if (parentTrack->binding < 0) {
        setError(error, "parent track has no binding");
        return -1;
    }
    std::string snapshot;
    if (!beginEdit(snapshot, error)) {
        return -1;
    }
    JsonValue* tracks = findMember(impl_->root, "tracks");
    JsonValue entry = makeObject();
    setMember(entry, "index", makeNumber(static_cast<double>(tracks->array_value.size())));
    setMember(entry, "kind", makeString("animation"));
    setMember(entry, "name", makeString(std::move(name)));
    setMember(entry, "binding", makeNumber(static_cast<double>(parentTrack->binding)));
    setMember(entry, "parent", makeNumber(static_cast<double>(parent)));
    setMember(entry, "clips", makeArray());
    tracks->array_value.push_back(std::move(entry));
    normalizeIndices(impl_->root);
    const int addedIndex = static_cast<int>(tracks->array_value.size()) - 1;
    commitEdit(std::move(snapshot));
    clearError(error);
    return addedIndex;
}

bool TimelineDocument::removeTrack(const int index, std::string* error) {
    if (!impl_ || !impl_->open) {
        setError(error, "no timeline document is open");
        return false;
    }
    if (findInfoByIndex(impl_->tracks, index) == nullptr) {
        setError(error, "track index " + std::to_string(index) + " does not exist");
        return false;
    }
    std::string snapshot;
    if (!beginEdit(snapshot, error)) {
        return false;
    }
    JsonValue* tracks = findMember(impl_->root, "tracks");
    JsonValue* entry = findEntry(*tracks, index);
    if (entry == nullptr) {
        setError(error, "track index " + std::to_string(index) + " does not exist");
        return false;
    }
    const std::size_t position = entryPosition(*tracks, entry);
    tracks->array_value.erase(tracks->array_value.begin() + static_cast<std::ptrdiff_t>(position));
    normalizeIndices(impl_->root);
    commitEdit(std::move(snapshot));
    clearError(error);
    return true;
}

bool TimelineDocument::updateTrack(const int index, std::string name, const int binding,
                                   std::string* error) {
    if (!impl_ || !impl_->open) {
        setError(error, "no timeline document is open");
        return false;
    }
    if (name.empty()) {
        setError(error, "track name must not be empty");
        return false;
    }
    if (binding >= 0 && findInfoByIndex(impl_->bindings, binding) == nullptr) {
        setError(error, "track binding " + std::to_string(binding) + " does not exist");
        return false;
    }
    if (findInfoByIndex(impl_->tracks, index) == nullptr) {
        setError(error, "track index " + std::to_string(index) + " does not exist");
        return false;
    }
    std::string snapshot;
    if (!beginEdit(snapshot, error)) {
        return false;
    }
    JsonValue* tracks = findMember(impl_->root, "tracks");
    JsonValue* entry = findEntry(*tracks, index);
    if (entry == nullptr) {
        setError(error, "track index " + std::to_string(index) + " does not exist");
        return false;
    }
    setMember(*entry, "name", makeString(std::move(name)));
    setMember(*entry, "binding", makeNumber(static_cast<double>(binding)));
    commitEdit(std::move(snapshot));
    clearError(error);
    return true;
}

bool TimelineDocument::setTrackMuted(const int index, const bool muted, std::string* error) {
    if (!impl_ || !impl_->open) {
        setError(error, "no timeline document is open");
        return false;
    }
    const TimelineTrackInfo* track = findInfoByIndex(impl_->tracks, index);
    if (track == nullptr) {
        setError(error, "track index " + std::to_string(index) + " does not exist");
        return false;
    }
    if (track->muted == muted) {
        clearError(error);
        return true;
    }
    std::string snapshot;
    if (!beginEdit(snapshot, error)) {
        return false;
    }
    JsonValue* tracks = findMember(impl_->root, "tracks");
    JsonValue* entry = tracks != nullptr ? findEntry(*tracks, index) : nullptr;
    if (entry == nullptr) {
        setError(error, "track index " + std::to_string(index) + " does not exist");
        return false;
    }
    setMember(*entry, "muted", makeBool(muted));
    commitEdit(std::move(snapshot));
    clearError(error);
    return true;
}

bool TimelineDocument::setTrackOffset(const int index, const std::array<double, 3> position,
                                      const std::array<double, 3> euler, std::string* error) {
    if (!impl_ || !impl_->open) {
        setError(error, "no timeline document is open");
        return false;
    }
    for (std::size_t i = 0; i < 3; ++i) {
        if (!std::isfinite(position[i]) || !std::isfinite(euler[i])) {
            setError(error, "track offset must contain finite numbers");
            return false;
        }
    }
    const TimelineTrackInfo* track = findInfoByIndex(impl_->tracks, index);
    if (track == nullptr) {
        setError(error, "track index " + std::to_string(index) + " does not exist");
        return false;
    }
    if (track->hasOffset && track->offsetPosition == position && track->offsetEuler == euler) {
        clearError(error);
        return true;
    }
    std::string snapshot;
    if (!beginEdit(snapshot, error)) {
        return false;
    }
    JsonValue* tracks = findMember(impl_->root, "tracks");
    JsonValue* entry = tracks != nullptr ? findEntry(*tracks, index) : nullptr;
    if (entry == nullptr) {
        setError(error, "track index " + std::to_string(index) + " does not exist");
        return false;
    }
    JsonValue* params = findMember(*entry, "params");
    if (params == nullptr || !params->IsObject()) {
        setMember(*entry, "params", makeObject());
        params = findMember(*entry, "params");
    }
    JsonValue* offset = params != nullptr ? findMember(*params, "offset") : nullptr;
    if (offset == nullptr || !offset->IsObject()) {
        setMember(*params, "offset", makeObject());
        offset = findMember(*params, "offset");
    }
    setMember(*offset, "position", makeVec3(position));
    setMember(*offset, "euler", makeVec3(euler));
    commitEdit(std::move(snapshot));
    clearError(error);
    return true;
}

bool TimelineDocument::setTrackCurves(const int index, std::string path, std::string* error) {
    if (!impl_ || !impl_->open) {
        setError(error, "no timeline document is open");
        return false;
    }
    const TimelineTrackInfo* track = findInfoByIndex(impl_->tracks, index);
    if (track == nullptr) {
        setError(error, "track index " + std::to_string(index) + " does not exist");
        return false;
    }
    if (track->curves == path) {
        clearError(error);
        return true;
    }
    std::string snapshot;
    if (!beginEdit(snapshot, error)) {
        return false;
    }
    JsonValue* tracks = findMember(impl_->root, "tracks");
    JsonValue* entry = tracks != nullptr ? findEntry(*tracks, index) : nullptr;
    if (entry == nullptr) {
        setError(error, "track index " + std::to_string(index) + " does not exist");
        return false;
    }
    if (path.empty()) {
        removeMember(*entry, "curves");
    } else {
        setMember(*entry, "curves", makeString(std::move(path)));
    }
    commitEdit(std::move(snapshot));
    clearError(error);
    return true;
}

bool TimelineDocument::setTrackNestedTimeline(const int index, std::string path,
                                              std::string* error) {
    if (!impl_ || !impl_->open) {
        setError(error, "no timeline document is open");
        return false;
    }
    const TimelineTrackInfo* track = findInfoByIndex(impl_->tracks, index);
    if (track == nullptr) {
        setError(error, "track index " + std::to_string(index) + " does not exist");
        return false;
    }
    if (track->nestedTimeline == path) {
        clearError(error);
        return true;
    }
    std::string snapshot;
    if (!beginEdit(snapshot, error)) {
        return false;
    }
    JsonValue* tracks = findMember(impl_->root, "tracks");
    JsonValue* entry = tracks != nullptr ? findEntry(*tracks, index) : nullptr;
    if (entry == nullptr) {
        setError(error, "track index " + std::to_string(index) + " does not exist");
        return false;
    }
    JsonValue* params = findMember(*entry, "params");
    if (path.empty()) {
        if (params != nullptr && params->IsObject()) {
            removeMember(*params, "nestedTimeline");
            removeMember(*params, "timeline");
        }
    } else {
        if (params == nullptr || !params->IsObject()) {
            setMember(*entry, "params", makeObject());
            params = findMember(*entry, "params");
        }
        setMember(*params, "nestedTimeline", makeString(std::move(path)));
        removeMember(*params, "timeline");
    }
    commitEdit(std::move(snapshot));
    clearError(error);
    return true;
}

bool TimelineDocument::setTrackMatchTargetFields(const int index, const std::uint32_t mask,
                                                 std::string* error) {
    if (!impl_ || !impl_->open) {
        setError(error, "no timeline document is open");
        return false;
    }
    if ((mask & ~0x3FU) != 0U) {
        setError(error, "match target fields only use the lower six bits");
        return false;
    }
    const TimelineTrackInfo* track = findInfoByIndex(impl_->tracks, index);
    if (track == nullptr) {
        setError(error, "track index " + std::to_string(index) + " does not exist");
        return false;
    }
    if (track->matchTargetFields == mask) {
        clearError(error);
        return true;
    }
    std::string snapshot;
    if (!beginEdit(snapshot, error)) {
        return false;
    }
    JsonValue* tracks = findMember(impl_->root, "tracks");
    JsonValue* entry = tracks != nullptr ? findEntry(*tracks, index) : nullptr;
    if (entry == nullptr) {
        setError(error, "track index " + std::to_string(index) + " does not exist");
        return false;
    }
    JsonValue* params = findMember(*entry, "params");
    if (params == nullptr || !params->IsObject()) {
        setMember(*entry, "params", makeObject());
        params = findMember(*entry, "params");
    }
    writeMatchTargetFields(*params, mask);
    commitEdit(std::move(snapshot));
    clearError(error);
    return true;
}

bool TimelineDocument::setTrackInfiniteClip(const int index, std::string clipPath, std::string loop,
                                            const bool removeStartOffset, const bool applyFootIK,
                                            const std::array<double, 3> position,
                                            const std::array<double, 3> euler, std::string* error) {
    if (!impl_ || !impl_->open) {
        setError(error, "no timeline document is open");
        return false;
    }
    if (clipPath.empty()) {
        setError(error, "infinite clip path must not be empty");
        return false;
    }
    if (!loop.empty() && loop != "off" && loop != "on" && loop != "useSourceAsset") {
        setError(error, "infinite clip loop must be off, on, useSourceAsset or empty");
        return false;
    }
    for (std::size_t i = 0; i < 3; ++i) {
        if (!std::isfinite(position[i]) || !std::isfinite(euler[i])) {
            setError(error, "infinite clip offset must contain finite numbers");
            return false;
        }
    }
    const TimelineTrackInfo* track = findInfoByIndex(impl_->tracks, index);
    if (track == nullptr) {
        setError(error, "track index " + std::to_string(index) + " does not exist");
        return false;
    }
    if (track->kind != "animation") {
        setError(error, "infinite clip is only supported on animation tracks");
        return false;
    }
    if (!track->clips.empty()) {
        setError(error, "infinite clip requires a track with no clips");
        return false;
    }
    if (track->hasInfiniteClip && track->infiniteClipPath == clipPath &&
        track->infiniteClipLoop == loop && track->infiniteRemoveStartOffset == removeStartOffset &&
        track->infiniteApplyFootIK == applyFootIK && track->infiniteClipPosition == position &&
        track->infiniteClipEuler == euler) {
        clearError(error);
        return true;
    }
    std::string snapshot;
    if (!beginEdit(snapshot, error)) {
        return false;
    }
    JsonValue* tracks = findMember(impl_->root, "tracks");
    JsonValue* entry = tracks != nullptr ? findEntry(*tracks, index) : nullptr;
    if (entry == nullptr) {
        setError(error, "track index " + std::to_string(index) + " does not exist");
        return false;
    }
    JsonValue* params = findMember(*entry, "params");
    if (params == nullptr || !params->IsObject()) {
        setMember(*entry, "params", makeObject());
        params = findMember(*entry, "params");
    }
    JsonValue infinite = makeObject();
    setMember(infinite, "clip", makeString(std::move(clipPath)));
    if (!loop.empty()) {
        setMember(infinite, "loop", makeString(std::move(loop)));
    }
    setMember(infinite, "removeStartOffset", makeBool(removeStartOffset));
    setMember(infinite, "applyFootIK", makeBool(applyFootIK));
    JsonValue offset = makeObject();
    setMember(offset, "position", makeVec3(position));
    setMember(offset, "euler", makeVec3(euler));
    setMember(infinite, "offset", std::move(offset));
    setMember(*params, "infiniteClip", std::move(infinite));
    commitEdit(std::move(snapshot));
    clearError(error);
    return true;
}

bool TimelineDocument::clearTrackInfiniteClip(const int index, std::string* error) {
    if (!impl_ || !impl_->open) {
        setError(error, "no timeline document is open");
        return false;
    }
    const TimelineTrackInfo* track = findInfoByIndex(impl_->tracks, index);
    if (track == nullptr) {
        setError(error, "track index " + std::to_string(index) + " does not exist");
        return false;
    }
    if (!track->hasInfiniteClip) {
        clearError(error);
        return true;
    }
    std::string snapshot;
    if (!beginEdit(snapshot, error)) {
        return false;
    }
    JsonValue* tracks = findMember(impl_->root, "tracks");
    JsonValue* entry = tracks != nullptr ? findEntry(*tracks, index) : nullptr;
    JsonValue* params = entry != nullptr ? findMember(*entry, "params") : nullptr;
    if (entry == nullptr || params == nullptr || !params->IsObject()) {
        setError(error, "track index " + std::to_string(index) + " has no params object");
        return false;
    }
    removeMember(*params, "infiniteClip");
    commitEdit(std::move(snapshot));
    clearError(error);
    return true;
}

int TimelineDocument::addClip(const int track, std::string displayName, const double start,
                              const double duration, std::string* error) {
    if (!impl_ || !impl_->open) {
        setError(error, "no timeline document is open");
        return -1;
    }
    if (displayName.empty()) {
        setError(error, "clip display name must not be empty");
        return -1;
    }
    if (!std::isfinite(start) || start < 0.0 || !std::isfinite(duration) || duration < 0.0) {
        setError(error, "clip start and duration must be finite non-negative numbers");
        return -1;
    }
    if (findInfoByIndex(impl_->tracks, track) == nullptr) {
        setError(error, "clip track " + std::to_string(track) + " does not exist");
        return -1;
    }
    std::string snapshot;
    if (!beginEdit(snapshot, error)) {
        return -1;
    }
    JsonValue* clips = findMember(impl_->root, "clips");
    const int index = static_cast<int>(clips->array_value.size());
    JsonValue entry = makeObject();
    setMember(entry, "index", makeNumber(static_cast<double>(index)));
    setMember(entry, "track", makeNumber(static_cast<double>(track)));
    setMember(entry, "displayName", makeString(std::move(displayName)));
    setMember(entry, "start", makeNumber(start));
    setMember(entry, "duration", makeNumber(duration));
    setMember(entry, "asset", makeObject());
    clips->array_value.push_back(std::move(entry));
    normalizeIndices(impl_->root);
    const int addedIndex = static_cast<int>(clips->array_value.size()) - 1;
    commitEdit(std::move(snapshot));
    clearError(error);
    return addedIndex;
}

bool TimelineDocument::removeClip(const int index, std::string* error) {
    if (!impl_ || !impl_->open) {
        setError(error, "no timeline document is open");
        return false;
    }
    if (findInfoByIndex(impl_->clips, index) == nullptr) {
        setError(error, "clip index " + std::to_string(index) + " does not exist");
        return false;
    }
    std::string snapshot;
    if (!beginEdit(snapshot, error)) {
        return false;
    }
    JsonValue* clips = findMember(impl_->root, "clips");
    JsonValue* entry = findEntry(*clips, index);
    if (entry == nullptr) {
        setError(error, "clip index " + std::to_string(index) + " does not exist");
        return false;
    }
    const std::size_t position = entryPosition(*clips, entry);
    clips->array_value.erase(clips->array_value.begin() + static_cast<std::ptrdiff_t>(position));
    normalizeIndices(impl_->root);
    commitEdit(std::move(snapshot));
    clearError(error);
    return true;
}

bool TimelineDocument::removeClips(std::vector<int> indices, std::string* error) {
    if (!impl_ || !impl_->open) {
        setError(error, "no timeline document is open");
        return false;
    }
    std::sort(indices.begin(), indices.end());
    indices.erase(std::unique(indices.begin(), indices.end()), indices.end());
    if (indices.empty()) {
        clearError(error);
        return true;
    }
    for (const int index : indices) {
        if (findInfoByIndex(impl_->clips, index) == nullptr) {
            setError(error, "clip index " + std::to_string(index) + " does not exist");
            return false;
        }
    }
    std::string snapshot;
    if (!beginEdit(snapshot, error)) {
        return false;
    }
    JsonValue* clips = findMember(impl_->root, "clips");
    std::vector<std::size_t> positions;
    positions.reserve(indices.size());
    for (const int index : indices) {
        JsonValue* entry = clips != nullptr ? findEntry(*clips, index) : nullptr;
        if (entry == nullptr) {
            setError(error, "clip index " + std::to_string(index) + " does not exist");
            return false;
        }
        positions.push_back(entryPosition(*clips, entry));
    }
    std::sort(positions.begin(), positions.end(), std::greater<>());
    for (const std::size_t position : positions) {
        clips->array_value.erase(clips->array_value.begin() +
                                 static_cast<std::ptrdiff_t>(position));
    }
    normalizeIndices(impl_->root);
    commitEdit(std::move(snapshot));
    clearError(error);
    return true;
}

bool TimelineDocument::offsetClips(std::vector<int> indices, const double delta,
                                   std::string* error) {
    if (!impl_ || !impl_->open) {
        setError(error, "no timeline document is open");
        return false;
    }
    if (!std::isfinite(delta)) {
        setError(error, "clip offset must be a finite number");
        return false;
    }
    std::sort(indices.begin(), indices.end());
    indices.erase(std::unique(indices.begin(), indices.end()), indices.end());
    if (indices.empty() || std::fabs(delta) <= kTimelineEditEpsilon) {
        clearError(error);
        return true;
    }
    for (const int index : indices) {
        const TimelineClipInfo* clip = findInfoByIndex(impl_->clips, index);
        if (clip == nullptr) {
            setError(error, "clip index " + std::to_string(index) + " does not exist");
            return false;
        }
        if (clip->start + delta < -kTimelineEditEpsilon) {
            setError(error, "offset would move a clip before 0");
            return false;
        }
    }
    std::string snapshot;
    if (!beginEdit(snapshot, error)) {
        return false;
    }
    JsonValue* clips = findMember(impl_->root, "clips");
    for (const int index : indices) {
        JsonValue* entry = clips != nullptr ? findEntry(*clips, index) : nullptr;
        const TimelineClipInfo* clip = findInfoByIndex(impl_->clips, index);
        if (entry == nullptr || clip == nullptr) {
            setError(error, "clip index " + std::to_string(index) + " does not exist");
            return false;
        }
        setMember(*entry, "start", makeNumber(std::max(0.0, clip->start + delta)));
    }
    normalizeIndices(impl_->root);
    commitEdit(std::move(snapshot));
    clearError(error);
    return true;
}

bool TimelineDocument::rippleDeleteClip(const int index, std::string* error) {
    if (!impl_ || !impl_->open) {
        setError(error, "no timeline document is open");
        return false;
    }
    const TimelineClipInfo* clip = findInfoByIndex(impl_->clips, index);
    if (clip == nullptr) {
        setError(error, "clip index " + std::to_string(index) + " does not exist");
        return false;
    }
    const int track = clip->track;
    const double duration = clip->duration;
    const double end = clip->start + duration;
    std::string snapshot;
    if (!beginEdit(snapshot, error)) {
        return false;
    }
    JsonValue* clips = findMember(impl_->root, "clips");
    JsonValue* entry = clips != nullptr ? findEntry(*clips, index) : nullptr;
    if (entry == nullptr) {
        setError(error, "clip index " + std::to_string(index) + " does not exist");
        return false;
    }
    const std::size_t position = entryPosition(*clips, entry);
    clips->array_value.erase(clips->array_value.begin() + static_cast<std::ptrdiff_t>(position));
    if (duration > kTimelineEditEpsilon) {
        for (JsonValue& candidate : clips->array_value) {
            int candidateTrack = 0;
            bool present = false;
            if (!candidate.IsObject() ||
                !readInteger(candidate, "track", candidateTrack, present) || !present ||
                candidateTrack != track) {
                continue;
            }
            const double start = readNumberField(candidate, "start", 0.0);
            if (start >= end - kTimelineEditEpsilon) {
                setMember(candidate, "start", makeNumber(std::max(0.0, start - duration)));
            }
        }
    }
    normalizeIndices(impl_->root);
    commitEdit(std::move(snapshot));
    clearError(error);
    return true;
}

bool TimelineDocument::insertGap(const int track, const double time, const double duration,
                                 std::string* error) {
    if (!impl_ || !impl_->open) {
        setError(error, "no timeline document is open");
        return false;
    }
    if (!std::isfinite(time) || time < 0.0 || !std::isfinite(duration) || duration < 0.0) {
        setError(error, "gap time and duration must be finite non-negative numbers");
        return false;
    }
    if (findInfoByIndex(impl_->tracks, track) == nullptr) {
        setError(error, "track index " + std::to_string(track) + " does not exist");
        return false;
    }
    if (duration <= kTimelineEditEpsilon) {
        clearError(error);
        return true;
    }
    std::string snapshot;
    if (!beginEdit(snapshot, error)) {
        return false;
    }
    JsonValue* clips = findMember(impl_->root, "clips");
    for (JsonValue& candidate : clips->array_value) {
        int candidateTrack = 0;
        bool present = false;
        if (!candidate.IsObject() || !readInteger(candidate, "track", candidateTrack, present) ||
            !present || candidateTrack != track) {
            continue;
        }
        const double start = readNumberField(candidate, "start", 0.0);
        if (start >= time - kTimelineEditEpsilon) {
            setMember(candidate, "start", makeNumber(start + duration));
        }
    }
    normalizeIndices(impl_->root);
    commitEdit(std::move(snapshot));
    clearError(error);
    return true;
}

bool TimelineDocument::updateClip(const int index, std::string displayName, const double start,
                                  const double duration, std::string* error) {
    if (!impl_ || !impl_->open) {
        setError(error, "no timeline document is open");
        return false;
    }
    if (displayName.empty()) {
        setError(error, "clip display name must not be empty");
        return false;
    }
    if (!std::isfinite(start) || start < 0.0 || !std::isfinite(duration) || duration < 0.0) {
        setError(error, "clip start and duration must be finite non-negative numbers");
        return false;
    }
    if (findInfoByIndex(impl_->clips, index) == nullptr) {
        setError(error, "clip index " + std::to_string(index) + " does not exist");
        return false;
    }
    std::string snapshot;
    if (!beginEdit(snapshot, error)) {
        return false;
    }
    JsonValue* clips = findMember(impl_->root, "clips");
    JsonValue* entry = findEntry(*clips, index);
    if (entry == nullptr) {
        setError(error, "clip index " + std::to_string(index) + " does not exist");
        return false;
    }
    setMember(*entry, "displayName", makeString(std::move(displayName)));
    setMember(*entry, "start", makeNumber(start));
    setMember(*entry, "duration", makeNumber(duration));
    normalizeIndices(impl_->root);
    commitEdit(std::move(snapshot));
    clearError(error);
    return true;
}

bool TimelineDocument::replaceClipAsset(const int target, const int source, std::string* error) {
    if (!impl_ || !impl_->open) {
        setError(error, "no timeline document is open");
        return false;
    }
    if (findInfoByIndex(impl_->clips, target) == nullptr) {
        setError(error, "clip index " + std::to_string(target) + " does not exist");
        return false;
    }
    if (findInfoByIndex(impl_->clips, source) == nullptr) {
        setError(error, "clip index " + std::to_string(source) + " does not exist");
        return false;
    }
    JsonValue* clips = findMember(impl_->root, "clips");
    JsonValue* targetEntry = clips != nullptr ? findEntry(*clips, target) : nullptr;
    JsonValue* sourceEntry = clips != nullptr ? findEntry(*clips, source) : nullptr;
    const JsonValue* sourceAsset =
        sourceEntry != nullptr ? findMember(*sourceEntry, "asset") : nullptr;
    if (targetEntry == nullptr || sourceEntry == nullptr || sourceAsset == nullptr ||
        !sourceAsset->IsObject()) {
        setError(error, "both clips must exist and the source clip needs an asset");
        return false;
    }
    std::string snapshot;
    if (!beginEdit(snapshot, error)) {
        return false;
    }
    setMember(*targetEntry, "asset", *sourceAsset);
    commitEdit(std::move(snapshot));
    clearError(error);
    return true;
}

bool TimelineDocument::setClipAssetSource(const int index, std::string type, std::string path,
                                          std::string* error) {
    if (!impl_ || !impl_->open) {
        setError(error, "no timeline document is open");
        return false;
    }
    const TimelineClipInfo* clip = findInfoByIndex(impl_->clips, index);
    if (clip == nullptr) {
        setError(error, "clip index " + std::to_string(index) + " does not exist");
        return false;
    }
    if (type.empty()) {
        type = clip->assetType;
    }
    if (type.empty()) {
        setError(error, "clip asset type must not be empty");
        return false;
    }
    if (path.empty()) {
        setError(error, "clip asset path must not be empty");
        return false;
    }
    const bool knownType = type == "animationClip" || type == "audioClip" || type == "activation" ||
                           type == "control" || type == "signal" || type == "custom";
    if (!knownType) {
        setError(error, "unknown clip asset type: " + type);
        return false;
    }
    std::string key = "path";
    if (type == "animationClip" || type == "audioClip") {
        key = "clip";
    } else if (type == "signal") {
        key = "signal";
    } else if (type == "control") {
        key = "prefab";
    }
    std::string snapshot;
    if (!beginEdit(snapshot, error)) {
        return false;
    }
    JsonValue* clips = findMember(impl_->root, "clips");
    JsonValue* entry = clips != nullptr ? findEntry(*clips, index) : nullptr;
    if (entry == nullptr) {
        setError(error, "clip index " + std::to_string(index) + " does not exist");
        return false;
    }
    JsonValue* asset = findMember(*entry, "asset");
    if (asset == nullptr || !asset->IsObject()) {
        setMember(*entry, "asset", makeObject());
        asset = findMember(*entry, "asset");
    }
    setMember(*asset, "type", makeString(std::move(type)));
    for (const char* candidate :
         {"clip", "prefab", "sourceGameObject", "signal", "timeline", "path"}) {
        if (key != candidate) {
            removeMember(*asset, candidate);
        }
    }
    setMember(*asset, std::move(key), makeString(std::move(path)));
    commitEdit(std::move(snapshot));
    clearError(error);
    return true;
}

bool TimelineDocument::patchClip(const int index, const double start, const double duration,
                                 const double clipIn, const double timeScale, std::string* error) {
    if (!impl_ || !impl_->open) {
        setError(error, "no timeline document is open");
        return false;
    }
    if (!std::isfinite(start) || !std::isfinite(duration) || !std::isfinite(clipIn) ||
        !std::isfinite(timeScale)) {
        setError(error, "clip patch values must be finite");
        return false;
    }
    if (start < 0.0 || duration <= 0.0 || clipIn < 0.0 || timeScale <= 0.0) {
        setError(error, "clip patch needs start >= 0, duration > 0, clipIn >= 0, timeScale > 0");
        return false;
    }
    const TimelineClipInfo* clip = findInfoByIndex(impl_->clips, index);
    if (clip == nullptr) {
        setError(error, "clip index " + std::to_string(index) + " does not exist");
        return false;
    }
    if (clip->start == start && clip->duration == duration && clip->clipIn == clipIn &&
        clip->timeScale == timeScale) {
        clearError(error);
        return true;
    }
    std::string snapshot;
    if (!beginEdit(snapshot, error)) {
        return false;
    }
    JsonValue* clips = findMember(impl_->root, "clips");
    JsonValue* entry = clips != nullptr ? findEntry(*clips, index) : nullptr;
    if (entry == nullptr) {
        setError(error, "clip index " + std::to_string(index) + " does not exist");
        return false;
    }
    setMember(*entry, "start", makeNumber(start));
    setMember(*entry, "duration", makeNumber(duration));
    setMember(*entry, "clipIn", makeNumber(clipIn));
    setMember(*entry, "timeScale", makeNumber(timeScale));
    commitEdit(std::move(snapshot));
    clearError(error);
    return true;
}

int TimelineDocument::splitClip(const int index, const double time, std::string* error) {
    if (!impl_ || !impl_->open) {
        setError(error, "no timeline document is open");
        return -1;
    }
    const TimelineClipInfo* clip = findInfoByIndex(impl_->clips, index);
    if (clip == nullptr) {
        setError(error, "clip index " + std::to_string(index) + " does not exist");
        return -1;
    }
    const double start = clip->start;
    const double end = start + clip->duration;
    if (!std::isfinite(time) || time <= start + kTimelineEditEpsilon ||
        time >= end - kTimelineEditEpsilon) {
        setError(error, "split time must lie strictly inside the clip");
        return -1;
    }
    std::string snapshot;
    if (!beginEdit(snapshot, error)) {
        return -1;
    }
    JsonValue* clips = findMember(impl_->root, "clips");
    JsonValue* entry = clips != nullptr ? findEntry(*clips, index) : nullptr;
    if (entry == nullptr) {
        setError(error, "clip index " + std::to_string(index) + " does not exist");
        return -1;
    }
    const double timeScale = readNumberField(*entry, "timeScale", 1.0);
    if (!std::isfinite(timeScale) || timeScale <= 0.0) {
        setError(error, "clip timeScale must be finite and positive");
        return -1;
    }
    const double leftDuration = time - start;
    const double rightClipIn = readNumberField(*entry, "clipIn", 0.0) + leftDuration * timeScale;
    setMember(*entry, "duration", makeNumber(leftDuration));
    JsonValue right = *entry;
    setMember(right, "start", makeNumber(time));
    setMember(right, "duration", makeNumber(end - time));
    setMember(right, "clipIn", makeNumber(rightClipIn));
    clips->array_value.push_back(std::move(right));
    normalizeIndices(impl_->root);
    const int addedIndex = static_cast<int>(clips->array_value.size()) - 1;
    commitEdit(std::move(snapshot));
    clearError(error);
    return addedIndex;
}

int TimelineDocument::duplicateClip(const int index, std::string* error) {
    if (!impl_ || !impl_->open) {
        setError(error, "no timeline document is open");
        return -1;
    }
    const TimelineClipInfo* clip = findInfoByIndex(impl_->clips, index);
    if (clip == nullptr) {
        setError(error, "clip index " + std::to_string(index) + " does not exist");
        return -1;
    }
    std::string snapshot;
    if (!beginEdit(snapshot, error)) {
        return -1;
    }
    JsonValue* clips = findMember(impl_->root, "clips");
    JsonValue* entry = clips != nullptr ? findEntry(*clips, index) : nullptr;
    if (entry == nullptr) {
        setError(error, "clip index " + std::to_string(index) + " does not exist");
        return -1;
    }
    JsonValue copy = *entry;
    setMember(copy, "start", makeNumber(clip->start + clip->duration));
    clips->array_value.push_back(std::move(copy));
    normalizeIndices(impl_->root);
    const int addedIndex = static_cast<int>(clips->array_value.size()) - 1;
    commitEdit(std::move(snapshot));
    clearError(error);
    return addedIndex;
}

bool TimelineDocument::trimClip(const int index, const double newStart, const double newEnd,
                                std::string* error) {
    if (!impl_ || !impl_->open) {
        setError(error, "no timeline document is open");
        return false;
    }
    const TimelineClipInfo* clip = findInfoByIndex(impl_->clips, index);
    if (clip == nullptr) {
        setError(error, "clip index " + std::to_string(index) + " does not exist");
        return false;
    }
    if (!std::isfinite(newStart) || !std::isfinite(newEnd) || newStart < 0.0 ||
        newEnd <= newStart) {
        setError(error, "trim range must be finite, non-negative and non-empty");
        return false;
    }
    const double oldEnd = clip->start + clip->duration;
    if (std::fabs(newStart - clip->start) <= kTimelineEditEpsilon &&
        std::fabs(newEnd - oldEnd) <= kTimelineEditEpsilon) {
        clearError(error);
        return true;
    }
    std::string snapshot;
    if (!beginEdit(snapshot, error)) {
        return false;
    }
    JsonValue* clips = findMember(impl_->root, "clips");
    JsonValue* entry = clips != nullptr ? findEntry(*clips, index) : nullptr;
    if (entry == nullptr) {
        setError(error, "clip index " + std::to_string(index) + " does not exist");
        return false;
    }
    const double timeScale = readNumberField(*entry, "timeScale", 1.0);
    if (!std::isfinite(timeScale) || timeScale <= 0.0) {
        setError(error, "clip timeScale must be finite and positive");
        return false;
    }
    const double delta = newStart - clip->start;
    const double newClipIn = readNumberField(*entry, "clipIn", 0.0) + delta * timeScale;
    if (newClipIn < -kTimelineEditEpsilon) {
        setError(error, "trim start would move the clip before its source in point");
        return false;
    }
    setMember(*entry, "start", makeNumber(newStart));
    setMember(*entry, "duration", makeNumber(newEnd - newStart));
    if (std::fabs(delta) > kTimelineEditEpsilon) {
        setMember(*entry, "clipIn", makeNumber(std::max(0.0, newClipIn)));
    }
    normalizeIndices(impl_->root);
    commitEdit(std::move(snapshot));
    clearError(error);
    return true;
}

bool TimelineDocument::setClipBlend(const int index, const double blendInDuration,
                                    const double blendOutDuration,
                                    const std::vector<TimelineCurveKey>& blendIn,
                                    const std::vector<TimelineCurveKey>& blendOut,
                                    std::string* error) {
    if (!impl_ || !impl_->open) {
        setError(error, "no timeline document is open");
        return false;
    }
    if (!std::isfinite(blendInDuration) || blendInDuration < 0.0 ||
        !std::isfinite(blendOutDuration) || blendOutDuration < 0.0) {
        setError(error, "blend durations must be finite non-negative numbers");
        return false;
    }
    if (!validateCurve(blendIn, "blendIn", error) || !validateCurve(blendOut, "blendOut", error)) {
        return false;
    }
    if (findInfoByIndex(impl_->clips, index) == nullptr) {
        setError(error, "clip index " + std::to_string(index) + " does not exist");
        return false;
    }
    std::string snapshot;
    if (!beginEdit(snapshot, error)) {
        return false;
    }
    JsonValue* clips = findMember(impl_->root, "clips");
    JsonValue* entry = clips != nullptr ? findEntry(*clips, index) : nullptr;
    if (entry == nullptr) {
        setError(error, "clip index " + std::to_string(index) + " does not exist");
        return false;
    }
    setMember(*entry, "blendInDuration", makeNumber(blendInDuration));
    setMember(*entry, "blendOutDuration", makeNumber(blendOutDuration));
    setMember(*entry, "blendIn", makeCurve(blendIn));
    setMember(*entry, "blendOut", makeCurve(blendOut));
    commitEdit(std::move(snapshot));
    clearError(error);
    return true;
}

bool TimelineDocument::setClipTiming(const int index, const double easeInDuration,
                                     const double easeOutDuration, std::string preExtrapolation,
                                     std::string postExtrapolation, std::string* error) {
    if (!impl_ || !impl_->open) {
        setError(error, "no timeline document is open");
        return false;
    }
    if (!std::isfinite(easeInDuration) || easeInDuration < 0.0 || !std::isfinite(easeOutDuration) ||
        easeOutDuration < 0.0) {
        setError(error, "ease durations must be finite non-negative numbers");
        return false;
    }
    if (!validExtrapolation(preExtrapolation) || !validExtrapolation(postExtrapolation)) {
        setError(error, "extrapolation must be none, hold, loop, pingPong or continue");
        return false;
    }
    if (findInfoByIndex(impl_->clips, index) == nullptr) {
        setError(error, "clip index " + std::to_string(index) + " does not exist");
        return false;
    }
    std::string snapshot;
    if (!beginEdit(snapshot, error)) {
        return false;
    }
    JsonValue* clips = findMember(impl_->root, "clips");
    JsonValue* entry = clips != nullptr ? findEntry(*clips, index) : nullptr;
    if (entry == nullptr) {
        setError(error, "clip index " + std::to_string(index) + " does not exist");
        return false;
    }
    setMember(*entry, "easeInDuration", makeNumber(easeInDuration));
    setMember(*entry, "easeOutDuration", makeNumber(easeOutDuration));
    setMember(*entry, "preExtrapolation", makeString(std::move(preExtrapolation)));
    setMember(*entry, "postExtrapolation", makeString(std::move(postExtrapolation)));
    commitEdit(std::move(snapshot));
    clearError(error);
    return true;
}

int TimelineDocument::addMarker(const int track, const double time, std::string type,
                                std::string signal, std::string* error) {
    if (!impl_ || !impl_->open) {
        setError(error, "no timeline document is open");
        return -1;
    }
    if (type.empty()) {
        setError(error, "marker type must not be empty");
        return -1;
    }
    if (!std::isfinite(time) || time < 0.0) {
        setError(error, "marker time must be a finite non-negative number");
        return -1;
    }
    if (findInfoByIndex(impl_->tracks, track) == nullptr) {
        setError(error, "marker track " + std::to_string(track) + " does not exist");
        return -1;
    }
    std::string snapshot;
    if (!beginEdit(snapshot, error)) {
        return -1;
    }
    JsonValue* markers = findMember(impl_->root, "markers");
    const int index = static_cast<int>(markers->array_value.size());
    JsonValue entry = makeObject();
    setMember(entry, "index", makeNumber(static_cast<double>(index)));
    setMember(entry, "track", makeNumber(static_cast<double>(track)));
    setMember(entry, "time", makeNumber(time));
    setMember(entry, "type", makeString(std::move(type)));
    setMember(entry, "signal", makeString(std::move(signal)));
    setMember(entry, "flags", makeArray());
    markers->array_value.push_back(std::move(entry));
    normalizeIndices(impl_->root);
    const int addedIndex = static_cast<int>(markers->array_value.size()) - 1;
    commitEdit(std::move(snapshot));
    clearError(error);
    return addedIndex;
}

bool TimelineDocument::removeMarker(const int index, std::string* error) {
    if (!impl_ || !impl_->open) {
        setError(error, "no timeline document is open");
        return false;
    }
    if (findInfoByIndex(impl_->markers, index) == nullptr) {
        setError(error, "marker index " + std::to_string(index) + " does not exist");
        return false;
    }
    std::string snapshot;
    if (!beginEdit(snapshot, error)) {
        return false;
    }
    JsonValue* markers = findMember(impl_->root, "markers");
    JsonValue* entry = findEntry(*markers, index);
    if (entry == nullptr) {
        setError(error, "marker index " + std::to_string(index) + " does not exist");
        return false;
    }
    const std::size_t position = entryPosition(*markers, entry);
    markers->array_value.erase(markers->array_value.begin() +
                               static_cast<std::ptrdiff_t>(position));
    normalizeIndices(impl_->root);
    commitEdit(std::move(snapshot));
    clearError(error);
    return true;
}

bool TimelineDocument::updateMarker(const int index, const double time, std::string type,
                                    std::string signal, std::string* error) {
    if (!impl_ || !impl_->open) {
        setError(error, "no timeline document is open");
        return false;
    }
    if (type.empty()) {
        setError(error, "marker type must not be empty");
        return false;
    }
    if (!std::isfinite(time) || time < 0.0) {
        setError(error, "marker time must be a finite non-negative number");
        return false;
    }
    if (findInfoByIndex(impl_->markers, index) == nullptr) {
        setError(error, "marker index " + std::to_string(index) + " does not exist");
        return false;
    }
    std::string snapshot;
    if (!beginEdit(snapshot, error)) {
        return false;
    }
    JsonValue* markers = findMember(impl_->root, "markers");
    JsonValue* entry = findEntry(*markers, index);
    if (entry == nullptr) {
        setError(error, "marker index " + std::to_string(index) + " does not exist");
        return false;
    }
    setMember(*entry, "time", makeNumber(time));
    setMember(*entry, "type", makeString(std::move(type)));
    setMember(*entry, "signal", makeString(std::move(signal)));
    commitEdit(std::move(snapshot));
    clearError(error);
    return true;
}

bool TimelineDocument::setMarkerFields(const int index, std::string typeId, const int flags,
                                       std::string* error) {
    if (!impl_ || !impl_->open) {
        setError(error, "no timeline document is open");
        return false;
    }
    if (flags < 0) {
        setError(error, "marker flags must be a non-negative bitmask");
        return false;
    }
    const TimelineMarkerInfo* marker = findInfoByIndex(impl_->markers, index);
    if (marker == nullptr) {
        setError(error, "marker index " + std::to_string(index) + " does not exist");
        return false;
    }
    if (marker->typeId == typeId && marker->flags == flags) {
        clearError(error);
        return true;
    }
    std::string snapshot;
    if (!beginEdit(snapshot, error)) {
        return false;
    }
    JsonValue* markers = findMember(impl_->root, "markers");
    JsonValue* entry = markers != nullptr ? findEntry(*markers, index) : nullptr;
    if (entry == nullptr) {
        setError(error, "marker index " + std::to_string(index) + " does not exist");
        return false;
    }
    setMember(*entry, "typeId", makeString(std::move(typeId)));
    setMember(*entry, "flags", makeNumber(static_cast<double>(flags)));
    commitEdit(std::move(snapshot));
    clearError(error);
    return true;
}

bool TimelineDocument::validate(TimelineValidationReport& report) const {
    report.issues.clear();
    if (!impl_ || !impl_->open) {
        addIssue(report, TimelineIssueSeverity::Error, "no-document",
                 "no timeline document is open");
        return report.ok();
    }

    const JsonValue& root = impl_->root;
    int version = 0;
    bool present = false;
    if (!readInteger(root, "version", version, present) || !present) {
        addIssue(report, TimelineIssueSeverity::Warning, "missing-version",
                 "timeline document has no integer 'version'");
    } else if (version != kTimelineDocumentVersion) {
        addIssue(report, TimelineIssueSeverity::Warning, "unsupported-version",
                 "timeline version " + std::to_string(version) +
                     " is newer than supported version " +
                     std::to_string(kTimelineDocumentVersion));
    }

    std::string name;
    if (!readString(root, "name", name) || name.empty()) {
        addIssue(report, TimelineIssueSeverity::Warning, "missing-name",
                 "timeline document has no non-empty 'name'");
    }

    double duration = 0.0;
    if (!readNumber(root, "duration", duration)) {
        addIssue(report, TimelineIssueSeverity::Warning, "missing-duration",
                 "timeline document has no finite 'duration'");
    } else if (duration < 0.0) {
        addIssue(report, TimelineIssueSeverity::Error, "negative-duration",
                 "timeline 'duration' must not be negative");
    }

    const JsonValue* bindings = findTable(root, "bindings", report);
    const JsonValue* tracks = findTable(root, "tracks", report);
    const JsonValue* clips = findTable(root, "clips", report);
    const JsonValue* markers = findTable(root, "markers", report);

    std::unordered_set<int> bindingIndices;
    std::unordered_set<int> trackIndices;
    std::unordered_set<int> clipIndices;
    std::unordered_set<int> markerIndices;
    if (bindings != nullptr) {
        collectIndices(*bindings, "bindings", "invalid-binding-index", bindingIndices, report);
    }
    if (tracks != nullptr) {
        collectIndices(*tracks, "tracks", "invalid-track-index", trackIndices, report);
    }
    if (clips != nullptr) {
        collectIndices(*clips, "clips", "invalid-clip-index", clipIndices, report);
    }
    if (markers != nullptr) {
        collectIndices(*markers, "markers", "invalid-marker-index", markerIndices, report);
    }

    if (tracks != nullptr) {
        for (std::size_t position = 0; position < tracks->array_value.size(); ++position) {
            const JsonValue& track = tracks->array_value[position];
            if (!track.IsObject()) {
                continue;
            }
            const std::string where = "tracks[" + std::to_string(position) + "]";
            checkReference(track, "binding", "binding", bindingIndices, true, where, report);
        }
    }
    if (clips != nullptr) {
        for (std::size_t position = 0; position < clips->array_value.size(); ++position) {
            const JsonValue& clip = clips->array_value[position];
            if (!clip.IsObject()) {
                continue;
            }
            const std::string where = "clips[" + std::to_string(position) + "]";
            checkReference(clip, "track", "track", trackIndices, false, where, report);
        }
    }
    if (markers != nullptr) {
        for (std::size_t position = 0; position < markers->array_value.size(); ++position) {
            const JsonValue& marker = markers->array_value[position];
            if (!marker.IsObject()) {
                continue;
            }
            const std::string where = "markers[" + std::to_string(position) + "]";
            checkReference(marker, "track", "track", trackIndices, false, where, report);
        }
    }

    return report.ok();
}

#else

bool TimelineDocument::beginEdit(std::string&, std::string* error) {
    setError(error, "timeline document requires Parcel JSON support");
    return false;
}

void TimelineDocument::commitEdit(std::string) {}

void TimelineDocument::refreshCaches() {}

void TimelineDocument::clearEditHistory() {}

bool TimelineDocument::createNew(std::string, std::string* error) {
    setError(error, "timeline document requires Parcel JSON support");
    return false;
}

bool TimelineDocument::loadFromText(std::string_view, std::string* error) {
    setError(error, "timeline document requires Parcel JSON support");
    return false;
}

bool TimelineDocument::loadFromFile(std::string_view, platform::IFileSystem&, std::string* error) {
    setError(error, "timeline document requires Parcel JSON support");
    return false;
}

std::string TimelineDocument::toText(bool) const { return {}; }

bool TimelineDocument::saveToFile(std::string_view, platform::IFileSystem&, bool,
                                  std::string* error) const {
    setError(error, "timeline document requires Parcel JSON support");
    return false;
}

bool TimelineDocument::isOpen() const noexcept { return false; }

bool TimelineDocument::isDirty() const noexcept { return false; }

const std::string& TimelineDocument::path() const noexcept {
    static const std::string empty;
    return empty;
}

TimelineDocumentSummary TimelineDocument::summary() const { return {}; }

bool TimelineDocument::canUndo() const noexcept { return false; }

bool TimelineDocument::canRedo() const noexcept { return false; }

bool TimelineDocument::undo() { return false; }

bool TimelineDocument::redo() { return false; }

bool TimelineDocument::setName(std::string, std::string* error) {
    setError(error, "timeline document requires Parcel JSON support");
    return false;
}

bool TimelineDocument::setDuration(double, std::string* error) {
    setError(error, "timeline document requires Parcel JSON support");
    return false;
}

const std::vector<TimelineBindingInfo>& TimelineDocument::bindings() const noexcept {
    static const std::vector<TimelineBindingInfo> empty;
    return empty;
}

const std::vector<TimelineTrackInfo>& TimelineDocument::tracks() const noexcept {
    static const std::vector<TimelineTrackInfo> empty;
    return empty;
}

const std::vector<TimelineClipInfo>& TimelineDocument::clips() const noexcept {
    static const std::vector<TimelineClipInfo> empty;
    return empty;
}

const std::vector<TimelineMarkerInfo>& TimelineDocument::markers() const noexcept {
    static const std::vector<TimelineMarkerInfo> empty;
    return empty;
}

int TimelineDocument::addBinding(std::string, std::string, std::string* error) {
    setError(error, "timeline document requires Parcel JSON support");
    return -1;
}

bool TimelineDocument::removeBinding(int, std::string* error) {
    setError(error, "timeline document requires Parcel JSON support");
    return false;
}

bool TimelineDocument::updateBinding(int, std::string, std::string, std::string* error) {
    setError(error, "timeline document requires Parcel JSON support");
    return false;
}

int TimelineDocument::addTrack(std::string, std::string, int, std::string* error) {
    setError(error, "timeline document requires Parcel JSON support");
    return -1;
}

int TimelineDocument::addSubTrack(int, std::string, std::string* error) {
    setError(error, "timeline document requires Parcel JSON support");
    return -1;
}

bool TimelineDocument::removeTrack(int, std::string* error) {
    setError(error, "timeline document requires Parcel JSON support");
    return false;
}

bool TimelineDocument::updateTrack(int, std::string, int, std::string* error) {
    setError(error, "timeline document requires Parcel JSON support");
    return false;
}

bool TimelineDocument::setTrackMuted(int, bool, std::string* error) {
    setError(error, "timeline document requires Parcel JSON support");
    return false;
}

bool TimelineDocument::setTrackOffset(int, std::array<double, 3>, std::array<double, 3>,
                                      std::string* error) {
    setError(error, "timeline document requires Parcel JSON support");
    return false;
}

bool TimelineDocument::setTrackCurves(int, std::string, std::string* error) {
    setError(error, "timeline document requires Parcel JSON support");
    return false;
}

bool TimelineDocument::setTrackNestedTimeline(int, std::string, std::string* error) {
    setError(error, "timeline document requires Parcel JSON support");
    return false;
}

bool TimelineDocument::setTrackMatchTargetFields(int, std::uint32_t, std::string* error) {
    setError(error, "timeline document requires Parcel JSON support");
    return false;
}

bool TimelineDocument::setTrackInfiniteClip(int, std::string, std::string, bool, bool,
                                            std::array<double, 3>, std::array<double, 3>,
                                            std::string* error) {
    setError(error, "timeline document requires Parcel JSON support");
    return false;
}

bool TimelineDocument::clearTrackInfiniteClip(int, std::string* error) {
    setError(error, "timeline document requires Parcel JSON support");
    return false;
}

int TimelineDocument::addClip(int, std::string, double, double, std::string* error) {
    setError(error, "timeline document requires Parcel JSON support");
    return -1;
}

int TimelineDocument::splitClip(int, double, std::string* error) {
    setError(error, "timeline document requires Parcel JSON support");
    return -1;
}

int TimelineDocument::duplicateClip(int, std::string* error) {
    setError(error, "timeline document requires Parcel JSON support");
    return -1;
}

bool TimelineDocument::trimClip(int, double, double, std::string* error) {
    setError(error, "timeline document requires Parcel JSON support");
    return false;
}

bool TimelineDocument::setClipBlend(int, double, double, const std::vector<TimelineCurveKey>&,
                                    const std::vector<TimelineCurveKey>&, std::string* error) {
    setError(error, "timeline document requires Parcel JSON support");
    return false;
}

bool TimelineDocument::setClipTiming(int, double, double, std::string, std::string,
                                     std::string* error) {
    setError(error, "timeline document requires Parcel JSON support");
    return false;
}

bool TimelineDocument::removeClip(int, std::string* error) {
    setError(error, "timeline document requires Parcel JSON support");
    return false;
}

bool TimelineDocument::removeClips(std::vector<int>, std::string* error) {
    setError(error, "timeline document requires Parcel JSON support");
    return false;
}

bool TimelineDocument::offsetClips(std::vector<int>, double, std::string* error) {
    setError(error, "timeline document requires Parcel JSON support");
    return false;
}

bool TimelineDocument::rippleDeleteClip(int, std::string* error) {
    setError(error, "timeline document requires Parcel JSON support");
    return false;
}

bool TimelineDocument::insertGap(int, double, double, std::string* error) {
    setError(error, "timeline document requires Parcel JSON support");
    return false;
}

bool TimelineDocument::updateClip(int, std::string, double, double, std::string* error) {
    setError(error, "timeline document requires Parcel JSON support");
    return false;
}

bool TimelineDocument::replaceClipAsset(int, int, std::string* error) {
    setError(error, "timeline document requires Parcel JSON support");
    return false;
}

bool TimelineDocument::patchClip(int, double, double, double, double, std::string* error) {
    setError(error, "timeline document requires Parcel JSON support");
    return false;
}

bool TimelineDocument::setClipAssetSource(int, std::string, std::string, std::string* error) {
    setError(error, "timeline document requires Parcel JSON support");
    return false;
}

int TimelineDocument::addMarker(int, double, std::string, std::string, std::string* error) {
    setError(error, "timeline document requires Parcel JSON support");
    return -1;
}

bool TimelineDocument::removeMarker(int, std::string* error) {
    setError(error, "timeline document requires Parcel JSON support");
    return false;
}

bool TimelineDocument::updateMarker(int, double, std::string, std::string, std::string* error) {
    setError(error, "timeline document requires Parcel JSON support");
    return false;
}

bool TimelineDocument::setMarkerFields(int, std::string, int, std::string* error) {
    setError(error, "timeline document requires Parcel JSON support");
    return false;
}

bool TimelineDocument::validate(TimelineValidationReport& report) const {
    report.issues.clear();
    addIssue(report, TimelineIssueSeverity::Error, "no-parcel-json",
             "timeline document requires Parcel JSON support");
    return report.ok();
}

#endif

bool TimelineValidationReport::ok() const noexcept { return errorCount() == 0; }

std::size_t TimelineValidationReport::errorCount() const noexcept {
    std::size_t count = 0;
    for (const TimelineValidationIssue& issue : issues) {
        if (issue.severity == TimelineIssueSeverity::Error) {
            ++count;
        }
    }
    return count;
}

std::size_t TimelineValidationReport::warningCount() const noexcept {
    std::size_t count = 0;
    for (const TimelineValidationIssue& issue : issues) {
        if (issue.severity == TimelineIssueSeverity::Warning) {
            ++count;
        }
    }
    return count;
}

} // namespace hbn::editor
