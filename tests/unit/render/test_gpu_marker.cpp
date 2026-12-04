#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "gpu_marker.hpp"

#include <doctest/doctest.h>

TEST_CASE("gpu marker tracks emitted and skipped annotations") {
    hbn::render::GpuMarker marker;

    CHECK(marker.enabled());
    CHECK(marker.mark("DebugDraw"));
    CHECK(marker.stats().emitted == 1);
    CHECK(marker.stats().skipped == 0);
    CHECK(marker.stats().last == "DebugDraw");

    CHECK_FALSE(marker.mark({}));
    CHECK(marker.stats().emitted == 1);
    CHECK(marker.stats().skipped == 1);
    CHECK(marker.stats().last == "DebugDraw");

    marker.setEnabled(false);
    CHECK_FALSE(marker.enabled());
    CHECK_FALSE(marker.mark("UI"));
    CHECK(marker.stats().emitted == 1);
    CHECK(marker.stats().skipped == 2);
    CHECK(marker.stats().last == "DebugDraw");
}

TEST_CASE("gpu marker reset keeps the enabled state") {
    hbn::render::GpuMarker marker;
    marker.mark("UI");
    marker.setEnabled(false);
    marker.mark("Present");

    marker.resetStats();

    CHECK_FALSE(marker.enabled());
    CHECK(marker.stats().emitted == 0);
    CHECK(marker.stats().skipped == 0);
    CHECK(marker.stats().last.empty());

    marker.setEnabled(true);
    CHECK(marker.mark("Present"));
    CHECK(marker.stats().emitted == 1);
    CHECK(marker.stats().last == "Present");
}
