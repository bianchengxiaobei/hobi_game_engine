#include <hbn/editor/editor_variant.hpp>

#include <doctest/doctest.h>

#include <map>
#include <string>
#include <vector>

namespace {

using hbn::editor::EditorVariantDocument;

} // namespace

TEST_CASE("editor variant document edits project variants") {
    EditorVariantDocument document;
    document.reset({"default", "low"}, {});
    std::string error;

    REQUIRE_MESSAGE(document.addVariant("high", &error), error);
    CHECK(document.variants() == std::vector<std::string>{"default", "low", "high"});
    CHECK(document.dirty());
    CHECK_FALSE(document.addVariant("high", &error));
    CHECK_FALSE(document.addVariant("bad name", &error));

    REQUIRE_MESSAGE(document.copyVariant("low", "low_copy", &error), error);
    CHECK(document.variants().back() == "low_copy");
    REQUIRE_MESSAGE(document.copyVariant("default", "implicit_copy", &error), error);
    CHECK_FALSE(document.copyVariant("missing", "none", &error));

    REQUIRE_MESSAGE(document.removeVariant("low", &error), error);
    CHECK(document.variants() ==
          std::vector<std::string>{"default", "high", "low_copy", "implicit_copy"});
    CHECK_FALSE(document.removeVariant("low", &error));
    document.markSaved();
    CHECK_FALSE(document.dirty());
}

TEST_CASE("editor variant document edits groups and members") {
    EditorVariantDocument document;
    document.reset({"default", "low"}, {{"Hero", {"Assets/Hero.png"}}});
    std::string error;

    REQUIRE_MESSAGE(document.addGroup("Enemy", &error), error);
    CHECK(document.groups().size() == 2U);
    CHECK_FALSE(document.addGroup("Enemy", &error));
    CHECK_FALSE(document.addGroup("bad name", &error));

    REQUIRE_MESSAGE(document.addGroupMember("Hero", "Assets/Hero_Body.hbnmaterial", &error), error);
    CHECK(document.groups()[0].members.size() == 2U);
    CHECK_FALSE(document.addGroupMember("Hero", "Assets/Hero.png", &error));
    CHECK_FALSE(document.addGroupMember("Hero", "../outside.png", &error));
    CHECK_FALSE(document.addGroupMember("Hero", "C:/outside.png", &error));

    REQUIRE_MESSAGE(document.moveGroupMember("Hero", "Assets/Hero_Body.hbnmaterial", -1, &error),
                    error);
    CHECK(document.groups()[0].members.front() == "Assets/Hero_Body.hbnmaterial");
    REQUIRE_MESSAGE(document.removeGroupMember("Hero", "Assets/Hero.png", &error), error);
    CHECK(document.groups()[0].members.size() == 1U);

    std::vector<std::string> variants;
    std::map<std::string, std::vector<std::string>> groups;
    document.applyTo(variants, groups);
    CHECK(variants == std::vector<std::string>{"default", "low"});
    REQUIRE(groups.contains("Hero"));
    CHECK(groups["Hero"] == std::vector<std::string>{"Assets/Hero_Body.hbnmaterial"});

    REQUIRE_MESSAGE(document.removeGroup("Enemy", &error), error);
    CHECK_FALSE(document.removeGroup("Enemy", &error));
}
