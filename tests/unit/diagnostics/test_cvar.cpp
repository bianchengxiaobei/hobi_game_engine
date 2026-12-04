#include <doctest/doctest.h>

#include <string>
#include <utility>

#include <hbn/diagnostics/cvar.hpp>

namespace {

hbn::diagnostics::CvarDesc makeDesc(std::string name, const hbn::diagnostics::CvarType type,
                                    std::string defaultValue) {
    hbn::diagnostics::CvarDesc desc;
    desc.name = std::move(name);
    desc.type = type;
    desc.defaultValue = std::move(defaultValue);
    return desc;
}

} // namespace

TEST_CASE("cvar.defines typed values and validates descriptors") {
    hbn::diagnostics::CvarRegistry registry;

    hbn::diagnostics::CvarDesc boolDesc =
        makeDesc("test.bool", hbn::diagnostics::CvarType::Bool, "off");
    boolDesc.description = "boolean test";
    boolDesc.archive = true;
    CHECK(registry.define(boolDesc));

    const auto defined = registry.find("test.bool");
    REQUIRE(defined.has_value());
    CHECK(defined->name == "test.bool");
    CHECK(defined->type == hbn::diagnostics::CvarType::Bool);
    CHECK(defined->value == "false");
    CHECK(defined->defaultValue == "false");
    CHECK(defined->description == "boolean test");
    CHECK_FALSE(defined->readOnly);
    CHECK(defined->archive);
    CHECK_FALSE(registry.find("test.missing").has_value());

    std::string error;
    CHECK_FALSE(registry.define(boolDesc, &error));
    CHECK(error.find("already defined") != std::string::npos);
    CHECK_FALSE(registry.define(makeDesc("", hbn::diagnostics::CvarType::Bool, "false"), &error));
    CHECK_FALSE(registry.define(
        makeDesc("test.bad_bool", hbn::diagnostics::CvarType::Bool, "maybe"), &error));
    CHECK_FALSE(
        registry.define(makeDesc("test.bad_int", hbn::diagnostics::CvarType::Int, "12x"), &error));
    CHECK_FALSE(registry.define(
        makeDesc("test.bad_float", hbn::diagnostics::CvarType::Float, "inf"), &error));

    CHECK(registry.define(makeDesc("test.int", hbn::diagnostics::CvarType::Int, "5")));
    CHECK(registry.define(makeDesc("test.float", hbn::diagnostics::CvarType::Float, "0.5")));
    CHECK(registry.define(makeDesc("test.string", hbn::diagnostics::CvarType::String, "hello")));
    CHECK(registry.define(makeDesc("other", hbn::diagnostics::CvarType::String, "value")));

    const auto all = registry.list();
    REQUIRE(all.size() == 5);
    CHECK(all[0].name == "other");
    CHECK(all[1].name == "test.bool");
    CHECK(all[2].name == "test.float");
    CHECK(all[3].name == "test.int");
    CHECK(all[4].name == "test.string");

    const auto prefixed = registry.list("test.");
    REQUIRE(prefixed.size() == 4);
    CHECK(prefixed[0].name == "test.bool");
    CHECK(prefixed[3].name == "test.string");
    CHECK(registry.list("missing.").empty());
}

TEST_CASE("cvar.parses values and rejects invalid or read-only writes") {
    hbn::diagnostics::CvarRegistry registry;
    CHECK(registry.define(makeDesc("test.bool", hbn::diagnostics::CvarType::Bool, "false")));
    CHECK(registry.define(makeDesc("test.int", hbn::diagnostics::CvarType::Int, "0")));
    CHECK(registry.define(makeDesc("test.float", hbn::diagnostics::CvarType::Float, "0.0")));
    CHECK(registry.define(makeDesc("test.string", hbn::diagnostics::CvarType::String, "hello")));

    hbn::diagnostics::CvarDesc readOnly =
        makeDesc("test.read_only", hbn::diagnostics::CvarType::Int, "7");
    readOnly.readOnly = true;
    CHECK(registry.define(readOnly));

    std::string error;
    CHECK(registry.set("test.bool", "TRUE", &error));
    CHECK(error.empty());
    CHECK(registry.find("test.bool")->value == "true");
    CHECK(registry.set("test.bool", "0"));
    CHECK(registry.find("test.bool")->value == "false");
    CHECK_FALSE(registry.set("test.bool", "maybe", &error));
    CHECK(error.find("bool") != std::string::npos);

    CHECK(registry.set("test.int", "42", &error));
    CHECK(registry.find("test.int")->value == "42");
    CHECK_FALSE(registry.set("test.int", " 42", &error));
    CHECK_FALSE(registry.set("test.int", "42x", &error));
    CHECK_FALSE(registry.set("test.int", "9223372036854775808", &error));
    CHECK(error.find("out of range") != std::string::npos);

    CHECK(registry.set("test.float", "0.25", &error));
    CHECK(registry.find("test.float")->value == "0.25");
    CHECK_FALSE(registry.set("test.float", "1e999", &error));
    CHECK(error.find("out of range") != std::string::npos);
    CHECK_FALSE(registry.set("test.float", "0.5x", &error));

    CHECK(registry.set("test.string", "hello world", &error));
    CHECK(registry.find("test.string")->value == "hello world");
    CHECK(registry.set("test.string", ""));
    CHECK(registry.find("test.string")->value.empty());

    CHECK_FALSE(registry.set("test.missing", "1", &error));
    CHECK(error.find("unknown cvar") != std::string::npos);
    CHECK_FALSE(registry.set("test.read_only", "8", &error));
    CHECK(error.find("read-only") != std::string::npos);
    CHECK_FALSE(registry.reset("test.read_only"));
    CHECK(registry.find("test.read_only")->value == "7");
}

TEST_CASE("cvar.notifies listeners on actual changes and reset") {
    hbn::diagnostics::CvarRegistry registry;
    CHECK(registry.define(makeDesc("time.scale", hbn::diagnostics::CvarType::Float, "1.0")));
    CHECK(registry.define(makeDesc("time.paused", hbn::diagnostics::CvarType::Bool, "false")));

    int scaleNotifications = 0;
    int pausedNotifications = 0;
    std::string lastScaleValue;
    const hbn::diagnostics::ListenerId scaleListener =
        registry.addListener("time.scale", [&](const hbn::diagnostics::CvarInfo& info) {
            ++scaleNotifications;
            lastScaleValue = info.value;
        });
    const hbn::diagnostics::ListenerId pausedListener = registry.addListener(
        "time.paused", [&](const hbn::diagnostics::CvarInfo&) { ++pausedNotifications; });
    REQUIRE(scaleListener != 0);
    REQUIRE(pausedListener != 0);
    CHECK(registry.addListener("time.missing", [](const hbn::diagnostics::CvarInfo&) {}) == 0);
    CHECK(registry.addListener("time.scale", {}) == 0);

    CHECK(registry.set("time.scale", "0.5"));
    CHECK(scaleNotifications == 1);
    CHECK(lastScaleValue == "0.5");
    CHECK(pausedNotifications == 0);

    CHECK(registry.set("time.scale", "0.5"));
    CHECK(scaleNotifications == 1);

    CHECK(registry.set("time.scale", "2.0"));
    CHECK(scaleNotifications == 2);
    CHECK(lastScaleValue == "2");

    CHECK(registry.reset("time.scale"));
    CHECK(scaleNotifications == 3);
    CHECK(lastScaleValue == "1");
    CHECK(registry.find("time.scale")->value == "1");
    CHECK(registry.reset("time.scale"));
    CHECK(scaleNotifications == 3);

    registry.removeListener(scaleListener);
    registry.removeListener(0);
    CHECK(registry.set("time.scale", "3.0"));
    CHECK(scaleNotifications == 3);
    CHECK(lastScaleValue == "1");

    CHECK(registry.set("time.paused", "true"));
    CHECK(pausedNotifications == 1);
    registry.removeListener(pausedListener);
    CHECK(registry.set("time.paused", "false"));
    CHECK(pausedNotifications == 1);
}
