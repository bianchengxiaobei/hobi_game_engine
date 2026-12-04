#include <doctest/doctest.h>

#include <string>

#include <hbn/diagnostics/console.hpp>
#include <hbn/diagnostics/cvar.hpp>
#include <hbn/diagnostics/debug_cvars.hpp>

TEST_CASE("debug_cvars.registers the first batch and exposes cvar commands") {
    hbn::diagnostics::CvarRegistry registry;
    hbn::diagnostics::FirstBatchCvarDefaults defaults;
    defaults.consoleEnabled = true;
    REQUIRE(hbn::diagnostics::registerFirstBatchCvars(registry, defaults));
    CHECK(registry.list().size() == 12);
    REQUIRE(registry.find("r.shadows").has_value());
    CHECK(registry.find("r.shadows")->value == "true");
    REQUIRE(registry.find("r.debug_view").has_value());
    CHECK(registry.find("r.debug_view")->value == "none");
    REQUIRE(registry.find("r.pso.cache").has_value());
    CHECK(registry.find("r.pso.cache")->value == "true");
    REQUIRE(registry.find("r.pso.warmup").has_value());
    CHECK(registry.find("r.pso.warmup")->value == "true");
    REQUIRE(registry.find("console.enabled").has_value());
    CHECK(registry.find("console.enabled")->value == "true");

    hbn::diagnostics::ConsoleService console;
    REQUIRE(hbn::diagnostics::registerCvarConsoleCommands(console, registry));

    int scaleNotifications = 0;
    registry.addListener("time.scale", [&scaleNotifications](const hbn::diagnostics::CvarInfo&) {
        ++scaleNotifications;
    });

    hbn::diagnostics::ConsoleResult result = console.execute("cvar.set time.scale 0.5");
    REQUIRE(result.ok);
    CHECK(result.text == "time.scale = 0.5");
    CHECK(registry.find("time.scale")->value == "0.5");
    CHECK(scaleNotifications == 1);

    result = console.execute("time.paused 1");
    REQUIRE(result.ok);
    CHECK(result.text == "time.paused = true");
    CHECK(registry.find("time.paused")->value == "true");

    result = console.execute("time.scale 2.0");
    REQUIRE(result.ok);
    CHECK(result.text == "time.scale = 2");
    CHECK(scaleNotifications == 2);

    result = console.execute("cvar.get r.debug_view");
    REQUIRE(result.ok);
    CHECK(result.text == "r.debug_view = none");

    result = console.execute("cvar.list r.");
    REQUIRE(result.ok);
    CHECK(result.text.find("r.shadows = true") != std::string::npos);
    CHECK(result.text.find("r.gpu_deformation = true") != std::string::npos);

    result = console.execute("cvar.reset time.scale");
    REQUIRE(result.ok);
    CHECK(result.text == "time.scale = 1");
    CHECK(registry.find("time.scale")->value == "1");
    CHECK(scaleNotifications == 3);

    result = console.execute("cvar.set r.shadows maybe");
    CHECK_FALSE(result.ok);
    CHECK(result.error.find("expects bool") != std::string::npos);

    result = console.execute("cvar.get missing.cvar");
    CHECK_FALSE(result.ok);
    CHECK(result.error.find("unknown cvar") != std::string::npos);
}

TEST_CASE("debug_cvars.preserves disabled console default") {
    hbn::diagnostics::CvarRegistry registry;
    hbn::diagnostics::FirstBatchCvarDefaults defaults;
    defaults.consoleEnabled = false;
    REQUIRE(hbn::diagnostics::registerFirstBatchCvars(registry, defaults));
    REQUIRE(registry.find("console.enabled").has_value());
    CHECK(registry.find("console.enabled")->value == "false");
}
