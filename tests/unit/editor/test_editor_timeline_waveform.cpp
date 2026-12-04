#include <hbn/editor/editor_timeline_waveform.hpp>

#include <doctest/doctest.h>

#include <string>
#include <string_view>

namespace {

constexpr std::string_view kWaveformJson = R"json(
{
  "version": 1,
  "duration": 1.0,
  "peaks": [ [-0.5, 0.25], [0.0, 0.75] ]
}
)json";

} // namespace

TEST_CASE("timeline waveform loads peaks and keeps failed loads transactional") {
    hbn::editor::TimelineWaveformDocument document;
    std::string error;
    REQUIRE_MESSAGE(document.loadFromText(kWaveformJson, &error), error);
    CHECK(document.isOpen());
    CHECK(document.duration() == doctest::Approx(1.0));
    REQUIRE(document.peaks().size() == 2);
    CHECK(document.peaks()[0].minimum == doctest::Approx(-0.5F));
    CHECK(document.peaks()[0].maximum == doctest::Approx(0.25F));
    CHECK(document.peaks()[1].maximum == doctest::Approx(0.75F));

    hbn::editor::TimelineValidationReport report;
    CHECK(document.validate(report));
    CHECK(report.errorCount() == 0);

    CHECK_FALSE(
        document.loadFromText(R"json({ "version": 2, "duration": 1.0, "peaks": [] })json", &error));
    CHECK_FALSE(error.empty());
    CHECK(document.isOpen());
    CHECK(document.peaks().size() == 2);

    CHECK_FALSE(document.loadFromText(
        R"json({ "version": 1, "duration": 1.0, "peaks": [[0.5, -0.5]] })json", &error));
    CHECK(document.peaks().size() == 2);

    CHECK_FALSE(document.loadFromText(R"json({ "version": 1, "duration": -1.0, "peaks": [] })json",
                                      &error));
    CHECK_FALSE(document.loadFromText(
        R"json({ "version": 1, "duration": 1.0, "peaks": [[0.0]] })json", &error));

    hbn::editor::TimelineWaveformDocument empty;
    hbn::editor::TimelineValidationReport emptyReport;
    CHECK_FALSE(empty.validate(emptyReport));
    CHECK(emptyReport.errorCount() == 1);
}
