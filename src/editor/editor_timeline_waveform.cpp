#include <hbn/editor/editor_timeline_waveform.hpp>

#include <hbn/platform/file_system.hpp>

#include <cmath>
#include <limits>
#include <string>
#include <utility>

#if defined(HBN_EDITOR_HAS_PARCEL_JSON)
#include <parcel/assets/json.hpp>
#endif

namespace hbn::editor {
namespace {

constexpr int kWaveformVersion = 1;
constexpr std::size_t kMaxWaveformPeaks = 65536;
constexpr std::size_t kMaxWaveformBytes = 4U * 1024U * 1024U;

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

} // namespace

struct TimelineWaveformDocument::Impl {
    std::string path;
    double duration = 0.0;
    std::vector<TimelineWaveformPeak> peaks;
    bool open = false;
};

TimelineWaveformDocument::TimelineWaveformDocument() : impl_(std::make_unique<Impl>()) {}

TimelineWaveformDocument::~TimelineWaveformDocument() = default;

TimelineWaveformDocument::TimelineWaveformDocument(TimelineWaveformDocument&&) noexcept = default;

TimelineWaveformDocument&
TimelineWaveformDocument::operator=(TimelineWaveformDocument&&) noexcept = default;

#if defined(HBN_EDITOR_HAS_PARCEL_JSON)

bool TimelineWaveformDocument::loadFromText(const std::string_view text, std::string* error) {
    auto parsed = parcel::assets::ParseJson(text);
    if (!parsed) {
        setError(error, "failed to parse timeline waveform JSON");
        return false;
    }
    const parcel::assets::JsonValue& root = parsed.Value();
    if (!root.IsObject()) {
        setError(error, "timeline waveform root must be a JSON object");
        return false;
    }
    const parcel::assets::JsonValue* version = root.Find("version");
    if (version == nullptr || !version->IsNumber() ||
        static_cast<int>(version->number_value) != kWaveformVersion) {
        setError(error, "timeline waveform version must be 1");
        return false;
    }
    const parcel::assets::JsonValue* duration = root.Find("duration");
    if (duration == nullptr || !duration->IsNumber() || !std::isfinite(duration->number_value) ||
        duration->number_value < 0.0) {
        setError(error, "timeline waveform duration must be finite and non-negative");
        return false;
    }
    const parcel::assets::JsonValue* peaks = root.Find("peaks");
    if (peaks == nullptr || !peaks->IsArray()) {
        setError(error, "timeline waveform must contain a peaks array");
        return false;
    }
    if (peaks->array_value.size() > kMaxWaveformPeaks) {
        setError(error, "timeline waveform contains more than 65536 peaks");
        return false;
    }
    std::vector<TimelineWaveformPeak> parsedPeaks;
    parsedPeaks.reserve(peaks->array_value.size());
    for (std::size_t position = 0; position < peaks->array_value.size(); ++position) {
        const parcel::assets::JsonValue& entry = peaks->array_value[position];
        if (!entry.IsArray() || entry.array_value.size() != 2 || !entry.array_value[0].IsNumber() ||
            !entry.array_value[1].IsNumber()) {
            setError(error, "timeline waveform peak " + std::to_string(position) +
                                " must be a [min, max] pair");
            return false;
        }
        const double minimum = entry.array_value[0].number_value;
        const double maximum = entry.array_value[1].number_value;
        if (!std::isfinite(minimum) || !std::isfinite(maximum) || minimum > maximum) {
            setError(error, "timeline waveform peak " + std::to_string(position) +
                                " must be finite with min <= max");
            return false;
        }
        parsedPeaks.push_back(
            TimelineWaveformPeak{static_cast<float>(minimum), static_cast<float>(maximum)});
    }
    impl_->duration = duration->number_value;
    impl_->peaks = std::move(parsedPeaks);
    impl_->path.clear();
    impl_->open = true;
    clearError(error);
    return true;
}

bool TimelineWaveformDocument::loadFromFile(const std::string_view path,
                                            platform::IFileSystem& files, std::string* error) {
    if (path.empty()) {
        setError(error, "timeline waveform file path is empty");
        return false;
    }
    const auto bytes = files.readFile(path);
    if (!bytes) {
        setError(error, "failed to read timeline waveform file: " + bytes.error());
        return false;
    }
    if (bytes.value().size() > kMaxWaveformBytes) {
        setError(error, "timeline waveform sidecar exceeds 4 MiB");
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

bool TimelineWaveformDocument::validate(TimelineValidationReport& report) const {
    report.issues.clear();
    if (!impl_ || !impl_->open) {
        addIssue(report, TimelineIssueSeverity::Error, "not-open",
                 "no timeline waveform document is open");
        return false;
    }
    if (!std::isfinite(impl_->duration) || impl_->duration < 0.0) {
        addIssue(report, TimelineIssueSeverity::Error, "bad-duration",
                 "timeline waveform duration must be finite and non-negative");
    }
    if (impl_->peaks.size() > kMaxWaveformPeaks) {
        addIssue(report, TimelineIssueSeverity::Error, "too-many-peaks",
                 "timeline waveform contains more than 65536 peaks");
    }
    for (std::size_t i = 0; i < impl_->peaks.size(); ++i) {
        const TimelineWaveformPeak& peak = impl_->peaks[i];
        if (!std::isfinite(peak.minimum) || !std::isfinite(peak.maximum) ||
            peak.minimum > peak.maximum) {
            addIssue(report, TimelineIssueSeverity::Error, "bad-peak",
                     "timeline waveform peak " + std::to_string(i) +
                         " must be finite with min <= max");
        }
    }
    return report.errorCount() == 0;
}

#else

bool TimelineWaveformDocument::loadFromText(std::string_view, std::string* error) {
    setError(error, "timeline waveform document requires Parcel JSON support");
    return false;
}

bool TimelineWaveformDocument::loadFromFile(std::string_view, platform::IFileSystem&,
                                            std::string* error) {
    setError(error, "timeline waveform document requires Parcel JSON support");
    return false;
}

bool TimelineWaveformDocument::validate(TimelineValidationReport& report) const {
    report.issues.clear();
    addIssue(report, TimelineIssueSeverity::Error, "not-available",
             "timeline waveform document requires Parcel JSON support");
    return false;
}

#endif

bool TimelineWaveformDocument::isOpen() const noexcept { return impl_ && impl_->open; }

const std::string& TimelineWaveformDocument::path() const noexcept { return impl_->path; }

double TimelineWaveformDocument::duration() const noexcept { return impl_->duration; }

const std::vector<TimelineWaveformPeak>& TimelineWaveformDocument::peaks() const noexcept {
    return impl_->peaks;
}

} // namespace hbn::editor
