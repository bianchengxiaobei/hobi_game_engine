#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <hbn/core/log.hpp>
#include <hbn/l10n/localization.hpp>

#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace {

constexpr std::string_view kCatalog = R"json({
  "schema": 1,
  "default": "zh-Hans",
  "locales": [
    {"tag": "zh-Hans", "name": "简体中文", "fonts": ["fonts/NotoSansSC-Regular.otf"]},
    {"tag": "en", "name": "English", "fallback": ["zh-Hans"],
     "fonts": ["fonts/NotoSans-Regular.ttf"]},
    {"tag": "ja", "name": "日本語", "fallback": ["en"]}
  ]
})json";

constexpr std::string_view kDefaultTable = R"json({
  "common": "默认",
  "zh.only": "仅中文"
})json";

constexpr std::string_view kEnglishTable = R"json({
  "common": "English",
  "en.only": "English only"
})json";

constexpr std::string_view kJapaneseTable = R"json({
  "ja.only": "日本語のみ"
})json";

} // namespace

TEST_CASE("package manifest exposes its default locale") {
    std::string locale;
    std::string error;
    REQUIRE(hbn::l10n::parsePackageDefaultLocale(
        R"json({"locale":{"default":"en","available":["zh-Hans","en"]}})json", locale, &error));
    CHECK(error.empty());
    CHECK(locale == "en");

    CHECK_FALSE(hbn::l10n::parsePackageDefaultLocale(
        R"json({"locale":{"available":["en"]}})json", locale, &error));
    CHECK_FALSE(error.empty());
    CHECK(locale == "en");
}

TEST_CASE("catalog parses default locale and metadata") {
    hbn::l10n::Catalog catalog;
    std::string error;
    REQUIRE(hbn::l10n::parseCatalog(kCatalog, catalog, &error));
    CHECK(error.empty());
    CHECK(catalog.defaultLocale == "zh-Hans");
    REQUIRE(catalog.locales.size() == 3U);

    const hbn::l10n::LocaleInfo* zh = catalog.find("zh-Hans");
    REQUIRE(zh != nullptr);
    CHECK(zh->name == "简体中文");
    REQUIRE(zh->fonts.size() == 1U);
    CHECK(zh->fonts.front() == "fonts/NotoSansSC-Regular.otf");

    const hbn::l10n::LocaleInfo* en = catalog.find("en");
    REQUIRE(en != nullptr);
    REQUIRE(en->fallbacks.size() == 1U);
    CHECK(en->fallbacks.front() == "zh-Hans");

    CHECK(catalog.find("fr") == nullptr);
}

TEST_CASE("catalog rejects invalid metadata") {
    hbn::l10n::Catalog catalog;
    std::string error;

    SUBCASE("duplicate locale") {
        constexpr std::string_view json = R"json({
          "default": "en",
          "locales": [
            {"tag": "en", "name": "English"},
            {"tag": "en", "name": "English again"}
          ]
        })json";
        CHECK_FALSE(hbn::l10n::parseCatalog(json, catalog, &error));
        CHECK(error.find("duplicate") != std::string::npos);
    }

    SUBCASE("unknown default") {
        constexpr std::string_view json = R"json({
          "default": "fr",
          "locales": [{"tag": "en", "name": "English"}]
        })json";
        CHECK_FALSE(hbn::l10n::parseCatalog(json, catalog, &error));
        CHECK(error.find("default locale") != std::string::npos);
    }

    SUBCASE("unknown fallback") {
        constexpr std::string_view json = R"json({
          "default": "en",
          "locales": [{"tag": "en", "name": "English", "fallback": ["fr"]}]
        })json";
        CHECK_FALSE(hbn::l10n::parseCatalog(json, catalog, &error));
        CHECK(error.find("unknown fallback") != std::string::npos);
    }

    SUBCASE("fallback cycle") {
        constexpr std::string_view json = R"json({
          "default": "en",
          "locales": [
            {"tag": "en", "name": "English", "fallback": ["ja"]},
            {"tag": "ja", "name": "Japanese", "fallback": ["en"]}
          ]
        })json";
        CHECK_FALSE(hbn::l10n::parseCatalog(json, catalog, &error));
        CHECK(error.find("cycle") != std::string::npos);
    }

    SUBCASE("unsupported schema") {
        constexpr std::string_view json = R"json({
          "schema": 2,
          "default": "en",
          "locales": [{"tag": "en", "name": "English"}]
        })json";
        CHECK_FALSE(hbn::l10n::parseCatalog(json, catalog, &error));
        CHECK(error.find("schema") != std::string::npos);
    }
}

TEST_CASE("translation table parses flat strings and escapes") {
    constexpr std::string_view json = R"json({
      "menu.file": "\u6587\u4ef6",
      "hud.score": "Score: {score}",
      "empty": "",
      "escaped": "line\nnext\tvalue"
    })json";

    hbn::l10n::TranslationTable table;
    std::string error;
    REQUIRE(hbn::l10n::parseTranslationTable("zh-Hans", json, table, &error));
    CHECK(error.empty());
    CHECK(table.locale == "zh-Hans");
    REQUIRE(table.find("menu.file") != nullptr);
    CHECK(*table.find("menu.file") == "文件");
    REQUIRE(table.find("hud.score") != nullptr);
    CHECK(*table.find("hud.score") == "Score: {score}");
    REQUIRE(table.find("empty") != nullptr);
    CHECK(*table.find("empty") == "");
    REQUIRE(table.find("escaped") != nullptr);
    CHECK(*table.find("escaped") == "line\nnext\tvalue");
    CHECK(table.find("missing") == nullptr);
}

TEST_CASE("translation table accepts UTF-8 BOM") {
    const std::string json = std::string("\xef\xbb\xbf") + R"json({"key": "value"})json";
    hbn::l10n::TranslationTable table;
    std::string error;
    REQUIRE(hbn::l10n::parseTranslationTable("en", json, table, &error));
    REQUIRE(table.find("key") != nullptr);
    CHECK(*table.find("key") == "value");
}

TEST_CASE("translation table rejects malformed entries") {
    hbn::l10n::TranslationTable table;
    std::string error;

    SUBCASE("non-string value") {
        CHECK_FALSE(hbn::l10n::parseTranslationTable("en", R"json({"key": 1})json", table, &error));
        CHECK(error.find("must be a string") != std::string::npos);
    }

    SUBCASE("empty key") {
        CHECK_FALSE(
            hbn::l10n::parseTranslationTable("en", R"json({"": "value"})json", table, &error));
        CHECK(error.find("empty key") != std::string::npos);
    }

    SUBCASE("duplicate key") {
        CHECK_FALSE(hbn::l10n::parseTranslationTable(
            "en", R"json({"key": "one", "key": "two"})json", table, &error));
        CHECK(error.find("duplicate") != std::string::npos);
    }

    SUBCASE("nested object") {
        CHECK_FALSE(
            hbn::l10n::parseTranslationTable("en", R"json({"key": {}} )json", table, &error));
        CHECK(error.find("must be a string") != std::string::npos);
    }

    SUBCASE("invalid locale") {
        CHECK_FALSE(hbn::l10n::parseTranslationTable("en US", R"json({})json", table, &error));
        CHECK(error.find("locale") != std::string::npos);
    }
}

TEST_CASE("service resolves fallback chains") {
    hbn::l10n::LocalizationService service;
    std::string error;
    REQUIRE(service.loadCatalog(kCatalog, &error));
    REQUIRE(service.loadTable("zh-Hans", kDefaultTable, &error));
    REQUIRE(service.loadTable("en", kEnglishTable, &error));
    REQUIRE(service.loadTable("ja", kJapaneseTable, &error));

    REQUIRE(service.setLocale("en", &error));
    CHECK(service.locale() == "en");
    REQUIRE(service.fallbackChain().size() == 2U);
    CHECK(service.fallbackChain()[0] == "en");
    CHECK(service.fallbackChain()[1] == "zh-Hans");

    CHECK(service.translate("common") == "English");
    CHECK(service.translate("en.only") == "English only");
    CHECK(service.translate("zh.only") == "仅中文");
    CHECK(service.has("en", "common"));
    CHECK_FALSE(service.has("en", "zh.only"));

    const std::string missing = service.translate("missing.key");
    CHECK(missing == "missing.key");
    REQUIRE(service.missingKeys().size() == 1U);
    CHECK(service.translate("missing.key") == "missing.key");
    CHECK(service.missingKeys().size() == 1U);

    REQUIRE(service.setLocale("ja", &error));
    REQUIRE(service.fallbackChain().size() == 3U);
    CHECK(service.fallbackChain()[0] == "ja");
    CHECK(service.fallbackChain()[1] == "en");
    CHECK(service.fallbackChain()[2] == "zh-Hans");
    CHECK(service.translate("ja.only") == "日本語のみ");
    CHECK(service.translate("en.only") == "English only");
    CHECK(service.translate("common") == "English");
    CHECK(service.translate("zh.only") == "仅中文");
    CHECK(service.missingKeys().empty());
}

TEST_CASE("service adds default locale as implicit final fallback") {
    constexpr std::string_view catalogJson = R"json({
      "default": "zh-Hans",
      "locales": [
        {"tag": "zh-Hans", "name": "简体中文"},
        {"tag": "en", "name": "English"}
      ]
    })json";

    hbn::l10n::LocalizationService service;
    std::string error;
    REQUIRE(service.loadCatalog(catalogJson, &error));
    REQUIRE(service.loadTable("zh-Hans", kDefaultTable, &error));
    REQUIRE(service.setLocale("en", &error));
    REQUIRE(service.fallbackChain().size() == 2U);
    CHECK(service.fallbackChain()[0] == "en");
    CHECK(service.fallbackChain()[1] == "zh-Hans");
    CHECK(service.translate("zh.only") == "仅中文");
}

TEST_CASE("service rejects unknown locale and keeps previous catalog") {
    hbn::l10n::LocalizationService service;
    std::string error;
    REQUIRE(service.loadCatalog(kCatalog, &error));

    CHECK_FALSE(service.setLocale("fr", &error));
    CHECK(service.locale() == "zh-Hans");

    constexpr std::string_view invalidCatalog = R"json({
      "default": "en",
      "locales": [{"tag": "en", "name": "English", "fallback": ["fr"]}]
    })json";
    CHECK_FALSE(service.loadCatalog(invalidCatalog, &error));
    CHECK(service.catalog().defaultLocale == "zh-Hans");
    CHECK(service.catalog().find("en") != nullptr);

    CHECK_FALSE(service.loadTable("en US", R"json({})json", &error));
    CHECK(service.table("en US") == nullptr);
}

TEST_CASE("service replaces an existing translation table") {
    hbn::l10n::LocalizationService service;
    std::string error;
    REQUIRE(service.setLocale("en", &error));
    REQUIRE(service.loadTable("en", R"json({"key": "first"})json", &error));
    CHECK(service.translate("key") == "first");

    REQUIRE(service.loadTable("en", R"json({"key": "second"})json", &error));
    CHECK(service.translate("key") == "second");
}

TEST_CASE("service starts with the default locale before a catalog loads") {
    hbn::l10n::LocalizationService service;
    CHECK(service.locale() == hbn::l10n::kDefaultLocale);
    REQUIRE(service.fallbackChain().size() == 1U);
    CHECK(service.fallbackChain().front() == hbn::l10n::kDefaultLocale);
    CHECK(service.translate("") == "");
}

TEST_CASE("translation formats named and positional arguments") {
    hbn::l10n::LocalizationService service;
    std::string error;
    REQUIRE(service.setLocale("en", &error));
    REQUIRE(service.loadTable("en", R"json({
      "greeting": "Hello, {name}!",
      "score": "Score: {0}/{1}",
      "mixed": "{name}: {1}",
      "empty": "{name}",
      "literal": "{{name}}",
      "wrapped": "{{{name}}}",
      "unmatched": "left { right",
      "stray": "close } brace"
    })json",
                              &error));

    const hbn::l10n::LocaleArgument named[] = {{"name", "Ada"}};
    CHECK(service.translate("greeting", named) == "Hello, Ada!");
    CHECK(service.translate("greeting", std::span<const hbn::l10n::LocaleArgument>(named)) ==
          "Hello, Ada!");

    const hbn::l10n::LocaleArgument positional[] = {{"", "7"}, {"", "9"}};
    CHECK(service.translate("score", positional) == "Score: 7/9");

    const hbn::l10n::LocaleArgument mixed[] = {{"name", "Ada"}, {"", "7"}};
    CHECK(service.translate("mixed", mixed) == "Ada: 7");

    const hbn::l10n::LocaleArgument emptyValue[] = {{"name", ""}};
    CHECK(service.translate("empty", emptyValue) == "");
    CHECK(service.translate("literal", named) == "{name}");
    CHECK(service.translate("wrapped", named) == "{Ada}");
    CHECK(service.translate("unmatched", named) == "left { right");
    CHECK(service.translate("stray", named) == "close } brace");
}

TEST_CASE("missing arguments keep placeholders and preserve repeats") {
    hbn::l10n::LocalizationService service;
    std::string error;
    REQUIRE(service.setLocale("en", &error));
    REQUIRE(service.loadTable("en", R"json({
      "greeting": "Hello, {name}!",
      "score": "{0} {1}",
      "repeated": "{missing}{missing}"
    })json",
                              &error));

    const hbn::l10n::LocaleArgument wrong[] = {{"other", "Ada"}};
    CHECK(service.translate("greeting", wrong) == "Hello, {name}!");
    CHECK(service.translate("greeting", std::span<const hbn::l10n::LocaleArgument>()) ==
          "Hello, {name}!");

    const hbn::l10n::LocaleArgument one[] = {{"", "7"}};
    CHECK(service.translate("score", one) == "7 {1}");
    CHECK(service.translate("repeated") == "{missing}{missing}");
}

TEST_CASE("missing arguments warn once per locale key placeholder") {
    hbn::l10n::LocalizationService service;
    std::string error;
    REQUIRE(service.setLocale("en", &error));
    REQUIRE(service.loadTable("en", R"json({"key": "{x} {x} {y}"})json", &error));

    std::vector<std::string> warnings;
    hbn::log::setSink([&warnings](const hbn::LogRecord& record) {
        if (record.level == hbn::LogLevel::Warn && record.category == "l10n") {
            warnings.emplace_back(record.message);
        }
    });

    CHECK(service.translate("key") == "{x} {x} {y}");
    CHECK(service.translate("key") == "{x} {x} {y}");
    REQUIRE(warnings.size() == 2U);
    CHECK(warnings[0].find("'{x}'") != std::string::npos);
    CHECK(warnings[1].find("'{y}'") != std::string::npos);
    hbn::log::setSink({});
}

TEST_CASE("translation formats fallback locale values") {
    hbn::l10n::LocalizationService service;
    std::string error;
    REQUIRE(service.loadCatalog(kCatalog, &error));
    REQUIRE(service.loadTable("zh-Hans", R"json({"greeting": "你好，{name}"})json", &error));
    REQUIRE(service.loadTable("en", R"json({})json", &error));
    REQUIRE(service.setLocale("en", &error));

    const hbn::l10n::LocaleArgument args[] = {{"name", "Ada"}};
    CHECK(service.translate("greeting", args) == "你好，Ada");
}

TEST_CASE("placeholder validation compares shared keys") {
    hbn::l10n::TranslationTable reference;
    hbn::l10n::TranslationTable target;
    std::string error;
    REQUIRE(hbn::l10n::parseTranslationTable("en",
                                             R"json({
          "greeting": "Hello {name}",
          "score": "{0}",
          "escaped": "{{name}}",
          "onlyReference": "{name}",
          "repeated": "{name}{name}"
        })json",
                                             reference, &error));
    REQUIRE(hbn::l10n::parseTranslationTable("zh-Hans",
                                             R"json({
          "greeting": "你好 {nombre}",
          "score": "{1}",
          "escaped": "{{name}}",
          "onlyTarget": "{extra}",
          "repeated": "{name}"
        })json",
                                             target, &error));

    std::vector<hbn::l10n::PlaceholderMismatch> mismatches;
    CHECK_FALSE(hbn::l10n::validatePlaceholders(reference, target, mismatches));
    REQUIRE(mismatches.size() == 4U);
    CHECK(mismatches[0].key == "greeting");
    CHECK(mismatches[0].placeholder == "{name}");
    CHECK(mismatches[0].issue == hbn::l10n::PlaceholderIssue::MissingInTarget);
    CHECK(mismatches[1].key == "greeting");
    CHECK(mismatches[1].placeholder == "{nombre}");
    CHECK(mismatches[1].issue == hbn::l10n::PlaceholderIssue::ExtraInTarget);
    CHECK(mismatches[2].key == "score");
    CHECK(mismatches[2].placeholder == "{0}");
    CHECK(mismatches[2].issue == hbn::l10n::PlaceholderIssue::MissingInTarget);
    CHECK(mismatches[3].key == "score");
    CHECK(mismatches[3].placeholder == "{1}");
    CHECK(mismatches[3].issue == hbn::l10n::PlaceholderIssue::ExtraInTarget);

    CHECK(hbn::l10n::validatePlaceholders(reference, reference, mismatches));
    CHECK(mismatches.empty());

    hbn::l10n::TranslationTable normalized;
    normalized.entries.emplace("score", "{00}");
    CHECK(hbn::l10n::validatePlaceholders(reference, normalized, mismatches));
    CHECK(mismatches.empty());
}

TEST_CASE("placeholder validation ignores unmatched braces and escapes") {
    hbn::l10n::TranslationTable reference;
    hbn::l10n::TranslationTable target;
    reference.entries.emplace("literal", "left { right");
    target.entries.emplace("literal", "left { right");
    reference.entries.emplace("escaped", "{{name}}");
    target.entries.emplace("escaped", "{{name}}");

    std::vector<hbn::l10n::PlaceholderMismatch> mismatches;
    CHECK(hbn::l10n::validatePlaceholders(reference, target, mismatches));
    CHECK(mismatches.empty());
}

TEST_CASE("translation table serialization is sorted and escaped") {
    hbn::l10n::TranslationTable table;
    table.locale = "en";
    table.entries["z.key"] = "last";
    table.entries["a.key"] = "quote \" slash \\ newline\n";
    const std::string json = hbn::l10n::serializeTranslationTable(table);
    CHECK(json.find("\"a.key\"") < json.find("\"z.key\""));

    hbn::l10n::TranslationTable parsed;
    std::string error;
    REQUIRE(hbn::l10n::parseTranslationTable("en", json, parsed, &error));
    CHECK(parsed.entries.at("a.key") == table.entries.at("a.key"));
    CHECK(parsed.entries.at("z.key") == "last");
}

TEST_CASE("catalog serialization round-trips locale metadata") {
    hbn::l10n::Catalog catalog;
    catalog.defaultLocale = "zh-Hans";
    hbn::l10n::LocaleInfo zh;
    zh.tag = "zh-Hans";
    zh.name = "Simplified Chinese";
    zh.fonts = {"fonts/NotoSansSC-Regular.otf"};
    catalog.locales.push_back(zh);
    hbn::l10n::LocaleInfo en;
    en.tag = "en";
    en.name = "English";
    en.fallbacks = {"zh-Hans"};
    catalog.locales.push_back(en);

    const std::string json = hbn::l10n::serializeCatalog(catalog);
    hbn::l10n::Catalog parsed;
    std::string error;
    REQUIRE(hbn::l10n::parseCatalog(json, parsed, &error));
    CHECK(parsed.defaultLocale == "zh-Hans");
    REQUIRE(parsed.locales.size() == 2U);
    CHECK(parsed.locales[1].tag == "en");
    CHECK(parsed.locales[1].fallbacks == std::vector<std::string>{"zh-Hans"});
}
